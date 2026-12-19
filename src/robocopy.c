// Minimal robocopy for Wine/CrossOver bottles, where the built-in robocopy.exe is a stub that copies nothing.
// Supports what installers and updaters commonly use:  robocopy <src> <dst> [/E | /S] [/R:n] [/W:n]
// (logging switches such as /NFL /NDL /NJH /NJS /NP are accepted and ignored).
// Exit codes follow robocopy: 0 nothing to do, 1 files copied, 8 some copies failed, 16 fatal error.
#include <windows.h>
#include <wchar.h>
#include <stdio.h>
static int retries = 5, waits = 1, recurse = 0, empty = 0; static long copied, failed, skipped;
static int same(const WIN32_FIND_DATAW *s, const wchar_t *dst) { WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(dst, GetFileExInfoStandard, &d)) return 0;
    return d.nFileSizeLow == s->nFileSizeLow && d.nFileSizeHigh == s->nFileSizeHigh && CompareFileTime(&d.ftLastWriteTime, &s->ftLastWriteTime) == 0; }
static void walk(const wchar_t *src, const wchar_t *dst) {
    wchar_t pat[1024], a[1024], b[1024]; WIN32_FIND_DATAW f; CreateDirectoryW(dst, NULL);
    _snwprintf(pat, 1024, L"%ls\\*", src); HANDLE h = FindFirstFileW(pat, &f); if (h == INVALID_HANDLE_VALUE) return;
    do { if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        _snwprintf(a, 1024, L"%ls\\%ls", src, f.cFileName); _snwprintf(b, 1024, L"%ls\\%ls", dst, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (recurse) walk(a, b); continue; }
        if (same(&f, b)) { skipped++; continue; }
        int ok = 0; for (int t = 0; t <= retries && !ok; t++) { if (t) Sleep(waits * 1000); SetFileAttributesW(b, FILE_ATTRIBUTE_NORMAL); ok = CopyFileW(a, b, FALSE); }
        if (ok) copied++; else { failed++; fwprintf(stderr, L"robocopy: cannot copy %ls (error %lu)\n", a, GetLastError()); }
    } while (FindNextFileW(h, &f)); FindClose(h); }
// Set ROBOCOPY_LOG to a file name to get one line per run (command line and result).
static int done(int code) { wchar_t lf[512]; int have = GetEnvironmentVariableW(L"ROBOCOPY_LOG", lf, 512) != 0;
#ifdef LOGFILE
    if (!have) { wcscpy(lf, LOGFILE); have = 1; }
#endif
    if (have) { FILE *f = _wfopen(lf, L"a"); if (f) { fwprintf(f, L"%ls -> exit %d (copied %ld, same %ld, failed %ld)\n", GetCommandLineW(), code, copied, skipped, failed); fclose(f); } }
    return code; }
// The command line is split the way robocopy does it: quotes group words and a backslash is always just a backslash,
// so "C:\some folder\" ends at the second quote instead of swallowing the rest of the line.
static int split(wchar_t *cl, wchar_t **out, int max) { int n = 0; wchar_t *p = cl;
    while (*p && n < max) { while (*p == L' ' || *p == L'\t') p++; if (!*p) break; wchar_t *w = p, *o = p; int q = 0;
        for (; *p && (q || (*p != L' ' && *p != L'\t')); p++) { if (*p == L'"') q = !q; else *o++ = *p; }
        if (*p) p++;
        *o = 0; out[n++] = w; }
    return n; }
int wmain(void) { const wchar_t *src = NULL, *dst = NULL; static wchar_t cl[8192]; wchar_t *argv[64]; wcsncpy(cl, GetCommandLineW(), 8191); int argc = split(cl, argv, 64);
    for (int i = 1; i < argc; i++) { const wchar_t *p = argv[i];
        if (p[0] == L'/') { if (!_wcsicmp(p, L"/E")) recurse = empty = 1; else if (!_wcsicmp(p, L"/S")) recurse = 1; else if (!_wcsnicmp(p, L"/R:", 3)) retries = _wtoi(p + 3); else if (!_wcsnicmp(p, L"/W:", 3)) waits = _wtoi(p + 3); }
        else if (!src) src = p; else if (!dst) dst = p; }
    if (!src || !dst) { fwprintf(stderr, L"usage: robocopy <source> <destination> [/E] [/R:n] [/W:n]\n"); return done(16); }
    DWORD at = GetFileAttributesW(src); if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) { fwprintf(stderr, L"robocopy: source folder not found: %ls\n", src); return done(16); }
    wchar_t s[1024], d[1024]; wcsncpy(s, src, 1023); wcsncpy(d, dst, 1023); s[1023] = d[1023] = 0;
    for (size_t n = wcslen(s); n > 3 && (s[n - 1] == L'\\' || s[n - 1] == L'/'); n--) s[n - 1] = 0;
    for (size_t n = wcslen(d); n > 3 && (d[n - 1] == L'\\' || d[n - 1] == L'/'); n--) d[n - 1] = 0;
    walk(s, d); (void)empty;
    return done((failed ? 8 : 0) | (copied ? 1 : 0)); }
