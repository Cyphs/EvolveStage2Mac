// Minimal robocopy for Wine/CrossOver bottles, where the built-in robocopy.exe is a stub that copies nothing.
// Supports what installers and updaters commonly use:  robocopy <src> <dst> [/E | /S] [/R:n] [/W:n]
// (logging switches such as /NFL /NDL /NJH /NJS /NP are accepted and ignored). /MIR copies like /E; nothing is ever deleted.
// /IS, /IT and /IM copy every file again, also the ones that look the same.
// Options that would change which files are copied, and file names to pick out, are refused with 16 instead of being ignored,
// so that an update can't end up half done and still count as a success.
// Exit codes follow robocopy: 0 nothing to do, 1 files copied, 8 some copies failed, 16 fatal error.
#include <windows.h>
#include <wchar.h>
#include <stdio.h>
static int retries = 5, waits = 1, recurse = 0, empty = 0, always = 0; static long copied, failed, skipped;
static int same(const WIN32_FIND_DATAW *s, const wchar_t *dst) { WIN32_FILE_ATTRIBUTE_DATA d;
    if (always || !GetFileAttributesExW(dst, GetFileExInfoStandard, &d)) return 0;
    return d.nFileSizeLow == s->nFileSizeLow && d.nFileSizeHigh == s->nFileSizeHigh && CompareFileTime(&d.ftLastWriteTime, &s->ftLastWriteTime) == 0; }
static void bad(const wchar_t *what, const wchar_t *name) { DWORD e = GetLastError(); failed++; fwprintf(stderr, L"robocopy: cannot %ls %ls (error %lu)\n", what, name, e); }
static void walk(const wchar_t *src, const wchar_t *dst) {
    wchar_t pat[1024], a[1024], b[1024]; WIN32_FIND_DATAW f;
    if (!CreateDirectoryW(dst, NULL)) { DWORD e = GetLastError(), at = GetFileAttributesW(dst);   /* fine if the folder is there already, whatever the error was */
        if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) { SetLastError(e); bad(L"make the folder", dst); return; } }
    if (wcslen(src) > 1020) { SetLastError(ERROR_FILENAME_EXCED_RANGE); bad(L"read the folder", src); return; }
    _snwprintf(pat, 1024, L"%ls\\*", src); HANDLE h = FindFirstFileW(pat, &f);
    if (h == INVALID_HANDLE_VALUE) { if (GetLastError() != ERROR_FILE_NOT_FOUND) bad(L"read the folder", src); return; }   /* not found: an empty drive */
    do { if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        size_t n = wcslen(f.cFileName); if (wcslen(src) + n > 1020 || wcslen(dst) + n > 1020) { SetLastError(ERROR_FILENAME_EXCED_RANGE); bad(L"copy", f.cFileName); continue; }
        _snwprintf(a, 1024, L"%ls\\%ls", src, f.cFileName); _snwprintf(b, 1024, L"%ls\\%ls", dst, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (recurse) walk(a, b); continue; }
        if (same(&f, b)) { skipped++; continue; }
        int ok = 0; for (int t = 0; t <= retries && !ok; t++) { if (t) Sleep(waits * 1000); SetFileAttributesW(b, FILE_ATTRIBUTE_NORMAL); ok = CopyFileW(a, b, FALSE); }
        if (ok) copied++; else bad(L"copy", a);
    } while (FindNextFileW(h, &f));
    if (GetLastError() != ERROR_NO_MORE_FILES) bad(L"read all of the folder", src);
    FindClose(h); }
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
/* options that pick, move or leave out files; those ending in : take a value */
static int refused(const wchar_t *p) { static const wchar_t *no[] = { L"/L", L"/XF", L"/XD", L"/XO", L"/XC", L"/XN", L"/XL", L"/MOV", L"/MOVE", L"/A", L"/M", L"/CREATE", L"/LEV:", L"/MAX:", L"/MIN:",
        L"/MAXAGE:", L"/MINAGE:", L"/MAXLAD:", L"/MINLAD:", L"/IA:", L"/XA:", L"/JOB:", L"/IF" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { size_t n = wcslen(no[i]); if (no[i][n - 1] == L':' ? !_wcsnicmp(p, no[i], n) : !_wcsicmp(p, no[i])) return 1; } return 0; }
int wmain(void) { const wchar_t *src = NULL, *dst = NULL; static wchar_t cl[8192]; wchar_t *argv[64]; wcsncpy(cl, GetCommandLineW(), 8191); int argc = split(cl, argv, 64);
    for (int i = 1; i < argc; i++) { const wchar_t *p = argv[i];
        if (p[0] == L'/' && refused(p)) { fwprintf(stderr, L"robocopy: %ls is not supported here, nothing was copied\n", p); return done(16); }
        if (p[0] == L'/') { if (!_wcsicmp(p, L"/E") || !_wcsicmp(p, L"/MIR")) recurse = empty = 1; else if (!_wcsicmp(p, L"/S")) recurse = 1; else if (!_wcsicmp(p, L"/IS") || !_wcsicmp(p, L"/IT") || !_wcsicmp(p, L"/IM")) always = 1; else if (!_wcsnicmp(p, L"/R:", 3)) retries = _wtoi(p + 3); else if (!_wcsnicmp(p, L"/W:", 3)) waits = _wtoi(p + 3); }
        else if (!src) src = p; else if (!dst) dst = p; else if (wcscmp(p, L"*.*") && wcscmp(p, L"*")) { fwprintf(stderr, L"robocopy: picking out files (%ls) is not supported here, nothing was copied\n", p); return done(16); } }
    if (!src || !dst) { fwprintf(stderr, L"usage: robocopy <source> <destination> [/E] [/R:n] [/W:n]\n"); return done(16); }
    DWORD at = GetFileAttributesW(src); if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) { fwprintf(stderr, L"robocopy: source folder not found: %ls\n", src); return done(16); }
    wchar_t s[1024], d[1024]; wcsncpy(s, src, 1023); wcsncpy(d, dst, 1023); s[1023] = d[1023] = 0;
    for (size_t n = wcslen(s); n > 3 && (s[n - 1] == L'\\' || s[n - 1] == L'/'); n--) s[n - 1] = 0;
    for (size_t n = wcslen(d); n > 3 && (d[n - 1] == L'\\' || d[n - 1] == L'/'); n--) d[n - 1] = 0;
    walk(s, d); (void)empty;
    return done((failed ? 8 : 0) | (copied ? 1 : 0)); }
