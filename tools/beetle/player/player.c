/*
 * Register script player: the PS1 half of record.py.
 *
 * Carries out a list of register accesses on the console and leaves what it
 * read in RAM. Everything runs with CPU interrupts off, so I_STAT only changes
 * when the hardware or the script changes it. Needs no SDK and calls no BIOS
 * function.
 *
 * Operations at SCRIPT_BASE, four words each: code, address, value, mask.
 * OP_GP0 is followed by its `value` data words, padded to a multiple of four;
 * OP_PAD by its `value` bytes and OP_SRAM by its `value` halfwords, one to a
 * word, likewise. So is OP_CD, by its `value` bytes, command first, and OP_MDEC, by
 * the `value` words for the MDEC.
 * Results at RESULT_BASE: DONE_MAGIC once finished, the number of result words,
 * then one word per read and two pixels a word per image.
 */

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;

#define SCRIPT_BASE 0x80080000u
#define RESULT_BASE 0x80100000u
#define DONE_MAGIC  0x454E4F44u /* "DONE" */

enum { OP_END, OP_W8, OP_W16, OP_W32, OP_R8, OP_R16, OP_R32, OP_WAIT, OP_UNTIL, OP_GP0, OP_IMAGE, OP_GTE, OP_PAD, OP_SRAM, OP_SREAD, OP_NOISE, OP_CD, OP_CDREAD, OP_MDEC };

#define GP0     (*(volatile u32 *)0xBF801810u)
#define GP1     (*(volatile u32 *)0xBF801814u)
#define GPUREAD GP0
#define GPUSTAT GP1
#define READY_FOR_COMMAND (1u << 26)
#define READY_TO_SEND     (1u << 27)

/* ── GTE ──────────────────────────────────────────────────────────────────
 * OP_GTE runs one command (address) on `mask` made-up register states, the
 * first from seed `value`, and hashes all 64 registers after each. The C++
 * test makes the same states: tests/support/RegisterScript.hpp. */

static u32 random_state;

static u32 next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

/* Often small or extreme, as uniform numbers would overflow nearly always. */
static u32 next_value(void) {
    static const u32 extremes[8] = {0, 0xFFFFFFFF, 0x7FFFFFFF, 0x80000000, 0x7FFF7FFF, 0x80008000, 0x00010001, 0x10001000};
    const u32        value       = next_random();
    switch (next_random() >> 29) {
        case 0:
        case 1:  return value;
        case 2:
        case 3:  return (u32)((int)value >> 19);
        case 4:  return (u32)((int)value >> 12);
        case 5:  return value & 0x03FF03FF;
        case 6:  return value & 0x1FFF1FFF;
        default: return extremes[value >> 29];
    }
}

#define GTE_WRITE(op, n) __asm__ volatile(op " %0, $" #n : : "r"(from[(op[0] == 'c' ? 32 : 0) + n]));
#define GTE_READ(op, n)                                              \
    __asm__ volatile(op " %0, $" #n "\n nop" : "=r"(value));         \
    hash = (hash ^ value) * 16777619u;
#define EACH_8(use, op, a, b, c, d, e, f, g, h) \
    use(op, a) use(op, b) use(op, c) use(op, d) use(op, e) use(op, f) use(op, g) use(op, h)
#define EACH_LOW(use, op)                       \
    EACH_8(use, op, 0, 1, 2, 3, 4, 5, 6, 7)     \
    EACH_8(use, op, 8, 9, 10, 11, 12, 13, 14, 15)
#define EACH_HIGH(use, op)                          \
    EACH_8(use, op, 16, 17, 18, 19, 20, 21, 22, 23) \
    EACH_8(use, op, 24, 25, 26, 27, 28, 29, 30, 31)

static u32 run_gte(u32 command, u32 seed, u32 count) {
    static u32    from[64];
    static u32    code[4];
    volatile u32 *uncached = (volatile u32 *)((u32)code | 0x20000000);
    u32           hash     = 2166136261u;
    uncached[0] = command ? 0x4A000000 | command : 0; /* 0: only write and read */
    uncached[1] = 0;
    uncached[2] = 0x03E00008; /* jr ra */
    uncached[3] = 0;
    for (; count != 0; --count, ++seed) {
        u32 value, i;
        random_state = seed * 2654435761u | 1;
        for (i = 0; i < 64; ++i)
            from[i] = next_value();
        EACH_LOW(GTE_WRITE, "ctc2")
        EACH_HIGH(GTE_WRITE, "ctc2")
        EACH_LOW(GTE_WRITE, "mtc2")
        EACH_HIGH(GTE_WRITE, "mtc2")
        __asm__ volatile("nop\n nop\n nop");
        ((void (*)(void))uncached)();
        EACH_LOW(GTE_READ, "mfc2")
        EACH_HIGH(GTE_READ, "mfc2")
        EACH_LOW(GTE_READ, "cfc2")
        EACH_HIGH(GTE_READ, "cfc2")
    }
    return hash;
}

/* ── Controller port ──────────────────────────────────────────────────────
 * Sends `count` bytes to port `port` as the kernel would, and keeps the replies.
 * Ends early when the device does not ask for more. Results: how many bytes
 * were exchanged, and one word for each byte sent, unused ones 0. */

#define SIO_DATA (*(volatile u8 *)0xBF801040u)
#define SIO_STAT (*(volatile u32 *)0xBF801044u)
#define SIO_MODE (*(volatile u16 *)0xBF801048u)
#define SIO_CTRL (*(volatile u16 *)0xBF80104Au)
#define SIO_BAUD (*(volatile u16 *)0xBF80104Eu)
#define I_STAT   (*(volatile u32 *)0xBF801070u)

static void spin(u32 cycles);

static void talk_to_pad(u32 port, const volatile u32 *bytes, u32 count, volatile u32 *result) {
    const u32 select = 0x1003 | port << 13;
    u32       i;
    for (i = 0; i <= count; ++i)
        result[i] = 0;
    SIO_CTRL = 0x40;
    SIO_MODE = 0x0D;
    SIO_BAUD = 0x88;
    SIO_CTRL = (u16)select;
    spin(500);
    for (i = 0; i < count; ++i) {
        u32 patience;
        (void)SIO_DATA; /* Beetle receives only after a read, and the SDK does one too */
        I_STAT   = ~0x80u;
        SIO_DATA = (u8)bytes[i];
        while (!(SIO_STAT & 2)) {
        }
        result[1 + i] = SIO_DATA;
        result[0]     = i + 1;
        for (patience = 400; patience != 0 && !(I_STAT & 0x80); --patience) {
        }
        if (patience == 0)
            break;
        SIO_CTRL = (u16)(select | 0x10);
        spin(200);
    }
    SIO_CTRL = 0;
    spin(1000);
}

/* ── Sound RAM ────────────────────────────────────────────────────────────
 * As psx-spx has it done. The tests do the same: tests/support/RegisterScript.hpp. */

#define SPU_REG(offset) (*(volatile u16 *)(0xBF801C00u + (offset)))
#define SPU_TSA         SPU_REG(0x1A6)
#define SPU_DATA        SPU_REG(0x1A8)
#define SPU_ATTR        SPU_REG(0x1AA)
#define SPU_STATX       SPU_REG(0x1AE)
#define DMA4_MADR       (*(volatile u32 *)0xBF8010C0u)
#define DMA4_BCR        (*(volatile u32 *)0xBF8010C4u)
#define DMA4_CHCR       (*(volatile u32 *)0xBF8010C8u)
#define DPCR            (*(volatile u32 *)0xBF8010F0u)

static void sound_transfer(u32 attr, u32 mode) {
    SPU_ATTR = (u16)(attr | mode << 4);
    while ((SPU_STATX & 0x30) != mode << 4) {
    }
}

static void write_sound_ram(u32 address, const volatile u32 *halves, u32 count) {
    const u32 attr = SPU_ATTR & ~0x30u;
    while (count != 0) {
        u32 i, now = count < 32 ? count : 32;
        sound_transfer(attr, 0);
        SPU_TSA = (u16)(address >> 3);
        for (i = 0; i < now; ++i)
            SPU_DATA = (u16)*halves++;
        sound_transfer(attr, 1);
        while (SPU_STATX & 0x400) {
        }
        address += now * 2;
        count -= now;
    }
    sound_transfer(attr, 0);
}

/* `count` halfwords, in blocks of 32. */
static void read_sound_ram(u32 address, u32 count, volatile u32 *result) {
    const u32 attr = SPU_ATTR & ~0x30u;
    sound_transfer(attr, 0);
    SPU_TSA = (u16)(address >> 3);
    sound_transfer(attr, 3);
    DPCR |= 0x00080000;
    DMA4_MADR = (u32)result & 0x1FFFFF;
    DMA4_BCR  = 0x10 | (count / 32) << 16;
    DMA4_CHCR = 0x01000200;
    while (DMA4_CHCR & 0x01000000) {
    }
    sound_transfer(attr, 0);
}

/* What the noise generator puts out, by way of voice 1 and its capture buffer:
 * at volume -8000h, it is there negated. Leaves the slowest noise on. */
static u32 noise_level(void) {
    static u32 block[16];
    SPU_ATTR        = 0xC000;
    SPU_REG(0x18C)  = 2;    /* off, */
    SPU_REG(0x18)   = 0;
    SPU_REG(0x1A)   = 0x1F; /* never dying away */
    SPU_REG(0x194)  = 2;
    spin(3000);
    SPU_REG(0x1C) = 0x8000;
    spin(700000);
    read_sound_ram(0x800, 32, (volatile u32 *)((u32)block | 0x20000000));
    SPU_REG(0x1C)  = 0;
    SPU_REG(0x194) = 0;
    return -((volatile u32 *)((u32)block | 0x20000000))[15] & 0xFFFF;
}

/* ── Disc drive ───────────────────────────────────────────────────────────
 * One command at a time, by polling. The tests do the same:
 * tests/support/RegisterScript.hpp. */

#define CD_BANK    (*(volatile u8 *)0xBF801800u)
#define CD_REG(n)  (*(volatile u8 *)(0xBF801800u + (n)))
#define DMA3_MADR  (*(volatile u32 *)0xBF8010B0u)
#define DMA3_BCR   (*(volatile u32 *)0xBF8010B4u)
#define DMA3_CHCR  (*(volatile u32 *)0xBF8010B8u)

enum { CD_ANSWER_WORDS = 6 }; /* interrupt, length, 16 bytes */

/* Waits some seconds for an interrupt and takes its answer; 0 if none comes. */
static u32 cd_answer(volatile u32 *answer) {
    u8  bytes[16];
    u32 i, kind = 0, patience;
    for (i = 0; i < CD_ANSWER_WORDS; ++i)
        answer[i] = 0;
    for (i = 0; i < 16; ++i)
        bytes[i] = 0;
    CD_BANK = 1;
    for (patience = 0x800000; patience != 0 && kind == 0; --patience)
        kind = CD_REG(3) & 7;
    if (kind == 0)
        return 0;
    kind = CD_REG(3) & 7;
    for (i = 0; i < 16 && (CD_BANK & 0x20); ++i)
        bytes[i] = CD_REG(1);
    answer[0] = kind;
    answer[1] = i;
    for (i = 0; i < 16; ++i)
        answer[2 + i / 4] |= (u32)bytes[i] << 8 * (i % 4);
    CD_BANK   = 1;
    CD_REG(3) = 7;
    return kind;
}

static void cd_command(const volatile u32 *bytes, u32 count) {
    u32 i;
    while (CD_BANK & 0x80) {
    }
    CD_BANK = 1;
    CD_REG(2) = 0x1F;
    CD_BANK = 0;
    for (i = 1; i < count; ++i)
        CD_REG(2) = (u8)bytes[i];
    CD_REG(1) = (u8)bytes[0];
}

/* `count` sectors from `time` on, in mode `mode`, then Pause. */
static u32 cd_read(u32 mode, u32 time, u32 count, volatile u32 *result) {
    const u32    words = mode & 0x20 ? 0x249 : 0x200;
    u32          command[4], answer[CD_ANSWER_WORDS], i;
    DPCR |= 0x00008000;
    command[0] = 0x0E;
    command[1] = mode;
    cd_command(command, 2);
    cd_answer(answer);
    command[0] = 0x02;
    command[1] = time >> 16;
    command[2] = time >> 8;
    command[3] = time;
    cd_command(command, 4);
    cd_answer(answer);
    command[0] = 0x06;
    cd_command(command, 1);
    cd_answer(answer);
    for (i = 0; i < count; ++i) {
        if (cd_answer(answer) != 1)
            break;
        CD_BANK   = 0;
        CD_REG(3) = 0;
        CD_REG(3) = 0x80;
        while (!(CD_BANK & 0x40)) {
        }
        DMA3_MADR = (u32)(result + i * words) & 0x1FFFFF;
        DMA3_BCR  = words;
        DMA3_CHCR = 0x11000000;
        while (DMA3_CHCR & 0x01000000) {
        }
    }
    command[0] = 0x09;
    cd_command(command, 1);
    while ((i = cd_answer(answer)) != 2 && i != 0) {
    }
    return count * words;
}

/* ── MDEC ─────────────────────────────────────────────────────────────────
 * Sends a command and its `count` words, and takes `wanted` words of what comes
 * out, by DMA. The tests do the same: tests/support/RegisterScript.hpp. */

#define MDEC_COMMAND (*(volatile u32 *)0xBF801820u)
#define MDEC_STATUS  (*(volatile u32 *)0xBF801824u)
#define DMA_REG(channel, n) (*(volatile u32 *)(0xBF801080u + 0x10 * (channel) + 4 * (n)))

static void mdec(u32 command, const volatile u32 *words, u32 count, u32 wanted, volatile u32 *result) {
    DPCR |= 0x00000088;
    MDEC_STATUS   = 0x60000000;
    MDEC_COMMAND  = command;
    DMA_REG(0, 0) = (u32)words & 0x1FFFFF;
    DMA_REG(0, 1) = 0x10 | (count / 0x10) << 16;
    DMA_REG(0, 2) = 0x01000201;
    if (wanted != 0) {
        DMA_REG(1, 0) = (u32)result & 0x1FFFFF;
        DMA_REG(1, 1) = 0x20 | (wanted / 0x20) << 16;
        DMA_REG(1, 2) = 0x01000200;
    }
    while ((DMA_REG(0, 2) | DMA_REG(1, 2)) & 0x01000000) {
    }
    while (MDEC_STATUS & 0x20000000) {
    }
}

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

    __asm__ volatile("mtc0 %0, $12\n nop\n nop\n" : : "r"(0x40000000)); /* interrupts off, GTE on */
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
            case OP_GP0:
                while (!(GPUSTAT & READY_FOR_COMMAND)) {
                }
                for (u32 i = 0; i < value; ++i)
                    GP0 = op[4 + i];
                op += (value + 3) & ~3u;
                continue;
            case OP_IMAGE:
                while (!(GPUSTAT & READY_FOR_COMMAND)) {
                }
                GP0 = 0xC0000000u;
                GP0 = address;
                GP0 = value;
                while (!(GPUSTAT & READY_TO_SEND)) {
                }
                for (u32 left = ((value & 0xFFFF) * (value >> 16) + 1) / 2; left != 0; --left)
                    result[2 + count++] = GPUREAD;
                continue;
            case OP_GTE: read = run_gte(address, value, mask); break;
            case OP_PAD:
                talk_to_pad(address, op + 4, value, result + 2 + count);
                count += 1 + value;
                op += (value + 3) & ~3u;
                continue;
            case OP_SRAM:
                write_sound_ram(address, op + 4, value);
                op += (value + 3) & ~3u;
                continue;
            case OP_SREAD:
                read_sound_ram(address, value, result + 2 + count);
                count += value / 2;
                continue;
            case OP_CD:
                cd_command(op + 4, value);
                for (u32 i = 0; i < mask; ++i, count += CD_ANSWER_WORDS)
                    cd_answer(result + 2 + count);
                op += (value + 3) & ~3u;
                continue;
            case OP_CDREAD: count += cd_read(address, value, mask, result + 2 + count); continue;
            case OP_MDEC:
                mdec(address, op + 4, value, mask, result + 2 + count);
                count += mask;
                op += (value + 3) & ~3u;
                continue;
            case OP_NOISE: read = noise_level(); break;
            default:
                result[1] = count;
                result[0] = DONE_MAGIC;
                for (;;) {
                }
        }
        result[2 + count++] = read;
    }
}
