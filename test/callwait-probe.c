/* A COM call into a single-threaded apartment returns when the method did, also when something signals the
 * event the caller waits for (a handle value used after it was closed). Every event of the process is
 * signalled while a method runs. Windows 11 ends such a call early too, with an error (0x80010111,
 * 0x80010115) and without a crash; here the caller goes on waiting and gets the method's result. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <stdio.h>
static volatile LONG running, stop;
static HANDLE ready, quit;
static IStream *marshaled;
static HRESULT STDMETHODCALLTYPE qi(IStream *s, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IStream) || IsEqualIID(iid, &IID_ISequentialStream)) { *out = s; return S_OK; }
    *out = NULL; return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE addref(IStream *s) { return 2; }
static ULONG STDMETHODCALLTYPE release(IStream *s) { return 1; }
static HRESULT STDMETHODCALLTYPE commit(IStream *s, DWORD flags)
{
    InterlockedExchange(&running, 1); Sleep(300); InterlockedExchange(&running, 0);
    return flags == 7 ? S_FALSE : E_FAIL;
}
static IStreamVtbl vtbl; static IStream object = { &vtbl };
static DWORD WINAPI apartment(void *arg)
{
    MSG msg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CoMarshalInterThreadInterfaceInStream(&IID_IStream, (IUnknown *)&object, &marshaled);
    SetEvent(ready);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) DispatchMessageW(&msg);
    return 0;
}
static DWORD WINAPI signal_all(void *arg)
{
    while (!stop)
    {
        if (running) for (ULONG_PTR h = 4; h < 0x1000; h += 4) if ((HANDLE)h != quit) SetEvent((HANDLE)h);
        Sleep(5);
    }
    return 0;
}
static void calls(const char *who, DWORD init)
{
    IStream *proxy; HRESULT hr;
    CoInitializeEx(NULL, init);
    ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    DWORD tid; HANDLE thread = CreateThread(NULL, 0, apartment, NULL, 0, &tid);
    WaitForSingleObject(ready, 5000);
    hr = CoGetInterfaceAndReleaseStream(marshaled, &IID_IStream, (void **)&proxy);
    printf("%s unmarshal=%#lx\n", who, hr);
    for (int i = 0; i < 4; i++)
    {
        hr = IStream_Commit(proxy, 7);
        printf("%s call=%#lx still_running=%ld\n", who, hr, running);
        while (running) Sleep(10);
    }
    IStream_Release(proxy);
    PostThreadMessageW(tid, WM_QUIT, 0, 0); WaitForSingleObject(thread, 3000);
    CoUninitialize();
}
static DWORD WINAPI sta(void *arg) { calls("sta", COINIT_APARTMENTTHREADED); return 0; }
int main(void)
{
    HANDLE thread, signaler;
    setvbuf(stdout, NULL, _IONBF, 0);
    vtbl.QueryInterface = qi; vtbl.AddRef = addref; vtbl.Release = release; vtbl.Commit = commit;
    signaler = CreateThread(NULL, 0, signal_all, NULL, 0, NULL);
    calls("mta", COINIT_MULTITHREADED);
    thread = CreateThread(NULL, 0, sta, NULL, 0, NULL); WaitForSingleObject(thread, 20000);
    stop = 1; WaitForSingleObject(signaler, 1000);
    printf("done\n");
    return 0;
}
