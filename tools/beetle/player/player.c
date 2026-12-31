/*
 * Register script player: the PS1 half of record.py.
 *
 * Carries out a list of register accesses on the console and leaves what it
 * read in RAM. Everything runs with CPU interrupts off, so I_STAT only changes
 * when the hardware or the script changes it. Needs no SDK and calls no BIOS
 * function.
 *
 * Operations at SCRIPT_BASE, four words each: code, address, value, mask.
 * Results at RESULT_BASE: DONE_MAGIC once finished, the number of results,
 * then one word per read.
 */

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;

#define SCRIPT_BASE 0x80080000u
#define RESULT_BASE 0x80100000u
#define DONE_MAGIC  0x454E4F44u /* "DONE" */

enum { OP_END, OP_W8, OP_W16, OP_W32, OP_R8, OP_R16, OP_R32, OP_WAIT, OP_UNTIL };

/* About `cycles` CPU cycles: two instructions a turn, from the I-cache. */
static void spin(u32 cycles) {
    u32 turns = cycles / 2;
    __asm__ volatile(
        ".set push\n.set noreorder\n"
        "1: bnez %0, 1b\n"
        "   addiu %0, %0, -1\n"
        ".set pop\n"
        : "+r"(turns));
}

__attribute__((section(".start"), used, noreturn)) void _start(void) {
    const volatile u32 *op     = (const volatile u32 *)SCRIPT_BASE;
    volatile u32       *result = (volatile u32 *)RESULT_BASE;
    u32                 count  = 0;

    __asm__ volatile("mtc0 $0, $12\n nop\n nop\n"); /* interrupts off */
    result[0] = 0;

    for (;; op += 4) {
        const u32 code = op[0], address = op[1], value = op[2], mask = op[3];
        u32       read = 0;
        switch (code) {
            case OP_W8:  *(volatile u8 *)address = (u8)value; continue;
            case OP_W16: *(volatile u16 *)address = (u16)value; continue;
            case OP_W32: *(volatile u32 *)address = value; continue;
            case OP_R8:  read = *(volatile u8 *)address; break;
            case OP_R16: read = *(volatile u16 *)address; break;
            case OP_R32: read = *(volatile u32 *)address; break;
            case OP_WAIT: spin(value); continue;
            case OP_UNTIL:
                while ((*(volatile u32 *)address & mask) != value) {
                }
                continue;
            default:
                result[1] = count;
                result[0] = DONE_MAGIC;
                for (;;) {
                }
        }
        result[2 + count++] = read;
    }
}
