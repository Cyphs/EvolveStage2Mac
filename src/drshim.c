// drshim v20: x86 hardware execute breakpoints for programs running under Wine on Rosetta 2 (CrossOver on
// Apple Silicon), where debug registers do not exist. Loaded into the game process. No code bytes are modified.
//
// Debug registers: NtSetContextThread / NtGetContextThread / NtContinue are hooked and keep a per-thread shadow of
// DR0-3, DR6 and DR7. Pages holding an enabled breakpoint are kept PAGE_READONLY (readable, not executable), so
// data reads of them cost nothing and executing on them faults into a hook on KiUserExceptionDispatcher:
//   - the owner exactly at DRn  -> delivered as EXCEPTION_SINGLE_STEP with Dr6, like a real breakpoint
//   - anything else             -> the code is run a basic block at a time from a private copy ("block execution"
//                                  below); copies are dropped when the program writes to or re-protects the page.
//                                  Once a breakpoint has been hit, an int3 in the copies stands for it, which needs no fault.
//     Calls made from copied code return into the copy through landing pads, so a native callee coming back does
//     not fault again. Exceptions and stack walks are mapped back to the original addresses.
//
// Gate: Wine suspends a thread, or reads its context, by sending it a signal. If the signal lands at the instant
// the thread takes one of these execute faults, Wine aborts the thread ("nested exception on signal stack") and
// the program is left running with a dead main thread. Before anything suspends a breakpoint owner it is asked to
// park at a safe point first. The gate state is in a shared section so drgate.dll can do the same from another
// process (the Modded Evolve client suspends the game's main thread to record stalls).
//
// FSR guard: see "FSR guard" below. It only acts in a game that loads s2upscale.dll on a DXMT without
// SwapDeviceContextState.
//
// Memory pages: see "Pages in memory" below. It only acts on a Wine that reports every page as not in memory.
//
// False faults: see "False faults" below. Wine makes a page unreadable for a moment while a program writes to it with
// WriteProcessMemory. The program's writes to its own data are done directly, and a read that still fails is tried again.
//
// Rosetta's memory: see "Rosetta keeps a note" below. A thread slowly goes through all code in the process and sets its
// protection again, so that Rosetta drops what it remembers about code that ran before. Without that the game starts to
// stutter after a while.
//
// Environment switches, for testing: DRSHIM_SWEEP (ms between the steps of that walk, 0 turns it off), DRSHIM_SWEEP1 (seconds until it starts), DRSHIM_NOLEARN,
// DRSHIM_NOWRITEFIX, DRSHIM_NOFALSEFIX, DRSHIM_NOWSFIX, DRSHIM_NOFSRGUARD, DRSHIM_NOBLOCKS, DRSHIM_NOCACHERET, DRSHIM_FASTRET, DRSHIM_NOGATE,
// DRSHIM_STRESS (suspend the owner ~150 times a second), DRSHIM_STRESS2 (FlushProcessWriteBuffers likewise).
// Build: x86_64-w64-mingw32-gcc -O2 -shared -o drshim.dll drshim.c
// Log: drshim.log next to the DLL, started fresh on every load; the previous one is kept as drshim.prev.log.
#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>
#include <stdint.h>
#define MAXT 512
#define MAXP 64
#define TF 0x100
#define RF 0x10000
#define CTX_DR 0x00100010
typedef LONG NTSTATUS;
typedef NTSTATUS (NTAPI *pSetCtx)(HANDLE, const CONTEXT *);
typedef NTSTATUS (NTAPI *pGetCtx)(HANDLE, CONTEXT *);
typedef NTSTATUS (NTAPI *pCont)(CONTEXT *, BOOLEAN);
typedef struct { ULONG_PTR pg; DWORD prot; int closed; int open_cnt; int warm; } PG;
typedef struct { DWORD tid; HANDLE h; DWORD64 dr[4]; DWORD64 dr6, dr7; int stepping; int had_tf; int in_exc; ULONG_PTR rf_addr;
                 PG *spg[4]; int nspg; HANDLE susp[8]; int nsusp; DWORD step_tick; int late_step; ULONG_PTR last_rip, last_fa; struct RS *rs; } TS;
/* the landing pads taken off the stack for a breakpoint handler, so they can be put back when it continues */
typedef struct RS { int arm, n; struct { ULONG_PTR *q, pad, orig; } e[1000]; } RS;
static TS tab[MAXT]; static PG pgs[MAXP]; static int npg;
static SRWLOCK lk = SRWLOCK_INIT;
static pSetCtx oSet; static pGetCtx oGet; static pCont oCont0;
static uint8_t *tramp; static FILE *lg;
static volatile LONG npass; static volatile LONG nset, nhit, nstep, nretry, nwd, nlate, nbusy, ncont;
void *g_kiu_tramp;
#define HN 16384
static struct { ULONG_PTR rip; LONG cnt, exec; } hist[HN]; static LONG hdistinct;
static void hadd(ULONG_PTR rip, int exec) { unsigned i = (unsigned)((rip * 0x9E3779B97F4A7C15ull) >> 50) % HN;
    for (int k = 0; k < HN; k++, i = (i + 1) % HN) { if (hist[i].rip == rip) { hist[i].cnt++; if (exec) hist[i].exec++; return; } if (!hist[i].rip) { hist[i].rip = rip; hist[i].cnt = 1; hist[i].exec = exec; hdistinct++; return; } } }
static void L(const char *fmt, ...);
static DWORD d_tid[4]; static LONG d_cnt[4]; static ULONG_PTR d_lo = ~0ull, d_hi, d_last, d_first; static LONG d_wrap;
static void dadd(DWORD tid, ULONG_PTR fa) { for (int i = 0; i < 4; i++) { if (d_tid[i] == tid || !d_tid[i]) { d_tid[i] = tid; d_cnt[i]++; break; } }
    if (!d_first) d_first = fa;
    if (fa < d_last) d_wrap++;
    d_last = fa; if (fa < d_lo) d_lo = fa; if (fa > d_hi) d_hi = fa; }
static void stk(DWORD tid, const char *tag);
#define RN 64
static struct { DWORD tick, tid, code; ULONG_PTR rip, fa; DWORD fl; char what; } ring[RN]; static unsigned rpos; static int rdumps;
static void radd(char what, DWORD tid, EXCEPTION_RECORD *r, CONTEXT *c) { unsigned i = rpos++ % RN; ring[i].tick = GetTickCount(); ring[i].tid = tid; ring[i].code = r ? r->ExceptionCode : 0;
    ring[i].rip = c ? c->Rip : 0; ring[i].fa = (r && r->NumberParameters >= 2) ? r->ExceptionInformation[1] : 0; ring[i].fl = c ? c->EFlags : 0; ring[i].what = what; }
static void rdump(const char *why) { if (rdumps++ > 5) return; L("RING (%s):", why); for (unsigned k = 0; k < RN; k++) { unsigned i = (rpos + k) % RN; if (!ring[i].what) continue;
        L("   %c t=%lu tid=%lu code=%lx rip=%llx fa=%llx efl=%lx", ring[i].what, ring[i].tick, ring[i].tid, ring[i].code, (unsigned long long)ring[i].rip, (unsigned long long)ring[i].fa, ring[i].fl); } }
static void hreport(void) { LONG tot = 0, ex = 0; ULONG_PTR lo = ~0ull, hi = 0;
    for (int i = 0; i < HN; i++) if (hist[i].rip) { tot += hist[i].cnt; ex += hist[i].exec; if (hist[i].exec) { if (hist[i].rip < lo) lo = hist[i].rip; if (hist[i].rip > hi) hi = hist[i].rip; } }
    L("  interval: steps=%ld exec-steps=%ld data-steps=%ld distinct_rips=%ld exec_range=%llx..%llx", tot, ex, tot - ex, hdistinct, (unsigned long long)lo, (unsigned long long)hi);
    for (int j = 0; j < 14; j++) { int b = -1; for (int i = 0; i < HN; i++) if (hist[i].rip && (b < 0 || hist[i].cnt > hist[b].cnt)) b = i; if (b < 0 || !hist[b].cnt) break;
        L("    rip=%llx n=%ld (exec=%ld)", (unsigned long long)hist[b].rip, hist[b].cnt, hist[b].exec); hist[b].cnt = 0; }
    memset(hist, 0, sizeof hist); hdistinct = 0; }
static void L(const char *fmt, ...) { if (!lg) return; va_list a; va_start(a, fmt); SYSTEMTIME t; GetLocalTime(&t);
    fprintf(lg, "[%02d:%02d:%02d.%03d] [%lu] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentThreadId());
    vfprintf(lg, fmt, a); fputc('\n', lg); fflush(lg); va_end(a); }
static TS *get(DWORD tid, int create) { TS *fr = NULL;
    for (int i = 0; i < MAXT; i++) { if (tab[i].tid == tid) return &tab[i]; if (!fr && !tab[i].tid) fr = &tab[i]; }
    if (create && fr) { memset(fr, 0, sizeof *fr); fr->tid = tid; return fr; } return NULL; }
static int en(TS *s, int n) { return ((s->dr7 >> (n * 2)) & 3) != 0; }
static int ex(TS *s, int n) { return ((s->dr7 >> (16 + n * 4)) & 3) == 0; }
static int owner(TS *s) { for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n]) return 1; return 0; }
static ULONG_PTR warm_pg[64]; static int warm_n;
static int page_wanted(ULONG_PTR pg) { for (int i = 0; i < warm_n; i++) if (warm_pg[i] == pg) return 1; for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue;
    for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] && (s->dr[n] & ~(ULONG_PTR)0xFFF) == pg) return 1; } return 0; }
static PG *pg_find(ULONG_PTR a) { a &= ~(ULONG_PTR)0xFFF; for (int i = 0; i < npg; i++) if (pgs[i].pg == a) return &pgs[i]; return NULL; }
static volatile DWORD vp_self; static volatile LONG nvp, nwr, pending_flush;
static void pg_close(PG *p) { DWORD o; if (!p->closed && p->open_cnt == 0) { vp_self = GetCurrentThreadId(); DWORD w = p->warm ? PAGE_READWRITE : PAGE_READONLY; if (VirtualProtect((void*)p->pg, 0x1000, w, &o)) { if (o != PAGE_READONLY && o != PAGE_READWRITE && o != PAGE_WRITECOPY) p->prot = o; p->closed = 1; } vp_self = 0; } }
static void pg_open(PG *p) { DWORD o; if (p->closed) { vp_self = GetCurrentThreadId(); VirtualProtect((void*)p->pg, 0x1000, p->prot, &o); vp_self = 0; p->closed = 0; } }
static void xl_flush(void); static volatile LONG dirty;
/* The slow walk through the code (sweep, below) changes protections without holding lk, since one change can take 0.1 s while
 * Rosetta clears its memory. It holds sw meanwhile and says here which addresses it is at. Every wait has a limit, so a
 * suspended thread cannot stop the program for good. */
static SRWLOCK sw = SRWLOCK_INIT; static volatile ULONG_PTR sw_lo, sw_hi; static volatile LONG nswlate;
static int sw_in(void) { for (int i = 0; i < 300; i++) { if (TryAcquireSRWLockShared(&sw)) return 1; Sleep(i < 50 ? 0 : 1); } InterlockedIncrement(&nswlate); return 0; }
static void sw_out(int got) { if (got) ReleaseSRWLockShared(&sw); }
static void sw_leave(ULONG_PTR pg) { for (int i = 0; i < 300 && pg + 0x1000 > sw_lo && pg < sw_hi; i++) Sleep(i < 50 ? 0 : 1); }
static void sync_pages(void) { xl_flush();
    for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue;
        for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] && !pg_find(s->dr[n]) && npg < MAXP) { sw_leave(s->dr[n] & ~(ULONG_PTR)0xFFF); pgs[npg].pg = s->dr[n] & ~(ULONG_PTR)0xFFF; pgs[npg].prot = PAGE_EXECUTE_READ; pgs[npg].closed = 0; pgs[npg].open_cnt = 0; pgs[npg].warm = 0; npg++; } }
    for (int i = 0; i < npg; i++) { if (page_wanted(pgs[i].pg)) pg_close(&pgs[i]); else pg_open(&pgs[i]); }
}
static DWORD tid_of(HANDLE h) { if (h == (HANDLE)-2) return GetCurrentThreadId(); return GetThreadId(h); }
/* the same for a handle that was opened without the right to query the thread; 0 if it still cannot be named */
static DWORD tid_dup(HANDLE h) { DWORD t = tid_of(h); HANDLE d;
    if (!t && DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0)) { t = GetThreadId(d); CloseHandle(d); }
    return t; }
static volatile LONG nnotid;
static void store(DWORD tid, const CONTEXT *c, const char *via) {
    if ((c->ContextFlags & CTX_DR) != CTX_DR) return;
    if (!tid) { if (InterlockedIncrement(&nnotid) <= 5) L("%s: the thread behind this handle cannot be named, its debug registers are not recorded", via); return; }
    int got = 0; for (int i = 0; i < 200 && !(got = TryAcquireSRWLockExclusive(&lk)); i++) Sleep(1);
    TS *s = get(tid, got && c->Dr7 != 0); int ch = 0;
    if (s) { ch = s->dr[0] != c->Dr0 || s->dr[1] != c->Dr1 || s->dr[2] != c->Dr2 || s->dr[3] != c->Dr3 || s->dr7 != c->Dr7;
        s->dr[0] = c->Dr0; s->dr[1] = c->Dr1; s->dr[2] = c->Dr2; s->dr[3] = c->Dr3; s->dr6 = c->Dr6; s->dr7 = c->Dr7;
        if (!s->h) s->h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid); }
    /* if the lock holder is suspended (someone froze it to edit its context) do not wait for it: apply the page change later */
    if (got) { if (ch) sync_pages(); ReleaseSRWLockExclusive(&lk); } else if (ch) InterlockedExchange(&dirty, 1);
    if (ch && InterlockedIncrement(&nset) < 50) L("%s tid=%lu Dr0=%llx Dr1=%llx Dr2=%llx Dr3=%llx Dr7=%llx%s", via, tid, c->Dr0, c->Dr1, c->Dr2, c->Dr3, c->Dr7, got ? "" : " (deferred)");
}
/* A thread that is inside copied code is reported at the original instruction it is executing, so nothing that samples
 * another thread's context ever sees an address outside the program. If that context is then written back unchanged,
 * the real position is restored. */
static int xl_in(ULONG_PTR rip); static ULONG_PTR xl_orig(ULONG_PTR rip);
static ULONG_PTR fk_true[MAXT], fk_fake[MAXT]; static volatile LONG nctx, nmask, nunmask;
// "Gate": Wine suspends a thread, or reads/writes its context, by sending it a signal. If that signal arrives at the
// instant the thread takes one of our execute faults, Wine sees a fault inside its own signal handling and aborts the
// thread ("nested exception on signal stack"). So before any thread in this process does that to a breakpoint owner,
// it asks the owner to park at a safe point (the top of our pre-dispatch hook, in ordinary code) and waits for it.
// The gate state lives in a named shared section ("drshim_gate") so that another process which suspends the owner
// (the Modded Evolve client's stall recorder does, through drgate.dll loaded into it) can use the same gate.
typedef struct { volatile LONG lock, ack; volatile DWORD tid, owner_tid, pid; volatile LONG remote, remote_parked; } SG;
static SG sg_local, *sg = &sg_local; static volatile LONG ngate, ngate_to, nsusp_owner, npark_to; static int gate_on = 1;
static void sg_init(void) { HANDLE m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, "drshim_gate"); SG *v = m ? (SG*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 4096) : NULL;
    if (v) { memset(v, 0, sizeof *v); v->pid = GetCurrentProcessId(); sg = v; } else L("shared gate section not created (error %lu): only this process is covered", GetLastError()); }
static int is_owner_tid(DWORD t) { for (int i = 0; i < MAXT; i++) if (tab[i].tid == t) return owner(&tab[i]); return 0; }
static void pub_owner(void) { DWORD o = 0; for (int i = 0; i < MAXT; i++) if (tab[i].tid && owner(&tab[i])) o = tab[i].tid; sg->owner_tid = o; }
static DWORD owner_other(void);
// The thread a handle refers to. A handle opened with only suspend/get-context rights cannot be asked for its id;
// such a handle is taken to be the breakpoint owner, which costs at most a short wait when it is not.
static volatile LONG nblind;
static DWORD tid_res(HANDLE h) { if (h == (HANDLE)-2) return GetCurrentThreadId(); DWORD t = GetThreadId(h); if (t) return t; HANDLE d;
    if (DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0)) { t = GetThreadId(d); CloseHandle(d); if (t) return t; }
    InterlockedIncrement(&nblind); return owner_other(); }
static int gate_enter(DWORD t) { if (!gate_on || !t || t == GetCurrentThreadId() || !is_owner_tid(t)) return 0;
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    while (InterlockedCompareExchange(&sg->lock, 1, 0)) { SwitchToThread(); QueryPerformanceCounter(&b); if ((b.QuadPart - a.QuadPart) * 1000 > f.QuadPart * 50) break; }   /* a holder that died must not block us for ever */
    QueryPerformanceCounter(&a); InterlockedExchange(&sg->ack, 0); sg->tid = t;
    for (;;) { if (sg->ack) { InterlockedIncrement(&ngate); break; } QueryPerformanceCounter(&b);
        if ((b.QuadPart - a.QuadPart) * 1000 > f.QuadPart * 4) { InterlockedIncrement(&ngate_to); break; }   /* 4 ms: the owner is not trapping right now (blocked or in native code) */
        YieldProcessor(); }
    return 1; }
static void gate_leave(void) { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    do { YieldProcessor(); QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000000 < f.QuadPart * 400);   /* let the signal land while the owner is still parked */
    sg->tid = 0; InterlockedExchange(&sg->lock, 0); }
static void gate_park(DWORD tid) { if (sg->tid != tid) return; LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); InterlockedExchange(&sg->ack, 1);
    while (sg->tid == tid) { YieldProcessor(); QueryPerformanceCounter(&b); if ((b.QuadPart - a.QuadPart) * 1000 > f.QuadPart * 30) { InterlockedIncrement(&npark_to); break; } } }   /* never wait more than 30 ms for a requester */
/* Wine under Rosetta has no debug registers. CrossOver's Wine accepts them in a context and ignores them; stock Wine
   refuses the whole call, so a handled breakpoint could never resume. dr_strip is set at start-up when this Wine
   refuses, and the flag is then taken off before Wine sees a context (the values live in the shadow, see store). */
#define DR_BIT 0x10
static int dr_strip;
static NTSTATUS oCont(CONTEXT *c, BOOLEAN alert) { if (dr_strip) c->ContextFlags &= ~DR_BIT; return oCont0(c, alert); }
static NTSTATUS gSet(HANDLE h, const CONTEXT *c) { int g = gate_enter(tid_res(h)); CONTEXT *w = (CONTEXT*)c; DWORD dr = dr_strip ? w->ContextFlags & DR_BIT : 0;
    w->ContextFlags &= ~dr; NTSTATUS r = oSet(h, c); w->ContextFlags |= dr; if (g) gate_leave(); return r; }
static NTSTATUS gGet(HANDLE h, CONTEXT *c) { int g = gate_enter(tid_res(h)); NTSTATUS r = oGet(h, c); if (g) gate_leave(); return r; }
static NTSTATUS NTAPI hSet(HANDLE h, const CONTEXT *c) { DWORD tid = tid_dup(h); store(tid, c, "SetContext");
    TS *s = tid ? get(tid, 0) : NULL;
    if (s && (c->ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL && !(c->ContextFlags & 0x40) && fk_fake[s - tab] && c->Rip == fk_fake[s - tab]) {
        CONTEXT k; k.ContextFlags = CONTEXT_CONTROL;
        if (gGet(h, &k) >= 0 && k.Rip == fk_true[s - tab]) { CONTEXT m = *c; m.Rip = fk_true[s - tab]; InterlockedIncrement(&nunmask); return gSet(h, &m); } }
    NTSTATUS rr = gSet(h, c); pub_owner(); return rr; }
static NTSTATUS NTAPI hGet(HANDLE h, CONTEXT *c) { NTSTATUS r = gGet(h, c); if (r < 0) return r;
    int dr = (c->ContextFlags & CTX_DR) == CTX_DR, ctl = (c->ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL && xl_in(c->Rip);
    if (dr || ctl) { TS *s = get(tid_res(h), 0);   /* no lock: the target may be suspended while holding it */
        if (s && dr) { c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; }
        if (ctl) { ULONG_PTR o = xl_orig(c->Rip); if (!o && s) o = s->last_rip;
            if (o) { if (s) { fk_true[s - tab] = c->Rip; fk_fake[s - tab] = o; } c->Rip = o; InterlockedIncrement(&nmask); } } }
    if ((c->ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL) InterlockedIncrement(&nctx);
    return r; }
static void cont_fast(TS *s, CONTEXT *c);
static NTSTATUS NTAPI hCont(CONTEXT *c, BOOLEAN alert) {
    DWORD tid = GetCurrentThreadId();
    AcquireSRWLockExclusive(&lk);
    TS *e = get(tid, 0); int from_exc = e && e->in_exc; if (e) e->in_exc = 0;
    if (e && e->rf_addr && c->Rip != e->rf_addr) e->rf_addr = 0;
    if (e && !from_exc && e->dr7 && !c->Dr7 && !c->Dr0 && !c->Dr1 && !c->Dr2 && !c->Dr3) { c->Dr0 = e->dr[0]; c->Dr1 = e->dr[1]; c->Dr2 = e->dr[2]; c->Dr3 = e->dr[3]; c->Dr7 = e->dr7; }
    ReleaseSRWLockExclusive(&lk);
    store(tid, c, "Continue");
    if (from_exc) cont_fast(e, c);
    return oCont(c, alert);
}
/* ---- block execution -------------------------------------------------------------------------------------
 * Code on a breakpoint page is not executable in place. Instead of trapping on every instruction, the shim
 * copies the code a basic block at a time into its own buffer and runs it there:
 *   - ordinary instructions are copied byte for byte (rip-relative operands are re-based)
 *   - direct jmp/jcc/call leave through an 8-byte "slot" that holds either the original target (which faults
 *     back into the shim if it is on a breakpoint page) or, once known, the copied block for that target
 *   - call pushes a landing pad in the copy as the return address, so the callee comes back without a fault
 *     (with DRSHIM_NOCACHERET: the original return address). ret and indirect jumps run unchanged. Exception
 *     records and stack walks get the original addresses back; code that reads its own return address from
 *     the stack sees the pad
 *   - a block never runs through a breakpoint address: it ends there and the slot stays unchained, so the
 *     arrival faults and is delivered as a debug-register hit
 * The original code bytes are only ever read. Anything the decoder is not sure about is left to the
 * trap-flag path. */
enum { K_PLAIN, K_JMP, K_JCC, K_CALL, K_RET, K_JMPI, K_CALLI };
typedef struct { int len, kind, cc, ripoff, modrm_off, rsp_base, reg; ULONG_PTR target; } INS;
static int xl_dec(const uint8_t *p, ULONG_PTR addr, INS *o) {
    int i = 0, p66 = 0, rexw = 0, rex = 0, map = 0, vex = 0, modrm = 0, imm = 0; memset(o, 0, sizeof *o);
    for (;; i++) { uint8_t b = p[i]; if (b == 0x66) p66 = 1; else if (b == 0x67) return 0;
        else if (!(b == 0xF2 || b == 0xF3 || b == 0x2E || b == 0x36 || b == 0x3E || b == 0x26 || b == 0x64 || b == 0x65 || b == 0xF0)) break;
        if (i > 6) return 0; }
    if ((p[i] & 0xF0) == 0x40) { rex = p[i]; rexw = (rex >> 3) & 1; i++; }
    uint8_t op = p[i++];
    if (op == 0xC5) { if (rex) return 0; vex = 1; i++; map = 1; op = p[i++]; }
    else if (op == 0xC4) { if (rex) return 0; vex = 1; map = p[i] & 0x1F; if (map < 1 || map > 3) return 0; rexw = (p[i + 1] >> 7) & 1; i += 2; op = p[i++]; }
    else if (op == 0x0F) { op = p[i++]; map = 1; if (op == 0x38) { map = 2; op = p[i++]; } else if (op == 0x3A) { map = 3; op = p[i++]; } }
    int iz = p66 ? 2 : 4;
    if (map == 0) {
        if (op < 0x40) { int lo = op & 7; if (lo < 4) modrm = 1; else if (lo == 4) imm = 1; else if (lo == 5) imm = iz; else return 0; }
        else if (op < 0x50) return 0;
        else if (op < 0x60) ;
        else if (op == 0x63) modrm = 1; else if (op == 0x68) imm = iz; else if (op == 0x69) { modrm = 1; imm = iz; } else if (op == 0x6A) imm = 1; else if (op == 0x6B) { modrm = 1; imm = 1; }
        else if (op < 0x70) return 0;
        else if (op < 0x80) { o->kind = K_JCC; o->cc = op & 15; imm = 1; }
        else if (op == 0x80 || op == 0x83) { modrm = 1; imm = 1; } else if (op == 0x81) { modrm = 1; imm = iz; } else if (op == 0x82) return 0;
        else if (op < 0x90) modrm = 1;
        else if (op < 0xA0) { if (op == 0x9A) return 0; }
        else if (op < 0xA4) imm = 8;
        else if (op == 0xA8) imm = 1; else if (op == 0xA9) imm = iz; else if (op < 0xB0) ;
        else if (op < 0xB8) imm = 1; else if (op < 0xC0) imm = rexw ? 8 : iz;
        else if (op == 0xC0 || op == 0xC1) { modrm = 1; imm = 1; } else if (op == 0xC2) { o->kind = K_RET; imm = 2; } else if (op == 0xC3) o->kind = K_RET;
        else if (op == 0xC6) { modrm = 1; imm = 1; } else if (op == 0xC7) { modrm = 1; imm = iz; } else if (op == 0xC8) imm = 3; else if (op == 0xC9) ;
        else if (op < 0xD0) return 0;
        else if (op < 0xD4) modrm = 1; else if (op == 0xD7) ; else if (op < 0xD8) return 0; else if (op < 0xE0) modrm = 1;
        else if (op == 0xE8) { o->kind = K_CALL; imm = 4; } else if (op == 0xE9) { o->kind = K_JMP; imm = 4; } else if (op == 0xEB) { o->kind = K_JMP; imm = 1; }
        else if (op < 0xF0) return 0;
        else if (op == 0xF5 || (op >= 0xF8 && op <= 0xFD)) ; else if (op == 0xF6) { modrm = 1; imm = -1; } else if (op == 0xF7) { modrm = 1; imm = -2; }
        else if (op == 0xFE || op == 0xFF) modrm = 1; else return 0;
    } else if (map == 1) {
        if (vex) { if (op != 0x77) { modrm = 1; if (op == 0x70 || op == 0x71 || op == 0x72 || op == 0x73 || op == 0xC2 || op == 0xC4 || op == 0xC5 || op == 0xC6) imm = 1; } }
        else if (op == 0x0D || (op >= 0x10 && op <= 0x1F) || (op >= 0x28 && op <= 0x2F) || (op >= 0x40 && op <= 0x6F) || (op >= 0x74 && op <= 0x76) || (op >= 0x7C && op <= 0x7F) ||
                 (op >= 0x90 && op <= 0x9F) || op == 0xA3 || op == 0xA5 || op == 0xAB || op == 0xAD || op == 0xAE || op == 0xAF || op == 0xB0 || op == 0xB1 || op == 0xB3 || op == 0xB6 ||
                 op == 0xB7 || op == 0xB8 || (op >= 0xBB && op <= 0xBF) || op == 0xC0 || op == 0xC1 || op == 0xC3 || op == 0xC7 || (op >= 0xD0 && op <= 0xFE)) modrm = 1;
        else if ((op >= 0x70 && op <= 0x73) || op == 0xA4 || op == 0xAC || op == 0xBA || op == 0xC2 || op == 0xC4 || op == 0xC5 || op == 0xC6) { modrm = 1; imm = 1; }
        else if (op >= 0x80 && op <= 0x8F) { o->kind = K_JCC; o->cc = op & 15; imm = 4; }
        else if (op == 0x31 || op == 0x77 || op == 0xA2 || (op >= 0xC8 && op <= 0xCF) || op == 0xA0 || op == 0xA1 || op == 0xA8 || op == 0xA9) ;
        else return 0;
    } else if (map == 2) modrm = 1; else { modrm = 1; imm = 1; }
    int mod = 3;
    if (modrm) { uint8_t m = p[i]; o->modrm_off = i; i++; mod = m >> 6; int rm = m & 7; o->reg = (m >> 3) & 7;
        if (mod != 3) { if (rm == 4) { uint8_t sib = p[i++]; if ((sib & 7) == 4) o->rsp_base = 1; if (mod == 0 && (sib & 7) == 5) i += 4; }
            if (mod == 1) i += 1; else if (mod == 2) i += 4; else if (mod == 0 && rm == 5) { o->ripoff = i; i += 4; } } }
    if (map == 0) {
        if (op == 0xF6) imm = o->reg < 2 ? 1 : 0; else if (op == 0xF7) imm = o->reg < 2 ? iz : 0;
        else if (op == 0xFE) { if (o->reg > 1) return 0; }
        else if (op == 0xFF) { if (o->reg == 2) o->kind = K_CALLI; else if (o->reg == 4) o->kind = K_JMPI; else if (o->reg == 3 || o->reg == 5 || o->reg == 7) return 0; }
        else if (op == 0x8F || op == 0xC6 || op == 0xC7) { if (o->reg != 0) return 0; }
    }
    i += imm; if (i > 15) return 0; o->len = i;
    if (o->kind == K_JCC || o->kind == K_JMP || o->kind == K_CALL) { if (p66) return 0;
        int64_t rel = imm == 1 ? (int8_t)p[i - 1] : *(int32_t*)(p + i - 4); o->target = addr + i + rel; }
    if (o->kind == K_CALLI && (o->rsp_base || p66)) return 0;
    if (o->kind == K_JMPI && p66) return 0;
    return 1;
}
#define XL_CODE (256u << 20)
#define XL_NSLOT 6291456
#define XL_NBLK 2097152
#define XL_HASH 131072
#define XL_OHASH 524288
#define XL_NMAP 16000000
typedef struct { ULONG_PTR orig; uint8_t *code; uint32_t clen; uint32_t m0, n, slen, sum; int fl; uint32_t s0, sn, cfg, gen; int nf, wa; } BLK;
typedef struct { uint32_t coff; ULONG_PTR orig; } IMAP;
static int xr_on; static volatile LONG ncret; static int fo_on, fo_depth = 8, ln_on;
/* the extra pages and the learning were only tried with this one build of the game; any other build runs without them */
static int same_game(void) { const uint8_t *m = (const uint8_t*)GetModuleHandleA(NULL); const IMAGE_NT_HEADERS *h = (const IMAGE_NT_HEADERS*)(m + ((const IMAGE_DOS_HEADER*)m)->e_lfanew);
    return h->FileHeader.TimeDateStamp == 0x580e5f05u && h->OptionalHeader.SizeOfImage == 0x4643a00u; }
static int v19; static void fo_init(void) { char b[16]; DWORD n = GetEnvironmentVariableA("DRSHIM_V19", b, sizeof b); if (n) v19 = atoi(b); n = GetEnvironmentVariableA("DRSHIM_FOLLOW", b, sizeof b); fo_on = n ? atoi(b) : 2; n = GetEnvironmentVariableA("DRSHIM_DEPTH", b, sizeof b); fo_depth = n ? atoi(b) : 24;
    int sg_ = same_game(); ln_on = fo_on == 2 && sg_ && !GetEnvironmentVariableA("DRSHIM_NOLEARN", NULL, 0); L("follow mode %d depth %d learn %d (%s)", fo_on, fo_depth, ln_on, sg_ ? "known game build" : "other game build: extra pages and learning stay off"); }
static PRUNTIME_FUNCTION CALLBACK xl_fn_cb(DWORD64 pc, PVOID ctx);
static int xl_on = 1; static uint8_t *xl_code, *xl_w; static ULONG_PTR *xl_slot, *xl_starget; static int xl_nslot;
static BLK *xl_blk; static int xl_nblk; static int *xl_hash, *xl_ohash, *xl_shead, *xl_snext; static uint32_t *xl_sgen; static IMAP *xl_map_; static uint32_t xl_nmap;
static volatile LONG nblk_enter, nblk_made, nblk_fail, nchain, nflush, nmapped;
/* ---- returns and indirect jumps without a trap ---------------------------------------------------------
 * A copied "ret" / "jmp r/m" / "call r/m" leaves through one shared stub that looks the destination up in a
 * three-level table (address bits 32-47, 16-31, 0-15). The table holds the copied block for addresses on
 * breakpoint pages that have one, and a "miss" stub for everything else, which simply jumps to the real
 * destination. The stub changes no flags, keeps the stack as the original instruction would leave it, and
 * parks rax/rcx in the slots just under the stack pointer. Breakpoint addresses never get a table entry, so reaching one
 * still faults and is delivered as a hit. */
#define XT 65536
static ULONG_PTR *xt_l0, *xt_missl1, *xt_missl2; static uint8_t *xt_stub, *xt_miss; static int xt_on;
/* four levels: address bits 32-47, 16-31, 8-15, 0-7. The small last levels are only made where there is copied code */
static ULONG_PTR *xt_l1[4]; static unsigned xt_l1i[4]; static int xt_nl1, xt_nl2, xt_nl3; static ULONG_PTR xt_missl3[256], xt_missl4[256]; static ULONG_PTR *xt_leaf[32768];
static uint8_t *xt_pool; static SIZE_T xt_used, xt_size;
/* The note where a thread last left the copies (ln_entry learns from it) has to be the thread's own: with one shared note the
 * busy main thread kept overwriting the notes of the others, so their way in was never learned. Every thread has its own stack,
 * so bits 16-31 of the stack pointer pick the note. Without the table (hn 0) all threads share one note as before. */
static ULONG_PTR *hn; static int v19;
static void hn_init(void) { if (v19 & 32) for (uintptr_t a = 0x20000000; a < 0x70000000 && !hn; a += 0x1000000) hn = VirtualAlloc((void*)a, 65536 * 8, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
static ULONG_PTR hn_take(ULONG_PTR sp) { ULONG_PTR *q = xt_l0 + XT; if (hn) { q = &hn[(sp >> 16) & 0xFFFF]; if (!*q) q = &hn[((sp >> 16) + 1) & 0xFFFF]; } ULONG_PTR a = *q; *q = 0; return a; }   /* the note may lie just across a 64 KB border */
static ULONG_PTR *xt_table(void) { ULONG_PTR *t = VirtualAlloc(NULL, XT * 8, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); return t; }
static ULONG_PTR *xt_small(ULONG_PTR fill) { if (xt_used + 2048 > xt_size) { xt_pool = VirtualAlloc(NULL, 1 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!xt_pool) { xt_size = 0; return NULL; } xt_size = 1 << 20; xt_used = 0; } ULONG_PTR *t = (ULONG_PTR*)(xt_pool + xt_used); xt_used += 2048; for (int k = 0; k < 256; k++) t[k] = fill; return t; }
static void xt_set(ULONG_PTR a, ULONG_PTR code, int create) { if (!xt_on || a >> 48) return; unsigned i0 = (a >> 32) & 0xFFFF, i1 = (a >> 16) & 0xFFFF, i2 = (a >> 8) & 0xFF, i3 = a & 0xFF; (void)create;
    ULONG_PTR *l1 = (ULONG_PTR*)xt_l0[i0]; if (l1 == xt_missl1) { if (xt_nl1 >= 4) return; l1 = xt_table(); if (!l1) return; for (int k = 0; k < XT; k++) l1[k] = (ULONG_PTR)xt_missl3; xt_nl1++; xt_l0[i0] = (ULONG_PTR)l1; }
    ULONG_PTR *l2 = (ULONG_PTR*)l1[i1]; if (l2 == xt_missl3) { l2 = xt_small((ULONG_PTR)xt_missl4); if (!l2) return; xt_nl2++; l1[i1] = (ULONG_PTR)l2; }
    ULONG_PTR *l3 = (ULONG_PTR*)l2[i2]; if (l3 == xt_missl4) { if (xt_nl3 >= 32768) return; l3 = xt_small((ULONG_PTR)xt_miss); if (!l3) return; xt_leaf[xt_nl3++] = l3; l2[i2] = (ULONG_PTR)l3; }
    l3[i3] = code; }
static void xt_clear(void) { for (int i = 0; i < xt_nl3; i++) for (int k = 0; k < 256; k++) xt_leaf[i][k] = (ULONG_PTR)xt_miss; }
static void *xl_near(void *p, SIZE_T size, DWORD prot) { uintptr_t b = (uintptr_t)p & ~(uintptr_t)0xFFFF;
    for (uintptr_t d = 0x1000000; d < 0x60000000; d += 0x100000) { void *m = VirtualAlloc((void*)(b - d), size, MEM_COMMIT | MEM_RESERVE, prot); if (m) return m;
        m = VirtualAlloc((void*)(b + 0x8000000 + d), size, MEM_COMMIT | MEM_RESERVE, prot); if (m) return m; } return NULL; }
static void xl_init(void) { void *img = GetModuleHandleA(NULL);
    for (uintptr_t d = 0x9000000; d < 0x60000000 && !xl_code; d += 0x1000000) xl_code = VirtualAlloc((void*)(((uintptr_t)img & ~(uintptr_t)0xFFFF) + d), XL_CODE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!xl_code) xl_code = xl_near(img, XL_CODE, PAGE_EXECUTE_READWRITE);
    xl_slot = xl_near(img, XL_NSLOT * 8, PAGE_READWRITE);
    xl_starget = VirtualAlloc(NULL, XL_NSLOT * 8, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); xl_blk = VirtualAlloc(NULL, XL_NBLK * sizeof(BLK), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    xl_hash = VirtualAlloc(NULL, XL_HASH * sizeof(int), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); xl_map_ = VirtualAlloc(NULL, XL_NMAP * sizeof(IMAP), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    xl_ohash = VirtualAlloc(NULL, XL_OHASH * sizeof(int), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); xl_shead = VirtualAlloc(NULL, XL_OHASH * sizeof(int), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    xl_snext = VirtualAlloc(NULL, XL_NSLOT * sizeof(int), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); xl_sgen = VirtualAlloc(NULL, XL_NSLOT * sizeof(uint32_t), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!xl_code || !xl_slot || !xl_starget || !xl_blk || !xl_hash || !xl_map_ || !xl_ohash || !xl_shead || !xl_snext || !xl_sgen) { xl_on = 0; L("block execution disabled: allocation failed"); return; }
    xl_w = xl_code + 256;   /* the first bytes hold the shared stubs */
    for (uintptr_t a = 0x20000000; a < 0x70000000 && !xt_l0; a += 0x1000000) xt_l0 = VirtualAlloc((void*)a, XT * 8 + 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    xt_missl1 = xt_table(); xt_missl2 = xt_table();
    if (xt_l0 && xt_missl1 && xt_missl2 && (fo_init(), fo_on || GetEnvironmentVariableA("DRSHIM_FASTRET", NULL, 0))) {
        hn_init(); L("way in: %s", hn ? "one note per thread" : "one shared note"); uint8_t *w = xl_code; xt_stub = w;
#define B(...) do { static const uint8_t b_[] = { __VA_ARGS__ }; memcpy(w, b_, sizeof b_); w += sizeof b_; } while (0)
#define D(v) do { *(uint32_t*)w = (uint32_t)(v); w += 4; } while (0)
        /* scratch is the three slots under the stack pointer, which every trap taken on this thread already overwrites */
        B(0x48,0x89,0x44,0x24,0xF8);                   /* mov [rsp-8], rax */
        B(0x48,0x89,0x4C,0x24,0xF0);                   /* mov [rsp-16], rcx */
        B(0x48,0x8B,0x04,0x24);                        /* mov rax, [rsp]; then the note, a hint for ln_entry: */
        if (hn) { B(0x48,0x89,0x64,0x24,0xE8, 0x0F,0xB7,0x4C,0x24,0xEA, 0x48,0x89,0x04,0xCD); D((ULONG_PTR)hn); }   /* mov [rsp-24], rsp; movzx ecx, word [rsp-22]; mov [hn + rcx*8], rax */
        else { B(0x48,0x89,0x04,0x25); D((ULONG_PTR)xt_l0 + XT * 8); }   /* mov [shared note], rax */
        B(0x0F,0xB7,0x44,0x24,0x04);                   /* movzx eax, word [rsp+4] */
        B(0x48,0x8B,0x04,0xC5); D((ULONG_PTR)xt_l0);   /* mov rax, [rax*8 + L0] */
        B(0x0F,0xB7,0x4C,0x24,0x02);                   /* movzx ecx, word [rsp+2] */
        B(0x48,0x8B,0x04,0xC8);                        /* mov rax, [rax + rcx*8] */
        B(0x0F,0xB6,0x4C,0x24,0x01);                   /* movzx ecx, byte [rsp+1] */
        B(0x48,0x8B,0x04,0xC8);                        /* mov rax, [rax + rcx*8] */
        B(0x0F,0xB6,0x0C,0x24);                        /* movzx ecx, byte [rsp] */
        B(0x48,0x8B,0x04,0xC8);                        /* mov rax, [rax + rcx*8] */
        B(0x48,0x89,0x44,0x24,0xE8);                   /* mov [rsp-24], rax */
        B(0x48,0x8B,0x44,0x24,0xF8);                   /* mov rax, [rsp-8] */
        B(0x48,0x8B,0x4C,0x24,0xF0);                   /* mov rcx, [rsp-16] */
        B(0x48,0x8D,0x64,0x24,0x08);                   /* lea rsp, [rsp+8] */
        B(0xFF,0x64,0x24,0xE0);                        /* jmp [rsp-32] */
        xt_miss = w; B(0xFF,0x64,0x24,0xF8);           /* miss: jmp [rsp-8] */
        for (int k = 0; k < XT; k++) { xt_l0[k] = (ULONG_PTR)xt_missl1; xt_missl1[k] = (ULONG_PTR)xt_missl3; } for (int k = 0; k < 256; k++) { xt_missl3[k] = (ULONG_PTR)xt_missl4; xt_missl4[k] = (ULONG_PTR)xt_miss; }
        FlushInstructionCache(GetCurrentProcess(), xl_code, 256); xt_on = 1; }
    if ((ULONG_PTR)xl_code > (ULONG_PTR)img && (ULONG_PTR)xl_code + XL_CODE - (ULONG_PTR)img < 0xF0000000ull && !GetEnvironmentVariableA("DRSHIM_NOCACHERET", NULL, 0)) {
        xr_on = RtlInstallFunctionTableCallback((DWORD64)(ULONG_PTR)img | 3, (DWORD64)(ULONG_PTR)img, (DWORD)((ULONG_PTR)xl_code + XL_CODE - (ULONG_PTR)img), xl_fn_cb, NULL, NULL) != 0; }
    L("block execution on: code=%p slots=%p returns into copied code=%s", xl_code, xl_slot, xr_on ? "on" : "off"); }
static int xl_is_dr(ULONG_PTR a) { for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue; for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] == a) return 1; } return 0; }
static int xl_on_bp_page(ULONG_PTR a) { PG *p = pg_find(a); return p && p->closed; }
static BLK *xl_find(ULONG_PTR a) { unsigned h = (unsigned)((a * 0x9E3779B97F4A7C15ull) >> 40) % XL_HASH;
    for (int k = 0; k < XL_HASH; k++, h = (h + 1) % XL_HASH) { int v = xl_hash[h]; if (!v) return NULL; if (xl_blk[v - 1].orig == a) return &xl_blk[v - 1]; } return NULL; }
static int after_call(ULONG_PTR a); static void xl_hput(int idx) { ULONG_PTR a = xl_blk[idx].orig; unsigned h = (unsigned)((a * 0x9E3779B97F4A7C15ull) >> 40) % XL_HASH; while (xl_hash[h]) h = (h + 1) % XL_HASH; xl_hash[h] = idx + 1; }
static int xl_live, xl_slive; static volatile LONG nrevive;
/* follow: let copies run on through the ordinary code between breakpoint pages (FO_DEPTH blocks at most) */
static struct { ULONG_PTR pg; int ok; } fo_pg[4096]; static int fo_n; static struct { ULONG_PTR a; int d; } wk[2048]; static int wk_n, wk_d, wk_off; static volatile LONG nfollow, nstale;
static int fo_ok(ULONG_PTR a) { static ULONG_PTR lo, hi; if (!fo_on) return 0; if (!lo) { lo = (ULONG_PTR)GetModuleHandleA(NULL); hi = lo + ((IMAGE_NT_HEADERS*)(lo + ((IMAGE_DOS_HEADER*)lo)->e_lfanew))->OptionalHeader.SizeOfImage; }
    if (a < lo || a >= hi) return 0; ULONG_PTR pg = a & ~(ULONG_PTR)0xFFF; unsigned i = (unsigned)(pg >> 12) % 4096; for (int k = 0; k < 4096; k++, i = (i + 1) % 4096) { if (fo_pg[i].pg == pg) return fo_pg[i].ok; if (!fo_pg[i].pg) break; }
    if (fo_n > 3500) return 0; MEMORY_BASIC_INFORMATION m; int ok = VirtualQuery((void*)a, &m, sizeof m) && m.State == MEM_COMMIT && (m.Protect & 0xF0) && !(m.Protect & PAGE_GUARD); fo_pg[i].pg = pg; fo_pg[i].ok = ok; fo_n++;
    if (fo_n <= 12) L("follow: page %llx protection %lx", (unsigned long long)pg, m.Protect); return ok; }
static int fo_has(ULONG_PTR a, ULONG_PTR e) { if (fo_on) for (int i = 0; i < 4096; i++) if (fo_pg[i].pg >= a && fo_pg[i].pg < e && fo_pg[i].pg) return 1; return 0; }
static int xl_run(ULONG_PTR a) { PG *p = pg_find(a); return p ? p->closed : fo_ok(a); }
static uint32_t fo_sum(ULONG_PTR a, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)a)[i]) * 16777619u; return h; }
static void wk_add(ULONG_PTR a) { if (!fo_on || wk_off || wk_n >= 2048 || !xl_run(a) || xl_is_dr(a) || xl_find(a)) return; int d = xl_on_bp_page(a) ? 0 : wk_d + 1; if (d > fo_depth) return; for (int i = 0; i < wk_n; i++) if (wk[i].a == a) { if (d < wk[i].d) wk[i].d = d; return; } wk[wk_n].a = a; wk[wk_n++].d = d; }
/* Dropping the copies only takes them out of use. The program changes the protection of a breakpoint page twice per level load
 * without changing the code, and copying all of it again each time left Rosetta with more and more old copies. xl_get takes an
 * old copy back when the original bytes, the breakpoints and the held pages are the same as when it was made (cfg). Every exit
 * of a copy is a slot; the live ones carry the number of the current round (xl_gen) and are listed by where they lead. */
#define xl_gen ((uint32_t)nflush + 1)
static unsigned xl_h(ULONG_PTR a) { return (unsigned)((a * 0x9E3779B97F4A7C15ull) >> 40) % XL_OHASH; }
static uint32_t xl_cfg(void) { uint64_t h = 0; for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue; for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n)) h += (s->dr[n] ^ (s->dr[n] >> 29)) * 0x9E3779B97F4A7C15ull; }
    for (int i = 0; i < npg; i++) if (pgs[i].closed) h += (pgs[i].pg ^ 0x5bd1e995) * 0xC2B2AE3D27D4EB4Full; return (uint32_t)(h >> 32) ^ (uint32_t)h; }
static void xl_hook(ULONG_PTR a, ULONG_PTR code, int all) { for (int k = xl_shead[xl_h(a)]; k; k = xl_snext[k - 1]) if (xl_starget[k - 1] == a && xl_sgen[k - 1] == xl_gen && (all || xl_slot[k - 1] == a)) { xl_slot[k - 1] = code; if (!all) InterlockedIncrement(&nchain); } }
static void xl_flush(void) { if (!xl_code) return; if (!xl_live && !xl_slive) return; for (int k = 0; k < xl_nslot; k++) if (xl_sgen[k] == xl_gen) xl_slot[k] = xl_starget[k]; xl_slive = 0; xl_live = 0; xt_clear(); memset(xl_hash, 0, XL_HASH * sizeof(int)); InterlockedIncrement(&nflush); }
/* A breakpoint reached from copied code does not need a fault: an int3 in the copies stands for it. Rosetta keeps memory for
 * every execute fault but none for an int3, and the program is told about a breakpoint hit in the same way. */
static struct { ULONG_PTR orig, code; LONG fl; } bs[16]; static int bs_n; static volatile LONG nint3; static int bs_on = 1;
static ULONG_PTR bs_code(ULONG_PTR orig) { for (int i = 0; i < bs_n; i++) if (bs[i].orig == orig) return bs[i].code; return 0; }
static ULONG_PTR bs_orig(ULONG_PTR code) { for (int i = 0; i < bs_n; i++) if (bs[i].code == code) return bs[i].orig; return 0; }
static void bs_use(ULONG_PTR a) { if (!bs_on || !xl_code) return; ULONG_PTR c = bs_code(a);
    if (!c) { if (bs_n >= 16 || xl_w + 1024 > xl_code + XL_CODE) return; c = (ULONG_PTR)xl_w; memset(xl_w, 0xCC, 16); FlushInstructionCache(GetCurrentProcess(), xl_w, 16); xl_w += 16; bs[bs_n].orig = a; bs[bs_n].code = c; bs_n++; }
    int i = 0; while (bs[i].code != c) i++; if (bs[i].fl == nflush + 1) return; bs[i].fl = nflush + 1;
    xt_set(a, c, 1); xl_hook(a, c, 1); }
static void xl_link(int k) { ULONG_PTR target = xl_starget[k]; xl_slot[k] = target; xl_sgen[k] = xl_gen; xl_slive++; wk_add(target);
    if (xl_is_dr(target)) { ULONG_PTR c = bs_code(target); if (c) xl_slot[k] = c; return; }
    if (xl_run(target)) { BLK *b = xl_find(target); if (b) { xl_slot[k] = (ULONG_PTR)b->code; InterlockedIncrement(&nchain); } } }
static int xl_newslot(ULONG_PTR target) { if (xl_nslot >= XL_NSLOT) return -1; int k = xl_nslot++; unsigned h = xl_h(target); xl_starget[k] = target; xl_snext[k] = xl_shead[h]; xl_shead[h] = k + 1; xl_link(k); return k; }
static int xl_nold; static unsigned xl_oh(ULONG_PTR a, uint32_t cfg) { unsigned h = xl_h(a ^ ((ULONG_PTR)cfg << 20)); for (;; h = (h + 1) % XL_OHASH) { int v = xl_ohash[h]; if (!v || (xl_blk[v - 1].orig == a && xl_blk[v - 1].cfg == cfg)) return h; } }
static void xl_enter(BLK *b) { ULONG_PTR a = b->orig; b->gen = xl_gen; xl_hput((int)(b - xl_blk)); xl_live++;
    int isret = after_call(a); if (!xl_is_dr(a)) { if (xl_on_bp_page(a) || isret) xt_set(a, (ULONG_PTR)b->code, 1); xl_hook(a, (ULONG_PTR)b->code, 0); } }
static uint8_t *xl_again(ULONG_PTR a, uint32_t cfg) { if (!(v19 & 128)) return NULL; int v = xl_ohash[xl_oh(a, cfg)]; if (!v) return NULL; BLK *b = &xl_blk[v - 1]; if (!b->slen || b->gen == xl_gen || fo_sum(a, b->slen) != b->sum) return NULL;
    xl_enter(b); for (uint32_t k = b->s0; k < b->s0 + b->sn; k++) { wk_off = (int)k + 1 == b->nf; xl_link((int)k); wk_off = 0; } if (b->wa) wk_add(a + b->slen); InterlockedIncrement(&nrevive); return b->code; }
static uint8_t *xl_jslot(uint8_t *w, int k) { *w++ = 0xFF; *w++ = 0x25; *(int32_t*)w = (int32_t)((int64_t)(ULONG_PTR)&xl_slot[k] - (int64_t)(ULONG_PTR)(w + 4)); return w + 4; }
static uint8_t *xl_note(uint8_t *w, ULONG_PTR t) { if (!ln_on || !xt_on || pg_find(t) || !fo_ok(t)) return w; ULONG_PTR v = hn ? (ULONG_PTR)hn : (ULONG_PTR)xt_l0 + XT * 8;
    if (hn) { static const uint8_t in_[] = { 0x48,0x89,0x84,0x24,0,0xFE,0xFF,0xFF, 0x48,0x89,0xA4,0x24,0xF8,0xFD,0xFF,0xFF, 0x0F,0xB7,0x84,0x24,0xFA,0xFD,0xFF,0xFF }; memcpy(w, in_, sizeof in_); w += sizeof in_; }   /* mov [rsp-200h], rax; mov [rsp-208h], rsp; movzx eax, word [rsp-206h]: that far down because the game keeps values just under the stack pointer */
    for (int i = 0; i < 2; i++) { *w++ = 0xC7; *w++ = 0x04; *w++ = hn ? 0xC5 : 0x25; *(uint32_t*)w = (uint32_t)(v + i * 4); w += 4; *(uint32_t*)w = (uint32_t)(t >> (i * 32)); w += 4; }   /* mov dword [note + i * 4], half of t */
    if (hn) { static const uint8_t out_[] = { 0x48,0x8B,0x84,0x24,0,0xFE,0xFF,0xFF }; memcpy(w, out_, sizeof out_); w += sizeof out_; } return w; }
static uint8_t *xl_pushret(uint8_t *w, ULONG_PTR ret) { static const uint8_t a[] = {0x48,0x8D,0x64,0x24,0xF8, 0xC7,0x04,0x24}; memcpy(w, a, 8); w += 8; *(uint32_t*)w = (uint32_t)ret; w += 4;
    *w++ = 0xC7; *w++ = 0x44; *w++ = 0x24; *w++ = 0x04; *(uint32_t*)w = (uint32_t)(ret >> 32); return w + 4; }
static uint8_t *xl_copy(uint8_t *w, const uint8_t *src, const INS *in, ULONG_PTR iaddr, int *ok) { memcpy(w, src, in->len);
    if (in->ripoff) { int64_t d = (int64_t)*(int32_t*)(src + in->ripoff) + (int64_t)iaddr - (int64_t)(ULONG_PTR)w; if (d != (int32_t)d) { *ok = 0; return w; } *(int32_t*)(w + in->ripoff) = (int32_t)d; }
    return w + in->len; }
/* a call to a function on a breakpoint page: only one with an entry in the program's function table gets a landing pad, as code
 * there may also use a call to find its own address */
static PRUNTIME_FUNCTION fn_entry(ULONG_PTR rip); static volatile LONG npadh, npadl; static int v19 = 191;
static int fn_begin(ULONG_PTR t) { ULONG_PTR m = (ULONG_PTR)GetModuleHandleA(NULL); PRUNTIME_FUNCTION f = fn_entry(t); return f && t - m == f->BeginAddress && !(*(uint8_t*)(m + f->UnwindData) & 0x20); }
/* Small functions that never touch the stack have no entry there. Without a landing pad every call to one left the copies, and
 * one that ends by jumping into a DLL came back to the program's own code, so the next call faulted again. lf_ok reads such a
 * function up to all of its ends. Only if no instruction uses the stack pointer in any way, which also means it cannot look at
 * its return address, does it get a landing pad. Anything unclear counts as a no. */
static int lf_sp(const uint8_t *p, const INS *in) { int i = 0, rex = 0; while (p[i] == 0x66 || p[i] == 0xF2 || p[i] == 0xF3 || p[i] == 0x2E || p[i] == 0x36 || p[i] == 0x3E || p[i] == 0x26 || p[i] == 0x64 || p[i] == 0x65 || p[i] == 0xF0) i++;
    if ((p[i] & 0xF0) == 0x40) rex = p[i++]; if (in->rsp_base) return 1; uint8_t op = p[i], m = in->modrm_off ? p[in->modrm_off] : 0; int group = 0;
    if (op == 0xC4 || op == 0xC5) return 0;   /* vector instructions: the stack pointer can only be an address there */
    if (op == 0x0F) { op = p[i + 1]; if (op == 0xA0 || op == 0xA1 || op == 0xA8 || op == 0xA9) return 1; if (op == 0xCC) return !(rex & 1);
        if (!((op >= 0x40 && op <= 0x4F) || (op >= 0x90 && op <= 0xC1) || op == 0x38 || op == 0x3A || op == 0x7E || op == 0x6E || op == 0x2C || op == 0x2D || op == 0x50 || op == 0xD7 || op == 0xC5)) return 0; group = op == 0xBA || (op >= 0x90 && op <= 0x9F); }
    else { if ((op >= 0x50 && op < 0x60) || op == 0x68 || op == 0x6A || op == 0x8F || op == 0x9C || op == 0x9D || op == 0xC8 || op == 0xC9 || (op == 0xFF && in->reg == 6)) return 1;
        if (op == 0x94 || op == 0xB4 || op == 0xBC) return !(rex & 1);
        group = op == 0x80 || op == 0x81 || op == 0x83 || op == 0xC0 || op == 0xC1 || (op >= 0xD0 && op <= 0xDF) || op == 0xF6 || op == 0xF7 || op == 0xFE || op == 0xFF || op == 0xC6 || op == 0xC7; }
    if (!in->modrm_off) return 0; if (!group && in->reg == 4 && !(rex & 4)) return 1; return (m >> 6) == 3 && (m & 7) == 4 && !(rex & 1); }
static int lf_ok(ULONG_PTR t, int depth) { ULONG_PTR q[16]; int n = 1, total = 0; q[0] = t; if (depth > 2) return 0;
    for (int i = 0; i < n; i++) for (ULONG_PTR a = q[i];;) { INS in; if (++total > 64 || !xl_on_bp_page(a) || xl_is_dr(a) || !xl_dec((const uint8_t*)a, a, &in)) return 0; const uint8_t *p = (const uint8_t*)a; ULONG_PTR to = 0;
        if (in.kind == K_RET) { if (in.len > 2 || p[in.len - 1] != 0xC3) return 0; break; }
        if (in.kind == K_CALL || in.kind == K_CALLI || lf_sp(p, &in)) return 0;
        if (in.kind == K_JMPI) { if (!in.ripoff) return 0; ULONG_PTR at = a + in.len + *(int32_t*)(p + in.ripoff); MEMORY_BASIC_INFORMATION z; if ((at & 0xFFF) > 0xFF8 || !VirtualQuery((void*)at, &z, sizeof z) || z.State != MEM_COMMIT || (z.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
            to = *(ULONG_PTR*)at; if (!to || (pg_find(to) && !fn_begin(to) && !lf_ok(to, depth + 1))) return 0; break; }
        if (in.kind == K_JMP || in.kind == K_JCC) { to = in.target; if ((to ^ t) & ~(ULONG_PTR)0xFFF) { if (pg_find(to) ? !fn_begin(to) && !lf_ok(to, depth + 1) : !fo_ok(to)) return 0; }
            else { int k = 0; while (k < n && q[k] != to) k++; if (k == n) { if (n == 16) return 0; q[n++] = to; } } if (in.kind == K_JMP) break; }
        a += in.len; }
    return 1; }
static int xl_padh(ULONG_PTR t) { if (!(v19 & 4)) return 0; if (!fn_begin(t)) { if (!(v19 & 8) || !lf_ok(t, 0)) return 0; InterlockedIncrement(&npadl); } InterlockedIncrement(&npadh); return 1; }
/* does a call instruction end right before a? The bytes before a page may not be there */
static int after_call(ULONG_PTR a) { const uint8_t *q = (const uint8_t*)a; if ((a & 0xFFF) < 7) { MEMORY_BASIC_INFORMATION m; if (!VirtualQuery((void*)(a - 7), &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0; }
    return q[-5] == 0xE8 || (q[-2] == 0xFF && (q[-1] & 0x38) == 0x10) || (q[-3] == 0xFF && (q[-2] & 0x38) == 0x10) || (q[-6] == 0xFF && (q[-5] & 0x38) == 0x10) || (q[-7] == 0xFF && (q[-6] & 0x38) == 0x10); }
/* returns the copied block for address a (building it if needed), or NULL if the first instruction must be single-stepped */
static uint8_t *xl_get(ULONG_PTR a) {
    BLK *b = xl_find(a); if (b) return b->code; uint32_t cfg = xl_cfg(); if (xl_live < XL_HASH / 2) { uint8_t *o = xl_again(a, cfg); if (o) return o; }
    if (xl_live >= XL_HASH / 2 || xl_nblk >= XL_NBLK || xl_w + 1024 > xl_code + XL_CODE || xl_nmap + 64 > XL_NMAP || xl_nslot + 4 > XL_NSLOT) { static int said; if (!said++) L("block buffers full: falling back to stepping"); return NULL; }
    uint8_t *start = xl_w, *w = start; ULONG_PTR cur = a; uint32_t m0 = xl_nmap; int n = 0, done = 0, s0 = xl_nslot, nf = 0, wa = 0;
    while (!done) {
        if (n > 0 && (xl_is_dr(cur) || !xl_run(cur) || n >= 40)) { int k = xl_newslot(cur); xl_map_[xl_nmap].coff = (uint32_t)(w - start); xl_map_[xl_nmap++].orig = cur; w = xl_note(w, cur); w = xl_jslot(w, k); break; }
        INS in; int ok = xl_dec((const uint8_t*)cur, cur, &in);
        if (ok && ((cur + in.len - 1) & ~(ULONG_PTR)0xFFF) != (cur & ~(ULONG_PTR)0xFFF) && !xl_on_bp_page(cur + in.len - 1)) ok = 1; /* straddles into a normal page: still readable */
        xl_map_[xl_nmap].coff = (uint32_t)(w - start); xl_map_[xl_nmap].orig = cur;
        int extra = 0;
        if (ok) { uint8_t *w0 = w;
            switch (in.kind) {
            case K_PLAIN: w = xl_copy(w, (const uint8_t*)cur, &in, cur, &ok); break;
            case K_RET: if (xt_on && in.len == 1) { *w++ = 0xE9; *(int32_t*)w = (int32_t)(xt_stub - (w + 4)); w += 4; } else w = xl_copy(w, (const uint8_t*)cur, &in, cur, &ok); done = 1; break;
            case K_JMPI: { uint8_t *q = w; w = xl_copy(w, (const uint8_t*)cur, &in, cur, &ok);
                if (ok && xt_on) { q[in.modrm_off] = (q[in.modrm_off] & ~0x38) | (6 << 3); /* push the destination instead */ *w++ = 0xE9; *(int32_t*)w = (int32_t)(xt_stub - (w + 4)); w += 4; } done = 1; break; }
            case K_JMP: { int k = xl_newslot(in.target); w = xl_note(w, in.target); w = xl_jslot(w, k); done = 1; break; }
            case K_JCC: { int kf = xl_newslot(cur + in.len), kt = xl_newslot(in.target); *w++ = 0x0F; *w++ = 0x80 | in.cc; uint8_t *jd = w; w += 4; w = xl_note(w, cur + in.len); w = xl_jslot(w, kf); *(int32_t*)jd = (int32_t)(w - (jd + 4)); w = xl_note(w, in.target); w = xl_jslot(w, kt); done = 1; break; }
            case K_CALL: { if (!xl_on_bp_page(in.target)) wk_off = 1; int k = xl_newslot(in.target); if (wk_off) nf = k + 1; wk_off = 0;
                if (xr_on && (!xl_on_bp_page(in.target) || xl_padh(in.target)) && (fo_on != 1 || xl_on_bp_page(cur))) {   /* an ordinary function elsewhere: let it return straight into copied code */
                    int kr = xl_newslot(cur + in.len); uint8_t *pr = w; w = xl_pushret(w, 0); w = xl_note(w, in.target); w = xl_jslot(w, k);
                    *(uint32_t*)(pr + 8) = (uint32_t)(ULONG_PTR)w; *(uint32_t*)(pr + 16) = (uint32_t)((ULONG_PTR)w >> 32);
                    xl_map_[xl_nmap + 1].coff = (uint32_t)(w - start) | 0x80000000u; xl_map_[xl_nmap + 1].orig = cur + in.len; extra = 1;
                    *w++ = 0x90; w = xl_note(w, cur + in.len); w = xl_jslot(w, kr); InterlockedIncrement(&ncret); }
                else { w = xl_pushret(w, cur + in.len); w = xl_jslot(w, k); wk_add(cur + in.len); wa = 1; }
                done = 1; break; }
            case K_CALLI: { uint8_t *pr = w; w = xl_pushret(w, cur + in.len); uint8_t *q = w; w = xl_copy(w, (const uint8_t*)cur, &in, cur, &ok);
                if (ok && xt_on && ln_on) { q[in.modrm_off] = (q[in.modrm_off] & ~0x38) | (6 << 3); *w++ = 0xE9; *(int32_t*)w = (int32_t)(xt_stub - (w + 4)); w += 4; } else if (ok) q[in.modrm_off] = (q[in.modrm_off] & ~0x38) | (4 << 3);
                if (ok) {
                    if (xr_on && (fo_on != 1 || xl_on_bp_page(cur))) { int kr = xl_newslot(cur + in.len); *(uint32_t*)(pr + 8) = (uint32_t)(ULONG_PTR)w; *(uint32_t*)(pr + 16) = (uint32_t)((ULONG_PTR)w >> 32);
                        xl_map_[xl_nmap + 1].coff = (uint32_t)(w - start) | 0x80000000u; xl_map_[xl_nmap + 1].orig = cur + in.len; extra = 1;
                        *w++ = 0x90; w = xl_note(w, cur + in.len); w = xl_jslot(w, kr); InterlockedIncrement(&ncret); } }
                done = 1; break; }
            }
            if (!ok) { w = w0; extra = 0; } }
        if (!ok) { if (n == 0) { xl_nmap = m0; InterlockedIncrement(&nblk_fail); return NULL; }
            int k = xl_newslot(cur); xl_nmap++; w = xl_jslot(w, k); break; }   /* leave the odd instruction to the trap-flag path */
        xl_nmap += 1 + extra; n++; cur += in.len;
    }
    int idx = xl_nblk++; b = &xl_blk[idx]; b->orig = a; b->code = start; b->clen = (uint32_t)(w - start); b->m0 = m0; b->n = xl_nmap - m0; b->slen = (uint32_t)(cur - a); b->sum = fo_sum(a, b->slen); b->fl = !xl_on_bp_page(a); if (b->fl) InterlockedIncrement(&nfollow); xl_w = (uint8_t*)(((ULONG_PTR)w + 15) & ~(ULONG_PTR)15); b->s0 = (uint32_t)s0; b->sn = (uint32_t)(xl_nslot - s0); b->cfg = cfg; b->nf = nf; b->wa = wa;
    FlushInstructionCache(GetCurrentProcess(), start, w - start); xl_enter(b);
    if (xl_nold < XL_OHASH / 2) { unsigned h = xl_oh(a, cfg); if (!xl_ohash[h]) xl_nold++; xl_ohash[h] = idx + 1; }
    InterlockedIncrement(&nblk_made); return start;
}
/* build a block and, in follow mode, everything it can reach nearby */
static int xl_in(ULONG_PTR rip); static ULONG_PTR xl_landing(ULONG_PTR rip);
static uint8_t *xl_get_all(ULONG_PTR a) { BLK *b = xl_find(a); if (b) return b->code; wk_n = 0; wk_d = 0; uint8_t *r = xl_get(a); if (!r) return r; for (int i = 0; i < wk_n && i < 2048; i++) { wk_d = wk[i].d; xl_get(wk[i].a); } wk_n = 0; return r; }
/* learn: when the same indirect jump target keeps leading back to the same trap, copy the code at that target too */
static struct { ULONG_PTR t, a; int n, lv; } ln[32768]; static volatile LONG nlnused, nlnevict, nlndrop; static volatile LONG nlearn, nlnfail, nlnno, nlnrep, nlnout;
static void ln_entry(ULONG_PTR t, ULONG_PTR sp) { if (!ln_on || !xt_on) return; { PG *p = pg_find(t); static DWORD t0; if (!t0) t0 = GetTickCount(); if (!p || (!p->warm && GetTickCount() - t0 < 38000)) return; } ULONG_PTR a = hn_take(sp); if (xl_in(a)) a = xl_landing(a); if (!a) { nlnno++; return; } if (xl_is_dr(a) || !xl_run(a)) { nlnout++; return; }   /* the way led through a DLL: nothing to copy there */
    unsigned h = (unsigned)(((t * 31 + a) * 0x9E3779B97F4A7C15ull) >> 48), i; int k;
    { /* groups of 8: when a group is full every count in it drops by one, so rare entries fade and busy ones stay */
        unsigned g = h % 4096 * 8; int f = -1; for (k = 0; k < 8; k++) { if (ln[g + k].t == t && ln[g + k].a == a) break; if (f < 0 && ln[g + k].n <= 0) f = k; }
        if (k == 8) { if (f < 0) { for (k = 0; k < 8; k++) ln[g + k].n--; nlndrop++; return; } k = f; if (ln[g + k].t) nlnevict++; ln[g + k].n = 0; } i = g + k; }
    if (!ln[i].t) nlnused++; ln[i].t = t; ln[i].a = a;
    if (++ln[i].n % 32) return; ln[i].n = 0; if (xl_nblk > XL_NBLK / 4 * 3 || xl_w > xl_code + XL_CODE / 4 * 3 || xl_nslot > XL_NSLOT / 4 * 3 || xl_nmap > XL_NMAP / 4 * 3 || xl_live > XL_HASH / 8 * 3) { nlnfail++; return; } int was = xl_find(a) != NULL; uint8_t *c = xl_get_all(a); if (!c) { nlnfail++; return; } xt_set(a, (ULONG_PTR)c, 1); if (was) nlnrep++; if (InterlockedIncrement(&nlearn) <= 30) L("learn: %llx leads to %llx%s", (unsigned long long)a, (unsigned long long)t, was ? " (was copied)" : ""); }
/* When the program's own code keeps calling the same function on a held page, that is one fault per call. After 32 of them the
 * return address of that call is pointed at a landing pad, so the caller goes on in a copy and its next calls need no fault.
 * Most of these calls are indirect, so the target can't be read from the call. It isn't needed: at the start of a function from
 * the function table, and anywhere in one that never touches the stack, the top of the stack is the return address. The bytes
 * before it must still be a call. xl_landing and xl_unstack know these pads like all others. */
static struct { ULONG_PTR t, r; int n, ok, seq; } rp[4096]; static struct { ULONG_PTR a; uint8_t *pad; int seq, ks; } cp[4096]; static volatile LONG nrpad, nrpads, nother;
static uint8_t *rp_pad(ULONG_PTR a) { unsigned i = (unsigned)((a * 0x9E3779B97F4A7C15ull) >> 52); int k; for (k = 0; k < 32 && cp[i].a && cp[i].a != a; k++) i = (i + 1) % 4096; if (k == 32) return NULL; if (cp[i].a == a && cp[i].seq == nflush + 1) return cp[i].pad;
    if (xl_nblk > XL_NBLK / 4 * 3 || xl_w > xl_code + XL_CODE / 4 * 3 || xl_nslot > XL_NSLOT / 4 * 3 || xl_nmap > XL_NMAP / 4 * 3 || xl_live > XL_HASH / 8 * 3) return NULL; if (!xl_get_all(a)) return NULL;
    if ((v19 & 128) && cp[i].a == a && cp[i].pad) { xl_link(cp[i].ks); wk_n = 0; cp[i].seq = nflush + 1; return cp[i].pad; }
    uint8_t *st = xl_w, *w = st; int ks = xl_newslot(a); wk_n = 0; if (ks < 0) return NULL; int idx = xl_nblk++; BLK *b = &xl_blk[idx]; memset(b, 0, sizeof *b); b->orig = a; b->code = st; b->m0 = xl_nmap; b->n = 1; xl_map_[xl_nmap].coff = 0x80000000u; xl_map_[xl_nmap++].orig = a;
    *w++ = 0x90; w = xl_note(w, a); w = xl_jslot(w, ks); b->clen = (uint32_t)(w - st); xl_w = (uint8_t*)(((ULONG_PTR)w + 15) & ~(ULONG_PTR)15); FlushInstructionCache(GetCurrentProcess(), st, w - st); cp[i].a = a; cp[i].pad = st; cp[i].seq = nflush + 1; cp[i].ks = ks; InterlockedIncrement(&nrpads); return st; }
static void rp_entry(const CONTEXT *c) { if (!(v19 & 16) || !ln_on || !xr_on || !xt_on || (c->Rsp & 15) != 8) return; ULONG_PTR t = c->Rip, *sp = (ULONG_PTR*)c->Rsp, r = *sp; if (xl_in(r) || !xl_run(r)) return;
    unsigned i = (unsigned)(((t * 31 + r) * 0x9E3779B97F4A7C15ull) >> 52); if (rp[i].t != t || rp[i].r != r) { if (rp[i].t && --rp[i].n > 0) return; rp[i].t = t; rp[i].r = r; rp[i].n = 0; rp[i].seq = 0; }
    if (++rp[i].n < 32) return; rp[i].n = 64;
    if (rp[i].seq != nflush + 1) { rp[i].seq = nflush + 1; rp[i].ok = after_call(r) && !xl_is_dr(r) && (fn_begin(t) || lf_ok(t, 0)); }
    if (!rp[i].ok) return; uint8_t *p = rp_pad(r); if (!p) return; *sp = (ULONG_PTR)p; InterlockedIncrement(&nrpad); }
/* compare the copies with the program's code, 3000 at a time so the lock is only held briefly */
static DWORD WINAPI fo_check(LPVOID x) { (void)x; int at = 0; for (;;) { Sleep(100); if (!TryAcquireSRWLockExclusive(&lk)) continue; int bad = 0; if (at >= xl_nblk) at = 0; int end = at; for (int live = 0; end < xl_nblk && end < at + 100000 && live < 3000; end++) live += xl_blk[end].gen == xl_gen;
    for (int i = at; i < end; i++) if (xl_blk[i].slen && xl_blk[i].gen == xl_gen && fo_sum(xl_blk[i].orig, xl_blk[i].slen) != xl_blk[i].sum) { bad++; if (InterlockedIncrement(&nstale) <= 60) L("STALE copy: code at %llx (%u bytes, %s) changed", (unsigned long long)xl_blk[i].orig, xl_blk[i].slen, xl_blk[i].fl ? "followed page" : "breakpoint page"); }
    at = end; if (bad) xl_flush(); ReleaseSRWLockExclusive(&lk); } return 0; }
static int xl_in(ULONG_PTR rip) { return xl_code && rip >= (ULONG_PTR)xl_code && rip < (ULONG_PTR)xl_w; }
/* copied-code address -> address of the original instruction (0 if unknown) */
static ULONG_PTR xl_orig(ULONG_PTR rip) { { ULONG_PTR b = bs_orig(rip); if (b) return b; } int lo = 0, hi = xl_nblk - 1; while (lo < hi) { int mid = (lo + hi + 1) / 2; if ((ULONG_PTR)xl_blk[mid].code <= rip) lo = mid; else hi = mid - 1; }
    if (xl_nblk == 0) return 0;
    BLK *b = &xl_blk[lo]; if (rip < (ULONG_PTR)b->code || rip >= (ULONG_PTR)b->code + b->clen) return 0;
    uint32_t off = (uint32_t)(rip - (ULONG_PTR)b->code); ULONG_PTR r = 0;
    for (uint32_t i = 0; i < b->n; i++) { if ((xl_map_[b->m0 + i].coff & 0x7FFFFFFF) <= off) r = xl_map_[b->m0 + i].orig; else break; } return r; }
/* if v is exactly a return landing pad inside copied code: the original return address it stands for, else 0 */
static ULONG_PTR xl_landing(ULONG_PTR rip) { int lo = 0, hi = xl_nblk - 1; if (xl_nblk == 0) return 0; while (lo < hi) { int mid = (lo + hi + 1) / 2; if ((ULONG_PTR)xl_blk[mid].code <= rip) lo = mid; else hi = mid - 1; }
    BLK *b = &xl_blk[lo]; if (rip < (ULONG_PTR)b->code || rip >= (ULONG_PTR)b->code + b->clen) return 0; uint32_t off = (uint32_t)(rip - (ULONG_PTR)b->code) | 0x80000000u;
    for (uint32_t i = 0; i < b->n; i++) if (xl_map_[b->m0 + i].coff == off) return xl_map_[b->m0 + i].orig;
    return 0; }
/* Before an exception is handed to the program, every return address on this thread's stack that points at a landing pad
 * is put back to the original one, so handlers, unwinding and stack walks only ever see the program's own addresses. */
static volatile LONG nunstack;
static void xl_unstack(CONTEXT *c) { if (!xr_on) return; TS *me = get(GetCurrentThreadId(), 0); RS *rs = me ? me->rs : NULL; if (rs) rs->n = 0; ULONG_PTR top = (ULONG_PTR)((NT_TIB*)NtCurrentTeb())->StackBase, lo = (ULONG_PTR)xl_code, hi = (ULONG_PTR)xl_w;
    for (ULONG_PTR *q = (ULONG_PTR*)(c->Rsp & ~(ULONG_PTR)7); (ULONG_PTR)(q + 1) <= top; q++) { ULONG_PTR v = *q; if (v >= lo && v < hi) { ULONG_PTR o = xl_landing(v); if (o) { *q = o; InterlockedIncrement(&nunstack); if (rs && rs->arm && rs->n < 1000) { rs->e[rs->n].q = q; rs->e[rs->n].pad = v; rs->e[rs->n++].orig = o; } } } }
    if (rs) rs->arm = 0; }
/* A breakpoint handler has finished and the program continues. The landing pads go back where nothing changed them, and if
 * the new address can be run from a copy, the copy is entered right away. Both only save the faults that would follow. */
static volatile LONG nrestack, ncontx;
static void cont_fast(TS *s, CONTEXT *c) { if (!xl_on || !xl_code || (c->ContextFlags & CONTEXT_CONTROL) != CONTEXT_CONTROL) return;
    RS *rs = s->rs; if (rs) { for (int i = 0; i < rs->n; i++) if ((ULONG_PTR)rs->e[i].q >= c->Rsp && *rs->e[i].q == rs->e[i].orig) { *rs->e[i].q = rs->e[i].pad; InterlockedIncrement(&nrestack); } rs->n = 0; }
    if (!(v19 & 1) || (c->EFlags & TF)) return;
    AcquireSRWLockExclusive(&lk); PG *p = pg_find(c->Rip);
    { static ULONG_PTR seen[16]; static int ns; int k = 0; while (k < ns && seen[k] != c->Rip) k++; if (k == ns && ns < 16) { seen[ns++] = c->Rip; L("a handler continues at %llx (%s)", (unsigned long long)c->Rip, p ? "breakpoint page" : fo_ok(c->Rip) ? "ordinary code" : "outside the game"); } }
    if ((p ? p->closed : ln_on && fo_ok(c->Rip)) && !s->stepping && !dirty && (!xl_is_dr(c->Rip) || s->rf_addr == c->Rip || (c->EFlags & RF))) { uint8_t *code = xl_get_all(c->Rip);
        if (code) { s->rf_addr = 0; if (p) s->last_rip = s->last_fa = c->Rip; c->Rip = (ULONG_PTR)code; InterlockedIncrement(&ncontx); } }
    ReleaseSRWLockExclusive(&lk); }
/* the program's own function table entry for an address in the exe */
static PRUNTIME_FUNCTION fn_entry(ULONG_PTR rip) { static const uint8_t *m; static PRUNTIME_FUNCTION t; static int n; if (!m) { m = (const uint8_t*)GetModuleHandleA(NULL); const IMAGE_NT_HEADERS *h = (const IMAGE_NT_HEADERS*)(m + ((const IMAGE_DOS_HEADER*)m)->e_lfanew); t = (PRUNTIME_FUNCTION)(m + h->OptionalHeader.DataDirectory[3].VirtualAddress); n = h->OptionalHeader.DataDirectory[3].Size / 12; }
    uint32_t a = (uint32_t)(rip - (ULONG_PTR)m); int lo = 0, hi = n - 1; while (lo <= hi) { int k = (lo + hi) / 2; if (a < t[k].BeginAddress) hi = k - 1; else if (a >= t[k].EndAddress) lo = k + 1; else return &t[k]; } return NULL; }
/* stack walks that do not involve an exception (RtlVirtualUnwind, RtlCaptureStackBackTrace) ask this for the function a
 * copied-code address belongs to */
static PRUNTIME_FUNCTION CALLBACK xl_fn_cb(DWORD64 pc, PVOID ctx) { (void)ctx; ULONG_PTR o = xl_orig((ULONG_PTR)pc); if (!o) return NULL; ULONG_PTR img = (ULONG_PTR)GetModuleHandleA(NULL); PRUNTIME_FUNCTION f = fn_entry(o); if (!f) return NULL;
    /* Wine checks that the entry covers pc itself, so it is moved to the copy, keeping the distance from the function's start */
    static RUNTIME_FUNCTION ring[1024]; static volatile LONG at; PRUNTIME_FUNCTION r = &ring[(unsigned)InterlockedIncrement(&at) % 1024]; r->BeginAddress = (DWORD)(pc - img - (o - img - f->BeginAddress)); r->EndAddress = (DWORD)(pc - img) + 16; r->UnwindData = f->UnwindData; return r; }
/* where block entries (one trap each) come from: reported every 30 s so the expensive ones can be found */
#define EN 4096
typedef struct { ULONG_PTR a, ret; LONG n; } ENT; static ENT etab[EN];
static void eadd(ULONG_PTR a, ULONG_PTR ret) { unsigned i = (unsigned)((a * 0x9E3779B97F4A7C15ull) >> 44) % EN;
    for (int k = 0; k < 64; k++, i = (i + 1) % EN) { if (etab[i].a == a) { etab[i].n++; etab[i].ret = ret; return; } if (!etab[i].a) { etab[i].a = a; etab[i].n = 1; etab[i].ret = ret; return; } } }
static void ereport(void) { ULONG_PTR base = (ULONG_PTR)GetModuleHandleA(NULL); long tot = 0, nret = 0, nfn = 0, nhitv = 0; int used = 0; char line[1800]; int p = 0;
    for (int i = 0; i < EN; i++) if (etab[i].a) { used++; tot += etab[i].n;
        int isret = after_call(etab[i].a);
        if (xl_is_dr(etab[i].a)) nhitv += etab[i].n; else if (isret) nret += etab[i].n; else nfn += etab[i].n; }
    L("  after handlers: %ld entered directly, %ld pads put back, %ld pads for calls to held pages, %ld hits without a fault", ncontx, nrestack, npadh, nint3); L("  learn table: %ld of 32768 used, %ld replaced, %ld dropped", nlnused, nlnevict, nlndrop); L("  learn: %ld added (%ld repeats), %ld refused, %ld entries with no known way in, %ld through a DLL", nlearn, nlnrep, nlnfail, nlnno, nlnout); L("  calls to small functions: %ld pads, %ld returns sent into copies (%ld callers) | entries on other threads %ld", npadl, nrpad, nrpads, nother); L("  follow: blocks=%ld pages=%d stale=%ld live=%d regions=%d | taken back %ld | used: blocks %d%% code %d%% slots %d%% map %d%%", nfollow, fo_n, nstale, xl_live, xt_nl2, nrevive, (int)(xl_nblk * 100ll / XL_NBLK), (int)((xl_w - xl_code) * 100ll / XL_CODE), (int)(xl_nslot * 100ll / XL_NSLOT), (int)(xl_nmap * 100ll / XL_NMAP)); L("  entries/30s: total=%ld after-call(return sites)=%ld breakpoint-addresses=%ld other(function entries, jumps)=%ld distinct=%d", tot, nret, nhitv, nfn, used);
    for (int t = 0; t < 28; t++) { int b = -1; for (int i = 0; i < EN; i++) if (etab[i].a && (b < 0 || etab[i].n > etab[b].n)) b = i; if (b < 0 || etab[b].n == 0) break;
        int isret = after_call(etab[b].a);
        p += snprintf(line + p, sizeof line - p, " +%llx%s x%ld [%llx]", (unsigned long long)(etab[b].a - base), xl_is_dr(etab[b].a) ? "(bp)" : isret ? "(r)" : "", etab[b].n, (unsigned long long)(etab[b].ret - base)); etab[b].n = -etab[b].n; if (p > 1700) break; }
    L("  top:%s", line);
    if (GetEnvironmentVariableA("DRSHIM_BYTES", NULL, 0)) { static int done; if (done++ < 2) { int shown = 0; for (int i = 0; i < EN && shown < 70; i++) if (etab[i].a && !xl_is_dr(etab[i].a)) { const uint8_t *q = (const uint8_t*)etab[i].a; char hx[200]; int n = 0;
        for (int k = -16; k < 12; k++) n += snprintf(hx + n, sizeof hx - n, k == 0 ? "| %02x " : "%02x ", q[k]);
        L("   bytes +%llx: %s", (unsigned long long)(etab[i].a - base), hx); shown++; } } }
    memset(etab, 0, sizeof etab); }
/* False faults: while a program writes to its own memory with WriteProcessMemory, this Wine sets the whole page to "no access" for a
   moment, and a read by another thread at that moment fails. The game keeps writing to one page of its data this way, so now and then
   it closes with an access violation there. The writes are done directly (hWrite below). For what is left, the fault is tried again:
   a "no access" page of the game's own file is given up to 200 ms to come back, and a page that allows the access is tried up to 40
   times, so a real fault still reaches the game. */
static struct { DWORD tid, tick; int n; ULONG_PTR rip, fa; } ff[64]; static volatile LONG nfalse, nffgive; static int ff_on = 1;
static int false_fault(CONTEXT *c, EXCEPTION_RECORD *r) {
    if (!ff_on || r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2 || r->ExceptionInformation[0] > 1) return 0;
    ULONG_PTR fa = r->ExceptionInformation[1]; int wr = r->ExceptionInformation[0] == 1; MEMORY_BASIC_INFORMATION m;
    if (fa < 0x10000 || fa >> 47 || !VirtualQuery((void*)fa, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & PAGE_GUARD)) return 0;
    DWORD ok = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY | (wr ? 0 : PAGE_READONLY | PAGE_EXECUTE_READ);
    int closed = 0;
    if (m.Protect == PAGE_NOACCESS && m.AllocationBase == (void*)GetModuleHandleA(NULL)) { DWORD t0 = GetTickCount(); closed = 1;
        do { if (closed++ > 20) Sleep(1); if (!VirtualQuery((void*)fa, &m, sizeof m)) return 0; } while (m.Protect == PAGE_NOACCESS && GetTickCount() - t0 < 200); }
    if (!(m.Protect & ok)) return 0;
    DWORD tid = GetCurrentThreadId(), now = GetTickCount(); int i = (tid >> 2) % 64;
    if (ff[i].tid != tid || ff[i].rip != c->Rip || ff[i].fa != fa || now - ff[i].tick > 1000) { ff[i].tid = tid; ff[i].rip = c->Rip; ff[i].fa = fa; ff[i].n = 0; }
    if (closed) ff[i].n = 0;
    ff[i].tick = now; int n = ++ff[i].n;
    if (n > 40) { if (InterlockedIncrement(&nffgive) <= 10) L("false fault: gave up, %s %llx at %llx still fails", wr ? "writing" : "reading", (unsigned long long)fa, (unsigned long long)c->Rip); return 0; }
    if (n == 1 && InterlockedIncrement(&nfalse) <= 60) L("false fault: %s %llx at %llx, page %s, trying again", wr ? "writing" : "reading", (unsigned long long)fa, (unsigned long long)c->Rip, closed ? "was closed for a moment" : "allows it");
    if (n > 2) Sleep(1);
    if (n >= 10 && n % 10 == 0) { DWORD o; VirtualProtect((void*)(fa & ~(ULONG_PTR)0xFFF), 0x1000, m.Protect, &o); }
    return 1; }
/* write down everything needed to explain a crash: called for the exceptions that end a program, on any thread, before it sees them */
static void mem_note(const char *w, ULONG_PTR a) { MEMORY_BASIC_INFORMATION m; if (a < 0x10000 || !VirtualQuery((void*)a, &m, sizeof m)) return; char mod[MAX_PATH] = ""; if (m.State == MEM_COMMIT && m.Type == MEM_IMAGE) GetModuleFileNameA((HMODULE)m.AllocationBase, mod, sizeof mod); char *q = strrchr(mod, '\\');
    L("   %s %llx: block starts %llx, region %llx+%llx state=%lx prot=%lx first=%lx type=%lx %s", w, (unsigned long long)a, (unsigned long long)(ULONG_PTR)m.AllocationBase, (unsigned long long)(ULONG_PTR)m.BaseAddress, (unsigned long long)m.RegionSize, m.State, m.Protect, m.AllocationProtect, m.Type, q ? q + 1 : mod); }
static void hex_note(const char *w, ULONG_PTR a, int n) { uint8_t b[160]; SIZE_T got = 0; char t[330]; int p = 0; if (n > 160) n = 160; if (!ReadProcessMemory(GetCurrentProcess(), (void*)a, b, n, &got) || !got) { L("   %s: cannot be read", w); return; } for (SIZE_T i = 0; i < got; i++) p += snprintf(t + p, sizeof t - p, "%02x", b[i]); L("   %s from %llx: %s", w, (unsigned long long)a, t); }
static volatile LONG ncrash; static char logpath[MAX_PATH];
static void crash_note(CONTEXT *c, EXCEPTION_RECORD *r, ULONG_PTR real) { if (InterlockedIncrement(&ncrash) > 6) return; ULONG_PTR base = (ULONG_PTR)GetModuleHandleA(NULL);
    L("EXCEPTION %lx on thread %lu at %llx (running at %llx) info %llx %llx", r->ExceptionCode, GetCurrentThreadId(), (unsigned long long)c->Rip, (unsigned long long)real, (unsigned long long)(r->NumberParameters > 0 ? r->ExceptionInformation[0] : 0), (unsigned long long)(r->NumberParameters > 1 ? r->ExceptionInformation[1] : 0));
    L("   rax=%llx rcx=%llx rdx=%llx rbx=%llx rsp=%llx rbp=%llx rsi=%llx rdi=%llx r8=%llx r9=%llx r10=%llx r11=%llx r12=%llx r13=%llx r14=%llx r15=%llx fl=%lx", c->Rax, c->Rcx, c->Rdx, c->Rbx, c->Rsp, c->Rbp, c->Rsi, c->Rdi, c->R8, c->R9, c->R10, c->R11, c->R12, c->R13, c->R14, c->R15, c->EFlags);
    mem_note("code", real); { ULONG_PTR from = real - 80; MEMORY_BASIC_INFORMATION q; if (VirtualQuery((void*)real, &q, sizeof q) && q.State == MEM_COMMIT) { ULONG_PTR rb = (ULONG_PTR)q.BaseAddress; if (from < rb) from = rb; if (real > from) hex_note("bytes before", from, (int)(real - from));
        if (ncrash == 1 && (real < base || real >= base + 0x4644000)) { ULONG_PTR a = rb; SIZE_T n = q.RegionSize; if (n > 0x40000) { a = (real & ~(ULONG_PTR)0xFFF) - 0x20000; if (a < rb) a = rb; n = rb + q.RegionSize - a; if (n > 0x40000) n = 0x40000; }
            char fn[MAX_PATH]; lstrcpynA(fn, logpath, MAX_PATH - 12); char *d = strrchr(fn, '.'); if (d) *d = 0; lstrcatA(fn, ".code.bin"); HANDLE f = CreateFileA(fn, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (f != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(f, (void*)a, (DWORD)n, &w, NULL); CloseHandle(f); L("   saved %lu bytes from %llx", w, (unsigned long long)a); } } } } hex_note("bytes at", real, 64);
    ULONG_PTR sv[176]; SIZE_T got = 0; if (ReadProcessMemory(GetCurrentProcess(), (void*)(c->Rsp - 128), sv, sizeof sv, &got)) { char ln[1500]; int p = 0; for (int i = 0; i < (int)(got / 8) && p < 1400; i++) { ULONG_PTR v = sv[i], w = xl_in(v) ? xl_orig(v) : 0; int at = i * 8 - 128;
        if (w) p += snprintf(ln + p, sizeof ln - p, " [%+d]copy:%llx", at, (unsigned long long)(w - base)); else if (v > base && v < base + 0x4644000) p += snprintf(ln + p, sizeof ln - p, " [%+d]+%llx", at, (unsigned long long)(v - base)); else if (v >= base + 0x4644000 && v < base + 0x20000000) p += snprintf(ln + p, sizeof ln - p, " [%+d]%llx", at, (unsigned long long)v); } ln[p] = 0; L("   stack:%s", ln); } }
/* Rosetta refuses the register form of the long "do nothing" instruction (0F 1F C0..FF), which every PC processor accepts. The client's helper builds
   drawing code containing 0F 1F F8, so the game closed with c000001d in a level. Skip it, and in memory that belongs to no file switch it to the memory form
   (same length, also does nothing, touches no memory), so that it fails only once. Evolve.exe and the DLLs are never written to. */
static volatile LONG nnop, nnopfix;
static int nop_skip(CONTEXT *c, EXCEPTION_RECORD *r) { if (r->ExceptionCode != 0xC000001D) return 0; uint8_t b[5] = {0}; SIZE_T got = 0; ReadProcessMemory(GetCurrentProcess(), (void*)c->Rip, b, 5, &got);
    int i = 0; while (i < 2 && (b[i] == 0x66 || (b[i] & 0xF0) == 0x40)) i++; if (got < (SIZE_T)i + 3 || b[i] != 0x0F || b[i + 1] != 0x1F || b[i + 2] < 0xC0) return 0;
    uint8_t *m = (uint8_t*)c->Rip + i + 2; MEMORY_BASIC_INFORMATION q; int fixed = 0; DWORD old, tmp; int g = sw_in();
    if (VirtualQuery(m, &q, sizeof q) && q.State == MEM_COMMIT && q.Type == MEM_PRIVATE && VirtualProtect(m, 1, PAGE_EXECUTE_READWRITE, &old)) { *(volatile uint8_t*)m = b[i + 2] & 0x38; VirtualProtect(m, 1, old, &tmp); fixed = 1; InterlockedIncrement(&nnopfix); }
    sw_out(g); if (InterlockedIncrement(&nnop) <= 20) L("skipped a do-nothing instruction Rosetta does not know at %llx (%s)", (unsigned long long)c->Rip, fixed ? "switched to the known form" : "left as it is");
    c->Rip += i + 3; return 1; }
static int pre_dispatch0(CONTEXT *c, EXCEPTION_RECORD *r) {
    if (nop_skip(c, r)) oCont(c, FALSE);
    DWORD tid = GetCurrentThreadId(); ULONG_PTR real_ip = c->Rip;
    gate_park(tid);
    AcquireSRWLockExclusive(&lk);
    if (dirty) { InterlockedExchange(&dirty, 0); sync_pages(); }
    ULONG_PTR stand = r->ExceptionCode == EXCEPTION_BREAKPOINT ? bs_orig(c->Rip) : 0;
    if (xl_in(c->Rip)) { ULONG_PTR o = xl_orig(c->Rip);   /* an exception raised inside copied code is reported at the original instruction */
        if (o) { if (xl_in((ULONG_PTR)r->ExceptionAddress)) r->ExceptionAddress = (void*)o; c->Rip = o; InterlockedIncrement(&nmapped); } }
    TS *s = get(tid, 0);
    if (s) radd(r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? 'a' : r->ExceptionCode == EXCEPTION_SINGLE_STEP ? (s->stepping ? 's' : 'S') : 'x', tid, r, c);
    if (stand) { r->ExceptionCode = EXCEPTION_ACCESS_VIOLATION; r->ExceptionFlags = 0; r->NumberParameters = 2; r->ExceptionInformation[0] = 8; r->ExceptionInformation[1] = stand; r->ExceptionAddress = (void*)stand; c->Rip = stand; if (s) s->rf_addr = 0; InterlockedIncrement(&nint3); }
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        ULONG_PTR fa = r->ExceptionInformation[1]; PG *p = pg_find(fa);
        if (p) {
            if (!p->closed && !(s && s->stepping)) { ReleaseSRWLockExclusive(&lk); InterlockedIncrement(&nretry); oCont(c, FALSE); }
            int hit = -1; int rf_skip = s && s->rf_addr == c->Rip; if (s) s->rf_addr = 0;
            if (s && fa == c->Rip && !rf_skip && !(c->EFlags & RF) && !s->stepping)
                for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] == c->Rip) { hit = n; break; }
            if (hit >= 0) {
                s->dr6 = (1ull << hit) | 0xFFFF0FF0ull; s->in_exc = 1; s->rf_addr = c->Rip;
                if (v19 & 2) { if (!s->rs) s->rs = VirtualAlloc(NULL, sizeof(RS), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (s->rs) s->rs->arm = 1; }
                c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; c->ContextFlags |= CTX_DR;
                r->ExceptionCode = EXCEPTION_SINGLE_STEP; r->ExceptionFlags = 0; r->NumberParameters = 0; r->ExceptionAddress = (void*)c->Rip;
                bs_use(c->Rip);
                ReleaseSRWLockExclusive(&lk);
                if (InterlockedIncrement(&nhit) < 40) L("HIT bp%d at %llx", hit, c->Rip);
                return 0;
            }
            if (xl_on && fa == c->Rip && p->closed && !(c->EFlags & TF) && !(s && s->stepping)) {
                uint8_t *code = xl_get_all(c->Rip); if (code) ln_entry(c->Rip, c->Rsp);
                if (code) { if (s) { s->last_rip = c->Rip; s->last_fa = fa; } eadd(c->Rip, *(ULONG_PTR*)c->Rsp); if (!s || !owner(s)) nother++; rp_entry(c); c->Rip = (ULONG_PTR)code; ReleaseSRWLockExclusive(&lk); InterlockedIncrement(&nblk_enter); oCont(c, FALSE); }
            }
            if (fa != c->Rip) { int wr = r->ExceptionInformation[0] == 1; if (wr) InterlockedExchange(&pending_flush, 1);
                if (InterlockedIncrement(&nwr) <= 60) L("data fault on breakpoint page: kind=%llu fa=%llx rip=%llx prot=%lx", (unsigned long long)r->ExceptionInformation[0], (unsigned long long)fa, (unsigned long long)c->Rip, p->prot); }
            if (!s) s = get(tid, 1);
            if (!s) { pg_open(p); ReleaseSRWLockExclusive(&lk); oCont(c, FALSE); }
            s->last_rip = c->Rip; s->last_fa = fa;
            if (!s->stepping) {
                for (int i = 0; i < MAXT; i++) { TS *o = &tab[i]; if (o->tid && o->tid != tid && o->stepping && owner(o)) { ReleaseSRWLockExclusive(&lk); InterlockedIncrement(&nbusy); SwitchToThread(); oCont(c, FALSE); } }
                s->step_tick = GetTickCount();
                s->stepping = 1; s->had_tf = (c->EFlags & TF) != 0 && !s->late_step; /* after a watchdog release the pending TF is ours */ s->late_step = 0; s->nspg = 0; s->nsusp = 0;
                for (int i = 0; i < MAXT && s->nsusp < 8; i++) { TS *o = &tab[i];
                    if (o->tid && o->tid != tid && o->h && owner(o)) { SuspendThread(o->h); CONTEXT k; k.ContextFlags = CONTEXT_CONTROL; oGet(o->h, &k); s->susp[s->nsusp++] = o->h; } }
            }
            if (s->nspg < 4) { s->spg[s->nspg++] = p; p->open_cnt++; }
            pg_open(p);
            c->EFlags |= TF;
            hadd(c->Rip, fa == c->Rip); if (fa != c->Rip) dadd(tid, fa);
            ReleaseSRWLockExclusive(&lk);
            InterlockedIncrement(&nstep);
            oCont(c, FALSE);
        }
    }
    if (r->ExceptionCode == EXCEPTION_SINGLE_STEP && s && !s->stepping && s->late_step) {
        s->late_step = 0; InterlockedIncrement(&nlate);
        if (!s->had_tf) { ReleaseSRWLockExclusive(&lk); c->EFlags &= ~TF; oCont(c, FALSE); }
    }
    if (r->ExceptionCode == EXCEPTION_SINGLE_STEP && s && s->stepping) {
        PG *np = pg_find(c->Rip);
        if (!xl_on && np && page_wanted(np->pg) && !s->had_tf && s->nsusp == 0 && owner(s)) {
            int ok = 1; for (int i = 0; i < MAXT; i++) { TS *o = &tab[i]; if (o->tid && o->tid != tid && owner(o)) ok = 0; }
            for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] == c->Rip) ok = 0;
            if (ok) { int have = 0; for (int i = 0; i < s->nspg; i++) if (s->spg[i] == np) have = 1;
                if (!have) { if (s->nspg < 4) { s->spg[s->nspg++] = np; np->open_cnt++; pg_open(np); } else ok = 0; } }
            if (ok) { s->step_tick = GetTickCount(); s->last_rip = c->Rip; s->last_fa = c->Rip; hadd(c->Rip, 1); c->EFlags |= TF;
                ReleaseSRWLockExclusive(&lk); InterlockedIncrement(&nstep); InterlockedIncrement(&ncont); oCont(c, FALSE); }
        }
        s->stepping = 0;
        for (int i = 0; i < s->nspg; i++) { PG *p = s->spg[i]; if (p->open_cnt > 0) p->open_cnt--; if (page_wanted(p->pg)) pg_close(p); }
        s->nspg = 0;
        if (pending_flush) { InterlockedExchange(&pending_flush, 0); xl_flush(); }   /* code on a breakpoint page was rewritten: drop the copies */
        for (int i = 0; i < s->nsusp; i++) ResumeThread(s->susp[i]);
        s->nsusp = 0;
        if (!s->had_tf) { ReleaseSRWLockExclusive(&lk); c->EFlags &= ~TF; oCont(c, FALSE); }
    }
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && !(s && s->stepping)) { ReleaseSRWLockExclusive(&lk);
        if (false_fault(c, r)) oCont(c, FALSE);
        AcquireSRWLockExclusive(&lk); }
    if (s && owner(s) && r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION && InterlockedIncrement(&npass) < 60) { L("PASS to game: code=%lx rip=%llx efl=%lx stepping=%d had_tf=%d late=%d", r->ExceptionCode, (unsigned long long)c->Rip, c->EFlags, s->stepping, s->had_tf, s->late_step); if (r->ExceptionCode == EXCEPTION_SINGLE_STEP) rdump("single-step passed to game"); }
    { DWORD ec = r->ExceptionCode; if (ec == 0xC000001D || ec == 0xC0000096 || ec == 0xC0000005 || ec == 0xC0000094 || ec == 0xC00000FD || ec == 0x80000004 || ec == 0x80000003) { ReleaseSRWLockExclusive(&lk); crash_note(c, r, real_ip); AcquireSRWLockExclusive(&lk); } }
    if (s) { s->in_exc = 1; if (s->dr7) { c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; } }
    ReleaseSRWLockExclusive(&lk);
    return 0;
}
__asm__(".globl kiu_stub\nkiu_stub:\n  mov %rsp, %r11\n  and $-16, %rsp\n  sub $0x30, %rsp\n  mov %r11, 0x28(%rsp)\n  mov %r11, %rcx\n  lea 0x4f0(%r11), %rdx\n  call pre_dispatch\n  mov 0x28(%rsp), %rsp\n  jmp *g_kiu_tramp(%rip)\n");
extern void kiu_stub(void);
static void *alloc_near(void *p) { uintptr_t b = (uintptr_t)p & ~(uintptr_t)0xFFFF;
    for (uintptr_t d = 0x10000; d < 0x70000000; d += 0x10000) { void *m = VirtualAlloc((void*)(b - d), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (m) return m;
        m = VirtualAlloc((void*)(b + d), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (m) return m; } return NULL; }
int pre_dispatch(CONTEXT *c, EXCEPTION_RECORD *r) { int v = pre_dispatch0(c, r); xl_unstack(c); return v; }
static int hook_kiu(void) {
    uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "KiUserExceptionDispatcher");
    if (!p || p[0] != 0xfc || p[1] != 0x48 || p[2] != 0x8b || p[3] != 0x05) { L("KiUserExceptionDispatcher: unexpected prologue"); return 0; }
    int32_t rel = *(int32_t*)(p + 4); uint64_t abs = (uint64_t)(p + 8) + rel;
    uint8_t *t = alloc_near(p); if (!t) return 0;
    uint8_t *q = t; *q++ = 0xfc; *q++ = 0x48; *q++ = 0xb8; *(uint64_t*)q = abs; q += 8; *q++ = 0x48; *q++ = 0x8b; *q++ = 0x00;
    *q++ = 0xff; *q++ = 0x25; *(uint32_t*)q = 0; q += 4; *(uint64_t*)q = (uint64_t)(p + 8); q += 8;
    g_kiu_tramp = t;
    uint8_t *g = q; *g++ = 0xff; *g++ = 0x25; *(uint32_t*)g = 0; g += 4; *(uint64_t*)g = (uint64_t)kiu_stub;
    DWORD old; VirtualProtect(p, 8, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xe9; *(int32_t*)(p + 1) = (int32_t)((int64_t)q - (int64_t)(p + 5)); p[5] = 0x90; p[6] = 0x90; p[7] = 0x90;
    VirtualProtect(p, 8, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 8);
    L("hooked KiUserExceptionDispatcher"); return 1; }
/* Wine raises software exceptions (C++ throw, RaiseException) and unwinds without passing KiUserExceptionDispatcher, so the
 * return addresses are put back at the start of RtlRaiseException and RtlUnwindEx too. */
void *g_raise_tramp, *g_unw_tramp; static volatile LONG nraise;
void raise_c(ULONG_PTR *sp) { CONTEXT c; c.Rsp = (ULONG_PTR)sp; InterlockedIncrement(&nraise); xl_unstack(&c); }
#define USTUB(n, t) __asm__(".globl " n "\n" n ":\n push %rcx\n push %rdx\n push %r8\n push %r9\n sub $0x28, %rsp\n lea 0x48(%rsp), %rcx\n call raise_c\n add $0x28, %rsp\n pop %r9\n pop %r8\n pop %rdx\n pop %rcx\n jmp *" t "(%rip)\n");
USTUB("raise_stub", "g_raise_tramp") USTUB("unw_stub", "g_unw_tramp")
extern void raise_stub(void), unw_stub(void);
static int hook_start(const char *name, void *fn, void **out) { uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), name); int n = 0; if (!p) return 0;
    while (n < 14) { INS in; if (!xl_dec(p + n, (ULONG_PTR)p + n, &in) || in.kind != K_PLAIN || in.ripoff) { L("%s: unexpected prologue", name); return 0; } n += in.len; }
    uint8_t *t = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t) return 0; memcpy(t, p, n); t[n] = 0xFF; t[n + 1] = 0x25; memset(t + n + 2, 0, 4); *(ULONG_PTR*)(t + n + 6) = (ULONG_PTR)p + n; *out = t; FlushInstructionCache(GetCurrentProcess(), t, 64);
    uint8_t j[14] = {0xFF, 0x25, 0, 0, 0, 0}; *(ULONG_PTR*)(j + 6) = (ULONG_PTR)fn; DWORD o, x; if (!VirtualProtect(p, 14, PAGE_EXECUTE_READWRITE, &o)) return 0; memcpy(p, j, 14); VirtualProtect(p, 14, o, &x); FlushInstructionCache(GetCurrentProcess(), p, 14); L("hooked %s", name); return 1; }
static void *hook(const char *name, void *fn, uint8_t *slot) {
    uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), name); static const uint8_t sig[] = {0x4c,0x8b,0xd1,0xb8};
    if (!p || memcmp(p, sig, 4) || p[0x15] != 0xeb) { L("hook %s: unexpected stub", name); return NULL; }
    memcpy(slot, p, 32); DWORD old; VirtualProtect(p, 16, PAGE_EXECUTE_READWRITE, &old);
    uint8_t j[14] = {0xff,0x25,0,0,0,0}; *(uint64_t*)(j + 6) = (uint64_t)fn; memcpy(p, j, 14);
    VirtualProtect(p, 16, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 16); return slot; }
/* 1 if the ntdll function has the form hook() / hook_kiu() expect. Checked for all of the essential ones before any is patched. */
static int hookable(const char *name) { uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), name); static const uint8_t sig[] = {0x4c,0x8b,0xd1,0xb8};
    if (!p) return 0;
    if (!strcmp(name, "KiUserExceptionDispatcher")) return p[0] == 0xfc && p[1] == 0x48 && p[2] == 0x8b && p[3] == 0x05;
    return !memcmp(p, sig, 4) && p[0x15] == 0xeb; }
typedef NTSTATUS (NTAPI *pProt)(HANDLE, PVOID *, SIZE_T *, ULONG, ULONG *); static pProt oProt;
/* Rosetta keeps a note for every piece of code that has ever run, and clearing its translated code doesn't remove them. They
 * pile up until its memory has to grow, and from then on each clearing stops the game for a moment. It drops the notes of a
 * page when the page is made writable, also when it was writable before. So a thread goes slowly through all code in the
 * process, 16 KB at a time. Writable code, which is how Wine maps the game's own, gets the protection it already has once
 * more; other code is made writable and then gets its old protection back. The bytes don't change and the code stays
 * executable all the time. Pages this file keeps closed and pages that are being changed right now are left alone. */
static int sw_ms = 10, sw_first = 60; static volatile LONG nsweep;
static NTSTATUS prot_other(HANDLE proc, PVOID *base, SIZE_T *size, ULONG np, ULONG *old) { if (!sw_ms) return oProt(proc, base, size, np, old); int g = sw_in(); NTSTATUS st = oProt(proc, base, size, np, old); sw_out(g); return st; }
static DWORD WINAPI sweep(LPVOID x) { (void)x; Sleep(sw_first * 1000); ULONG_PTR a = 0x10000, mb = (ULONG_PTR)GetModuleHandleA(NULL); LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
    unsigned long long done[3] = {0}, wr = 0, held = 0; double sum = 0, mx = 0; long steps = 0, busy = 0, fail = 0, redo = 0; int round = 1; DWORD tr = GetTickCount();
    for (;;) { MEMORY_BASIC_INFORMATION m; if (a >= 0x7ffffffe0000ull || !VirtualQuery((void*)a, &m, sizeof m)) {
            L("sweep %d: %lu s, %ld steps, KB released: game %llu, other modules %llu, no module %llu (of these writable: %llu) | held %llu | busy %ld failed %ld | step mean %.0f us longest %.0f us | closed again %ld, gave up waiting %ld", round, (GetTickCount() - tr) / 1000, steps, done[0] >> 10, done[1] >> 10, done[2] >> 10, wr >> 10, held >> 10, busy, fail, steps ? sum / steps : 0, mx, redo, nswlate);
            done[0] = done[1] = done[2] = wr = held = 0; sum = mx = 0; steps = busy = fail = 0; round++; tr = GetTickCount(); a = 0x10000; Sleep(1000); continue; }
        ULONG_PTR end = (ULONG_PTR)m.BaseAddress + m.RegionSize; if (end <= a) { a += 0x1000; continue; }
        int w = m.Protect == PAGE_EXECUTE_READWRITE || m.Protect == PAGE_EXECUTE_WRITECOPY; if (m.State != MEM_COMMIT || (!w && m.Protect != PAGE_EXECUTE_READ && m.Protect != PAGE_EXECUTE)) { a = end; continue; }
        if (xl_code && a >= (ULONG_PTR)xl_code && a < (ULONG_PTR)xl_code + XL_CODE) { ULONG_PTR u = (ULONG_PTR)xl_w; if (a >= u) { a = (ULONG_PTR)xl_code + XL_CODE; continue; } if (end > u) end = (u + 0xFFF) & ~(ULONG_PTR)0xFFF; }   /* only the used part of the copies */
        ULONG_PTR e = (a + 0x4000) & ~(ULONG_PTR)0x3FFF; if (e > end) e = end; int own = 0;
        if (!TryAcquireSRWLockExclusive(&lk)) { busy++; Sleep(1); continue; }
        if (!TryAcquireSRWLockExclusive(&sw)) { ReleaseSRWLockExclusive(&lk); busy++; Sleep(1); continue; }
        for (int i = 0; i < npg; i++) if (pgs[i].pg >= a && pgs[i].pg < e) own = 1;
        MEMORY_BASIC_INFORMATION n; int ok = !own && VirtualQuery((void*)a, &n, sizeof n) && n.State == MEM_COMMIT && n.Protect == m.Protect && (ULONG_PTR)n.BaseAddress + n.RegionSize >= e;
        if (ok) { sw_lo = a; sw_hi = e; } ReleaseSRWLockExclusive(&lk);
        if (ok) { PVOID b = (void*)a; SIZE_T sz = e - a; ULONG o, o2; QueryPerformanceCounter(&t0);
            NTSTATUS st = oProt(GetCurrentProcess(), &b, &sz, w ? m.Protect : m.Type == MEM_IMAGE || m.Type == MEM_MAPPED ? PAGE_EXECUTE_WRITECOPY : PAGE_EXECUTE_READWRITE, &o); if (st >= 0 && !w) { b = (void*)a; sz = e - a; oProt(GetCurrentProcess(), &b, &sz, m.Protect, &o2); }
            sw_lo = sw_hi = 0; if (st < 0) fail++; else if (w) wr += e - a;
            QueryPerformanceCounter(&t1); double us = (t1.QuadPart - t0.QuadPart) * 1e6 / f.QuadPart; sum += us; if (us > mx) mx = us; steps++; InterlockedIncrement(&nsweep);
            if (st >= 0) done[(ULONG_PTR)m.AllocationBase == mb ? 0 : m.Type == MEM_IMAGE ? 1 : 2] += e - a; }
        ReleaseSRWLockExclusive(&sw);
        /* a page in this range that had to be closed without waiting any longer: close it again */
        if (ok) { int in = 0; for (int i = 0; i < npg; i++) if (pgs[i].pg >= a && pgs[i].pg < e) in = 1;
            if (in) { AcquireSRWLockExclusive(&lk); for (int i = 0; i < npg; i++) if (pgs[i].pg >= a && pgs[i].pg < e && pgs[i].closed) { pgs[i].closed = 0; pg_close(&pgs[i]); redo++; } ReleaseSRWLockExclusive(&lk); } }
        if (own) held += e - a; a = e; if (ok) Sleep(sw_ms); }
    return 0; }
/* the program changes protection of a breakpoint page itself: remember what it asked for, keep the page closed, drop copied code */
static NTSTATUS NTAPI hProt(HANDLE proc, PVOID *base, SIZE_T *size, ULONG np, ULONG *old) {
    if (vp_self == GetCurrentThreadId() || proc != GetCurrentProcess() || !base || !size) return oProt(proc, base, size, np, old);
    if (!npg) return prot_other(proc, base, size, np, old);
    ULONG_PTR a = (ULONG_PTR)*base & ~(ULONG_PTR)0xFFF, e = ((ULONG_PTR)*base + *size + 0xFFF) & ~(ULONG_PTR)0xFFF; int hit = 0;
    for (int i = 0; i < npg; i++) if (pgs[i].pg >= a && pgs[i].pg < e) hit = 1;
    if (!hit && fo_has(a, e)) { NTSTATUS st = prot_other(proc, base, size, np, old); static LONG nn; if (InterlockedIncrement(&nn) <= 20) L("program changed protection of followed page(s) %llx..%llx to %lx", (unsigned long long)a, (unsigned long long)e, np); InterlockedExchange(&dirty, 1); return st; }
    if (!hit) return prot_other(proc, base, size, np, old);
    int got = 0; for (int i = 0; i < 200 && !(got = TryAcquireSRWLockExclusive(&lk)); i++) Sleep(1);
    int g = sw_ms ? sw_in() : 0; NTSTATUS st = oProt(proc, base, size, np, old); sw_out(g);
    if (st >= 0) { ULONG logical = 0;
        for (int i = 0; i < npg; i++) { PG *p = &pgs[i]; if (p->pg < a || p->pg >= e) continue;
            if (!logical) logical = p->prot;
            if (got && p->closed) { p->prot = np; p->closed = 0; pg_close(p); } }
        if (old && logical && e - a == 0x1000) *old = logical;
        if (got) xl_flush(); else InterlockedExchange(&dirty, 1);
        if (InterlockedIncrement(&nvp) <= 60) L("program changed protection of breakpoint page(s) %llx..%llx to %lx%s", (unsigned long long)a, (unsigned long long)e, np, got ? "" : " (lock busy)"); }
    if (got) ReleaseSRWLockExclusive(&lk);
    return st; }
typedef NTSTATUS (NTAPI *pTerm)(HANDLE, NTSTATUS); static pTerm oTerm;
typedef NTSTATUS (NTAPI *pSusp)(HANDLE, ULONG *); static pSusp oSusp;
static void callers(const char *what, HANDLE h, long arg) { void *bt[24]; USHORT n = RtlCaptureStackBackTrace(1, 24, bt, NULL); char line[900]; int p = 0; ULONG_PTR base = (ULONG_PTR)GetModuleHandleA(NULL);
    ULONG_PTR *sp = (ULONG_PTR*)&bt[24]; 
    for (int i = 0; i < n; i++) p += snprintf(line + p, sizeof line - p, " %llx", (unsigned long long)(ULONG_PTR)bt[i]);
    p += snprintf(line + p, sizeof line - p, " | scan:"); int shown = 0;
    ULONG_PTR top = (ULONG_PTR)((NT_TIB*)NtCurrentTeb())->StackBase;
    for (int j = 0; j < 400 && (ULONG_PTR)&sp[j + 1] <= top && shown < 24 && p < 850; j++) if (sp[j] > base + 0x1000 && sp[j] < base + 0x5000000) { p += snprintf(line + p, sizeof line - p, " +%llx", (unsigned long long)(sp[j] - base)); shown++; }
    L("%s handle=%p target_tid=%lu arg=%lx callers:%s", what, h, h ? tid_of(h) : GetCurrentThreadId(), arg, line); }
static volatile LONG nterm_log;
static NTSTATUS NTAPI hTerm(HANDLE h, NTSTATUS code) { DWORD t = h ? tid_of(h) : GetCurrentThreadId(); TS *o = get(t, 0); if ((o && owner(o)) || InterlockedIncrement(&nterm_log) < 40) callers(o && owner(o) ? "NtTerminateThread of a breakpoint-owning thread" : "NtTerminateThread", h, code); return oTerm(h, code); }
static volatile LONG nsusp_log;
static NTSTATUS NTAPI hSusp(HANDLE h, ULONG *prev) { DWORD t = tid_res(h); int own = t != GetCurrentThreadId() && is_owner_tid(t);
    if (own && InterlockedIncrement(&nsusp_owner) <= 12) callers("NtSuspendThread of a breakpoint-owning thread", h, 0);
    int g = own ? gate_enter(t) : 0; NTSTATUS r = oSusp(h, prev); if (g) gate_leave(); return r; }
typedef NTSTATUS (NTAPI *pFlush)(void); static pFlush oFlush; static volatile LONG nflushwb, napc;
static DWORD owner_other(void) { DWORD me = GetCurrentThreadId(); for (int i = 0; i < MAXT; i++) if (tab[i].tid && tab[i].tid != me && owner(&tab[i])) return tab[i].tid; return 0; }
// NtFlushProcessWriteBuffers interrupts every thread of the process.
static NTSTATUS NTAPI hFlush(void) { if (InterlockedIncrement(&nflushwb) <= 6) callers("NtFlushProcessWriteBuffers", NULL, 0); int g = gate_enter(owner_other()); NTSTATUS r = oFlush(); if (g) gate_leave(); return r; }
typedef NTSTATUS (NTAPI *pApc)(HANDLE, void *, ULONG_PTR, ULONG_PTR, ULONG_PTR); static pApc oApc;
static NTSTATUS NTAPI hApc(HANDLE h, void *f, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c) { DWORD t = tid_res(h); int own = t != GetCurrentThreadId() && is_owner_tid(t);
    if (own && InterlockedIncrement(&napc) <= 6) callers("NtQueueApcThread to a breakpoint-owning thread", h, 0);
    int g = own ? gate_enter(t) : 0; NTSTATUS r = oApc(h, f, a, b, c); if (g) gate_leave(); return r; }
static DWORD WINAPI stress2(LPVOID x) { (void)x; Sleep(25000); L("stress2: FlushProcessWriteBuffers about 150 times a second (gate %s)", gate_on ? "on" : "off"); long n = 0;
    for (;;) { HANDLE h = NULL; for (int i = 0; i < MAXT; i++) if (tab[i].tid && tab[i].h && owner(&tab[i])) h = tab[i].h;
        if (h) { DWORD ec = STILL_ACTIVE; if ((GetExitCodeThread(h, &ec) && ec != STILL_ACTIVE)) { L("stress2: OWNER THREAD IS DEAD after %ld flushes (hits=%ld)", n, nhit); return 0; } FlushProcessWriteBuffers(); if (++n % 1000 == 0) L("stress2: %ld flushes, owner alive, hits=%ld", n, nhit); } Sleep(5); } }
static DWORD WINAPI stress(LPVOID x) { (void)x; Sleep(25000); L("stress: suspending the breakpoint owner and reading its context about 150 times a second (gate %s)", gate_on ? "on" : "off"); long n = 0;
    HANDLE q = NULL, h = NULL; for (int i = 0; i < MAXT; i++) if (tab[i].tid && tab[i].h && owner(&tab[i])) { q = tab[i].h; h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, tab[i].tid); }
    L("stress: handle %p, GetThreadId on it gives %lu", h, h ? GetThreadId(h) : 0);
    for (;;) {
        if (h) { DWORD ec = STILL_ACTIVE; if (WaitForSingleObject(q, 0) == WAIT_OBJECT_0 || (GetExitCodeThread(q, &ec) && ec != STILL_ACTIVE) || SuspendThread(h) == (DWORD)-1) { L("stress: OWNER THREAD IS DEAD after %ld suspends (hits=%ld)", n, nhit); return 0; } CONTEXT k; k.ContextFlags = CONTEXT_CONTROL; GetThreadContext(h, &k); ResumeThread(h); if (++n % 1000 == 0) L("stress: %ld suspends, owner alive, hits=%ld", n, nhit); } Sleep(5); } }
static DWORD WINAPI watchdog(LPVOID x) { (void)x;
    for (;;) { Sleep(20); DWORD now = GetTickCount();
        if (!TryAcquireSRWLockExclusive(&lk)) continue;
        if (dirty) { InterlockedExchange(&dirty, 0); sync_pages(); }
        for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid || !s->stepping || now - s->step_tick < 200) continue;
            s->stepping = 0; s->late_step = 1;
            for (int j = 0; j < s->nspg; j++) { PG *p = s->spg[j]; if (p->open_cnt > 0) p->open_cnt--; if (page_wanted(p->pg)) pg_close(p); }
            s->nspg = 0; int ns = s->nsusp;
            for (int j = 0; j < s->nsusp; j++) ResumeThread(s->susp[j]);
            s->nsusp = 0;
            rdump("watchdog"); if (InterlockedIncrement(&nwd) < 40) L("WATCHDOG: step by tid=%lu never completed (rip=%llx fa=%llx), released %d thread(s)", s->tid, (unsigned long long)s->last_rip, (unsigned long long)s->last_fa, ns);
        }
        ReleaseSRWLockExclusive(&lk); }
    return 0; }
static void stk(DWORD tid, const char *tag) { HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid); if (!h) return;
    static ULONG_PTR buf[1024]; CONTEXT k; memset(&k, 0, sizeof k); k.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER; int n = 0;
    ULONG_PTR base = (ULONG_PTR)GetModuleHandleA(NULL);
    AcquireSRWLockExclusive(&lk);
    TS *ts = get(tid, 0); if (ts && ts->stepping) { ReleaseSRWLockExclusive(&lk); CloseHandle(h); L("%s tid=%lu (mid-step at %llx, not sampled)", tag, tid, (unsigned long long)ts->last_rip); return; }
    DWORD sr = SuspendThread(h), se = GetLastError(); NTSTATUS gs = -1;
    if (sr != (DWORD)-1) { gs = oGet(h, &k); if (gs >= 0 && !IsBadReadPtr((void*)k.Rsp, sizeof buf)) { memcpy(buf, (void*)k.Rsp, sizeof buf); n = 1024; } ResumeThread(h); }
    ReleaseSRWLockExclusive(&lk);
    if (!n) { DWORD ec = 0; GetExitCodeThread(h, &ec); DWORD w = WaitForSingleObject(h, 0); static int q; if (q++ < 6) L("%s tid=%lu UNSAMPLEABLE suspend=%lx err=%lu getctx=%lx exitcode=%lx wait=%lx", tag, tid, sr, se, gs, ec, w); CloseHandle(h); return; }
    CloseHandle(h);
    char line[1500]; int p = snprintf(line, sizeof line, "%s tid=%lu rip=%llx rsp=%llx |", tag, tid, (unsigned long long)k.Rip, (unsigned long long)k.Rsp); int shown = 0;
    for (int j = 0; j < n && shown < 40 && p < 1400; j++) if (buf[j] > base + 0x1000 && buf[j] < base + 0x5000000) { p += snprintf(line + p, sizeof line - p, " +%llx", (unsigned long long)(buf[j] - base)); shown++; }
    L("%s", line); }
static DWORD WINAPI sampler(LPVOID x) { (void)x; for (;;) { Sleep(1000); DWORD m = 0, w[4]; AcquireSRWLockShared(&lk); for (int i = 0; i < MAXT; i++) if (tab[i].tid && owner(&tab[i])) m = tab[i].tid; memcpy(w, d_tid, sizeof w); ReleaseSRWLockShared(&lk);
        if (!m) continue;
        stk(m, "MAIN"); static int c; if (c++ % 5 == 0) for (int i = 0; i < 2; i++) if (w[i] && w[i] != m) stk(w[i], " RDR"); } return 0; }
static DWORD WINAPI report(LPVOID x) { (void)x;
    for (int tick = 1;; tick++) { Sleep(10000); if (tick % 3 == 0 && xl_code && TryAcquireSRWLockExclusive(&lk)) { ereport(); ReleaseSRWLockExclusive(&lk); }
        L("stats sets=%ld hits=%ld blocks: entered=%ld built=%ld chained=%ld undecodable=%ld flushes=%ld remapped=%ld | steps=%ld datafaults=%ld protchanges=%ld ctxreads=%ld masked=%ld restored=%ld returnsites=%ld unstacked=%ld retries=%ld watchdog=%ld late=%ld busy=%ld | owner-suspends=%ld parked=%ld not-parked=%ld writebuffer-flushes=%ld owner-apcs=%ld unnamed-handles=%ld | from-client: suspends=%ld parked=%ld", nset, nhit, nblk_enter, nblk_made, nchain, nblk_fail, nflush, nmapped, nstep, nwr, nvp, nctx, nmask, nunmask, ncret, nunstack, nretry, nwd, nlate, nbusy, nsusp_owner, ngate, ngate_to, nflushwb, napc, nblind, sg->remote, sg->remote_parked); pub_owner();
#ifdef DIAG
        AcquireSRWLockExclusive(&lk); hreport();
        L("  data readers: tid %lu x%ld, %lu x%ld, %lu x%ld | fa first=%llx last=%llx lo=%llx hi=%llx backward-jumps=%ld", d_tid[0], d_cnt[0], d_tid[1], d_cnt[1], d_tid[2], d_cnt[2], (unsigned long long)d_first, (unsigned long long)d_last, (unsigned long long)d_lo, (unsigned long long)d_hi, d_wrap);
        memset(d_tid, 0, sizeof d_tid); memset(d_cnt, 0, sizeof d_cnt); d_lo = ~0ull; d_hi = 0; d_first = 0; d_wrap = 0; ReleaseSRWLockExclusive(&lk);
#endif

        for (int i = 0; i < MAXT; i++) { TS *o = &tab[i]; if (o->tid && owner(o)) L("  owner tid=%lu last_rip=%llx last_fa=%llx stepping=%d rf=%llx", o->tid, (unsigned long long)o->last_rip, (unsigned long long)o->last_fa, o->stepping, (unsigned long long)o->rf_addr); } }
    return 0; }
/* FSR guard. The mod's s2upscale.dll calls CreateDeviceContextState and then SwapDeviceContextState. CrossOver 26.3's DXMT
   accepts the first and ends the process in the second. s2upscale.dll copes with a refusal of the first, so that is what
   it gets: the entry in DXMT's device table is replaced, in memory only. This happens while s2upscale.dll is being loaded,
   so nothing changes for a game that never loads it, and it is done before the first call. */
/* Which DXMT: builds without the call carry its name as text, for the "is not implemented" message, next to the name of
   DXMT's source file. Builds that have it carry only the file name, and Wine's own Direct3D only the call's name. */
typedef struct { ULONG flags; const struct { USHORT len, max; PWSTR buf; } *full, *base; PVOID dll; ULONG size; } LDRN;
typedef VOID (CALLBACK *pLdrCb)(ULONG, const LDRN *, PVOID);
typedef NTSTATUS (NTAPI *pLdrReg)(ULONG, pLdrCb, PVOID, PVOID *);
static const GUID iid_dev1 = { 0xa04bfb29, 0x08ef, 0x43d6, { 0xa4, 0x9c, 0xa9, 0xbd, 0xbd, 0xcb, 0xe6, 0x86 } }; /* ID3D11Device1 */
static HRESULT STDMETHODCALLTYPE fsr_refuse(ID3D11Device1 *d, UINT f, const D3D_FEATURE_LEVEL *l, UINT n, UINT v, REFIID i, D3D_FEATURE_LEVEL *c, ID3DDeviceContextState **s) {
    (void)d; (void)f; (void)l; (void)n; (void)v; (void)i; (void)c; if (s) *s = NULL; L("FSR guard: CreateDeviceContextState refused"); return E_NOTIMPL; }
static int img_has(HMODULE m, const char *t, size_t n) { /* a string in the read-only data of a loaded module */
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)((char*)m + ((IMAGE_DOS_HEADER*)m)->e_lfanew); IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) { if (memcmp(sh[i].Name, ".rdata", 6)) continue;
        const char *a = (char*)m + sh[i].VirtualAddress, *e = a + sh[i].Misc.VirtualSize;
        while (a + n <= e && (a = memchr(a, t[0], e - a - n + 1))) { if (!memcmp(a, t, n)) return 1; a++; } }
    return 0; }
static void fsr_guard(void) { static LONG once; HMODULE m = GetModuleHandleA("d3d11.dll"); if (!m || InterlockedExchange(&once, 1)) return;
    static const char msg[] = "SwapDeviceContextState", src[] = "d3d11_context_impl.cpp";
    if (!img_has(m, src, sizeof src - 1) || !img_has(m, msg, sizeof msg)) { L("FSR guard: not needed with this Direct3D 11"); return; }
    PFN_D3D11_CREATE_DEVICE mk = (PFN_D3D11_CREATE_DEVICE)(void*)GetProcAddress(m, "D3D11CreateDevice"); ID3D11Device *d = NULL; ID3D11Device1 *d1 = NULL; DWORD o, t0 = GetTickCount();
    /* a device of our own, to find the table every DXMT device shares; kept, because letting go of it here could wait for its threads */
    HRESULT h = mk ? mk(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, NULL, NULL) : E_FAIL;
    if (SUCCEEDED(h)) h = ID3D11Device_QueryInterface(d, &iid_dev1, (void**)&d1);
    if (FAILED(h) || !d1) { L("FSR guard: no device (%lx), turning on FSR will close the game", (unsigned long)h); return; }
    void **e = (void**)&d1->lpVtbl->CreateDeviceContextState;
    if (!VirtualProtect(e, sizeof *e, PAGE_READWRITE, &o)) { L("FSR guard: the table cannot be changed, turning on FSR will close the game"); return; }
    InterlockedExchangePointer(e, (void*)fsr_refuse); VirtualProtect(e, sizeof *e, o, &o); L("FSR guard: on, FSR cannot run on this DXMT (%lu ms)", GetTickCount() - t0); }
static VOID CALLBACK fsr_loaded(ULONG why, const LDRN *n, PVOID x) { (void)x;
    if (why == 1 && n->base->len == 13 * sizeof(WCHAR) && !_wcsnicmp(n->base->buf, L"s2upscale.dll", 13)) fsr_guard(); }
static void fsr_init(void) { static PVOID ck; if (GetEnvironmentVariableA("DRSHIM_NOFSRGUARD", NULL, 0)) { L("FSR guard off (DRSHIM_NOFSRGUARD)"); return; }
    pLdrReg reg = (pLdrReg)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "LdrRegisterDllNotification");
    if (!reg || reg(0, fsr_loaded, NULL, &ck) < 0) L("FSR guard: this Wine does not report loaded DLLs, turning on FSR may close the game");
    else if (GetModuleHandleA("s2upscale.dll")) fsr_guard(); }
/* Pages in memory: a program can ask which of its pages are in physical memory (QueryWorkingSetEx). Wine reads that from
   /proc/self/pagemap, which macOS does not have, and most builds then answer "none" and report success. Since client 0.2.124 the
   client's stage helper skips such pages when it looks for the game's settings, finds nothing, and the main menu stays at "Checking your
   account". If a page that was just written is reported as not in memory, the question is refused instead, and the helper reads
   the memory directly, as it did before 0.2.124. */
/* Writes to the program's own plain data: a direct copy, so that the page stays readable. Everything else goes to Wine. */
typedef NTSTATUS (NTAPI *pWrite)(HANDLE, PVOID, LPCVOID, SIZE_T, SIZE_T *); static pWrite oWrite; static volatile LONG ndirect;
static int plain(const void *a, SIZE_T n, DWORD ok) { MEMORY_BASIC_INFORMATION m;
    return VirtualQuery(a, &m, sizeof m) && m.State == MEM_COMMIT && (m.Protect & ok) && !(m.Protect & PAGE_GUARD) && n <= (SIZE_T)((char*)m.BaseAddress + m.RegionSize - (const char*)a); }
static NTSTATUS NTAPI hWrite(HANDLE p, PVOID a, LPCVOID src, SIZE_T n, SIZE_T *ret) {
    if (p == GetCurrentProcess() && n && n <= 4096 && plain(a, n, PAGE_READWRITE | PAGE_WRITECOPY) && plain(src, n, PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) {
        if (n == 4 && !((ULONG_PTR)a & 3)) *(volatile uint32_t*)a = *(const uint32_t*)src; else if (n == 8 && !((ULONG_PTR)a & 7)) *(volatile uint64_t*)a = *(const uint64_t*)src; else memmove(a, src, n);
        if (ret) *ret = n;
        if (InterlockedIncrement(&ndirect) == 1) L("own writes: first one done directly, at %llx", (unsigned long long)(ULONG_PTR)a);
        return 0; }
    return oWrite(p, a, src, n, ret); }
static void wr_init(void) { if (GetEnvironmentVariableA("DRSHIM_NOWRITEFIX", NULL, 0)) { L("own writes: left to Wine (DRSHIM_NOWRITEFIX)"); return; }
    oWrite = (pWrite)(tramp + 576); if (!hook("NtWriteVirtualMemory", hWrite, tramp + 576)) { oWrite = NULL; L("own writes: NtWriteVirtualMemory is not hooked"); } }
typedef NTSTATUS (NTAPI *pQvm)(HANDLE, LPCVOID, ULONG, PVOID, SIZE_T, SIZE_T *); static pQvm oQvm; static volatile LONG nws;
static NTSTATUS NTAPI hQvm(HANDLE p, LPCVOID a, ULONG cls, PVOID buf, SIZE_T len, SIZE_T *ret) {
    if (cls != 4 /* MemoryWorkingSetExInformation */) return oQvm(p, a, cls, buf, len, ret);
    if (InterlockedIncrement(&nws) == 1) L("page check: first question refused, the program has to read the memory itself");
    return (NTSTATUS)0xC0000003; /* STATUS_INVALID_INFO_CLASS */ }
static void ws_init(void) { if (GetEnvironmentVariableA("DRSHIM_NOWSFIX", NULL, 0)) { L("page check fix off (DRSHIM_NOWSFIX)"); return; }
    pQvm q = (pQvm)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryVirtualMemory"); struct { PVOID va; ULONG_PTR attr; } w = {0};
    volatile char *t = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!q || !t) return;
    *t = 1; w.va = (PVOID)t; NTSTATUS st = q(GetCurrentProcess(), NULL, 4, &w, sizeof w, NULL); VirtualFree((PVOID)t, 0, MEM_RELEASE);
    if (st < 0 || (w.attr & 1)) { L("page check: this Wine %s, left alone", st < 0 ? "refuses it" : "answers correctly"); return; }
    oQvm = (pQvm)(tramp + 512); if (!hook("NtQueryVirtualMemory", hQvm, tramp + 512)) { L("page check: NtQueryVirtualMemory is not hooked, the account check may not finish"); return; }
    L("page check: this Wine reports every page as not in memory, refusing the question instead"); }
static DWORD WINAPI warm_run(LPVOID x) { (void)x; static const uint32_t pg[] = { 0x2a7, 0x2ae, 0x1666, 0x16b0, 0x16bc, 0x16bf, 0x16c2, 0x1732, 0x173a, 0x173f, 0x1b8a, 0x1cd7, 0x1e3c, 0x1eb9, 0x1fb9 }; ULONG_PTR lo = (ULONG_PTR)GetModuleHandleA(NULL);
    for (;;) { Sleep(500); int o = 0; for (int i = 0; i < MAXT; i++) if (tab[i].tid && owner(&tab[i])) o = 1; if (o) break; } Sleep(8000);
    AcquireSRWLockExclusive(&lk); int k = 0; for (int i = 0; i < (int)(sizeof pg / sizeof *pg); i++) { ULONG_PTR a = lo + ((ULONG_PTR)pg[i] << 12); if (pg_find(a) || npg >= MAXP) continue;
        PG *p = &pgs[npg]; sw_leave(a); memset(p, 0, sizeof *p); p->pg = a; p->prot = PAGE_EXECUTE_WRITECOPY; p->warm = 1; warm_pg[warm_n] = a; npg++; warm_n++; k++; }
    sync_pages(); int c = 0; for (int i = 0; i < npg; i++) if (pgs[i].warm && pgs[i].closed) c++; ReleaseSRWLockExclusive(&lk); for (ULONG_PTR a = lo + 0x4644000, n = 0; a < lo + 0x9000000 && n < 24; ) { MEMORY_BASIC_INFORMATION m; if (!VirtualQuery((void*)a, &m, sizeof m)) break; if (m.State == MEM_COMMIT) { n++; mem_note("behind the game", (ULONG_PTR)m.BaseAddress); } a = (ULONG_PTR)m.BaseAddress + m.RegionSize; }
    L("warm: %d pages added, %d closed, npg %d", k, c, npg); return 0; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) { (void)r;
    if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); static int once; if (once++) return TRUE;
        { char lp[MAX_PATH]; DWORD n = GetModuleFileNameA(h, lp, sizeof lp - 8); char *dot = n ? strrchr(lp, '.') : NULL; if (dot) { strcpy(dot, ".log"); lstrcpynA(logpath, lp, MAX_PATH); char pv[MAX_PATH + 8]; memcpy(pv, lp, dot - lp); strcpy(pv + (dot - lp), ".prev.log"); MoveFileExA(lp, pv, MOVEFILE_REPLACE_EXISTING); lg = fopen(lp, "w"); } } /* log sits next to the DLL */ char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, sizeof exe);
        { const char *nm = strrchr(exe, '\\'); L("drshim v20 attached to %s pid=%lu", nm ? nm + 1 : exe, GetCurrentProcessId()); } sg_init();   /* name only: the folder can hold a user name, and people share this log */
        tramp = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!tramp || !hookable("NtContinue") || !hookable("NtSetContextThread") || !hookable("NtGetContextThread") || !hookable("KiUserExceptionDispatcher")) {
            L("ntdll is not in the form this was written for: nothing installed, the program runs as if drshim were not loaded"); return TRUE; }
        oCont0 = (pCont)hook("NtContinue", hCont, tramp + 128); oSet = (pSetCtx)hook("NtSetContextThread", hSet, tramp); oGet = (pGetCtx)hook("NtGetContextThread", hGet, tramp + 64);
        { CONTEXT k; memset(&k, 0, sizeof k); k.ContextFlags = CTX_DR; k.Dr0 = (ULONG_PTR)&dr_strip; k.Dr7 = 1; NTSTATUS pr = oSet((HANDLE)-2, &k); dr_strip = pr < 0;
          k.Dr0 = 0; k.Dr7 = 0; oSet((HANDLE)-2, &k);
          L("debug registers in a context: %s (status %lx)", dr_strip ? "refused by this Wine, so the flag is removed" : "accepted by this Wine", (unsigned long)pr); }
        hook_kiu();
        oProt = (pProt)(tramp + 256); /* valid before the patch lands: hook() itself calls VirtualProtect */ if (!hook("NtProtectVirtualMemory", hProt, tramp + 256)) { oProt = NULL; L("protection changes by the program are not tracked"); } if (GetEnvironmentVariableA("DRSHIM_NOBLOCKS", NULL, 0)) { xl_on = 0; L("block execution off (DRSHIM_NOBLOCKS)"); } else xl_init();
        if (xr_on) { hook_start("RtlRaiseException", raise_stub, &g_raise_tramp); hook_start("RtlUnwindEx", unw_stub, &g_unw_tramp); }
        CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
        { char b[16]; if (GetEnvironmentVariableA("DRSHIM_SWEEP", b, sizeof b)) sw_ms = atoi(b); if (GetEnvironmentVariableA("DRSHIM_SWEEP1", b, sizeof b)) sw_first = atoi(b); }
        if (sw_ms && oProt) CreateThread(NULL, 0, sweep, NULL, 0, NULL);
        CreateThread(NULL, 0, report, NULL, 0, NULL); if (ln_on) CreateThread(NULL, 0, warm_run, NULL, 0, NULL); if (fo_on) CreateThread(NULL, 0, fo_check, NULL, 0, NULL);
#ifdef DIAG
        CreateThread(NULL, 0, sampler, NULL, 0, NULL);
#endif
        oTerm = (pTerm)(tramp + 192); if (!hook("NtTerminateThread", hTerm, tramp + 192)) oTerm = NULL;
        fsr_init(); ws_init(); wr_init();
        if (GetEnvironmentVariableA("DRSHIM_NOFALSEFIX", NULL, 0)) { ff_on = 0; L("false fault fix off (DRSHIM_NOFALSEFIX)"); }
        if (GetEnvironmentVariableA("DRSHIM_NOGATE", NULL, 0)) { gate_on = 0; L("gate off (DRSHIM_NOGATE)"); }
        oSusp = (pSusp)(tramp + 320); if (!hook("NtSuspendThread", hSusp, tramp + 320)) { oSusp = NULL; L("NtSuspendThread is not hooked"); }
        oFlush = (pFlush)(tramp + 384); if (!hook("NtFlushProcessWriteBuffers", hFlush, tramp + 384)) { oFlush = NULL; L("NtFlushProcessWriteBuffers is not hooked"); }
        oApc = (pApc)(tramp + 448); if (!hook("NtQueueApcThread", hApc, tramp + 448)) { oApc = NULL; L("NtQueueApcThread is not hooked"); }
        if (GetEnvironmentVariableA("DRSHIM_STRESS", NULL, 0)) CreateThread(NULL, 0, stress, NULL, 0, NULL);
        if (GetEnvironmentVariableA("DRSHIM_STRESS2", NULL, 0)) CreateThread(NULL, 0, stress2, NULL, 0, NULL);
        }
    return TRUE; }
