/* What TrackMouseEvent asks the tracked window, and which hit-test code it
 * tracks from.  Windows takes the window and hit-test code the system
 * recorded while it last processed a mouse message; it sends no message of
 * its own, so a window procedure that calls TrackMouseEvent is never entered
 * again from inside the call.
 *
 * Prints one "Name=value" line per check; the gate compares them.
 */
#include <windows.h>
#include <stdio.h>

static int in_tme, nested_hittest, nested_any, hittest_code = HTCLIENT;
static int moves, tracked_in_move, leaves, ncleaves;

static void track( HWND hwnd, DWORD flags )
{
    TRACKMOUSEEVENT tme = { sizeof(tme), flags, hwnd, 0 };
    in_tme = 1;
    TrackMouseEvent( &tme );
    in_tme = 0;
}

static DWORD query( HWND *track_hwnd )
{
    TRACKMOUSEEVENT tme = { sizeof(tme), TME_QUERY, 0, 0 };
    TrackMouseEvent( &tme );
    if (track_hwnd) *track_hwnd = tme.hwndTrack;
    return tme.dwFlags;
}

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (in_tme)
    {
        nested_any++;
        if (msg == WM_NCHITTEST) nested_hittest++;
    }
    switch (msg)
    {
    case WM_NCHITTEST:
        return hittest_code;
    case WM_MOUSEMOVE:
        moves++;
        if (moves == 1)
        {
            track( hwnd, TME_LEAVE );
            tracked_in_move = !!(query( NULL ) & TME_LEAVE);
        }
        return 0;
    case WM_MOUSELEAVE:
        leaves++;
        return 0;
    case WM_NCMOUSELEAVE:
        ncleaves++;
        return 0;
    }
    return DefWindowProcW( hwnd, msg, wp, lp );
}

static void pump( DWORD ms )
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW( &msg, 0, 0, 0, PM_REMOVE ))
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
        MsgWaitForMultipleObjects( 0, NULL, FALSE, 10, QS_ALLINPUT );
    }
}

int main( void )
{
    WNDCLASSW wc = { 0 };
    HWND hwnd, track_hwnd;
    DWORD flags;

    SetProcessDPIAware();
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW( NULL );
    wc.hCursor = LoadCursorW( NULL, (const WCHAR *)IDC_ARROW );
    wc.lpszClassName = L"TrackMouseProbe";
    RegisterClassW( &wc );
    hwnd = CreateWindowExW( WS_EX_TOPMOST, wc.lpszClassName, L"probe", WS_POPUP | WS_VISIBLE,
                            100, 100, 300, 300, NULL, NULL, wc.hInstance, NULL );
    SetForegroundWindow( hwnd );
    pump( 300 );

    /* 1. called from the window procedure while it handles WM_MOUSEMOVE */
    SetCursorPos( 250, 250 );
    pump( 500 );
    printf( "Moves=%d\n", moves > 0 );
    printf( "InMoveNestedHitTest=%d\n", nested_hittest );
    printf( "InMoveTracked=%d\n", tracked_in_move );
    printf( "InMoveLeaves=%d\n", leaves );

    /* 2. called outside any message, cursor still over the client area */
    nested_hittest = nested_any = 0;
    track( hwnd, TME_LEAVE );
    flags = query( &track_hwnd );
    printf( "DirectNestedHitTest=%d\n", nested_hittest );
    printf( "DirectNestedAny=%d\n", nested_any );
    printf( "DirectTracked=%d\n", (flags & TME_LEAVE) && track_hwnd == hwnd );

    /* 3. the window now answers HTCAPTION, but no mouse message has been
     * processed since: the recorded code is still HTCLIENT */
    hittest_code = HTCAPTION;
    leaves = ncleaves = 0;
    track( hwnd, TME_LEAVE );
    flags = query( &track_hwnd );
    printf( "StaleTracked=%d\n", (flags & TME_LEAVE) && track_hwnd == hwnd );
    pump( 200 );
    printf( "StaleLeaves=%d\n", leaves );

    /* 4. a mouse message processed over the caption: client tracking ends at
     * once, non-client tracking stays */
    track( hwnd, TME_CANCEL | TME_LEAVE );
    pump( 100 );
    SetCursorPos( 251, 251 );
    pump( 300 );
    leaves = ncleaves = 0;
    nested_hittest = 0;
    track( hwnd, TME_LEAVE );
    pump( 200 );
    printf( "CaptionClientLeaves=%d\n", leaves );
    track( hwnd, TME_LEAVE | TME_NONCLIENT );
    flags = query( &track_hwnd );
    printf( "CaptionNonClientTracked=%d\n", (flags & (TME_LEAVE | TME_NONCLIENT)) == (TME_LEAVE | TME_NONCLIENT) && track_hwnd == hwnd );
    printf( "CaptionNestedHitTest=%d\n", nested_hittest );
    pump( 200 );
    printf( "CaptionNcLeaves=%d\n", ncleaves );

    DestroyWindow( hwnd );
    printf( "Done=1\n" );
    return 0;
}
