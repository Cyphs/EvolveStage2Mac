// tstress <tid> <seconds> [sleep_ms]: repeatedly suspend, read the context of, and resume a thread in another process.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) { if (argc < 3) return 2; DWORD tid = atoi(argv[1]); int secs = atoi(argv[2]); int ms = argc > 3 ? atoi(argv[3]) : 1; if (argc > 4) printf("loaded %s: %p\n", argv[4], (void*)LoadLibraryA(argv[4]));
    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | SYNCHRONIZE, FALSE, tid); if (!h) { printf("open failed %lu\n", GetLastError()); return 1; }
    DWORD t0 = GetTickCount(); long n = 0; CONTEXT c;
    while (GetTickCount() - t0 < (DWORD)secs * 1000) { if (WaitForSingleObject(h, 0) == WAIT_OBJECT_0) { printf("THREAD DEAD after %ld rounds, %lu ms\n", n, GetTickCount() - t0); return 0; }
        if (SuspendThread(h) == (DWORD)-1) { printf("suspend failed %lu after %ld\n", GetLastError(), n); return 0; } c.ContextFlags = CONTEXT_CONTROL; GetThreadContext(h, &c); ResumeThread(h); n++; if (ms >= 0) Sleep(ms); }
    printf("thread alive after %ld rounds\n", n); return 0; }
