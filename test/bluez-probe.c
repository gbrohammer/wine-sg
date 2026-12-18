/* For test/bluez-gate.sh: lists the Bluetooth radios as a program sees them, one line each
 * ("radio NAME CLASS ADDRESS"), after "radios N".
 * "wait SECONDS" only waits: it keeps the prefix, and its driver host, running. */
#include <windows.h>
#include <bluetoothapis.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main( int argc, char **argv )
{
    HANDLE (WINAPI *find_first)( const BLUETOOTH_FIND_RADIO_PARAMS *, HANDLE * );
    BOOL (WINAPI *find_next)( HBLUETOOTH_RADIO_FIND, HANDLE * );
    BOOL (WINAPI *find_close)( HBLUETOOTH_RADIO_FIND );
    DWORD (WINAPI *get_info)( HANDLE, BLUETOOTH_RADIO_INFO * );
    BLUETOOTH_FIND_RADIO_PARAMS params = { sizeof(params) };
    HMODULE mod = LoadLibraryA( "bluetoothapis.dll" );
    HBLUETOOTH_RADIO_FIND find;
    HANDLE radio;
    char lines[8][400];
    int count = 0;

    if (argc > 2 && !strcmp( argv[1], "wait" )) { Sleep( atoi( argv[2] ) * 1000 ); return 0; }
    if (!mod) { printf( "no bluetoothapis\n" ); return 1; }
    find_first = (void *)GetProcAddress( mod, "BluetoothFindFirstRadio" );
    find_next = (void *)GetProcAddress( mod, "BluetoothFindNextRadio" );
    find_close = (void *)GetProcAddress( mod, "BluetoothFindRadioClose" );
    get_info = (void *)GetProcAddress( mod, "BluetoothGetRadioInfo" );
    if (!find_first || !find_next || !find_close || !get_info) { printf( "no radio functions\n" ); return 1; }

    if ((find = find_first( &params, &radio )))
    {
        do
        {
            BLUETOOTH_RADIO_INFO info = { sizeof(info) };
            DWORD err = get_info( radio, &info );
            if (count < 8)
            {
                if (err) sprintf( lines[count], "radio ? error %lu", err );
                else
                {
                    const BYTE *a = info.address.rgBytes;
                    sprintf( lines[count], "radio %ls %#lx %02x:%02x:%02x:%02x:%02x:%02x", info.szName,
                             info.ulClassofDevice, a[5], a[4], a[3], a[2], a[1], a[0] );
                }
            }
            count++;
            CloseHandle( radio );
        } while (find_next( find, &radio ));
        find_close( find );
    }
    printf( "radios %d\n", count );
    for (int i = 0; i < count && i < 8; i++) printf( "%s\n", lines[i] );
    return 0;
}
