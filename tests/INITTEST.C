/*
** INITTEST.C -- SBC_SMALLC99 local initialisers and macros with
** arguments
**
** Runtime regression in the style of PTRTEST.C: every check is
** numbered and compares a computed value with the known answer.
**
** Expected final lines:
**
**     tests: 50  passed: 50  failed: 0
**     ALL INIT TESTS PASSED
**
** Covers: local initialisers of int, char, unsigned, pointers and
** struct pointers; expressions, calls and earlier locals as values;
** several per declaration, mixed with uninitialised ones; nested
** blocks; loops (re-initialised on each entry); recursion.  Macros with
** arguments: one, two and no parameters, nested calls, macros in the
** arguments and in the body, side-effect counts, parameters that look
** like parts of numbers or strings, a macro name used without '(',
** spaces before '(' and in the argument list, string and character
** arguments containing ',' and ')'.
*/

extern int putchar();

#define SQ(x)        ((x) * (x))
#define MAX(a, b)    ((a) > (b) ? (a) : (b))
#define MIN(a,b)     ((a) < (b) ? (a) : (b))
#define CLAMP(v, lo, hi) MIN(MAX(v, lo), hi)
#define TEN          10
#define TIMES10(n)   ((n) * TEN)
#define ZERO()       0
#define HEXA(a)      (0xa0 + (a))
#define FIRST(s)     (s[0])
#define ADD3(a,b,c)  ((a)+(b)+(c))
#define SWAP(t, x, y) { t = x; x = y; y = t; }
#define STR(a)       "a"

struct pt {
    int x, y;
};

int tests, passed, failed;
int calls;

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
        pstr(", want ");
        pnum(want);
        nl();
    }
}

int next(void)
{
    return ++calls;
}

int twice(int n)
{
    return n + n;
}

int fact(int n)
{
    int r = 1;

    if (n > 1) r = n * fact(n - 1);
    return r;
}

int sum(int n)
{
    int i = 0, s = 0;

    while (i < n) s = s + ++i;
    return s;
}

int strln(char *s)
{
    char *p = s;

    while (*p) p++;
    return p - s;
}

int local_init(void)
{
    int a = 5;
    int b = a * 2, c, d = b + 1;
    char ch = 'A' + 2;
    unsigned u = 40000;
    char *s = "hello";
    int arr[3];
    int *ip = arr;
    struct pt p;
    struct pt *pp = &p;
    int t = twice(a) + 1;

    c = 7;
    arr[0] = 1;
    arr[1] = 2;
    arr[2] = 3;
    pp->x = 8;
    expect(1, a, 5);
    expect(2, b, 10);
    expect(3, c, 7);
    expect(4, d, 11);
    expect(5, ch, 67);
    expect(6, u > 30000, 1);
    expect(7, s[4], 'o');
    expect(8, ip[2], 3);
    expect(9, p.x, 8);
    expect(10, t, 11);
    return 0;
}

int block_init(void)
{
    int total = 0, i;

    for (i = 0; i < 3; i++) {
        int k = i * 10;
        int m = k + 1;

        total = total + m;
    }
    expect(11, total, 33);
    {
        int z = total - 3;

        expect(12, z, 30);
    }
    expect(13, fact(6), 720);
    expect(14, sum(10), 55);
    expect(15, strln("abcdef"), 6);
    calls = 0;
    {
        int n1 = next(), n2 = next();
        int n3 = n1 + n2 + next();

        expect(16, n3, 6);
    }
    return 0;
}

int macros(void)
{
    int i = 3, j = 9, n, t;
    int x = 4;
    char *s = "xyz";

    expect(17, SQ(5), 25);
    expect(18, SQ(i + 1), 16);
    expect(19, MAX(i, j), 9);
    expect(20, MAX(j, i), 9);
    expect(21, MIN(i, j), 3);
    expect(22, CLAMP(50, 0, 20), 20);
    expect(23, CLAMP(-5, 0, 20), 0);
    expect(24, CLAMP(12, 0, 20), 12);
    expect(25, TIMES10(i), 30);
    expect(26, TIMES10(TEN), 100);
    expect(27, ZERO(), 0);
    expect(28, HEXA(1), 161);
    expect(29, FIRST(s), 'x');
    expect(30, ADD3(1, 2, 3), 6);
    expect(31, ADD3(SQ(2), MAX(1, 5), (7)), 16);
    expect(32, MAX (i,j), 9);
    expect(33, MAX( i , j ), 9);
    calls = 0;
    n = SQ(next());
    expect(34, calls, 2);
    SWAP(t, i, j);
    expect(35, i, 9);
    expect(36, j, 3);
    expect(37, MAX(strln("a,b"), 2), 3);
    expect(38, MAX(strln("(x"), 1), 2);
    expect(39, MAX(',', ')'), ',');
    s = STR(1);
    expect(40, s[0], 'a');
    n = SQ(SQ(x));
    expect(41, n, 256);
    expect(42, MAX(MAX(1, 2), MAX(3, MAX(4, 0))), 4);
    expect(43, SQ(x) + SQ(x) + SQ(x) + SQ(x), 64);
    return 0;
}

int SQ = 7;         /* a variable with a macro's name: no '(' after it */

int noparen(void)
{
    expect(44, SQ, 7);
    expect(45, SQ + 1, 8);
    return 0;
}

int mixed(void)
{
    int a = MAX(3, 8);
    int b = SQ(a) - 1;
    char *p = "q";
    int c = *p == 'q';

    expect(46, a, 8);
    expect(47, b, 63);
    expect(48, c, 1);
    expect(49, a == 8 ? MIN(b, 100) : 0, 63);
    expect(50, MAX(a, b) == b, 1);
    return 0;
}

int main(void)
{
    local_init();
    block_init();
    macros();
    noparen();
    mixed();

    nl();
    pstr("tests: ");
    pnum(tests);
    pstr("  passed: ");
    pnum(passed);
    pstr("  failed: ");
    pnum(failed);
    nl();
    if (failed == 0)
        pstr("ALL INIT TESTS PASSED");
    else
        pstr("SOME INIT TESTS FAILED");
    nl();
    return 0;
}
