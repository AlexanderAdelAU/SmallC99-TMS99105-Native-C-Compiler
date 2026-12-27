/*
** TYPETEST.C -- SBC_SMALLC99 typedef
**
** Runtime regression in the style of PTRTEST.C: every check is
** numbered and compares a computed value with the known answer.
**
** Expected final lines:
**
**     tests: 41  passed: 41  failed: 0
**     ALL TYPEDEF TESTS PASSED
**
** Covers: typedefs of char, unsigned char, int, unsigned, enum, named
** and anonymous structs and unions, pointers (one and two levels) and
** pointers to structs; typedefs of typedefs; several names in one
** typedef; typedef names in globals, locals, arrays, struct members,
** K&R (also on one line) and ANSI parameters, return types, sizeof, static locals, local
** initialisers and extern declarations; a pointer typedef with several
** declarators; a typedef inside a function.
*/

extern int putchar();

typedef unsigned char BYTE;
typedef unsigned int WORD;
typedef int COUNT, *COUNTP;
typedef char *STR;
typedef char **STRV;
typedef WORD ADDR;
typedef enum { RED, GREEN = 5, BLUE } COLOUR;

typedef struct node {
    int val;
    struct node *next;
} NODE, *NODEP;

typedef struct {
    int x, y;
} POINT;

typedef union {
    WORD w;
    BYTE b[2];
} SPLIT;

typedef struct {
    STR name;
    POINT at;
    BYTE flags;
} ITEM;

int tests, passed, failed;

BYTE gb;
WORD gw;
STR gs, gt;
POINT gpts[3];
NODE nodes[3];
ITEM items[2];
COLOUR gc;

nl()
{
    putchar(13);
    putchar(10);
}

pstr(s)
STR s;
{
    while (*s) putchar(*s++);
}

pnum(n)
COUNT n;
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

COUNT slen(STR s)
{
    STR p = s;

    while (*p) p++;
    return p - s;
}

STR skip(STR s, COUNT n)
{
    return s + n;
}

int sumlist(NODEP p)
{
    COUNT s = 0;

    while (p) {
        s = s + p->val;
        p = p->next;
    }
    return s;
}

int area(POINT *a, POINT *b)
{
    return (b->x - a->x) * (b->y - a->y);
}

int second(a, b) STR a, b; { return *b; }   /* K&R, one line */

COUNT bump(void)
{
    static COUNT n;

    return ++n;
}

int scalars(void)
{
    BYTE b;
    WORD w;
    ADDR a;
    COUNT c;
    COUNTP cp;
    COLOUR col;

    b = 255;
    b = b + 2;
    expect(1, b, 1);
    w = 65535;
    expect(2, w > 30000, 1);
    a = 40000;
    expect(3, a > 30000, 1);
    c = -3;
    cp = &c;
    *cp = *cp * 2;
    expect(4, c, -6);
    col = BLUE;
    expect(5, col, 6);
    expect(6, GREEN, 5);
    gc = RED;
    expect(7, gc, 0);
    expect(8, sizeof(BYTE), 1);
    expect(9, sizeof(WORD), 2);
    expect(10, sizeof(STR), 2);
    expect(11, sizeof(POINT), 4);
    expect(12, sizeof(NODE), 4);
    expect(13, sizeof(SPLIT), 2);
    return 0;
}

int pointers(void)
{
    STR a, b;
    STR words[3];
    STRV v;
    char buf[4];

    a = "abc";
    b = a + 1;
    expect(14, *b, 'b');
    words[0] = "one";
    words[1] = "two";
    words[2] = "three";
    v = words;
    expect(15, v[2][0], 't');
    expect(16, slen(words[2]), 5);
    expect(17, *skip("hello", 4), 'o');
    buf[0] = 'q';
    buf[1] = 0;
    gs = buf;
    gt = gs;
    expect(18, *gt, 'q');
    expect(19, sizeof(words), 6);
    return 0;
}

int structs(void)
{
    NODEP head, p;
    POINT a, b;
    POINT *pp;
    SPLIT s;
    ITEM *it;

    nodes[0].val = 1;
    nodes[0].next = &nodes[1];
    nodes[1].val = 2;
    nodes[1].next = &nodes[2];
    nodes[2].val = 4;
    nodes[2].next = 0;
    head = nodes;
    expect(20, sumlist(head), 7);
    p = head->next;
    expect(21, p->val, 2);
    a.x = 1;
    a.y = 2;
    b.x = 4;
    b.y = 6;
    expect(22, area(&a, &b), 12);
    gpts[2].y = 9;
    pp = &gpts[2];
    expect(23, pp->y, 9);
    s.w = 0x1234;
    expect(24, s.b[0], 0x12);
    expect(25, s.b[1], 0x34);
    items[1].name = "item";
    items[1].at.x = 7;
    items[1].flags = 3;
    it = &items[1];
    expect(26, it->name[1], 't');
    expect(27, it->at.x, 7);
    expect(28, it->flags, 3);
    return 0;
}

int locals(void)
{
    typedef int SMALL;
    SMALL k = 6;
    WORD w = 3, x = w * 2;
    STR m = "xy", n = m + 1;
    POINT q;

    q.x = 10;
    expect(29, k, 6);
    expect(30, x, 6);
    expect(31, *n, 'y');
    expect(32, q.x, 10);
    bump();
    bump();
    expect(33, bump(), 3);
    return 0;
}

int multi(void)
{
    COUNT i, *ip, arr[2];
    NODEP p1, p2;
    COUNTP c1, c2;

    arr[1] = 8;
    ip = &arr[1];
    i = *ip;
    expect(34, i, 8);
    p1 = &nodes[0];
    p2 = p1 + 1;
    expect(35, p2->val, 2);
    c1 = &arr[0];
    c2 = c1 + 1;
    expect(36, *c2, 8);
    expect(37, sizeof(p1), 2);
    expect(38, sizeof(c2), 2);
    expect(39, sizeof(i), 2);
    expect(40, sizeof(arr), 4);
    expect(41, second("a", "b"), 'b');
    return 0;
}

int main(void)
{
    scalars();
    pointers();
    structs();
    locals();
    multi();

    nl();
    pstr("tests: ");
    pnum(tests);
    pstr("  passed: ");
    pnum(passed);
    pstr("  failed: ");
    pnum(failed);
    nl();
    if (failed == 0)
        pstr("ALL TYPEDEF TESTS PASSED");
    else
        pstr("SOME TYPEDEF TESTS FAILED");
    nl();
    return 0;
}
