use rv64vm_core::cpu::csr::{
    Privilege, CSR_CYCLE, CSR_MEDELEG, CSR_MEPC, CSR_MSTATUS, MSTATUS_SIE,
    MSTATUS_SPIE, MSTATUS_SPP,
};
use rv64vm_core::cpu::{Cpu, StepResult};
use rv64vm_core::mmu::{Mmu, DRAM_BASE};
use rv64vm_core::traps::TrapCause;
use rv64vm_core::{load_binary, Bus, Vm, DTB_ADDR, KERNEL_BASE, SBI_SHUTDOWN};
use std::{
    env, fs,
    io::{self, Read, Write},
    os::unix::io::AsRawFd,
};

const DEMO: &[u32] = &[
    0x0000_0113, 0x0010_0193, 0x0000_0293, 0x00A0_0313, 0x0062_8C63, 0x0031_0233,
    0x0001_8113, 0x0002_0193, 0x0012_8293, 0xFEDF_F06F, 0x0001_0513, 0x0010_0073,
];

fn build_smode_demo() -> Vec<u8> {
    let mut code = Vec::new();
    for &ch in b"Hello from S-mode!\n" {
        let addi_a0: u32 = ((ch as u32) << 20) | (10 << 7) | 0x13;
        code.extend_from_slice(&addi_a0.to_le_bytes());
        let li_a7: u32 = (1 << 20) | (17 << 7) | 0x13;
        code.extend_from_slice(&li_a7.to_le_bytes());
        code.extend_from_slice(&0x0000_0073u32.to_le_bytes());
    }
    let li_a7_8: u32 = ((SBI_SHUTDOWN as u32) << 20) | (17 << 7) | 0x13;
    code.extend_from_slice(&li_a7_8.to_le_bytes());
    code.extend_from_slice(&0x0000_0073u32.to_le_bytes());
    code
}

fn write_dtb(bus: &mut Mmu) {
    let dtb = rv64vm_core::dtb::generate_dtb();
    let off = (DTB_ADDR - DRAM_BASE) as usize;
    let dram = &mut bus.dram_mut().data;
    let end = (off + dtb.len()).min(dram.len());
    dram[off..end].copy_from_slice(&dtb[..end - off]);
}

fn boot_smode(cpu: &mut Cpu, bus: &mut Mmu, entry: u64) {
    write_dtb(bus);
    cpu.regs[10] = 0;
    cpu.regs[11] = DTB_ADDR;
    let ms = cpu.csr.mstatus() & !(MSTATUS_SPP | MSTATUS_SPIE | MSTATUS_SIE);
    cpu.csr.write(CSR_MSTATUS, ms, Privilege::M);
    cpu.csr.write(CSR_MEDELEG, u64::MAX, Privilege::M);
    cpu.csr.write(CSR_MEPC, entry, Privilege::M);
    cpu.priv_level = Privilege::S;
    cpu.pc = entry;
}

fn drain_uart(bus: &mut Mmu) {
    let out = bus.read_uart();
    if !out.is_empty() {
        print!("{out}");
    }
}

fn run_headless(vm: &mut Vm<Mmu>, max: Option<u64>, tohost: Option<u64>) -> i32 {
    // Put stdin in non-blocking mode so we can feed host input into the VM's
    // UART RX without freezing the VM loop.
    #[cfg(feature = "std")]
    {
        let fd = io::stdin().lock().as_raw_fd();
        unsafe {
            let flags = libc::fcntl(fd, libc::F_GETFL, 0);
            libc::fcntl(fd, libc::F_SETFL, flags | libc::O_NONBLOCK);
        }
    }

    let mut left = max.unwrap_or(u64::MAX);
    loop {
        // Feed any available host stdin bytes into the UART RX FIFO.
        #[cfg(feature = "std")]
        {
            let mut stdin = io::stdin().lock();
            let mut buf = [0u8; 16];
            while let Ok(n) = stdin.read(&mut buf) {
                if n == 0 {
                    break;
                }
                for &b in &buf[..n] {
                    vm.bus.uart.rx_write(b);
                }
            }
        }

        match vm.tick() {
            StepResult::Halted => {
                drain_uart(vm.bus);
                let _ = io::stdout().flush();
                println!(
                    "\nhalted  pc={:#010x}  a0={}  cycles={}",
                    vm.cpu.pc,
                    vm.cpu.regs[10] as i64,
                    vm.cpu.csr.read(CSR_CYCLE, Privilege::M)
                );
                break;
            }
            StepResult::Trap(t)
                if tohost.is_none() && !matches!(t, TrapCause::EcallFromM | TrapCause::EcallFromS) =>
            {
                drain_uart(vm.bus);
                let _ = io::stdout().flush();
                eprintln!("trap {:?}  pc={:#010x}", t, vm.cpu.pc);
                break;
            }
            _ => drain_uart(vm.bus),
        }
        // HTIF-style test harnesses (riscv-tests) signal completion by writing
        // a non-zero value to `tohost`: 1 = pass, any other value = fail with
        // the failing test number encoded as (testnum << 1) | 1.
        if let Some(addr) = tohost {
            if let Ok(value) = vm.bus.read64(addr) {
                if value != 0 {
                    drain_uart(vm.bus);
                    let _ = io::stdout().flush();
                    if value == 1 {
                        println!("\nto-host: PASS");
                        return 0;
                    }
                    eprintln!("\nto-host: FAIL (testnum {})  value={:#x}", value >> 1, value);
                    return 1;
                }
            }
        }
        if left == 0 {
            let _ = io::stdout().flush();
            if tohost.is_some() {
                eprintln!("to-host: TIMEOUT (step limit reached)");
                return 2;
            }
            break;
        }
        left -= 1;
    }
    let _ = io::stdout().flush();
    0
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = env::args().collect();
    let has = |a: &str| args.iter().any(|x| x == a);
    let smode = has("--sbi") || has("-s");
    let max = args
        .iter()
        .position(|a| a == "--max" || a == "--steps")
        .and_then(|i| args.get(i + 1))
        .and_then(|v| v.parse().ok());
    let disk = args
        .iter()
        .position(|a| a == "--disk")
        .and_then(|i| args.get(i + 1))
        .map(std::path::PathBuf::from);

    let tohost = args
        .iter()
        .position(|a| a == "--tohost")
        .and_then(|i| args.get(i + 1))
        .and_then(|v| {
            let v = v.strip_prefix("0x").or_else(|| v.strip_prefix("0X")).unwrap_or(v);
            u64::from_str_radix(v, 16).ok()
        });

    let mut skip = false;
    let path = args.iter().skip(1).find(|a| {
        if skip {
            skip = false;
            return false;
        }
        if *a == "--max" || *a == "--steps" || *a == "--tohost" || *a == "--disk" {
            skip = true;
            return false;
        }
        !a.starts_with('-')
    });

    let (mut bus, entry) = match path {
        Some(p) => load_binary(&fs::read(p)?),
        None if smode => {
            println!("no kernel supplied -- running built-in S-mode demo");
            (Mmu::new_at(build_smode_demo(), KERNEL_BASE), KERNEL_BASE)
        }
        None => {
            println!("no binary supplied -- running built-in demo: fib(10)");
            let code: Vec<u8> = DEMO.iter().flat_map(|w| w.to_le_bytes()).collect();
            (Mmu::new(&code), DRAM_BASE)
        }
    };

    let mut vm = Vm::new(&mut bus, entry);
    if let Some(path) = disk.as_ref() {
        vm.bus.load_disk(path)?;
    }
    if smode {
        boot_smode(&mut vm.cpu, vm.bus, entry);
    }
    let code = run_headless(&mut vm, max, tohost);
    if let Some(path) = disk.as_ref() {
        vm.bus.save_disk(path)?;
    }
    if code != 0 {
        std::process::exit(code);
    }
    Ok(())
}
