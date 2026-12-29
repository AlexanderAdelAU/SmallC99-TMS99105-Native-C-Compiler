#!/usr/bin/env bash
# shelltest.sh - run the real Shell core in sbcemu and check its command
# line editor, history, [FOLDER]NAME, PATH and the command pages
# (Linux, WSL or Git Bash)
#
#   tools/sbcemu/shelltest.sh -s SBCREPO -b BINDIR [-h HOSTBIN] [-k]
#
#   -s SBCREPO   a TMS99105-SBC checkout: SRC/SHELL and Includes/DECLS.INC
#   -b BINDIR    folder holding R99.COM or R99.EXE, the program the PATH
#                and [FOLDER] cases run (e.g. TMS99105-Native-Toolchain/bin)
#   -h HOSTBIN   folder holding the host r99 (default tools/hostbuild/bin,
#                as tools/build_smallc99.sh leaves it)
#   -k           keep the work folder and print where it is
#
# The core and the ten command pages are assembled with the host r99 (A99
# and MKCINC.EXE are Windows programs): l99bin.py turns each listing into
# the bytes A99 would give, mkcinc.py writes CORE.INC from the core's.
# The disk is a temporary folder: SHC (folder 1) with the pages, TOOLS
# (folder 2) with R99, a root T.A99 and NOTE.TXT, and TOOLS/TP.PRO.
# Each case types its keys into a fresh shell and looks for lines on the
# screen a VT100 would show (vt100.py).  Exit status 0 if all pass.
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
sbc="" bindir="" hostbin="$repo/tools/hostbuild/bin" keep=0
while [ $# -gt 0 ]; do
  case "$1" in
    -s) sbc=$2; shift 2 ;;
    -b) bindir=$2; shift 2 ;;
    -h) hostbin=$2; shift 2 ;;
    -k) keep=1; shift ;;
    *) echo "usage: $0 -s SBCREPO -b BINDIR [-h HOSTBIN] [-k]"; exit 2 ;;
  esac
done
[ -n "$sbc" ] && [ -f "$sbc/SRC/SHELL/SHELLV65.A99" ] || { echo "shelltest: -s must name a TMS99105-SBC checkout"; exit 2; }
prog=""
for f in R99.EXE R99.COM; do [ -z "$prog" ] && [ -n "$bindir" ] && [ -f "$bindir/$f" ] && prog="$bindir/$f"; done
[ -n "$prog" ] || { echo "shelltest: -b BINDIR must hold R99.COM or R99.EXE"; exit 2; }
r99="$hostbin/r99"
[ -x "$r99" ] || { echo "shelltest: no host r99 in $hostbin (run tools/build_smallc99.sh, or give -h)"; exit 2; }

emu="$here/sbcemu"
[ -x "$emu" ] && [ "$emu" -nt "$here/sbcemu.c" ] || gcc -O2 -o "$emu" "$here/sbcemu.c" || exit 2

work=$(mktemp -d)
[ $keep -eq 1 ] && echo "shelltest: work folder $work" || trap 'rm -rf "$work"' EXIT
src="$work/src" disk="$work/disk"
mkdir -p "$src" "$disk/SHC" "$disk/TOOLS"

# --- assemble the core and the pages -------------------------------
pages="DIR SAVE ERA TYPE LOAD MKDIR CHDIR RMDIR REN COPY"
cp "$sbc"/SRC/SHELL/*.A99 "$sbc/Includes/DECLS.INC" "$src/"
cd "$src" || exit 2
for f in *; do sed -i 's/\r$//' "$f"; ln -sf "$f" "C:$f"; done
asm() {   # NAME: r99 into NAME.L99, "No error(s)" or stop
  "$r99" "$1" SCHCLC > "$1.log" 2>&1
  grep -q "No error(s)" "$1.log" || { echo "shelltest: $1 does not assemble"; grep "^[A-Z] " "$1.log" | head; exit 2; }
}
asm SHELLV65
python3 "$here/l99bin.py" C:SHELLV65.L99 SHELL.BIN C000 > /dev/null || exit 2
python3 "$here/mkcinc.py" C:SHELLV65.L99 DECLS.INC CORE.INC > /dev/null || exit 2
ln -sf CORE.INC C:CORE.INC
for p in $pages; do
  asm "$p"
  python3 "$here/l99bin.py" "C:$p.L99" "$disk/SHC/$p.SHC" D000 > /dev/null || exit 2
done
echo "shelltest: core >C000->$(grep -o '^  [0-9A-F]\{4\}' C:SHELLV65.L99 | tail -1 | tr -d ' '), $prog"

# --- the disk -------------------------------------------------------
printf '1 SHC\n2 TOOLS\n' > "$disk/.folders"
cp "$prog" "$disk/TOOLS/"
printf '\tNOP\n\tEND\n' > "$disk/T.A99"
printf 'line one\r\nline two\r\n' > "$disk/NOTE.TXT"
printf 'DIR\r_ HELLO FROM PROC $1\rPATH\r' > "$disk/TOOLS/TP.PRO"

# --- the cases ------------------------------------------------------
pass=0 fail=0
t() {  # NAME KEYS EXPECTED-SCREEN-LINE...
  local name=$1 keys=$2 out e; shift 2
  out=$(printf "$keys" | timeout 30 "$emu" -r -d "$disk" -H "$src/SHELL.BIN" 2>/dev/null | python3 "$here/vt100.py")
  for e in "$@"; do
    if ! grep -qxF -- "$e" <<< "$out"; then
      echo "FAIL $name: no line '$e'"; echo "$out" | sed 's/^/    /'; fail=$((fail+1)); return
    fi
  done
  pass=$((pass+1))
}
long=$(printf 'X%.0s' {1..50}) kept=$(printf 'X%.0s' {1..46})
t insert-left   'ab\033[DX\r'                          '%AXB' '?AXB'
t bs-middle     'ABC\033[D\010\r'                      '?AC'
t home-end      'BC\033[HA\033[FD\r'                   '?ABCD'
t tilde-keys    'BC\033[1~A\033[4~D\033OD\033OD\177\r' '?ACD'
t delete        'ABC\033[H\033[3~\r'                   '?BC'
t ctrl-keys     'XBC\001\004A\005D\002\002\006\006E\r' '?ABCDE'
t hist-up2      'PATH TOOLS\rXX\rPATH\r\033[A\033[A\r' '%XX'
t hist-depth    'A1\rB22\rC333\rD4444\r\033[A\033[A\033[A\033[A\r' '%B22'
t hist-down     'LONGCOMMAND\rS\r\033[A\033[A\033[B\r'  '%S' '?S'
t hist-empty    'X\r\033[A\033[B\rDIR\r'               '%' '[SHC]  [TOOLS]'
t hist-edit     'PATH TOOLS\r\033[A\010\010\010\010\010SHC\r' 'PATH [SHC]'
t hist-nodup    'X1\rX1\rX2\r\033[A\033[A\r'           '%X1'
t ctrl-u        'abc\025PATH\r'                        'PATH (none)'
t ctrl-c        'abc\003PATH\r'                        '%ABC^C' 'PATH (none)'
t too-long      "$long\r"                              "?$kept"
t lower         'path\r'                               'PATH (none)'
t path-run      'PATH TOOLS\rR99 T\r'                  'No error(s).'
t path-clear    'PATH TOOLS\rPATH -\rR99 T\r'          'PATH (none)' '?R99 T'
t path-two      'PATH TOOLS,SHC\r'                     'PATH [TOOLS] [SHC]'
t path-bad      'PATH NOPE\r'                          '?No such folder'
t path-many     'PATH SHC SHC SHC SHC SHC\r'           '?PATH holds 4 folders'
t path-dash     'PATH - TOOLS\r'                       '?PATH folder [folder ...] or PATH -'
t folder-run    '[TOOLS]R99 T\r'                       'No error(s).'
t folder-bad    '[NOPE]R99 T\r'                        '?No such folder'
t folder-root   '[]R99 T\r'                            '?R99 T'
t folder-noicmd '[TOOLS]DIR\r'                         '?DIR'
t proc-path     'PATH TOOLS\rTP ARG1\r'                '_ HELLO FROM PROC ARG1'
t pages         'MKDIR WORK\rCOPY NOTE.TXT [WORK]N2.TXT\rCHDIR WORK\rDIR\rERA N2.TXT\rCHDIR\rRMDIR WORK\rTYPE NOTE.TXT\r' \
                '1 File(s) copied' '[WORK]%DIR' 'N2      TXT' 'line two'
echo "shelltest: $pass passed, $fail failed"
[ $fail -eq 0 ]
