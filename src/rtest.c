/* rtest: kills Wine threads under Rosetta 2 by colliding execute faults with suspends.
 *
 * Started as an attempt to reproduce a Wine freeze (fd_cache_mutex left locked) seen in
 * Evolve Stage 2 under CrossOver 26.3 on Apple Silicon; see
 * https://github.com/Cyphs/evolve-mac-drshim. It did not reproduce that freeze. It reproduces
 * something else: worker threads that take execute faults while another thread suspends them
 * are ended by Wine with "nested exception on signal stack", one by one, until none are left.
 *
 * What it does:
 *   - worker threads loop: create, wait on and close an event and a mutex, call a function on
 *     a no-execute page (faults=1), and every 8th pass query a file;
 *   - a vectored exception handler catches each execute fault and performs that page's "ret"
 *     itself, the way a breakpoint emulator would;
 *   - a suspender thread suspends each worker in turn, reads its context (CONTEXT_FULL plus
 *     debug registers), optionally writes the debug registers back (setctx=1), and resumes it;
 *   - with churn=1 another thread keeps starting and ending batches of 4 short threads.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o rtest.exe rtest.c   (or x86_64-w64-mingw32-clang)
 * Run:   wine rtest.exe [workers=16] [seconds=600] [setctx=1] [faults=0] [churn=0]
 *   setctx  1: suspend, get context, set debug registers, resume
 *           0: suspend, get context, resume
 *          -1: no suspender thread
 *   faults  1: each worker pass takes one execute fault
 *   churn   1: start the thread churner
 *
 * Output: a progress line every 5 s (total worker passes, successful suspends, faults handled,
 * churn batches). When worker progress stops for 10 s it prints "FREEZE", then each worker's
 * state (alive or ENDED, exit code) and the number of failed SuspendThread calls (a suspend of
 * an ended thread fails, so the suspender keeps spinning). It always runs the full time and
 * exits with 0; check the output, not the exit code.
 *
 * Results (Apple M4, macOS 27.3, CrossOver 26.3.0.39832 under Rosetta 2, MSync on, 16 workers).
 * "FREEZE at N s" means worker progress had already stopped for 10 s at N s.
 *
 *   ntdll.so                         setctx faults churn  result
 *   26.3 + lock logging                 1     0      0    no freeze in 6 min
 *   26.3 + lock logging                 1     0      1    no freeze in 2 min
 *   26.3 + lock logging                 1     1      1    FREEZE at 33, 42, 56 s (3 runs)
 *   26.3 + lock logging                 1     1      0    FREEZE at 50 s
 *   26.3 + lock logging                 0     1      0    FREEZE at 52 s
 *   26.3 + lock logging                -1     1      0    no freeze in 150 s (no suspends)
 *   stock CrossOver 26.3                0     1      0    FREEZE at 82 s; FREEZE at 54 s, all 16 workers ENDED
 *   26.3 + FineWine 0014                0     1      0    FREEZE at 97 s, all 16 ENDED, 0 retries
 *   26.3 + 0014 + thread-exit logging   0     1      0    FREEZE at 57 s, all 16 ENDED, each through abort_thread(1), 0 retries
 *   26.3 + 0014 + retry any fault
 *          at _sigtramp                 0     1      0    no freeze in 180 s, 22 retries
 *
 * With WINEDEBUG=err+all each ended worker logs "nested exception on signal stack" with the
 * address of _sigtramp. With the retry build every one of the 22 faults at _sigtramp was a
 * SIGBUS (trap 14, page fault) at the no-execute page's address, during delivery of SIGUSR1,
 * and one retry was enough each time.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define MAXW 64
static volatile LONG64 work_count[MAXW];
static volatile LONG64 susp_count, susp_fail;
static HANDLE workers[MAXW];
static int nworkers = 16, setctx = 1;
static HANDLE file;
static int faults = 0, churn = 0;
static void (*nx_func)(void);
static volatile LONG64 fault_count, churn_count;

/* execute faults on a no-execute page, handled like a breakpoint emulator would:
 * the handler performs the page's "ret" itself */
static LONG CALLBACK veh( EXCEPTION_POINTERS *ep )
{
    EXCEPTION_RECORD *rec = ep->ExceptionRecord;
    CONTEXT *ctx = ep->ContextRecord;
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->ExceptionInformation[0] == 8 &&
        rec->ExceptionInformation[1] == (ULONG_PTR)nx_func)
    {
        ctx->Rip = *(ULONG64 *)ctx->Rsp;
        ctx->Rsp += 8;
        InterlockedIncrement64( &fault_count );
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD WINAPI short_thread( void *arg )
{
    HANDLE ev = CreateEventW( NULL, TRUE, FALSE, NULL );
    WaitForSingleObject( ev, 0 );
    CloseHandle( ev );
    return 0;
}

static DWORD WINAPI churner( void *arg )
{
    for (;;)
    {
        HANDLE t[4];
        int i;
        for (i = 0; i < 4; i++) t[i] = CreateThread( NULL, 0, short_thread, NULL, 0, NULL );
        WaitForMultipleObjects( 4, t, TRUE, 5000 );
        for (i = 0; i < 4; i++) CloseHandle( t[i] );
        InterlockedIncrement64( &churn_count );
        Sleep( 5 );
    }
    return 0;
}

static DWORD WINAPI worker( void *arg )
{
    int id = (int)(INT_PTR)arg;
    for (;;)
    {
        HANDLE ev = CreateEventW( NULL, TRUE, FALSE, NULL );
        HANDLE mx = CreateMutexW( NULL, FALSE, NULL );
        WaitForSingleObject( ev, 0 );
        WaitForSingleObject( mx, 0 );
        ReleaseMutex( mx );
        CloseHandle( ev );
        CloseHandle( mx );
        if (faults) nx_func();
        if ((work_count[id] & 7) == 0)
        {
            BY_HANDLE_FILE_INFORMATION info;
            GetFileInformationByHandle( file, &info );
        }
        InterlockedIncrement64( &work_count[id] );
    }
    return 0;
}

static DWORD WINAPI suspender( void *arg )
{
    unsigned int i = 0;
    for (;;)
    {
        HANDLE t = workers[i++ % nworkers];
        CONTEXT ctx;
        if (SuspendThread( t ) == (DWORD)-1) { InterlockedIncrement64( &susp_fail ); continue; }
        memset( &ctx, 0, sizeof(ctx) );
        ctx.ContextFlags = CONTEXT_FULL | CONTEXT_DEBUG_REGISTERS;
        GetThreadContext( t, &ctx );
        if (setctx)
        {
            ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            SetThreadContext( t, &ctx );
        }
        ResumeThread( t );
        InterlockedIncrement64( &susp_count );
        if (!(i % 4)) Sleep( 0 );
    }
    return 0;
}

int main( int argc, char **argv )
{
    int seconds = 600, i, stalled = 0;
    LONG64 last = -1;
    char path[MAX_PATH];

    if (argc > 1) nworkers = atoi( argv[1] );
    if (argc > 2) seconds = atoi( argv[2] );
    if (argc > 3) setctx = atoi( argv[3] );
    if (argc > 4) faults = atoi( argv[4] );
    if (argc > 5) churn = atoi( argv[5] );
    if (faults)
    {
        DWORD old;
        unsigned char *page = VirtualAlloc( NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE );
        page[0] = 0xc3;
        VirtualProtect( page, 4096, PAGE_READWRITE, &old );
        nx_func = (void (*)(void))page;
        AddVectoredExceptionHandler( 1, veh );
    }
    if (nworkers < 1) nworkers = 1;
    if (nworkers > MAXW) nworkers = MAXW;

    GetModuleFileNameA( NULL, path, sizeof(path) );
    file = CreateFileA( path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL );

    for (i = 0; i < nworkers; i++)
        workers[i] = CreateThread( NULL, 0, worker, (void *)(INT_PTR)i, 0, NULL );
    if (setctx >= 0) CreateThread( NULL, 0, suspender, NULL, 0, NULL );
    if (churn) CreateThread( NULL, 0, churner, NULL, 0, NULL );

    printf( "rtest: %d workers, %d s, setctx=%d faults=%d churn=%d\n", nworkers, seconds, setctx, faults, churn );
    fflush( stdout );
    for (i = 0; i < seconds; i++)
    {
        LONG64 total = 0;
        int j;
        Sleep( 1000 );
        for (j = 0; j < nworkers; j++) total += work_count[j];
        if (!(i % 5))
        {
            printf( "rtest: %4d s  work %lld  suspends %lld  faults %lld  thread batches %lld\n", i + 1, total, susp_count, fault_count, churn_count );
            fflush( stdout );
        }
        if (total == last)
        {
            if (++stalled >= 10)
            {
                printf( "rtest: FREEZE at %d s: no progress for 10 s (work %lld, suspends %lld)\n", i + 1, total, susp_count );
                fflush( stdout );
                stalled = -1000000;
                for (j = 0; j < nworkers; j++)
                {
                    DWORD code = 0;
                    GetExitCodeThread( workers[j], &code );
                    printf( "rtest: worker %2d count %lld %s exit 0x%lx\n", j, work_count[j],
                            WaitForSingleObject( workers[j], 0 ) == WAIT_OBJECT_0 ? "ENDED" : "alive", code );
                }
                printf( "rtest: failed suspends %lld\n", susp_fail );
                fflush( stdout );
            }
        }
        else stalled = 0;
        last = total;
    }
    printf( "rtest: done, no freeze\n" );
    fflush( stdout );
    ExitProcess( 0 );
}
