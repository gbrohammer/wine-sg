/* msixupdate-app: the application in test/msixupdate-gate.sh's packages.
 *
 *   msixupdate-app.exe run LOG       registers for restart ("restarted LOG"), starts helpers without
 *                                    windows (its copy beside LOG, outside the package): one plainly
 *                                    ("helper-plain"), one with the desktop app policy that keeps it
 *                                    and its children in the package ("helper-tree", which starts
 *                                    "helper-grandchild"), one with the policy for itself alone
 *                                    ("helper-override", which starts "helper-override-child"); keeps a hidden top-level window and logs
 *                                    the end-session messages it gets
 *   msixupdate-app.exe restarted LOG the same, started again by the update
 *   msixupdate-app.exe helper-* LOG  a helper: logs its package and waits
 *
 * Each line it appends to LOG names the process (its package full name, or "(none)") and what
 * happened.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <windows.h>
#include <appmodel.h>
#include <stdio.h>
#include <winternl.h>

static const char *log_path;
static char package[256];

/* one write per line, appended (FILE_APPEND_DATA), so lines from several processes never mix */
static void log_line( const char *fmt, ... )
{
    char line[512], text[800];
    va_list args;
    HANDLE f;
    DWORD written;
    int i, len;

    va_start( args, fmt );
    vsnprintf( line, sizeof(line), fmt, args );
    va_end( args );
    len = snprintf( text, sizeof(text), "%s %s\n", package, line );
    for (i = 0; i < 50; i++)
    {
        f = CreateFileA( log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
        if (f != INVALID_HANDLE_VALUE)
        {
            WriteFile( f, text, len, &written, NULL );
            CloseHandle( f );
            return;
        }
        Sleep( 20 );
    }
}

static LRESULT CALLBACK wndproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_QUERYENDSESSION:
        log_line( "WM_QUERYENDSESSION wparam=%Iu lparam=%#Ix", wparam, lparam );
        return TRUE;
    case WM_ENDSESSION:
        log_line( "WM_ENDSESSION wparam=%Iu lparam=%#Ix", wparam, lparam );
        if (wparam) PostQuitMessage( 0 );
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wparam, lparam );
}

/* start the helper copy beside LOG as "helper-<what>", optionally with a desktop app policy */
static void start_helper( const char *what, DWORD policy )
{
    char self[MAX_PATH], helper[MAX_PATH], cmdline[3 * MAX_PATH], *p;
    STARTUPINFOEXA si = { { sizeof(si) } };
    PROCESS_INFORMATION pi;
    SIZE_T size = 0;
    DWORD flags = CREATE_NO_WINDOW;

    GetModuleFileNameA( NULL, self, sizeof(self) );
    lstrcpynA( helper, log_path, sizeof(helper) - 32 );
    if ((p = strrchr( helper, '\\' ))) p[1] = 0; else helper[0] = 0;
    strcat( helper, "msixupdate-helper.exe" );
    if (strcmp( self, helper )) CopyFileA( self, helper, FALSE );
    snprintf( cmdline, sizeof(cmdline), "\"%s\" helper-%s %s", helper, what, log_path );
    if (policy)
    {
        InitializeProcThreadAttributeList( NULL, 1, 0, &size );
        si.lpAttributeList = HeapAlloc( GetProcessHeap(), 0, size );
        InitializeProcThreadAttributeList( si.lpAttributeList, 1, 0, &size );
        UpdateProcThreadAttribute( si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY,
                                   &policy, sizeof(policy), NULL, NULL );
        flags |= EXTENDED_STARTUPINFO_PRESENT;
    }
    if (CreateProcessA( NULL, cmdline, NULL, NULL, FALSE, flags, NULL, NULL, &si.StartupInfo, &pi ))
    {
        CloseHandle( pi.hThread );
        CloseHandle( pi.hProcess );
    }
    if (si.lpAttributeList) DeleteProcThreadAttributeList( si.lpAttributeList );
}

int main( int argc, char **argv )
{
    WNDCLASSA cls = { 0 };
    WCHAR name[256];
    UINT32 len = ARRAYSIZE(name);
    WCHAR restart[MAX_PATH + 16];
    MSG msg;

    if (argc != 3) return 2;
    log_path = argv[2];
    if (GetCurrentPackageFullName( &len, name )) lstrcpyW( name, L"(none)" );
    WideCharToMultiByte( CP_ACP, 0, name, -1, package, sizeof(package), NULL, NULL );

    if (!strncmp( argv[1], "helper-", 7 ))
    {
        HANDLE file;
        char cwd[MAX_PATH];
        GetCurrentDirectoryA( sizeof(cwd), cwd );
        log_line( "%s pid=%lu cwd=%s", argv[1], GetCurrentProcessId(), cwd );
        /* the helper started to stay in the package starts one of its own, without a policy */
        if (!strcmp( argv[1], "helper-tree" )) start_helper( "grandchild", 0 );
        if (!strcmp( argv[1], "helper-override" )) start_helper( "override-child", 0 );
        /* a file in the current directory (the package's folder), opened as any program may */
        file = CreateFileA( "AppxManifest.xml", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL );
        Sleep( 25000 );
        if (file != INVALID_HANDLE_VALUE)
        {
            char path[MAX_PATH] = "";
            DWORD n = GetFinalPathNameByHandleA( file, path, sizeof(path), 0 );
            log_line( "%s later file-handle=%s (%lu)", argv[1], n ? path : "?", n ? 0 : GetLastError() );
        }
        /* after the update: where the current directory's handle (RTL_USER_PROCESS_PARAMETERS
         * CurrentDirectory.Handle, x64) is now */
        {
            HANDLE dir = *(HANDLE *)((char *)NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters + 0x48);
            char path[MAX_PATH] = "";
            DWORD n = GetFinalPathNameByHandleA( dir, path, sizeof(path), 0 );
            log_line( "%s later cwd-handle=%s (%lu)", argv[1], n ? path : "?", n ? 0 : GetLastError() );
        }
        Sleep( 95000 );
        return 0;
    }
    if (strcmp( argv[1], "run" ) && strcmp( argv[1], "restarted" )) return 2;

    start_helper( "plain", 0 );
    /* PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE, as WebView2 starts its browser */
    start_helper( "tree", PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE );
    /* BREAKAWAY_OVERRIDE: the child alone */
    start_helper( "override", PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE );
    swprintf( restart, ARRAYSIZE(restart), L"restarted %hs", log_path );
    log_line( "%s restart=%#lx", argv[1], (unsigned long)RegisterApplicationRestart( restart, 0 ) );
    {
        char cwd[MAX_PATH];
        GetCurrentDirectoryA( sizeof(cwd), cwd );
        log_line( "%s cwd=%s", argv[1], cwd );
    }

    cls.lpfnWndProc = wndproc;
    cls.hInstance = GetModuleHandleA( NULL );
    cls.lpszClassName = "msixupdate-app";
    RegisterClassA( &cls );
    CreateWindowA( "msixupdate-app", "msixupdate-app", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, cls.hInstance, NULL );
    while (GetMessageA( &msg, NULL, 0, 0 ) > 0)
    {
        TranslateMessage( &msg );
        DispatchMessageA( &msg );
    }
    log_line( "exit" );
    return 0;
}
