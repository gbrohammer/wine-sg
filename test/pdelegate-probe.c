/* A specialized parameterized delegate crosses apartments with its own IID.
 *
 * An IAsyncOperation<String> of the multithreaded apartment is called from a
 * single-threaded apartment: GetResults, then put_Completed with a handler of
 * that apartment (not agile, so it is marshaled). The proxy must marshal the
 * handler as AsyncOperationCompletedHandler<String>
 * {b79a741f-7fb5-50ae-9e99-911201ec3d41}, the specialization's IID; the
 * template's PIID {fcdcf02c-e5d8-4478-915a-4d90b74b83a5} is implemented by
 * nothing, so the QueryInterface for it fails with E_NOINTERFACE.
 *
 * Prints one "Name=value" line per check.
 */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

typedef void *HSTRV;
typedef HRESULT (WINAPI *create_string_t)( const WCHAR *, UINT32, HSTRV * );
typedef const WCHAR *(WINAPI *raw_buffer_t)( HSTRV, UINT32 * );
typedef HRESULT (WINAPI *delete_string_t)( HSTRV );
static create_string_t pWindowsCreateString;
static raw_buffer_t pWindowsGetStringRawBuffer;
static delete_string_t pWindowsDeleteString;

static const GUID IID_IInspectable_ = {0xaf86e2e0, 0xb12d, 0x4c6a, {0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90}};
static const GUID IID_op = {0x3e1fe603, 0xf897, 0x5263, {0xb3, 0x28, 0x08, 0x06, 0x42, 0x6b, 0x8a, 0x79}};
static const GUID IID_handler = {0xb79a741f, 0x7fb5, 0x50ae, {0x9e, 0x99, 0x91, 0x12, 0x01, 0xec, 0x3d, 0x41}};
static const GUID IID_handler_template = {0xfcdcf02c, 0xe5d8, 0x4478, {0x91, 0x5a, 0x4d, 0x90, 0xb7, 0x4b, 0x83, 0xa5}};

typedef struct op op;
typedef struct handler handler;

struct op_vtbl
{
    HRESULT (WINAPI *QueryInterface)( op *, REFIID, void ** );
    ULONG (WINAPI *AddRef)( op * );
    ULONG (WINAPI *Release)( op * );
    HRESULT (WINAPI *GetIids)( op *, ULONG *, IID ** );
    HRESULT (WINAPI *GetRuntimeClassName)( op *, HSTRV * );
    HRESULT (WINAPI *GetTrustLevel)( op *, int * );
    HRESULT (WINAPI *put_Completed)( op *, handler * );
    HRESULT (WINAPI *get_Completed)( op *, handler ** );
    HRESULT (WINAPI *GetResults)( op *, HSTRV * );
};
struct op { const struct op_vtbl *vtbl; };

struct handler_vtbl
{
    HRESULT (WINAPI *QueryInterface)( handler *, REFIID, void ** );
    ULONG (WINAPI *AddRef)( handler * );
    ULONG (WINAPI *Release)( handler * );
    HRESULT (WINAPI *Invoke)( handler *, op *, int );
};
struct handler { const struct handler_vtbl *vtbl; };

/* the operation, already completed with "result" */
static HRESULT WINAPI op_QueryInterface( op *iface, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable_ ) || IsEqualGUID( iid, &IID_op ))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI op_AddRef( op *iface ) { return 2; }
static ULONG WINAPI op_Release( op *iface ) { return 1; }
static HRESULT WINAPI op_GetIids( op *iface, ULONG *count, IID **iids ) { return E_NOTIMPL; }
static HRESULT WINAPI op_GetRuntimeClassName( op *iface, HSTRV *name ) { return E_NOTIMPL; }
static HRESULT WINAPI op_GetTrustLevel( op *iface, int *level ) { return E_NOTIMPL; }
static HRESULT WINAPI op_put_Completed( op *iface, handler *h )
{
    /* completed already: the handler is called at once */
    return h->vtbl->Invoke( h, iface, 1 /* Completed */ );
}
static HRESULT WINAPI op_get_Completed( op *iface, handler **h ) { *h = NULL; return S_OK; }
static HRESULT WINAPI op_GetResults( op *iface, HSTRV *result ) { return pWindowsCreateString( L"result", 6, result ); }
static const struct op_vtbl op_vtbl =
{
    op_QueryInterface, op_AddRef, op_Release, op_GetIids, op_GetRuntimeClassName, op_GetTrustLevel,
    op_put_Completed, op_get_Completed, op_GetResults,
};
static op the_op = { &op_vtbl };

/* the handler, in the calling apartment */
static LONG handler_calls, handler_status = -1, template_qis;
static HRESULT WINAPI handler_QueryInterface( handler *iface, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_handler_template )) InterlockedIncrement( &template_qis );
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_handler ))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI handler_AddRef( handler *iface ) { return 2; }
static ULONG WINAPI handler_Release( handler *iface ) { return 1; }
static HRESULT WINAPI handler_Invoke( handler *iface, op *o, int status )
{
    InterlockedIncrement( &handler_calls );
    handler_status = status;
    return S_OK;
}
static const struct handler_vtbl handler_vtbl = { handler_QueryInterface, handler_AddRef, handler_Release, handler_Invoke };
static handler the_handler = { &handler_vtbl };

static DWORD WINAPI caller( void *stream )
{
    op *proxy = NULL;
    HSTRV result = NULL;
    HRESULT hr;

    CoInitializeEx( NULL, COINIT_APARTMENTTHREADED );
    hr = CoUnmarshalInterface( stream, &IID_op, (void **)&proxy );
    printf( "Unmarshal=%#lx\n", hr );
    if (hr == S_OK)
    {
        printf( "IsProxy=%d\n", proxy != &the_op );
        hr = proxy->vtbl->GetResults( proxy, &result );
        printf( "GetResults=%#lx\n", hr );
        printf( "Result=%ls\n", hr == S_OK ? pWindowsGetStringRawBuffer( result, NULL ) : L"" );
        if (result) pWindowsDeleteString( result );
        hr = proxy->vtbl->put_Completed( proxy, &the_handler );
        printf( "PutCompleted=%#lx\n", hr );
        printf( "HandlerCalls=%ld\n", handler_calls );
        printf( "HandlerStatus=%ld\n", handler_status );
        printf( "TemplateQI=%ld\n", template_qis );
        proxy->vtbl->Release( proxy );
    }
    CoUninitialize();
    return 0;
}

int main( void )
{
    HMODULE combase = LoadLibraryW( L"combase.dll" );
    LARGE_INTEGER zero = {{0}};
    IStream *stream;
    HANDLE thread;
    HRESULT hr;

    setvbuf( stdout, NULL, _IONBF, 0 );
    pWindowsCreateString = (create_string_t)GetProcAddress( combase, "WindowsCreateString" );
    pWindowsGetStringRawBuffer = (raw_buffer_t)GetProcAddress( combase, "WindowsGetStringRawBuffer" );
    pWindowsDeleteString = (delete_string_t)GetProcAddress( combase, "WindowsDeleteString" );

    CoInitializeEx( NULL, COINIT_MULTITHREADED );
    CreateStreamOnHGlobal( NULL, TRUE, &stream );
    hr = CoMarshalInterface( stream, &IID_op, (IUnknown *)&the_op, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL );
    printf( "Marshal=%#lx\n", hr );
    if (hr == S_OK)
    {
        IStream_Seek( stream, zero, STREAM_SEEK_SET, NULL );
        thread = CreateThread( NULL, 0, caller, stream, 0, NULL );
        printf( "Finished=%d\n", !WaitForSingleObject( thread, 10000 ) );
        CloseHandle( thread );
    }
    IStream_Release( stream );
    CoUninitialize();
    printf( "Done=1\n" );
    return 0;
}
