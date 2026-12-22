/* Shows a window without activating it (HOW 0 SW_SHOWNOACTIVATE, 1 SW_SHOWNA, 2 SWP_NOACTIVATE), or to be
 * activated (3 SW_SHOW), and keeps it for a while. */
#include <windows.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    int how = argc > 1 ? atoi(argv[1]) : 0;
    DWORD end = GetTickCount() + 8000;
    WNDCLASSA c = {0};
    char title[16] = "noactivate0";
    HWND win;
    MSG msg;

    title[10] += how;
    c.lpfnWndProc = DefWindowProcA;
    c.lpszClassName = "noactivate";
    RegisterClassA(&c);
    win = CreateWindowExA(WS_EX_TOPMOST, "noactivate", title, WS_POPUP | WS_CAPTION, 100, 100, 200, 100, 0, 0, 0, 0);
    if (how == 2) SetWindowPos(win, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else ShowWindow(win, how == 0 ? SW_SHOWNOACTIVATE : how == 1 ? SW_SHOWNA : SW_SHOW);
    while (GetTickCount() < end)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(20);
    }
    return 0;
}
