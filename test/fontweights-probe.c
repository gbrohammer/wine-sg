/* Windows.UI.Text.FontWeights is there for every program, also one that does not use Windows.UI.Xaml.
 * The weights are the same on Windows 11. */
#include <windows.h>
#include <stdio.h>
#include <roapi.h>
#include <winstring.h>
static const GUID IID_Statics = {0xb3b579d5,0x1ba9,0x48eb,{0x9d,0xad,0xc0,0x95,0xe8,0xc2,0x3b,0xa3}};
typedef struct { void **vtbl; } object;
typedef HRESULT (WINAPI *get_weight)(object *, UINT16 *);
int main(void)
{
    static const struct { const char *name; UINT16 weight; } weights[] = { {"Black",900}, {"Bold",700}, {"ExtraBlack",950},
        {"ExtraBold",800}, {"ExtraLight",200}, {"Light",300}, {"Medium",500}, {"Normal",400}, {"SemiBold",600}, {"SemiLight",350}, {"Thin",100} };
    static const WCHAR name[] = L"Windows.UI.Text.FontWeights";
    object *statics = NULL; HSTRING str; HRESULT hr; int i, bad = 0;
    RoInitialize(RO_INIT_MULTITHREADED);
    WindowsCreateString(name, lstrlenW(name), &str);
    hr = RoGetActivationFactory(str, &IID_Statics, (void **)&statics);
    printf("%s  the class is there (%#lx)\n", hr ? "FAIL" : "PASS", hr);
    if (hr) return 1;
    for (i = 0; i < 11; i++)
    {
        UINT16 w = 0; hr = ((get_weight)statics->vtbl[6 + i])(statics, &w);
        if (hr || w != weights[i].weight) bad = 1;
        printf("%s  %s %u (%#lx)\n", hr || w != weights[i].weight ? "FAIL" : "PASS", weights[i].name, w, hr);
    }
    return bad;
}
