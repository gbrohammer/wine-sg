// How a composition swap chain shows through its surface handle (interface 7652c85a, method 11):
// source size, matrix, resize. With the argument "handle" only that part. Same output on Windows 11.
#define INITGUID
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <dcomp.h>
#include <stdio.h>
DEFINE_GUID(IID_Partner, 0x7652c85a,0x0df5,0x4567,0xbc,0xdd,0x81,0x76,0xa3,0x32,0xb9,0x9b);
typedef HRESULT (STDMETHODCALLTYPE *get_handle_t)(IUnknown *, HANDLE *);
typedef HRESULT (WINAPI *create_dcomp_t)(IUnknown *, REFIID, void **);
static ID3D11Device *device; static ID3D11DeviceContext1 *ctx; static IDXGIFactory2 *factory; static HWND hwnd;
static void present(IDXGISwapChain1 *c, int half)  // columns/rows: left-top quadrant red, right-top green, left-bottom blue, right-bottom black; split at half
{
    ID3D11Texture2D *t; ID3D11RenderTargetView *v; static const float col[4][4] = { {1,0,0,1},{0,1,0,1},{0,0,1,1},{0,0,0,1} };
    c->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&t); device->CreateRenderTargetView(t, NULL, &v);
    for (int i = 0; i < 4; i++) { D3D11_RECT r = { i & 1 ? half : 0, i & 2 ? half : 0, i & 1 ? 4096 : half, i & 2 ? 4096 : half }; ctx->ClearView(v, col[i], &r, 1); }
    v->Release(); t->Release(); HRESULT hr = c->Present(1, 0); if (hr) printf("  present %#lx\n", hr);
}
static char name(COLORREF c)
{
    switch (c) { case 0xffffff: return 'W'; case 0x0000ff: return 'r'; case 0x00ff00: return 'g'; case 0xff0000: return 'b'; case 0: return 'k'; } return '?';
}
static void look(const char *w)
{
    MSG m; DWORD e = GetTickCount() + 400; while ((int)(e - GetTickCount()) > 0) { while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); Sleep(5); }
    HDC dc = GetDC(NULL); char d[24] = {}, a[24] = {}, l[24] = {};
    for (int i = 0; i < 20; i++) { int p = 5 + i * 10; d[i] = name(GetPixel(dc, 300 + p, 300 + p)); a[i] = name(GetPixel(dc, 300 + p, 305)); l[i] = name(GetPixel(dc, 305, 300 + p)); }
    ReleaseDC(NULL, dc); printf("%-34s top %s  left %s  diagonal %s\n", w, a, l, d);
}
static IDCompositionSurface *surf;
static void fill(const RECT *r, float red, float green, float blue)
{
    ID3D11Texture2D *t; ID3D11RenderTargetView *v; POINT o; float c[4] = { red, green, blue, 1 }; HRESULT hr;
    if (FAILED(hr = surf->BeginDraw(r, __uuidof(ID3D11Texture2D), (void **)&t, &o))) { printf("BeginDraw %#lx\n", hr); return; }
    D3D11_RECT b = { o.x, o.y, o.x + (r ? r->right - r->left : 100), o.y + (r ? r->bottom - r->top : 100) };
    device->CreateRenderTargetView(t, NULL, &v); ctx->ClearView(v, c, &b, 1); ctx->Flush(); v->Release(); t->Release();
}
// what is drawn in a surface shows at Commit, also when the tree is drawn again for a new frame of another content
static void uncommitted(IDCompositionDesktopDevice *dc, IDCompositionVisual2 *root, IDXGISwapChain1 *c, IUnknown *s)
{
    IDCompositionVisual2 *below, *above; RECT part = { 0, 0, 50, 100 };
    dc->CreateVisual(&below); dc->CreateVisual(&above); root->AddVisual(below, TRUE, NULL); root->AddVisual(above, TRUE, below);
    dc->CreateSurface(100, 100, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &surf);
    printf("== a surface over the handle's\n"); below->SetContent(s); above->SetContent(surf);
    fill(NULL, 0, 1, 0); surf->EndDraw(); dc->Commit(); present(c, 90); look("green, committed");
    fill(NULL, 0, 0, 1); present(c, 90); look("blue, being drawn"); surf->EndDraw(); present(c, 90); look("blue, drawn"); dc->Commit(); look("blue, committed");
    fill(&part, 1, 0, 0); surf->EndDraw(); present(c, 90); look("left half red, drawn"); dc->Commit(); look("left half red, committed");
    fill(NULL, 0, 1, 0); dc->Commit(); present(c, 90); look("green, committed while drawn"); surf->EndDraw(); present(c, 90); look("green, drawn"); dc->Commit(); look("green, committed after");
}
// the tree shows as it was at Commit, also when it is drawn again for a new frame of one of its contents
static void uncommitted_tree(IDCompositionDesktopDevice *dc, IDCompositionVisual2 *root, IDXGISwapChain1 *c, IUnknown *s)
{
    IDCompositionVisual2 *below, *above, *more; D2D_RECT_F clip = { 0, 0, 50, 50 }; D2D_MATRIX_3X2_F half = { .5f, 0, 0, .5f, 0, 0 };
    IDCompositionSurface *blue;
    dc->CreateVisual(&below); dc->CreateVisual(&above); dc->CreateVisual(&more); root->AddVisual(below, TRUE, NULL); root->AddVisual(above, TRUE, below);
    dc->CreateSurface(100, 100, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &surf); fill(NULL, 0, 0, 1); surf->EndDraw(); blue = surf;
    dc->CreateSurface(100, 100, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &surf); fill(NULL, 0, 1, 0); surf->EndDraw();
    printf("== changes to the tree\n"); below->SetContent(s); above->SetContent(surf); more->SetContent(blue); more->SetOffsetX(50); more->SetOffsetY(50);
    dc->Commit(); present(c, 90); look("shown");
#define STEP(what, change) change; present(c, 90); look(what ", not committed"); dc->Commit(); look(what ", committed")
    STEP("moved", above->SetOffsetX(50); above->SetOffsetY(50));
    STEP("clipped", above->SetClip(clip));
    STEP("moved back", above->SetOffsetX(0.0f); above->SetOffsetY(0.0f));
    STEP("not clipped", above->SetClip((IDCompositionClip *)NULL));
    STEP("half the size", above->SetTransform(half));
    STEP("other content", above->SetContent(blue));
    STEP("removed", root->RemoveVisual(above));
    STEP("another added", root->AddVisual(more, TRUE, below));
    STEP("child moved with its parent", root->SetOffsetX(20));
    root->SetOffsetX(0.0f); surf->Release(); blue->Release(); above->Release(); below->Release(); more->Release();
}
int main(int argc, char **argv)
{
    IDXGIDevice *dxgi; IDXGIAdapter *ad; DXGI_SWAP_CHAIN_DESC1 d = {}; HRESULT hr; WNDCLASSA wc = {}; ID3D11DeviceContext *c0;
    setvbuf(stdout, NULL, _IONBF, 0); SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &device, NULL, &c0)) &&
        FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &device, NULL, &c0))) return 1;
    c0->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&ctx);
    device->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgi); dxgi->GetAdapter(&ad); ad->GetParent(__uuidof(IDXGIFactory2), (void **)&factory);
    wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "swpl"; wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); RegisterClassA(&wc);
    hwnd = CreateWindowExA(WS_EX_TOPMOST, "swpl", "swpl", WS_POPUP | WS_VISIBLE, 300, 300, 200, 200, NULL, NULL, NULL, NULL);
    create_dcomp_t cd = (create_dcomp_t)GetProcAddress(LoadLibraryA("dcomp"), "DCompositionCreateDevice2");
    IDCompositionDesktopDevice *dc; IDCompositionTarget *t; IDCompositionVisual2 *v; cd(dxgi, __uuidof(IDCompositionDesktopDevice), (void **)&dc);
    dc->CreateTargetForHwnd(hwnd, TRUE, &t); dc->CreateVisual(&v); t->SetRoot(v);
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 2; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    for (int direct = 0; direct < (argc > 1 ? 1 : 2); direct++)
    {
        IDXGISwapChain1 *c; IDXGISwapChain2 *c2; IUnknown *p, *s; HANDLE h; DXGI_MATRIX_3X2_F m = { 1, 0, 0, 1, 0, 0 };
        d.Width = d.Height = 100; hr = factory->CreateSwapChainForComposition(device, &d, NULL, &c); if (FAILED(hr)) { printf("create %#lx\n", hr); return 1; }
        c->QueryInterface(__uuidof(IDXGISwapChain2), (void **)&c2);
        if (direct) s = c;
        else
        {
            if (FAILED(hr = c->QueryInterface(IID_Partner, (void **)&p)) || FAILED(hr = (*(get_handle_t **)p)[11](p, &h)) || FAILED(hr = dc->CreateSurfaceFromHandle(h, &s))) { printf("handle surface %#lx\n", hr); continue; }
        }
        printf("== %s\n", direct ? "the swap chain as content" : "the handle's surface as content");
        v->SetContent(s); dc->Commit(); look("nothing presented");
        present(c, 50); look("100x100");
        c2->SetSourceSize(60, 60); look("source 60, not presented"); present(c, 50); look("source 60, presented"); c2->SetSourceSize(100, 100);
        m._11 = m._22 = .5f; c2->SetMatrixTransform(&m); look("scale .5, not presented"); present(c, 50); look("scale .5, presented");
        m._31 = m._32 = 30; c2->SetMatrixTransform(&m); present(c, 50); look("scale .5 offset 30");
        m._11 = m._22 = 1.5f; c2->SetMatrixTransform(&m); present(c, 50); look("scale 1.5 offset 30");
        m._11 = m._22 = 1; m._31 = m._32 = 0; c2->SetMatrixTransform(&m);
        printf("resize %#lx\n", c->ResizeBuffers(2, 180, 180, DXGI_FORMAT_UNKNOWN, 0)); look("resized to 180, not presented"); present(c, 90); look("180x180");
        v->SetContent(NULL); dc->Commit();
        if (!direct) { uncommitted(dc, v, c, s); v->RemoveAllVisuals(); dc->Commit(); uncommitted_tree(dc, v, c, s); v->RemoveAllVisuals(); dc->Commit(); }
    }
    printf("done\n"); return 0;
}
