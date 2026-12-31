/*
 * Uses the memory card in slot 0 through the kernel's functions, and shows what they
 * answer: for compare.py, which runs it on Beetle PSX, whose kernel is OpenBIOS, and
 * on this library. It starts with a new, formatted card. OpenBIOS does not have
 * _get_errno, _get_error, undelete and _card_clear.
 *
 * It waits for events for three seconds at most, so one that never comes shows as 0.
 */

#include <psxapi.h>
#include <psxetc.h>
#include <psxgpu.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Not in the SDK, or by a name of the C library's. */
int bios_format(const char *device);
int bios_rename(const char *from, const char *to);
int bios_open(const char *name, int mode);

__asm__(".set push\n.set noreorder\n"
        ".global bios_format\nbios_format:\n li $t2, 0xB0\n jr $t2\n li $t1, 0x41\n"
        ".global bios_rename\nbios_rename:\n li $t2, 0xB0\n jr $t2\n li $t1, 0x44\n"
        ".global bios_open\nbios_open:\n li $t2, 0xB0\n jr $t2\n li $t1, 0x32\n"
        ".set pop\n");

#define LINES (*(volatile uint32_t *) 0x1F801110) /* counter 1, of the picture's lines */
#define TEXT ((char *) 0x80180000)

static char *end = TEXT;

static void line(const char *what, int a, int b, int c, int d) {
    end += sprintf(end, "%s %X %X %X %X\n", what, a, b, c, d);
}

static int events[2][4];

static void open_events(void) {
    static const int classes[2] = {0xF0000011, 0xF4000001};
    static const int specs[4]   = {0x0004, 0x0100, 0x2000, 0x8000};
    int              i, j;
    for (i = 0; i < 2; ++i)
        for (j = 0; j < 4; ++j) {
            events[i][j] = OpenEvent(classes[i], specs[j], 0x2000, 0);
            EnableEvent(events[i][j]);
        }
}

enum { HARDWARE = 0x0F, SOFTWARE = 0xF0 };

/* The events that have come by the time that one of `which` has; the hardware's are the
 * low four bits. None of them after three seconds. */
static int wait_event(int which) {
    const uint32_t start = LINES;
    int            i, came = 0, after = 0;
    while (((LINES - start) & 0xFFFF) < 0xC000 && after < 3) { /* some more that come with it */
        for (i = 0; i < 8; ++i)
            if (TestEvent(events[i / 4][i % 4]))
                came |= 1 << i;
        after += (came & which) != 0;
    }
    return came;
}

static uint8_t  pads[2][34];
static uint8_t  data[0x4000], back[0x4000];
static uint32_t entry_words[10];

static int sum(const uint8_t *bytes, int count) {
    int value = 0;
    while (count--)
        value = value * 31 + *bytes++;
    return value & 0xFFFFFF;
}

static void list(const char *pattern) {
    struct DIRENTRY *entry = (struct DIRENTRY *) entry_words;
    struct DIRENTRY *found;
    memset(entry_words, 0, sizeof entry_words);
    for (found = firstfile(pattern, entry); found; found = nextfile(entry))
        end += sprintf(end, "  %s %X %X %X\n", (char *) entry_words, (int) entry_words[5], (int) entry_words[6], (int) entry_words[8]);
}

int main(void) {
    int i, fd, was;

    *(volatile uint32_t *) 0x1F801114 = 0x100;
    EnterCriticalSection();
    open_events();
    InitPAD(pads[0], sizeof pads[0], pads[1], sizeof pads[1]);
    StartPAD();
    InitCARD(1);
    StartCARD();
    ExitCriticalSection();

    for (i = 0; i < (int) sizeof data; ++i)
        data[i] = (uint8_t) (i * 7 + (i >> 7));

    was = _card_info(0);
    i   = wait_event(SOFTWARE);
    line("info", was, i, _card_status(0), _card_chan());
    was = _card_info(0x10);
    i   = wait_event(SOFTWARE);
    line("info 1", was, i, _card_status(1), _card_chan());
    was = _card_read(0, 1, back);
    i   = wait_event(HARDWARE);
    line("read new", was, i, _card_status(0), 0);
    was = _card_load(0);
    i   = wait_event(SOFTWARE);
    line("load new", was, i, _card_status(0), 0);
    /* as _card_clear() does */
    _new_card();
    was = _card_write(0, 0x3F, data);
    i   = wait_event(HARDWARE);
    line("clear", was, i, _card_status(0), 0);
    was = _card_info(0);
    i   = wait_event(SOFTWARE);
    line("info", was, i, _card_status(0), 0);
    _bu_init();
    for (i = 0; i < 8; ++i) /* those that it left */
        TestEvent(events[i / 4][i % 4]);
    was = _card_load(0);
    i   = wait_event(SOFTWARE);
    line("load", was, i, _card_status(0), 0);
    was = _card_write(0, 0x3E, data);
    i   = _card_wait(0);
    line("write", was, i, wait_event(HARDWARE), 0);
    was = _card_read(0, 0x3E, back);
    i   = _card_wait(0);
    line("read", was, i, wait_event(HARDWARE), memcmp(data, back, 128));
    line("read end", _card_read(0, 0x401, back), 0, 0, 0);

    fd = bios_open("bu00:BESLES-00001ONE", 1);
    line("open none", fd, 0, 0, 0);
    fd = bios_open("bu00:BESLES-00001ONE", 0x200 | 2 << 16);
    line("create", fd, 0, 0, 0);
    line("close", close(fd), 0, 0, 0);
    fd = bios_open("bu00:BESLES-00001ONE", 0x200 | 1 << 16);
    line("again", fd, 0, 0, 0);
    fd = bios_open("bu00:BESLES-00001BIG", 0x200 | 14 << 16);
    line("too big", fd, 0, 0, 0);
    fd = bios_open("bu00:BESLES-00001ONE", 2);
    line("write", fd, write(fd, data, 0x2080), 0, 0);
    line("seek", lseek(fd, 0x3F80, 0), write(fd, data, 0x80), 0, 0);
    line("end", write(fd, data, 0x80), 0, 0, 0);
    close(fd);
    fd = bios_open("bu00:BESLES-0000?ONE", 1);
    i  = read(fd, back, 0x2080);
    line("read", i, sum(back, 0x2080), sum(data, 0x2080), 0);
    close(fd);

    fd  = bios_open("bu00:BESLES-00001ONE", 0x8001);
    was = OpenEvent(fd, 4, 0x2000, 0);
    EnableEvent(was);
    memset(back, 0, sizeof back);
    i = read(fd, back, 0x100);
    line("async", i, wait_event(SOFTWARE), TestEvent(was), sum(back, 0x100) == sum(data, 0x100));
    CloseEvent(was);
    close(fd);

    close(bios_open("bu00:BESLES-00001TWO", 0x200 | 1 << 16));
    close(bios_open("bu00:BESLES-00002", 0x200 | 3 << 16));
    list("bu00:*");
    line("erase", erase("bu00:BESLES-00001TWO"), erase("bu00:NOTHING"), 0, 0);
    line("rename", bios_rename("bu00:BESLES-00001ONE", "bu00:BESLES-00001NEW"), 0, 0, 0);
    list("bu00:BESLES-00001*");
    line("slot 1", bios_open("bu10:NAME", 1), 0, 0, 0);
    line("format", bios_format("bu00:"), 0, 0, 0);
    list("bu00:*");
    *end = 0;
    for (end = TEXT; *end; ++end) /* on the console too */
        printf("%c", *end);

    {
        DISPENV display;
        DRAWENV drawing;
        ResetGraph(0);
        SetDefDispEnv(&display, 0, 0, 320, 240);
        SetDefDrawEnv(&drawing, 0, 0, 320, 240);
        setRGB0(&drawing, 0, 0, 64);
        drawing.isbg = 1;
        FntLoad(960, 0);
        FntOpen(4, 4, 312, 232, 0, 1024);
        PutDispEnv(&display);
        PutDrawEnv(&drawing);
        FntPrint(-1, "%s", TEXT);
        FntFlush(-1);
        DrawSync(0);
        SetDispMask(1);
    }
    for (;;)
        __asm__ volatile("");
}
