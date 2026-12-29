#!/usr/bin/env python3
"""l99bin.py LISTING OUT.BIN BASE [END] - for shelltest.sh.
Rebuild the absolute image an r99 listing describes: every line
'  ADDR   HHHH HHHH ...' puts its bytes at ADDR.  Bytes from BASE to the
highest address written (or END) go to OUT.BIN; gaps (BSS) are zero."""
import re, sys
lst, out, base = sys.argv[1], sys.argv[2], int(sys.argv[3], 16)
mem = {}
for line in open(lst, errors='ignore'):
    m = re.match(r'  ([0-9A-F]{4})   ((?:[0-9A-F]{2,4} ?)+)\s', line[:24] + ' ')
    if not m: continue
    a = int(m.group(1), 16)
    for tok in m.group(2).split():
        for k in range(0, len(tok), 2):
            mem[a] = int(tok[k:k+2], 16); a += 1
hi = int(sys.argv[4], 16) if len(sys.argv) > 4 else max(k for k in mem if k >= base) + 1
img = bytes(mem.get(base + i, 0) for i in range(hi - base))
open(out, 'wb').write(img)
print(f"{out}: >{base:04X}->{hi-1:04X} ({len(img)} bytes)")
