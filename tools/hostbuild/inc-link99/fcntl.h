/* stands in for the MinGW fcntl.h in Includes/ when building link99
   (no unistd.h: link99 defines its own link()) */
#include </usr/include/fcntl.h>
#ifndef O_BINARY
#define O_BINARY 0
#endif
