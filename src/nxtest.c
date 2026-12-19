// nxtest: does Wine-on-Rosetta enforce no-execute (PAGE_READONLY) on code that was already executed (translated)?
#include <windows.h>
#include <stdio.h>
static volatile LONG faults, kind; static unsigned char *pg;
static LONG CALLBACK veh(EXCEPTION_POINTERS *e) { if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    if ((unsigned char*)e->ExceptionRecord->ExceptionInformation[1] < pg || (unsigned char*)e->ExceptionRecord->ExceptionInformation[1] >= pg + 4096) return EXCEPTION_CONTINUE_SEARCH;
    kind = (LONG)e->ExceptionRecord->ExceptionInformation[0]; InterlockedIncrement(&faults); DWORD o; VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &o); return EXCEPTION_CONTINUE_EXECUTION; }
int main(int argc, char **argv) { FILE *o = fopen(argc > 1 ? argv[1] : "nxtest.txt", "w"); if (!o) return 1;
    pg = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); static const unsigned char code[] = { 0xb8, 42, 0, 0, 0, 0xc3 }; memcpy(pg, code, sizeof code);
    int (*f)(void) = (int(*)(void))pg; DWORD old; AddVectoredExceptionHandler(1, veh); VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old);
    int sum = 0; for (int i = 0; i < 1000; i++) sum += f();
    fprintf(o, "warm: sum=%d faults=%ld\n", sum, faults);
    int ok = 0; for (int i = 0; i < 200; i++) { LONG b = faults; VirtualProtect(pg, 4096, PAGE_READONLY, &old); volatile unsigned char rd = pg[0]; (void)rd; LONG mid = faults; int v = f(); if (mid == b && faults == b + 1 && v == 42) ok++; }
    fprintf(o, "readonly cycles: %d/200 behaved (read free, execute faulted once), last fault kind=%ld (8=execute)\n", ok, kind);
    LARGE_INTEGER a, b, fq; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&a); for (int i = 0; i < 2000; i++) { VirtualProtect(pg, 4096, PAGE_READONLY, &old); f(); } QueryPerformanceCounter(&b);
    fprintf(o, "fault+reprotect round trip: %.1f us\n", (b.QuadPart - a.QuadPart) * 1e6 / fq.QuadPart / 2000); fclose(o); return 0; }
