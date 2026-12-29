/* maxwm-probe: a maximized window under a window manager, on a monitor without a panel.
 *
 * maxwm-probe caption|own|own1 show|start: a window with a normal frame, or one that draws its own title
 * bar (WM_NCCALCSIZE; own1 starts its client area a pixel below the edge), maximized once shown, or shown maximized. Prints "zoomed Z overhang O client X,Y
 * edges E": O whether the window lies over the monitor's left and right edges by its frame, E how many
 * of the screen's outermost pixels (top, left, right, bottom, 3 deep) are not the client area's colour.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <windows.h>
#include <stdio.h>
#define COLOUR RGB(32,96,32)
static BOOL own, below;
static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (own && msg == WM_NCCALCSIZE && wp)
    {
        NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lp;
        int top = params->rgrc[0].top;
        DefWindowProcA(hwnd, msg, wp, lp);
        params->rgrc[0].top = top + (IsZoomed(hwnd) ? GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) + below : 0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}
static void pump(int ms)
{
    DWORD end = GetTickCount() + ms; MSG msg;
    while ((int)(end - GetTickCount()) > 0) { while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg); Sleep(5); }
}
int main(int argc, char **argv)
{
    WNDCLASSA wc = {0}; RECT rect; POINT client = {0}; HWND hwnd; HDC dc; int i, w, h, edges = 0; BOOL start;
    if (argc < 3) return 1;
    own = !strncmp(argv[1], "own", 3); below = !strcmp(argv[1], "own1"); start = !strcmp(argv[2], "start");
    wc.lpfnWndProc = proc; wc.lpszClassName = "maxwm"; wc.hbrBackground = CreateSolidBrush(COLOUR);
    RegisterClassA(&wc);
    hwnd = CreateWindowA("maxwm", "maxwm", WS_OVERLAPPEDWINDOW, 100, 100, 600, 400, 0, 0, 0, 0);
    ShowWindow(hwnd, start ? SW_SHOWMAXIMIZED : SW_SHOW); pump(1000);
    if (!start) ShowWindow(hwnd, SW_MAXIMIZE);
    pump(2000);
    w = GetSystemMetrics(SM_CXSCREEN); h = GetSystemMetrics(SM_CYSCREEN);
    GetWindowRect(hwnd, &rect); ClientToScreen(hwnd, &client);
    dc = GetDC(0);
    for (i = 0; i < 3; i++)
        edges += (GetPixel(dc, w / 2, i) != COLOUR) + (GetPixel(dc, i, h / 2) != COLOUR) +
                 (GetPixel(dc, w - 1 - i, h / 2) != COLOUR) + (GetPixel(dc, w / 2, h - 1 - i) != COLOUR);
    ReleaseDC(0, dc);
    printf("zoomed %d overhang %d client %ld,%ld edges %d\n", IsZoomed(hwnd), rect.left < 0 && rect.right > w, client.x, client.y, edges);
    return 0;
}
