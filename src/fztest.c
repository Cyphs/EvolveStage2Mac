/* fztest: the longjmp freeze without the game (patches/0002, and DEVNOTE.md, "The freeze").
 * Follows the description of wine-uljmp-repro.exe in FineWine PR 208.
 *
 * Four threads keep calling NtWriteFile and NtReadFile with an unmapped buffer, so they fault inside
 * ntdll's __TRY. Four workers create, set, wait on and close events. Two threads suspend and resume
 * the workers.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o fztest.exe fztest.c
 * Run:   wine fztest.exe <out.txt> [seconds=40] [bad=1] [ctx=0] [fileinfo=0]
 *   bad=0       good buffers, no faults (control)
 *   ctx=1       also read the suspended thread's context (can hit the MSync deadlock, see mslock.c)
 *   fileinfo=1  workers also query a file
 *
 * The last line is "RESULT ok" or "RESULT FREEZE". No RESULT line means the whole process locked up.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct { union { LONG st; void *p; }; ULONG_PTR info; } IOSB;
typedef LONG (NTAPI *IOFN)(HANDLE,HANDLE,void*,void*,IOSB*,void*,ULONG,LARGE_INTEGER*,ULONG*);
static IOFN wr, rd; static HANDLE file, tmp, w[64]; static int nw = 4, bad = 1, ctx = 0, finfo = 0; static char good[64]; static void *buf;
static volatile LONG64 cnt[64], susp, sfail, badn; static volatile LONG lastw, lastr;
static DWORD WINAPI worker(void *a) { int id = (int)(INT_PTR)a; for (;;) { HANDLE e = CreateEventW(0,1,0,0); SetEvent(e); WaitForSingleObject(e,INFINITE); CloseHandle(e); if (finfo) { BY_HANDLE_FILE_INFORMATION i; GetFileInformationByHandle(file,&i); } InterlockedIncrement64(&cnt[id]); } return 0; }
static DWORD WINAPI suspender(void *a) { (void)a; for (unsigned i = 0;; i++) { HANDLE t = w[i % nw]; CONTEXT c; if (SuspendThread(t) == (DWORD)-1) { InterlockedIncrement64(&sfail); continue; } if (ctx) { c.ContextFlags = CONTEXT_FULL; GetThreadContext(t,&c); } ResumeThread(t); InterlockedIncrement64(&susp); } return 0; }
static DWORD WINAPI faulter(void *a) { (void)a; for (;;) { IOSB io; LARGE_INTEGER o; o.QuadPart = 0; lastw = wr(tmp,0,0,0,&io,buf,64,&o,0); o.QuadPart = 0; lastr = rd(tmp,0,0,0,&io,buf,64,&o,0); InterlockedIncrement64(&badn); } return 0; }
int main(int c, char **v) { FILE *f = fopen(v[1],"w"); int secs = c > 2 ? atoi(v[2]) : 40, stall = 0, i; if (c > 3) bad = atoi(v[3]); if (c > 4) ctx = atoi(v[4]); if (c > 5) finfo = atoi(v[5]); if (nw < 1 || nw > 64) nw = 4;
 HMODULE n = GetModuleHandleA("ntdll.dll"); wr = (IOFN)(void*)GetProcAddress(n,"NtWriteFile"); rd = (IOFN)(void*)GetProcAddress(n,"NtReadFile");
 char p[MAX_PATH], d[MAX_PATH]; GetModuleFileNameA(0,p,MAX_PATH); file = CreateFileA(p,GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0);
 GetTempPathA(MAX_PATH-20,d); lstrcatA(d,"fztest.tmp"); tmp = CreateFileA(d,GENERIC_READ|GENERIC_WRITE,7,0,CREATE_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,0);
 buf = bad ? VirtualAlloc(0,4096,MEM_RESERVE,PAGE_NOACCESS) : good;
 fprintf(f,"start %d s bad=%d ctx=%d fileinfo=%d\n",secs,bad,ctx,finfo); fflush(f);
 for (i = 0; i < nw; i++) w[i] = CreateThread(0,0,worker,(void*)(INT_PTR)i,0,0);
 for (i = 0; i < 2; i++) CreateThread(0,0,suspender,0,0,0); for (i = 0; i < 4; i++) CreateThread(0,0,faulter,0,0,0);
 LONG64 pc[64] = {0}, ps = 0; int fr = 0;
 for (i = 1; i <= secs; i++) { Sleep(1000); int stuck = 0; LONG64 tot = 0; for (int j = 0; j < nw; j++) { tot += cnt[j]; if (cnt[j] == pc[j]) stuck++; pc[j] = cnt[j]; } int ss = susp == ps; ps = susp;
  if (i % 5 == 0 || stuck || ss) { fprintf(f,"%3d s work %lld suspends %lld bad calls %lld stuck workers %d%s\n",i,tot,susp,badn,stuck,ss?" suspender stuck":""); fflush(f); }
  if (stuck || ss) stall++; else { stall = 0; fr = 0; } if (stall == 4) { fr = i - 3; fprintf(f,"FROZEN\n"); fflush(f); } if (stall >= 9) break; }
 fprintf(f,"write returned %08lx, read returned %08lx, failed suspends %lld\n",lastw,lastr,sfail); if (!fr && stall) fprintf(f,"RESULT UNSURE: stuck for the last %d s\n",stall); else if (fr) fprintf(f,"RESULT FREEZE since %d s\n",fr); else fprintf(f,"RESULT ok\n"); fclose(f); TerminateProcess(GetCurrentProcess(),fr?2:0); return 0; }
