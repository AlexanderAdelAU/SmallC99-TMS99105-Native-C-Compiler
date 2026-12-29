# SBC_SMALLC99 — a native C compiler for the TMS99105 SBC

![CPU](https://img.shields.io/badge/CPU-TMS99105-blue)
![Language](https://img.shields.io/badge/Language-Small--C%20%2B%20structs%2C%20ANSI%2C%20macros-green)
![Memory](https://img.shields.io/badge/Memory-64K%20paged%20to%201MB-orange)
![Tests](https://img.shields.io/badge/Tests-438%20runtime%20checks%20passing-brightgreen)

SMALLC99 is a C compiler that runs **on** the TMS99105 SBC V4 and produces
TMS9900 assembly for the SBC's own assembler (`R99`) and linker (`LINK99`).
It descends from J. E. Hendrix's Small-C 2.2, and extends it with structures
and unions, multi-level pointers, multi-dimensional arrays, ANSI function
definitions alongside K&R, `enum`, `static` locals, local initialisers,
macros with arguments, and error reporting.

The compiler is far larger than the 64K the processor can address, so it is
built as a small **resident** part plus **overlays** that are swapped through
a 16K window by the SBC's memory mapper.

```
[TOOLS]%SMALLC99 PTRTEST -V
SMALLC99: compiling PTRTEST.C -> PTRTEST.A99
SMALLC99: wrote PTRTEST.A99
[TOOLS]%R99 PTRTEST
[TOOLS]%LINK99 PTRTEST.R99 IOLIB99.LIB
[TOOLS]%PTRTEST
...
tests: 44  passed: 44  failed: 0
ALL POINTER TESTS PASSED
```

---

## Status

| Test (in `tests/`) | Checks | Result on the SBC |
|---|---|---|
| `LANGTEST_LANGUAGE.C` — the core language | 133 | all pass |
| `STRUCTTEST.C` — structures and unions | 60 | all pass |
| `PTRTEST.C` — pointers to pointers, arrays of pointers | 44 | all pass |
| `ARRTEST.C` — multi-dimensional arrays | 50 | all pass |
| `DECLTEST.C` — `enum`, `static`, `const`, ANSI functions | 60 | all pass |
| `INITTEST.C` — local initialisers, macros with arguments | 50 | all pass |
| `TYPETEST.C` — `typedef` | 41 | all pass |
| `ERRTEST.C` — error reporting | 3 planted errors | all reported |

---

## The language

### Supported

- **Types:** `char`, `int`, `unsigned char`, `unsigned int` (16-bit);
  `struct` and `union`; pointers, including pointers to pointers (up to four
  levels, e.g. `int ****p`).
- **Arrays:** of any of the types above, with up to five dimensions
  (`int m[3][4]`, `int c[2][3][4]`), as globals, locals, struct members and
  parameters (`int a[][4]`). `m[i]` is the address of a row and can be passed
  as an `int *`; arrays of pointers (`char *words[10]`, `char *t[2][2]`) and
  arrays of structs (`struct pt grid[2][3]`) work in any number of dimensions.
- **Structures and unions:** global and local variables, `.` and `->`,
  nesting, member arrays, self-referencing lists
  (`struct node { int v; struct node *next; }`), pointers to structs as
  parameters, `sizeof(struct tag)`.
- **Declarations:** global, local (automatic) and `extern` variables;
  parameters such as `char **argv` or `char *argv[]`; initialisers for
  scalars, arrays and strings.
- **Local initialisers:** `int i = 0, n = strlen(s);`, `char *p = buf;` —
  any expression, including calls and earlier locals, for scalars and
  pointers.
- **Function definitions, both styles:** K&R (`add(a, b) int a, b; { ... }`)
  and ANSI (`int add(int a, int b) { ... }`, `void f(void)`,
  `char *skip(char *s)`). Prototypes (`int f(int);`) are accepted.
- **`enum`:** global or local, tagged or not, with `= constant expression`
  values; the constants are compile-time integers, an enum variable is an
  `int`.
- **`static`:** locals keep their value between calls and may be
  initialised with constants or `{ ... }`; at file scope it is accepted (the
  name is still exported).
- **`typedef`:** of `char`, `int`, `unsigned`, `enum`, structs and unions
  (named or `struct { ... }`) and pointers to any of them, several names per
  typedef (`typedef struct node NODE, *NODEP;`), at file scope or in a
  block. A typedef name works wherever a type does: globals, locals,
  parameters, return types, members, `sizeof`, `static`, `extern`.
  `STR a, b;` makes both pointers.
- **Anonymous structs and unions:** `struct { int x, y; } p;`.
- **`const`, `volatile`:** accepted and ignored.
- **Operators:** the full C set — arithmetic, bitwise, shifts, relational,
  logical, `?:`, the comma operator, all compound assignments, `++`/`--`
  (prefix and postfix), unary `&` and `*`, `sizeof`, subscripts; pointer
  arithmetic scaled by the element size, including struct sizes and pointer
  differences.
- **Statements:** `if`/`else`, `while`, `do`/`while`, `for`, `switch`/`case`/
  `default`, `break`, `continue`, `goto` and labels, `return`, compound
  blocks with local declarations.
- **Functions:** recursion; calls through a function pointer `(*fp)()`;
  results are `int`, except that a function declared `T *f()` returns a
  pointer to `T` (so `*f()` and `f()[i]` work).
- **Calls to `printf`, `fprintf`, `sprintf`, `scanf`, `fscanf`, `sscanf`**
  pass their argument count the way smallcp does (`LI R1,n` /
  `BL @_setargc`), which is how CLIB99's versions read it. Other calls pass
  no count.
- **Constants:** decimal, hex, octal, character constants with escapes,
  strings.
- **Preprocessor:** `#define`, object-like and with arguments
  (`#define MAX(a, b) ((a) > (b) ? (a) : (b))`, up to 8 parameters, nested
  calls and macros in the arguments); `#include` (one level);
  `#ifdef`/`#ifndef`/`#else`/`#endif`; `#asm`/`#endasm`.

### Not supported

| Feature | Notes |
|---|---|
| `long`, `float`, `double` | |
| Casts, `register` | |
| `typedef` of arrays and functions; typedefs scoped to a block | A typedef is visible to the end of the file. A pointer typedef's declaration must keep its names on one line |
| Initialisers for local arrays and structs | Use a `static` local, or assign |
| `sizeof(expression)` | `sizeof(type)` and `sizeof(name)` work |
| Return types other than `int` and `T *` | `char f()` returns an `int` |
| A prototype split over several lines | Taken as a definition |
| `#if`, `#undef`, nested `#include` | |
| A macro call split over lines, `#` and `##` in macros | |
| Struct assignment, passing or returning structs by value, struct initialisers | Structs phase 2 |

### Capacities

| Limit | Value |
|---|---|
| Line length | 127 characters (longer lines are reported); 255 after macro expansion |
| Nested parentheses | about 10 levels inside a function argument (each level uses ~210 bytes of the C stack in segment 0) |
| String literals per function | 255 bytes |
| Global symbols / local symbols | 140 / 25 |
| Struct tags + row types / struct members (all structs) | 16 / 40 (a row type such as `int[4]` is one tag entry, shared by every array with that row) |
| Nested calls between overlays | 16 (statement depth × expression depth) |

### Errors

Each error is reported once per statement, on the console and as a comment
in the output, with the line number and the source line:

```
*** line 3: no semicolon
    int c;
*** line 8: invalid expression
    c = (a + ;
SMALLC99: 2 errors
```

In the `.A99` file the same report appears as `;*** line 3: no semicolon`,
which the assembler ignores. An error inside an `#include` gives the line
number of the `#include`.

---

## Architecture

### Memory

The TMS99105 addresses 64K, divided into sixteen 4K segments. Behind every
segment sit sixteen physical pages (1MB in total), selected by a map register
per segment. SMALLC99 uses them like this:

<p align="center">
  <img src="smallc99_memory_layout.svg" alt="SMALLC99 memory layout" width="600">
</p>

| Region | Contents |
|---|---|
| Segment 0 | Common memory: the shell's workspace, FCB, BDOS gate and the C stack (>0FFE down; the BDOS buffer at >0300–>04FF is below it) |
| Segments 1–7 (`>1000`–`>7857`) | The resident compiler, always mapped: driver, scanner, symbol tables, output layer, overlay manager, OVL99 call gate and thunks |
| `>7858`–`>7FFF` | The C run-time heap, 1,960 bytes (548 per open file: source, output and an `#include`) |
| Segments 8–B (`>8000`–`>BFFF`) | The overlay window: one overlay owns it at a time |
| Segments C–F | The shell, the BDOS and the ROM — never written by the compiler |

### Overlays

<p align="center">
  <img src="smallc99_overlay_table.svg" alt="SMALLC99 overlay table" width="680">
</p>

| ID | Overlay | Does |
|---|---|---|
| 1 | `EXPR` — expressions | Operators and precedence, function calls, member access, pointer scaling. Four pages mapped together as one 16K engine |
| 2 | `STMT` — statements | Control flow, local declarations and initialisers, `enum` and `static` locals. Three pages |
| 3 | `DECL` — declarations | Global variables and their initial values |
| 4 | `PREP` — preprocessor | Reading source lines, `#define`, macros with arguments, `#include`, `#ifdef`, `#asm`, macro table, `typedef`. Four pages |
| 5 | `DFUN` — define function | Function headers and parameter declarations |
| 6 | `CGEN` — code generator | Optimizes each expression's p-codes (peephole rules) and turns them into TMS9900 assembly from templates |
| 7 | `CLI` — command line | Options and file names at start-up; error reports |
| 8 | `STRD` — struct declarations | `struct`/`union` tags and member lists; the row types of multi-dimensional arrays |

### OVL99: how a call crosses overlays

SMALLC99 uses **OVL99**, the overlay runtime it shares with FileEdit. Every
cross-overlay call goes through one resident gate. The per-entry glue is built
by the linker itself from one declaration file, `OVLMAP.TXT`, as 2.11BSD's
`ovld` did (`link99 -YOVLMAP.TXT`, LINK99 3.10.4 or later).

```
overlay code           resident                                 overlay code
  statement()  ──►  R_STMT thunk  ──►  OVCALL  ──►  map STMT  ──►  statement
                    LI   R1,2            │ push return word + owner
                    LI   R2,~statement   │ map callee, CALL it
                    B    @OVCALL         │ pop, remap caller's whole overlay
                                         ▼ return to caller
```

| File | Role |
|---|---|
| `OVLMAP.TXT` | Every overlay module: its physical page, its overlay, and the `R_` names it publishes (`R_STMT=statement`). The only place an overlay is declared |
| `link99 -Y` | Places each module on its page, builds `OVL_TABLE` and one 12-byte resident thunk per `R_` name in a module it writes and links, `OVLGLUE.R99`, and checks the ownership rules below |
| `src/resident/OVCALL.A99` | The single call gate |
| `src/resident/OVLMGR.A99` | Maps an overlay's row of `OVL_TABLE` (`EXT OVL_TABLE`) |

`~statement` is the linker's private name for the `statement` in `CC_STMT`.
The resident part has its own small `statement()` (and `test()`,
`expression()`, `doasm()`, and `setcodes()` in `CC_CD99`), so a thunk must
never be bound by the bare name.

**What the gate does.** A thunk loads the overlay ID and entry address and
branches to `OVCALL`, leaving the C call frame untouched. `OVCALL` moves the
caller's return word and the current window owner onto a 16-frame stack, maps
the callee's overlay, calls it, then remaps the caller's **entire** overlay
(all four pages for `EXPR`) and returns. It always takes a frame, even when the
target already owns the window, because the CLI overlay maps only segment A
without becoming the owner. A stack overflow prints `>DEAD` and stops.

The two top-level entries called from the resident `parse()`, `R_DODECL` and
`R_DOFN`, map and branch with no frame (`:tail` in the map).

**Adding a cross-overlay entry** is one word in `OVLMAP.TXT`, e.g.
`R_FOO=foo` on the line of the module that defines `foo`. There is no
assembly to write and nothing else to edit.

**Checked by the linker** (a FATAL with the reason):

- every map module is linked and every routine named is exported by it;
- every overlay maps segment 8 first, exactly once, except `CLI`, declared
  `guest CLI`, which must never map it;
- segments are contiguous and inside >8000–BFFF; no page is used twice.

**Checked by the build**, from the linker's own output: STMT is `8/3 9/14 A/3`,
PREP is `8/9 9/10 A/2 B/2`,
CGEN is `8/11 9/13 A/1` with `ccout` in >8000 and `setcodes` in >9000, CLI is
`A/12`, and every `R_*` reference resolves inside resident memory.

**Calling rules**

- An overlay calls resident code, or other pages of its own overlay, directly.
- It never calls a different overlay directly. It calls a resident bridge
  (`statement()`, `test()`, `expression()` …), which calls the `R_` thunk.
- Nothing may pass a pointer to one overlay's static data or string literals
  to an entry in another overlay: the callee's pages can occupy the same
  segment. `swstab`, the macro pools and `code[]` all live in overlay pages.
- A page in segment A must not pass its own strings to `error()`: CLI maps
  segment A while it reports. `CC_MACX` and `CC_STMT_X` call `macerr()`
  and `initerr()` in their segment-9 pages instead.

See [OVL99.md](https://github.com/AlexanderAdelAU/TMS99105-Native-Toolchain/blob/main/OVL99.md)
for OVL99 in general (runtime, table, map format, rules), including why SMALLC99
needs the always-framed `OVCALL`; `docs/OVERLAY_OWNERSHIP_CONTRACT.md` for the
ownership contract; and `docs/OVL99_PORT_PLAN.md` for how the port was staged and
tested on the SBC.

### How a compile flows

SMALLC99 is a single-pass compiler:

1. **PREP** reads and preprocesses a line into the resident line buffer.
   A call of a macro with arguments is expanded by `CC_MACX` (>A000): the
   body, with the argument text in place of each parameter, and the rest of
   the line are written back to `mline` and scanned again, so macros in the
   arguments and the body expand too. A function-like macro is stored as
   byte 1, the parameter count + 1, then the body with each parameter as
   byte 128+i. A `typedef` (`CC_MACY`, >B000) is stored as a macro too:
   byte 127, the star count + 1, then the type's text (`struct _T3`). At
   the start of a declaration `tdexp()` also gives the stars to every
   declarator on the line, so `STR a, b;` reads as `char * a, * b;`.
2. The resident parse loop sends each declaration to **DECL** or **STRD**,
   and each function to **DFUN**, which parses its body through **STMT**.
   An ANSI header (`int f(int a)`) reaches DECL first: DECL records the
   name and return type, sets `fnpend`, and leaves `lptr` at the `(` for
   DFUN to read the typed parameters. A K&R header goes straight to DFUN.
   Inside a function, `enum` and `static` declarations are handled by
   `CC_STMT_R` (page 14, part of the STMT overlay): enum constants become
   `#define`s, and each static local becomes a hidden `_S<n>` global,
   emitted in place with a branch around it. `declloc()` is in `CC_STMT_X`
   (>A000): at `=` it allocates the block's locals so far (one `AI SP`),
   then parses `name = expression` as an ordinary assignment.
3. **STMT** and **EXPR** call `gen(pcode, value)` to record each operation
   in a resident staging buffer.
4. **CGEN** runs a peephole optimizer over each staged expression, then
   expands the p-codes into assembly lines from its template table and writes
   them to the `.A99` file. The optimizer is J. E. Hendrix's from Small-C 2.x
   (`src/reference/CCC4.C`): 31 rewrite rules in `CC_CG99R` (>A000), run by
   `qdump()` in `CC_CG99`. Each template's first character records which of
   R4 and R3 it reads and sets, so a rule only drops a value nothing needs:
   a local is loaded with one `MOV @n(FP),R4`, `x++` becomes `INC *R3`, and
   a push and pop around a simple load becomes a register move.

### Types inside the compiler

A type is one byte, carried through the expression engine alongside each
value:

```
bits 7-6   extra pointer levels (0-3)
bits 5-2   size (1 or 2) — or, for a struct or row, its tag number (0-15)
bit  1     struct (or row)
bit  0     unsigned — or, with bit 1, a ROW of a multi-dimensional array
```

The symbol table's IDENT field supplies the first level of indirection
(`VARIABLE`, `POINTER`, `ARRAY`, `FUNCTION`). So `char **pp` is a POINTER
whose type is "char, one extra level", and `char *tab[5]` is an ARRAY of
that same type.

Two fields have extra uses:

- A `FUNCTION` entry whose SIZE is 1 returns a pointer to its TYPE
  (`char *f()`); SIZE 0 means it returns `int`.
- A local entry with class `STATIC` is a static local: its OFFSET holds the
  address of the matching `_S<n>` global entry, which `primary()` uses in
  its place. One resident routine, `elsize()`, gives the size of any type
— 1 or 2 for scalars, 2 for any pointer, or the struct's size from the tag
table — and every size calculation in the compiler goes through it.

A multi-dimensional array is an array of **rows**. `int m[3][4]` is an ARRAY
of 3 elements whose type is the row `int[4]`: a tag-table entry with no
name, holding the row's size (8) and its element type (`int`). Subscripting
to a row yields its address rather than a value, exactly as naming an array
does, so `m[i][j]` is two ordinary subscripts and `m[i]` can be passed as an
`int *`.

---

## Porting to a 74LS612 mapper

SMALLC99 needs one thing from the hardware: a map register per 4K segment
that selects the physical page behind it, and a way to switch mapping off
(PSEL). TI's 74LS612 does both in one chip, so a board built around it can
run SMALLC99 with changes only to the low-level map code.

**What stays the same**

- The compiler sources, `OVLMAP.TXT`, `OVL_TABLE`, the EXE format and
  LINK99: they only deal in (segment, page) pairs.
- The memory model, if the '612 is wired as below: physical address =
  page × 64K + CPU address, so "page 3 behind segment A" means the same thing.

**Wiring**

| This board | 74LS612 board |
|---|---|
| 6116 map and the 74F157 that switches its address inputs | The '612's 16 map registers: `MA0-MA3` ← CPU `A0-A3` when mapping, `RS0-RS3` when a register is written. No external switch |
| GAL `SA0-SA3` → SRAM `A0-A3` | Four of `MO0-MO7` → SRAM `A0-A3`. CPU `A0-A14` still drive SRAM `A4-A18` directly |
| PSEL (XOP 0 `PSEL_DIS`, XOP 1 `PSEL_EN`) | `MM`: high is pass mode |
| Map write: `LDCR` to CRU `>80C0` + segment × 2, through U31 onto the PIO bus | `CS`, `STROBE`, `R/W` and `D0-D11`, from a decoded I/O address |
| GAL `IS_PAGED`: segments 0, E and F always page 0 | Keep those three registers at 0 in software (or gate `MM`) |

- **Take the page from `MO0-MO7`, not `MO8-MO11`.** In pass mode `MO8-MO11`
  copy `MA0-MA3` and `MO0-MO7` are driven low, so page bits taken from
  `MO0-MO7` make pass mode behave exactly like PSEL off (page 0 everywhere).
  `MO8-MO11` are not needed: the CPU's `A0-A3` already reach the SRAM.
- **Reset.** The '612 has no reset; its registers are undefined at power-up.
  `MM` must come up high (pass mode) until the map has been loaded, for
  example from a flip-flop that reset sets.

**Software to change**

- `src/resident/OVLMGR.A99`: the CRU-write sequence in the pair loop becomes
  a write to the '612 register for that segment. Other OVL99 programs use
  the same routine from `ovl99_runtime` in the
  [TMS99105-SBC](https://github.com/AlexanderAdelAU/TMS99105-SBC) repository.
- The monitor's PSEL XOP handlers, and the shell's map routines (the EXE
  loader writes the map as it loads each page).
- The register value: the page shifted into the `MO` bits that are wired.
- `tools/sbcemu`, whose mapper model decodes the CRU writes.

**Timing**

- The '612 sits where the 6116 and the GAL's `SA` path are now. The timing
  diagram in
  [TMS99105-SBC-V4-Paged-Memory-System](https://github.com/AlexanderAdelAU/TMS99105-SBC-V4-Paged-Memory-System)
  gives the budget: the page bits must be valid before the RAM needs its
  address. Compare it with the '612's map-mode `MA`-to-`MO` delay plus the
  RAM's access time.
- The '612 does not latch its outputs. The 74LS610 does, and its latch can
  play the part of the registered `SA0-SA3` (GAL rev 24X), which hold the
  page for the whole bus cycle.

**Testing**

- FETCH3, FETCH11 and MIRROR check every page behind every segment; SIEVE
  and `tools/sbcemu/runtests.sh` check the compiler.
- Stuart Conner's Mini-Cortex puts a 74LS612 in front of its RAM: a worked
  example of the wiring and of pass mode at reset
  ([Mini-Cortex](https://www.stuartconner.me.uk/mini_cortex/mini_cortex.htm)).

## Building

### Two toolchains

SMALLC99 is built on Windows with the **cross toolchain**, then runs on the
SBC with the **native toolchain**. The tools share names, so it matters which
one you are using:

```
Stage 1 – on Windows, with the cross toolchain (toolchain/ in this repo)
  smallcp.exe ─► r99.exe ─► link99.exe
       │
       ▼  builds
  SMALLC99.EXE   (and R99.COM, LINK99.EXE, FILEEDIT.EXE)

Stage 2 – on the SBC4, with the native toolchain
  FILEEDIT ─► SMALLC99 ─► R99 ─► LINK99 ─► your program
  (no PC needed from here on)
```

The native assembler, linker and editor, and ready-built copies of all four
SBC programs including `SMALLC99.EXE`, are in
**[TMS99105-Native-Toolchain](https://github.com/AlexanderAdelAU/TMS99105-Native-Toolchain)**.
If you only want to compile on the SBC, copy its `bin/` folder and
`lib/IOLIB99.LIB` with `lib/IOLIB99.NDX` from this repo to the board and skip
the build below.  (`bin/` holds the copies from that repository's first
commit; the build scripts make the current versions.)

### Host toolchain (`toolchain/`)

| Tool | Role |
|---|---|
| `smallcp.exe` (Small-C/Plus 1.06g) | Compiles SMALLC99's own C sources |
| `r99.exe` | TMS9900 relocating assembler |
| `link99.exe` **3.10.4 or later** | Linker; produces the paged EXE and, with `-Y`, the overlay table and thunks. Also checks every object's external-reference slots |
| `drel.exe` | Object-file dump, for inspecting objects by hand. The build does not use it |

### Build

```powershell
.\make_smallc99.ps1 *> build.log
```

The script compiles and assembles everything, links `SMALLC99.EXE` with
`-YOVLMAP.TXT`, audits the overlay table, the page budgets and where every
`R_*` call resolved from the linker's output, and deploys the compiler and the
test programs to the monitor folder. `*>` captures every output stream,
including errors.

### Using it on the SBC

```
SMALLC99 PROG -V            compile PROG.C -> PROG.A99   (-M: a module without main)
R99 PROG                    assemble -> PROG.R99
LINK99 PROG.R99 IOLIB99.LIB link -> PROG
PROG                        run
```

The SBC LINK99 also links overlaid programs (`-P`, or the same `-Y` overlay
map the Windows link99 reads) and takes long argument lists from a file
(`LINK99 @PROG.LNK`); several files can be sent to the board in one XMODEM
transfer with PACK99/UNPACK.  See the
[toolchain README](https://github.com/AlexanderAdelAU/TMS99105-Native-Toolchain).

**32-bit arithmetic.** SMALLC99 has no `long` yet. Until it does, link
`lib/LCALL.R99` and hold 32-bit values as `int v[2]` (high word first):
`ladd(r, a, b)`, `lmul`, `ldiv`, `lcmp`, shifts, and decimal text both ways
(`ltod`, `dtol`); the full list is at the top of `lcall.A99` in the
[linker repository](https://github.com/AlexanderAdelAU/Relocating-Assembler-and-Linker-Loader-for-TMS99000/blob/main/iolib99/src/lcall.A99).

```
LINK99 PROG.R99 LCALL.R99 IOLIB99.LIB
```

SMALLC99 itself is still linked on the PC: on the SBC, file names are 8.3,
and `CC_EXPR_A` to `CC_EXPR_D` would all become `CC_EXPR_`.

---

## Testing on the PC

A companion toolkit (`SBC_TOOLKIT`) contains `sbcemu`, a TMS9900 emulator
that runs the real `SMALLC99.EXE` on a PC: the full instruction set, the
memory mapper and PSEL, the shell's EXE and COM loaders, the XOPs, and a BDOS
that maps files onto a host folder. It runs about 70 million instructions a
second, so a compile takes well under a second.

The regression suite built on it:

- compiles 24 programs (the tests, fixtures and the compiler's own sources)
  and requires every `.A99` to be byte-identical to a reference;
- assembles, links and runs `LANGTEST`, `STRUCTTEST`, `PTRTEST`,
  `ARRTEST`, `CMPTEST`, `DECLTEST`, `INITTEST` and `TYPETEST` in the emulator.

Every change is proved there before it reaches the SBC; so far every result
on the hardware has matched the emulator exactly.

`sbcemu` also runs the real Shell core (`-H`), with BDOS folders as host
subfolders. `tools/sbcemu/shelltest.sh -s TMS99105-SBC -b BINDIR` assembles
the core and its ten command pages from a TMS99105-SBC checkout, and types 28
scripted key sequences at it:

- the line editor and history (VT100 keys and their control-key forms);
- `[FOLDER]NAME`, `PATH` and the Root fallback;
- a `.PRO` found through `PATH`, and the command pages.

---

## Repository layout

| Folder | Contents |
|---|---|
| `src/resident/` | Driver, scanner, symbol tables, data, output layer, overlay manager (`OVLMGR.A99`), OVL99 call gate (`OVCALL.A99`), `elsize()` |
| `src/overlays/` | The overlay modules: `CC_EXPR_A`–`D`, `CC_STMT`, `CC_STMT_R`, `CC_DECL`, `CC_STRD`, `CC_PREP`, `CC_MACS`, `CC_MACX`, `CC_MACY`, `CC_STMT_X`, `CC_DFUN`, `CC_CG99`, `CC_CG99T`, `CC_CG99R`, `CC_CL99` |
| `OVLMAP.TXT` | The OVL99 overlay map, read by `link99 -Y` |
| `lib/` | C run-time objects and libraries (`CLIB99`, `IOLIB99`), and `LCALL.R99` (32-bit arithmetic) |
| `tests/` | Regression programs |
| `toolchain/` | Host tools |
| `docs/` | Design notes and contracts |
| `build_tms/` | Build output (generated) |

---

## Roadmap

1. **Code-generator peephole.** Done for loads, pushes, `++`/`--` and
   constant arithmetic: the BYTE sieve went from 14.0 to 8.7 million
   instructions (smallcp: 8.6 million), and the test programs' code is about
   22% smaller. Still to do: inline comparisons (they call `_ccle` and its
   relatives) and compound assignments in memory (`x += y`).
2. **Self-hosting.** SMALLC99 already compiles all of its own sources without
   errors; once its code is dense enough, a stage-2 compiler built by
   SMALLC99 itself will replace smallcp for everyday builds.
3. Casts and `sizeof(expression)`, `long`, `#if`/`#undef`, and structs
   phase 2 (`enum`, `static`, `const`, ANSI definitions, local initialisers,
   macros with arguments and `typedef` are done).

---

## History

SMALLC99 grew from Hendrix's Small-C 2.2 through the TMS9900 port and the
overlay architecture (the M3x series), then:

- **Structures and unions** — the struct type code, the tag and member
  tables, the `STRD` overlay, `.` and `->`.
- **Error reporting** — one message per statement, with line numbers, on the
  console and in the output.
- **Pointers to pointers and arrays of pointers** — pointer depth in the type
  byte; the compiler's own sources now compile under SMALLC99.
- **Multi-dimensional arrays** — row types in the tag table.
- **OVL99** — the 15 hand-written cross-overlay trampolines replaced by one
  resident gate and generated thunks; the resident part 710 bytes smaller.
  Tested on the SBC.
- **Linker-built overlays** — LINK99 3.10.0 builds the table and thunks from
  `OVLMAP.TXT` (`-Y`); the PowerShell generators, `OVLTHUNKS.TXT`,
  `OVLDEFS.INC` and `drel -i` are gone. Tested on the SBC.
- **Expression stack** — levels 5–12 (`|` to `* / %`) parsed by precedence
  climbing (`climb()`), not eight nested calls: a level of parentheses took
  ~470 bytes of the segment-0 C stack and 4–6 levels overran it; now ~210.
  The code generated is byte-identical.

Along the way the host toolchain was fixed in several silent failure modes:
link99 (code over 64K, external-plus-offset relocation, library-search
buffering), CommonLibrary `get16int()`, and smallcp (local `char` arrays
shifted one byte on the stack).
