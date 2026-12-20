/* PlayEvolve.exe: does what PlayEvolve.bat does, for launchers that only start .exe files (GameHub).
   Starts the two drwatch watchers from its own folder, starts the Modded Evolve client,
   and stays until the client closes so the launcher sees one running program. */
#include <windows.h>
#include <wchar.h>

static wchar_t here[MAX_PATH];

static HANDLE run(const wchar_t *cmd)
{
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    wchar_t buf[2048];
    lstrcpynW(buf, cmd, 2048);
    if (!CreateProcessW(NULL, buf, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void watch(const wchar_t *exe, const wchar_t *dll, int delay)
{
    wchar_t cmd[2048];
    HANDLE h;
    swprintf(cmd, 2048, L"\"%lsdrwatch.exe\" %ls \"%ls%ls\" %d ModdedEvolveLauncher.exe", here, exe, here, dll, delay);
    h = run(cmd);
    if (h) CloseHandle(h);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR args, int show)
{
    wchar_t client[MAX_PATH], cmd[2048], *p;
    HANDLE h;

    GetModuleFileNameW(NULL, here, MAX_PATH);
    p = wcsrchr(here, L'\\');
    if (p) p[1] = 0;

    if (!ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Programs\\Modded Evolve\\ModdedEvolveLauncher.exe", client, MAX_PATH)
        || GetFileAttributesW(client) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL, L"The Modded Evolve client is not installed here yet.\nRun ModdedEvolveClient-Setup.exe in this container first.",
                    L"PlayEvolve", MB_OK | MB_ICONINFORMATION);
        return 1;
    }

    watch(L"Evolve.exe", L"drshim.dll", 3000);
    watch(L"ModdedEvolveLauncher.exe", L"drgate.dll", 1500);

    swprintf(cmd, 2048, L"\"%ls\" %ls", client, args ? args : L"");
    h = run(cmd);
    if (!h) return 2;
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
    return 0;
}
