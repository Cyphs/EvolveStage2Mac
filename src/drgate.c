// drgate: companion to drshim, loaded into the Modded Evolve client (ModdedEvolveLauncher.exe) by drwatch.
// The client's stall recorder suspends the game's main thread from this process to read where it is. Under Wine on
// Apple Silicon a suspend that lands while that thread takes one of drshim's execute faults makes Wine abort the
// thread. drgate hooks NtSuspendThread here and, when the target is the breakpoint owner published by drshim in the
// shared section "drshim_gate", first asks that thread to park at a safe point. Nothing else is changed.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
typedef struct { volatile LONG lock, ack; volatile DWORD tid, owner_tid, pid; volatile LONG remote, remote_parked; } SG;
static SG *sg; static FILE *lg; static volatile LONG nlog;
static void L(const char *fmt, ...) { if (!lg) return; SYSTEMTIME t; GetLocalTime(&t); va_list a; va_start(a, fmt); fprintf(lg, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds); vfprintf(lg, fmt, a); fputc('\n', lg); fflush(lg); va_end(a); }
// The section belongs to one run of the game. When the game is closed and started again while the client stays open,
// the new game process makes a new section, so the view of the old one is dropped as soon as that game has exited.
static HANDLE game;   /* the game process the mapped section came from */
static SG *shared(void) {
    static volatile LONG busy; SG *cur = sg;
    if (cur && !(game && WaitForSingleObject(game, 0) == WAIT_OBJECT_0)) return cur;
    if (InterlockedCompareExchange(&busy, 1, 0)) return NULL;   /* another thread is reconnecting: this one suspend goes ungated */
    if (sg) { sg = NULL; CloseHandle(game); game = NULL; }   /* the old view (one page) stays mapped: another thread may still be using it */
    HANDLE m = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "drshim_gate"); if (!m) { InterlockedExchange(&busy, 0); return NULL; }
    SG *v = (SG*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 4096); CloseHandle(m); if (!v) { InterlockedExchange(&busy, 0); return NULL; }
    HANDLE p = v->pid ? OpenProcess(SYNCHRONIZE, FALSE, v->pid) : NULL;
    if (!p || WaitForSingleObject(p, 0) == WAIT_OBJECT_0) { if (p) CloseHandle(p); UnmapViewOfFile(v); InterlockedExchange(&busy, 0); return NULL; }   /* left over from a game that is gone */
    game = p; sg = v; nlog = 0; L("gate section opened (game pid %lu)", v->pid); InterlockedExchange(&busy, 0); return v; }
typedef NTSTATUS (NTAPI *pSusp)(HANDLE, ULONG *); static pSusp oSusp;
static DWORD tid_res(HANDLE h, DWORD *pid) { HANDLE d = NULL; DWORD t = GetThreadId(h); *pid = t ? GetProcessIdOfThread(h) : 0; if (t) return t;
    if (DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0)) { t = GetThreadId(d); *pid = GetProcessIdOfThread(d); CloseHandle(d); } return t; }
static NTSTATUS NTAPI hSusp(HANDLE h, ULONG *prev) { SG *g; DWORD pid = 0, t;
    if (h == (HANDLE)-2 || !(g = shared()) || !g->owner_tid) return oSusp(h, prev);
    t = tid_res(h, &pid); if (t ? (t != g->owner_tid || (pid && pid != g->pid)) : 0) return oSusp(h, prev);   /* a thread we cannot name is taken to be the owner */
    if (t && pid == GetCurrentProcessId()) return oSusp(h, prev);
    InterlockedIncrement(&g->remote); if (InterlockedIncrement(&nlog) <= 5) L("suspend of the game's breakpoint owner tid=%lu (resolved tid=%lu pid=%lu)", g->owner_tid, t, pid);
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    while (InterlockedCompareExchange(&g->lock, 1, 0)) { SwitchToThread(); QueryPerformanceCounter(&b); if ((b.QuadPart - a.QuadPart) * 1000 > f.QuadPart * 50) break; }
    QueryPerformanceCounter(&a); InterlockedExchange(&g->ack, 0); g->tid = g->owner_tid;
    for (;;) { if (g->ack) { InterlockedIncrement(&g->remote_parked); break; } QueryPerformanceCounter(&b); if ((b.QuadPart - a.QuadPart) * 1000 > f.QuadPart * 4) break; YieldProcessor(); }
    NTSTATUS r = oSusp(h, prev);
    QueryPerformanceCounter(&a); do { YieldProcessor(); QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000000 < f.QuadPart * 400);
    g->tid = 0; InterlockedExchange(&g->lock, 0); return r; }
static void *hook(const char *name, void *fn, uint8_t *slot) {
    uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), name); static const uint8_t sig[] = {0x4c,0x8b,0xd1,0xb8};
    if (!p || memcmp(p, sig, 4) || p[0x15] != 0xeb) { L("hook %s: unexpected stub", name); return NULL; }
    memcpy(slot, p, 32); DWORD old; VirtualProtect(p, 16, PAGE_EXECUTE_READWRITE, &old);
    uint8_t j[14] = {0xff,0x25,0,0,0,0}; *(uint64_t*)(j + 6) = (uint64_t)fn; memcpy(p, j, 14);
    VirtualProtect(p, 16, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 16); return slot; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) { (void)r; if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h);
        char lp[MAX_PATH]; DWORD n = GetModuleFileNameA(h, lp, sizeof lp - 8); char *dot = n ? strrchr(lp, '.') : NULL; if (dot) { strcpy(dot, ".log"); lg = fopen(lp, "a"); }
        uint8_t *tramp = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        oSusp = (pSusp)tramp; if (!tramp || !hook("NtSuspendThread", hSusp, tramp)) { oSusp = NULL; L("drgate: NtSuspendThread not hooked"); } else L("drgate attached to pid=%lu", GetCurrentProcessId()); }
    return TRUE; }
