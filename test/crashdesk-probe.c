/* Make the process that owns the desktop window crash (an access violation on a thread of its
 * own, as when a thread of the shell faults), then watch whether the desktop and another
 * program's window still answer messages.
 *   crashdesk-probe.exe crash [- EXE]  crash the desktop's owner (or EXE), print its pid
 *   crashdesk-probe.exe check CLASS  print whether the desktop and a window of CLASS answer
 * test/crashdesk-gate.sh */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

/* the desktop window reports the system process (4), as on Windows: the shell is explorer.exe */
static DWORD process_pid(const WCHAR *exe)
{
    PROCESSENTRY32W entry = { sizeof(entry) };
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD pid = 0;

    if (Process32FirstW(snap, &entry))
        do if (!lstrcmpiW(entry.szExeFile, exe)) pid = entry.th32ProcessID;
        while (!pid && Process32NextW(snap, &entry));
    CloseHandle(snap);
    return pid;
}

static const char *answers(HWND hwnd)
{
    DWORD_PTR res;
    if (!hwnd) return "no-window";
    return SendMessageTimeoutW(hwnd, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 2000, &res) ? "answers" : "hung";
}

int main(int argc, char **argv)
{
    HWND desktop = GetDesktopWindow();
    DWORD pid = 0;

    WCHAR exe[MAX_PATH] = L"explorer.exe";

    if (argc > 3 && !strcmp(argv[1], "crash")) MultiByteToWideChar(CP_ACP, 0, argv[3], -1, exe, MAX_PATH);
    pid = process_pid(exe);
    if (argc > 1 && !strcmp(argv[1], "crash"))
    {
        HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                     PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
        HANDLE thread;

        printf("desktop_pid=%lu\n", pid);
        if (!process) { printf("open=%lu\n", GetLastError()); return 1; }
        /* a thread that starts at an address nothing is mapped at faults at once */
        thread = CreateRemoteThread(process, NULL, 0, (LPTHREAD_START_ROUTINE)(ULONG_PTR)0x10, NULL, 0, NULL);
        printf("thread=%d\n", thread != NULL);
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "check"))
    {
        printf("desktop_pid=%lu desktop=%s window=%s\n", pid, answers(desktop),
               answers(FindWindowA(argv[2], NULL)));
        return 0;
    }
    return 2;
}
