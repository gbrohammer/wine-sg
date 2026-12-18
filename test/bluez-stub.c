/* A stand-in BlueZ for test/bluez-gate.sh, on a private system bus: one adapter
 * (/org/bluez/hci0) through ObjectManager and Properties, and on a line from standard input
 * a change as BlueZ makes it:
 *   class  PropertiesChanged of Adapter1's Class, nothing invalidated (a media player or
 *          endpoint registering changes the adapter's service class)
 *   name   PropertiesChanged with Name invalidated; GetAll then gives the new name
 *   add    InterfacesAdded for /org/bluez/hci1, its Adapter1 the last of two interfaces
 * Every method call is recorded in the file named by its first argument ("call PATH
 * IFACE.MEMBER"), after "ready".
 *   bluez-stub LOG < COMMANDS      (DBUS_SYSTEM_BUS_ADDRESS names the bus) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dbus/dbus.h>

static FILE *out;
static const char *name0 = "gate-radio";
static dbus_uint32_t class0 = 0x000104;
static int have_hci1;

static void variant( DBusMessageIter *dict, const char *key, int type, const char *sig, const void *value )
{
    DBusMessageIter entry, var;
    dbus_message_iter_open_container( dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry );
    dbus_message_iter_append_basic( &entry, DBUS_TYPE_STRING, &key );
    dbus_message_iter_open_container( &entry, DBUS_TYPE_VARIANT, sig, &var );
    dbus_message_iter_append_basic( &var, type, value );
    dbus_message_iter_close_container( &entry, &var );
    dbus_message_iter_close_container( dict, &entry );
}

static void adapter_props( DBusMessageIter *iter, int index )
{
    DBusMessageIter dict;
    const char *addr = index ? "00:11:22:33:44:66" : "00:11:22:33:44:55";
    const char *name = index ? "gate-radio-b" : name0;
    dbus_uint32_t class = index ? 0x000104 : class0;
    dbus_bool_t yes = TRUE, no = FALSE;
    dbus_uint16_t manufacturer = 2;
    unsigned char version = 9;

    dbus_message_iter_open_container( iter, DBUS_TYPE_ARRAY, "{sv}", &dict );
    variant( &dict, "Address", DBUS_TYPE_STRING, "s", &addr );
    variant( &dict, "Name", DBUS_TYPE_STRING, "s", &name );
    variant( &dict, "Alias", DBUS_TYPE_STRING, "s", &name );
    variant( &dict, "Class", DBUS_TYPE_UINT32, "u", &class );
    variant( &dict, "Powered", DBUS_TYPE_BOOLEAN, "b", &yes );
    variant( &dict, "Discoverable", DBUS_TYPE_BOOLEAN, "b", &no );
    variant( &dict, "Connectable", DBUS_TYPE_BOOLEAN, "b", &yes );
    variant( &dict, "Pairable", DBUS_TYPE_BOOLEAN, "b", &yes );
    variant( &dict, "Discovering", DBUS_TYPE_BOOLEAN, "b", &no );
    variant( &dict, "Manufacturer", DBUS_TYPE_UINT16, "q", &manufacturer );
    variant( &dict, "Version", DBUS_TYPE_BYTE, "y", &version );
    dbus_message_iter_close_container( iter, &dict );
}

/* {Introspectable: {}, Adapter1: {...}}: the adapter last, as an iterator must reach it */
static void adapter_interfaces( DBusMessageIter *iter, int index )
{
    DBusMessageIter ifaces, entry, empty;
    const char *intro = "org.freedesktop.DBus.Introspectable", *adapter = "org.bluez.Adapter1";

    dbus_message_iter_open_container( iter, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifaces );
    dbus_message_iter_open_container( &ifaces, DBUS_TYPE_DICT_ENTRY, NULL, &entry );
    dbus_message_iter_append_basic( &entry, DBUS_TYPE_STRING, &intro );
    dbus_message_iter_open_container( &entry, DBUS_TYPE_ARRAY, "{sv}", &empty );
    dbus_message_iter_close_container( &entry, &empty );
    dbus_message_iter_close_container( &ifaces, &entry );
    dbus_message_iter_open_container( &ifaces, DBUS_TYPE_DICT_ENTRY, NULL, &entry );
    dbus_message_iter_append_basic( &entry, DBUS_TYPE_STRING, &adapter );
    adapter_props( &entry, index );
    dbus_message_iter_close_container( &ifaces, &entry );
    dbus_message_iter_close_container( iter, &ifaces );
}

static DBusMessage *managed_objects( DBusMessage *msg )
{
    DBusMessage *reply = dbus_message_new_method_return( msg );
    DBusMessageIter iter, objs, entry;
    const char *paths[] = { "/org/bluez/hci0", "/org/bluez/hci1" };

    dbus_message_iter_init_append( reply, &iter );
    dbus_message_iter_open_container( &iter, DBUS_TYPE_ARRAY, "{oa{sa{sv}}}", &objs );
    for (int i = 0; i < 1 + have_hci1; i++)
    {
        dbus_message_iter_open_container( &objs, DBUS_TYPE_DICT_ENTRY, NULL, &entry );
        dbus_message_iter_append_basic( &entry, DBUS_TYPE_OBJECT_PATH, &paths[i] );
        adapter_interfaces( &entry, i );
        dbus_message_iter_close_container( &objs, &entry );
    }
    dbus_message_iter_close_container( &iter, &objs );
    return reply;
}

static DBusMessage *get_all( DBusMessage *msg )
{
    DBusMessage *reply;
    DBusMessageIter iter;
    const char *path = dbus_message_get_path( msg ), *iface;

    if (!dbus_message_get_args( msg, NULL, DBUS_TYPE_STRING, &iface, DBUS_TYPE_INVALID )
        || strcmp( iface, "org.bluez.Adapter1" ))
        return dbus_message_new_error( msg, DBUS_ERROR_INVALID_ARGS, "interface" );
    reply = dbus_message_new_method_return( msg );
    dbus_message_iter_init_append( reply, &iter );
    adapter_props( &iter, !strcmp( path, "/org/bluez/hci1" ) );
    return reply;
}

static DBusHandlerResult handle( DBusConnection *conn, DBusMessage *msg, void *data )
{
    DBusMessage *reply;

    if (dbus_message_get_type( msg ) != DBUS_MESSAGE_TYPE_METHOD_CALL)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    fprintf( out, "call %s %s.%s\n", dbus_message_get_path( msg ), dbus_message_get_interface( msg ),
             dbus_message_get_member( msg ) );
    fflush( out );
    if (dbus_message_is_method_call( msg, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects" ))
        reply = managed_objects( msg );
    else if (dbus_message_is_method_call( msg, DBUS_INTERFACE_PROPERTIES, "GetAll" ))
        reply = get_all( msg );
    else
        reply = dbus_message_new_error( msg, DBUS_ERROR_UNKNOWN_METHOD, "not in the stand-in" );
    dbus_connection_send( conn, reply, NULL );
    dbus_message_unref( reply );
    return DBUS_HANDLER_RESULT_HANDLED;
}

static void properties_changed( DBusConnection *conn, int with_class, const char *invalidated )
{
    DBusMessage *sig = dbus_message_new_signal( "/org/bluez/hci0", DBUS_INTERFACE_PROPERTIES, "PropertiesChanged" );
    DBusMessageIter iter, dict, inv;
    const char *iface = "org.bluez.Adapter1";

    dbus_message_iter_init_append( sig, &iter );
    dbus_message_iter_append_basic( &iter, DBUS_TYPE_STRING, &iface );
    dbus_message_iter_open_container( &iter, DBUS_TYPE_ARRAY, "{sv}", &dict );
    if (with_class) variant( &dict, "Class", DBUS_TYPE_UINT32, "u", &class0 );
    dbus_message_iter_close_container( &iter, &dict );
    dbus_message_iter_open_container( &iter, DBUS_TYPE_ARRAY, "s", &inv );
    if (invalidated) dbus_message_iter_append_basic( &inv, DBUS_TYPE_STRING, &invalidated );
    dbus_message_iter_close_container( &iter, &inv );
    dbus_connection_send( conn, sig, NULL );
    dbus_message_unref( sig );
}

static void command( DBusConnection *conn, const char *line )
{
    if (!strcmp( line, "class" ))
    {
        class0 = 0x6c0104;
        properties_changed( conn, 1, NULL );
    }
    else if (!strcmp( line, "name" ))
    {
        name0 = "gate-radio-renamed";
        properties_changed( conn, 0, "Name" );
    }
    else if (!strcmp( line, "add" ))
    {
        DBusMessage *sig = dbus_message_new_signal( "/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded" );
        DBusMessageIter iter;
        const char *path = "/org/bluez/hci1";

        have_hci1 = 1;
        dbus_message_iter_init_append( sig, &iter );
        dbus_message_iter_append_basic( &iter, DBUS_TYPE_OBJECT_PATH, &path );
        adapter_interfaces( &iter, 1 );
        dbus_connection_send( conn, sig, NULL );
        dbus_message_unref( sig );
    }
    else return;
    dbus_connection_flush( conn );
    fprintf( out, "sent %s\n", line );
    fflush( out );
}

int main( int argc, char **argv )
{
    DBusConnection *conn;
    char buf[256], line[256];
    size_t len = 0;
    ssize_t n;

    if (argc < 2 || !(out = fopen( argv[1], "a" ))) return 1;
    if (!(conn = dbus_bus_get( DBUS_BUS_SYSTEM, NULL ))) return 1;
    if (dbus_bus_request_name( conn, "org.bluez", DBUS_NAME_FLAG_DO_NOT_QUEUE, NULL )
        != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) return 1;
    dbus_connection_add_filter( conn, handle, NULL, NULL );
    fcntl( 0, F_SETFL, fcntl( 0, F_GETFL ) | O_NONBLOCK );
    fprintf( out, "ready\n" );
    fflush( out );
    while (dbus_connection_read_write_dispatch( conn, 100 ))
    {
        while ((n = read( 0, buf, sizeof(buf) )) > 0)
            for (ssize_t i = 0; i < n; i++)
            {
                if (buf[i] != '\n') { if (len < sizeof(line) - 1) line[len++] = buf[i]; continue; }
                line[len] = 0;
                len = 0;
                command( conn, line );
            }
        if (n == 0) break;
    }
    return 0;
}
