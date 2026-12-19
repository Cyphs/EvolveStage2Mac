// drshim v7: emulate x86 hardware execute-breakpoints under Wine/Rosetta. No code bytes are modified.
// Pages holding an enabled breakpoint are kept PAGE_READONLY (readable, not executable):
//   - data reads of those pages (e.g. the game's own code scans) cost nothing
//   - executing on them faults into our pre-dispatch hook:
//       owner exactly at DRn        -> delivered as EXCEPTION_SINGLE_STEP with Dr6 (a real DR hit)
//       anything else               -> page opened, instruction(s) run under the trap flag, page closed again.
//         A sole breakpoint owner keeps stepping (1 trap/instruction) until it leaves the breakpoint pages.
// v6 used PAGE_NOACCESS and suspended the owner for every foreign read; a suspend signal landing while the
// owner was itself mid single-step made Wine abort that thread ("nested exception on signal stack").
// v7 never suspends a thread that is mid-step.
// Build: x86_64-w64-mingw32-gcc -O2 -shared -o drshim.dll drshim.c   (add -DDIAG for the step histogram,
// per-second main-thread stack samples and thread-exit logging; the plain build only logs 10 s statistics).
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#define MAXT 512
#define MAXP 16
#define TF 0x100
#define RF 0x10000
#define CTX_DR 0x00100010
typedef LONG NTSTATUS;
typedef NTSTATUS (NTAPI *pSetCtx)(HANDLE, const CONTEXT *);
typedef NTSTATUS (NTAPI *pGetCtx)(HANDLE, CONTEXT *);
typedef NTSTATUS (NTAPI *pCont)(CONTEXT *, BOOLEAN);
typedef struct { ULONG_PTR pg; DWORD prot; int closed; int open_cnt; } PG;
typedef struct { DWORD tid; HANDLE h; DWORD64 dr[4]; DWORD64 dr6, dr7; int stepping; int had_tf; int in_exc; ULONG_PTR rf_addr;
                 PG *spg[4]; int nspg; HANDLE susp[8]; int nsusp; DWORD step_tick; int late_step; ULONG_PTR last_rip, last_fa; } TS;
static TS tab[MAXT]; static PG pgs[MAXP]; static int npg;
static SRWLOCK lk = SRWLOCK_INIT;
static pSetCtx oSet; static pGetCtx oGet; static pCont oCont;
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
    if (!d_first) d_first = fa; if (fa < d_last) d_wrap++; d_last = fa; if (fa < d_lo) d_lo = fa; if (fa > d_hi) d_hi = fa; }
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
static int page_wanted(ULONG_PTR pg) { for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue;
    for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] && (s->dr[n] & ~(ULONG_PTR)0xFFF) == pg) return 1; } return 0; }
static PG *pg_find(ULONG_PTR a) { a &= ~(ULONG_PTR)0xFFF; for (int i = 0; i < npg; i++) if (pgs[i].pg == a) return &pgs[i]; return NULL; }
static void pg_close(PG *p) { DWORD o; if (!p->closed && p->open_cnt == 0 && VirtualProtect((void*)p->pg, 0x1000, PAGE_READONLY, &o)) { if (o != PAGE_READONLY) p->prot = o; p->closed = 1; } }
static void pg_open(PG *p) { DWORD o; if (p->closed) { VirtualProtect((void*)p->pg, 0x1000, p->prot, &o); p->closed = 0; } }
static void sync_pages(void) {
    for (int i = 0; i < MAXT; i++) { TS *s = &tab[i]; if (!s->tid) continue;
        for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] && !pg_find(s->dr[n]) && npg < MAXP) { pgs[npg].pg = s->dr[n] & ~(ULONG_PTR)0xFFF; pgs[npg].prot = PAGE_EXECUTE_READ; pgs[npg].closed = 0; pgs[npg].open_cnt = 0; npg++; } }
    for (int i = 0; i < npg; i++) { if (page_wanted(pgs[i].pg)) pg_close(&pgs[i]); else pg_open(&pgs[i]); }
}
static DWORD tid_of(HANDLE h) { if (h == (HANDLE)-2) return GetCurrentThreadId(); return GetThreadId(h); }
static void store(DWORD tid, const CONTEXT *c, const char *via) {
    if ((c->ContextFlags & CTX_DR) != CTX_DR) return;
    AcquireSRWLockExclusive(&lk);
    TS *s = get(tid, c->Dr7 != 0); int ch = 0;
    if (s) { ch = s->dr[0] != c->Dr0 || s->dr[1] != c->Dr1 || s->dr[2] != c->Dr2 || s->dr[3] != c->Dr3 || s->dr7 != c->Dr7;
        s->dr[0] = c->Dr0; s->dr[1] = c->Dr1; s->dr[2] = c->Dr2; s->dr[3] = c->Dr3; s->dr6 = c->Dr6; s->dr7 = c->Dr7;
        if (!s->h) s->h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid); }
    if (ch) sync_pages();
    ReleaseSRWLockExclusive(&lk);
    if (ch && InterlockedIncrement(&nset) < 50) L("%s tid=%lu Dr0=%llx Dr1=%llx Dr2=%llx Dr3=%llx Dr7=%llx", via, tid, c->Dr0, c->Dr1, c->Dr2, c->Dr3, c->Dr7);
}
static NTSTATUS NTAPI hSet(HANDLE h, const CONTEXT *c) { store(tid_of(h), c, "SetContext"); return oSet(h, c); }
static NTSTATUS NTAPI hGet(HANDLE h, CONTEXT *c) { NTSTATUS r = oGet(h, c);
    if ((c->ContextFlags & CTX_DR) == CTX_DR) { AcquireSRWLockShared(&lk); TS *s = get(tid_of(h), 0);
        if (s) { c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; }
        ReleaseSRWLockShared(&lk); } return r; }
static NTSTATUS NTAPI hCont(CONTEXT *c, BOOLEAN alert) {
    DWORD tid = GetCurrentThreadId();
    AcquireSRWLockExclusive(&lk);
    TS *e = get(tid, 0); int from_exc = e && e->in_exc; if (e) e->in_exc = 0;
    if (e && e->rf_addr && c->Rip != e->rf_addr) e->rf_addr = 0;
    if (e && !from_exc && e->dr7 && !c->Dr7 && !c->Dr0 && !c->Dr1 && !c->Dr2 && !c->Dr3) { c->Dr0 = e->dr[0]; c->Dr1 = e->dr[1]; c->Dr2 = e->dr[2]; c->Dr3 = e->dr[3]; c->Dr7 = e->dr7; }
    ReleaseSRWLockExclusive(&lk);
    store(tid, c, "Continue");
    return oCont(c, alert);
}
int pre_dispatch(CONTEXT *c, EXCEPTION_RECORD *r) {
    DWORD tid = GetCurrentThreadId();
    AcquireSRWLockExclusive(&lk);
    TS *s = get(tid, 0);
    if (s) radd(r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? 'a' : r->ExceptionCode == EXCEPTION_SINGLE_STEP ? (s->stepping ? 's' : 'S') : 'x', tid, r, c);
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        ULONG_PTR fa = r->ExceptionInformation[1]; PG *p = pg_find(fa);
        if (p) {
            if (!p->closed && !(s && s->stepping)) { ReleaseSRWLockExclusive(&lk); InterlockedIncrement(&nretry); oCont(c, FALSE); }
            int hit = -1; int rf_skip = s && s->rf_addr == c->Rip; if (s) s->rf_addr = 0;
            if (s && fa == c->Rip && !rf_skip && !(c->EFlags & RF) && !s->stepping)
                for (int n = 0; n < 4; n++) if (en(s, n) && ex(s, n) && s->dr[n] == c->Rip) { hit = n; break; }
            if (hit >= 0) {
                s->dr6 = (1ull << hit) | 0xFFFF0FF0ull; s->in_exc = 1; s->rf_addr = c->Rip;
                c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; c->ContextFlags |= CTX_DR;
                r->ExceptionCode = EXCEPTION_SINGLE_STEP; r->ExceptionFlags = 0; r->NumberParameters = 0; r->ExceptionAddress = (void*)c->Rip;
                ReleaseSRWLockExclusive(&lk);
                if (InterlockedIncrement(&nhit) < 40) L("HIT bp%d at %llx", hit, c->Rip);
                return 0;
            }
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
        if (np && page_wanted(np->pg) && !s->had_tf && s->nsusp == 0 && owner(s)) {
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
        for (int i = 0; i < s->nsusp; i++) ResumeThread(s->susp[i]);
        s->nsusp = 0;
        if (!s->had_tf) { ReleaseSRWLockExclusive(&lk); c->EFlags &= ~TF; oCont(c, FALSE); }
    }
    if (s && owner(s) && r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION && InterlockedIncrement(&npass) < 60) { L("PASS to game: code=%lx rip=%llx efl=%lx stepping=%d had_tf=%d late=%d", r->ExceptionCode, (unsigned long long)c->Rip, c->EFlags, s->stepping, s->had_tf, s->late_step); if (r->ExceptionCode == EXCEPTION_SINGLE_STEP) rdump("single-step passed to game"); }
    if (s) { s->in_exc = 1; if (s->dr7) { c->Dr0 = s->dr[0]; c->Dr1 = s->dr[1]; c->Dr2 = s->dr[2]; c->Dr3 = s->dr[3]; c->Dr6 = s->dr6; c->Dr7 = s->dr7; } }
    ReleaseSRWLockExclusive(&lk);
    return 0;
}
__asm__(".globl kiu_stub\nkiu_stub:\n  mov %rsp, %r11\n  and $-16, %rsp\n  sub $0x30, %rsp\n  mov %r11, 0x28(%rsp)\n  mov %r11, %rcx\n  lea 0x4f0(%r11), %rdx\n  call pre_dispatch\n  mov 0x28(%rsp), %rsp\n  jmp *g_kiu_tramp(%rip)\n");
extern void kiu_stub(void);
static void *alloc_near(void *p) { uintptr_t b = (uintptr_t)p & ~(uintptr_t)0xFFFF;
    for (uintptr_t d = 0x10000; d < 0x70000000; d += 0x10000) { void *m = VirtualAlloc((void*)(b - d), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (m) return m;
        m = VirtualAlloc((void*)(b + d), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (m) return m; } return NULL; }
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
static void *hook(const char *name, void *fn, uint8_t *slot) {
    uint8_t *p = (uint8_t*)GetProcAddress(GetModuleHandleA("ntdll.dll"), name); static const uint8_t sig[] = {0x4c,0x8b,0xd1,0xb8};
    if (!p || memcmp(p, sig, 4) || p[0x15] != 0xeb) { L("hook %s: unexpected stub", name); return NULL; }
    memcpy(slot, p, 32); DWORD old; VirtualProtect(p, 16, PAGE_EXECUTE_READWRITE, &old);
    uint8_t j[14] = {0xff,0x25,0,0,0,0}; *(uint64_t*)(j + 6) = (uint64_t)fn; memcpy(p, j, 14);
    VirtualProtect(p, 16, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 16); return slot; }
typedef NTSTATUS (NTAPI *pTerm)(HANDLE, NTSTATUS); static pTerm oTerm;
typedef NTSTATUS (NTAPI *pSusp)(HANDLE, ULONG *); static pSusp oSusp;
static void callers(const char *what, HANDLE h, long arg) { void *bt[24]; USHORT n = RtlCaptureStackBackTrace(1, 24, bt, NULL); char line[900]; int p = 0; ULONG_PTR base = (ULONG_PTR)GetModuleHandleA(NULL);
    ULONG_PTR *sp = (ULONG_PTR*)&bt[24]; 
    for (int i = 0; i < n; i++) p += snprintf(line + p, sizeof line - p, " %llx", (unsigned long long)(ULONG_PTR)bt[i]);
    p += snprintf(line + p, sizeof line - p, " | scan:"); int shown = 0;
    ULONG_PTR top = (ULONG_PTR)((NT_TIB*)NtCurrentTeb())->StackBase;
    for (int j = 0; j < 400 && (ULONG_PTR)&sp[j + 1] <= top && shown < 24 && p < 850; j++) if (sp[j] > base + 0x1000 && sp[j] < base + 0x5000000) { p += snprintf(line + p, sizeof line - p, " +%llx", (unsigned long long)(sp[j] - base)); shown++; }
    L("%s handle=%p target_tid=%lu arg=%lx callers:%s", what, h, h ? tid_of(h) : GetCurrentThreadId(), arg, line); }
static NTSTATUS NTAPI hTerm(HANDLE h, NTSTATUS code) { callers("NtTerminateThread", h, code); return oTerm(h, code); }
static volatile LONG nsusp_log;
static NTSTATUS NTAPI hSusp(HANDLE h, ULONG *prev) { static __thread int in; if (!in && InterlockedIncrement(&nsusp_log) < 30) { in = 1; callers("NtSuspendThread", h, 0); in = 0; } return oSusp(h, prev); }
static DWORD WINAPI watchdog(LPVOID x) {
    for (;;) { Sleep(20); DWORD now = GetTickCount();
        AcquireSRWLockExclusive(&lk);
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
static DWORD WINAPI sampler(LPVOID x) { for (;;) { Sleep(1000); DWORD m = 0, w[4]; AcquireSRWLockShared(&lk); for (int i = 0; i < MAXT; i++) if (tab[i].tid && owner(&tab[i])) m = tab[i].tid; memcpy(w, d_tid, sizeof w); ReleaseSRWLockShared(&lk);
        if (!m) continue; stk(m, "MAIN"); static int c; if (c++ % 5 == 0) for (int i = 0; i < 2; i++) if (w[i] && w[i] != m) stk(w[i], " RDR"); } return 0; }
static DWORD WINAPI report(LPVOID x) {
    for (;;) { Sleep(10000); L("stats sets=%ld hits=%ld steps=%ld (continued=%ld) retries=%ld watchdog=%ld late=%ld busy=%ld", nset, nhit, nstep, ncont, nretry, nwd, nlate, nbusy); 
#ifdef DIAG
        AcquireSRWLockExclusive(&lk); hreport();
        L("  data readers: tid %lu x%ld, %lu x%ld, %lu x%ld | fa first=%llx last=%llx lo=%llx hi=%llx backward-jumps=%ld", d_tid[0], d_cnt[0], d_tid[1], d_cnt[1], d_tid[2], d_cnt[2], (unsigned long long)d_first, (unsigned long long)d_last, (unsigned long long)d_lo, (unsigned long long)d_hi, d_wrap);
        memset(d_tid, 0, sizeof d_tid); memset(d_cnt, 0, sizeof d_cnt); d_lo = ~0ull; d_hi = 0; d_first = 0; d_wrap = 0; ReleaseSRWLockExclusive(&lk);
#endif

        for (int i = 0; i < MAXT; i++) { TS *o = &tab[i]; if (o->tid && owner(o)) L("  owner tid=%lu last_rip=%llx last_fa=%llx stepping=%d rf=%llx", o->tid, (unsigned long long)o->last_rip, (unsigned long long)o->last_fa, o->stepping, (unsigned long long)o->rf_addr); } }
    return 0; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); static int once; if (once++) return TRUE;
        { char lp[MAX_PATH]; DWORD n = GetModuleFileNameA(h, lp, sizeof lp - 8); char *dot = n ? strrchr(lp, '.') : NULL; if (dot) { strcpy(dot, ".log"); lg = fopen(lp, "a"); } } /* log sits next to the DLL */ char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, sizeof exe);
        L("drshim v7 attached to %s pid=%lu", exe, GetCurrentProcessId());
        tramp = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        oCont = (pCont)hook("NtContinue", hCont, tramp + 128); oSet = (pSetCtx)hook("NtSetContextThread", hSet, tramp); oGet = (pGetCtx)hook("NtGetContextThread", hGet, tramp + 64);
        if (oCont) hook_kiu();
        CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
        CreateThread(NULL, 0, report, NULL, 0, NULL);
#ifdef DIAG
        CreateThread(NULL, 0, sampler, NULL, 0, NULL); oTerm = (pTerm)hook("NtTerminateThread", hTerm, tramp + 192);
#endif
        }
    return TRUE; }
