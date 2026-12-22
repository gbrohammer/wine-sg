/* A custom effect's own triangles: vertex buffer with a layout, vertex shader, ranges, blending, options,
 * and what SetVertexProcessing() refuses. The expected values are Windows 11's. */
#include <initguid.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <d2d1_1.h>
#include <d2d1effectauthor.h>

DEFINE_GUID(CLSID_Fx,  0x11111111,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_PS,     0x11111112,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_VS,     0x11111113,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_VSC,    0x11111114,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_NONE,   0x11111115,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_PSC,    0x11111116,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_VSB,    0x11111117,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(ID_VSI,    0x11111118,1,2,3,4,5,6,7,8,9,0x10);
DEFINE_GUID(IID_F1, 0xbb12d362,0xdaee,0x4b9a,0xaa,0x1d,0x14,0xba,0x40,0x1c,0xfa,0x1f);

static const char vs_head[] =
    "cbuffer C : register(b0) { float2x1 ox; float2x1 oy; float2x1 ix; float2x1 iy; };\n"
    "cbuffer U : register(b1) { float4 u; };\n"
    "struct O { float4 p : SV_POSITION; float4 s : SCENE_POSITION; float4 t : TEXCOORD0; float4 d : DATA0; };\n";
/* the default mesh: u.x picks what is passed on */
static const char vs_def[] =
    "O main(float2 m : MESH_POSITION) { O o; float2 s = float2(m.x * 16 + 4, m.y * 8 + 2);\n"
    " o.p = float4(s.x * ox[0] + ox[1], s.y * oy[0] + oy[1], 0, 1); o.s = float4(s, 0, 1);\n"
    " o.t = float4(s.x * ix[0] + ix[1], s.y * iy[0] + iy[1], ix[0], iy[0]);\n"
    " o.d = u.x == 0 ? float4(ox[0], ox[1], oy[0], oy[1]) : u.x == 1 ? float4(ix[0], ix[1], iy[0], iy[1]) : u.x == 2 ? float4(m, 0, 1) : u; return o; }\n";
static const char vs_cust[] =
    "O main(float2 m : POS, float4 c : COL) { O o;\n"
    " o.p = float4(m.x * ox[0] + ox[1], m.y * oy[0] + oy[1], 0, 1); o.s = float4(m, 0, 1);\n"
    " o.t = 0; o.d = c; return o; }\n";
static const char vs_b[] = "O main(float2 m : POS, float4 c : COL) { O o; o.p = float4(m.x * ox[0] + ox[1], m.y * oy[0] + oy[1], 0, 1); o.s = float4(m, 0, 1);\n"
    " o.t = 0; o.d = u.x == 1 ? float4(ix[0], ix[1], iy[0], iy[1]) : u; return o; }\n";
static const char vs_i[] = "O main(uint i : SV_VertexID) { O o; float2 m = float2(i & 1, (i >> 1) & 1) * 8; o.p = float4(m.x * ox[0] + ox[1], m.y * oy[0] + oy[1], 0, 1); o.s = float4(m, 0, 1); o.t = 0; o.d = float4(i, 1, 1, 1); return o; }\n";
static const char ps_src[] =
    "float4 main(float4 p : SV_POSITION, float4 s : SCENE_POSITION, float4 t : TEXCOORD0, float4 d : DATA0) : SV_TARGET { return d; }";
static const char ps_scene[] =
    "float4 main(float4 p : SV_POSITION, float4 s : SCENE_POSITION, float4 t : TEXCOORD0) : SV_TARGET { return float4(s.xy, t.xy); }";

static ID3DBlob *bvsb, *bvsi, *bvs, *bvsc, *bps, *bpsc;
struct V { float x, y, c[4]; };
static V tri[] = {
    {0,0,{.5f,0,0,.5f}}, {8,0,{.5f,0,0,.5f}}, {0,8,{.5f,0,0,.5f}},   /* overlap at the top left */
    {0,0,{0,.5f,0,.5f}}, {8,0,{0,.5f,0,.5f}}, {0,8,{0,.5f,0,.5f}},
    {16,0,{0,0,1,1}}, {24,0,{0,0,1,1}}, {16,8,{0,0,1,1}} };

static struct { int buffer; /* 0 none 1 custom 2 plain */ const GUID *vs, *ps; UINT opt; bool blend, range; D2D1_VERTEX_RANGE r; float u;
    D2D1_BLEND_DESCRIPTION b; } g;
static HRESULT hr_vb, hr_svp; static int g_usage; static bool g_noout;

struct Fx : ID2D1EffectImpl, ID2D1DrawTransform
{
    LONG ref = 1; ID2D1EffectContext *ec = 0; ID2D1DrawInfo *di = 0; D2D1_RECT_L in = {};
    STDMETHODIMP QueryInterface(REFIID i, void **o) {
        if (i == IID_ID2D1DrawTransform || i == IID_ID2D1Transform || i == IID_ID2D1TransformNode) *o = (ID2D1DrawTransform *)this;
        else if (i == IID_ID2D1EffectImpl || i == IID_IUnknown) *o = (ID2D1EffectImpl *)this;
        else { *o = 0; return E_NOINTERFACE; } AddRef(); return S_OK; }
    STDMETHODIMP_(ULONG) AddRef() { return ++ref; }
    STDMETHODIMP_(ULONG) Release() { return --ref; }
    STDMETHODIMP Initialize(ID2D1EffectContext *c, ID2D1TransformGraph *t) {
        HRESULT h; ec = c;
        h = c->LoadVertexShader(ID_VS, (BYTE*)bvs->GetBufferPointer(), bvs->GetBufferSize()); if (h) printf(" LoadVS %#lx\n", h);
        h = c->LoadVertexShader(ID_VSC, (BYTE*)bvsc->GetBufferPointer(), bvsc->GetBufferSize()); if (h) printf(" LoadVSC %#lx\n", h);
        c->LoadVertexShader(ID_VSB, (BYTE*)bvsb->GetBufferPointer(), bvsb->GetBufferSize()); c->LoadVertexShader(ID_VSI, (BYTE*)bvsi->GetBufferPointer(), bvsi->GetBufferSize());
        h = c->LoadPixelShader(ID_PS, (BYTE*)bps->GetBufferPointer(), bps->GetBufferSize()); if (h) printf(" LoadPS %#lx\n", h);
        h = c->LoadPixelShader(ID_PSC, (BYTE*)bpsc->GetBufferPointer(), bpsc->GetBufferSize()); if (h) printf(" LoadPSC %#lx\n", h);
        return t->SetSingleTransformNode((ID2D1DrawTransform *)this); }
    STDMETHODIMP PrepareForRender(D2D1_CHANGE_TYPE) { float c[4] = {g.u, 10, 20, 30}; return di->SetVertexShaderConstantBuffer((BYTE*)c, 16); }
    STDMETHODIMP SetGraph(ID2D1TransformGraph *) { return E_NOTIMPL; }
    STDMETHODIMP_(UINT32) GetInputCount() const { return 1; }
    STDMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L *, D2D1_RECT_L *r, UINT32) const { *r = {0,0,8,4}; return S_OK; }
    STDMETHODIMP MapInputRectsToOutputRect(const D2D1_RECT_L *, const D2D1_RECT_L *, UINT32, D2D1_RECT_L *o, D2D1_RECT_L *q) { *o = {0,0,32,16}; *q = {}; return S_OK; }
    STDMETHODIMP MapInvalidRect(UINT32, D2D1_RECT_L, D2D1_RECT_L *o) const { *o = {0,0,32,16}; return S_OK; }
    STDMETHODIMP SetDrawInfo(ID2D1DrawInfo *d) {
        ID2D1VertexBuffer *vb = 0; di = d;
        static const D2D1_INPUT_ELEMENT_DESC el[] = {{"POS",0,DXGI_FORMAT_R32G32_FLOAT,0,0},{"COL",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,8}};
        static const float quad[] = {2,2, 10,2, 2,10, .1f,.1f, .5f,.1f, .1f,.5f};
        d->SetPixelShader(*g.ps, D2D1_PIXEL_OPTIONS_NONE);
        hr_vb = S_OK;
        if (g.buffer == 1) {
            D2D1_VERTEX_BUFFER_PROPERTIES p = {1, g_usage ? D2D1_VERTEX_USAGE_DYNAMIC : D2D1_VERTEX_USAGE_STATIC, (const BYTE*)tri, sizeof(tri)};
            D2D1_CUSTOM_VERTEX_BUFFER_PROPERTIES c = {(BYTE*)bvsc->GetBufferPointer(), (UINT32)bvsc->GetBufferSize(), el, 2, sizeof(V)};
            hr_vb = ec->CreateVertexBuffer(&p, NULL, &c, &vb);
        } else if (g.buffer == 2) {
            D2D1_VERTEX_BUFFER_PROPERTIES p = {1, D2D1_VERTEX_USAGE_STATIC, (const BYTE*)quad, sizeof(quad)};
            hr_vb = ec->CreateVertexBuffer(&p, NULL, NULL, &vb);
        }
        hr_svp = d->SetVertexProcessing(vb, (D2D1_VERTEX_OPTIONS)g.opt, g.blend ? &g.b : NULL, g.range ? &g.r : NULL, g.vs);
        if (vb) vb->Release();
        return S_OK; }
};
static HRESULT WINAPI make(IUnknown **o) { *o = (ID2D1EffectImpl *)new Fx; return S_OK; }

static ID2D1DeviceContext *ctx; static float got[2][4]; static int failures;
static ID2D1Bitmap1 *bmp(UINT w, UINT h, UINT opt, const void *data)
{
    D2D1_BITMAP_PROPERTIES1 p = {{DXGI_FORMAT_R32G32B32A32_FLOAT, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, (D2D1_BITMAP_OPTIONS)opt, NULL};
    ID2D1Bitmap1 *b = 0; D2D1_SIZE_U s = {w, h}; HRESULT hr = ctx->CreateBitmap(s, data, w * 16, &p, &b); if (hr) printf("bitmap %#lx\n", hr); return b;
}
static void run(const char *name, const D2D1_MATRIX_3X2_F *m = NULL)
{
    static float in[32][4]; for (int i = 0; i < 32; i++) { in[i][0] = (i % 8) / 8.0f; in[i][1] = (i / 8) / 4.0f; in[i][2] = .25f; in[i][3] = 1; } ID2D1Effect *fx = 0; ID2D1Image *img = 0; HRESULT hr;
    ID2D1Bitmap1 *src = bmp(8, 4, 0, in), *t = bmp(32, 16, D2D1_BITMAP_OPTIONS_TARGET, NULL), *rb = bmp(32, 16, 6, NULL);
    D2D1_MATRIX_3X2_F id; memset(&id, 0, sizeof(id)); ((float*)&id)[0] = ((float*)&id)[3] = 1;
    hr_vb = hr_svp = 0x1; memset(got, 0, sizeof(got));
    ctx->SetTarget(t); ctx->BeginDraw(); ctx->SetTransform(m ? m : &id);
    D2D1_COLOR_F c = {0,0,0,0}; ctx->Clear(&c);
    hr = ctx->CreateEffect(CLSID_Fx, &fx);
    if (hr) { printf("      %s: CreateEffect %#lx\n", name, hr); ctx->EndDraw(); return; }
    fx->SetInput(0, src); fx->GetOutput(&img); ctx->DrawImage(img, (D2D1_POINT_2F*)NULL, NULL, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ctx->EndDraw();
    D2D1_MAPPED_RECT mr; rb->CopyFromBitmap(NULL, t, NULL); if (rb->Map(D2D1_MAP_OPTIONS_READ, &mr)) return;
    memcpy(got[0], mr.bits + mr.pitch + 16, 16); memcpy(got[1], mr.bits + mr.pitch + 17 * 16, 16);
    rb->Unmap(); fflush(stdout);
}
/* what SetVertexProcessing() answers, then the pixel where two triangles overlap and one of the third's */
static void check(const char *name, HRESULT want, float r, float g_, float b, float a, bool third)
{
    const float w[4] = {r, g_, b, a}; bool ok;
    run(name); ok = hr_vb == S_OK && hr_svp == want;
    if (r >= 0) { for (int i = 0; i < 4; i++) ok = ok && got[0][i] - w[i] < .01f && w[i] - got[0][i] < .01f; ok = ok && (got[1][2] > .99f) == third; }
    printf("%s  %s", ok ? "PASS" : "FAIL", name);
    if (!ok) { failures++; printf(": %#lx, %.3f %.3f %.3f %.3f, third %.3f", hr_svp, got[0][0], got[0][1], got[0][2], got[0][3], got[1][2]); }
    printf("\n"); fflush(stdout);
}
static ID3DBlob *comp(const char *a, const char *b, const char *target)
{
    char s[4096]; ID3DBlob *o = 0, *e = 0; snprintf(s, sizeof(s), "%s%s", a, b);
    HRESULT hr = D3DCompile(s, strlen(s), 0, 0, 0, "main", target, 0, 0, &o, &e); if (hr) printf("compile %#lx %s\n", hr, e ? (char*)e->GetBufferPointer() : ""); return o;
}
#define SET(bu, v, p, o, us) memset(&g, 0, sizeof(g)); g.buffer = bu; g.vs = v; g.ps = p; g.opt = o; g.u = us;
int main(int argc, char **argv)
{
    ID3D11Device *d3d; IDXGIDevice *dx; ID2D1Factory1 *f; ID2D1Device *dev; HRESULT hr;
    hr = D3D11CreateDevice(0, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, 0, 0, D3D11_SDK_VERSION, &d3d, 0, 0);
    if (hr) hr = D3D11CreateDevice(0, D3D_DRIVER_TYPE_WARP, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, 0, 0, D3D11_SDK_VERSION, &d3d, 0, 0);
    printf("device %#lx level %#x\n", hr, d3d->GetFeatureLevel());
    d3d->QueryInterface(&dx); D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_F1, NULL, (void**)&f);
    f->CreateDevice(dx, &dev); dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &ctx);
    bvsb = comp(vs_head, vs_b, "vs_4_0"); bvsi = comp(vs_head, vs_i, "vs_4_0"); bvs = comp(vs_head, vs_def, "vs_4_0"); bvsc = comp(vs_head, vs_cust, "vs_4_0"); bps = comp("", ps_src, "ps_4_0"); bpsc = comp("", ps_scene, "ps_4_0");
    hr = f->RegisterEffectFromString(CLSID_Fx, L"<?xml version='1.0'?><Effect><Property name='DisplayName' type='string' value='x'/><Property name='Author' type='string' value='x'/>"
        L"<Property name='Category' type='string' value='x'/><Property name='Description' type='string' value='x'/><Inputs><Input name='Source'/></Inputs></Effect>", NULL, 0, make);
    printf("register %#lx\n", hr);
    const D2D1_BLEND_DESCRIPTION copy = {D2D1_BLEND_ONE, D2D1_BLEND_ZERO, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_ZERO, D2D1_BLEND_OPERATION_ADD, {1,1,1,1}};
    const D2D1_BLEND_DESCRIPTION add = {D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_ADD, {1,1,1,1}};
    const HRESULT inv = E_INVALIDARG, nf = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    SET(1, &ID_VSC, &ID_PS, 0, 0); check("triangles, blended over", S_OK, .25f, .5f, 0, .75f, true);
    g.opt = 4; g.blend = true; g.b = add; check("no overlap: over, whatever the blend", S_OK, .25f, .5f, 0, .75f, true);
    g.opt = 0; check("added", S_OK, .5f, .5f, 0, 1, true);
    g.b = copy; check("copied", S_OK, 0, .5f, 0, .5f, true);
    g.opt = 1; g.range = true; g.r = {0, 9}; check("copied, not cleared, whole range", S_OK, 0, .5f, 0, .5f, true);
    g.opt = 2; g.blend = false; check("depth buffer: the first stays", S_OK, .5f, 0, 0, .5f, true);
    g.opt = 0; g.r = {6, 3}; check("range 6+3", S_OK, 0, 0, 0, 0, true);
    g.r = {6, 6}; check("range past the end", inv, -1, 0, 0, 0, false);
    g.r = {6, 2}; check("range not of triangles", inv, -1, 0, 0, 0, false);
    g.r = {0, 0}; check("empty range", inv, -1, 0, 0, 0, false);
    g.range = false; g.opt = 1; check("not cleared, no blend", inv, -1, 0, 0, 0, false);
    g.opt = 6; check("depth buffer and no overlap", inv, -1, 0, 0, 0, false);
    g.opt = 16; check("unknown option", inv, -1, 0, 0, 0, false);
    SET(1, &ID_NONE, &ID_PS, 0, 0); check("unknown shader", nf, -1, 0, 0, 0, false);
    SET(1, &ID_PS, &ID_PS, 0, 0); check("a pixel shader's id", nf, -1, 0, 0, 0, false);
    SET(2, &ID_VS, &ID_PS, 0, 0); check("a buffer without a layout", inv, -1, 0, 0, 0, false);
    return failures;
}
