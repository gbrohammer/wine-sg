/* abort-probe.exe : runs each case as a child and prints its exit code and its
 * Application Error event (code, module, first parameter of the dump-less view)
 * cases: ucrt-abort, ucrt-terminate, msvcrt-abort, ucrt-abort-handler (SIGABRT handler returns),
 *        ucrt-abort-nofault (_set_abort_behavior(0, _CALL_REPORTFAULT)) */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
typedef void (__cdecl *VF)(void);
typedef void *(__cdecl *SF)(int, void *);
typedef unsigned int (__cdecl *AB)(unsigned int, unsigned int);
static void __cdecl handler(int s) { printf("handler %d\n", s); fflush(stdout); }
static int child(const char *what)
{
    HMODULE u = LoadLibraryA("ucrtbase.dll"), m = LoadLibraryA("msvcrt.dll");
    if (!strncmp(what, "msvcr1", 6))
    {
        char name[32]; HMODULE r;
        sprintf(name, "%.8s_clr0400.dll", what);
        if (!(r = LoadLibraryA(name))) { sprintf(name, "%.8s.dll", what); r = LoadLibraryA(name); }
        if (!r) return 99;
        if (strstr(what, "handler")) ((SF)GetProcAddress(r, "signal"))(SIGABRT, (void *)handler);
        if (strstr(what, "nofault")) ((AB)GetProcAddress(r, "_set_abort_behavior"))(0, 2);
        ((VF)GetProcAddress(r, "abort"))();
    }
    if (!strcmp(what, "msvcrt-abort")) ((VF)GetProcAddress(m, "abort"))();
    if (!strcmp(what, "ucrt-terminate")) ((VF)GetProcAddress(u, "terminate"))();
    if (!strcmp(what, "ucrt-abort-handler")) ((SF)GetProcAddress(u, "signal"))(SIGABRT, (void *)handler);
    if (!strcmp(what, "ucrt-abort-nofault")) ((AB)GetProcAddress(u, "_set_abort_behavior"))(0, 2);
    ((VF)GetProcAddress(u, "abort"))();
    return 0;
}
static int find_event(DWORD pid, WCHAR s[15][MAX_PATH])
{
    static BYTE buf[0x10000]; WCHAR want[16]; HANDLE log; DWORD read, needed; int found = 0;
    swprintf(want, 16, L"0x%lx", pid);
    if (!(log = OpenEventLogW(NULL, L"Application"))) return 0;
    while (!found && ReadEventLogW(log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ, 0, buf, sizeof(buf), &read, &needed))
        for (BYTE *p = buf; p < buf + read; p += ((EVENTLOGRECORD *)p)->Length)
        {
            EVENTLOGRECORD *rec = (EVENTLOGRECORD *)p; const WCHAR *src = (const WCHAR *)(rec + 1), *t;
            if (wcscmp(src, L"Application Error") || rec->NumStrings != 15) continue;
            t = (const WCHAR *)((BYTE *)rec + rec->StringOffset);
            for (int i = 0; i < 15; i++) { lstrcpynW(s[i], t, MAX_PATH); t += wcslen(t) + 1; }
            if (!wcscmp(s[8], want)) { found = 1; break; }
        }
    CloseEventLog(log);
    return found;
}
static void run(const char *what)
{
    WCHAR self[MAX_PATH], cmd[MAX_PATH + 40], s[15][MAX_PATH]; STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi; DWORD code; int i;
    GetModuleFileNameW(NULL, self, MAX_PATH);
    swprintf(cmd, MAX_PATH + 40, L"\"%ls\" %hs", self, what);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { printf("%s: not started %lu\n", what, GetLastError()); return; }
    WaitForSingleObject(pi.hProcess, 30000); GetExitCodeProcess(pi.hProcess, &code);
    for (i = 0; i < 8 && !find_event(pi.dwProcessId, s); i++) Sleep(250);
    if (i == 8) printf("%s: exit %#lx, no event\n", what, code);
    else printf("%s: exit %#lx, event code %ls module %ls\n", what, code, s[6], s[3]);
}
int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1) return child(argv[1]);
    run("ucrt-abort"); run("ucrt-terminate"); run("msvcrt-abort"); run("ucrt-abort-handler"); run("ucrt-abort-nofault");
    run("msvcr100-abort"); run("msvcr100-abort-handler"); run("msvcr100-abort-nofault");
    run("msvcr120-abort"); run("msvcr120-abort-handler"); run("msvcr120-abort-nofault");
    return 0;
}
