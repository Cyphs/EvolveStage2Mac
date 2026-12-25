/* writetest: does WriteProcessMemory make a page unreadable for a moment?
 * One thread writes to a variable in this program's own data with WriteProcessMemory, three others read the same page.
 * On Windows no read should fail (not tested). On the Wine builds tried on macOS, thousands do.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o writetest.exe writetest.c
 * Run:   writetest.exe               without the shim
 *        writetest.exe drshim.dll    with it: 0 failed reads (since v16)
 */
#include <windows.h>
#include <stdio.h>
__attribute__((aligned(4096))) static volatile int page[1024] = {1};
static volatile LONG stop, failed, closed; static volatile LONG64 writes, reads;
static LONG CALLBACK on_fault(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    ULONG_PTR a = e->ExceptionRecord->ExceptionInformation[1]; if ((a & ~(ULONG_PTR)4095) != (ULONG_PTR)page) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION m; if (VirtualQuery((void*)a, &m, sizeof m) && m.Protect == PAGE_NOACCESS) InterlockedIncrement(&closed);
    InterlockedIncrement(&failed); return EXCEPTION_CONTINUE_EXECUTION; }
static DWORD WINAPI reader(void *x) { int s = 0; (void)x; while (!stop) { for (int i = 0; i < 2000; i++) s += page[7]; InterlockedAdd64(&reads, 2000); } return s; }
static DWORD WINAPI writer(void *x) { int v = 0; SIZE_T n; (void)x; while (!stop) { v++; WriteProcessMemory(GetCurrentProcess(), (void*)&page[42], &v, sizeof v, &n); InterlockedIncrement64(&writes); } return 0; }
int main(int argc, char **argv) {
    if (argc > 1) printf("shim %s\n", LoadLibraryA(argv[1]) ? "loaded" : "NOT loaded");
    AddVectoredExceptionHandler(1, on_fault);
    HANDLE h[4]; for (int i = 0; i < 4; i++) h[i] = CreateThread(NULL, 0, i ? reader : writer, NULL, 0, NULL);
    Sleep(4000); stop = 1; WaitForMultipleObjects(4, h, TRUE, 5000);
    printf("%lld writes, %lld million reads, %ld failed (page reported as no access in %ld of them)\n", (long long)writes, (long long)(reads / 1000000), failed, closed);
    return failed != 0; }
