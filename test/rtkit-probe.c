/* Threads at raised priorities for test/rtkit-gate.sh: two time-critical ones ("tc-one",
 * "tc-two"), one above normal ("above") and one highest ("highest"), named so the gate finds
 * them in /proc; each waits until the probe ends after SECONDS (default 8).
 *   rtkit-probe.exe [SECONDS] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HANDLE done;

struct thread_args
{
    const WCHAR *name;
    int priority;
};

/* each thread names itself and sets its own priority, then waits */
static DWORD WINAPI waiter( void *arg )
{
    const struct thread_args *args = arg;

    SetThreadDescription( GetCurrentThread(), args->name );
    if (!SetThreadPriority( GetCurrentThread(), args->priority ))
        printf( "SetThreadPriority %d failed %lu\n", args->priority, GetLastError() );
    WaitForSingleObject( done, INFINITE );
    return 0;
}

static void start( const WCHAR *name, int priority )
{
    static struct thread_args args[4];
    static int count;

    args[count].name = name;
    args[count].priority = priority;
    CloseHandle( CreateThread( NULL, 0, waiter, &args[count++], 0, NULL ));
    Sleep( 200 );
}

int main( int argc, char **argv )
{
    int secs = argc > 1 ? atoi( argv[1] ) : 8;

    done = CreateEventW( NULL, TRUE, FALSE, NULL );
    start( L"tc-one", THREAD_PRIORITY_TIME_CRITICAL );
    start( L"above", THREAD_PRIORITY_ABOVE_NORMAL );
    start( L"highest", THREAD_PRIORITY_HIGHEST );
    start( L"tc-two", THREAD_PRIORITY_TIME_CRITICAL );
    printf( "started\n" );
    fflush( stdout );
    Sleep( secs * 1000 );
    SetEvent( done );
    printf( "done\n" );
    return 0;
}
