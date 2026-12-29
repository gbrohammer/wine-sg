/* Overlapped receives that other threads complete while the thread that asked is still returning from
 * the request: on loopback socket pairs, with the sender always racing the receiver. */
#include <winsock2.h>
#include <mswsock.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define PAIRS 8
static volatile LONG done, failed;
static volatile BOOL stop;
struct pair { SOCKET in, out; HANDLE ready; };

static DWORD WINAPI sender( void *arg )
{
    struct pair *p = arg;
    while (!stop) { if (WaitForSingleObject( p->ready, 100 )) continue; if (send( p->out, "x", 1, 0 ) != 1) failed++; }
    return 0;
}

static DWORD WINAPI receiver( void *arg )
{
    struct pair *p = arg;
    OVERLAPPED ov;
    HANDLE event = CreateEventW( NULL, TRUE, FALSE, NULL );
    while (!stop)
    {
        char c = 0; DWORD n = 0, flags = 0; WSABUF buf = {1, &c};
        memset( &ov, 0, sizeof(ov) ); ov.hEvent = event; ResetEvent( event );
        SetEvent( p->ready );
        if (WSARecv( p->in, &buf, 1, &n, &flags, &ov, NULL ) && WSAGetLastError() != WSA_IO_PENDING) { failed++; continue; }
        if (!WSAGetOverlappedResult( p->in, &ov, &n, TRUE, &flags ) || n != 1 || c != 'x') failed++;
        InterlockedIncrement( &done );
    }
    return 0;
}

int main( int argc, char **argv )
{
    static struct pair pairs[PAIRS];
    HANDLE threads[PAIRS * 2];
    WSADATA wsa;
    int i;

    WSAStartup( 0x202, &wsa );
    for (i = 0; i < PAIRS; i++)
    {
        struct sockaddr_in a = {AF_INET}; int len = sizeof(a), one = 1; SOCKET l = socket( AF_INET, SOCK_STREAM, 0 );
        a.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
        bind( l, (void *)&a, sizeof(a) ); listen( l, 1 ); getsockname( l, (void *)&a, &len );
        pairs[i].out = socket( AF_INET, SOCK_STREAM, 0 );
        if (connect( pairs[i].out, (void *)&a, sizeof(a) )) { printf( "FAIL  no connection\n" ); return 1; }
        pairs[i].in = accept( l, NULL, NULL ); closesocket( l );
        setsockopt( pairs[i].out, IPPROTO_TCP, TCP_NODELAY, (void *)&one, sizeof(one) );
        pairs[i].ready = CreateEventW( NULL, FALSE, FALSE, NULL );
        threads[2 * i] = CreateThread( NULL, 0, receiver, &pairs[i], 0, NULL );
        threads[2 * i + 1] = CreateThread( NULL, 0, sender, &pairs[i], 0, NULL );
    }
    Sleep( argc > 1 ? atoi( argv[1] ) * 1000 : 10000 );
    stop = TRUE;
    WaitForMultipleObjects( PAIRS * 2, threads, TRUE, 3000 );
    printf( "%s  %ld receives, %ld failed\n", failed || !done ? "FAIL" : "PASS", done, failed );
    fflush( stdout );
    return failed || !done;
}
