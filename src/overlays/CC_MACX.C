#asm
	AORG 0A000H
#endasm

/*
** CC_MACX.C -- macros with arguments, page 3 of OVL_PREP
**
** Segment A of the PREP overlay, mapped together with CC_PREP (>8000)
** and CC_MACS (>9000), so all three call one another directly.
**
** A function-like macro is stored in macq as
**     1, nparams+1, body..., 0
** where each use of a parameter in the body is the byte 128+i.  Byte
** 1 never begins an object-like body (white space is skipped first),
** so preprocess() can tell the two kinds apart.
**
** A call NAME(args) is expanded by building the body with the
** argument text substituted, followed by the rest of the source line,
** back in mline; preprocess() then rescans it from the start, so
** macros in the arguments and in the body are expanded too.  A call
** must fit on one line.
**
** Error messages are not written here: CLI (R_ERROR) maps segment A
** while it reports, so a string in this page would be unmapped by
** then.  macerr() in CC_MACS (segment 9) holds them.
*/

#define NEWLINE  10
#define PLINEMAX 255     /* mline/pline hold 256 (CC_SCAN_SYM) */
#define MAXARG    8
#define MAXEXP   32

extern char *line;
extern char *lptr;
extern int ch;
extern char mline[];
extern char macq[];

int macdep;            /* expansions on this line: stops f(x) -> f(x) */
char *macxp;           /* next free byte of macx */
char macx[PLINEMAX + 1];

/*
** #define NAME( -- lptr is at the '('.  Read the parameters, then store
** the body with each parameter replaced by its marker byte.
*/
defargs()
{
    char *ps[MAXARG], *s;
    int pl[MAXARG], n, i, j, len;
    char q;

    gch();
    n = 0;
    while(1) {
        while(white()) gch();
        if(ch == ')') {
            gch();
            break;
        }
        if(alpha(ch) == 0 || n >= MAXARG) {
            macerr(1);
            putmac(0);
            return;
        }
        ps[n] = lptr;
        while(an(ch)) gch();
        pl[n] = lptr - ps[n];
        ++n;
        while(white()) gch();
        if(ch == ',') gch();
        else if(ch != ')') {
            macerr(1);
            putmac(0);
            return;
        }
    }
    putmac(1);
    putmac(n + 1);
    while(white()) gch();
    while(ch) {
        if(ch == '"' || ch == 39) {             /* literal: copied */
            q = ch;
            putmac(gch());
            while(ch && ch != q) {
                if(ch == 92) putmac(gch());
                putmac(gch());
            }
            if(ch) putmac(gch());
        }
        else if(alpha(ch)) {                    /* name: a parameter? */
            s = lptr;
            while(an(ch)) gch();
            len = lptr - s;
            i = 0;
            while(i < n) {
                if(pl[i] == len) {
                    j = 0;
                    while(j < len && ps[i][j] == s[j]) ++j;
                    if(j == len) break;
                }
                ++i;
            }
            if(i < n) putmac(128 + i);
            else while(s < lptr) putmac(*s++);
        }
        else if(ch >= 48 && ch <= 57)                  /* 0x1a is not "a" */
            while(an(ch)) putmac(gch());
        else putmac(gch());
    }
    putmac(0);
}

/*
** preprocess() has just read the name of the function-like macro whose
** text starts at macq[k], and lptr is past it.  If a '(' follows,
** expand the call into mline and return 1; otherwise return 0 and the
** name stays as it is.
*/
macall(k) int k;
{
    char *p, *as[MAXARG], *ae[MAXARG], *a;
    int n, na, d;
    char c;

    if(macq[k] == 127) return tdexp(k);
    p = lptr;
    while(*p == ' ' || *p == 9) ++p;
    if(*p != '(') return 0;
    if(++macdep > MAXEXP) {
        macerr(2);
        return 0;
    }
    n = macq[k + 1] - 1;
    k = k + 2;
    na = d = 0;
    as[0] = ++p;
    while(1) {
        c = *p;
        if(c == 0 || c == NEWLINE) {
            macerr(3);
            return 0;
        }
        if(c == '"' || c == 39) {
            ++p;
            while(*p && *p != c && *p != NEWLINE) {
                if(*p == 92 && p[1]) ++p;
                ++p;
            }
            if(*p == c) ++p;
            continue;
        }
        if(c == '(') ++d;
        else if(d) {
            if(c == ')') --d;
        }
        else if(c == ')' || c == ',') {
            if(na < MAXARG) ae[na] = p;
            ++na;
            if(c == ')') break;
            if(na < MAXARG) as[na] = p + 1;
        }
        ++p;
    }
    ++p;                                /* past the ')' */
    if(n == 0 && na == 1) {             /* F() */
        a = as[0];
        while(a < ae[0] && (*a == ' ' || *a == 9)) ++a;
        if(a == ae[0]) na = 0;
    }
    if(na != n) macerr(4);

    macxp = macx;
    while(c = macq[k++]) {
        if(c & 128) {
            c = c & 127;
            if(c < na && c < MAXARG) {
                a = as[c];
                while(a < ae[c]) mput(*a++);
            }
        }
        else mput(c);
    }
    while(*p) mput(*p++);               /* the rest of the line */
    if(macxp >= macx + PLINEMAX) {
        macerr(5);
        macxp = macx + PLINEMAX - 1;
        *macxp++ = NEWLINE;
    }
    *macxp = 0;

    p = mline;
    a = macx;
    while(*p++ = *a++) ;
    line = mline;
    bump(0);
    return 1;
}

mput(c) char c;
{
    if(macxp < macx + PLINEMAX) *macxp++ = c;
}
