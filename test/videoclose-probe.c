/* videoclose-probe PORT: Windows.Media.Playback.MediaPlayer objects whose source is taken away while they
 * play, again and again, at any moment of decoding a picture. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <stdio.h>
#include <stdlib.h>

#define SLOT(obj, n, type) ((type)((*(void ***)(obj))[n]))
typedef HRESULT (WINAPI *get_time_fn)( void *, INT64 * );
typedef HRESULT (WINAPI *put_bool_fn)( void *, BYTE );
typedef HRESULT (WINAPI *put_obj_fn)( void *, void * );
typedef HRESULT (WINAPI *create_uri_fn)( void *, HSTRING, void ** );
DEFINE_GUID(IID_IMediaPlayer_, 0x381a83cb, 0x6fff, 0x499b, 0x8d, 0x64, 0x28, 0x85, 0xdf, 0xc1, 0x24, 0x9e);
DEFINE_GUID(IID_IUriRuntimeClassFactory_, 0x44a9796f, 0x723e, 0x4fdf, 0xa2, 0x18, 0x03, 0x3e, 0x75, 0xb0, 0xc0, 0x84);

static HSTRING hs( const WCHAR *s )
{
    HSTRING h = NULL;
    WindowsCreateString( s, wcslen( s ), &h );
    return h;
}

#define PLAYERS 6

int main( int argc, char **argv )
{
    void *players[PLAYERS] = {0}, *factory, *uri;
    DWORD start, until[PLAYERS] = {0};
    BOOL open[PLAYERS] = {0};
    int i, rounds = 0, shown = 0;
    IInspectable *object;
    WCHAR url[100];
    INT64 time;
    HRESULT hr;

    setvbuf( stdout, NULL, _IONBF, 0 );
    RoInitialize( RO_INIT_MULTITHREADED );
    if (FAILED(hr = RoGetActivationFactory( hs( L"Windows.Foundation.Uri" ), &IID_IUriRuntimeClassFactory_, &factory )))
        return printf( "no uri factory %#lx\n", hr ), 1;
    swprintf( url, ARRAYSIZE(url), L"http://127.0.0.1:%hs/ok/v.m3u8", argv[1] );
    if (FAILED(hr = SLOT( factory, 6, create_uri_fn )( factory, hs( url ), &uri )))
        return printf( "no uri %#lx\n", hr ), 1;
    for (i = 0; i < PLAYERS; i++)
    {
        if (FAILED(hr = RoActivateInstance( hs( L"Windows.Media.Playback.MediaPlayer" ), &object )) ||
            FAILED(hr = IInspectable_QueryInterface( object, &IID_IMediaPlayer_, &players[i] )))
            return printf( "no player %#lx\n", hr ), 1;
        SLOT( players[i], 7, put_bool_fn )( players[i], 1 );     /* put_AutoPlay */
        SLOT( players[i], 16, put_bool_fn )( players[i], 1 );    /* put_IsLoopingEnabled */
    }
    for (start = GetTickCount(); GetTickCount() - start < 15000; Sleep( 1 ))
    {
        for (i = 0; i < PLAYERS; i++)
        {
            if (open[i])
            {
                if (GetTickCount() < until[i]) continue;
                if (SUCCEEDED(SLOT( players[i], 9, get_time_fn )( players[i], &time )) && time) shown++;
            }
            open[i] = !open[i];
            SLOT( players[i], 47, put_obj_fn )( players[i], open[i] ? uri : NULL );   /* SetUriSource */
            until[i] = GetTickCount() + 60 + rand() % 200;
            if (!open[i]) rounds++;
        }
    }
    printf( "done %d %d\n", rounds, shown );
    ExitProcess( 0 );
}
