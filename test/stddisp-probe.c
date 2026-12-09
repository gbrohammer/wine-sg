/* wine-sg test probe: ITypeInfo::Invoke and DispInvoke through a coclass type info (CreateDispTypeInfo's, and a type library's). */
#define COBJMACROS
#include <windows.h>
#include <olectl.h>
#include <stdio.h>

typedef struct { const void *vtbl; } obj;
static HRESULT STDMETHODCALLTYPE o_qi(obj *o, REFIID r, void **p) { *p = NULL; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE o_ref(obj *o) { return 1; }
static int calls;
static BSTR STDMETHODCALLTYPE o_send(obj *o, BSTR m) { calls++; return SysAllocString(L"reply"); }
static LONG STDMETHODCALLTYPE o_prop(obj *o) { calls++; return 42; }
static const void *vtbl[] = { o_qi, o_ref, o_ref, o_send, o_prop };
static obj o = { vtbl };
static PARAMDATA params[] = { { L"bstr", VT_BSTR } };
static METHODDATA methods[] = {
    { L"SendMessage", params, 1, 3, CC_STDCALL, 1, DISPATCH_METHOD, VT_BSTR },
    { L"Value", NULL, 2, 4, CC_STDCALL, 0, DISPATCH_PROPERTYGET, VT_I4 },
};
static INTERFACEDATA idata = { methods, 2 };

static void call(const char *what, ITypeInfo *ti, BOOL disp, DISPID id, WORD flags, int nargs)
{
    VARIANT arg, res; DISPPARAMS dp = { &arg, NULL, nargs, 0 }; UINT err = 0; HRESULT hr;
    V_VT(&arg) = VT_BSTR; V_BSTR(&arg) = SysAllocString(L"x"); VariantInit(&res); calls = 0;
    hr = disp ? DispInvoke(&o, ti, id, flags, &dp, &res, NULL, &err) : ITypeInfo_Invoke(ti, &o, id, flags, &dp, &res, NULL, &err);
    printf("%s id %ld flags %u: %#lx calls %d vt %u\n", what, id, flags, hr, calls, V_VT(&res));
    VariantClear(&res); VariantClear(&arg);
}

int main(void)
{
    ITypeInfo *ti, *iti = NULL; TYPEATTR *ta; HREFTYPE ref; HRESULT hr; DISPID id = 0; LPOLESTR name = L"SendMessage";
    setvbuf(stdout, NULL, _IONBF, 0);
    hr = CreateDispTypeInfo(&idata, LOCALE_SYSTEM_DEFAULT, &ti);
    ITypeInfo_GetTypeAttr(ti, &ta); printf("create %#lx kind %d funcs %d impl %d\n", hr, ta->typekind, ta->cFuncs, ta->cImplTypes); ITypeInfo_ReleaseTypeAttr(ti, ta);
    hr = ITypeInfo_GetIDsOfNames(ti, &name, 1, &id); printf("coclass GetIDsOfNames %#lx %ld\n", hr, id);
    call("coclass Invoke", ti, FALSE, 1, DISPATCH_METHOD, 1);
    call("coclass Invoke", ti, FALSE, 1, DISPATCH_PROPERTYGET, 1);
    call("coclass Invoke", ti, FALSE, 1, DISPATCH_METHOD | DISPATCH_PROPERTYGET, 1);
    call("coclass Invoke", ti, FALSE, 2, DISPATCH_PROPERTYGET, 0);
    call("coclass Invoke", ti, FALSE, 2, DISPATCH_METHOD, 0);
    call("coclass Invoke", ti, FALSE, 3, DISPATCH_METHOD, 0);
    call("coclass DispInvoke", ti, TRUE, 1, DISPATCH_METHOD, 1);
    if (SUCCEEDED(ITypeInfo_GetRefTypeOfImplType(ti, 0, &ref)) && SUCCEEDED(ITypeInfo_GetRefTypeInfo(ti, ref, &iti)))
    {
        call("interface Invoke", iti, FALSE, 1, DISPATCH_METHOD, 1);
        call("interface DispInvoke", iti, TRUE, 2, DISPATCH_PROPERTYGET, 0);
    }
    {
        /* a type library's coclass: stdole's StdFont, its default dispinterface Font */
        ITypeLib *tl; ITypeInfo *font; IFontDisp *fd; FONTDESC desc = { sizeof(desc), L"Arial", { 120000, 0 }, 400, 0 };
        VARIANT res; DISPPARAMS dp = { 0 }; UINT err;
        if (SUCCEEDED(LoadTypeLib(L"stdole2.tlb", &tl)) && SUCCEEDED(ITypeLib_GetTypeInfoOfGuid(tl, &CLSID_StdFont, &font))
                && SUCCEEDED(OleCreateFontIndirect(&desc, &IID_IFontDisp, (void **)&fd)))
        {
            ITypeInfo_GetTypeAttr(font, &ta); printf("StdFont kind %d impl %d\n", ta->typekind, ta->cImplTypes); ITypeInfo_ReleaseTypeAttr(font, ta);
            VariantInit(&res);
            hr = ITypeInfo_Invoke(font, fd, DISPID_FONT_NAME, DISPATCH_PROPERTYGET, &dp, &res, NULL, &err);
            printf("StdFont coclass Invoke Name: %#lx vt %u\n", hr, V_VT(&res)); VariantClear(&res);
        }
    }
    return 0;
}
