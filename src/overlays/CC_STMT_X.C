#asm
	AORG 0A000H
#endasm

/*
** CC_STMT_X.C -- local declarations, page 3 of OVL_STMT
**
** Segment A of the STMT overlay, mapped together with CC_STMT (>8000)
** and CC_STMT_R (>9000), so calls among the three are direct.
** declloc() moved here from CC_STMT when local initialisers were added
** and that page filled.  Do not add "extern" declarations for
** functions in the other two pages (see the CC_EXPR header).
*/

#define YES       1
#define NO        0
#define ADDSP     2
#define ARRAY     2
#define POINTER   3
#define AUTOMATIC 1

extern int ch;
extern int nch;
extern int usexpr;
extern int csp;
extern int ncmp;
extern int declared;
extern int nogo;
extern int noloc;
extern int swactive;
extern char *line;
extern char *lptr;
extern char *locptr;
extern char ssname[];

/*
** A local initialiser: "int i = 0;", "char *p = s;".  Called by
** declloc() with lptr at the '='.  The block's stack is allocated
** now (one ADDSP for everything declared so far), so the value can be
** computed and stored; declared restarts from 0 and later declarations
** in the block still work.  The text from the variable's name is then
** parsed as the assignment "name = expr", stopping at ',' or ';'.
** Arrays and structs cannot be initialised this way.
*/
locinit(id, t) int id, t;
{
    char *p;
    int cnst, val, *before, *start;

    p = lptr;
    while(p > line && p[-1] == ' ') --p;
    while(p > line && an(p[-1])) --p;
    if(id == ARRAY || (t & 0xC2) == 2 && id != POINTER || alpha(*p) == 0) {
        initerr(0);   /* CC_STMT_R: no strings in segment A */
        while(ch && ch != ';') gch();
        return;
    }
    if(ncmp > 1 && declared) nogo = declared;
    gen(ADDSP, csp - declared);
    declared = 0;
    lptr = p - 1;
    bump(1);
    usexpr = NO;
    setstage(&before, &start);
    expression(&cnst, &val);
    clearstage(before, start);
    usexpr = YES;
}

/*
** Declare local variables. CCC1 declloc().  Moved here from
** CC_STMT (same overlay) when local initialisers filled that page.
**
** Never moves the stack: accumulates declared and records each
** symbol's offset as csp - declared, computed BEFORE csp moves.
** statement() emits the one ADDSP later.
**
** aid is ARRAY: an unsized "[]" is an error for a local, where
** doargs() passes POINTER because an array argument decays.
*/
declloc(type) int type;
{
    int id, sz, alloc, t, t2;

    if(swactive)     initerr(1);
    if(noloc)        initerr(2);
    if(declared < 0) initerr(3);

    while(1) {
        if(endst()) return;

        t = type;               /* per declarator: char *a, b; */
        decl(&t, ARRAY, &id, &sz);
        if(id == ARRAY) {       /* further [..]: rows (CC_STRD) */
            t2 = R_STRUCT(2, t);
            if(t2 != t) sz = sz / elsize(t) * elsize(t2);
            t = t2;
        }

        /* TMS ABI: sz is the C object size and must remain exact so
        ** sizeof(local) sees the logical size.  alloc is the physical
        ** stack slot, rounded to a whole word so SP and every
        ** FP-relative object address remain even.  A scalar char thus
        ** has sizeof 1 but occupies a 2-byte local stack slot; char[3]
        ** has sizeof 3 but occupies 4 bytes of stack.
        */
        alloc = sz;
        if(alloc & 1) ++alloc;

        declared += alloc;
        addsym(ssname, id, t, sz, csp - declared,
               &locptr, AUTOMATIC);
        if(ch == '=' && nch != '=')
            locinit(id, t);     /* CC_STMT_R */

        if(match(",") == 0) return;
    }
}
