/* A certificate's key given as CERT_KEY_PROV_HANDLE_PROP_ID, by value and by pointer, with and
 * without CERT_KEY_PROV_INFO: what is read back, whether schannel and CryptAcquireCertificatePrivateKey
 * find the key, and what a saved store or a stored certificate keeps of it. Each step is its own process. */
#define SECURITY_WIN32
#include <windows.h>
#include <wincrypt.h>
#include <security.h>
#include <schannel.h>
#include <stdio.h>
#define NAME "sg-certkey-probe"
static const char *hname( ULONG_PTR h, HCRYPTPROV prov ) { return h == prov ? "the handle" : !h ? "0" : h == 0x12345678 ? "the junk" : "something else"; }
static LONG CALLBACK veh( EXCEPTION_POINTERS *p )
{
    if (p->ExceptionRecord->ExceptionCode == STATUS_ACCESS_VIOLATION) { printf( "  access violation\n" ); ExitProcess( 0 ); }
    return EXCEPTION_CONTINUE_SEARCH;
}
static HCRYPTPROV prov;
static BOOL bad_handle;   /* what schannel says about a handle that is none is not compared */
static const CERT_CONTEXT *make( void )
{
    BYTE name[128]; CERT_NAME_BLOB subject = { sizeof(name), name }; HCRYPTKEY key; const CERT_CONTEXT *cert, *bare;
    CRYPT_KEY_PROV_INFO info = { (WCHAR *)L"" NAME, NULL, PROV_RSA_FULL, 0, 0, NULL, AT_KEYEXCHANGE };
    if (!CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, 0 ))
    {
        CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, CRYPT_NEWKEYSET );
        CryptGenKey( prov, AT_KEYEXCHANGE, 0x04000000, &key ); CryptDestroyKey( key );
        CryptReleaseContext( prov, 0 ); CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, 0 );
    }
    CertStrToNameA( X509_ASN_ENCODING, "CN=" NAME, CERT_X500_NAME_STR, NULL, name, &subject.cbData, NULL );
    cert = CertCreateSelfSignCertificate( prov, &subject, 0, &info, NULL, NULL, NULL, NULL );
    if (!cert) { printf( "no certificate %08lx\n", GetLastError() ); ExitProcess( 1 ); }
    bare = CertCreateCertificateContext( X509_ASN_ENCODING, cert->pbCertEncoded, cert->cbCertEncoded );
    CertFreeCertificateContext( cert );
    return bare;
}
static void show( const CERT_CONTEXT *cert )
{
    CERT_KEY_CONTEXT ctx = { 0 }; HCRYPTPROV h = 0; DWORD size = sizeof(ctx), spec = 0; BOOL ret, release = FALSE; HCRYPTPROV_OR_NCRYPT_KEY_HANDLE got = 0;
    SCHANNEL_CRED cred = { SCHANNEL_CRED_VERSION }; CredHandle handle; SECURITY_STATUS status;
    ret = CertGetCertificateContextProperty( cert, CERT_KEY_CONTEXT_PROP_ID, &ctx, &size );
    if (ret) printf( "  context: %s, spec %lu\n", hname( ctx.hCryptProv, prov ), ctx.dwKeySpec ); else printf( "  context: none %08lx\n", GetLastError() );
    size = sizeof(h); ret = CertGetCertificateContextProperty( cert, CERT_KEY_PROV_HANDLE_PROP_ID, &h, &size );
    printf( "  handle: %s\n", ret ? hname( h, prov ) : "none" );
    SetLastError( 0 ); ret = CryptAcquireCertificatePrivateKey( cert, 0, NULL, &got, &spec, &release );
    printf( "  acquire: %d %08lx %s spec %lu release %d\n", ret, ret ? 0 : GetLastError(), ret ? hname( got, prov ) : "-", spec, release );
    SetLastError( 0 ); got = 0; ret = CryptAcquireCertificatePrivateKey( cert, CRYPT_ACQUIRE_COMPARE_KEY_FLAG, NULL, &got, &spec, &release );
    printf( "  acquire, compared: %d %08lx %s\n", ret, ret ? 0 : GetLastError(), ret ? hname( got, prov ) : "-" );
    if (bad_handle) return;
    cred.cCreds = 1; cred.paCred = &cert; cred.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;
    status = AcquireCredentialsHandleA( NULL, (char *)UNISP_NAME_A, SECPKG_CRED_OUTBOUND, NULL, &cred, NULL, NULL, &handle, NULL );
    printf( "  schannel: %08lx\n", status );
}
static void run( int mode )
{
    static const char *const what[] = { "handle by value", "handle by pointer", "container named, then handle by value", "container named, then junk by pointer",
        "junk by pointer alone", "context without a key specification, container named", "context saved to a file store", "named and context, in a system store",
        "a certificate with bytes after it",
        "the container has another key by now" };
    const CERT_CONTEXT *cert = make(), *got = NULL; ULONG_PTR junk = 0x12345678; BOOL ret = TRUE;
    CRYPT_KEY_PROV_INFO info = { (WCHAR *)L"" NAME, NULL, PROV_RSA_FULL, 0, 0, NULL, AT_KEYEXCHANGE };
    CERT_KEY_CONTEXT ctx = { sizeof(ctx) };
    ctx.hCryptProv = prov; ctx.dwKeySpec = AT_KEYEXCHANGE;
    printf( "%s\n", what[mode] );
    bad_handle = mode == 1 || mode == 4 || mode == 6;
    if (mode == 8)
    {
        BYTE *buf = malloc( cert->cbCertEncoded + 3 ); DWORD len = cert->cbCertEncoded, size = 20, size2 = 20; BYTE h1[20], h2[20];
        HCERTSTORE mem = CertOpenStore( CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL ); const CERT_CONTEXT *added = NULL;
        memcpy( buf, cert->pbCertEncoded, len ); memset( buf + len, 0, 3 );
        got = CertCreateCertificateContext( X509_ASN_ENCODING, buf, len + 3 );
        printf( "  created %d, length %+d\n", got != NULL, got ? (int)(got->cbCertEncoded - len) : 0 );
        ret = CertAddEncodedCertificateToStore( mem, X509_ASN_ENCODING, buf, len + 3, CERT_STORE_ADD_ALWAYS, &added );
        printf( "  added %d, length %+d\n", ret, added ? (int)(added->cbCertEncoded - len) : 0 );
        {
            static const BYTE bytes[] = { 0x30,0x2c,0x30,0x02,0x06,0x00,0x30,0x15,0x31,0x13,0x30,0x11,0x06,0x03,0x55,0x04,0x03,0x13,0x0a,0x4a,0x75,0x61,0x6e,0x20,0x4c,0x61,0x6e,0x67,0x00,0x18,0x0f,0x31,0x36,0x30,0x31,0x30,0x31,0x30,0x31,0x30,0x30,0x30,0x30,0x30,0x30,0x5a,0,0,0 };
            const CRL_CONTEXT *crl = CertCreateCRLContext( X509_ASN_ENCODING, bytes, sizeof(bytes) );
            printf( "  CRL created %d, length %+d\n", crl != NULL, crl ? (int)(crl->cbCrlEncoded - (sizeof(bytes) - 3)) : 0 );
        }
        if (!got) return;
        CertGetCertificateContextProperty( cert, CERT_HASH_PROP_ID, h1, &size ); CertGetCertificateContextProperty( got, CERT_HASH_PROP_ID, h2, &size2 );
        printf( "  same hash %d\n", !memcmp( h1, h2, 20 ) );
        CertSetCertificateContextProperty( got, CERT_KEY_PROV_INFO_PROP_ID, 0, &info );
        show( got ); return;
    }
    if (mode == 2 || mode == 3 || mode == 5 || mode == 7) CertSetCertificateContextProperty( cert, CERT_KEY_PROV_INFO_PROP_ID, 0, &info );
    if (mode == 0 || mode == 2) ret = CertSetCertificateContextProperty( cert, CERT_KEY_PROV_HANDLE_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, (void *)prov );
    if (mode == 1) ret = CertSetCertificateContextProperty( cert, CERT_KEY_PROV_HANDLE_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, &prov );
    if (mode == 3 || mode == 4) ret = CertSetCertificateContextProperty( cert, CERT_KEY_PROV_HANDLE_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, &junk );
    if (mode == 5) { ctx.dwKeySpec = 0; ret = CertSetCertificateContextProperty( cert, CERT_KEY_CONTEXT_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, &ctx ); }
    if (mode == 6 || mode == 7) ret = CertSetCertificateContextProperty( cert, CERT_KEY_CONTEXT_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, &ctx );
    printf( "  set: %d\n", ret );
    if (mode == 9)
    {
        HCRYPTKEY key;
        CertSetCertificateContextProperty( cert, CERT_KEY_PROV_INFO_PROP_ID, 0, &info );
        CryptGenKey( prov, AT_KEYEXCHANGE, 0x04000000, &key ); CryptDestroyKey( key );
    }
    if (mode < 6 || mode == 9) { show( cert ); return; }
    if (mode == 6)
    {
        HCERTSTORE mem = CertOpenStore( CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL ), again; CRYPT_DATA_BLOB blob = { 0 };
        CertAddCertificateContextToStore( mem, cert, CERT_STORE_ADD_ALWAYS, NULL );
        CertSaveStore( mem, 0, CERT_STORE_SAVE_AS_STORE, CERT_STORE_SAVE_TO_MEMORY, &blob, 0 ); blob.pbData = malloc( blob.cbData );
        CertSaveStore( mem, 0, CERT_STORE_SAVE_AS_STORE, CERT_STORE_SAVE_TO_MEMORY, &blob, 0 );
        again = CertOpenStore( CERT_STORE_PROV_SERIALIZED, X509_ASN_ENCODING, 0, 0, &blob );
        got = CertEnumCertificatesInStore( again, NULL );
    }
    else
    {
        HCERTSTORE my = CertOpenStore( CERT_STORE_PROV_SYSTEM_A, 0, 0, CERT_SYSTEM_STORE_CURRENT_USER, NAME );
        CertAddCertificateContextToStore( my, cert, CERT_STORE_ADD_ALWAYS, NULL ); CertCloseStore( my, 0 );
        my = CertOpenStore( CERT_STORE_PROV_SYSTEM_A, 0, 0, CERT_SYSTEM_STORE_CURRENT_USER, NAME );
        got = CertEnumCertificatesInStore( my, NULL );
        if (got) CertDeleteCertificateFromStore( CertDuplicateCertificateContext( got ) );
        CertUnregisterSystemStore( L"" NAME, CERT_SYSTEM_STORE_CURRENT_USER | CERT_STORE_DELETE_FLAG );
    }
    if (got) show( got ); else printf( "  nothing kept\n" );
}
int main( int argc, char **argv )
{
    int i; char cmd[MAX_PATH + 20]; HCRYPTPROV p;
    setvbuf( stdout, NULL, _IONBF, 0 );
    if (argc > 1) { AddVectoredExceptionHandler( 1, veh ); run( atoi( argv[1] ) ); return 0; }
    CryptAcquireContextA( &p, NAME, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET );
    for (i = 0; i < 10; i++)
    {
        STARTUPINFOA si = { sizeof(si) }; PROCESS_INFORMATION pi;
        sprintf( cmd, "\"%s\" %d", argv[0], i );
        if (!CreateProcessA( NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi )) return 1;
        WaitForSingleObject( pi.hProcess, 10000 );
    }
    CryptAcquireContextA( &p, NAME, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET );
    return 0;
}
