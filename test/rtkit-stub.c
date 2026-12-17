/* A stand-in RealtimeKit for test/rtkit-gate.sh, on a private system bus: it answers
 * RealtimeKit's properties and records every request ("realtime PID TID PRIORITY" or
 * "nice PID TID NICE", then "granted" or "refused") in the file named by its first argument,
 * changing nothing. It refuses the first N realtime requests (second argument), as
 * RealtimeKit does when a user's thread or burst limit is reached.
 *   rtkit-stub LOG [REFUSALS]      (DBUS_SYSTEM_BUS_ADDRESS names the bus) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dbus/dbus.h>

#define NAME "org.freedesktop.RealtimeKit1"

static FILE *out;
static int refusals;

static DBusMessage *property( DBusMessage *msg )
{
    const char *iface, *name;
    DBusMessage *reply;
    DBusMessageIter iter, var;
    dbus_int32_t i32;
    dbus_int64_t i64;

    if (!dbus_message_get_args( msg, NULL, DBUS_TYPE_STRING, &iface, DBUS_TYPE_STRING, &name, DBUS_TYPE_INVALID ))
        return dbus_message_new_error( msg, DBUS_ERROR_INVALID_ARGS, "args" );
    reply = dbus_message_new_method_return( msg );
    dbus_message_iter_init_append( reply, &iter );
    if (!strcmp( name, "RTTimeUSecMax" ))
    {
        i64 = 200000;
        dbus_message_iter_open_container( &iter, DBUS_TYPE_VARIANT, "x", &var );
        dbus_message_iter_append_basic( &var, DBUS_TYPE_INT64, &i64 );
    }
    else
    {
        i32 = !strcmp( name, "MinNiceLevel" ) ? -15 : 20;
        dbus_message_iter_open_container( &iter, DBUS_TYPE_VARIANT, "i", &var );
        dbus_message_iter_append_basic( &var, DBUS_TYPE_INT32, &i32 );
    }
    dbus_message_iter_close_container( &iter, &var );
    return reply;
}

static DBusMessage *request( DBusMessage *msg, int realtime )
{
    dbus_uint64_t pid, tid;
    dbus_uint32_t prio;
    dbus_int32_t nice;
    int ok = realtime
        ? dbus_message_get_args( msg, NULL, DBUS_TYPE_UINT64, &pid, DBUS_TYPE_UINT64, &tid, DBUS_TYPE_UINT32, &prio, DBUS_TYPE_INVALID )
        : dbus_message_get_args( msg, NULL, DBUS_TYPE_UINT64, &pid, DBUS_TYPE_UINT64, &tid, DBUS_TYPE_INT32, &nice, DBUS_TYPE_INVALID );
    int refuse = realtime && refusals > 0;

    if (!ok) return dbus_message_new_error( msg, DBUS_ERROR_INVALID_ARGS, "args" );
    if (refuse) refusals--;
    fprintf( out, "%s %llu %llu %d %s\n", realtime ? "realtime" : "nice", (unsigned long long)pid,
             (unsigned long long)tid, realtime ? (int)prio : (int)nice, refuse ? "refused" : "granted" );
    fflush( out );
    if (refuse) return dbus_message_new_error( msg, DBUS_ERROR_ACCESS_DENIED, "limit reached" );
    return dbus_message_new_method_return( msg );
}

int main( int argc, char **argv )
{
    DBusConnection *conn;
    DBusMessage *msg, *reply;
    DBusError error;

    if (argc < 2 || !(out = fopen( argv[1], "a" ))) return 1;
    refusals = argc > 2 ? atoi( argv[2] ) : 0;
    dbus_error_init( &error );
    if (!(conn = dbus_bus_get( DBUS_BUS_SYSTEM, &error ))) { fprintf( stderr, "%s\n", error.message ); return 1; }
    if (dbus_bus_request_name( conn, NAME, DBUS_NAME_FLAG_DO_NOT_QUEUE, &error ) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
        return 1;
    fprintf( out, "ready\n" );
    fflush( out );
    while (dbus_connection_read_write( conn, -1 ))
    {
        while ((msg = dbus_connection_pop_message( conn )))
        {
            reply = NULL;
            if (dbus_message_is_method_call( msg, DBUS_INTERFACE_PROPERTIES, "Get" )) reply = property( msg );
            else if (dbus_message_is_method_call( msg, NAME, "MakeThreadRealtimeWithPID" )) reply = request( msg, 1 );
            else if (dbus_message_is_method_call( msg, NAME, "MakeThreadHighPriorityWithPID" )) reply = request( msg, 0 );
            else if (dbus_message_get_type( msg ) == DBUS_MESSAGE_TYPE_METHOD_CALL)
                reply = dbus_message_new_error( msg, DBUS_ERROR_UNKNOWN_METHOD, "unknown" );
            if (reply)
            {
                dbus_connection_send( conn, reply, NULL );
                dbus_message_unref( reply );
            }
            dbus_message_unref( msg );
        }
    }
    return 0;
}
