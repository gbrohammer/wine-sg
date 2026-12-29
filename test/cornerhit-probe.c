/* cornerhit-probe: which windows get WM_NCHITTEST while others are created, shown and moved with their top
 * left corner over them. The big window reaches past the screen's corner, as a maximized one does. */
#include <windows.h>
#include <stdio.h>

static int hits;

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_NCHITTEST) hits++;
    return DefWindowProcW( hwnd, msg, wp, lp );
}

static void check( const char *what, HWND hwnd )
{
    printf( "%s: created %d hits %d\n", what, hwnd != 0, hits );
    hits = 0;
}

int main(void)
{
    WNDCLASSW cls = { .lpfnWndProc = proc, .lpszClassName = L"cornerhit", .hInstance = GetModuleHandleW( NULL ) };
    HWND big, child, popup;

    RegisterClassW( &cls );
    big = CreateWindowExW( 0, cls.lpszClassName, L"big", WS_POPUP | WS_VISIBLE, -8, -8, 600, 400, 0, 0, cls.hInstance, NULL );
    check( "window", big );
    child = CreateWindowExW( 0, cls.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50, big, 0, cls.hInstance, NULL );
    check( "child", child );
    SetWindowPos( child, 0, 20, 20, 60, 60, SWP_NOZORDER );
    check( "child moved", child );
    child = CreateWindowExW( WS_EX_LAYERED | WS_EX_TRANSPARENT, cls.lpszClassName, L"", WS_CHILD, 0, 0, 50, 50, big, 0, cls.hInstance, NULL );
    SetLayeredWindowAttributes( child, 0, 255, LWA_ALPHA );
    ShowWindow( child, SW_SHOWNA );
    check( "layered child", child );
    popup = CreateWindowExW( WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP, 100, 100, 50, 50, 0, 0, cls.hInstance, NULL );
    ShowWindow( popup, SW_SHOWNA );
    check( "popup", popup );
    SetWindowPos( popup, HWND_TOPMOST, 150, 150, 60, 60, SWP_NOACTIVATE );
    check( "popup moved", popup );
    popup = CreateWindowExW( WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 200, 100, 50, 50, big, 0, cls.hInstance, NULL );
    check( "owned popup", popup );
    return 0;
}
