#asm
	AORG 9000H
#endasm

/*
** CC_STMT_R.C -- page 2 of OVL_STMT (resident-headroom recovery)
**
** These seven page-independent statement leaves originally moved out of
** CC_STMT when that single 4KB page overflowed.  OVL_STMT is now a
** two-page overlay: CC_STMT stays at >8000 and this module occupies
** >9000.  Both pages are mapped together, so calls between them remain
** ordinary direct calls while removing this module from scarce resident RAM.
**
** Each function calls only common/resident services -- never a CC_STMT
** sibling -- which is what makes this second page safe. Bodies are
** UNCHANGED from the blessed M30/M31 overlay originals: pure
** relocation, zero p-code differences, every golden log valid.
**
** Callers (statement, doreturn, dofor, doswitch in OVL_STMT) reach
** these as clean EXTs. Do NOT add "extern" declarations for them
** in overlay sources -- see the CC_EXPR header for why that binds
** a local stub instead.
*/

#define YES      1
#define NO       0

#define IDENT    0
#define TYPE     1
#define OFFSET   5
#define LABEL    0

#define WQSIZ    3
#define WQSP     0
#define WQLOOP   1
#define WQEXIT   2

#define ADDSP    2
#define JMPm    40
#define LABm    41

#define BYTE_   10
#define BYTEr0  12
#define WORD_   37

#define BPW      2
#define NAMESIZE 16
#define ARRAY    2
#define POINTER  3
#define CHR      4
#define UCHR     5
#define INT      8
#define UINT     9
#define STATIC   2

extern int ch;
extern int usexpr;
extern int nogo;
extern int noloc;
extern int swactive;
extern int *wqptr;

extern int nch;

extern char *line;
extern char *lptr;
extern char *cptr;
extern char *locptr;
extern char *glbptr;
extern char ssname[];

/*
** ==== M32d: switch machinery state DEFINED here ====
**
** Moved from CC_DATA when the 368 bytes pushed CC_DATA to 4338 --
** past its 4KB module cap (spec 2.5). The rebuilt link99 did not
** FATAL on that: it applied a bogus AORG SETLC fixup (base=1000,
** 0x100 bytes short) that mangled CC_DATA's initialized data --
** op[]/op2[]/usexpr/declared loaded as zeros, which is what broke
** the M32 first run (missing ADD12; phantom pretest ADDSP). This
** module is the conceptual home anyway: it is the statement
** services module, and this is statement state.
**
** The switch state now lives in OVL_STMT page 2.  R_CEXPR/R_EXPRVAL
** restore the complete OVL_STMT row before returning, so the physical
** page (and its state) survives temporary expression-overlay mappings.
**
** swstab holds (label,value) int pairs: 90 cases = 180 ints = 360
** bytes = baseline SWTABSZ (90*SWSIZ) BYTES, allocated statically
** instead of baseline's calloc(SWTABSZ, 1).
**
** BOUND FIX (same class as the slast bug noted in CC_CODEGEN):
** baseline sets swend = swnext+(SWTABSZ-SWSIZ), which in scaled
** int-pointer arithmetic lands 712 bytes into a 360-byte
** allocation, so its "too many cases" check can never fire before
** memory past the table is destroyed. statement() initialises the
** corrected bound once per compile: swend = swstab + 178, the last
** valid pair start. Do NOT "restore" the baseline expression.
*/
int swdefault;
int *swnext;
int *swend;
int swstab[180];

/*
** Compile one comma-separated expression list. CCC1 doexpr(),
** including the use/usexpr contract. usexpr stays resident data;
** expression() below is the resident bridge shim (R_EXPRVAL).
*/
doexpr(use) int use;
{
    int cnst;
    int val;
    int *before;
    int *start;

    usexpr = use;

    while(1) {
        setstage(&before, &start);
        expression(&cnst, &val);
        clearstage(before, start);

        if(ch != ',')
            break;

        bump(1);
    }

    usexpr = YES;
}

/*
** break restores the compiler stack to loop-entry depth, then
** jumps to the innermost active exit label. CCC1 dobreak().
*/
dobreak()
{
    int *ptr;

    ptr = readwhile(wqptr);
    if(ptr == 0)
        return;

    gen(ADDSP, ptr[WQSP]);
    gen(JMPm, ptr[WQEXIT]);
}

/*
** continue searches backward for the nearest context with a
** nonzero loop label, compatible with switch entries whose WQLOOP
** is zero. CCC1 docont().
*/
docont()
{
    int *ptr;

    ptr = wqptr;

    while(1) {
        ptr = readwhile(ptr);

        if(ptr == 0)
            return;

        if(ptr[WQLOOP])
            break;
    }

    gen(ADDSP, ptr[WQSP]);
    gen(JMPm, ptr[WQLOOP]);
}

/*
** Compile a goto. CCC1 dogoto(). The historical restriction is
** retained: once goto is used, noloc prevents later block-local
** declarations; nogo (set by statement() from declared) rejects
** goto after block-locals have made stack restoration ambiguous.
*/
dogoto()
{
    if(nogo > 0)
        error("not allowed with block-locals");
    else
        noloc = 1;

    if(symname(ssname))
        gen(JMPm, addlabel(NO));
    else
        error("bad label");

    ns();
}

/*
** Recognize and define a named label. CCC1 dolabel(). When the
** character after the identifier is not ':', bump() restores the
** scanner so the token parses normally as an expression statement.
*/
dolabel()
{
    char *savelptr;

    blanks();
    savelptr = lptr;

    if(symname(ssname)) {
        if(gch() == ':') {
            gen(LABm, addlabel(YES));
            return 1;
        }

        bump(savelptr - lptr);
    }

    return 0;
}

/*
** Find or create one function-local label symbol. CCC1 addlabel(),
** including its use of the resident cptr rather than a local.
** TYPE doubles as the defined flag for LABEL entries.
*/
addlabel(def) int def;
{
    if(cptr = findloc(ssname)) {
        if(cptr[IDENT] != LABEL)
            error("not a label");
        else if(def) {
            if(cptr[TYPE])
                error("duplicate label");
            else
                cptr[TYPE] = YES;
        }
    }
    else
        cptr = addsym(ssname, LABEL, def, 0, getlabel(),
                      &locptr, LABEL);

    return getint(cptr + OFFSET, 2);
}

/*
** Compile the default label. CCC1 dodefault().
*/
dodefault()
{
    if(swactive) {
        if(swdefault)
            error("multiple defaults");
    }
    else
        error("not in switch");

    need(":");
    gen(LABm, swdefault = getlabel());
}

/*
** Decimal digits of n at p, NUL-terminated.  Returns the end.
*/
putdec(n, p) int n; char *p;
{
    char d[7];
    int k;

    if(n < 0) {
        *p++ = '-';
        n = -n;
    }
    k = 0;
    do {
        d[k++] = n % 10 + '0';
        n = n / 10;
    } while(n);
    while(k) *p++ = d[--k];
    *p = 0;
    return p;
}

/*
** enum [tag] { NAME [= constant], ... }   -- after "enum".
**
** Each enumerator becomes a macro, "#define NAME value", through the
** preprocessor's own dodefine() (R_DEFINE) on a one-line buffer, so
** later lines see the value exactly as a #define.  The tag is
** accepted and ignored; enum objects are declared as int by the
** caller.  Limitations: an enumerator is visible from the NEXT
** source line, and enumerators are file-wide even inside a function.
** Reached as R_ENUM from CC_DECL and directly from statement().
*/
doenum()
{
    char tag[NAMESIZE], buf[NAMESIZE+8];
    char *sline, *slptr, *p;
    int v, k;

    symname(tag);
    if(match("{") == 0) return;
    v = 0;
    while(1) {
        if(match("}")) return;          /* allows a trailing comma */
        if(symname(ssname) == 0) {
            illname();
            return;
        }
        if(match("="))
            R_CEXPR(&v);
        p = buf;
        k = 0;
        while(*p = ssname[k++]) ++p;
        *p++ = ' ';
        putdec(v, p);
        sline = line;
        slptr = lptr;
        line = buf;
        bump(0);
        R_DEFINE();
        line = sline;
        lptr = slptr - 1;
        bump(1);
        ++v;
        if(match(",") == 0) {
            need("}");
            return;
        }
    }
}

/*
** static locals -- after "static" inside a function.
**
** The object is an ordinary global with a private name, _S<n>, so it
** keeps its value between calls; its data is emitted in line, behind
** a jump.  The local name is an alias: a local-table entry of class
** STATIC whose OFFSET holds the global entry, which primary() follows.
** Initialisers: constants, or { constants } for arrays.
*/
dostatic()
{
    int t, k, t2, id, sz, es, v, lab;
    char *g, mname[10];

    if(amatch("char", 4)) t = CHR;
    else if(amatch("unsigned", 8)) {
        if(amatch("char", 4)) t = UCHR;
        else {
            amatch("int", 3);
            t = UINT;
        }
    }
    else if(amatch("struct", 6)) t = R_STRUCT(0, 1);
    else if(amatch("union", 5))  t = R_STRUCT(1, 1);
    else if(amatch("enum", 4)) {
        doenum();
        t = INT;
    }
    else {
        amatch("int", 3);
        t = INT;
    }

    lab = getlabel();
    gen(JMPm, lab);                     /* data in the code: skip it */
    while(1) {
        if(endst()) break;
        k = t;
        decl(&k, ARRAY, &id, &sz);
        if(id == ARRAY) {               /* further [..]: rows */
            t2 = R_STRUCT(2, k);
            if(t2 != k) sz = sz / elsize(k) * elsize(t2);
            k = t2;
        }
        mname[0] = '_';
        mname[1] = 'S';
        putdec(getlabel(), mname + 2);
        g = addsym(mname, id, k, sz, 0, &glbptr, STATIC);
        addsym(ssname, id, k, sz, g, &locptr, STATIC);

        es = BPW;
        if(id != POINTER && elsize(k) == 1) es = 1;
        pstr(mname);                    /* (outname is the file name) */
        if(match("=")) {
            if(match("{")) {
                while(sz >= es) {
                    R_CEXPR(&v);
                    sdata(v, es);
                    sz -= es;
                    if(match(",") == 0) break;
                }
                need("}");
            }
            else {
                R_CEXPR(&v);
                sdata(v, es);
                sz -= es;
            }
        }
        if(sz > 0) gen(BYTEr0, sz);
        pstr("\tEVEN");
        pnl();
        if(match(",") == 0) break;
    }
    gen(LABm, lab);
}

sdata(v, es) int v, es;
{
    if(es == 1) gen(BYTE_, 0);
    else        gen(WORD_, 0);
    pdec(v);
    pnl();
}

/*
** Errors for CC_STMT_X (segment A), whose strings CLI would unmap.
*/
initerr(n) int n;
{
    if(n == 1) error("not allowed in switch");
    else if(n == 2) error("not allowed with goto");
    else if(n == 3) error("must declare first in block");
    else error("can't initialise");
}
