/* mslock: MSync deadlock in Wine on macOS, with no game and no DLLs.
 *
 * get_shm_slow() in dlls/ntdll/unix/msync.c holds a lock without blocking SIGUSR1. A thread
 * suspended inside it blocks the thread that suspended it, once that one calls
 * GetThreadContext() and needs the same lock, so it's never resumed.
 * patches/0007 fixes it.
 *
 * Four workers create events, set them and keep them open, so they keep reaching new pages of
 * MSync's object table. One thread suspends each worker in turn, reads its context and resumes it.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o mslock.exe mslock.c
 * Run:   wine mslock.exe <out.txt> [ctx=1] [events per worker=20000]     (ctx=0: don't read the context)
 *
 * CrossOver 26.3.0.39832, Apple M4, macOS 27.3:
 *   stock, MSync on                 DEADLOCK after 33,267 and 7,675 events
 *   patches 0006, 0002, 0001        DEADLOCK after 40,438 and 12,291 events
 *     the same with ctx=0           ok
 *     the same with MSync off       ok
 *   patches 0006, 0002, 0001, 0007  ok, 4 runs of 80,000 events and one of 240,000
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HANDLE workers[4];
static volatile LONG created[4], finished, step;
static volatile LONG64 suspends;
static int ctx = 1, per_worker = 20000;

static DWORD WINAPI worker( void *arg )
{
    int i, id = (int)(INT_PTR)arg;
    for (i = 0; i < per_worker; i++)
    {
        HANDLE event = CreateEventW( NULL, TRUE, FALSE, NULL );
        if (!event) break;
        SetEvent( event );
        created[id]++;
    }
    InterlockedIncrement( &finished );
    Sleep( INFINITE );
    return 0;
}

static DWORD WINAPI suspender( void *arg )
{
    unsigned int i;
    for (i = 0;; i++)
    {
        HANDLE thread = workers[i % 4];
        CONTEXT context;
        step = 1;
        SuspendThread( thread );
        step = 2;
        if (ctx)
        {
            context.ContextFlags = CONTEXT_FULL;
            GetThreadContext( thread, &context );
        }
        step = 3;
        ResumeThread( thread );
        suspends++;
    }
    return 0;
}

int main( int argc, char **argv )
{
    LONG total = 0, last = -1;
    int i, seconds, stalled = 0;
    FILE *out = argc > 1 ? fopen( argv[1], "w" ) : stdout;

    if (!out) return 1;
    if (argc > 2) ctx = atoi( argv[2] );
    if (argc > 3) per_worker = atoi( argv[3] );
    for (i = 0; i < 4; i++) workers[i] = CreateThread( NULL, 0, worker, (void *)(INT_PTR)i, 0, NULL );
    CreateThread( NULL, 0, suspender, NULL, 0, NULL );

    for (seconds = 0; seconds < 25 && finished < 4 && stalled < 4; seconds++)
    {
        Sleep( 1000 );
        total = created[0] + created[1] + created[2] + created[3];
        stalled = total == last ? stalled + 1 : 0;
        last = total;
    }
    total = created[0] + created[1] + created[2] + created[3];
    fprintf( out, "ctx=%d events %ld suspends %lld, suspender in step %ld (1 suspend, 2 get context, 3 resume): %s\n",
             ctx, total, suspends, step, finished == 4 ? "ok" : stalled >= 4 ? "DEADLOCK" : "unfinished, still moving" );
    fclose( out );
    TerminateProcess( GetCurrentProcess(), finished == 4 ? 0 : 2 );
    return 0;
}
