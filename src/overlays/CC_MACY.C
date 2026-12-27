#asm
	AORG 0B000H
#endasm

/*
** CC_MACY.C -- typedef names, page 4 of OVL_PREP
**
** Segment B of the PREP overlay, mapped with CC_PREP (>8000), CC_MACS
** (>9000) and CC_MACX (>A000), so the four call one another directly.
** dotypedef() (R_TYPEDEF) records typedefs; macall() (CC_MACX) sends a
** typedef name to tdexp().  Do not add "extern"
** declarations for functions in the other pages.
*/

#define NEWLINE  10
#define NAMESIZE 16
#define STRUCTBIT 2
#define TAGSIZ   20

extern char *line;
extern char *lptr;
extern char mline[];
extern char pline[];
extern char macq[];
extern int pptr;
extern int ch;
extern char tagtab[];
extern char *macxp;
extern char macx[];

/*
** A typedef name (body 127, stars+1, text; see dotypedef() in
** CC_STRD): write its type and stars.  When it begins a declaration,
** so that the stars belong to every declarator, as in
**     STR a, b;    ->    char * a, * b;
** each ',' outside brackets up to the ';' on this line gets the stars
** as well.  A typedef name after '(' or ',' (a parameter, sizeof) or
** in mid-statement is left alone.  Returns 1: the name is replaced.
*/
tdexp(k) int k;
{
    int n, i, d, st;
    char c, *p, *a;

    st = tdstart();                     /* before the type is written */
    n = macq[k + 1] - 1;
    k = k + 2;
    while(c = macq[k++]) keepch(c);
    i = n;
    while(i--) keepch('*');
    if(n == 0 || st == 0) return 1;
    p = lptr;
    macxp = macx;
    d = 0;
    while(c = *p) {
        if(c == '"' || c == 39) {               /* literal: copied */
            mput(*p++);
            while(*p && *p != c && *p != NEWLINE) {
                if(*p == 92 && p[1]) mput(*p++);
                mput(*p++);
            }
            if(*p == c) mput(*p++);
            continue;
        }
        mput(*p++);
        if(c == '(' || c == '[' || c == '{') ++d;
        else if(c == ')' || c == ']' || c == '}') --d;
        else if(d == 0 && c == ';') break;
        else if(d == 0 && c == ',') {
            i = n;
            while(i--) mput('*');
        }
    }
    while(*p) mput(*p++);
    *macxp = 0;
    p = mline;
    a = macx;
    while(*p++ = *a++) ;
    line = mline;
    bump(0);
    return 1;
}

/*
** Does a name written now begin a declaration?  Yes at the start of
** the line, after ';', '{', '}', ')' (K&R parameters: f(a) STR a;), or
** after a storage class.
*/
tdstart()
{
    int j, e;
    char c, *w;

    j = pptr;
    while(j >= 0 && pline[j] == ' ') --j;
    if(j < 0) return 1;
    c = pline[j];
    if(c == ';' || c == '{' || c == '}' || c == ')') return 1;
    if(an(c) == 0) return 0;
    e = j;
    while(j >= 0 && an(pline[j])) --j;
    w = pline + j + 1;
    e = e - j;
    return tdword(w, e, "static") || tdword(w, e, "extern")
        || tdword(w, e, "register") || tdword(w, e, "auto");
}

tdword(w, n, s) char *w, *s; int n;
{
    while(n--)
        if(*w++ != *s++) return 0;
    return *s == 0;
}

/*
** typedef -- after the keyword, at file scope (parse()) or in a
** block (statement()).  Each name becomes a macro of the type's
** text, so every parser that reads a type keyword reads it too:
**     typedef unsigned char BYTE;       BYTE  -> unsigned char
**     typedef struct { ... } POINT;     POINT -> struct _T<n>
**     typedef struct node *NODEP;       NODEP -> struct node *
** The body is 127, stars+1, text: macall() hands it to tdexp(),
** which adds the stars to each declarator of a
** declaration.  A typedef is visible from the next line to the end
** of the file.  Arrays and functions cannot be typedef'd.
*/
dotypedef() {
  char buf[52], name[NAMESIZE], *s, *p, *q, *sline, *slptr;
  int t, n, k;
  t = 0;
  s = "int";
  if(amatch("char", 4)) s = "char";
  else if(amatch("unsigned", 8)) {
    if(amatch("char", 4)) s = "unsigned char";
    else {
      amatch("int", 3);
      s = "unsigned";
      }
    }
  else if(amatch("struct", 6)) t = R_STRUCT(0, 1);
  else if(amatch("union", 5)) t = R_STRUCT(1, 1);
  else if(amatch("enum", 4)) {
    R_ENUM();
    s = "int";
    }
  else if(amatch("int", 3) || amatch("void", 4)) s = "int";
  else {
    error("bad typedef");
    return;
    }
  if(t & STRUCTBIT) s = tagtab + (t >> 2) * TAGSIZ;
  while(1) {
    n = 1;
    while(match("*")) ++n;
    if(symname(name) == 0) {
      error("bad typedef");
      return;
      }
    if(ch == '[' || ch == '(') error("can't typedef arrays or functions");
    p = buf;
    k = 0;
    while(*p = name[k++]) ++p;
    *p++ = ' ';
    *p++ = 127;
    *p++ = n;
    if(t & STRUCTBIT) {
      q = "struct ";
      while(*p = *q++) ++p;
      }
    q = s;
    while(*p = *q++) ++p;
    sline = line;
    slptr = lptr;
    line = buf;
    bump(0);
    dodefine();
    line = sline;
    lptr = slptr - 1;
    bump(1);
    if(match(",") == 0) break;
    }
  ns();
  }
