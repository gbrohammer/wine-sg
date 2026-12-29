/* When a key made in a named key container can be used elsewhere: by another process, by another
 * handle, and by schannel for a client certificate, while the container is still open; and what
 * closing an older handle does to the container. Prints one line per question. */
#define SECURITY_WIN32
#include <windows.h>
#include <wincrypt.h>
#include <security.h>
#include <schannel.h>
#include <stdio.h>
#define NAME "sg-keystore-probe"

static DWORD modulus( HCRYPTPROV prov, DWORD spec )   /* a checksum of the public key, 0 without a key */
{
    BYTE buf[2048]; DWORD len = sizeof(buf), i, sum = 0; HCRYPTKEY key;
    if (!CryptGetUserKey( prov, spec, &key )) return 0;
    if (CryptExportKey( key, 0, PUBLICKEYBLOB, 0, buf, &len )) for (i = 20; i < len; i++) sum = sum * 31 + buf[i];
    CryptDestroyKey( key );
    return sum | 1;
}
static DWORD other_handle( DWORD spec, DWORD *err )
{
    HCRYPTPROV prov; DWORD ret = 0;
    *err = 0;
    if (!CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, 0 )) { *err = GetLastError(); return 0; }
    if (!(ret = modulus( prov, spec ))) *err = GetLastError();
    CryptReleaseContext( prov, 0 );
    return ret;
}
static DWORD other_process( const char *exe, const char *what )
{
    char cmd[MAX_PATH + 40]; STARTUPINFOA si = { sizeof(si) }; PROCESS_INFORMATION pi; DWORD code = 0;
    sprintf( cmd, "\"%s\" %s", exe, what );
    if (!CreateProcessA( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi )) return 0;
    WaitForSingleObject( pi.hProcess, 10000 ); GetExitCodeProcess( pi.hProcess, &code );
    CloseHandle( pi.hProcess ); CloseHandle( pi.hThread );
    return code;
}
static const char *exportable( DWORD spec )
{
    HCRYPTPROV prov; HCRYPTKEY key; DWORD len = 0; static char buf[40];
    if (!CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, 0 )) return "no container";
    if (!CryptGetUserKey( prov, spec, &key )) { CryptReleaseContext( prov, 0 ); return "no key"; }
    if (CryptExportKey( key, 0, PRIVATEKEYBLOB, 0, NULL, &len )) strcpy( buf, "yes" );
    else sprintf( buf, "no %08lx", GetLastError() );
    CryptDestroyKey( key ); CryptReleaseContext( prov, 0 );
    return buf;
}
static void credentials( const char *what, DWORD spec, BOOL context, HCRYPTPROV prov )
{
    static WCHAR nameW[] = L"" NAME; BYTE name[128]; CERT_NAME_BLOB subject = { sizeof(name), name };
    CRYPT_KEY_PROV_INFO info = { nameW, NULL, PROV_RSA_FULL, 0, 0, NULL, spec };
    const CERT_CONTEXT *cert, *bare; SCHANNEL_CRED cred = { SCHANNEL_CRED_VERSION }; CredHandle handle; SECURITY_STATUS status;
    CertStrToNameA( X509_ASN_ENCODING, "CN=" NAME, CERT_X500_NAME_STR, NULL, name, &subject.cbData, NULL );
    if (!(cert = CertCreateSelfSignCertificate( prov, &subject, 0, &info, NULL, NULL, NULL, NULL )))
    { printf( "%s: no certificate %08lx\n", what, GetLastError() ); return; }
    bare = CertCreateCertificateContext( X509_ASN_ENCODING, cert->pbCertEncoded, cert->cbCertEncoded );
    if (context)
    {
        CERT_KEY_CONTEXT ctx = { sizeof(ctx) }; ctx.hCryptProv = prov; ctx.dwKeySpec = spec;
        CertSetCertificateContextProperty( bare, CERT_KEY_CONTEXT_PROP_ID, CERT_STORE_NO_CRYPT_RELEASE_FLAG, &ctx );
    }
    else CertSetCertificateContextProperty( bare, CERT_KEY_PROV_INFO_PROP_ID, 0, &info );
    cred.cCreds = 1; cred.paCred = &bare; cred.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;
    status = AcquireCredentialsHandleA( NULL, (char *)UNISP_NAME_A, SECPKG_CRED_OUTBOUND, NULL, &cred, NULL, NULL, &handle, NULL );
    printf( "%s: %08lx\n", what, status );
    if (!status) FreeCredentialsHandle( &handle );
    CertFreeCertificateContext( bare ); CertFreeCertificateContext( cert );
}
int main( int argc, char **argv )
{
    static const DWORD specs[] = { AT_KEYEXCHANGE, AT_SIGNATURE };
    static const char *const names[] = { "exchange", "signature" };
    HCRYPTPROV prov, old; HCRYPTKEY key; DWORD i, first, err, sum;

    if (argc > 1) return other_handle( atoi( argv[1] ), &err );
    setvbuf( stdout, NULL, _IONBF, 0 );
    CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET );
    for (i = 0; i < 2; i++)
    {
        char arg[8]; sprintf( arg, "%lu", specs[i] );
        if (!CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, CRYPT_NEWKEYSET )) { printf( "new container %08lx\n", GetLastError() ); return 1; }
        sum = other_handle( specs[i], &err ); printf( "%s, no key yet: other handle %d %08lx\n", names[i], sum != 0, err );
        if (!CryptGenKey( prov, specs[i], 0x04000000 << 0, &key )) printf( "no key %08lx\n", GetLastError() );
        first = modulus( prov, specs[i] );
        printf( "%s, container open: other handle %s, other process %s, exportable %s\n", names[i],
                other_handle( specs[i], &err ) == first ? "same key" : "no", other_process( argv[0], arg ) == first ? "same key" : "no",
                exportable( specs[i] ) );
        credentials( "  schannel, container named", specs[i], FALSE, prov );
        credentials( "  schannel, container handle", specs[i], TRUE, prov );
        /* a second key replaces the first; the older handle is closed last */
        CryptAcquireContextA( &old, NAME, NULL, PROV_RSA_FULL, 0 );
        CryptDestroyKey( key );
        CryptGenKey( prov, specs[i], 0x04000000 | CRYPT_EXPORTABLE, &key );
        sum = modulus( prov, specs[i] );
        printf( "%s, second key: differs %d, other handle %s, exportable %s\n", names[i], sum != first,
                other_handle( specs[i], &err ) == sum ? "same key" : "no", exportable( specs[i] ) );
        CryptDestroyKey( key ); CryptReleaseContext( prov, 0 );
        CryptReleaseContext( old, 0 );
        printf( "%s, older handle closed last: %s\n", names[i], other_handle( specs[i], &err ) == sum ? "second key" : "not the second key" );
        /* deleted while a handle is open */
        CryptAcquireContextA( &old, NAME, NULL, PROV_RSA_FULL, 0 );
        CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET );
        CryptReleaseContext( old, 0 );
        sum = other_handle( specs[i], &err ); printf( "%s, deleted while open: %d %08lx\n", names[i], sum != 0, err );
        CryptAcquireContextA( &prov, NAME, NULL, PROV_RSA_FULL, CRYPT_DELETEKEYSET );
    }
    /* no named container: nothing is kept */
    if (CryptAcquireContextA( &prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT ))
    {
        DWORD ret = CryptGenKey( prov, AT_KEYEXCHANGE, 0x04000000, &key );
        printf( "verify context: key %lu, user key %d\n", ret, modulus( prov, AT_KEYEXCHANGE ) != 0 );
        CryptReleaseContext( prov, 0 );
    }
    return 0;
}
