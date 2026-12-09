/* werfault-probe: Windows Error Reporting's fault reports.
 *
 * werfault-probe.exe          runs each case below as a child, then prints
 *                             what the Application log and the dump folder
 *                             got for it, one "case.key=value" per line
 * werfault-probe.exe av       writes to address 8 in fault_here()
 * werfault-probe.exe nogp     the same, with SEM_NOGPFAULTERRORBOX
 * werfault-probe.exe ff       RaiseFailFastException(NULL, NULL, 0)
 * werfault-probe.exe ffrec    a fail-fast with code 0x80004002 at fault_here
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

__declspec(noinline) void fault_here(void)
{
    volatile int *p = (int *)8;
    *p = 1;
}

static int child(const char *what)
{
    if (!strcmp(what, "nogp")) SetErrorMode(SEM_NOGPFAULTERRORBOX);
    if (!strcmp(what, "ff")) RaiseFailFastException(NULL, NULL, 0);
    if (!strcmp(what, "ffrec"))
    {
        EXCEPTION_RECORD r = {0};
        r.ExceptionCode = 0x80004002;
        r.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
        r.ExceptionAddress = (void *)fault_here;
        RaiseFailFastException(&r, NULL, 0);
    }
    fault_here();
    return 0;
}

/* the Application Error event for a pid: its strings, or none */
static int find_event(DWORD pid, WCHAR strings[15][MAX_PATH])
{
    static BYTE buf[0x10000];
    WCHAR pidstr[16];
    HANDLE log;
    DWORD read, needed;
    int found = 0;

    lstrcpyW(pidstr, L"0x");
    _ultow(pid, pidstr + 2, 16);
    if (!(log = OpenEventLogW(NULL, L"Application"))) return 0;
    while (!found && ReadEventLogW(log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ, 0,
                                   buf, sizeof(buf), &read, &needed))
    {
        BYTE *p = buf;
        while (p < buf + read)
        {
            EVENTLOGRECORD *rec = (EVENTLOGRECORD *)p;
            const WCHAR *source = (const WCHAR *)(rec + 1), *s;
            int i;

            if (!wcscmp(source, L"Application Error") && rec->EventID == 1000 && rec->NumStrings == 15)
            {
                s = (const WCHAR *)((BYTE *)rec + rec->StringOffset);
                for (i = 0; i < 15; i++)
                {
                    lstrcpynW(strings[i], s, MAX_PATH);
                    s += wcslen(s) + 1;
                }
                if (!wcscmp(strings[8], pidstr) && rec->EventType == EVENTLOG_ERROR_TYPE)
                {
                    found = 1;
                    break;
                }
            }
            p += rec->Length;
        }
    }
    CloseEventLog(log);
    return found;
}

static void run_case(const char *what)
{
    WCHAR self[MAX_PATH], cmd[MAX_PATH + 16], strings[15][MAX_PATH], dump[MAX_PATH];
    char exe_rva[32];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    DWORD code = 0, rva = (DWORD)((ULONG_PTR)fault_here - (ULONG_PTR)GetModuleHandleW(NULL));
    ULONGLONG off;
    int i;

    GetModuleFileNameW(NULL, self, MAX_PATH);
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, self);
    lstrcatW(cmd, L"\" ");
    MultiByteToWideChar(CP_ACP, 0, what, -1, cmd + wcslen(cmd), 16);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
    {
        printf("%s.started=0\n", what);
        return;
    }
    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &code);
    printf("%s.exit=0x%08lx\n", what, code);

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\CrashDumps\\werfault-probe.exe.", dump, MAX_PATH);
    _ultow(pi.dwProcessId, dump + wcslen(dump), 10);
    lstrcatW(dump, L".dmp");
    /* Windows writes the dump and the event a moment after the process ends */
    for (i = 0; i < 8 && GetFileAttributesW(dump) == INVALID_FILE_ATTRIBUTES; i++) Sleep(250);
    printf("%s.dump=%d\n", what, GetFileAttributesW(dump) != INVALID_FILE_ATTRIBUTES);

    for (i = 0; i < 8 && !find_event(pi.dwProcessId, strings); i++) Sleep(250);
    if (i == 8)
    {
        printf("%s.event=0\n", what);
        return;
    }
    printf("%s.event=1\n", what);
    printf("%s.app=%ls\n", what, strings[0]);
    printf("%s.module=%ls\n", what, strings[3]);
    printf("%s.code=%ls\n", what, strings[6]);
    off = _wcstoui64(strings[7], NULL, 16);
    snprintf(exe_rva, sizeof(exe_rva), "%s", off >= rva && off < rva + 0x40 ? "in" : "out");
    printf("%s.offset_in_fault_here=%s\n", what, exe_rva);
    printf("%s.offset_digits=%u\n", what, (unsigned)wcslen(strings[7]));
    printf("%s.path_is_self=%d\n", what, !lstrcmpiW(strings[10], self) && !lstrcmpiW(strings[11], self));
    printf("%s.report_id_len=%u\n", what, (unsigned)wcslen(strings[12]));
    printf("%s.start_hex=%d\n", what, !wcsncmp(strings[9], L"0x", 2));
    for (i = 0; i < 15; i++) if (i == 13 || i == 14) printf("%s.s%d=%ls\n", what, i, strings[i]);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

int main(int argc, char **argv)
{
    if (argc > 1) return child(argv[1]);
    run_case("av");
    run_case("nogp");
    run_case("ff");
    run_case("ffrec");
    return 0;
}
