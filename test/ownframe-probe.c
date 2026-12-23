/* What shows at the edges of a window that draws its own title bar (WM_NCCALCSIZE gives it the top, the
 * sizing edges stay): one row of pixels across the left edge, one across the bottom, active and not,
 * light and dark (DWMWA_USE_IMMERSIVE_DARK_MODE). Client magenta, backdrop window green. */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCCALCSIZE && w) { NCCALCSIZE_PARAMS *p = (void *)l; int top = p->rgrc[0].top; LRESULT r = DefWindowProcW(h, m, w, l); p->rgrc[0].top = top; return r; }
    if (m == WM_ERASEBKGND) { RECT r; GetClientRect(h, &r); HBRUSH b = CreateSolidBrush(RGB(255,0,255)); FillRect((HDC)w, &r, b); DeleteObject(b); return 1; }
    return DefWindowProcW(h, m, w, l);
}
static void pump(int ms) { MSG m; DWORD e = GetTickCount() + ms; while ((int)(e - GetTickCount()) > 0) { while (PeekMessageW(&m,0,0,0,PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } }
int main(void)
{
    WNDCLASSW c = {0}; HWND back, h; RECT w, cl, e; POINT o = {0,0}; HDC dc; int dark, act, i, k;
    setvbuf(stdout, NULL, _IONBF, 0); SetProcessDpiAwarenessContext((HANDLE)-4);
    c.lpfnWndProc = proc; c.lpszClassName = L"ownframe"; c.hCursor = LoadCursor(0, IDC_ARROW); RegisterClassW(&c);
    c.lpfnWndProc = DefWindowProcW; c.lpszClassName = L"backg"; c.hbrBackground = CreateSolidBrush(RGB(0,255,0)); RegisterClassW(&c);
    back = CreateWindowExW(WS_EX_TOPMOST, L"backg", L"", WS_POPUP | WS_VISIBLE, 100, 100, 600, 500, 0, 0, 0, 0); pump(300);
    h = CreateWindowExW(WS_EX_TOPMOST, L"ownframe", L"own", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 300, 200, 0, 0, 0, 0);
    SetWindowPos(h, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    for (i = 0; i < 2; i++)
    {
    if (i) { puts("fixed size"); SetWindowLongW(h, GWL_STYLE, WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
        SetWindowPos(h, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }
    for (dark = 0; dark < 2; dark++) for (act = 1; act >= 0; act--)
    {
        BOOL d = dark; DwmSetWindowAttribute(h, 20, &d, sizeof(d));
        SetForegroundWindow(act ? h : back); if (!act) SetWindowPos(h, HWND_TOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); pump(700);
        GetWindowRect(h, &w); GetClientRect(h, &cl); o.x = o.y = 0; ClientToScreen(h, &o); DwmGetWindowAttribute(h, 9, &e, sizeof(e));
        printf("dark %d active %d (is %d): insets left %ld top %ld right %ld bottom %ld, visible frame %ld %ld %ld %ld\n", dark, act, GetForegroundWindow() == h,
            o.x - w.left, o.y - w.top, w.right - o.x - cl.right, w.bottom - o.y - cl.bottom, e.left - w.left, e.top - w.top, w.right - e.right, w.bottom - e.bottom);
        dc = GetDC(0); printf("  left  "); for (k = -2; k < 12; k++) printf(" %06lx", GetPixel(dc, w.left + k, w.top + 100));
        printf("\n  right "); for (k = -12; k < 2; k++) printf(" %06lx", GetPixel(dc, w.right + k, w.top + 100));
        printf("\n  bottom"); for (k = -12; k < 2; k++) printf(" %06lx", GetPixel(dc, w.left + 150, w.bottom + k));
        printf("\n  top   "); for (k = -2; k < 4; k++) printf(" %06lx", GetPixel(dc, w.left + 150, w.top + k)); printf("\n"); ReleaseDC(0, dc);
    }
    }
    return 0;
}
