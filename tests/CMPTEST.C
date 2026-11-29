/*
** CMPTEST.C - every comparison, signed and unsigned, at the edge values,
** in both branch directions (if/&&: jump when false; ||: jump when true).
** Each branch result is checked against the stored value of the same
** comparison, which still goes through the _cc helpers.
*/
int v[7];
unsigned u[7];
int bad, n;
chk(got, want, what, i, j) int got, want, i, j; char *what; {
  ++n;
  if(got != want) { ++bad; printf("BAD %s i=%d j=%d got %d want %d\n", what, i, j, got, want); }
}
main() {
  int i, j, a, b, r;
  unsigned x, y;
  v[0] = -32768; v[1] = -2; v[2] = -1; v[3] = 0; v[4] = 1; v[5] = 2; v[6] = 32767;
  for(i = 0; i < 7; i++) u[i] = v[i];
  for(i = 0; i < 7; i++) for(j = 0; j < 7; j++) {
    a = v[i]; b = v[j]; x = u[i]; y = u[j];
    r = a == b; if(a == b) chk(1, r, "==", i, j); else chk(0, r, "==", i, j);
    r = a != b; if(a != b) chk(1, r, "!=", i, j); else chk(0, r, "!=", i, j);
    r = a <  b; if(a <  b) chk(1, r, "<",  i, j); else chk(0, r, "<",  i, j);
    r = a >  b; if(a >  b) chk(1, r, ">",  i, j); else chk(0, r, ">",  i, j);
    r = a <= b; if(a <= b) chk(1, r, "<=", i, j); else chk(0, r, "<=", i, j);
    r = a >= b; if(a >= b) chk(1, r, ">=", i, j); else chk(0, r, ">=", i, j);
    r = x <  y; if(x <  y) chk(1, r, "u<",  i, j); else chk(0, r, "u<",  i, j);
    r = x >  y; if(x >  y) chk(1, r, "u>",  i, j); else chk(0, r, "u>",  i, j);
    r = x <= y; if(x <= y) chk(1, r, "u<=", i, j); else chk(0, r, "u<=", i, j);
    r = x >= y; if(x >= y) chk(1, r, "u>=", i, j); else chk(0, r, "u>=", i, j);
    /* jump-when-true: || ; jump-when-false: && */
    chk((a < b || 0) ? 1 : 0, a < b, "||<", i, j);
    chk((a >= b || 0) ? 1 : 0, a >= b, "||>=", i, j);
    chk((x > y || 0) ? 1 : 0, x > y, "||u>", i, j);
    chk((x <= y || 0) ? 1 : 0, x <= y, "||u<=", i, j);
    chk((a <= b && 1) ? 1 : 0, a <= b, "&&<=", i, j);
    chk((a > b && 1) ? 1 : 0, a > b, "&&>", i, j);
    chk((a == b || a != b) ? 1 : 0, 1, "||==", i, j);
  }
  printf("tests: %d  passed: %d  failed: %d\n", n, n - bad, bad);
  if(bad == 0) printf("ALL COMPARE TESTS PASSED\n");
}
