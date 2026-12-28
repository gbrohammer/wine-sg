/* lcmapinplace-probe: LCMapStringEx with the result written over the source: which flags allow it, the
 * error otherwise, and the text. */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    static const WCHAR *const locales[] = { L"en-US", L"tr-TR" };
    static const WCHAR text[] = L"iI\x0131\x0130\x00e9";
    static const DWORD kinds[] = { 0, LCMAP_LOWERCASE, LCMAP_UPPERCASE, LCMAP_TITLECASE, LCMAP_HIRAGANA, LCMAP_KATAKANA,
        LCMAP_HALFWIDTH, LCMAP_FULLWIDTH, LCMAP_SIMPLIFIED_CHINESE, LCMAP_TRADITIONAL_CHINESE, NORM_IGNORENONSPACE,
        NORM_IGNORESYMBOLS, LCMAP_SORTKEY };
    static const DWORD extras[] = { 0, LCMAP_LINGUISTIC_CASING, LCMAP_BYTEREV, LCMAP_LINGUISTIC_CASING | LCMAP_BYTEREV,
        NORM_IGNORECASE };
    unsigned int l, k, e, i, len;
    WCHAR buf[32];
    int ret;

    for (l = 0; l < ARRAYSIZE(locales); l++)
        for (k = 0; k < ARRAYSIZE(kinds); k++)
            for (e = 0; e < ARRAYSIZE(extras); e++)
                for (len = 0; len < 2; len++)
                {
                    memset( buf, 0, sizeof(buf) );
                    lstrcpyW( buf, text );
                    SetLastError( 0xdeadbeef );
                    /* the whole text with its end, or two characters into room for one */
                    ret = LCMapStringEx( locales[l], kinds[k] | extras[e], buf, len ? 2 : 6, buf, len ? 1 : 6,
                                         NULL, NULL, 0 );
                    printf( "%ls %08lx %s ret %d error %lu", locales[l], kinds[k] | extras[e], len ? "short" : "whole",
                            ret, ret ? 0 : GetLastError() );
                    for (i = 0; ret && i < 6; i++) printf( " %04x", buf[i] );
                    printf( "\n" );
                }
    return 0;
}
