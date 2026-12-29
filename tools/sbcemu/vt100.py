#!/usr/bin/env python3
"""vt100.py - for shelltest.sh: read raw terminal output on stdin, print the screen lines a
simple VT100 would show (BS, CR, LF, BEL; printable overwrites)."""
import sys
data = sys.stdin.buffer.read()
lines = [[]]; col = 0
for b in data:
    cur = lines[-1]
    if b == 8: col = max(0, col - 1)
    elif b == 13: col = 0
    elif b == 10: lines.append([]); col = 0
    elif b == 7: pass
    elif b >= 32:
        while len(cur) <= col: cur.append(' ')
        cur[col] = chr(b); col += 1
for l in lines: print(''.join(l).rstrip())
