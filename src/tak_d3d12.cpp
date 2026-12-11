/**
 * @file tak_d3d12.cpp
 * @brief tsuicam adapter kit の Direct3D 12 での出力。
 *
 * ゲームの D3D12 のテクスチャを D3D11On12 で D3D11 向けに包み（ゲーム自身のデバイスとキューを使う）、
 * D3D11 の経路（コピー、反転、Spout2）で送る。
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d11on12.h>
#include <d3d12.h>

#include "tsuicam_kit.h"

namespace {

typedef HRESULT(WINAPI* On12CreateFn)(IUnknown*, UINT, const D3D_FEATURE_LEVEL*, UINT, IUnknown* const*, UINT, UINT,
                                       ID3D11Device**, ID3D11DeviceContext**, D3D_FEATURE_LEVEL*);

ID3D12Device* g_dev12 = nullptr;
ID3D11Device* g_dev11 = nullptr;
ID3D11DeviceContext* g_ctx11 = nullptr;
ID3D11On12Device* g_on12 = nullptr;
ID3D12Resource* g_wrappedSrc = nullptr;  // g_wrapped の元の D3D12 のテクスチャ
ID3D11Resource* g_wrapped = nullptr;
int g_wrappedState = -1;
bool g_failed = false;

void ReleaseWrapped() {
    if (g_wrapped) { g_wrapped->Release(); g_wrapped = nullptr; }
    g_wrappedSrc = nullptr;
    g_wrappedState = -1;
}

bool Init(ID3D12CommandQueue* queue, ID3D12Resource* tex) {
    if (FAILED(tex->GetDevice(__uuidof(ID3D12Device), (void**)&g_dev12))) return false;
    auto create = (On12CreateFn)GetProcAddress(GetModuleHandleA("d3d11.dll") ? GetModuleHandleA("d3d11.dll")
                                                                              : LoadLibraryA("d3d11.dll"),
                                               "D3D11On12CreateDevice");
    if (!create) return false;
    IUnknown* queues[] = {queue};
    if (FAILED(create(g_dev12, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, queues, 1, 0, &g_dev11, &g_ctx11,
                      nullptr)))
        return false;
    return SUCCEEDED(g_dev11->QueryInterface(__uuidof(ID3D11On12Device), (void**)&g_on12));
}

}  // namespace

void tak_shutdown_d3d12() {
    ReleaseWrapped();
    if (g_on12) { g_on12->Release(); g_on12 = nullptr; }
    if (g_ctx11) { g_ctx11->Release(); g_ctx11 = nullptr; }
    if (g_dev11) { g_dev11->Release(); g_dev11 = nullptr; }
    if (g_dev12) { g_dev12->Release(); g_dev12 = nullptr; }
    g_failed = false;
}

extern "C" {

TAK_API int tak_send_frame_d3d12(void* command_queue, void* texture, int state) {
    if (g_failed) return -1;
    auto* queue = static_cast<ID3D12CommandQueue*>(command_queue);
    auto* tex = static_cast<ID3D12Resource*>(texture);
    if (!queue || !tex) return -2;
    if (!g_on12 && !Init(queue, tex)) {
        g_failed = true;
        return -1;
    }
    if (tex != g_wrappedSrc || state != g_wrappedState) {
        ReleaseWrapped();
        D3D11_RESOURCE_FLAGS flags{};
        flags.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        auto st = (D3D12_RESOURCE_STATES)state;
        if (FAILED(g_on12->CreateWrappedResource(tex, &flags, st, st, __uuidof(ID3D11Resource), (void**)&g_wrapped)))
            return -4;
        g_wrappedSrc = tex;
        g_wrappedState = state;
    }
    g_on12->AcquireWrappedResources(&g_wrapped, 1);
    ID3D11Texture2D* t2d = nullptr;
    g_wrapped->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t2d);
    int r = t2d ? tak_send_frame_d3d11(t2d) : -2;
    if (t2d) t2d->Release();
    g_on12->ReleaseWrappedResources(&g_wrapped, 1);
    g_ctx11->Flush();  // コピーをゲームのキューに発行する
    return r;
}

}  // extern "C"
