#asm
	AORG 8000H
#endasm

	/*
	** CC_DECL.C
	**
	** Declaration overlay (OVL_DECL) -- global declarations only.
	** Function-definition half now lives in CC_DFUN.C (OVL_DFUN).
	** Error helpers kill/illname/multidef and needsub moved to
	** CC_RESIDENT.C -- they are called from BOTH halves and a
	** direct same-window cross-page call is never legal.
	**
	** Overlay origin: segment >4000.
	*/

	#define BPW       2

	#define IDENT     0
	#define TYPE      1
	#define CLASS     2
	#define SIZE      3
	#define OFFSET    5

	#define LABEL     0
	#define VARIABLE  1
	#define ARRAY     2
	#define POINTER   3
	#define FUNCTION  4

	#define CHR       4
	#define INT       8
	#define UCHR      5
	#define UINT      9

	#define AUTOMATIC 1
	#define STATIC    2
	#define EXTERNAL  3
	#define AUTOEXT   4

	#define DATASEG   1

	#define BYTE_    10
	#define BYTEr0   12
	#define WORD_    37
	#define WORDr0   39

	#define LITMAX   256
	#define NAMESIZE  16

	extern char symtab[];
	extern char litq[];

	extern char
	  *glbptr,
	  *locptr,
	  *line,
	  *lptr,
	   ssname[NAMESIZE];

	extern int
	  fnpend,
	  ch,
	  argstk,
	  argtop,
	  csp,
	  errflag,
	  lastst,
	  litlab,
	  litptr,
	  nogo,
	  noloc,
	  eof,
	  monitor;

	/*
	** struct|union: the parser is its own overlay (CC_STRD); reach it
	** through the framed trampoline R_STRUCT(isunion, outer).
	*/
	#define STRUCTBIT 2
	/*
	** Storage for a global struct object (or array of them): size bytes,
	** zero-filled.  Struct initialisers are phase 2.
	*/
	dstrobj(ident, size) int ident, size; {
	  public(ident);
	  if(match("=")) error("no struct initialiser yet");
	  gen(BYTEr0, size);
	  }

	/*
	** Test for global declarations.
	** Returns 0 if no type keyword, 1 for a declaration, 2 when a typed
	** function definition follows ("int f(..) {"): parse() then calls
	** R_DOFN, which takes the name already in ssname (fnpend).
	** "void" and "enum" are accepted as types here (enum constants are
	** defined by R_ENUM; enum objects are int).
	*/
	dodeclare(class) int class; {
	  int t;
	  if     (amatch("char",     4)) t = CHR;
	  else if(amatch("unsigned", 8)) {
	    if   (amatch("char",     4)) t = UCHR;
	    else {
	      amatch("int", 3);
	      t = UINT;
	      }
	    }
	  else if(amatch("struct", 6)) t = R_STRUCT(0, 1);
	  else if(amatch("union", 5))  t = R_STRUCT(1, 1);
	  else if(amatch("enum", 4)) {
	    R_ENUM();
	    t = INT;
	    }
	  else if(amatch("void", 4) || amatch("int", 3) || class == EXTERNAL)
	    t = INT;
	  else
	    return 0;

	  if(declglb(t, class)) return 2;
	  ns();
	  return 1;
	  }

	/*
	** lptr is at the '(' after a function name.  A definition if the
	** matching ')' is followed by '{', a K&R parameter type or the end
	** of the line; a declaration (prototype) if by ';' or ','.
	*/
	isdefn() {
	  char *p;
	  int n;
	  p = lptr;
	  n = 0;
	  while(*p) {
	    if(*p == '(') ++n;
	    else if(*p == ')' && --n == 0) break;
	    ++p;
	    }
	  if(*p == 0) return 1;
	  ++p;
	  while(*p == ' ' || *p == 9) ++p;
	  return (*p != ';' && *p != ',');
	  }

	/*
	** Skip a prototype's parameter list: "(int a, char *b)".
	*/
	skipparm() {
	  int n;
	  n = 0;
	  while(ch) {
	    if(ch == '(') ++n;
	    else if(ch == ')' && --n == 0) {
	      gch();
	      return;
	      }
	    gch();
	    }
	  }

	/*
	** Declare a global/static object.  Returns 1 when the declarator is
	** the header of a function definition (name in ssname, lptr at '(').
	*/
	declglb(type, class) int type, class; {
	  int id, dim, t;
	  char *ptr;

	  while(1) {
	    if(endst()) return 0;
	    t = type;                 /* per declarator: char *a, b; */

	    if(match("*")) {
	      id  = POINTER;
	      dim = 0;
	      while(match("*")) t = t + 64;   /* pointer depth, bits 6-7 */
	      }
	    else {
	      id  = VARIABLE;
	      dim = 1;
	      }

	    if(symname(ssname) == 0) illname();

	    blanks();
	    if(ch == '(') {           /* a function: T f(..), T *f(..) */
	      if(ptr = findglb(ssname))
	        if(ptr[IDENT] != FUNCTION) multidef(ssname);
	      ptr = addsym(ssname, FUNCTION, INT, 0, 0, &glbptr,
	                   class == EXTERNAL ? EXTERNAL : AUTOEXT);
	      if(ptr && ptr[IDENT] == FUNCTION && id == POINTER) {
	        ptr[TYPE] = t;        /* returns a pointer to t: SIZE 1 */
	        putint(1, ptr + SIZE, 2);
	        }
	      if(isdefn()) {          /* R_DOFN makes it STATIC (defined) */
	        fnpend = 1;
	        return 1;
	        }
	      skipparm();             /* prototype: only name and type kept */
	      if(class == EXTERNAL && ptr && ptr[CLASS] == EXTERNAL)
	        external(ssname, 0, FUNCTION);
	      if(match(",") == 0) return 0;
	      continue;
	      }
	    if(findglb(ssname)) multidef(ssname);

	    if(id == VARIABLE) {
	      if(match("[")) {
	        id  = ARRAY;
	        dim = needsub();
	        t   = R_STRUCT(2, t);   /* further [..]: rows (CC_STRD) */
	        }
	      }
	    else if(match("[")) {     /* *name[n]: array of pointers */
	      t   = t + 64;
	      id  = ARRAY;
	      dim = needsub();
	      t   = R_STRUCT(2, t);
	      }
	    if(t > 255) error("too many *");

	    if(class == EXTERNAL)
	      external(ssname, elsize(t), id);
	    else if((t & 0xC2) == STRUCTBIT && id != POINTER)
	      dstrobj(id, dim * elsize(t));
	    else if(t & STRUCTBIT)
	      initials(BPW, id, dim);
	    else
	      initials(elsize(t), id, dim);

	    if(id == POINTER)
	      addsym(ssname, id, t, BPW, 0, &glbptr, class);
	    else
	      addsym(ssname, id, t, dim * elsize(t),
	             0, &glbptr, class);

	    if(match(",") == 0) return 0;
	    }
	  }

	/*
	** Initialise a global object.
	*/
	initials(size, ident, dim) int size, ident, dim; {
	  int savedim;

	  litptr = 0;
	  if(dim == 0) dim = -1;
	  savedim = dim;

	  public(ident);

	  if(match("=")) {
	    if(match("{")) {
	      while(dim) {
	        init(size, ident, &dim);
	        if(match(",") == 0) break;
	        }
	      need("}");
	      }
	    else
	      init(size, ident, &dim);
	    }

	  if(savedim == -1 && dim == -1) {
	    if(ident == ARRAY) error("need array size");
	    dstowlit(0, size = BPW);
	    }

	  ddumplit(size);
	  ddumpzer(size, dim);
	  if((litptr + (dim > 0 ? dim * size : 0)) & 1) {
	    pstr("\tEVEN");   /* TMS: realign after an odd */
	    pnl();            /* sized global object       */
	    }
	  }

	/*
	** Evaluate one initializer.
	*/
	init(size, ident, dim) int size, ident, *dim; {
	  int value;

	  if(string(&value)) {
	    if(ident == VARIABLE || size != 1)
	      error("must assign to char pointer or char array");

	    *dim -= litptr - value;

	    if(ident == POINTER)
	      dpoint();
	    }
	  else if(constexpr(&value)) {
	    if(ident == POINTER)
	      error("cannot assign to pointer");

	    dstowlit(value, size);
	    *dim -= 1;
	    }
	  }

	/*
	** M36b4 data-output helpers.
	**
	** litq[] is resident static storage. These routines live with the
	** declaration grammar because all global initializers call them and
	** this overlay has ample page headroom. They are the baseline CCC3/
	** CCC4 algorithms with resident output primitives substituted for
	** stdio. The function-literal pool has its own copy in CC_DFUN.C so
	** no same-window cross-overlay call is introduced.
	*/
	dstowlit(value, size) int value, size; {
	  if((litptr + size) >= LITMAX) {
	    error("literal queue overflow");
	    return;
	    }
	  putint(value, litq + litptr, size);
	  litptr += size;
	  }

	ddumplit(size) int size; {
	  int j, k;

	  k = 0;
	  while(k < litptr) {
	    if(size == 1)
	         gen(BYTE_, 0);
	    else gen(WORD_, 0);

	    j = 10;
	    while(j--) {
	      pdec(getint(litq + k, size));
	      k += size;
	      if(j == 0 || k >= litptr) {
	        pnl();
	        break;
	        }
	      pchar(',');
	      }
	    }
	  }

	ddumpzer(size, count) int size, count; {
	  if(count > 0) {
	    if(size == 1)
	         gen(BYTEr0, count);
	    else gen(WORDr0, count * BPW);
	    }
	  }

	dpoint() {
	  pstr(" WORD $+2");
	  pnl();
	  }
