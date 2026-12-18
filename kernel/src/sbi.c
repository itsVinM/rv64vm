#include "kernel.h"

enum {
    SBI_EXT_TIME = 0x54494D45,
    SBI_EXT_IPI  = 0x00735049,
    SBI_EXT_HSM  = 0x0048534D,

    SBI_FID_SET_TIMER   = 0,
    SBI_FID_SEND_IPI    = 0,
    SBI_FID_HART_START  = 0,
};

struct sbi_ret sbi_call(u64 ext, u64 fid, u64 a0, u64 a1, u64 a2)
{
    register u64 a0_ __asm__("a0") = a0;
    register u64 a1_ __asm__("a1") = a1;
    register u64 a2_ __asm__("a2") = a2;
    register u64 a6_ __asm__("a6") = fid;
    register u64 a7_ __asm__("a7") = ext;

    __asm__ volatile("ecall"
                     : "+r"(a0_), "+r"(a1_)
                     : "r"(a2_), "r"(a6_), "r"(a7_)
                     : "memory");

    return (struct sbi_ret){ a0_, a1_ };
}

struct sbi_ret sbi_set_timer(u64 stime)
{
    return sbi_call(SBI_EXT_TIME, SBI_FID_SET_TIMER, stime, 0, 0);
}

struct sbi_ret sbi_send_ipi(u64 hmask)
{
    return sbi_call(SBI_EXT_IPI, SBI_FID_SEND_IPI, hmask, 0, 0);
}

struct sbi_ret sbi_hart_start(u64 hartid, u64 entry, u64 priv)
{
    return sbi_call(SBI_EXT_HSM, SBI_FID_HART_START, hartid, entry, priv);
}

/* Legacy SBI v0.1: eid = 0x1 */
struct sbi_ret sbi_putchar(u8 c)
{
    return sbi_call(SBI_EXT_LEGACY, SBI_FID_PUTCHAR, c, 0, 0);
}

struct sbi_ret sbi_getchar(void)
{
    return sbi_call(SBI_EXT_LEGACY, SBI_FID_GETCHAR, 0, 0, 0);
}

struct sbi_ret sbi_clear_ipi(void)
{
    return sbi_call(SBI_EXT_LEGACY, SBI_FID_CLEAR_IPI, 0, 0, 0);
}

struct sbi_ret sbi_shutdown(void)
{
    return sbi_call(SBI_EXT_LEGACY, SBI_FID_SHUTDOWN, 0, 0, 0);
}
