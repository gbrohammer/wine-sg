/* test/dllcache-gate.sh: one in-process server used from several apartments at once. Threads
 * of their own single-threaded apartments get its class object and leave their apartment (which
 * unloads what the apartment loaded and the DLL allows to go), while multithreaded-apartment
 * threads get the same class object and free unused libraries. Every apartment must keep a
 * loaded DLL it is using; the probe ends with "done" and its counts, or does not end at all.
 *   dllcache-probe.exe <path of dllcache-server.dll> [seconds [sta-threads mta-threads free-every]] */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

static const CLSID clsid = { 0x5d2b1c7e, 0x4a0f, 0x4c1b, { 0x9e, 0x51, 0x3f, 0x0d, 0x6a, 0x27, 0xb8, 0x44 } };
static const WCHAR key[] = L"Software\\Classes\\CLSID\\{5d2b1c7e-4a0f-4c1b-9e51-3f0d6a27b844}\\InprocServer32";
static DWORD deadline;
static LONG sta_rounds, mta_rounds, failures, free_every = 1;

static BOOL get_class(void)
{
    IClassFactory *cf;
    HRESULT hr = CoGetClassObject(&clsid, CLSCTX_INPROC_SERVER, NULL, &IID_IClassFactory, (void **)&cf);

    if (FAILED(hr))
    {
        if (InterlockedIncrement(&failures) <= 3) printf("CoGetClassObject failed %#lx\n", hr);
        return FALSE;
    }
    IClassFactory_Release(cf);
    return TRUE;
}

static DWORD WINAPI sta_thread(void *arg)
{
    while ((int)(deadline - GetTickCount()) > 0)
    {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        get_class();
        CoUninitialize();
        InterlockedIncrement(&sta_rounds);
    }
    return 0;
}

static DWORD WINAPI mta_thread(void *arg)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    while ((int)(deadline - GetTickCount()) > 0)
    {
        get_class();
        get_class();
        if (!(InterlockedIncrement(&mta_rounds) % free_every)) CoFreeUnusedLibrariesEx(0, 0);
    }
    CoUninitialize();
    return 0;
}

int main(int argc, char **argv)
{
    HANDLE threads[64];
    WCHAR path[MAX_PATH];
    int seconds = argc > 2 ? atoi(argv[2]) : 5, stas = argc > 3 ? atoi(argv[3]) : 4;
    int mtas = argc > 4 ? atoi(argv[4]) : 4, i;
    HKEY hkey, root = HKEY_CURRENT_USER;

    if (argc < 2 || stas < 1 || mtas < 1 || stas + mtas > 64) return 2;
    if (argc > 5 && atoi(argv[5]) > 0) free_every = atoi(argv[5]);
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, path, MAX_PATH);
    /* the machine's classes when we may write them: an elevated process on Windows does not
     * read the user's */
    if (!RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &hkey, NULL)) root = HKEY_LOCAL_MACHINE;
    else if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &hkey, NULL)) return 3;
    RegSetValueExW(hkey, NULL, 0, REG_SZ, (BYTE *)path, (lstrlenW(path) + 1) * sizeof(WCHAR));
    RegSetValueExW(hkey, L"ThreadingModel", 0, REG_SZ, (BYTE *)L"Both", sizeof(L"Both"));
    RegCloseKey(hkey);

    CoInitializeEx(NULL, COINIT_MULTITHREADED);   /* the multithreaded apartment lives throughout */
    printf("first=%d\n", get_class());
    fflush(stdout);
    deadline = GetTickCount() + seconds * 1000;
    for (i = 0; i < stas; i++) threads[i] = CreateThread(NULL, 0, sta_thread, NULL, 0, NULL);
    for (; i < stas + mtas; i++) threads[i] = CreateThread(NULL, 0, mta_thread, NULL, 0, NULL);
    WaitForMultipleObjects(stas + mtas, threads, TRUE, INFINITE);
    printf("last=%d\n", get_class());
    printf("failures=%ld\n", failures);
    printf("done sta=%ld mta=%ld\n", sta_rounds, mta_rounds);
    CoUninitialize();
    RegDeleteTreeW(root, L"Software\\Classes\\CLSID\\{5d2b1c7e-4a0f-4c1b-9e51-3f0d6a27b844}");
    return 0;
}
