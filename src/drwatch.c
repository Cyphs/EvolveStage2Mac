// drwatch: waits for every new <exe> process and loads <dll> into it (LoadLibrary via a remote thread).
// usage: drwatch.exe [exe-name] [dll-path] [delay-ms]
//   defaults: Evolve.exe, drshim.dll next to drwatch.exe, 3000 ms after the process appears.
// One instance per watched program; log is drwatch.log next to drwatch.exe.
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
static char logp[MAX_PATH];
static void L(const char *fmt, ...) { FILE *f = fopen(logp, "a"); if (!f) return; SYSTEMTIME t; GetLocalTime(&t); va_list a; va_start(a, fmt);
    fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); vfprintf(f, fmt, a); fputc('\n', f); va_end(a); fclose(f); }
static int inject(DWORD pid, const char *dll) { HANDLE ph = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid); if (!ph) return 0;
    void *mem = VirtualAllocEx(ph, NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD ec = 0;
    if (mem && WriteProcessMemory(ph, mem, dll, strlen(dll) + 1, NULL)) {
        HANDLE th = CreateRemoteThread(ph, NULL, 0, (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"), mem, 0, NULL);
        if (th) { WaitForSingleObject(th, 15000); GetExitCodeThread(th, &ec); CloseHandle(th); } }
    CloseHandle(ph); return ec != 0; }
int main(int argc, char **argv) {
    char self[MAX_PATH], dll[MAX_PATH]; GetModuleFileNameA(NULL, self, sizeof self); char *b = strrchr(self, '\\'); if (b) b[1] = 0;
    snprintf(logp, sizeof logp, "%sdrwatch.log", self); snprintf(dll, sizeof dll, "%sdrshim.dll", self);
    const char *exe = argc > 1 ? argv[1] : "Evolve.exe"; if (argc > 2) snprintf(dll, sizeof dll, "%s", argv[2]); int delay = argc > 3 ? atoi(argv[3]) : 3000;
    char mn[64]; snprintf(mn, sizeof mn, "drwatch-single-instance-%s", exe); HANDLE mx = CreateMutexA(NULL, TRUE, mn);   /* one instance per watched program */ if (GetLastError() == ERROR_ALREADY_EXISTS) return 0; (void)mx;
    if (GetFileAttributesA(dll) == INVALID_FILE_ATTRIBUTES) { L("cannot find %s", dll); return 1; }
    L("watching for %s -> %s", exe, dll);
    DWORD done[64]; int nd = 0;
    for (;;) { DWORD live[64]; int nl = 0; HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 pe = { sizeof pe };
        if (sn != INVALID_HANDLE_VALUE) { if (Process32First(sn, &pe)) do { if (!_stricmp(pe.szExeFile, exe) && nl < 64) live[nl++] = pe.th32ProcessID; } while (Process32Next(sn, &pe)); CloseHandle(sn); }
        int k = 0; for (int i = 0; i < nd; i++) { int alive = 0; for (int j = 0; j < nl; j++) if (live[j] == done[i]) alive = 1; if (alive) done[k++] = done[i]; } nd = k; /* forget exited pids: Wine reuses them */
        for (int j = 0; j < nl; j++) { int seen = 0; for (int i = 0; i < nd; i++) if (done[i] == live[j]) seen = 1; if (seen || nd >= 64) continue;
            Sleep(delay); int ok = inject(live[j], dll); L("%s pid=%lu inject=%s", exe, live[j], ok ? "ok" : "FAILED"); done[nd++] = live[j]; }
        Sleep(250); }
}
