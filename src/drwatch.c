// drwatch: waits for every new <exe> process and loads <dll> into it (LoadLibrary via a remote thread).
// usage: drwatch.exe [exe-name] [dll-path] [delay-ms] [lifetime-exe]
//   defaults: Evolve.exe, drshim.dll next to drwatch.exe, 3000 ms after the process appears.
//   lifetime-exe: drwatch exits once that program has been seen and then neither it nor the watched program has run
//   for 5 seconds, or if it never shows up within 5 minutes. A running cmd.exe or robocopy.exe counts as still busy:
//   that is the client restarting itself after an update.
// One instance per watched program; log is drwatch.log next to drwatch.exe.
// A DLL that doesn't load is tried again twice. If it still doesn't, or drshim's log says it can't work with this Wine, a
// message says so, because otherwise the game just closes by itself half a minute later. DRWATCH_QUIET=1 turns the message off.
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
static char logp[MAX_PATH];
static void L(const char *fmt, ...) { FILE *f = fopen(logp, "a"); if (!f) return; SYSTEMTIME t; GetLocalTime(&t); va_list a; va_start(a, fmt);
    fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); vfprintf(f, fmt, a); fputc('\n', f); va_end(a); fclose(f); }
/* 1 loaded, 0 not loaded, -1 still loading after 15 s (not tried again, it may still finish) */
static int inject(DWORD pid, const char *dll) { HANDLE ph = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid); if (!ph) return 0;
    void *mem = VirtualAllocEx(ph, NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD ec = 0;
    if (mem && WriteProcessMemory(ph, mem, dll, strlen(dll) + 1, NULL)) {
        HANDLE th = CreateRemoteThread(ph, NULL, 0, (LPTHREAD_START_ROUTINE)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"), mem, 0, NULL);
        if (th) { int late = WaitForSingleObject(th, 15000) == WAIT_TIMEOUT; GetExitCodeThread(th, &ec); CloseHandle(th); if (late) { CloseHandle(ph); return -1; } } }
    CloseHandle(ph); return ec != 0; }
static int alive(DWORD pid) { HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid); if (!h) return 0; int r = WaitForSingleObject(h, 0) == WAIT_TIMEOUT; CloseHandle(h); return r; }
/* does the DLL's own log, next to it, say that it did nothing? */
static int idle(const char *dll) { char p[MAX_PATH], t[4096]; snprintf(p, sizeof p, "%s", dll); char *d = strrchr(p, '.'); if (!d) return 0; snprintf(d, sizeof p - (d - p), ".log");
    FILE *f = fopen(p, "r"); if (!f) return 0; size_t n = fread(t, 1, sizeof t - 1, f); fclose(f); t[n] = 0; return strstr(t, "nothing installed") != NULL; }
static HANDLE shown;
static DWORD WINAPI box(LPVOID x) { MessageBoxA(NULL, x, "EvolveStage2Mac", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND); free(x); return 0; }
/* in a thread of its own, so the watching goes on while it is open */
static void tell(const char *exe, int fits) { if (GetEnvironmentVariableA("DRWATCH_QUIET", NULL, 0)) return; char *t = malloc(700); if (!t) return;
    snprintf(t, 700, "%s\n\n%s\n\nhttps://github.com/Cyphs/EvolveStage2Mac, Troubleshooting: \"The fix didn't load\"",
        fits ? "The Mac fix could not be loaded." : "The Mac fix doesn't work with this version of Wine.",
        !_stricmp(exe, "Evolve.exe") ? "The game will probably close by itself in about half a minute." : "The game may freeze or close by itself.");
    HANDLE h = CreateThread(NULL, 0, box, t, 0, NULL); if (!h) { free(t); return; } if (shown) CloseHandle(shown); shown = h; }
int main(int argc, char **argv) {
    char self[MAX_PATH], dll[MAX_PATH]; GetModuleFileNameA(NULL, self, sizeof self); char *b = strrchr(self, '\\'); if (b) b[1] = 0;
    snprintf(logp, sizeof logp, "%sdrwatch.log", self); snprintf(dll, sizeof dll, "%sdrshim.dll", self);
    const char *exe = argc > 1 ? argv[1] : "Evolve.exe"; if (argc > 2) snprintf(dll, sizeof dll, "%s", argv[2]); int delay = argc > 3 ? atoi(argv[3]) : 3000; const char *life = argc > 4 ? argv[4] : NULL;
    char mn[64]; snprintf(mn, sizeof mn, "drwatch-single-instance-%s", exe); HANDLE mx = CreateMutexA(NULL, TRUE, mn);   /* one instance per watched program */ if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    if (GetFileAttributesA(dll) == INVALID_FILE_ATTRIBUTES) { L("cannot find %s", dll); return 1; }
    L("watching for %s -> %s", exe, dll);
    DWORD done[64]; int nd = 0, life_seen = 0; DWORD t0 = GetTickCount(), gone = 0;
    for (;;) { DWORD live[64]; int nl = 0, life_now = 0, busy = 0; HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 pe; memset(&pe, 0, sizeof pe); pe.dwSize = sizeof pe;
        if (sn != INVALID_HANDLE_VALUE) { if (Process32First(sn, &pe)) do { if (!_stricmp(pe.szExeFile, exe) && nl < 64) live[nl++] = pe.th32ProcessID; if (life && !_stricmp(pe.szExeFile, life)) life_now = 1; if (!_stricmp(pe.szExeFile, "cmd.exe") || !_stricmp(pe.szExeFile, "robocopy.exe")) busy = 1; } while (Process32Next(sn, &pe)); CloseHandle(sn); }
        int k = 0; for (int i = 0; i < nd; i++) { int alive = 0; for (int j = 0; j < nl; j++) if (live[j] == done[i]) alive = 1; if (alive) done[k++] = done[i]; } nd = k; /* forget exited pids: Wine reuses them */
        for (int j = 0; j < nl; j++) { int seen = 0; for (int i = 0; i < nd; i++) if (done[i] == live[j]) seen = 1; if (seen || nd >= 64) continue;
            Sleep(delay); int ok = 0; for (int t = 0; t < 3 && !ok; t++) { if (t) { Sleep(1000); if (!alive(live[j])) break; } ok = inject(live[j], dll); L("%s pid=%lu inject=%s", exe, live[j], ok > 0 ? "ok" : ok ? "SLOW" : "FAILED"); }
            done[nd++] = live[j]; if (ok > 0 && idle(dll)) { L("%s can't work with this Wine, see its log", dll); tell(exe, 0); } else if (!ok && alive(live[j])) tell(exe, 1); }
        if (life && sn != INVALID_HANDLE_VALUE) { DWORD now = GetTickCount(); if (life_now) life_seen = 1;
            if (life_now || nl || busy) gone = 0; else { if (!gone) gone = now ? now : 1;   /* never later than now: the difference below is unsigned */
                if (life_seen ? now - gone > 5000 : now - t0 > 300000) { L("%s is no longer running: stopped watching for %s", life, exe);
                    if (shown) { CloseHandle(mx); WaitForSingleObject(shown, 120000); }   /* time to read the message; a new drwatch can already start */
                    return 0; } } }
        Sleep(250); }
}
