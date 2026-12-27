/*
** DECLTEST.C -- SBC_SMALLC99 ANSI function definitions, const,
** static and enum
**
** Runtime regression in the style of PTRTEST.C: every check is
** numbered and compares a computed value with the known answer.
**
** Expected final lines:
**
**     tests: 60  passed: 60  failed: 0
**     ALL DECLARATION TESTS PASSED
**
** Covers: ANSI headers with return types and typed parameters, (void),
** prototypes before use, a header split over lines, K&R definitions in
** the same file; const and volatile accepted anywhere; file-scope
** static variables and functions; static locals (counters, arrays,
** initialisers, same name in two functions, nested block); enum
** constants (implicit and explicit values, negative, trailing comma,
** use in array sizes, case labels and later enums), enum variables and
** enum parameters.
*/

extern int putchar();

int tests, passed, failed;

/* ---------- K&R helpers, unchanged style ---------- */

nl()
{
    putchar(13);
    putchar(10);
}

pstr(s)
char *s;
{
    while (*s) putchar(*s++);
}

pnum(n)
int n;
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n >= 10) pnum(n / 10);
    putchar('0' + n % 10);
}

expect(id, got, want)
int id, got, want;
{
    tests++;
    if (got == want) {
        passed++;
    } else {
        failed++;
        pstr("FAIL ");
        pnum(id);
        pstr(": got ");
        pnum(got);
        pstr(" want ");
        pnum(want);
        nl();
    }
}

/* ---------- enum ---------- */

enum color { RED, GREEN, BLUE };
enum {
    FIVE = 5,
    SIX,
    TEN = 10,
    ELEVEN,
    MINUS = -3,
    NEXT,
};
enum size { SMALL = 2,
    LARGE = SMALL * 4 };

enum color gcol;
int table[BLUE + 1];

/* ---------- const, volatile ---------- */

const int K = 7;
const char *msg = "const";
volatile int vol;
char * const cp = "xyz";

/* ---------- file-scope static ---------- */

static int sg = 11;
static int sarr[3] = { 4, 5, 6 };

static int twice(int x)
{
    return x + x;
}

static half(x)
int x;
{
    return x / 2;
}

/* ---------- ANSI definitions ---------- */

int later(int x);               /* prototype: defined further down */
int none(void);

int add(int a, int b)
{
    return a + b;
}

int sub3(int a, int b, int c)
{
    return a - b - c;           /* parameter order must survive */
}

char *skip(char *s)
{
    return s + 1;
}

unsigned umax(unsigned a, unsigned b)
{
    if (a > b) return a;
    return b;
}

void fill(char *p, int n, char c)
{
    while (n--) *p++ = c;
}

int upper(char c)
{
    if (c >= 'a' && c <= 'z') return c - 32;
    return c;
}

int clen(const char *s)
{
    int n;
    n = 0;
    while (*s++) n++;
    return n;
}

int split(int a,
          int b)
{
    return a * b;
}

int isblue(enum color c)
{
    return c == BLUE;
}

int vsum(void *p, int n)
{
    char *q;
    int s;
    q = p;
    s = 0;
    while (n--) s = s + *q++;
    return s;
}

struct pt { int x; int y; };

int ptsum(struct pt *p)
{
    return p->x + p->y;
}

krold(a, b)                     /* K&R, after ANSI ones */
int a;
char *b;
{
    return a + *b;
}

/* ---------- static locals ---------- */

int counter()
{
    static int n;               /* zero to start */
    n++;
    return n;
}

int counter2(void)
{
    static int n = 100;         /* same name, different object */
    n = n + 10;
    return n;
}

int pick(int i)
{
    static int vals[4] = { 10, 20, 30, 40 };
    return vals[i];
}

int lastc(char c)
{
    static char prev;
    int r;
    r = prev;
    prev = c;
    return r;
}

int nested(int i)
{
    int r;
    r = 0;
    if (i) {
        static int deep = 3;
        deep++;
        r = deep;
    }
    return r;
}

char *keep(char *s)
{
    static char *saved;
    char *r;
    r = saved;
    saved = s;
    return r;
}

/* ---------- tests ---------- */

t_enum()
{
    enum color c;
    enum { LOCAL = 42 };

    expect(1, RED, 0);
    expect(2, GREEN, 1);
    expect(3, BLUE, 2);
    expect(4, FIVE, 5);
    expect(5, SIX, 6);
    expect(6, TEN, 10);
    expect(7, ELEVEN, 11);
    expect(8, MINUS, -3);
    expect(9, NEXT, -2);
    expect(10, LARGE, 8);
    expect(11, sizeof(table), 6);
    c = GREEN;
    expect(12, c, 1);
    gcol = BLUE;
    expect(13, gcol, 2);
    expect(14, isblue(gcol), 1);
    expect(15, isblue(RED), 0);
    expect(16, LOCAL, 42);
    switch (c) {
    case RED:   expect(17, 0, 1); break;
    case GREEN: expect(17, 1, 1); break;
    default:    expect(17, 2, 1); break;
    }
}

t_const()
{
    const int lk;
    volatile int lv;

    lk = 3;
    expect(18, K, 7);
    expect(19, clen(msg), 5);
    expect(20, *cp, 'x');
    lv = lk + 1;
    expect(21, lv, 4);
    vol = 9;
    expect(22, vol, 9);
}

t_ansi()
{
    char buf[6];
    struct pt p;

    expect(23, add(3, 4), 7);
    expect(24, sub3(20, 5, 3), 12);
    expect(25, *skip("abc"), 'b');
    expect(26, umax(40000, 3) == 40000, 1);
    fill(buf, 5, 'q');
    buf[5] = 0;
    expect(27, clen(buf), 5);
    expect(28, buf[4], 'q');
    expect(29, upper('m'), 'M');
    expect(30, upper('M'), 'M');
    expect(31, split(6, 7), 42);
    expect(32, later(5), 15);
    expect(33, none(), 99);
    expect(34, vsum("\001\002\003", 3), 6);
    p.x = 4;
    p.y = 9;
    expect(35, ptsum(&p), 13);
    expect(36, krold(1, "A"), 66);
    expect(37, twice(21), 42);
    expect(38, half(42), 21);
}

t_static()
{
    char *s;

    expect(39, sg, 11);
    sg = 12;
    expect(40, sg, 12);
    expect(41, sarr[0] + sarr[1] + sarr[2], 15);
    expect(42, counter(), 1);
    expect(43, counter(), 2);
    expect(44, counter(), 3);
    expect(45, counter2(), 110);
    expect(46, counter2(), 120);
    expect(47, counter(), 4);
    expect(48, pick(0), 10);
    expect(49, pick(3), 40);
    expect(50, lastc('a'), 0);
    expect(51, lastc('b'), 'a');
    expect(52, lastc('c'), 'b');
    expect(53, nested(0), 0);
    expect(54, nested(1), 4);
    expect(55, nested(1), 5);
    s = keep("one");
    expect(56, s == 0, 1);
    s = keep("two");
    expect(57, *s, 'o');
    s = keep("three");
    expect(58, *s, 't');
    expect(59, sizeof(table) / sizeof(int), 3);
    table[BLUE] = 77;
    expect(60, table[2], 77);
}

int later(int x)
{
    return x * 3;
}

int none(void)
{
    return 99;
}

main()
{
    t_enum();
    t_const();
    t_ansi();
    t_static();

    nl();
    pstr("tests: ");
    pnum(tests);
    pstr("  passed: ");
    pnum(passed);
    pstr("  failed: ");
    pnum(failed);
    nl();

    if (failed == 0) pstr("ALL DECLARATION TESTS PASSED");
    else pstr("*** DECLARATION FAILURES ***");
    nl();

    return failed;
}
