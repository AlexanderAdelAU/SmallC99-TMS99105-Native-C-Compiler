/* stands in for the MinGW fcntl.h in Includes/ when building r99 */
#include </usr/include/fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#ifndef O_BINARY
#define O_BINARY 0
#endif
#define _O_RDWR   O_RDWR
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_CREAT  O_CREAT
#define _O_TRUNC  O_TRUNC
#define _O_BINARY 0
#define _O_TEXT   0
#define _S_IREAD  0400
#define _S_IWRITE 0200
