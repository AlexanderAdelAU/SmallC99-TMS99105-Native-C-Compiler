/*
 * sbcemu.c - TMS99105 SBC4 emulator for running the SBC's own programs
 *            (SMALLC99.EXE, R99.COM, LINK99.EXE, test programs) on a PC.
 *
 * What it models, and where each piece was taken from:
 *
 *   CPU      TMS9900 instruction set plus the TMS99000 additions the SBC
 *            tools could plausibly use (LST, LWP, BIND, BLSK, DIVS, MPYS,
 *            AM, SM, SLAM, SRAM, TMB, TCMB, TSMB).  Unknown opcodes stop
 *            the run with a register dump rather than being guessed at.
 *   Mapper   TMS99105-SBC "Memory Mapper/README.md": sixteen 4K segments,
 *            each a window onto one of 16 physical 64K pages.  Segments 0,
 *            E and F are always page 0.  PSEL (ST bit >0080) off = every
 *            segment shows page 0.  Map registers are written with LDCR at
 *            R12 = >80C0 + 2*segment (CRU >4060+segment), page in the byte.
 *   XOPs     DISC_MONITOR_V55F.A99 XOP0-XOP15, implemented in C with the
 *            same semantics (PSEL_DIS/PSEL_EN, PUSHREG/POPREG, CALL/RET,
 *            PUSH/POP, WHEX/RHEX, WRITE/READ, MESG, DEBUG).  As on the
 *            hardware the handlers' own memory accesses see page 0.
 *   BDOS     BDOS61.A99 function numbers and FCB layout, with files kept
 *            in a host folder as 512-byte records.  Entered by CALL @>0084
 *            (the application vector), @>02F6 (BGATE) or @>E000.
 *            Folders (BDOS 6.1) are host subfolders, their IDs kept in
 *            DIR/.folders: FCB+18 picks the folder, and functions 28
 *            (RMDIR), 29 (FLSTFLD), 41 (MKDIR) and 42 (CHDIR) work.
 *   Shell    SHELLV65.A99: command line at >0250 ending CR, CMDL_SIZE
 *            including the CR, FREEMEM/MEMLIMIT, the EXE chain-block loader
 *            (LOADERCODE_EXE) and the flat COM loader (segments C/D on
 *            private page 1).  A program exits by reaching >0080.
 *
 * Usage:  sbcemu [options] "COMMAND ARGS" ["COMMAND ARGS" ...]
 *   -d DIR   host folder that plays the SBC disk (default .)
 *   -m N     stop after N million instructions (default 20000)
 *   -r       pass console CR through unchanged (default: drop CR)
 *   -s       print instruction count and speed to stderr after each run
 *   -t       trace every instruction to stderr (very slow)
 *   -b       trace BDOS calls to stderr
 *   -M IMG   4K image of the DISC_MONITOR ROM (>F000->FFFF): XOPs 0-9
 *            (PSEL, PUSHREG/POPREG, CALL/RET, PUSH/POP) then run the
 *            monitor's own handlers as real context switches; 10-15
 *            (console) stay in C
 *   -k       BDOS calls preserve R0, R2-R8, R11, R12 (by default they
 *            are scribbled on, as the real BDOS is free to do; the
 *            console calls 1, 2 and 6 never are, as on the board)
 *   -H IMG   run the real Shell core instead of COMMANDs: IMG is the core
 *            as assembled at >C000 (raw bytes), entered at >C000 as the
 *            Disc Monitor's boot does.  The console comes from stdin and
 *            the run ends when it does.  Command pages are read from the
 *            disk's SHC folder.  tools/sbcemu/shelltest.sh builds it.
 *   -u SEED  fill all 1MB with pseudo-random bytes first, as real RAM
 *            holds garbage: catches reads of memory nobody initialised
 *   -x FILE  emulate the 9902 UART at CRU >0080 and a host XMODEM sender
 *            that sends FILE in 128-byte blocks (-X FILE: 1K blocks), for
 *            testing XMODEM.COM's receive timing.  With -x/-X:
 *     -C US    microseconds per instruction (default 1.5)
 *     -S MS    sender starts after MS milliseconds (default 2000)
 *     -T MS    sender turnaround (default 2)
 *     -K       checksum-only sender (ignores 'C')
 *     -E N     corrupt block N once (tests NAK and resend)
 * Each command runs like a line typed at the shell prompt.  The exit
 * status is non-zero if any program faulted or ran out of instructions.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

/* ------------------------------------------------------------------ */
/* Memory and mapper                                                   */
/* ------------------------------------------------------------------ */

static u8 mem[16][65536];       /* 16 physical pages of 64K = 1MB     */
static u8 mapreg[16];           /* 6116 map: page per segment          */
static u8 *segp[16];            /* current view of each segment        */
static u16 PC, WP, ST;

#define PSELBIT 0x0080

static void remap(void)
{
    int s, on = (ST & PSELBIT) != 0;
    for (s = 0; s < 16; s++)
        segp[s] = (on && s >= 1 && s <= 13) ? mem[mapreg[s] & 15] : mem[0];
}

static inline void setst(u16 v)
{
    u16 chg = (v ^ ST) & PSELBIT;
    ST = v;
    if (chg) remap();
}

static inline u8  RB(u16 a) { return segp[a >> 12][a]; }
static inline void WB(u16 a, u8 v) { segp[a >> 12][a] = v; }
static inline u16 RW(u16 a) { u8 *p; a &= 0xFFFE; p = segp[a >> 12]; return (u16)(p[a] << 8 | p[a + 1]); }
static inline void WW(u16 a, u16 v) { u8 *p; a &= 0xFFFE; p = segp[a >> 12]; p[a] = v >> 8; p[a + 1] = (u8)v; }

/* Page-0 ("PSEL off") accessors: the monitor's XOP handlers, the BDOS
   and the shell all touch memory with mapping disabled.               */
static inline u8  FRB(u16 a) { return mem[0][a]; }
static inline void FWB(u16 a, u8 v) { mem[0][a] = v; }
static inline u16 FRW(u16 a) { a &= 0xFFFE; return (u16)(mem[0][a] << 8 | mem[0][a + 1]); }
static inline void FWW(u16 a, u16 v) { a &= 0xFFFE; mem[0][a] = v >> 8; mem[0][a + 1] = (u8)v; }

#define REG(n)      RW((u16)(WP + 2 * (n)))
#define SETREG(n,v) WW((u16)(WP + 2 * (n)), (u16)(v))

/* ------------------------------------------------------------------ */
/* Run control                                                         */
/* ------------------------------------------------------------------ */

static unsigned long long icount, ilimit = 20000ULL * 1000000ULL;
static int trace, keepcr, stats, btrace;
static unsigned fillseed;
static int keepregs;
static int realmon;                  /* -M: monitor image loaded, XOPs 0-9 run it */
static u16 xoptab;                 /* -k: BDOS preserves registers */            /* -u: power-on garbage, not zeros */
static int running, fault;
static int shellmode;                /* -H: the real shell core runs at >C000 */
static const char *hostdir = ".";

static void dumpregs(FILE *f)
{
    int i;
    fprintf(f, "PC=%04X WP=%04X ST=%04X  map:", PC, WP, ST);
    for (i = 0; i < 16; i++) fprintf(f, " %X", mapreg[i]);
    fprintf(f, "\n");
    for (i = 0; i < 16; i++)
        fprintf(f, "R%-2d=%04X%s", i, REG(i), (i % 8 == 7) ? "\n" : "  ");
}

/* Level-2 interrupt (the 99105's MID trap for an illegal opcode):
   context switch through the vector at >0008, as the board does, so a
   program's own INT2 handler (SMALLC99's crash dump) runs here too.
   Returns 0 when no handler is installed. */
static int int2(u16 at)
{
    u16 nwp = FRW(0x0008), npc = FRW(0x000A), owp = WP, opc = PC, ost = ST;
    static int depth;
    (void)at;
    if (nwp == 0 || npc == 0 || depth++ > 0) return 0;   /* one: the handler then leaves for the monitor */
    WP = nwp;
    PC = npc;
    setst((u16)((ost & ~0x01FF) | 0x0001));     /* mask 1, ST7-ST11 clear */
    SETREG(13, owp);
    SETREG(14, opc);
    SETREG(15, ost);
    return 1;
}

static void die(const char *why, u16 at)
{
    if ((!strcmp(why, "illegal opcode") || !strcmp(why, "unsupported opcode")) && int2(at)) {
        fprintf(stderr, "\nsbcemu: %s at >%04X: taking INT2\n", why, at);
        return;
    }
    fflush(stdout);
    fprintf(stderr, "\nsbcemu: %s at >%04X after %llu instructions\n", why, at, icount);
    dumpregs(stderr);
    running = 0;
    fault = 1;
}

/* ------------------------------------------------------------------ */
/* Console                                                             */
/* ------------------------------------------------------------------ */

static void conout(int c)
{
    c &= 0xFF;
    if (c == '\r' && !keepcr) return;
    putchar(c);
}

static int conin(void)
{
    int c;
    fflush(stdout);
    c = getchar();
    if (c == EOF) { if (shellmode) running = 0; return 0x1A; }
    if (c == '\n') return '\r';         /* the SBC terminal sends CR  */
    return c & 0xFF;
}

/* ------------------------------------------------------------------ */
/* Status flags                                                        */
/* ------------------------------------------------------------------ */

#define LGT 0x8000
#define AGT 0x4000
#define EQB 0x2000
#define CYB 0x1000
#define OVB 0x0800
#define OPB 0x0400
#define XB  0x0200

static inline void cmpz(u16 v)
{
    ST &= ~(LGT | AGT | EQB);
    if (v == 0) ST |= EQB;
    else { ST |= LGT; if (!(v & 0x8000)) ST |= AGT; }
}

static inline void cmpzb(u8 v)
{
    ST &= ~(LGT | AGT | EQB | OPB);
    if (v == 0) ST |= EQB;
    else { ST |= LGT; if (!(v & 0x80)) ST |= AGT; }
    if (__builtin_parity(v)) ST |= OPB;
}

static inline void cmp16(u16 s, u16 d)      /* C S,D : compare S to D */
{
    ST &= ~(LGT | AGT | EQB);
    if (s == d) ST |= EQB;
    else {
        if (s > d) ST |= LGT;
        if ((int16_t)s > (int16_t)d) ST |= AGT;
    }
}

static inline void cmp8(u8 s, u8 d)
{
    ST &= ~(LGT | AGT | EQB | OPB);
    if (s == d) ST |= EQB;
    else {
        if (s > d) ST |= LGT;
        if ((int8_t)s > (int8_t)d) ST |= AGT;
    }
    if (__builtin_parity(s)) ST |= OPB;
}

static inline u16 add16(u16 d, u16 s)
{
    u32 r = (u32)d + s;
    u16 v = (u16)r;
    ST &= ~(CYB | OVB);
    if (r > 0xFFFF) ST |= CYB;
    if (((d ^ v) & (s ^ v)) & 0x8000) ST |= OVB;
    cmpz(v);
    return v;
}

static inline u16 sub16(u16 d, u16 s)      /* d - s */
{
    u32 r = (u32)d + (u16)~s + 1;
    u16 v = (u16)r;
    ST &= ~(CYB | OVB);
    if (r > 0xFFFF) ST |= CYB;
    if (((d ^ s) & (d ^ v)) & 0x8000) ST |= OVB;
    cmpz(v);
    return v;
}

static inline u8 add8(u8 d, u8 s)
{
    unsigned r = (unsigned)d + s;
    u8 v = (u8)r;
    ST &= ~(CYB | OVB);
    if (r > 0xFF) ST |= CYB;
    if (((d ^ v) & (s ^ v)) & 0x80) ST |= OVB;
    cmpzb(v);
    return v;
}

static inline u8 sub8(u8 d, u8 s)
{
    unsigned r = (unsigned)d + (u8)~s + 1;
    u8 v = (u8)r;
    ST &= ~(CYB | OVB);
    if (r > 0xFF) ST |= CYB;
    if (((d ^ s) & (d ^ v)) & 0x80) ST |= OVB;
    cmpzb(v);
    return v;
}

/* ------------------------------------------------------------------ */
/* Operand addressing                                                  */
/* ------------------------------------------------------------------ */

static inline u16 fetch(void) { u16 w = RW(PC); PC += 2; return w; }

static inline u16 ea(int T, int R, int size)
{
    u16 a;
    switch (T) {
    case 0: return (u16)(WP + 2 * R);
    case 1: return REG(R);
    case 2: a = fetch(); return R ? (u16)(a + REG(R)) : a;
    default: a = REG(R); SETREG(R, a + size); return a;
    }
}

/* ------------------------------------------------------------------ */
/* CRU: only the map registers are real                                */
/* ------------------------------------------------------------------ */

#define CRU_MAP 0x4060          /* >80C0 / 2 */

static void uart_ldcr(u16, unsigned, int);
static unsigned uart_stcr(u16, int);
static int uart_on;
static void ldcr(u16 base, unsigned v, int n)
{
    if (uart_on && base >= 0x40 && base < 0x60) { uart_ldcr(base, v, n); return; }
    if (base >= CRU_MAP && base < CRU_MAP + 16) {
        mapreg[base - CRU_MAP] = (u8)(v & 15);
        remap();
    }
    (void)n;
}

static unsigned stcr(u16 base, int n)
{
    if (uart_on && base >= 0x40 && base < 0x60) return uart_stcr(base, n);
    if (base >= CRU_MAP && base < CRU_MAP + 16) return mapreg[base - CRU_MAP];
    return 0;
}


/* ------------------------------------------------------------------ */
/* TMS9902 at CRU >0080 (bit base >40) and a host XMODEM sender        */
/* ------------------------------------------------------------------ */
/* Only with -x/-X.  Time is modelled as icount * -C microseconds per
   instruction (plus a fixed cost per BDOS disk call), the line runs at
   57600 baud with 11-bit frames (8N2, as the monitor sets it), and the
   receive side has the 9902's single buffer: a character that completes
   while RBRL is still set overwrites it (an overrun).  The sender acts
   like a PC terminal: it waits for 'C' (CRC) or NAK (checksum), sends
   128- or 1024-byte blocks back to back, resends on NAK or after 10 s
   of silence, and sends EOT at the end.                                */

#define U_BASE   0x40
static double t_ins = 1.5;          /* -C: microseconds per instruction */
static double t_off;                /* BDOS disk time added */
static double t_bdos = 15000.0;     /* per BDOS disk call */
#define CHAR_US (11.0 * 1000000.0 / 57600.0)

static u8 u_rbr; static int u_rbrl;
static int u_xbr = -1;              /* character waiting in XBR, or -1 */
static int u_xsr = -1;              /* character being shifted out */
static double u_xsr_done;           /* when it leaves the XSR */
static int u_flags[32];             /* output bits written by SBO/SBZ */

/* bytes on their way to the SBC */
#define UQ 4096
static u8 uq_b[UQ]; static double uq_t[UQ]; static int uq_h, uq_n;

/* the sender */
static u8 *xs_data; static long xs_len;
static int xs_1k, xs_crc, xs_state, xs_blk, xs_nblk, xs_retry;
static double xs_turn = 2000.0;       /* -T: sender turnaround */
static double xs_start = 2000000.0; /* -S: the user starts the send after this */
static double xs_busy_until, xs_wait_since;
static long xs_sent, xs_resent, xs_overrun, xs_naks, xs_cs, xs_bytesin;
static int xs_corrupt = -1;         /* -E: corrupt block n once */
static int xs_nocrc;                /* -K: a checksum-only sender, deaf to 'C' */
enum { XS_IDLE, XS_RESP, XS_EOT, XS_DONE, XS_ABORT };

static double now_us(void) { return (double)icount * t_ins + t_off; }

static void uq_put(u8 b, double t)
{
    if (uq_n < UQ) { int i = (uq_h + uq_n) % UQ; uq_b[i] = b; uq_t[i] = t; uq_n++; }
}

static unsigned crc16(const u8 *p, int n)
{
    unsigned c = 0; int k;
    while (n--) { c ^= (unsigned)*p++ << 8; for (k = 0; k < 8; k++) c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1; }
    return c & 0xFFFF;
}

static void xs_send_block(double t)
{
    int size = xs_1k ? 1024 : 128, i;
    u8 blk[1024];
    long off = (long)(xs_blk - 1) * size;
    double ct = t;
    for (i = 0; i < size; i++) blk[i] = off + i < xs_len ? xs_data[off + i] : 0x1A;
    uq_put(xs_1k ? 0x02 : 0x01, ct += CHAR_US);
    uq_put((u8)xs_blk, ct += CHAR_US);
    uq_put((u8)~xs_blk, ct += CHAR_US);
    if (xs_corrupt == xs_blk) { blk[size / 2] ^= 0x55; xs_corrupt = -1; }
    for (i = 0; i < size; i++) uq_put(blk[i], ct += CHAR_US);
    if (xs_crc) {
        unsigned c;
        for (i = 0; i < size; i++) blk[i] = off + i < xs_len ? xs_data[off + i] : 0x1A;
        c = crc16(blk, size);
        uq_put((u8)(c >> 8), ct += CHAR_US);
        uq_put((u8)c, ct += CHAR_US);
    } else {
        unsigned c = 0;
        for (i = 0; i < size; i++) c += off + i < xs_len ? xs_data[off + i] : 0x1A;
        uq_put((u8)c, ct += CHAR_US);
    }
    xs_busy_until = ct;
    xs_wait_since = ct;
    xs_state = XS_RESP;
}

static void xs_rx(u8 b, double t)          /* a byte from the SBC */
{
    double go = (t > xs_busy_until ? t : xs_busy_until)  + xs_turn;
    xs_bytesin++;
    switch (xs_state) {
    case XS_IDLE:
        if (t < xs_start) return;
        if ((b == 'C' && !xs_nocrc) || b == 0x15) {
            xs_crc = b == 'C';
            xs_blk = 1;
            xs_send_block(go);
            xs_sent++;
        }
        return;
    case XS_RESP:
        if (b == 0x06) {
            if (++xs_blk > xs_nblk) { uq_put(0x04, go + CHAR_US); xs_busy_until = go + CHAR_US; xs_wait_since = xs_busy_until; xs_state = XS_EOT; return; }
            xs_retry = 0;
            xs_send_block(go);
            xs_sent++;
        } else if (b == 0x15 || b == 'C') {
            if (b == 0x15) xs_naks++; else xs_cs++;
            if (++xs_retry > 10) { xs_state = XS_ABORT; return; }
            xs_send_block(go);
            xs_resent++;
        } else if (b == 0x18) xs_state = XS_ABORT;
        return;
    case XS_EOT:
        if (b == 0x06) xs_state = XS_DONE;
        else if (b == 0x15) { uq_put(0x04, go + CHAR_US); xs_busy_until = go + CHAR_US; xs_wait_since = xs_busy_until; }
        return;
    default:
        return;
    }
}

static void uart_update(void)
{
    double t = now_us();
    /* transmitter */
    while (u_xsr >= 0 && t >= u_xsr_done) {
        xs_rx((u8)u_xsr, u_xsr_done);
        if (u_xbr >= 0) { u_xsr = u_xbr; u_xbr = -1; u_xsr_done += CHAR_US; }
        else u_xsr = -1;
    }
    /* receiver */
    while (uq_n && uq_t[uq_h] <= t) {
        if (u_rbrl) xs_overrun++;
        u_rbr = uq_b[uq_h]; u_rbrl = 1;
        uq_h = (uq_h + 1) % UQ; uq_n--;
    }
    /* the sender's own timeout: 10 s without an answer */
    if ((xs_state == XS_RESP || xs_state == XS_EOT) && !uq_n && t > xs_wait_since + 10000000.0) {
        if (++xs_retry > 10) { xs_state = XS_ABORT; return; }
        if (xs_state == XS_RESP) { xs_send_block(t); xs_resent++; }
        else { uq_put(0x04, t + CHAR_US); xs_wait_since = t + CHAR_US; }
    }
}

static void uart_ldcr(u16 base, unsigned v, int n)
{
    uart_update();
    if (base == U_BASE && n == 8 && !u_flags[11] && !u_flags[12] && !u_flags[13] && !u_flags[14]) {
        if (u_xsr < 0) { u_xsr = (int)(v & 0xFF); u_xsr_done = now_us() + CHAR_US; }
        else u_xbr = (int)(v & 0xFF);          /* (a second while XBR is full overwrites) */
    }
}

static unsigned uart_stcr(u16 base, int n)
{
    int bit = base - U_BASE;
    uart_update();
    if (bit == 0 && n == 8) return u_rbr;
    if (n == 1) {
        switch (bit) {
        case 21: return u_rbrl;
        case 22: return u_xbr < 0;
        case 23: return u_xsr < 0;
        case 15: return 1;                     /* RIN idles at mark */
        default: return 0;
        }
    }
    return 0;
}

static void uart_bit(u16 bitaddr, int v)
{
    int bit = bitaddr - U_BASE;
    uart_update();
    if (bit < 0 || bit > 31) return;
    u_flags[bit] = v;
    if (bit == 18) u_rbrl = 0;                 /* writing RIENB clears RBRL */
    if (bit == 31 && v) { u_rbrl = 0; u_xbr = -1; u_xsr = -1; }
}

/* ------------------------------------------------------------------ */
/* BDOS (BDOS61.A99) on a host folder                                  */
/* ------------------------------------------------------------------ */

#define F_FTY  11
#define F_FSB  12
#define F_FSZ  14
#define F_FLA  16
#define F_FLD  18
#define F_LRBL 20
#define F_CBN  24
#define F_CRN  26
#define F_RELB 28
#define F_RELR 30
#define SECT   512
#define DIRENT 0xE100           /* where SEARCH returns its entry     */
#define FREEMEM 0x00A6
#define MEMLIMIT 0x00B0

static u16 dma;

/* Folders (BDOS 6.1): host subfolders of hostdir.  Slot n holds folder
   ID n+1; the slot table is kept in hostdir/.folders as "ID NAME".  The
   FCB's byte 18 picks the folder searched: >FE root, >FF/>20/>00 the
   active one, else that ID.  An open file remembers its folder in the
   unused byte 19 (>80 | ID), since the host file is found by name.   */
static char fldname[32][12];            /* 11-byte name, "" = empty   */
static char fldhost[32][256];
static int cfld;                        /* active folder, 0 = root    */
static int opfld;                       /* folder of this BDOS call   */
static char curdir[1024];

static void setop(int fld)
{
    opfld = fld;
    if (fld == 0) snprintf(curdir, sizeof curdir, "%s", hostdir);
    else if (fld >= 1 && fld <= 32 && fldname[fld - 1][0])
        snprintf(curdir, sizeof curdir, "%s/%s", hostdir, fldhost[fld - 1]);
    else snprintf(curdir, sizeof curdir, "%s/.nofolder", hostdir);
}

static int fcbfld(u16 fcb, int isopen)
{
    u8 t = FRB((u16)(fcb + 18)), o = FRB((u16)(fcb + 19));
    if (isopen && (o & 0x80)) return o & 0x3F;
    if (t == 0xFF || t == 0x20 || t == 0) return cfld;
    if (t == 0xFE) return 0;
    return t;
}

static void savefolders(void)
{
    char path[1024];
    FILE *fp;
    int i;
    for (i = 0; i < 32 && !fldname[i][0]; i++) ;
    if (i == 32) return;                        /* no folders: no file */
    snprintf(path, sizeof path, "%s/.folders", hostdir);
    if (!(fp = fopen(path, "w"))) return;
    for (i = 0; i < 32; i++) if (fldname[i][0]) fprintf(fp, "%d %s\n", i + 1, fldhost[i]);
    fclose(fp);
}

static int to11(const char *host, char *n11);

static void loadfolders(void)
{
    char path[1024], line[300], nm[256], n11[12];
    FILE *fp;
    DIR *d;
    struct dirent *e;
    int id, i;
    snprintf(path, sizeof path, "%s/.folders", hostdir);
    if ((fp = fopen(path, "r"))) {
        while (fgets(line, sizeof line, fp))
            if (sscanf(line, "%d %255s", &id, nm) == 2 && id >= 1 && id <= 32 && to11(nm, n11)) {
                struct stat sb;
                snprintf(path, sizeof path, "%s/%s", hostdir, nm);
                if (stat(path, &sb) || !S_ISDIR(sb.st_mode)) continue;
                memcpy(fldname[id - 1], n11, 11); fldname[id - 1][11] = 0;
                snprintf(fldhost[id - 1], 256, "%s", nm);
            }
        fclose(fp);
    }
    if ((d = opendir(hostdir))) {               /* subfolders not listed yet */
        while ((e = readdir(d))) {
            struct stat sb;
            int known = 0;
            if (e->d_name[0] == '.' || !to11(e->d_name, n11) || n11[8] != ' ') continue;
            snprintf(path, sizeof path, "%s/%s", hostdir, e->d_name);
            if (stat(path, &sb) || !S_ISDIR(sb.st_mode)) continue;
            for (i = 0; i < 32; i++) if (fldname[i][0] && !memcmp(fldname[i], n11, 11)) known = 1;
            if (known) continue;
            for (i = 0; i < 32 && fldname[i][0]; i++) ;
            if (i == 32) break;
            memcpy(fldname[i], n11, 11); fldname[i][11] = 0;
            snprintf(fldhost[i], 256, "%s", e->d_name);
        }
        closedir(d);
    }
    savefolders();
    setop(0);
}

static int findfolder(u16 a)                    /* 11-byte name -> ID, 0 */
{
    int i;
    for (i = 0; i < 32; i++)
        if (fldname[i][0] && !memcmp(fldname[i], mem[0] + a, 11)) return i + 1;
    return 0;
}

/* Metadata the host file system cannot hold: the directory's type byte
   and load address.  Kept in memory and in .sbcemu in the host folder. */
struct meta { char name[12]; int type; int fla; int fld; };
static struct meta metas[512];
static int nmeta, metadirty;

static int ext_type(const char *n11)
{
    const char *e = n11 + 8;
    if (!memcmp(e, "COM", 3)) return 1;
    if (!memcmp(e, "EXE", 3)) return 2;
    if (!memcmp(e, "TXT", 3)) return 3;
    if (!memcmp(e, "BAS", 3)) return 4;
    if (!memcmp(e, "PRO", 3)) return 5;
    return 0;
}

/* BDOS GETTYPE: what MAKFIL stamps on a new file */
static int make_type(const char *n11)
{
    const char *e = n11 + 8;
    if (!memcmp(e, "COM", 3)) return 1;
    if (!memcmp(e, "BAS", 3)) return 4;
    if (!memcmp(e, "TXT", 3)) return 3;
    return 0;
}

static struct meta *findmeta(const char *n11, int create)
{
    int i;
    for (i = 0; i < nmeta; i++)
        if (metas[i].fld == opfld && !memcmp(metas[i].name, n11, 11)) return &metas[i];
    if (!create || nmeta >= 512) return NULL;
    memcpy(metas[nmeta].name, n11, 11);
    metas[nmeta].fld = opfld;
    metas[nmeta].name[11] = 0;
    metas[nmeta].type = ext_type(n11);
    metas[nmeta].fla = 0x1000;          /* what XMODEM stamps by default */
    return &metas[nmeta++];
}

static void dropmeta(const char *n11)
{
    struct meta *m = findmeta(n11, 0);
    if (m) { *m = metas[--nmeta]; metadirty = 1; }
}

static void metapath(char *buf, size_t n) { snprintf(buf, n, "%s/.sbcemu", hostdir); }

static void loadmeta(void)
{
    char path[1024], line[128], nm[32];
    int t, f;
    FILE *fp;
    metapath(path, sizeof path);
    if (!(fp = fopen(path, "r"))) return;
    while (fgets(line, sizeof line, fp))
        if (sscanf(line, "%31s %d %x", nm, &t, &f) == 3) {
            struct meta *m;
            char n11[12], *q = nm;
            int i, fd = 0;
            if (strchr(nm, '/')) { fd = atoi(nm); q = strchr(nm, '/') + 1; }
            if (strlen(q) != 11) continue;
            for (i = 0; i < 11; i++) n11[i] = q[i] == '_' ? ' ' : q[i];
            opfld = fd;
            m = findmeta(n11, 1);
            if (m) { m->type = t; m->fla = f; }
        }
    opfld = 0;
    fclose(fp);
}

static void savemeta(void)
{
    char path[1024];
    FILE *fp;
    int i, j;
    if (!metadirty) return;
    metapath(path, sizeof path);
    if (!(fp = fopen(path, "w"))) return;
    fprintf(fp, "# sbcemu directory metadata: name type load-address\n");
    for (i = 0; i < nmeta; i++) {
        if (metas[i].fld) fprintf(fp, "%d/", metas[i].fld);
        for (j = 0; j < 11; j++) fputc(metas[i].name[j] == ' ' ? '_' : metas[i].name[j], fp);
        fprintf(fp, " %d %04X\n", metas[i].type, metas[i].fla);
    }
    fclose(fp);
    metadirty = 0;
}

/* host name -> 11-byte FCB name; 0 if it is not a valid 8.3 name */
static int to11(const char *host, char *n11)
{
    const char *dot = strrchr(host, '.');
    size_t bl = dot ? (size_t)(dot - host) : strlen(host);
    size_t el = dot ? strlen(dot + 1) : 0;
    size_t i;
    if (bl == 0 || bl > 8 || el > 3 || host[0] == '.') return 0;
    memset(n11, ' ', 11);
    for (i = 0; i < bl; i++) {
        if (!isalnum((u8)host[i]) && !strchr("_-$#!~", host[i])) return 0;
        n11[i] = (char)toupper((u8)host[i]);
    }
    for (i = 0; i < el; i++) {
        if (!isalnum((u8)dot[1 + i]) && !strchr("_-$#!~", dot[1 + i])) return 0;
        n11[8 + i] = (char)toupper((u8)dot[1 + i]);
    }
    return 1;
}

static void from11(const char *n11, char *out)     /* "NAME.EXT" */
{
    int i, k = 0;
    for (i = 0; i < 8 && n11[i] != ' '; i++) out[k++] = n11[i];
    if (n11[8] != ' ') {
        out[k++] = '.';
        for (i = 8; i < 11 && n11[i] != ' '; i++) out[k++] = n11[i];
    }
    out[k] = 0;
}

static int match11(const char *pat, const char *n11)
{
    int i;
    for (i = 0; i < 11; i++)
        if (pat[i] != '?' && pat[i] != n11[i]) return 0;
    return 1;
}

/* the directory, rebuilt from the host folder by SEARCH1 */
static char (*dirnames)[12];
static char (*hostnames)[256];
static int ndir, dircap, dirpos;

static void scandir_host(void)
{
    DIR *d = opendir(curdir);
    struct dirent *e;
    char n11[12];
    ndir = 0;
    if (!d) return;
    while ((e = readdir(d))) {
        char p[1024];
        struct stat sb;
        if (!to11(e->d_name, n11)) continue;
        snprintf(p, sizeof p, "%s/%s", curdir, e->d_name);
        if (stat(p, &sb) || !S_ISREG(sb.st_mode)) continue;
        if (ndir == dircap) {
            dircap = dircap ? dircap * 2 : 64;
            dirnames = realloc(dirnames, dircap * sizeof *dirnames);
            hostnames = realloc(hostnames, dircap * sizeof *hostnames);
        }
        memcpy(dirnames[ndir], n11, 11);
        dirnames[ndir][11] = 0;
        snprintf(hostnames[ndir], 256, "%s", e->d_name);
        ndir++;
    }
    closedir(d);
}

/* host path of an existing file named n11 (case-insensitive), or NULL */
static const char *hostpath(const char *n11)
{
    static char p[1024];
    int i;
    scandir_host();
    for (i = 0; i < ndir; i++)
        if (!memcmp(dirnames[i], n11, 11)) {
            snprintf(p, sizeof p, "%s/%s", curdir, hostnames[i]);
            return p;
        }
    return NULL;
}

static long hostsize(const char *p)
{
    struct stat sb;
    return stat(p, &sb) ? -1 : (long)sb.st_size;
}

static void fcbname(u16 fcb, char *n11)
{
    int i;
    for (i = 0; i < 11; i++) n11[i] = (char)FRB((u16)(fcb + i));
    n11[11] = 0;
}

/* fill a 32-byte directory entry for host file i at addr */
static void mkentry(u16 addr, int i)
{
    char p[1024];
    long sz;
    struct meta *m = findmeta(dirnames[i], 1);
    int k;
    snprintf(p, sizeof p, "%s/%s", curdir, hostnames[i]);
    sz = hostsize(p);
    for (k = 0; k < 32; k++) FWB((u16)(addr + k), 0);
    for (k = 0; k < 11; k++) FWB((u16)(addr + k), (u8)dirnames[i][k]);
    FWB((u16)(addr + F_FTY), (u8)m->type);
    FWW((u16)(addr + F_FSB), (u16)(8 + i));
    FWW((u16)(addr + F_FSZ), (u16)((sz + SECT - 1) / SECT));
    FWW((u16)(addr + F_FLA), (u16)m->fla);
    FWB((u16)(addr + F_FLD), (u8)opfld);
}

static int search(u16 fcb, int first)
{
    char pat[12];
    fcbname(fcb, pat);
    if (first) { scandir_host(); dirpos = 0; }
    for (; dirpos < ndir; dirpos++)
        if (match11(pat, dirnames[dirpos])) {
            mkentry(DIRENT, dirpos);
            dirpos++;
            return 1;
        }
    return 0;
}

static int rwsector(const char *n11, unsigned rec, int write)
{
    const char *p = hostpath(n11);
    FILE *fp;
    u8 buf[SECT];
    size_t got;
    int i;
    if (!p) return -1;
    if (!(fp = fopen(p, write ? "r+b" : "rb"))) return -1;
    if (write) {
        long sz = hostsize(p);
        for (i = 0; i < SECT; i++) buf[i] = FRB((u16)(dma + i));
        if ((long)rec * SECT > sz) {            /* never leave a hole */
            fseek(fp, 0, SEEK_END);
            while (ftell(fp) < (long)rec * SECT) fputc(0x1A, fp);
        }
        fseek(fp, (long)rec * SECT, SEEK_SET);
        got = fwrite(buf, 1, SECT, fp);
        fclose(fp);
        return got == SECT ? 0 : -1;
    }
    memset(buf, 0x1A, SECT);                    /* XMODEM-style ^Z pad */
    fseek(fp, (long)rec * SECT, SEEK_SET);
    got = fread(buf, 1, SECT, fp);
    fclose(fp);
    if (got == 0) return -1;
    for (i = 0; i < SECT; i++) FWB((u16)(dma + i), buf[i]);
    return 0;
}

static u16 bdos(u16 fn, u16 arg)
{
    char n11[12], p[1024];
    const char *hp;
    struct meta *m;
    u16 fcb = arg, crn, fsz;
    long sz;
    int i;

    switch (fn) {
    case 15: case 17: case 18: case 19: case 35:
        setop(fcbfld(fcb, 0));
        break;
    case 16: case 20: case 21: case 33: case 34:
        setop(fcbfld(fcb, 1));
        break;
    case 22: case 23:
        setop(cfld);
        break;
    default:
        setop(0);
    }
    switch (fn) {
    case 0:                                     /* warm boot */
        running = 0;
        return 0;
    case 1:                                     /* console in */
        return (u16)conin();
    case 2:                                     /* console out */
        conout(arg & 0xFF);
        return (u16)((arg & 0xFF) << 8);       /* MCONOUT: char in R1's MSB */
    case 6:                                     /* direct console I/O */
        if ((arg >> 8) == 0xFF) return (u16)conin();
        conout(arg & 0xFF);
        return REG(1);
    case 14:                                    /* select disk */
        return 0;
    case 15:                                    /* open */
        fcbname(fcb, n11);
        if (!search(fcb, 1)) return 0xFFFF;
        for (i = F_FTY; i < 32; i++) FWB((u16)(fcb + i), FRB((u16)(DIRENT + i)));
        FWB((u16)(fcb + 19), (u8)(0x80 | opfld));
        FWW((u16)(fcb + F_CBN), 0);
        FWW((u16)(fcb + F_RELR), 0);
        FWW((u16)(fcb + F_RELB), 0);
        FWW((u16)(fcb + F_CRN), 0);
        return 0;
    case 16:                                    /* close */
        fcbname(fcb, n11);
        if (!(hp = hostpath(n11))) return 0xFFFF;
        m = findmeta(n11, 1);
        m->type = FRB((u16)(fcb + F_FTY));
        m->fla = FRW((u16)(fcb + F_FLA));
        metadirty = 1;
        fsz = FRW((u16)(fcb + F_FSZ));
        sz = hostsize(hp);
        if (fsz && (long)fsz * SECT < sz) {     /* RECLAIM truncates */
            if (truncate(hp, (off_t)fsz * SECT)) return 0xFFFF;
        }
        return 0;
    case 17:                                    /* search first */
    case 18:                                    /* search next */
        if (search(fcb, fn == 17)) { SETREG(3, DIRENT); return 0; }
        SETREG(3, 0);
        return 0xFFFF;
    case 19:                                    /* erase (first match) */
        if (!search(fcb, 1)) return 0xFFFF;
        snprintf(p, sizeof p, "%s/%s", curdir, hostnames[dirpos - 1]);
        dropmeta(dirnames[dirpos - 1]);
        return remove(p) ? 0xFFFF : 0;
    case 20:                                    /* read sequential */
    case 33:                                    /* read random */
        fcbname(fcb, n11);
        if (fn == 33 && FRW((u16)(fcb + F_RELB))) return 0xFFFF;
        crn = FRW((u16)(fcb + (fn == 20 ? F_CRN : F_RELR)));
        if (crn >= FRW((u16)(fcb + F_FSZ))) return 0xFFFF;
        if (rwsector(n11, crn, 0)) return 0xFFFF;
        if (fn == 20) FWW((u16)(fcb + F_CRN), (u16)(crn + 1));
        return 0;
    case 21:                                    /* write sequential */
    case 34:                                    /* write random */
        fcbname(fcb, n11);
        if (fn == 34 && FRW((u16)(fcb + F_RELB))) return 0xFFFF;
        crn = FRW((u16)(fcb + (fn == 21 ? F_CRN : F_RELR)));
        fsz = FRW((u16)(fcb + F_FSZ));
        if (crn > fsz) return 0xFFFF;
        if (rwsector(n11, crn, 1)) return 0xFFFF;
        if (crn + 1 > fsz) FWW((u16)(fcb + F_FSZ), (u16)(crn + 1));
        if (fn == 21) FWW((u16)(fcb + F_CRN), (u16)(crn + 1));
        return 0;
    case 22:                                    /* make */
        fcbname(fcb, n11);
        if ((hp = hostpath(n11))) {             /* the BDOS would make a  */
            snprintf(p, sizeof p, "%s", hp);    /* second entry; a host  */
        } else {                                /* folder cannot, so the  */
            char nm[16];                        /* old file is replaced   */
            from11(n11, nm);
            snprintf(p, sizeof p, "%s/%s", curdir, nm);
        }
        {
            FILE *fp = fopen(p, "wb");
            if (!fp) return 0xFFFF;
            fclose(fp);
        }
        for (i = F_FTY; i < 32; i++) FWB((u16)(fcb + i), 0);
        FWB((u16)(fcb + F_FTY), (u8)make_type(n11));
        FWW((u16)(fcb + F_FSB), 8);
        FWB((u16)(fcb + 19), (u8)(0x80 | opfld));
        m = findmeta(n11, 1);
        m->type = make_type(n11);
        m->fla = 0;
        metadirty = 1;
        return 0;
    case 23: {                                  /* rename: new name at +18 */
        char nn[12], newp[1024], nm[16];
        fcbname(fcb, n11);
        for (i = 0; i < 11; i++) nn[i] = (char)FRB((u16)(fcb + 18 + i));
        nn[11] = 0;
        if (!(hp = hostpath(n11))) return 0xFFFF;
        snprintf(p, sizeof p, "%s", hp);
        from11(nn, nm);
        snprintf(newp, sizeof newp, "%s/%s", curdir, nm);
        if (rename(p, newp)) return 0xFFFF;
        m = findmeta(n11, 0);
        if (m) { memcpy(m->name, nn, 11); metadirty = 1; }
        return 0;
    }
    case 25:                                    /* current disk */
        return 0;
    case 26:                                    /* set DMA */
        dma = arg;
        return REG(1);
    case 27:                                    /* free KB */
        return 16000;
    case 35:                                    /* file size */
        if (!search(fcb, 1)) return 0xFFFF;
        FWW((u16)(fcb + F_RELB), 0);
        FWW((u16)(fcb + F_RELR), FRW(DIRENT + F_FSZ));
        return 0;
    case 36:                                    /* set relative record */
        FWW((u16)(fcb + F_RELB), 0);
        FWW((u16)(fcb + F_RELR), FRW((u16)(fcb + F_CRN)));
        return REG(1);
    case 42:                                    /* change folder */
        if (FRB(fcb) == ' ') { cfld = 0; return 0; }
        if (!(i = findfolder(fcb))) return 0xFFFF;
        cfld = i;
        return 0;
    case 41: {                                  /* make folder */
        char nm[16];
        if (findfolder(fcb)) return 0xFFFF;
        for (i = 0; i < 32 && fldname[i][0]; i++) ;
        if (i == 32) return 0xFFFF;
        memcpy(fldname[i], mem[0] + fcb, 11); fldname[i][11] = 0;
        from11(fldname[i], nm);
        snprintf(fldhost[i], 256, "%s", nm);
        snprintf(p, sizeof p, "%s/%s", hostdir, nm);
        if (mkdir(p, 0777)) { fldname[i][0] = 0; return 0xFFFF; }
        savefolders();
        return 0;
    }
    case 28: {                                  /* remove folder */
        if (!(i = findfolder(fcb)) || i == cfld) return 0xFFFF;
        snprintf(p, sizeof p, "%s/%s", hostdir, fldhost[i - 1]);
        if (rmdir(p)) return 0xFFFF;
        fldname[i - 1][0] = 0;
        savefolders();
        return 0;
    }
    case 29:                                    /* list folder slot */
        i = FRB(fcb);
        if (i >= 32) return 0xFFFF;
        FWB(fcb, (u8)(fldname[i][0] ? i + 1 : 0));
        {
            int k;
            for (k = 0; k < 11; k++) FWB((u16)(fcb + 1 + k), (u8)(fldname[i][0] ? fldname[i][k] : ' '));
        }
        return (u16)(fldname[i][0] ? i + 1 : 0);
    default:
        return 0xFFFF;
    }
}

/* ------------------------------------------------------------------ */
/* Monitor XOPs (DISC_MONITOR_V55F.A99)                                */
/* ------------------------------------------------------------------ */

static void whex(u16 v)
{
    static const char hx[] = "0123456789ABCDEF";
    int i;
    for (i = 12; i >= 0; i -= 4) conout(hx[(v >> i) & 15]);
}

static void xop(int n, u16 a)
{
    u16 sp, p;
    int c;

    if (realmon && n <= 9) {
        /* the monitor's own handler: a genuine XOP context switch.  On
           the 99105 XOP entry clears ST7-ST11, so the handler runs with
           PSEL (ST >0080) off and sees page 0 throughout. */
        u16 owp = WP, opc = PC, ost = ST;
        WP = FRW((u16)(0x40 + 4 * n));
        PC = FRW((u16)(0x42 + 4 * n));
        setst((u16)((ost & ~0x01F0) | 0x0200));
        SETREG(11, a);
        SETREG(13, owp);
        SETREG(14, opc);
        SETREG(15, ost);
        return;
    }

    switch (n) {
    case 0: setst(ST & 0xFE7F); break;          /* PSEL_DIS */
    case 1: setst(ST | PSELBIT); break;         /* PSEL_EN  */
    case 2:                                     /* PSEL by caller R9 */
        setst(REG(9) ? (ST | PSELBIT) : (ST & 0xFE7F));
        break;
    case 3: break;
    case 4:                                     /* PUSHREG Rn: R0..Rn */
        sp = FRW((u16)(WP + 20));
        for (p = WP; (int16_t)p <= (int16_t)a; p += 2) {
            sp -= 2;
            FWW(sp, FRW(p));
        }
        FWW((u16)(WP + 20), sp);
        break;
    case 5:                                     /* POPREG Rn: Rn..R0 */
        sp = FRW((u16)(WP + 20));
        p = a;
        do {
            FWW(p, FRW(sp));
            sp += 2;
            p -= 2;
        } while (p >= WP && p != 0xFFFE);
        FWW((u16)(WP + 20), sp);
        break;
    case 6:                                     /* CALL */
        sp = (u16)(FRW((u16)(WP + 20)) - 2);
        FWW(sp, PC);
        FWW((u16)(WP + 20), sp);
        PC = a;
        break;
    case 7:                                     /* RET */
        sp = FRW((u16)(WP + 20));
        PC = FRW(sp);
        FWW((u16)(WP + 20), (u16)(sp + 2));
        break;
    case 8:                                     /* PUSH */
        sp = (u16)(FRW((u16)(WP + 20)) - 2);
        FWW(sp, FRW(a));
        FWW((u16)(WP + 20), sp);
        break;
    case 9:                                     /* POP */
        sp = FRW((u16)(WP + 20));
        FWW(a, FRW(sp));
        FWW((u16)(WP + 20), (u16)(sp + 2));
        break;
    case 10: whex(FRW(a)); break;               /* WHEX */
    case 11: {                                  /* RHEX */
        u16 v = 0;
        for (;;) {
            c = conin();
            conout(c);
            c = toupper(c);
            if (c >= '0' && c <= '9') v = (u16)(v << 4 | (c - '0'));
            else if (c >= 'A' && c <= 'F') v = (u16)(v << 4 | (c - 'A' + 10));
            else break;
        }
        FWW(a, v);
        break;
    }
    case 12: conout(FRB(a)); break;             /* WRITE */
    case 13:                                    /* READ */
        FWW(a, 0);
        FWB(a, (u8)conin());
        break;
    case 14:                                    /* MESG */
        while ((c = FRB(a++))) conout(c);
        break;
    case 15:                                    /* DEBUG */
        fflush(stdout);
        fprintf(stderr, "\nDEBUG ");
        for (p = a; FRB(p) && p < a + 10; p++) fputc(FRB(p), stderr);
        fprintf(stderr, " SP=%04X\n", REG(10));
        dumpregs(stderr);
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Instruction execution                                               */
/* ------------------------------------------------------------------ */

static int warned99k;

static void note99k(const char *name)
{
    if (warned99k++ < 8)
        fprintf(stderr, "sbcemu: note: %s executed at >%04X\n", name, (u16)(PC - 2));
}

static void execute(u16 op);

static void fmt1(u16 op)
{
    int Td = (op >> 10) & 3, D = (op >> 6) & 15, Ts = (op >> 4) & 3, S = op & 15;
    int byte = (op & 0x1000) != 0;
    int code = op >> 13;            /* 2 SZC 3 S 4 C 5 A 6 MOV 7 SOC */
    u16 sa = ea(Ts, S, byte ? 1 : 2);
    u16 da;

    if (byte) {
        u8 s = RB(sa), d, r;
        da = ea(Td, D, 1);
        switch (code) {
        case 2: r = (u8)(RB(da) & ~s); cmpzb(r); WB(da, r); break;
        case 3: d = RB(da); WB(da, sub8(d, s)); break;
        case 4: cmp8(s, RB(da)); break;
        case 5: d = RB(da); WB(da, add8(d, s)); break;
        case 6: cmpzb(s); WB(da, s); break;
        default: r = (u8)(RB(da) | s); cmpzb(r); WB(da, r); break;
        }
    } else {
        u16 s = RW(sa), d, r;
        da = ea(Td, D, 2);
        switch (code) {
        case 2: r = (u16)(RW(da) & ~s); cmpz(r); WW(da, r); break;
        case 3: d = RW(da); WW(da, sub16(d, s)); break;
        case 4: cmp16(s, RW(da)); break;
        case 5: d = RW(da); WW(da, add16(d, s)); break;
        case 6: cmpz(s); WW(da, s); break;
        default: r = (u16)(RW(da) | s); cmpz(r); WW(da, r); break;
        }
    }
}

static void fmt3(u16 op)
{
    int code = (op >> 10) & 7, D = (op >> 6) & 15, Ts = (op >> 4) & 3, S = op & 15;
    u16 a, s, d, r;
    u32 v;
    int n, i;

    switch (code) {
    case 0:                                     /* COC */
        s = RW(ea(Ts, S, 2)); d = REG(D);
        ST &= ~EQB; if ((s & d) == s) ST |= EQB;
        break;
    case 1:                                     /* CZC */
        s = RW(ea(Ts, S, 2)); d = REG(D);
        ST &= ~EQB; if ((s & d) == 0) ST |= EQB;
        break;
    case 2:                                     /* XOR */
        s = RW(ea(Ts, S, 2)); r = REG(D) ^ s; cmpz(r); SETREG(D, r);
        break;
    case 3:                                     /* XOP */
        a = ea(Ts, S, 2);
        xop(D, a);
        break;
    case 4:                                     /* LDCR */
        n = D ? D : 16;
        a = ea(Ts, S, n <= 8 ? 1 : 2);
        if (n <= 8) { v = RB(a); cmpzb((u8)v); }
        else { v = RW(a); cmpz((u16)v); }
        ldcr((u16)((REG(12) >> 1) & 0x7FFF), v, n);
        break;
    case 5:                                     /* STCR */
        n = D ? D : 16;
        a = ea(Ts, S, n <= 8 ? 1 : 2);
        {   u16 base = (u16)((REG(12) >> 1) & 0x7FFF);
            v = stcr(base, n);
            /* the map registers sit on the byte-wide parallel CRU: STCR
               of any width up to 8 returns the whole page byte */
            if (!(base >= CRU_MAP && base < CRU_MAP + 16) && n < 16) v &= (1u << n) - 1;
        }
        if (n <= 8) { WB(a, (u8)v); cmpzb((u8)v); }
        else { WW(a, (u16)v); cmpz((u16)v); }
        break;
    case 6:                                     /* MPY */
        s = RW(ea(Ts, S, 2));
        v = (u32)s * REG(D);
        SETREG(D, v >> 16);
        SETREG(D + 1, v);
        break;
    default:                                    /* DIV */
        s = RW(ea(Ts, S, 2));
        d = REG(D);
        if (s <= d) { ST |= OVB; break; }
        ST &= ~OVB;
        v = (u32)d << 16 | REG(D + 1);
        SETREG(D, v / s);
        SETREG(D + 1, v % s);
        break;
    }
    (void)i;
}

static int cond(int c)
{
    switch (c) {
    case 0x0: return 1;                                         /* JMP */
    case 0x1: return !(ST & (AGT | EQB));                       /* JLT */
    case 0x2: return !(ST & LGT) || (ST & EQB);                 /* JLE */
    case 0x3: return (ST & EQB) != 0;                           /* JEQ */
    case 0x4: return (ST & (LGT | EQB)) != 0;                   /* JHE */
    case 0x5: return (ST & AGT) != 0;                           /* JGT */
    case 0x6: return !(ST & EQB);                               /* JNE */
    case 0x7: return !(ST & CYB);                               /* JNC */
    case 0x8: return (ST & CYB) != 0;                           /* JOC */
    case 0x9: return !(ST & OVB);                               /* JNO */
    case 0xA: return !(ST & (LGT | EQB));                       /* JL  */
    case 0xB: return (ST & LGT) && !(ST & EQB);                 /* JH  */
    default:  return (ST & OPB) != 0;                           /* JOP */
    }
}

static void shift(u16 op)
{
    int code = (op >> 8) & 3, n = (op >> 4) & 15, W = op & 15, i;
    u16 v = REG(W), last = 0, sign;
    if (n == 0) { n = REG(0) & 15; if (n == 0) n = 16; }
    ST &= ~(CYB | OVB);
    switch (code) {
    case 0:                                     /* SRA */
        for (i = 0; i < n; i++) { last = v & 1; v = (u16)((int16_t)v >> 1); }
        break;
    case 1:                                     /* SRL */
        for (i = 0; i < n; i++) { last = v & 1; v >>= 1; }
        break;
    case 2:                                     /* SLA */
        sign = v & 0x8000;
        for (i = 0; i < n; i++) {
            last = (v >> 15) & 1;
            v <<= 1;
            if ((v & 0x8000) != sign) ST |= OVB;
        }
        break;
    default:                                    /* SRC */
        for (i = 0; i < n; i++) { last = v & 1; v = (u16)(v >> 1 | last << 15); }
        break;
    }
    if (last) ST |= CYB;
    cmpz(v);
    SETREG(W, v);
}

static void fmt6(u16 op)
{
    int code = (op >> 6) & 15, Ts = (op >> 4) & 3, S = op & 15;
    u16 a, v, r, oWP, oPC, oST;

    switch (code) {
    case 0x0:                                   /* BLWP */
        a = ea(Ts, S, 2);
        oWP = WP; oPC = PC; oST = ST;
        WP = RW(a);
        PC = RW((u16)(a + 2));
        SETREG(13, oWP); SETREG(14, oPC); SETREG(15, oST);
        break;
    case 0x1: PC = ea(Ts, S, 2); break;         /* B */
    case 0x2:                                   /* X */
        a = ea(Ts, S, 2);
        execute(RW(a));
        break;
    case 0x3: WW(ea(Ts, S, 2), 0); break;       /* CLR */
    case 0x4:                                   /* NEG */
        a = ea(Ts, S, 2); v = RW(a);
        r = sub16(0, v);
        WW(a, r);
        break;
    case 0x5:                                   /* INV */
        a = ea(Ts, S, 2); r = (u16)~RW(a); cmpz(r); WW(a, r);
        break;
    case 0x6: a = ea(Ts, S, 2); WW(a, add16(RW(a), 1)); break;   /* INC  */
    case 0x7: a = ea(Ts, S, 2); WW(a, add16(RW(a), 2)); break;   /* INCT */
    case 0x8: a = ea(Ts, S, 2); WW(a, sub16(RW(a), 1)); break;   /* DEC  */
    case 0x9: a = ea(Ts, S, 2); WW(a, sub16(RW(a), 2)); break;   /* DECT */
    case 0xA:                                   /* BL */
        a = ea(Ts, S, 2);
        SETREG(11, PC);
        PC = a;
        break;
    case 0xB:                                   /* SWPB */
        a = ea(Ts, S, 2); v = RW(a); WW(a, (u16)(v << 8 | v >> 8));
        break;
    case 0xC: WW(ea(Ts, S, 2), 0xFFFF); break;  /* SETO */
    case 0xD:                                   /* ABS */
        a = ea(Ts, S, 2); v = RW(a);
        ST &= ~(OVB | CYB);
        cmpz(v);
        if (v == 0x8000) ST |= OVB;
        if (v & 0x8000) WW(a, (u16)-v);
        break;
    default:                                    /* LDS / LDD */
        ea(Ts, S, 2);
        note99k(code == 0xE ? "LDS (ignored)" : "LDD (ignored)");
        break;
    }
}

static void fmt8(u16 op)
{
    int code = (op >> 5) & 15, W = op & 15;
    u16 v;
    switch (code) {
    case 0x0: v = fetch(); SETREG(W, v); cmpz(v); break;                 /* LI */
    case 0x1: v = fetch(); SETREG(W, add16(REG(W), v)); break;           /* AI */
    case 0x2: v = (u16)(fetch() & REG(W)); SETREG(W, v); cmpz(v); break; /* ANDI */
    case 0x3: v = (u16)(fetch() | REG(W)); SETREG(W, v); cmpz(v); break; /* ORI */
    case 0x4: v = fetch(); cmp16(REG(W), v); break;                      /* CI */
    case 0x5: SETREG(W, WP); break;                                      /* STWP */
    case 0x6: SETREG(W, ST); break;                                      /* STST */
    case 0x7: WP = fetch(); break;                                       /* LWPI */
    case 0x8: v = fetch(); setst((u16)((ST & ~15) | (v & 15))); break;   /* LIMI */
    case 0xA: die("IDLE", (u16)(PC - 2)); break;
    case 0xB: setst(ST & ~15); break;                                    /* RSET */
    case 0xC:                                                            /* RTWP */
        PC = REG(14);
        setst(REG(15));
        WP = REG(13);
        break;
    case 0xD: case 0xE: case 0xF: break;                     /* CKON CKOF LREX */
    default: die("illegal opcode", (u16)(PC - 2)); break;
    }
}

/* 32-bit operand helpers for AM / SM / SLAM / SRAM */
static u32 rd32(u16 a) { return (u32)RW(a) << 16 | RW((u16)(a + 2)); }
static void wr32(u16 a, u32 v) { WW(a, (u16)(v >> 16)); WW((u16)(a + 2), (u16)v); }
static void cmpz32(u32 v)
{
    ST &= ~(LGT | AGT | EQB);
    if (v == 0) ST |= EQB;
    else { ST |= LGT; if (!(v & 0x80000000u)) ST |= AGT; }
}

static void fmt99k(u16 op)
{
    u16 w2, a, sa, da;
    u32 s, d, r;
    int n, i;

    if ((op & 0xFFF0) == 0x0080) { setst(REG(op & 15)); return; }       /* LST */
    if ((op & 0xFFF0) == 0x0090) { WP = REG(op & 15); return; }         /* LWP */
    if ((op & 0xFFF0) == 0x00B0) {                                       /* BLSK */
        u16 t = fetch(), sp = (u16)(REG(op & 15) - 2);
        WW(sp, PC);
        SETREG(op & 15, sp);
        PC = t;
        return;
    }
    if ((op & 0xFFC0) == 0x0140) {                                       /* BIND */
        PC = RW(ea((op >> 4) & 3, op & 15, 2));
        return;
    }
    if ((op & 0xFFC0) == 0x0180) {                                       /* DIVS */
        int32_t dv = (int32_t)((u32)REG(0) << 16 | REG(1));
        int16_t sv = (int16_t)RW(ea((op >> 4) & 3, op & 15, 2));
        int32_t q;
        if (sv == 0) { ST |= OVB; return; }
        q = dv / sv;
        if (q < -32768 || q > 32767) { ST |= OVB; return; }
        ST &= ~OVB;
        SETREG(0, (u16)q);
        SETREG(1, (u16)(dv % sv));
        cmpz((u16)q);
        return;
    }
    if ((op & 0xFFC0) == 0x01C0) {                                       /* MPYS */
        int32_t p = (int32_t)(int16_t)REG(0) * (int16_t)RW(ea((op >> 4) & 3, op & 15, 2));
        SETREG(0, (u16)((u32)p >> 16));
        SETREG(1, (u16)p);
        cmpz32((u32)p);
        return;
    }
    if (op == 0x002A || op == 0x0029) {                                  /* AM / SM */
        w2 = fetch();
        sa = ea((w2 >> 4) & 3, w2 & 15, 4);
        s = rd32(sa);
        da = ea((w2 >> 10) & 3, (w2 >> 6) & 15, 4);
        d = rd32(da);
        r = op == 0x002A ? d + s : d - s;
        ST &= ~(CYB | OVB);
        if (op == 0x002A ? (r < d) : (d >= s)) ST |= CYB;
        if (op == 0x002A ? (~(d ^ s) & (d ^ r) & 0x80000000u)
                         : ((d ^ s) & (d ^ r) & 0x80000000u)) ST |= OVB;
        cmpz32(r);
        wr32(da, r);
        return;
    }
    if (op == 0x001C || op == 0x001D) {                                  /* SRAM / SLAM */
        w2 = fetch();
        n = (w2 >> 6) & 15;
        if (n == 0) { n = REG(0) & 15; if (n == 0) n = 16; }
        a = ea((w2 >> 4) & 3, w2 & 15, 4);
        d = rd32(a);
        ST &= ~(CYB | OVB);
        for (i = 0; i < n; i++) {
            if (op == 0x001D) {
                u32 sg = d & 0x80000000u;
                if (d & 0x80000000u) ST |= CYB; else ST &= ~CYB;
                d <<= 1;
                if ((d & 0x80000000u) != sg) ST |= OVB;
            } else {
                if (d & 1) ST |= CYB; else ST &= ~CYB;
                d = (u32)((int32_t)d >> 1);
            }
        }
        cmpz32(d);
        wr32(a, d);
        return;
    }
    die("unsupported opcode", (u16)(PC - 2));
}

static void bittest(u16 op)                                 /* TMB TCMB TSMB */
{
    u16 w2 = fetch(), a, v, bit;
    int pos = (w2 >> 6) & 15;
    a = ea((w2 >> 4) & 3, w2 & 15, 2);
    v = RW(a);
    bit = (u16)(0x8000 >> pos);
    ST &= ~EQB;
    if (v & bit) ST |= EQB;
    if (op == 0x0C0A) WW(a, v & ~bit);
    else if (op == 0x0C0B) WW(a, v | bit);
}

static void execute(u16 op)
{
    if (op >= 0x4000) { fmt1(op); return; }
    if (op >= 0x2000) { fmt3(op); return; }
    if (op >= 0x1000) {
        int c = (op >> 8) & 15;
        int8_t disp = (int8_t)(op & 0xFF);
        if (c <= 0xC) {
            if (cond(c)) PC = (u16)(PC + 2 * disp);
        } else {
            u16 bitaddr = (u16)(((REG(12) >> 1) + disp) & 0x7FFF);
            if (c == 0xF) {                     /* TB */
                ST &= ~EQB;
                if (stcr(bitaddr, 1) & 1) ST |= EQB;
            }
            else if (uart_on) uart_bit(bitaddr, c == 0xD);   /* SBO / SBZ */
        }
        return;
    }
    if (op >= 0x0C00) {
        if (op >= 0x0C09 && op <= 0x0C0B) { bittest(op); return; }
        die("illegal opcode", (u16)(PC - 2));
        return;
    }
    if (op >= 0x0800) { shift(op); return; }
    if (op >= 0x0400) { fmt6(op); return; }
    if (op >= 0x0200) { fmt8(op); return; }
    fmt99k(op);
}

/* ------------------------------------------------------------------ */
/* Disassembly-free trace                                              */
/* ------------------------------------------------------------------ */

static void tracestep(void)
{
    fprintf(stderr, "%04X: %04X  WP=%04X ST=%04X R0-4 %04X %04X %04X %04X %04X SP=%04X\n",
            PC, RW(PC), WP, ST, REG(0), REG(1), REG(2), REG(3), REG(4), REG(10));
}

/* ------------------------------------------------------------------ */
/* Shell: command line, loaders, launch                                */
/* ------------------------------------------------------------------ */

#define CMDLINE  0x0250
#define CMDL_PTR 0x00A0
#define CMDL_SIZE 0x00A2
#define BUFF_PTR 0x00A4
#define FCB_PTR  0x00AC
#define COMM_BUF 0x0300
#define COMM_FCB 0x0280
#define WORKSP   0x0230
#define STACKP   0x0FFE

static void common_init(void)
{
    /* SHELL_PTR: B @RGATE   BDOS_PTR: B @BGATE  (SHELLV65 INIT) */
    FWW(0x0080, 0x0460); FWW(0x0082, 0x02F0);
    FWW(0x0084, 0x0460); FWW(0x0086, 0x02F6);
    FWW(CMDL_PTR, CMDLINE);
    FWW(BUFF_PTR, COMM_BUF);
    FWW(FCB_PTR, COMM_FCB);
    dma = COMM_BUF;
    if (realmon) {
        int k;
        for (k = 0; k < 64; k++) FWB((u16)(0x40 + k), FRB((u16)(xoptab + k)));
    }
}

static u8 *slurp(const char *path, long *len)
{
    FILE *fp = fopen(path, "rb");
    u8 *b;
    long n;
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    n = (n + SECT - 1) / SECT * SECT;           /* the BDOS reads records */
    b = malloc(n ? n : 1);
    memset(b, 0x1A, n);
    if (n && fread(b, 1, n, fp) == 0) { free(b); fclose(fp); return NULL; }
    fclose(fp);
    *len = n;
    return b;
}

static int load_exe(const u8 *b, long len, u16 *entry)
{
    long off = 0;
    u16 ldfree = 0x1000, ldlimit = 0xC000, launch = 0;
    int first = 1, s;

    for (s = 0; s < 16; s++) mapreg[s] = 0;
    for (;;) {
        u16 next, page, start, size;
        u32 end;
        long i;
        if (off + 8 > len) { fprintf(stderr, "sbcemu: EXE chain runs past end of file\n"); return -1; }
        next  = (u16)(b[off] << 8 | b[off + 1]);
        page  = (u16)(b[off + 2] << 8 | b[off + 3]);
        start = (u16)(b[off + 4] << 8 | b[off + 5]);
        size  = (u16)(b[off + 6] << 8 | b[off + 7]);
        end = (u32)start + size;
        if (start >= 0xC000 || end > 0xC000) {
            fprintf(stderr, "--EXE block overlaps shell memory\n");
            return -1;
        }
        if (off + 8 + size > len) { fprintf(stderr, "sbcemu: EXE block runs past end of file\n"); return -1; }
        if (page == 0) { if (end > ldfree) ldfree = (u16)end; }
        else {
            if ((start & 0xF000) < ldlimit) ldlimit = start & 0xF000;
            mapreg[start >> 12] = (u8)(page & 15);
        }
        if (first) { launch = start; first = 0; }
        for (i = 0; i < size; i++)              /* the loader copies with */
            mem[page ? (page & 15) : 0][(u16)(start + i)] = b[off + 8 + i];  /* PSEL on */
        if (next == 0) break;
        off += next;
    }
    FWW(FREEMEM, ldfree);
    FWW(MEMLIMIT, ldlimit);
    *entry = launch;
    return 0;
}

static clock_t t0;
static void runloop(void)
{
    running = 1;
    fault = 0;
    icount = 0;
    t0 = clock();
    while (running) {
        if (PC < 0x0300 || PC >= 0xE000) {
            u16 at = PC;
            if (!shellmode && (at == 0x0080 || at == 0x02F0)) { running = 0; break; }      /* exit */
            if (at == 0x0084 || at == 0x02F6 || at == 0xE000) {            /* BDOS */
                u16 r, sp, fn = REG(2), arg = REG(3);
                char bn[12] = "";
                if (btrace && fn >= 15 && fn != 26 && arg < 0xFFF0) fcbname(arg, bn);
                r = bdos(fn, arg);
                if (uart_on && fn >= 15 && fn <= 22) t_off += t_bdos;   /* the disk takes time */
                if (btrace && fn > 2)
                    fprintf(stderr, "BDOS %2u %04X %-11s CRN=%u RELR=%u FSZ=%u -> %04X\n", fn, arg, bn,
                            FRW((u16)(arg + F_CRN)), FRW((u16)(arg + F_RELR)), FRW((u16)(arg + F_FSZ)), r);
                /* The real BDOS runs in the caller's workspace and leaves
                   R0, R2-R8, R11 and R12 as its own code left them (R9,
                   the frame pointer, and R10 survive); only
                   R1 (and R3 from SEARCH) mean anything.  Scribble on the
                   rest so code that keeps a value in a register across a
                   call that can reach the BDOS fails here as it does on
                   the board.  -k keeps them instead. */
                if (!keepregs && fn != 1 && fn != 2 && fn != 6) {   /* console: monitor only */
                    static const int junk[] = { 0, 2, 4, 5, 6, 7, 8, 11, 12 };
                    unsigned q;
                    for (q = 0; q < sizeof junk / sizeof junk[0]; q++)
                        SETREG(junk[q], 0xDEAD ^ (u16)(q * 0x1111) ^ (u16)icount);
                    if (!(fn == 17 || fn == 18)) SETREG(3, 0xBEEF ^ (u16)icount);
                }
                SETREG(1, r);
                if (!running) break;
                sp = FRW((u16)(WP + 20));
                PC = FRW(sp);
                FWW((u16)(WP + 20), (u16)(sp + 2));
                if (at != 0xE000) setst(ST | PSELBIT);   /* BGATE ends PSEL_EN */
                continue;
            }
            if (at >= 0xE000 && !(realmon && at >= 0xF000)) { die("program entered the BDOS/monitor", at); break; }
        }
        if (trace) tracestep();
        execute(fetch());
        if (++icount >= ilimit) { die("instruction limit reached", PC); break; }
    }
}

static int run_command(const char *line)
{
    char cmd[80], name[16], n11[12], path[1024];
    const char *exts[] = { "COM", "EXE", "PRO" };
    const char *hp = NULL;
    struct meta *m;
    u8 *img;
    long len;
    int i, k, type;
    u16 entry;

    /* the shell upper-cases what is typed */
    for (i = 0; line[i] && i < 78; i++) cmd[i] = (char)toupper((u8)line[i]);
    cmd[i] = 0;
    if (strlen(cmd) + 2 > 64) {
        fprintf(stderr, "sbcemu: command line longer than the shell's 64 characters\n");
        return 1;
    }
    for (k = 0; cmd[k] > ' ' && k < 8; k++) name[k] = cmd[k];
    name[k] = 0;
    if (cmd[k] > ' ') { fprintf(stderr, "sbcemu: bad command name\n"); return 1; }

    for (i = 0; i < 3 && !hp; i++) {
        memset(n11, ' ', 11);
        memcpy(n11, name, strlen(name));
        memcpy(n11 + 8, exts[i], 3);
        n11[11] = 0;
        hp = hostpath(n11);
    }
    if (!hp) { fprintf(stderr, "%s?\n", name); return 1; }
    snprintf(path, sizeof path, "%s", hp);
    m = findmeta(n11, 1);
    type = m->type;
    if (!(img = slurp(path, &len))) { fprintf(stderr, "sbcemu: cannot read %s\n", path); return 1; }

    /* command line as GODOCMD leaves it: the text, CR, NUL, with a
       count that includes the CR (OUTCHAR echoes CR as CR LF and hands
       back LF, so R4 is one past the CR).  IOLIB's _setargs blanks the
       byte at count-1, i.e. the CR. */
    k = (int)strlen(cmd);
    for (i = 0; i < k; i++) FWB((u16)(CMDLINE + i), (u8)cmd[i]);
    FWB((u16)(CMDLINE + k), 0x0D);
    FWB((u16)(CMDLINE + k + 1), 0);
    FWW(CMDL_SIZE, (u16)(k + 1));
    FWB(CMDLINE - 1, 0);
    common_init();

    WP = WORKSP;
    ST = 0;
    remap();
    if (type == 2) {                            /* paged EXE */
        if (load_exe(img, len, &entry)) { free(img); return 1; }
    } else if (type == 1 || type == 0) {        /* flat COM */
        u16 at = (u16)(m->fla ? m->fla : 0x0500);
        for (i = 0; i < 16; i++) mapreg[i] = 0;
        for (i = 0; i < len; i++) mem[0][(u16)(at + i)] = img[i];
        FWW(FREEMEM, (u16)(at + len));
        mapreg[12] = mapreg[13] = 1;            /* private page for C/D */
        FWW(MEMLIMIT, 0xE000);
        entry = at;
    } else {
        fprintf(stderr, "sbcemu: %s is type %d, not a program\n", path, type);
        free(img);
        return 1;
    }
    free(img);

    SETREG(8, entry);
    SETREG(10, STACKP - 2);
    FWW(STACKP - 2, 0x0080);                    /* GOPROG pushes SHELL_PTR */
    setst(0x0007 | PSELBIT);                    /* LST 7, then PSEL_EN */
    PC = entry;

    runloop();
    fflush(stdout);
    if (stats) {
        double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        fprintf(stderr, "sbcemu: %s: %llu instructions, %.2f s, %.1f M/s\n",
                name, icount, secs, secs > 0 ? icount / secs / 1e6 : 0.0);
    }
    savemeta();
    return fault;
}

/* -H: run the real shell core.  The image is the core as assembled at
   >C000 (raw bytes); it is entered at >C000 as the Disc Monitor's boot
   does, and runs until the console input ends. */
static const char *shellimg;
static int run_shell(void)
{
    u8 *img;
    long len;
    int i;
    if (!(img = slurp(shellimg, &len)) || len > 0x2000) {
        fprintf(stderr, "sbcemu: cannot read shell image %s\n", shellimg);
        return 1;
    }
    shellmode = 1;
    for (i = 0; i < 16; i++) mapreg[i] = 0;
    for (i = 0; i < len; i++) mem[0][0xC000 + i] = img[i];
    free(img);
    WP = 0x0230;
    ST = 0;
    remap();
    PC = 0xC000;
    runloop();
    fflush(stdout);
    if (stats) fprintf(stderr, "sbcemu: shell: %llu instructions\n", icount);
    savemeta();
    return fault;
}

int main(int argc, char **argv)
{
    int i, rc = 0;

    for (i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) hostdir = argv[++i];
        else if (!strcmp(argv[i], "-m") && i + 1 < argc) ilimit = strtoull(argv[++i], 0, 10) * 1000000ULL;
        else if (!strcmp(argv[i], "-r")) keepcr = 1;
        else if (!strcmp(argv[i], "-s")) stats = 1;
        else if (!strcmp(argv[i], "-t")) trace = 1;
        else if (!strcmp(argv[i], "-b")) btrace = 1;
        else if (!strcmp(argv[i], "-k")) keepregs = 1;
        else if (!strcmp(argv[i], "-H") && i + 1 < argc) shellimg = argv[++i];
        else if (!strcmp(argv[i], "-M") && i + 1 < argc) {
            FILE *mf = fopen(argv[++i], "rb");
            int k, t;
            if (!mf || fread(mem[0] + 0xF000, 1, 0x1000, mf) != 0x1000) {
                fprintf(stderr, "sbcemu: cannot read monitor image %s\n", argv[i]);
                return 2;
            }
            fclose(mf);
            /* find XOPTAB: sixteen (WP, PC) pairs, WP = >0130 + 16*n */
            for (t = 0xF000; t < 0xFFC0; t += 2) {
                for (k = 0; k < 16; k++)
                    if (FRW((u16)(t + 4 * k)) != 0x0130 + 16 * k || FRW((u16)(t + 4 * k + 2)) < 0xF000) break;
                if (k == 16) break;
            }
            if (t >= 0xFFC0) { fprintf(stderr, "sbcemu: no XOP table in %s\n", argv[i]); return 2; }
            xoptab = (u16)t;
            realmon = 1;
        }
        else if ((!strcmp(argv[i], "-x") || !strcmp(argv[i], "-X")) && i + 1 < argc) {
            FILE *xf = fopen(argv[i + 1], "rb");
            if (!xf) { fprintf(stderr, "sbcemu: cannot read %s\n", argv[i + 1]); return 2; }
            fseek(xf, 0, SEEK_END); xs_len = ftell(xf); fseek(xf, 0, SEEK_SET);
            xs_data = malloc(xs_len ? xs_len : 1);
            if (fread(xs_data, 1, xs_len, xf) != (size_t)xs_len) { fclose(xf); return 2; }
            fclose(xf);
            xs_1k = argv[i][1] == 'X';
            xs_nblk = (int)((xs_len + (xs_1k ? 1023 : 127)) / (xs_1k ? 1024 : 128));
            if (!xs_nblk) xs_nblk = 1;
            uart_on = 1;
            i++;
        }
        else if (!strcmp(argv[i], "-C") && i + 1 < argc) t_ins = atof(argv[++i]);
        else if (!strcmp(argv[i], "-S") && i + 1 < argc) xs_start = atof(argv[++i]) * 1000.0;
        else if (!strcmp(argv[i], "-K")) xs_nocrc = 1;
        else if (!strcmp(argv[i], "-T") && i + 1 < argc) xs_turn = atof(argv[++i]) * 1000.0;
        else if (!strcmp(argv[i], "-E") && i + 1 < argc) xs_corrupt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-u") && i + 1 < argc) fillseed = (unsigned)strtoul(argv[++i], 0, 0) | 1;
        else { fprintf(stderr, "sbcemu: unknown option %s\n", argv[i]); return 2; }
    }
    if (i >= argc && !shellimg) {
        fprintf(stderr, "usage: sbcemu [-d dir] [-m Minstr] [-r] [-s] [-t] [-b] [-k] [-M monitor.img] [-u seed] [-x|-X file [-C us] [-S ms] [-T ms] [-K] [-E blk]] \"COMMAND ARGS\" ...\n       sbcemu [options] -H shell.img < keys\n");
        return 2;
    }
    if (fillseed) {
        u32 x = fillseed;
        int pg, k;
        for (pg = 0; pg < 16; pg++)
            for (k = 0; k < 65536; k++) {
                x ^= x << 13; x ^= x >> 17; x ^= x << 5;
                mem[pg][k] = (u8)x;
            }
    }
    loadfolders();
    loadmeta();
    if (shellimg) { rc = run_shell(); savefolders(); return rc; }
    for (; i < argc; i++)
        if (run_command(argv[i])) { rc = 1; break; }
    savemeta();
    if (uart_on) {
        static const char *st[] = { "never started", "stopped waiting for an answer", "stopped after EOT", "done", "aborted" };
        fprintf(stderr, "xmodem sender: %s; %ld blocks of %d, %d sent, %ld resent (%ld NAK, %ld C), %ld overruns, %.2f s\n",
                st[xs_state], (long)xs_nblk, xs_1k ? 1024 : 128, (int)xs_sent, xs_resent, xs_naks, xs_cs, xs_overrun, now_us() / 1e6);
    }
    return rc;
}
