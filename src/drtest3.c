// drtest3: code on a page that holds a debug-register breakpoint gets rewritten while the shim is active.
// f() and g() live on one private page; DR0 = g. f is called (so the shim has seen it), then patched two ways:
//  A) VirtualProtect RW -> write -> VirtualProtect back      B) page left writable, plain write
// Expected everywhere: f returns the patched value, g still raises a breakpoint hit each call.
#include <windows.h>
#include <stdio.h>
#include <string.h>
static volatile LONG hits; static unsigned char *pg; static FILE *o; static HANDLE mainThread;
typedef int (*fn)(void);
// called from the breakpoint page: looks at its return address, walks the stack, and takes a hardware exception
static volatile LONG helper_calls, helper_badret, helper_shortwalk, bps; extern char __ImageBase;
__declspec(noinline) static void helper(void) { void *ra = __builtin_return_address(0); void *bt[16]; USHORT n = RtlCaptureStackBackTrace(0, 16, bt, NULL); int inmain = 0;
    for (int i = 1; i < n; i++) if ((char*)bt[i] > &__ImageBase && (char*)bt[i] < &__ImageBase + 0x100000) inmain = 1;
    InterlockedIncrement(&helper_calls); if ((unsigned char*)ra != pg + 0x1E) InterlockedIncrement(&helper_badret); if (!inmain) InterlockedIncrement(&helper_shortwalk);
    if ((helper_calls % 10) == 0) __debugbreak(); }
static LONG CALLBACK veh(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP && (unsigned char*)e->ContextRecord->Rip == pg + 0x100) { InterlockedIncrement(&hits); e->ContextRecord->EFlags |= 0x10000; return EXCEPTION_CONTINUE_EXECUTION; }
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT) { InterlockedIncrement(&bps); e->ContextRecord->Rip++; return EXCEPTION_CONTINUE_EXECUTION; }
    return EXCEPTION_CONTINUE_SEARCH; }
static DWORD WINAPI setter(LPVOID p) { (void)p; SuspendThread(mainThread); CONTEXT c = {0}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS; c.Dr0 = (DWORD64)(pg + 0x100); c.Dr7 = 1; SetThreadContext(mainThread, &c); ResumeThread(mainThread); return 0; }
int main(int argc, char **argv) {
    o = fopen(argc > 1 ? argv[1] : "drtest3.txt", "w"); if (!o) return 1; if (argc > 2) fprintf(o, "loaded shim=%p\n", (void*)LoadLibraryA(argv[2]));
    pg = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    // f: sub rsp,28; ecx=3; L: call h; dec ecx; jnz L; mov rax,helper; call rax; mov eax,1; add rsp,28; ret
    // h (+0x40): lea rax,[rip+2]; jmp rax; ret          g (+0x100): mov eax,7; ret
    static unsigned char f[] = { 0x48,0x83,0xEC,0x28, 0xB9,3,0,0,0, 0xE8,0x32,0,0,0, 0xFF,0xC9, 0x75,0xF7, 0x48,0xB8,0,0,0,0,0,0,0,0, 0xFF,0xD0, 0xB8,1,0,0,0, 0x48,0x83,0xC4,0x28, 0xC3 };
    { void *hp = (void*)helper; memcpy(f + 0x14, &hp, 8); }
    memcpy(pg, f, sizeof f); { static const unsigned char h[] = { 0x48,0x8D,0x05,0x02,0,0,0, 0xFF,0xE0, 0xC3 }; memcpy(pg + 0x40, h, sizeof h); }
    static const unsigned char g[] = { 0xB8,7,0,0,0, 0xC3 }; memcpy(pg + 0x100, g, sizeof g);
    DWORD old; VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old);
    AddVectoredExceptionHandler(1, veh);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    WaitForSingleObject(CreateThread(NULL, 0, setter, NULL, 0, NULL), 5000);
    int r1 = 0; for (int i = 0; i < 50; i++) r1 += ((fn)pg)(); int g1 = ((fn)(pg + 0x100))();
    fprintf(o, "before patch: f x50 = %d (want 50), g = %d (want 7), hits = %ld (want 1)\n", r1, g1, hits);
    BOOL ok = VirtualProtect(pg, 4096, PAGE_READWRITE, &old); pg[0x1F] = 2; DWORD old2; VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old2);
    int r2 = 0; for (int i = 0; i < 50; i++) r2 += ((fn)pg)(); int g2 = ((fn)(pg + 0x100))();
    fprintf(o, "A protect/write/protect: ok=%d old=%lx (want 20) old2=%lx (want 4); f x50 = %d (want 100), g = %d, hits = %ld (want 2)\n", ok, old, old2, r2, g2, hits);
    VirtualProtect(pg, 4096, PAGE_EXECUTE_READWRITE, &old); ((fn)pg)(); pg[0x1F] = 3;
    int r3 = 0; for (int i = 0; i < 50; i++) r3 += ((fn)pg)(); int g3 = ((fn)(pg + 0x100))();
    fprintf(o, "B writable page, plain write: f x50 = %d (want 150), g = %d, hits = %ld (want 3)\n", r3, g3, hits);
    fprintf(o, "helper: calls=%ld (want 151) return address not the original=%ld (information only) stack walk without main=%ld (information only) breakpoints=%ld (want 15)\n", helper_calls, helper_badret, helper_shortwalk, bps);
    fprintf(o, "%s\n", r1 == 50 && r2 == 100 && r3 == 150 && hits == 3 && helper_calls == 151 && bps == 15 && old == 0x20 && old2 == 4 ? "PASS" : "FAIL"); fclose(o); return 0; }
