/* Windows.Foundation.Diagnostics.LoggingChannel as an ETW provider.
 *
 * A private in-process trace session with a log file (the mode a packaged
 * program uses for its own log) enables a channel; the channel's Enabled and
 * Level follow it; LogMessage, LogValuePair and LogEvent write TraceLogging
 * events. The session is stopped and its file read back with OpenTrace and
 * ProcessTrace, and every event is printed: provider, descriptor, flags,
 * extended data (the TraceLogging schema and provider traits) and payload, as
 * hex. Timestamps, process and thread ids are left out.
 *
 * Prints one "Name=value" line per item; the gate compares them with Windows'.
 */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <stdio.h>

#ifndef EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL
#define EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL 11
#define EVENT_HEADER_EXT_TYPE_PROV_TRAITS 12
#endif

typedef void *HSTRV;
typedef struct { INT64 value; } EventRegistrationToken;
typedef HRESULT (WINAPI *create_string_t)( const WCHAR *, UINT32, HSTRV * );
typedef HRESULT (WINAPI *get_factory_t)( HSTRV, REFIID, void ** );
typedef HRESULT (WINAPI *activate_t)( HSTRV, void ** );
typedef HRESULT (WINAPI *ro_init_t)( int );
static create_string_t pWindowsCreateString;
static get_factory_t pRoGetActivationFactory;
static activate_t pRoActivateInstance;

static const GUID IID_ILoggingChannelFactory2 = {0x4c6ef5dd, 0x3b27, 0x4dc9, {0x99,0xf0,0x29,0x9c,0x6e,0x46,0x03,0xa1}};
static const GUID IID_ILoggingChannel = {0xe9a50343, 0x11d7, 0x4f01, {0xb5,0xca,0xcf,0x49,0x52,0x78,0xc0,0xa8}};
static const GUID IID_ILoggingTarget = {0x65f16c35, 0xe388, 0x4e26, {0xb1,0x7a,0xf5,0x1c,0xd3,0xa8,0x39,0x16}};
static const GUID IID_ILoggingFields = {0xd7f6b7af, 0x762d, 0x4579, {0x83,0xbd,0x52,0xc2,0x3b,0xc3,0x33,0xbc}};
static const GUID IID_ILoggingOptionsFactory = {0xd713c6cb, 0x98ab, 0x464b, {0x9f,0x22,0xa3,0x26,0x84,0x78,0x36,0x8a}};
static const GUID IID_ILoggingChannelFactory = {0x4edc5b9c, 0xaf80, 0x4a9b, {0xb0,0xdc,0x39,0x8f,0x9a,0xe5,0x20,0x7b}};
static const GUID IID_ILoggingChannel2 = {0x9f4c3cf3, 0x0bac, 0x45a5, {0x9e,0x33,0xba,0xf3,0xf3,0xa2,0x46,0xa5}};
static const GUID IID_ILoggingActivity2 = {0x26c29808, 0x6322, 0x456a, {0xaf,0x82,0x80,0xc8,0x64,0x2f,0x17,0x8b}};
static const GUID IID_ILoggingEnabledHandler = {0x52c9c2a1, 0x54a3, 0x5ef9, {0x9a,0xff,0x01,0x4e,0x7c,0x45,0x46,0x55}};
static const GUID IID_ILoggingChannelOptionsFactory = {0xa93151da, 0x7faf, 0x4191, {0x87,0x55,0x5e,0x86,0xdc,0x65,0xd8,0x96}};

/* the channel's id and group */
static const GUID channel_id = {0x5c0b7f7e, 0x2d4a, 0x4c55, {0x9a,0x31,0x6e,0x21,0x0f,0x44,0x8b,0x01}};
static const GUID channel_group = {0x5c0b7f7e, 0x2d4a, 0x4c55, {0x9a,0x31,0x6e,0x21,0x0f,0x44,0x8b,0x02}};
/* a second channel nobody enables */
static const GUID other_id = {0x5c0b7f7e, 0x2d4a, 0x4c55, {0x9a,0x31,0x6e,0x21,0x0f,0x44,0x8b,0x03}};

typedef HRESULT (WINAPI *method_t)();
#define VT(obj, n) (((method_t *)*(void **)(obj))[n])
typedef HRESULT (WINAPI *add_single_t)( void *, HSTRV, FLOAT );
typedef struct { float a, b; } PAIR;
typedef struct { float a, b, c, d; } QUAD;

/* the ids an event's activity fields are compared with */
static GUID activity_ids[4];
static int activity_count;
static const GUID option_activity = {0x11111111, 0x2222, 0x3333, {0x44,0x44,0x55,0x55,0x55,0x55,0x55,0x55}};
static const GUID option_related = {0x66666666, 0x7777, 0x8888, {0x99,0x99,0xaa,0xaa,0xaa,0xaa,0xaa,0xaa}};

static const char *which_id( const GUID *g )
{
    static const GUID zero;
    static char buf[32];
    int i;
    if (IsEqualGUID( g, &zero )) return "zero";
    if (IsEqualGUID( g, &option_activity )) return "option-activity";
    if (IsEqualGUID( g, &option_related )) return "option-related";
    for (i = 0; i < activity_count; i++)
        if (IsEqualGUID( g, &activity_ids[i] )) { sprintf( buf, "activity%d", i + 1 ); return buf; }
    return "other";
}

/* a LoggingEnabled handler */
static LONG enabled_calls;
static HRESULT WINAPI handler_QueryInterface( void *iface, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_ILoggingEnabledHandler ))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI handler_AddRef( void *iface ) { return 2; }
static ULONG WINAPI handler_Release( void *iface ) { return 1; }
static HRESULT WINAPI handler_Invoke( void *iface, void *sender, void *args )
{
    InterlockedIncrement( &enabled_calls );
    return S_OK;
}
static void *handler_vtbl[] = { handler_QueryInterface, handler_AddRef, handler_Release, handler_Invoke };
static void *handler = handler_vtbl;

static HSTRV str( const WCHAR *s )
{
    HSTRV h = NULL;
    pWindowsCreateString( s, (UINT32)wcslen( s ), &h );
    return h;
}

static void print_hex( const char *name, const void *data, ULONG size )
{
    const BYTE *p = data;
    ULONG i;
    printf( "%s=", name );
    for (i = 0; i < size; i++) printf( "%02x", p[i] );
    printf( "\n" );
}

static void print_guid( const char *name, const GUID *g )
{
    printf( "%s={%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}\n", name, g->Data1, g->Data2, g->Data3,
            g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7] );
}

static int events, header_events;

static void WINAPI on_event( EVENT_RECORD *rec )
{
    const EVENT_HEADER *h = &rec->EventHeader;
    char name[64];
    USHORT i;

    /* the log file's own header event */
    if (IsEqualGUID( &h->ProviderId, &EventTraceGuid ))
    {
        header_events++;
        return;
    }
    events++;
    sprintf( name, "Event%d.Provider", events );
    print_guid( name, &h->ProviderId );
    printf( "Event%d.Descriptor=id %u version %u channel %u level %u opcode %u task %u keyword %#llx\n", events,
            h->EventDescriptor.Id, h->EventDescriptor.Version, h->EventDescriptor.Channel,
            h->EventDescriptor.Level, h->EventDescriptor.Opcode, h->EventDescriptor.Task,
            (unsigned long long)h->EventDescriptor.Keyword );
    printf( "Event%d.Flags=%#x\n", events, h->Flags & ~(EVENT_HEADER_FLAG_32_BIT_HEADER | EVENT_HEADER_FLAG_64_BIT_HEADER) );
    printf( "Event%d.Pointer64=%d\n", events, !!(h->Flags & EVENT_HEADER_FLAG_64_BIT_HEADER) );
    printf( "Event%d.EventProperty=%#x\n", events, h->EventProperty );
    printf( "Event%d.ActivityId=%s\n", events, which_id( &h->ActivityId ) );
    for (i = 0; i < rec->ExtendedDataCount; i++)
    {
        const EVENT_HEADER_EXTENDED_DATA_ITEM *ext = &rec->ExtendedData[i];
        if (ext->ExtType == EVENT_HEADER_EXT_TYPE_RELATED_ACTIVITYID)
        {
            printf( "Event%d.Ext.Related=%s\n", events, which_id( (GUID *)(ULONG_PTR)ext->DataPtr ) );
            continue;
        }
        /* the process start key and the like differ by machine */
        if (ext->ExtType != EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL && ext->ExtType != EVENT_HEADER_EXT_TYPE_PROV_TRAITS)
        {
            printf( "Event%d.Ext.Type%u=present\n", events, ext->ExtType );
            continue;
        }
        sprintf( name, "Event%d.Ext.Type%u", events, ext->ExtType );
        print_hex( name, (void *)(ULONG_PTR)ext->DataPtr, ext->DataSize );
    }
    sprintf( name, "Event%d.UserData", events );
    print_hex( name, rec->UserData, rec->UserDataLength );
}

int main( void )
{
    HMODULE combase = LoadLibraryW( L"combase.dll" );
    WCHAR dir[MAX_PATH], file[MAX_PATH], found[MAX_PATH], pattern[MAX_PATH];
    char propbuf[sizeof(EVENT_TRACE_PROPERTIES) + 2 * MAX_PATH * sizeof(WCHAR)];
    EVENT_TRACE_PROPERTIES *props = (EVENT_TRACE_PROPERTIES *)propbuf;
    EVENT_TRACE_LOGFILEW log = {0};
    WIN32_FIND_DATAW fd;
    TRACEHANDLE session = 0, reader;
    void *factory = NULL, *opt_factory = NULL, *chan_opt_factory = NULL, *channel = NULL, *other = NULL;
    void *channel_options = NULL, *target = NULL, *fields = NULL, *options = NULL, *other_channel = NULL;
    void *factory1 = NULL, *named = NULL, *old = NULL, *ch2 = NULL, *named_target = NULL;
    EventRegistrationToken token;
    GUID named_id = {0}, old_id = {0};
    boolean enabled = 0;
    int level = -1;
    HANDLE find;
    ULONG ret;
    HRESULT hr;

    setvbuf( stdout, NULL, _IONBF, 0 );
    pWindowsCreateString = (create_string_t)GetProcAddress( combase, "WindowsCreateString" );
    pRoGetActivationFactory = (get_factory_t)GetProcAddress( combase, "RoGetActivationFactory" );
    pRoActivateInstance = (activate_t)GetProcAddress( combase, "RoActivateInstance" );
    ((ro_init_t)GetProcAddress( combase, "RoInitialize" ))( 1 /* RO_INIT_MULTITHREADED */ );

    GetTempPathW( MAX_PATH, dir );
    wcscat( dir, L"loggingchannel-probe" );
    CreateDirectoryW( dir, NULL );
    swprintf( pattern, MAX_PATH, L"%ls\\*.etl", dir );
    if ((find = FindFirstFileW( pattern, &fd )) != INVALID_HANDLE_VALUE)
    {
        do { swprintf( found, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName ); DeleteFileW( found ); }
        while (FindNextFileW( find, &fd ));
        FindClose( find );
    }
    swprintf( file, MAX_PATH, L"%ls\\probe_%%d.etl", dir );

    /* the channels exist before the session, as in a program that starts its log after its globals */
    hr = pRoGetActivationFactory( str( L"Windows.Foundation.Diagnostics.LoggingChannel" ), &IID_ILoggingChannelFactory2, &factory );
    printf( "ChannelFactory=%#lx\n", hr );
    hr = pRoGetActivationFactory( str( L"Windows.Foundation.Diagnostics.LoggingChannelOptions" ), &IID_ILoggingChannelOptionsFactory, &chan_opt_factory );
    printf( "ChannelOptionsFactory=%#lx\n", hr );
    hr = pRoGetActivationFactory( str( L"Windows.Foundation.Diagnostics.LoggingOptions" ), &IID_ILoggingOptionsFactory, &opt_factory );
    printf( "OptionsFactory=%#lx\n", hr );
    if (!factory || !chan_opt_factory || !opt_factory) return 1;
    hr = VT(chan_opt_factory, 6)( chan_opt_factory, channel_group, &channel_options );
    printf( "ChannelOptions=%#lx\n", hr );
    hr = VT(factory, 7)( factory, str( L"com.example.probe:channel" ), channel_options, channel_id, &channel );
    printf( "Channel=%#lx\n", hr );
    hr = VT(factory, 7)( factory, str( L"com.example.probe:other" ), channel_options, other_id, &other_channel );
    printf( "OtherChannel=%#lx\n", hr );
    if (!channel || !other_channel) return 1;
    VT(channel, 7)( channel, &enabled );
    VT(channel, 8)( channel, &level );
    printf( "BeforeSession.Enabled=%d\n", enabled );
    printf( "BeforeSession.Level=%d\n", level );

    /* a channel named only by its name, and a Windows 8.1 channel */
    hr = VT(factory, 6)( factory, str( L"com.example.probe:named" ), channel_options, &named );
    printf( "NamedChannel=%#lx\n", hr );
    if (named && SUCCEEDED(VT(named, 0)( named, &IID_ILoggingChannel2, &ch2 )))
    {
        VT(ch2, 6)( ch2, &named_id );
        print_guid( "NamedChannel.Id", &named_id );
    }
    hr = pRoGetActivationFactory( str( L"Windows.Foundation.Diagnostics.LoggingChannel" ), &IID_ILoggingChannelFactory, &factory1 );
    printf( "ChannelFactory1=%#lx\n", hr );
    if (factory1) hr = VT(factory1, 6)( factory1, str( L"com.example.probe:old" ), &old );
    printf( "OldChannel=%#lx\n", hr );
    ch2 = NULL;
    if (old && SUCCEEDED(VT(old, 0)( old, &IID_ILoggingChannel2, &ch2 )))
    {
        VT(ch2, 6)( ch2, &old_id );
        print_guid( "OldChannel.Id", &old_id );
    }
    hr = VT(channel, 13)( channel, &handler, &token );
    printf( "AddLoggingEnabled=%#lx\n", hr );
    printf( "BeforeSession.EnabledCalls=%ld\n", enabled_calls );

    memset( propbuf, 0, sizeof(propbuf) );
    props->Wnode.BufferSize = sizeof(propbuf);
    props->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    props->Wnode.ClientContext = 1;
    props->BufferSize = 64;
    props->MinimumBuffers = 4;
    props->MaximumBuffers = 8;
    props->MaximumFileSize = 1;
    /* the mode of a packaged program's own log */
    props->LogFileMode = 0x14022808;
    props->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
    props->LogFileNameOffset = sizeof(EVENT_TRACE_PROPERTIES) + MAX_PATH * sizeof(WCHAR);
    wcscpy( (WCHAR *)(propbuf + props->LogFileNameOffset), file );
    ret = StartTraceW( &session, L"LoggingChannelProbe", props );
    printf( "StartTrace=%lu\n", ret );
    if (ret) return 1;

    VT(channel, 7)( channel, &enabled );
    printf( "SessionNotEnabling.Enabled=%d\n", enabled );
    ret = EnableTraceEx2( session, &channel_id, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4 /* Information */,
                          0, 0, 0, NULL );
    printf( "EnableTraceEx2=%lu\n", ret );
    enabled = 0; level = -1;
    VT(channel, 7)( channel, &enabled );
    VT(channel, 8)( channel, &level );
    printf( "Enabled.Enabled=%d\n", enabled );
    printf( "Enabled.Level=%d\n", level );
    Sleep( 200 );
    printf( "Enabled.EnabledCalls=%ld\n", enabled_calls );
    enabled = 1;
    VT(other_channel, 7)( other_channel, &enabled );
    printf( "Other.Enabled=%d\n", enabled );

    hr = VT(channel, 0)( channel, &IID_ILoggingTarget, &target );
    printf( "Target=%#lx\n", hr );
    enabled = 0;
    VT(target, 7)( target, 0 /* Verbose */, &enabled );
    printf( "Target.VerboseEnabled=%d\n", enabled );
    enabled = 0;
    VT(target, 7)( target, 1 /* Information */, &enabled );
    printf( "Target.InformationEnabled=%d\n", enabled );

    /* LogMessage: Verbose is above the session's level */
    VT(channel, 10)( channel, str( L"verbose message" ), 0 /* Verbose */ );
    VT(channel, 10)( channel, str( L"information message" ), 1 /* Information */ );
    VT(channel, 10)( channel, str( L"error message" ), 3 /* Error */ );
    VT(channel, 9)( channel, str( L"default level message" ) );
    VT(channel, 12)( channel, str( L"pair" ), 42, 2 /* Warning */ );
    VT(other_channel, 10)( other_channel, str( L"nobody listens" ), 3 );

    /* Verbose and keyword 2 only: LogMessage (keyword 1) is left out, LogValuePair (keyword 2) kept */
    if (named)
    {
        ret = EnableTraceEx2( session, &named_id, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 2, 0, 0, NULL );
        printf( "EnableNamed=%lu\n", ret );
        level = -1;
        VT(named, 8)( named, &level );
        printf( "Named.Level=%d\n", level );
        VT(named, 0)( named, &IID_ILoggingTarget, &named_target );
        enabled = 1;
        VT(named_target, 8)( named_target, 0, (INT64)1, &enabled );
        printf( "Named.VerboseKeyword1=%d\n", enabled );
        enabled = 0;
        VT(named_target, 8)( named_target, 0, (INT64)2, &enabled );
        printf( "Named.VerboseKeyword2=%d\n", enabled );
        enabled = 0;
        VT(named_target, 8)( named_target, 0, (INT64)0, &enabled );
        printf( "Named.VerboseKeyword0=%d\n", enabled );
        VT(named, 10)( named, str( L"named message" ), 0 );
        VT(named, 12)( named, str( L"named pair" ), -1, 0 );
        VT(named_target, 9)( named_target, str( L"namedEvent" ) );
    }
    if (old)
    {
        ret = EnableTraceEx2( session, &old_id, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0, 0, 0, NULL );
        printf( "EnableOld=%lu\n", ret );
        void *old_target = NULL;
        VT(old, 9)( old, str( L"old message" ) );
        VT(old, 11)( old, str( L"old pair" ), 7 );
        VT(old, 10)( old, str( L"old critical" ), 4 );
        VT(old, 12)( old, str( L"old error pair" ), 9, 3 );
        hr = VT(old, 0)( old, &IID_ILoggingTarget, &old_target );
        printf( "OldTarget=%#lx\n", hr );
        if (old_target) VT(old_target, 11)( old_target, str( L"oldEvent" ), NULL, 1 );
    }

    /* LogEvent with fields and options */
    hr = pRoActivateInstance( str( L"Windows.Foundation.Diagnostics.LoggingFields" ), &fields );
    printf( "Fields=%#lx\n", hr );
    if (fields)
    {
        void *lf = NULL;
        VT(fields, 0)( fields, &IID_ILoggingFields, &lf );
        VT(lf, 73)( lf, str( L"IsBegin" ), (boolean)1 );
        VT(lf, 43)( lf, str( L"Id" ), (INT64)0x800000000000ll );
        VT(lf, 49)( lf, str( L"SequenceId" ), (UINT64)0x700000000000ull );
        VT(lf, 79)( lf, str( L"Text" ), str( L"field text" ) );
        VT(lf, 31)( lf, str( L"Int32" ), (INT32)-5 );
        VT(lf, 61)( lf, str( L"Double" ), 2.5 );
        VT(lf, 85)( lf, str( L"Guid" ), channel_group );
        VT(lf, 13)( lf, str( L"Byte" ), (BYTE)7 );
        hr = VT(opt_factory, 6)( opt_factory, (INT64)0x10, &options );
        printf( "Options=%#lx\n", hr );
        VT(target, 12)( target, str( L"perfEvent" ), lf, 1 /* Information */, options );
        VT(target, 11)( target, str( L"errorEvent" ), lf, 3 /* Error */ );
        VT(target, 9)( target, str( L"verboseEvent" ) );
    }

    /* every kind of field, structures, arrays, formats and tags */
    {
        void *f2 = NULL, *lf = NULL, *opts = NULL, *activity = NULL, *activity2 = NULL, *act_target = NULL;
        void *activity_b = NULL;
        INT32 ints[3] = { 1, -2, 3 };
        HSTRV strs[2];
        BYTE bin[3] = { 0xde, 0xad, 0x01 };
        GUID guids[2] = { {0x1}, {0x2} };
        boolean bools[2] = { 1, 0 };
        INT64 dt = 0x01d0000000000000ll, ts = 123456789;
        PAIR pt = { 1.5f, -2.0f }, sz = { 3.0f, 4.0f };
        QUAD rc = { 1.0f, 2.0f, 3.0f, 4.0f };

        strs[0] = str( L"one" );
        strs[1] = str( L"" );
        pRoActivateInstance( str( L"Windows.Foundation.Diagnostics.LoggingFields" ), &f2 );
        VT(f2, 0)( f2, &IID_ILoggingFields, &lf );
        VT(lf, 10)( lf, str( L"Empty" ) );
        VT(lf, 7)( lf, str( L"Outer" ) );
        VT(lf, 19)( lf, str( L"Int16" ), (INT16)-3 );
        VT(lf, 8)( lf, str( L"Inner" ), (INT32)0x123 );
        VT(lf, 67)( lf, str( L"Char" ), (WCHAR)L'x' );
        VT(lf, 9)( lf );
        VT(lf, 9)( lf );
        hr = VT(lf, 9)( lf );
        printf( "EndStructOutside=%#lx\n", hr );
        VT(lf, 38)( lf, str( L"Hex" ), (UINT32)0xbeef, 4 /* Hexadecimal */ );
        VT(lf, 32)( lf, str( L"HResult" ), (INT32)0x80004005, 15 /* HResult */ );
        VT(lf, 81)( lf, str( L"Xml" ), str( L"<a/>" ), 11 /* Xml */, (INT32)0x5 );
        VT(lf, 26)( lf, str( L"Port" ), (UINT16)443, 7 /* Port */ );
        VT(lf, 50)( lf, str( L"FileTime" ), (UINT64)0x01d0000000000000ull, 16 /* FileTime */ );
        VT(lf, 11)( lf, str( L"EmptyHidden" ), 1 /* Hidden */ );
        VT(lf, 34)( lf, str( L"Ints" ), 3, ints );
        VT(lf, 82)( lf, str( L"Strings" ), 2, strs );
        VT(lf, 16)( lf, str( L"Bytes" ), 3, bin );
        VT(lf, 17)( lf, str( L"Binary" ), 3, bin, 1 /* Hidden */ );
        VT(lf, 88)( lf, str( L"Guids" ), 2, guids );
        VT(lf, 76)( lf, str( L"Bools" ), 2, bools );
        ((add_single_t)VT(lf, 55))( lf, str( L"Single" ), 0.25f );
        VT(lf, 91)( lf, str( L"DateTime" ), dt );
        VT(lf, 97)( lf, str( L"TimeSpan" ), ts );
        VT(lf, 103)( lf, str( L"Point" ), pt );
        VT(lf, 109)( lf, str( L"Size" ), sz );
        VT(lf, 115)( lf, str( L"Rect" ), rc );
        VT(lf, 70)( lf, str( L"Chars" ), 2, L"ab" );
        VT(opt_factory, 6)( opt_factory, (INT64)0x20, &opts );
        VT(opts, 9)( opts, (INT32)0x0abcdef );
        VT(opts, 11)( opts, (INT16)7 );
        VT(opts, 13)( opts, 6 /* Reply */ );
        VT(opts, 15)( opts, option_activity );
        VT(opts, 17)( opts, option_related );
        VT(target, 12)( target, str( L"allFields" ), lf, 2 /* Warning */, opts );

        /* formats on other types */
        {
            void *f3 = NULL, *lf3 = NULL;
            PAIR pts[2] = { { 1.0f, 2.0f }, { 3.0f, 4.0f } };
            UINT32 u32s[2] = { 1, 2 };
            pRoActivateInstance( str( L"Windows.Foundation.Diagnostics.LoggingFields" ), &f3 );
            VT(f3, 0)( f3, &IID_ILoggingFields, &lf3 );
            VT(lf3, 32)( lf3, str( L"Int32Hex" ), (INT32)-1, 4 );
            VT(lf3, 50)( lf3, str( L"UInt64Hex" ), (UINT64)0x123456789ull, 4 );
            VT(lf3, 44)( lf3, str( L"Int64FileTime" ), (INT64)0x01d0000000000000ll, 16 );
            VT(lf3, 14)( lf3, str( L"UInt8Hex" ), (BYTE)0xab, 4 );
            VT(lf3, 14)( lf3, str( L"UInt8String" ), (BYTE)'A', 2 );
            VT(lf3, 74)( lf3, str( L"BoolHidden" ), (boolean)1, 1 );
            VT(lf3, 80)( lf3, str( L"Json" ), str( L"{}" ), 12 );
            VT(lf3, 86)( lf3, str( L"GuidHidden" ), option_activity, 1 );
            VT(lf3, 41)( lf3, str( L"UInt32ArrayHex" ), 2, u32s, 4 );
            VT(lf3, 39)( lf3, str( L"UInt32HexTags" ), (UINT32)5, 4, (INT32)0x9 );
            VT(lf3, 33)( lf3, str( L"Int32Tags" ), (INT32)5, 0, (INT32)0x9 );
            VT(lf3, 106)( lf3, str( L"Points" ), 2, pts );
            VT(lf3, 104)( lf3, str( L"PointHidden" ), pts[0], 1 );
            VT(lf3, 8)( lf3, str( L"TaggedStruct" ), (INT32)0x4 );
            VT(lf3, 31)( lf3, str( L"A" ), (INT32)1 );
            VT(lf3, 9)( lf3 );
            VT(lf3, 7)( lf3, str( L"Open" ) );
            VT(lf3, 31)( lf3, str( L"B" ), (INT32)2 );
            VT(target, 11)( target, str( L"formats" ), lf3, 1 );
        }

        /* an activity: start, an event in it, stop; another stopped by its release */
        hr = VT(target, 15)( target, str( L"act" ), lf, 1, &activity );
        printf( "StartActivity=%#lx\n", hr );
        if (activity)
        {
            VT(activity, 7)( activity, &activity_ids[activity_count++] );
            VT(activity, 0)( activity, &IID_ILoggingTarget, &act_target );
            VT(act_target, 11)( act_target, str( L"inActivity" ), NULL, 1 );
            hr = VT(act_target, 15)( act_target, str( L"nested" ), NULL, 1, &activity_b );
            if (activity_b)
            {
                VT(activity_b, 7)( activity_b, &activity_ids[activity_count++] );
                VT(activity_b, 2)( activity_b );
            }
            VT(activity, 0)( activity, &IID_ILoggingActivity2, &activity2 );
            hr = VT(activity2, 7)( activity2, str( L"actStop" ) );
            printf( "StopActivity=%#lx\n", hr );
            hr = VT(activity2, 7)( activity2, str( L"actStop" ) );
            printf( "StopAgain=%#lx\n", hr );
        }
        /* Close stops an activity; options on a start */
        activity = NULL;
        hr = VT(target, 16)( target, str( L"closed" ), NULL, 1, opts, &activity );
        printf( "StartWithOptions=%#lx\n", hr );
        if (activity)
        {
            void *closable = NULL;
            static const GUID IID_IClosable = {0x30d5a829, 0x7fa4, 0x4026, {0x83,0xbb,0xd7,0x5b,0xae,0x4e,0xa9,0x9e}};
            VT(activity, 7)( activity, &activity_ids[activity_count++] );
            VT(activity, 0)( activity, &IID_IClosable, &closable );
            hr = closable ? VT(closable, 6)( closable ) : E_NOINTERFACE;
            printf( "Close=%#lx\n", hr );
        }
    }

    /* the running session's file can be read and renamed; the session goes on writing to it */
    {
        WCHAR held[MAX_PATH], moved[MAX_PATH];
        HANDLE h;
        swprintf( held, MAX_PATH, L"%ls\\probe_1.etl", dir );
        swprintf( moved, MAX_PATH, L"%ls\\moved.etl", dir );
        h = CreateFileW( held, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, 0, NULL );
        printf( "Running.Read=%d\n", h != INVALID_HANDLE_VALUE );
        if (h != INVALID_HANDLE_VALUE) CloseHandle( h );
        ret = MoveFileW( held, moved ) ? 0 : GetLastError();
        printf( "Running.Rename=%lu\n", ret );
        VT(channel, 10)( channel, str( L"after rename" ), 2 );
    }

    ret = EnableTraceEx2( session, &channel_id, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, 0, NULL );
    printf( "Disable=%lu\n", ret );
    enabled = 1;
    VT(channel, 7)( channel, &enabled );
    printf( "Disabled.Enabled=%d\n", enabled );
    Sleep( 200 );
    printf( "Disabled.EnabledCalls=%ld\n", enabled_calls );
    VT(channel, 10)( channel, str( L"after disable" ), 3 );

    ret = ControlTraceW( session, NULL, props, EVENT_TRACE_CONTROL_STOP );
    printf( "Stop=%lu\n", ret );

    /* the file the session wrote: %d is the file's number */
    swprintf( pattern, MAX_PATH, L"%ls\\*.etl", dir );
    found[0] = 0;
    if ((find = FindFirstFileW( pattern, &fd )) != INVALID_HANDLE_VALUE)
    {
        int files = 0;
        printf( "File=%ls\n", fd.cFileName );
        swprintf( found, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName );
        do files++; while (FindNextFileW( find, &fd ));
        FindClose( find );
        printf( "Files=%d\n", files );
    }
    if (!found[0]) return 1;

    log.LogFileName = found;
    log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = on_event;
    reader = OpenTraceW( &log );
    printf( "OpenTrace=%d\n", reader != INVALID_PROCESSTRACE_HANDLE );
    if (reader != INVALID_PROCESSTRACE_HANDLE)
    {
        ret = ProcessTrace( &reader, 1, NULL, NULL );
        printf( "ProcessTrace=%lu\n", ret );
        CloseTrace( reader );
    }
    printf( "HeaderEvents=%d\n", header_events > 0 );
    printf( "Events=%d\n", events );
    printf( "Done=1\n" );
    return 0;
}
