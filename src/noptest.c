/* noptest: does Rosetta run the register form of the long NOP (0F 1F C0..FF)?
 *   x86_64-w64-mingw32-gcc -O2 -s -o noptest.exe src/noptest.c
 *   noptest.exe                without the shim: 60 of 60 calls fail
 *   noptest.exe drshim.dll     with it: 0 fail, and a real illegal instruction is still reported (since v17) */
#include <windows.h>
#include <stdio.h>
#include <string.h>
static ULONG_PTR to; static volatile DWORD got;
static LONG CALLBACK veh(EXCEPTION_POINTERS *e) { if (!to) return EXCEPTION_CONTINUE_SEARCH; got = e->ExceptionRecord->ExceptionCode; e->ContextRecord->Rip = to; to = 0; return EXCEPTION_CONTINUE_EXECUTION; }
int main(int argc, char **argv) {
    if (argc > 1) { if (!LoadLibraryA(argv[1])) { puts("cannot load the DLL"); return 1; } Sleep(2500); }
    AddVectoredExceptionHandler(1, veh); int bad = 0, k = 0; DWORD o; unsigned char *m = VirtualAlloc(NULL, 0x40000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!m) return 1;
    /* mov rax, rcx; [66 or 49] nop reg; ret */
    for (int pre = 0; pre < 3; pre++) for (int r = 0; r < 64; r += 7, k++) { unsigned char *w = m + 4096 * k; w[64] = 0xC3; *w++ = 0x48; *w++ = 0x89; *w++ = 0xC8; if (pre) *w++ = pre == 1 ? 0x66 : 0x49; *w++ = 0x0F; *w++ = 0x1F; *w++ = 0xC0 | r; *w = 0xC3; }
    unsigned char *u = m + 4096 * k; memcpy(u, "\x0F\x0B\xC3", 3); u[64] = 0xC3; VirtualProtect(m, 0x40000, PAGE_EXECUTE_READ, &o);
    for (int i = 0; i < k; i++) for (int t = 0; t < 2; t++) { got = 0; to = (ULONG_PTR)m + 4096 * i + 64; ULONG_PTR v = 0x1234567800ull + i, x = ((ULONG_PTR (*)(ULONG_PTR))(m + 4096 * i))(v); if (got || x != v) bad++; }
    got = 0; to = (ULONG_PTR)u + 64; ((void (*)(void))u)();
    printf("%d calls, %d failed; real illegal instruction: %s\n", k * 2, bad, got == 0xC000001D ? "reported" : "NOT reported"); return bad != 0; }
