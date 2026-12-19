// drtest: what does Wine-on-Rosetta do with debug registers?
// 1) set DR0/DR7 on self via SetThreadContext (from a helper thread, like real code does)
// 2) read back via GetThreadContext: are values kept?
// 3) execute the target: does EXCEPTION_SINGLE_STEP fire?
// 4) trap flag single-step: does it fire?
#include <windows.h>
#include <stdio.h>

static volatile LONG hits_bp = 0, hits_tf = 0;
static FILE *o;

__declspec(noinline) static int target(int x) { return x * 3 + 1; }

static LONG CALLBACK veh(EXCEPTION_POINTERS *e) {
    DWORD c = e->ExceptionRecord->ExceptionCode;
    if (c == EXCEPTION_SINGLE_STEP) {
        if ((void*)e->ContextRecord->Rip == (void*)target) {
            InterlockedIncrement(&hits_bp);
            e->ContextRecord->Dr7 = 0; e->ContextRecord->EFlags |= 0x10000; // RF
        } else InterlockedIncrement(&hits_tf);
        e->ContextRecord->EFlags &= ~0x100;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static HANDLE mainThread;
static DWORD WINAPI setter(LPVOID p) { (void)p;
    SuspendThread(mainThread);
    CONTEXT c = {0}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    BOOL g1 = GetThreadContext(mainThread, &c);
    c.Dr0 = (DWORD64)target; c.Dr7 = 1; // local enable DR0, execute, len 1
    BOOL s = SetThreadContext(mainThread, &c);
    CONTEXT r = {0}; r.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    BOOL g2 = GetThreadContext(mainThread, &r);
    fprintf(o, "remote: get1=%d set=%d get2=%d readback Dr0=%llx (want %llx) Dr7=%llx (want 1)\n",
            g1, s, g2, (unsigned long long)r.Dr0, (unsigned long long)(DWORD64)target, (unsigned long long)r.Dr7);
    ResumeThread(mainThread);
    return 0;
}

int main(int argc, char **argv) {
    o = fopen(argc > 1 ? argv[1] : "drtest2.txt", "w"); if (argc > 2) { HMODULE m = LoadLibraryA(argv[2]); if (o) fprintf(o, "loaded shim=%p\n", (void*)m); }
    if (!o) return 1;
    AddVectoredExceptionHandler(1, veh);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    HANDLE t = CreateThread(NULL, 0, setter, NULL, 0, NULL);
    WaitForSingleObject(t, 5000);
    int v = target(5);
    fprintf(o, "exec target -> %d, DR breakpoint hits=%ld (Windows: 1)\n", v, hits_bp);

    // self get after
    CONTEXT c = {0}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    GetThreadContext(GetCurrentThread(), &c);
    fprintf(o, "self readback after: Dr0=%llx Dr6=%llx Dr7=%llx\n", (unsigned long long)c.Dr0, (unsigned long long)c.Dr6, (unsigned long long)c.Dr7);

    // trap flag
    LONG before = hits_tf;
    __asm__ volatile("pushfq; orq $0x100,(%%rsp); popfq; nop; nop" ::: "memory");
    fprintf(o, "trap-flag single-step hits=%ld (Windows: 1)\n", hits_tf - before);

    // int3 handled by VEH?
    fprintf(o, "done\n");
    fclose(o);
    return 0;
}
