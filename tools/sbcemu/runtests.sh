#!/usr/bin/env bash
# runtests.sh - SMALLC99 regression run in sbcemu (Linux, WSL or Git Bash)
#
#   tools/sbcemu/runtests.sh [-b BINDIR] [-c SMALLC99.EXE] [-g GOLDDIR [--bless]]
#
#   -b BINDIR    folder holding R99.COM and LINK99.EXE (and SMALLC99.EXE
#                unless -c is given), e.g. TMS99105-Native-Toolchain/bin
#   -c EXE       the SMALLC99.EXE under test (default: build_lnx/ or
#                build_tms/SMALLC99.EXE if one exists, else BINDIR's)
#   -g GOLDDIR   compare every generated .A99 with GOLDDIR/NAME.A99
#   --bless      write the generated .A99 files into GOLDDIR instead
#
# Compiles every program in tests/ and src/fixtures/ (names cut to 8.3,
# as on the SBC), checks the planted errors in ERRTEST, then assembles,
# links and runs LANGTEST, STRUCTTEST, PTRTEST and ARRTEST (and CMPTEST, DECLTEST, INITTEST, TYPETEST
# where the branch has it) and checks their pass lines.  Exit status 0 only if everything passed.
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
bindir="" exe="" gold="" bless=0
while [ $# -gt 0 ]; do
  case "$1" in
    -b) bindir=$2; shift 2 ;;
    -c) exe=$2; shift 2 ;;
    -g) gold=$2; shift 2 ;;
    --bless) bless=1; shift ;;
    *) echo "usage: $0 [-b BINDIR] [-c SMALLC99.EXE] [-g GOLDDIR [--bless]]"; exit 2 ;;
  esac
done
[ -n "$bindir" ] || { echo "runtests: -b BINDIR (with R99.COM and LINK99.EXE) is required"; exit 2; }
if [ -z "$exe" ]; then
  if [ -f "$repo/build_lnx/SMALLC99.EXE" ]; then exe="$repo/build_lnx/SMALLC99.EXE"
  elif [ -f "$repo/build_tms/SMALLC99.EXE" ]; then exe="$repo/build_tms/SMALLC99.EXE"
  else exe="$bindir/SMALLC99.EXE"; fi
fi

emu="$here/sbcemu"
[ -x "$emu" ] && [ "$emu" -nt "$here/sbcemu.c" ] || gcc -O2 -o "$emu" "$here/sbcemu.c" || exit 2

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cp "$exe" "$work/SMALLC99.EXE"
cp "$bindir/R99.COM" "$bindir/LINK99.EXE" "$work/"
cp "$repo/lib/iolib99.LIB" "$work/IOLIB99.LIB"
cp "$repo/lib/iolib99.NDX" "$work/IOLIB99.NDX"
cp "$repo/lib/clib99.LIB" "$work/CLIB99.LIB"       # printf, for CMPTEST
cp "$repo/lib/clib99.NDX" "$work/CLIB99.NDX"

# 8.3 names: drop underscores, keep the first eight characters
short() { local b; b=$(basename "$1" .C); b=${b//_/}; echo "${b:0:8}"; }
names=()
for f in "$repo"/tests/*.C "$repo"/src/fixtures/*.C; do
  n=$(short "$f")
  [ -e "$work/$n.C" ] && continue          # first one of a clashing name wins
  cp "$f" "$work/$n.C"
  names+=("$n")
done
cp "$repo"/src/fixtures/*.H "$work/" 2>/dev/null

fail=0
run() { "$emu" -d "$work" "$@"; }

echo "== SMALLC99 under test: $exe"
echo "== compile ${#names[@]} programs"
for n in "${names[@]}"; do
  out=$(run "SMALLC99 $n" 2>&1); rc=$?
  errs=$(printf '%s\n' "$out" | grep -c '^\*\*\* line')
  if [ $rc -ne 0 ]; then echo "FAIL $n: emulator fault"; printf '%s\n' "$out" | tail -5; fail=1; continue; fi
  if [ "$n" = ERRTEST ]; then
    [ "$errs" -eq 3 ] || { echo "FAIL ERRTEST: $errs errors reported, want 3"; fail=1; }
  elif [ "$errs" -ne 0 ]; then
    echo "note $n: $errs compile errors"
  fi
  if [ -n "$gold" ]; then
    if [ $bless -eq 1 ]; then mkdir -p "$gold"; cp "$work/$n.A99" "$gold/$n.A99"
    elif ! cmp -s "$work/$n.A99" "$gold/$n.A99"; then echo "DIFF $n.A99"; fail=1; fi
  fi
done

echo "== assemble, link and run"
progs="LANGTEST STRUCTTE PTRTEST ARRTEST"
[ -e "$work/CMPTEST.C" ] && progs="$progs CMPTEST"
[ -e "$work/DECLTEST.C" ] && progs="$progs DECLTEST"
[ -e "$work/INITTEST.C" ] && progs="$progs INITTEST"
[ -e "$work/TYPETEST.C" ] && progs="$progs TYPETEST"
for t in $progs; do
  run "R99 $t" >/dev/null 2>&1 && run "LINK99 $t.R99 CLIB99.LIB IOLIB99.LIB" >/dev/null 2>&1 \
    && out=$(run "$t" 2>&1) || { echo "FAIL $t: build or run fault"; fail=1; continue; }
  line=$(printf '%s\n' "$out" | grep 'tests:')
  if printf '%s\n' "$out" | grep -q '^ALL .* PASSED'; then echo "pass $t  $line"
  else echo "FAIL $t  $line"; fail=1; fi
done

[ $bless -eq 1 ] && echo "blessed ${#names[@]} references into $gold"
[ $fail -eq 0 ] && echo "== ALL PASSED" || echo "== FAILURES"
exit $fail
