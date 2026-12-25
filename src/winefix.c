/* winefix: keeps two Wine bugs on macOS from freezing games, without changing any file of Wine.
 *
 * It is loaded into an x86_64 Wine with DYLD_INSERT_LIBRARIES, so it only works with a Wine whose program allows that
 * (MetalSharp Wine, Wine Staging and Sikarugir's do). Both fixes are the ones from patches/, done from outside:
 *
 * 1. Lost signal mask (patches/0002). When a call into ntdll faults, Wine jumps out of it with longjmp. On macOS that
 *    restores the signal mask of the whole process instead of one thread, so another thread can be suspended in the
 *    middle of a server call and wait for ever. _setjmp and _longjmp leave the mask alone, so they are used instead.
 *
 * 2. Killed threads (patches/0006). Under Rosetta, a signal that arrives together with a page fault can fault on the
 *    first instruction of _sigtramp. Wine then finds itself on its signal stack and ends the thread ("nested exception
 *    on signal stack"). The kernel has already set up _sigtramp's registers, so returning from the fault handler
 *    delivers the signal again. This wraps Wine's SIGSEGV, SIGBUS and SIGILL handlers to do that, at most MAX_TRIES
 *    times in a row for one signal.
 *
 * It follows the patches in patches/, so like them it is under the LGPL 2.1 (wine/COPYING.LIB).
 *
 * Build: clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -fno-stack-protector -dynamiclib -o winefix.dylib winefix.c
 */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <setjmp.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <sys/ucontext.h>
#include <unistd.h>

typedef void (*handler_t)( int, siginfo_t *, void * );

enum { SLOTS = 256, MAX_TRIES = 8, WINDOW_NS = 1000000 };  /* under Rosetta mach_absolute_time counts in ns */

static _Atomic(handler_t) wine_handler[NSIG];
static uintptr_t sigtramp;
static _Atomic long total;
static struct { _Atomic uint64_t frame, last; _Atomic int tries; } slot[SLOTS];

/* The handlers below can run while the thread register still belongs to Windows code, so they use no thread-local
 * storage: no errno, no stack protector, no stdio. That is why this writes with a bare system call. */
static void say( const char *text, long value )
{
    char buf[96], digits[20];
    int len = 0, n = 0;
    register long rax __asm__("rax") = 0x2000000 | SYS_write;
    register long rdi __asm__("rdi") = 2;
    register char *rsi __asm__("rsi") = buf;
    register long rdx __asm__("rdx");

    while (*text && len < 64) buf[len++] = *text++;
    do digits[n++] = '0' + value % 10; while (value /= 10);
    while (n) buf[len++] = digits[--n];
    buf[len++] = '\n';
    rdx = len;
    __asm__ volatile( "syscall" : "+r"(rax), "+r"(rdx) : "r"(rdi), "r"(rsi) : "rcx", "r11", "memory", "cc" );
}

static void fault_handler( int sig, siginfo_t *info, void *context )
{
    const ucontext_t *uc = context;
    uintptr_t rip = uc->uc_mcontext->__ss.__rip, rsp = uc->uc_mcontext->__ss.__rsp;
    uintptr_t here = (uintptr_t)__builtin_frame_address( 0 );

    /* rsp just above this frame: the interrupted code was on this same signal stack */
    if (rip == sigtramp && rsp > here && rsp - here < 0x10000)
    {
        uint64_t now = mach_absolute_time();
        unsigned int i = ((uint32_t)(rsp >> 4) * 2654435761u) >> 24;

        if (atomic_load( &slot[i].frame ) != rsp || now - atomic_load( &slot[i].last ) > WINDOW_NS)
        {
            atomic_store( &slot[i].frame, rsp );
            atomic_store( &slot[i].tries, 0 );
        }
        atomic_store( &slot[i].last, now );
        if (atomic_fetch_add( &slot[i].tries, 1 ) < MAX_TRIES)
        {
            long count = atomic_fetch_add( &total, 1 ) + 1;
            if (count <= 20 || !(count & (count - 1))) say( "winefix: delivered a signal again, total ", count );
            return;
        }
        say( "winefix: gave up delivering, fault signal ", sig );
    }
    atomic_load( &wine_handler[sig] )( sig, info, context );
}

static int fix_sigaction( int sig, const struct sigaction *act, struct sigaction *old )
{
    int ret, ours = (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL);
    handler_t prev = ours ? atomic_load( &wine_handler[sig] ) : 0;
    struct sigaction copy;

    if (ours && act && sigtramp && (act->sa_flags & SA_SIGINFO) &&
        act->sa_sigaction != (handler_t)SIG_DFL && act->sa_sigaction != (handler_t)SIG_IGN)
    {
        copy = *act;
        atomic_store( &wine_handler[sig], copy.sa_sigaction );
        copy.sa_sigaction = fault_handler;
        act = &copy;
    }
    ret = sigaction( sig, act, old );
    if (!ret && old && ours && old->sa_sigaction == fault_handler) old->sa_sigaction = prev;
    return ret;
}

__attribute__((constructor)) static void init( void )
{
    sigtramp = (uintptr_t)dlsym( RTLD_DEFAULT, "_sigtramp" );
    say( "winefix: loaded, pid ", getpid() );  /* one line per Wine process, so a log shows the fix is there */
}

/* dyld ignores a replacement that is not in this file, so these pass straight on to the versions that leave the mask
 * alone. They must be plain jumps: setjmp has to see its caller's own stack frame. */
__asm__( ".text\n"
         "_fix_setjmp:  jmpq *__setjmp@GOTPCREL(%rip)\n"
         "_fix_longjmp: jmpq *__longjmp@GOTPCREL(%rip)\n" );
extern int fix_setjmp( jmp_buf );
extern void fix_longjmp( jmp_buf, int );

/* dyld points every use of "from" at "to" */
__attribute__((used, section("__DATA,__interpose"))) static const struct { const void *to, *from; } interpose[] =
{
    { (const void *)fix_sigaction, (const void *)sigaction },
    { (const void *)fix_setjmp,    (const void *)setjmp },
    { (const void *)fix_longjmp,   (const void *)longjmp },
};
