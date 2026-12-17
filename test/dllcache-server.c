/* An in-process COM server for test/dllcache-gate.sh: one class whose factory is static, and a
 * DllCanUnloadNow that lets COM unload the DLL as soon as nobody holds the factory, as a
 * well-behaved server does. The DLL pins itself: a thread that has just released the factory
 * is still in its code when another apartment may unload it (the race CoFreeUnusedLibraries'
 * delay is for; Windows 11 crashed on it without the pin). What the gate checks is COM's own
 * record of the DLL, which does not depend on the code staying mapped. */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>

static LONG refs;

static HRESULT WINAPI cf_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *out = iface;
        InterlockedIncrement(&refs);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI cf_AddRef(IClassFactory *iface) { return InterlockedIncrement(&refs); }
static ULONG WINAPI cf_Release(IClassFactory *iface) { return InterlockedDecrement(&refs); }

static HRESULT WINAPI cf_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    *out = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI cf_LockServer(IClassFactory *iface, BOOL lock) { return S_OK; }

static IClassFactoryVtbl cf_vtbl =
{
    cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer
};
static IClassFactory factory = { &cf_vtbl };

__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void **out)
{
    return IClassFactory_QueryInterface(&factory, riid, out);
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void)
{
    return refs ? S_FALSE : S_OK;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    HMODULE self;

    if (reason == DLL_PROCESS_ATTACH)
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           (const WCHAR *)DllMain, &self);
    return TRUE;
}
