#!/usr/bin/env python3
"""mkmonitor.py LISTING.L99 OUT.IMG

Builds the 4K ROM image (>F000->FFFF) that sbcemu -M loads, from the r99
listing of DISC_MONITOR (r99 MON SCLCHC with MON.A99 = DISC_MONITOR_V55F.A99).
"""
import re, sys
img = bytearray(b'\xff' * 0x1000)
for line in open(sys.argv[1], encoding='latin-1'):
    m = re.match(r'^  ([0-9A-F]{4})   ([0-9A-F ]{0,13})', line)
    if not m:
        continue
    a = int(m.group(1), 16)
    if a < 0xF000:
        continue
    for g in m.group(2).split():
        if not re.fullmatch(r'[0-9A-F]{2}|[0-9A-F]{4}', g):
            break
        for k in range(0, len(g), 2):
            img[a - 0xF000] = int(g[k:k + 2], 16)
            a += 1
open(sys.argv[2], 'wb').write(img)
