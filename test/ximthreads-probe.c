/* ximthreads-probe: threads that each create their first window at the same moment, sixteen at a time,
 * and keep it. Windows takes any number of them. */
#include <windows.h>
#include <stdio.h>

#define BATCH 16
#define ROUNDS 12
static HANDLE go, quit;
static LONG ready, created;

static DWORD WINAPI thread( void *arg )
{
    HWND hwnd;
    InterlockedIncrement( &ready );
    WaitForSingleObject( go, INFINITE );
    if ((hwnd = CreateWindowExW( 0, L"static", NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, NULL, NULL )))
        InterlockedIncrement( &created );
    WaitForSingleObject( quit, INFINITE );
    if (hwnd) DestroyWindow( hwnd );
    return 0;
}

int main(void)
{
    HANDLE threads[BATCH * ROUNDS];
    int i, round, wait;

    go = CreateEventW( NULL, TRUE, FALSE, NULL );
    quit = CreateEventW( NULL, TRUE, FALSE, NULL );
    for (round = 0; round < ROUNDS; round++)
    {
        ready = 0;
        ResetEvent( go );
        for (i = 0; i < BATCH; i++) threads[round * BATCH + i] = CreateThread( NULL, 0, thread, NULL, 0, NULL );
        while (ready < BATCH) Sleep( 1 );
        SetEvent( go );
        for (wait = 0; created < (round + 1) * BATCH && wait < 10000; wait++) Sleep( 1 );
    }
    SetEvent( quit );
    for (i = 0; i < BATCH * ROUNDS; i++) WaitForSingleObject( threads[i], 10000 );
    printf( "created %ld of %d\n", created, BATCH * ROUNDS );
    return created != BATCH * ROUNDS;
}
