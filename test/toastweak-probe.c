/* Which interfaces the toast notification objects answer, and their weak references:
 * IWeakReferenceSource gives a weak reference that resolves to the object while it
 * lives and to NULL after its last release (C++/WinRT's make_weak and auto-revoking
 * event handlers rely on it, without checking the QueryInterface).
 * Prints one line per check; the gate compares them with Windows'. */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <winstring.h>
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

typedef HRESULT (WINAPI *create_string_t)( const WCHAR *, UINT32, HSTRING * );
typedef HRESULT (WINAPI *get_factory_t)( HSTRING, const IID *, void ** );
typedef HRESULT (WINAPI *activate_t)( HSTRING, void ** );
typedef HRESULT (WINAPI *ro_init_t)( int );
static create_string_t pWindowsCreateString;
static get_factory_t pRoGetActivationFactory;
static activate_t pRoActivateInstance;

#define VT(obj, n) (((HRESULT (WINAPI **)())(*(void ***)(obj)))[n])

static HSTRING str( const WCHAR *s )
{
    HSTRING h = NULL;
    pWindowsCreateString( s, wcslen( s ), &h );
    return h;
}

static const GUID IID_IUnknown_ = {0x00000000,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID IID_IWeakReferenceSource_ = {0x00000038,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID IID_IAgileObject_ = {0x94ea2b94,0xe9cc,0x49e0,{0xc0,0xff,0xee,0x64,0xca,0x8f,0x5b,0x90}};
static const GUID IID_IMarshal_ = {0x00000003,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID IID_IXmlDocumentIO_ = {0x6cd0e74e,0xee65,0x4489,{0x9e,0xbf,0xca,0x43,0xe8,0x7b,0xa6,0x37}};
static const GUID IID_IToastNotificationFactory_ = {0x04124b20,0x82c6,0x4229,{0xb1,0x09,0xfd,0x9e,0xd4,0x66,0x2b,0x53}};
static const GUID IID_IScheduledToastNotificationFactory_ = {0xe7bed191,0x0bb9,0x4189,{0x83,0x94,0x31,0x76,0x1b,0x47,0x6f,0xd7}};
static const GUID IID_IToastNotificationManagerStatics_ = {0x50ac103f,0xd235,0x4598,{0xbb,0xef,0x98,0xfe,0x4d,0x1a,0x3a,0xd4}};
static const GUID IID_IToastNotificationManagerStatics2_ = {0x7ab93c52,0x0e48,0x4750,{0xba,0x9d,0x1a,0x41,0x13,0x98,0x18,0x47}};

static const struct { const char *name; GUID iid; } iids[] =
{
    { "IWeakReferenceSource", {0x00000038,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}} },
    { "IAgileObject", {0x94ea2b94,0xe9cc,0x49e0,{0xc0,0xff,0xee,0x64,0xca,0x8f,0x5b,0x90}} },
    { "IMarshal", {0x00000003,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}} },
    { "IToastNotification", {0x997e2675,0x059e,0x4e60,{0x8b,0x06,0x17,0x60,0x91,0x7c,0x8b,0x80}} },
    { "IToastNotification2", {0x9dfb9fd1,0x143a,0x490e,{0x90,0xbf,0xb9,0xfb,0xa7,0x13,0x2d,0xe7}} },
    { "IToastNotification3", {0x31e8aed8,0x8141,0x4f99,{0xbc,0x0a,0xc4,0xed,0x21,0x29,0x7d,0x77}} },
    { "IToastNotification4", {0x15154935,0x28ea,0x4727,{0x88,0xe9,0xc5,0x86,0x80,0xe2,0xd1,0x18}} },
    { "IToastNotification6", {0x43ebfe53,0x89ae,0x5c1e,{0xa2,0x79,0x3a,0xec,0xfe,0x9b,0x6f,0x54}} },
    { "IScheduledToastNotification", {0x79f577f8,0x0de7,0x48cd,{0x97,0x40,0x9b,0x37,0x04,0x90,0xc8,0x38}} },
    { "IScheduledToastNotification2", {0xa66ea09c,0x31b4,0x43b0,{0xb5,0xdd,0x7a,0x40,0xe8,0x53,0x63,0xb1}} },
    { "IScheduledToastNotification3", {0x98429e8b,0xbd32,0x4a3b,{0x9d,0x15,0x22,0xae,0xa4,0x94,0x62,0xa1}} },
    { "IScheduledToastNotification4", {0x1d4761fd,0xbdef,0x4e4a,{0x96,0xbe,0x01,0x01,0x36,0x9b,0x58,0xd2}} },
    { "IToastNotifier", {0x75927b93,0x03f3,0x41ec,{0x91,0xd3,0x6e,0x5b,0xac,0x1b,0x38,0xe7}} },
    { "IToastNotifier2", {0x354389c6,0x7c01,0x4bd5,{0x9c,0x20,0x60,0x43,0x40,0xcd,0x2b,0x74}} },
    { "IToastNotifier3", {0xae75a04a,0x3b0c,0x51ad,{0xb7,0xe8,0xb0,0x8a,0xb6,0x05,0x25,0x49}} },
    { "IToastNotificationHistory", {0x5caddc63,0x01d3,0x4c97,{0x98,0x6f,0x05,0x33,0x48,0x3f,0xee,0x14}} },
    { "IToastNotificationHistory2", {0x3bc3d253,0x2f31,0x4092,{0x91,0x29,0x8a,0xd5,0xab,0xf0,0x67,0xda}} },
    { "IXmlDocument", {0xf7f3a506,0x1e87,0x42d6,{0xbc,0xfb,0xb8,0xc8,0x09,0xfa,0x54,0x94}} },
};

/* every interface asked of the object, then the weak reference's behaviour */
static void check( const char *name, IUnknown *obj )
{
    IUnknown *unk, *weak = NULL, *resolved = NULL, *again = NULL;
    unsigned int i;
    HRESULT hr;

    printf( "%s.Created=%d\n", name, obj != NULL );
    if (!obj) return;
    for (i = 0; i < ARRAY_SIZE(iids); i++)
    {
        unk = NULL;
        hr = IUnknown_QueryInterface( obj, &iids[i].iid, (void **)&unk );
        printf( "%s.%s=%d\n", name, iids[i].name, hr == S_OK && unk );
        if (unk) IUnknown_Release( unk );
    }
    if (FAILED(IUnknown_QueryInterface( obj, &IID_IWeakReferenceSource_, (void **)&unk ))) return;
    hr = VT(unk, 3)( unk, &weak );  /* GetWeakReference */
    IUnknown_Release( unk );
    printf( "%s.GetWeakReference=%#lx\n", name, hr );
    if (!weak) return;
    hr = VT(weak, 3)( weak, &IID_IUnknown_, &resolved );  /* Resolve */
    IUnknown_QueryInterface( obj, &IID_IUnknown_, (void **)&again );
    IUnknown_Release( again );
    printf( "%s.ResolveAlive=%#lx same=%d\n", name, hr, resolved == again );
    if (resolved) IUnknown_Release( resolved );
    resolved = NULL;
    hr = VT(weak, 3)( weak, &IID_IAgileObject_, &resolved );
    printf( "%s.ResolveAgile=%#lx got=%d\n", name, hr, resolved != NULL );
    if (resolved) IUnknown_Release( resolved );
    resolved = (IUnknown *)1;
    printf( "%s.LastRelease=%lu\n", name, IUnknown_Release( obj ) );
    hr = VT(weak, 3)( weak, &IID_IUnknown_, &resolved );
    printf( "%s.ResolveGone=%#lx got=%d\n", name, hr, resolved != NULL );
    IUnknown_Release( weak );
}

int main( void )
{
    HMODULE combase = LoadLibraryW( L"combase.dll" );
    void *doc = NULL, *io = NULL, *factory = NULL, *sfactory = NULL, *statics = NULL, *statics2 = NULL;
    void *toast = NULL, *scheduled = NULL, *notifier = NULL, *history = NULL;
    INT64 when = 0;
    HRESULT hr;

    setvbuf( stdout, NULL, _IONBF, 0 );
    pWindowsCreateString = (create_string_t)GetProcAddress( combase, "WindowsCreateString" );
    pRoGetActivationFactory = (get_factory_t)GetProcAddress( combase, "RoGetActivationFactory" );
    pRoActivateInstance = (activate_t)GetProcAddress( combase, "RoActivateInstance" );
    ((ro_init_t)GetProcAddress( combase, "RoInitialize" ))( 1 );

    hr = pRoActivateInstance( str( L"Windows.Data.Xml.Dom.XmlDocument" ), &doc );
    printf( "XmlDocument=%#lx\n", hr );
    if (!doc) return 1;
    IUnknown_QueryInterface( (IUnknown *)doc, &IID_IXmlDocumentIO_, &io );
    hr = VT(io, 6)( io, str( L"<toast><visual><binding template=\"ToastGeneric\"><text>probe</text></binding></visual></toast>" ) );
    printf( "LoadXml=%#lx\n", hr );

    hr = pRoGetActivationFactory( str( L"Windows.UI.Notifications.ToastNotification" ), &IID_IToastNotificationFactory_, &factory );
    printf( "ToastFactory=%#lx\n", hr );
    if (factory) VT(factory, 6)( factory, doc, &toast );
    hr = pRoGetActivationFactory( str( L"Windows.UI.Notifications.ScheduledToastNotification" ), &IID_IScheduledToastNotificationFactory_, &sfactory );
    printf( "ScheduledFactory=%#lx\n", hr );
    GetSystemTimeAsFileTime( (FILETIME *)&when );
    when += 3600ll * 10000000;
    if (sfactory) VT(sfactory, 6)( sfactory, doc, when, &scheduled );
    hr = pRoGetActivationFactory( str( L"Windows.UI.Notifications.ToastNotificationManager" ), &IID_IToastNotificationManagerStatics_, &statics );
    printf( "ManagerStatics=%#lx\n", hr );
    if (statics) VT(statics, 7)( statics, str( L"Probe.ToastWeak" ), &notifier );
    hr = pRoGetActivationFactory( str( L"Windows.UI.Notifications.ToastNotificationManager" ), &IID_IToastNotificationManagerStatics2_, &statics2 );
    if (statics2) VT(statics2, 6)( statics2, &history );

    check( "Toast", toast );
    check( "Scheduled", scheduled );
    check( "Notifier", notifier );
    check( "History", history );
    IUnknown_Release( (IUnknown *)io );
    check( "Xml", doc );
    printf( "Done=1\n" );
    return 0;
}
