# Python Tooling

## Role

Python tooling is a host-side validation and inspection layer. It is not
executable guest code and is not linked into the VM.

## `rv64elf.py`

`tools/rv64elf.py` is a stdlib-only ELF64 parser.

It validates:

- `0x7fELF` magic
- ELF64 class
- little-endian encoding
- RISC-V machine ID
- program-header table bounds
- section-header table bounds
- section-name string table bounds

Parsed structures:

- `Ehdr`
- `Phdr`
- `Shdr`

`Elf.load_segments()` returns only `PT_LOAD` entries.

`Elf.loadable_in(base, end)` ensures every load segment fits inside the VM
DRAM window.

## `elfdump.py`

`tools/elfdump.py` prints:

- ELF header
- program headers
- sections
- VM DRAM-fit result

Typical use:

```sh
python3 tools/elfdump.py kernel/build/kernel.elf
python3 tools/elfdump.py --check kernel/build/kernel.elf
python3 -m unittest discover -s tools
```

The display output is logging-based, making it easy for scripts to capture.

## Test fixture strategy

`tools/tests/test_elf.py` builds ELF fixtures in memory.

This avoids external binaries and tests:

- valid load segments
- loadable/non-loadable windows
- bad magic
- bad ELF class
- bad endianness
- bad machine
- truncated headers
- section names
- named-section ordering

## Future tooling

For OS compatibility, tooling should gain:

- `PT_LOAD` BSS handling verification
- ELF overlap checks
- memory size and alignment checks
- DTB dumper/validator
- Linux kernel image parser
- initrd alignment check
- QEMU/xv6 comparison fixture
- structured JSON output
