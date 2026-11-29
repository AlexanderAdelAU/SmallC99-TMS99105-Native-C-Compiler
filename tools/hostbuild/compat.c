/* compat.c - the MinGW/MSVC library calls the host tools use */
#include <strings.h>
int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
int strnicmp(const char *a, const char *b, unsigned long n) { return strncasecmp(a, b, n); }
int kbhit(void) { return 0; }
int getch(void) { return 0; }
