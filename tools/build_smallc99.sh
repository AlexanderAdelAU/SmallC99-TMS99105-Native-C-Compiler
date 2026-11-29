#!/usr/bin/env bash
# build_smallc99.sh - build SMALLC99.EXE on Linux, without Windows or Wine
#
#   tools/build_smallc99.sh -s SMALLCP_REPO -a ASMLINK_REPO [-o OUTDIR]
#
#   -s  checkout of Small-C-Plus-for-TMS9900-99000          (smallcp 1.06g)
#   -a  checkout of Relocating-Assembler-and-Linker-Loader-for-TMS99000
#                                                         (r99, link99 3.10.3)
#   -o  build folder (default build_lnx/ in the repository)
#
# First builds the three host tools from their own sources with gcc
# (tools/hostbuild/ supplies the few MinGW-isms they need and low32.c,
# which keeps every pointer below 4GB because these K&R programs store
# pointers in ints).  Then repeats make_smallc99.ps1's compile, assemble
# and link steps.  It does not repeat that script's source audits or its
# deploy step.  From main this reproduces the released SMALLC99.EXE byte
# for byte.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
scp="" asl="" out="$repo/build_lnx"
while [ $# -gt 0 ]; do
  case "$1" in
    -s) scp=$(cd "$2" && pwd); shift 2 ;;
    -a) asl=$(cd "$2" && pwd); shift 2 ;;
    -o) out=$2; shift 2 ;;
    *) echo "usage: $0 -s SMALLCP_REPO -a ASMLINK_REPO [-o OUTDIR]"; exit 2 ;;
  esac
done
[ -n "$scp" ] && [ -n "$asl" ] || { echo "usage: $0 -s SMALLCP_REPO -a ASMLINK_REPO [-o OUTDIR]"; exit 2; }

hb="$here/hostbuild"
bin="$hb/bin"
mkdir -p "$bin"
cc="gcc -O2 -w -fcommon -std=gnu89 -fno-pie"

# ---- host tools ---------------------------------------------------------
if [ ! -x "$bin/smallcp" ] || [ ! -x "$bin/r99" ] || [ ! -x "$bin/link99" ]; then
  tmp=$(mktemp -d)
  # smallcp: lower-case aliases for its headers, but the real stdio/string
  mkdir "$tmp/scinc" "$tmp/sc" "$tmp/r99" "$tmp/lk"
  for h in "$scp"/src/*.h; do
    b=$(basename "$h"); l=$(echo "$b" | tr A-Z a-z)
    case "$l" in stdio.h|string.h) ;; *) ln -s "$h" "$tmp/scinc/$l" ;; esac
  done
  (cd "$tmp/sc" && $cc -Dinline=sc_inline -Dmain=real_main -I"$tmp/scinc" -c "$scp"/src/*.c \
     && gcc -no-pie -o "$bin/smallcp" ./*.o "$hb/low32.c")
  (cd "$tmp/r99" && $cc -Dmain=real_main -I"$hb/inc-r99" -c "$asl"/r99/*.c "$asl"/cfunctions/*.c \
     && gcc -no-pie -o "$bin/r99" ./*.o "$hb/compat.c" -DINTARGV "$hb/low32.c" 2>&1 | grep -v "gets\|REQ.o" || true)
  (cd "$tmp/lk" && $cc -Dmain=real_main -I"$hb/inc-link99" -I"$asl/Includes" \
       -c "$asl"/link99/link99.c "$asl"/rel99/*.c "$asl"/cfunctions/*.c \
     && gcc -no-pie -o "$bin/link99" ./*.o "$hb/compat.c" "$hb/low32.c" 2>&1 | grep -v "gets\|REQ.o" || true)
  rm -rf -- "$tmp"
  for t in smallcp r99 link99; do [ -x "$bin/$t" ] || { echo "*** host tool $t did not build"; exit 1; }; done
fi

# ---- SMALLC99 -----------------------------------------------------------
mkdir -p "$out"
cd "$out"
for n in CC_RESIDENT CC_SCAN_SYM CC_DATA CC_STMT_R SMALLC99 CC_CD99; do cp "$repo/src/resident/$n.C" .; done
cp "$repo"/src/overlays/*.C "$repo"/src/resident/*.A99 "$repo/OVLMAP.TXT" .
# runtime objects and libraries, under the upper-case names the link uses
for f in "$repo"/lib/*; do cp "$f" "$(basename "$f" | tr a-z A-Z)"; done
sed -i 's/\r$//' ./*.C ./*.A99 OVLMAP.TXT          # Windows text mode does this
for f in ./*.C; do ln -sf "$(basename "$f")" "${f%.C}.c"; done   # smallcp opens NAME.c

echo "== compile"
# the module list is make_smallc99.ps1's own, so a branch that adds one builds
modules=$(sed -n 's/^Compile-C "\([A-Z0-9_]*\)".*/\1/p' "$repo/make_smallc99.ps1")
mainmod=$(sed -n 's/^Compile-C-Main "\([A-Z0-9_]*\)".*/\1/p' "$repo/make_smallc99.ps1")
[ -n "$modules" ] && [ -n "$mainmod" ] || { echo "*** no Compile-C list in make_smallc99.ps1"; exit 1; }
for n in $modules; do
  "$bin/smallcp" -C -M "$n" > "$n.CLOG" 2>&1 || true
  grep -q "Errors:[[:space:]]*0" "$n.CLOG" || { echo "*** compile $n"; tail -20 "$n.CLOG"; exit 1; }
done
"$bin/smallcp" -C "$mainmod" > "$mainmod.CLOG" 2>&1 || true
grep -q "Errors:[[:space:]]*0" "$mainmod.CLOG" || { echo "*** compile $mainmod"; tail -20 "$mainmod.CLOG"; exit 1; }

echo "== assemble"
overlays=$(awk '!/^#/ && NF >= 4 && $1 != "guest" {print $1}' OVLMAP.TXT)
for n in $overlays SMALLC99 CC_PORT OVCALL CC_CD99 CC_RESIDENT CC_SCAN_SYM CC_DATA OVLMGR SPYOUT CC_STRU; do
  ln -sf "$n.A99" "C:$n.A99"                 # r99 names its files DRIVE:NAME
  "$bin/r99" "$n" SCHC > "$n.ALOG" 2>&1 || true
  rm -f "C:$n.A99"
  [ -f "C:$n.R99" ] && mv -f "C:$n.R99" "$n.R99"
  grep -q "No error(s)" "$n.ALOG" || { echo "*** assemble $n"; tail -20 "$n.ALOG"; exit 1; }
done

echo "== link"
pages=""
for n in $overlays; do pages="$pages $n.R99"; done
rm -f SMALLC99.EXE
"$bin/link99" -O1000 -M -S -YOVLMAP.TXT SMALLC99.EXE \
  SMALLC99.R99 CC_PORT.R99 OVCALL.R99 OVLMGR.R99 CC_RESIDENT.R99 CC_SCAN_SYM.R99 CC_CD99.R99 CC_DATA.R99 \
  CALL.R99 IOCORE.R99 IOOPEN.R99 IOREAD.R99 IOWRITE.R99 CBDOS.R99 SPYOUT.R99 CC_STRU.R99 \
  $pages CLIB99.LIB > LINK.LOG 2>&1 || true
if grep -qiE '^\s*-\s*(Unresolved|Error):|^\s*\*{3}\s*FATAL' LINK.LOG || [ ! -s SMALLC99.EXE ]; then
  echo "*** link"; grep -iE 'Unresolved|Error:|FATAL' LINK.LOG | head; exit 1
fi
grep -q "Version 3.10.3" LINK.LOG || { echo "*** wrong LINK99 version"; exit 1; }
echo "built $out/SMALLC99.EXE ($(wc -c < SMALLC99.EXE) bytes)"
