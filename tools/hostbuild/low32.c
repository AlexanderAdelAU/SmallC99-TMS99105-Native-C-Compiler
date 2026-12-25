/* low32.c - run a 32-bit-minded K&R program on 64-bit Linux.
 * Linked -no-pie, so code, data and .bss sit below 4GB; this file also
 * puts the stack in .bss, keeps malloc on brk (no high mmap blocks) and
 * copies argv low, so every pointer the program keeps in an int fits.
 * Define INTARGV when the program declares "int *argv".               */
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <ucontext.h>
int real_main();
static char lowstack[16 << 20] __attribute__((aligned(64)));
static char argbuf[8192];
#ifdef INTARGV
static int argvec[128];
#else
static char *argvec[128];
#endif
static int nargs, rc;
static ucontext_t mainctx, progctx;
static void trampoline(void) { rc = real_main(nargs, argvec); }
int main(int argc, char **argv)
{
    int i; char *p = argbuf;
    mallopt(M_MMAP_THRESHOLD, 1 << 30);
    mallopt(M_MMAP_MAX, 0);
    for (i = 0; i < argc && i < 127; i++) {
        strcpy(p, argv[i]);
#ifdef INTARGV
        argvec[i] = (int)(long)p;
#else
        argvec[i] = p;
#endif
        p += strlen(p) + 1;
    }
    argvec[i] = 0;
    nargs = i;
    getcontext(&progctx);
    progctx.uc_stack.ss_sp = lowstack;
    progctx.uc_stack.ss_size = sizeof lowstack;
    progctx.uc_link = &mainctx;
    makecontext(&progctx, trampoline, 0);
    swapcontext(&mainctx, &progctx);
    return rc;
}
