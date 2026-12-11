/**
 * @file tak_d3d11.cpp
 * @brief tsuicam adapter kit の Direct3D 11 での出力（Unity など D3D11 のエンジン向け）。
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <atomic>

#include "SpoutDX.h"  // Spout2 の DirectX 送信。この DLL に組み込む
#include "tsuicam_kit.h"

const char* tak_sender_name();  // tsuicam_kit.cpp
bool tak_flip_v();
bool tak_flip_h();

namespace {

constexpr double kMaxFps = 60.0;

spoutDX* g_dx = nullptr;
ID3D11Device* g_device = nullptr;
ID3D11Texture2D* g_copy = nullptr;  // 元が TYPELESS や sRGB のときの UNORM のコピー
D3D11_TEXTURE2D_DESC g_copyDesc{};
bool g_failed = false;
LARGE_INTEGER g_freq{}, g_last{};
std::atomic<void*> g_pending{nullptr};

// ---- 反転: 画面いっぱいの三角形で g_copy を g_flip に描く ----
ID3D11Texture2D* g_flip = nullptr;
ID3D11RenderTargetView* g_flipRtv = nullptr;
ID3D11ShaderResourceView* g_copySrv = nullptr;
ID3D11VertexShader* g_vs = nullptr;
ID3D11PixelShader* g_ps = nullptr;
ID3D11Buffer* g_cb = nullptr;
ID3D11SamplerState* g_sampler = nullptr;
ID3D11RasterizerState* g_raster = nullptr;
bool g_flipFailed = false;

const char kShader[] =
    "cbuffer F : register(b0) { float4 flip; };\n"
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "V vs(uint id : SV_VertexID) { V o; float2 uv = float2((id << 1) & 2, id & 2);\n"
    "  o.p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = uv; return o; }\n"
    "float4 ps(V i) : SV_Target { float2 uv = lerp(i.uv, 1 - i.uv, flip.xy); return t.Sample(s, uv); }\n";

typedef HRESULT(WINAPI* CompileFn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR,
                                   UINT, UINT, ID3DBlob**, ID3DBlob**);

bool InitFlip() {
    HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
    CompileFn compile = m ? (CompileFn)GetProcAddress(m, "D3DCompile") : nullptr;
    if (!compile) return false;
    ID3DBlob *vs = nullptr, *ps = nullptr;
    bool ok = SUCCEEDED(compile(kShader, sizeof kShader - 1, "tak", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vs, nullptr)) &&
              SUCCEEDED(compile(kShader, sizeof kShader - 1, "tak", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &ps, nullptr)) &&
              SUCCEEDED(g_device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs)) &&
              SUCCEEDED(g_device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps));
    if (vs) vs->Release();
    if (ps) ps->Release();
    if (!ok) return false;
    D3D11_BUFFER_DESC b{};
    b.ByteWidth = 16;
    b.Usage = D3D11_USAGE_DEFAULT;
    b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    return SUCCEEDED(g_device->CreateBuffer(&b, nullptr, &g_cb)) &&
           SUCCEEDED(g_device->CreateSamplerState(&sd, &g_sampler)) &&
           SUCCEEDED(g_device->CreateRasterizerState(&rd, &g_raster));
}

void ReleaseFlipTargets() {
    if (g_flipRtv) { g_flipRtv->Release(); g_flipRtv = nullptr; }
    if (g_flip) { g_flip->Release(); g_flip = nullptr; }
    if (g_copySrv) { g_copySrv->Release(); g_copySrv = nullptr; }
}

// g_copy を反転して g_flip に描く。触るパイプラインの状態は保存して元に戻す
ID3D11Texture2D* Flip(ID3D11DeviceContext* ctx, bool h, bool v) {
    if (!g_flip) {
        D3D11_TEXTURE2D_DESC d = g_copyDesc;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_device->CreateTexture2D(&d, nullptr, &g_flip)) ||
            FAILED(g_device->CreateRenderTargetView(g_flip, nullptr, &g_flipRtv)) ||
            FAILED(g_device->CreateShaderResourceView(g_copy, nullptr, &g_copySrv))) {
            ReleaseFlipTargets();
            return nullptr;
        }
    }
    float f[4] = {h ? 1.f : 0.f, v ? 1.f : 0.f, 0, 0};
    ctx->UpdateSubresource(g_cb, 0, nullptr, f, 0, 0);

    // 保存
    ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* dsv = nullptr;
    ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
    UINT nvp = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT vps[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    ctx->RSGetViewports(&nvp, vps);
    ID3D11RasterizerState* rs = nullptr;
    ctx->RSGetState(&rs);
    ID3D11BlendState* bs = nullptr;
    float bf[4];
    UINT mask = 0;
    ctx->OMGetBlendState(&bs, bf, &mask);
    ID3D11DepthStencilState* ds = nullptr;
    UINT sref = 0;
    ctx->OMGetDepthStencilState(&ds, &sref);
    ID3D11InputLayout* il = nullptr;
    ctx->IAGetInputLayout(&il);
    D3D11_PRIMITIVE_TOPOLOGY topo;
    ctx->IAGetPrimitiveTopology(&topo);
    ID3D11VertexShader* vs = nullptr;
    ctx->VSGetShader(&vs, nullptr, nullptr);
    ID3D11PixelShader* ps = nullptr;
    ctx->PSGetShader(&ps, nullptr, nullptr);
    ID3D11GeometryShader* gs = nullptr;
    ctx->GSGetShader(&gs, nullptr, nullptr);
    ID3D11ShaderResourceView* srv = nullptr;
    ctx->PSGetShaderResources(0, 1, &srv);
    ID3D11SamplerState* smp = nullptr;
    ctx->PSGetSamplers(0, 1, &smp);
    ID3D11Buffer* cb = nullptr;
    ctx->PSGetConstantBuffers(0, 1, &cb);

    // 描く
    D3D11_VIEWPORT vp{0, 0, (float)g_copyDesc.Width, (float)g_copyDesc.Height, 0, 1};
    ctx->OMSetRenderTargets(1, &g_flipRtv, nullptr);
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(g_raster);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(g_vs, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(g_ps, nullptr, 0);
    ctx->PSSetShaderResources(0, 1, &g_copySrv);
    ctx->PSSetSamplers(0, 1, &g_sampler);
    ctx->PSSetConstantBuffers(0, 1, &g_cb);
    ctx->Draw(3, 0);

    // 元に戻す
    ID3D11ShaderResourceView* none = nullptr;
    ctx->PSSetShaderResources(0, 1, srv ? &srv : &none);
    ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
    ctx->RSSetViewports(nvp, vps);
    ctx->RSSetState(rs);
    ctx->OMSetBlendState(bs, bf, mask);
    ctx->OMSetDepthStencilState(ds, sref);
    ctx->IASetInputLayout(il);
    ctx->IASetPrimitiveTopology(topo);
    ctx->VSSetShader(vs, nullptr, 0);
    ctx->GSSetShader(gs, nullptr, 0);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->PSSetSamplers(0, 1, &smp);
    ctx->PSSetConstantBuffers(0, 1, &cb);
    for (auto* r : rtvs) if (r) r->Release();
    for (IUnknown* u : {(IUnknown*)dsv, (IUnknown*)rs, (IUnknown*)bs, (IUnknown*)ds, (IUnknown*)il, (IUnknown*)vs,
                        (IUnknown*)ps, (IUnknown*)gs, (IUnknown*)srv, (IUnknown*)smp, (IUnknown*)cb})
        if (u) u->Release();
    return g_flip;
}

// Spout の受信側（OBS）は普通の UNORM のテクスチャを求めるが、Unity は TYPELESS や SRGB に描く
DXGI_FORMAT UnormOf(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
        default: return f;
    }
}

int Send(ID3D11Texture2D* tex) {
    if (g_failed) return -1;
    if (!tex) return -2;

    LARGE_INTEGER now;
    if (g_freq.QuadPart == 0) QueryPerformanceFrequency(&g_freq);
    QueryPerformanceCounter(&now);
    if (g_last.QuadPart != 0 && double(now.QuadPart - g_last.QuadPart) / double(g_freq.QuadPart) < 1.0 / kMaxFps - 0.001)
        return 0;
    g_last = now;

    ID3D11Device* dev = nullptr;
    tex->GetDevice(&dev);
    if (!dev) return -2;
    if (!g_dx) {
        g_dx = new spoutDX();
        if (!g_dx->OpenDirectX11(dev)) {
            dev->Release();
            g_failed = true;
            return -1;
        }
        g_dx->SetSenderName(tak_sender_name());
        g_device = dev;
        g_device->AddRef();
    }
    dev->Release();

    D3D11_TEXTURE2D_DESC d;
    tex->GetDesc(&d);
    ID3D11Texture2D* src = tex;
    DXGI_FORMAT unorm = UnormOf(d.Format);
    bool fh = tak_flip_h(), fv = tak_flip_v();
    bool flip = (fh || fv) && !g_flipFailed;
    if (unorm != d.Format || d.SampleDesc.Count > 1 || flip) {
        if (!g_copy || g_copyDesc.Width != d.Width || g_copyDesc.Height != d.Height || g_copyDesc.Format != unorm) {
            if (g_copy) g_copy->Release();
            g_copy = nullptr;
            ReleaseFlipTargets();
            g_copyDesc = D3D11_TEXTURE2D_DESC{};
            g_copyDesc.Width = d.Width;
            g_copyDesc.Height = d.Height;
            g_copyDesc.MipLevels = 1;
            g_copyDesc.ArraySize = 1;
            g_copyDesc.Format = unorm;
            g_copyDesc.SampleDesc.Count = 1;
            g_copyDesc.Usage = D3D11_USAGE_DEFAULT;
            g_copyDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(g_device->CreateTexture2D(&g_copyDesc, nullptr, &g_copy))) return -4;
        }
        ID3D11DeviceContext* ctx = nullptr;
        g_device->GetImmediateContext(&ctx);
        if (d.SampleDesc.Count > 1) ctx->ResolveSubresource(g_copy, 0, tex, 0, unorm);
        else ctx->CopyResource(g_copy, tex);
        src = g_copy;
        if (flip) {
            if (!g_vs && !InitFlip()) g_flipFailed = true;
            ID3D11Texture2D* f = g_flipFailed ? nullptr : Flip(ctx, fh, fv);
            if (f) src = f;
        }
        ctx->Release();
    }
    return g_dx->SendTexture(src) ? 1 : -3;
}

void __stdcall OnRenderEvent(int /*eventId*/) {
    Send(static_cast<ID3D11Texture2D*>(g_pending.load()));
}

}  // namespace

extern "C" {

TAK_API int tak_send_frame_d3d11(void* texture) {
    return Send(static_cast<ID3D11Texture2D*>(texture));
}

TAK_API void tak_set_frame_d3d11(void* texture) {
    g_pending.store(texture);
}

TAK_API void* tak_render_event_func(void) {
    return reinterpret_cast<void*>(&OnRenderEvent);
}

}  // extern "C"

void tak_shutdown_d3d11() {
    if (g_dx) {
        g_dx->ReleaseSender();
        delete g_dx;
        g_dx = nullptr;
    }
    ReleaseFlipTargets();
    for (IUnknown** u : {(IUnknown**)&g_vs, (IUnknown**)&g_ps, (IUnknown**)&g_cb, (IUnknown**)&g_sampler,
                         (IUnknown**)&g_raster})
        if (*u) { (*u)->Release(); *u = nullptr; }
    g_flipFailed = false;
    if (g_copy) { g_copy->Release(); g_copy = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}
