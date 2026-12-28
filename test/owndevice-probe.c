/* owndevice-probe: render targets and pictures without a device of the program's share one device.
 *
 * Every Direct3D device has threads of its own, so the process' thread count shows how many there are.
 * "wic A B C": threads before, with one factory's WIC bitmap target drawn, and with eight (one factory
 * each, drawn at the same time from eight threads); "pixels N": how many of 8 targets hold their own
 * colours after 200 frames. "handle A B C": the same for surfaces made from surface handles by a
 * DirectComposition device without a DXGI device.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d2d1.h>
#include <wincodec.h>
#include <tlhelp32.h>
#include <stdio.h>
#define COUNT 8
/* mingw's dcomp.h is for C++ only */
DEFINE_GUID(IID_IDCompositionDevice, 0xc37ea93a, 0xe7aa, 0x450d, 0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3);
typedef struct IDCompositionDevice { struct { void *unknown[3], *methods[7];
    HRESULT (WINAPI *CreateSurfaceFromHandle)(struct IDCompositionDevice *, HANDLE, IUnknown **); } *lpVtbl; } IDCompositionDevice;
HRESULT WINAPI DCompositionCreateDevice(IUnknown *, REFIID, void **);
HRESULT WINAPI DCompositionCreateSurfaceHandle(DWORD, SECURITY_ATTRIBUTES *, HANDLE *);
static IWICImagingFactory *wic; static LONG good; static HANDLE go;
static int threads(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 e = { sizeof(e) }; int n = 0; BOOL ok;
    for (ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) n += e.th32OwnerProcessID == GetCurrentProcessId();
    CloseHandle(snap); return n;
}
struct target { ID2D1Factory *factory; IWICBitmap *bitmap; ID2D1RenderTarget *rt; int index; };
static BOOL make(struct target *t)
{
    D2D1_RENDER_TARGET_PROPERTIES p = { D2D1_RENDER_TARGET_TYPE_DEFAULT, { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED } };
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&t->factory))) return FALSE;
    if (FAILED(IWICImagingFactory_CreateBitmap(wic, 64, 64, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &t->bitmap))) return FALSE;
    return SUCCEEDED(ID2D1Factory_CreateWicBitmapRenderTarget(t->factory, t->bitmap, &p, &t->rt));
}
static BOOL draw(struct target *t, int frames)
{
    D2D1_COLOR_F back = { 0, 0, (t->index & 1) ? 1.0f : 0.0f, 1 }, front = { (t->index & 2) ? 1.0f : 0.0f, (t->index & 4) ? 1.0f : 0.0f, 1, 1 };
    D2D1_RECT_F rect = { 16, 16, 48, 48 }; WICRect all = { 0, 0, 64, 64 }; DWORD px[64 * 64], wb, wf; ID2D1SolidColorBrush *brush; int i;
    wb = 0xff000000 | ((t->index & 1) ? 0xff : 0); wf = 0xff0000ff | ((t->index & 2) ? 0xff0000 : 0) | ((t->index & 4) ? 0xff00 : 0);
    for (i = 0; i < frames; i++) {
        ID2D1RenderTarget_BeginDraw(t->rt);
        ID2D1RenderTarget_Clear(t->rt, &back);
        ID2D1RenderTarget_CreateSolidColorBrush(t->rt, &front, NULL, &brush);
        ID2D1RenderTarget_FillRectangle(t->rt, &rect, (ID2D1Brush *)brush);
        ID2D1SolidColorBrush_Release(brush);
        if (FAILED(ID2D1RenderTarget_EndDraw(t->rt, NULL, NULL))) return FALSE;
        if (FAILED(IWICBitmap_CopyPixels(t->bitmap, &all, 256, sizeof(px), (BYTE *)px))) return FALSE;
        if (px[0] != wb || px[32 * 64 + 32] != wf) { printf("target %d frame %d: %08lx %08lx\n", t->index, i, px[0], px[32 * 64 + 32]); return FALSE; }
    }
    return TRUE;
}
static DWORD WINAPI worker(void *arg) { WaitForSingleObject(go, INFINITE); if (draw(arg, 200)) InterlockedIncrement(&good); return 0; }
int main(void)
{
    static struct target t[COUNT]; HANDLE th[COUNT], h[COUNT]; int i, a, b; IDCompositionDevice *dev = NULL; IUnknown *s[COUNT] = {0};
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic);
    go = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (i = 0; i < COUNT; i++) t[i].index = i;
    a = threads();
    if (!make(&t[0]) || !draw(&t[0], 1)) { printf("no target\n"); return 1; }
    Sleep(500); b = threads();
    for (i = 1; i < COUNT; i++) if (!make(&t[i]) || !draw(&t[i], 1)) { printf("no target %d\n", i); return 1; }
    Sleep(500); printf("wic %d %d %d\n", a, b, threads());
    for (i = 0; i < COUNT; i++) th[i] = CreateThread(NULL, 0, worker, &t[i], 0, NULL);
    SetEvent(go); WaitForMultipleObjects(COUNT, th, TRUE, 40000); printf("pixels %ld\n", good);
    for (i = 0; i < COUNT; i++) { ID2D1RenderTarget_Release(t[i].rt); IWICBitmap_Release(t[i].bitmap); ID2D1Factory_Release(t[i].factory); }
    if (FAILED(DCompositionCreateDevice(NULL, &IID_IDCompositionDevice, (void **)&dev))) { printf("no dcomp device\n"); return 1; }
    Sleep(500); a = threads();
    for (i = 0; i < COUNT; i++) {
        HRESULT hr = DCompositionCreateSurfaceHandle(3, NULL, &h[i]);
        if (SUCCEEDED(hr)) hr = dev->lpVtbl->CreateSurfaceFromHandle(dev, h[i], &s[i]);
        if (FAILED(hr)) { printf("no surface %#lx\n", hr); return 1; }
        if (!i) { Sleep(500); b = threads(); }
    }
    Sleep(500); printf("handle %d %d %d\n", a, b, threads());
    for (i = 0; i < COUNT; i++) IUnknown_Release(s[i]);
    IUnknown_Release((IUnknown *)dev);
    printf("done\n"); fflush(stdout); return 0;
}
