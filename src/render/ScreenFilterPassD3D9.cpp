// ScreenFilterPassD3D9.cpp - the Direct3D 9 backend of ScreenFilterPass.h: the game's own TRPostFX_ScreenFilter.fx (effects.glm, loaded
// by GameEffects) drawn over the finished world frame. Its two techniques are both named PostEffect_ScreenFilter - the first blends
// SRCALPHA / INVSRCALPHA, the second SRCALPHA / ONE (the filter's technique picks one by file order); the vertex shader passes the
// position on as the pixel's NDC (oT0 = v0), the pixel shader psShader[Mode] reads RenderTarget (a copy of the frame), OverlayTexture and
// DistortTexture, with Intensity, Alpha, Distortion, OverlayAlpha and RenderTargetSize (its preshader takes the reciprocal). Drawn as the
// same screen quad as the debug displays (D3D9Renderer::drawScreenQuad: FVF XYZ | DIFFUSE | TEX1, half a pixel up-left).
//
// The copy is X8R8G8B8, so its alpha reads 1: the shader multiplies the filter's alpha by the frame's, which the Vulkan backend takes as 1
// too (the game's own copy - GetFullScreenScratchRenderTarget, A8R8G8B8 - holds whatever alpha its frame had; NOT traced).
#include "ScreenFilterPass.h"
#include "GameEffects.h"
#include "../gpu/GpuD3D9.h"

#include <cstdio>
#include <memory>

namespace render {

namespace {

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

d3dx::D3DXHANDLE named(d3dx::ID3DXEffect* fx, const char* name) { return fx->GetParameterByName(nullptr, name); }

// A 1 x 1 managed texture of one colour (the filter's stand-in for a missing overlay / distortion map); survives a device reset.
IDirect3DTexture9* pixel(IDirect3DDevice9* d, D3DCOLOR colour) {
    IDirect3DTexture9* t = nullptr;
    if (FAILED(d->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr))) return nullptr;
    D3DLOCKED_RECT r{};
    if (SUCCEEDED(t->LockRect(0, &r, nullptr, 0))) {
        *static_cast<D3DCOLOR*>(r.pBits) = colour;
        t->UnlockRect(0);
    }
    return t;
}

}  // namespace

struct ScreenFilterPass::Impl {
    gpu::Device* device = nullptr;
    IDirect3DTexture9* copy = nullptr;    // D3DPOOL_DEFAULT render target: released when the device is lost
    int copyWidth = 0, copyHeight = 0;
    IDirect3DTexture9* white = nullptr;
    IDirect3DTexture9* flat = nullptr;
    bool reported = false;
};

ScreenFilterPass::ScreenFilterPass(gpu::Device* device, gpu::TextureFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device = device;
    Impl* impl = impl_.get();
    gpu::d3d9::addResetListener(device, impl, [impl](bool lost) {
        if (lost) {
            release(impl->copy);
            impl->copyWidth = impl->copyHeight = 0;
        }
    });
}

ScreenFilterPass::~ScreenFilterPass() {
    gpu::d3d9::removeResetListener(impl_->device, impl_.get());
    release(impl_->copy);
    release(impl_->white);
    release(impl_->flat);
}

void ScreenFilterPass::draw(gpu::CommandBuffer* commands, gpu::Texture* target, int width, int height, const Filter& filter) {
    if (width <= 0 || height <= 0) return;
    IDirect3DDevice9* d = gpu::d3d9::device(impl_->device);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(impl_->device);
    gamefx::Effect* effect = effects ? effects->effect("TRPostFX_ScreenFilter.fx") : nullptr;
    if (!d || !effect || effect->techniques.empty()) {
        if (!impl_->reported) std::fprintf(stderr, "[d3d9] screen filter: TRPostFX_ScreenFilter.fx not available\n");
        impl_->reported = true;
        return;
    }
    if (!impl_->white) impl_->white = pixel(d, D3DCOLOR_ARGB(255, 255, 255, 255));
    if (!impl_->flat) impl_->flat = pixel(d, D3DCOLOR_ARGB(255, 128, 128, 255));
    if (!impl_->copy || impl_->copyWidth != width || impl_->copyHeight != height) {
        release(impl_->copy);
        if (FAILED(d->CreateTexture(UINT(width), UINT(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &impl_->copy, nullptr)) &&
            FAILED(d->CreateTexture(UINT(width), UINT(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &impl_->copy, nullptr)))
            return;
        impl_->copyWidth = width;
        impl_->copyHeight = height;
    }

    // The frame so far into the copy, then the target bound (BeginRenderPass also begins the scene).
    IDirect3DSurface9* from = gpu::d3d9::surface(target);
    IDirect3DSurface9* to = nullptr;
    impl_->copy->GetSurfaceLevel(0, &to);
    if (from && to) d->StretchRect(from, nullptr, to, nullptr, D3DTEXF_NONE);
    release(from);
    release(to);

    gpu::ColorTargetInfo t = {};
    t.texture = target;
    t.load_op = gpu::LOADOP_LOAD;
    t.store_op = gpu::STOREOP_STORE;
    gpu::RenderPass* pass = gpu::BeginRenderPass(commands, &t, 1, nullptr);

    d3dx::ID3DXEffect* fx = effect->fx;
    const size_t technique = filter.technique == 1 && effect->techniques.size() > 1 ? 1 : 0;
    fx->SetTechnique(effect->techniques[technique].handle);
    if (d3dx::D3DXHANDLE h = named(fx, "Mode")) fx->SetInt(h, filter.base + 4 * filter.variant);
    if (d3dx::D3DXHANDLE h = named(fx, "Intensity")) fx->SetFloat(h, filter.intensity);
    if (d3dx::D3DXHANDLE h = named(fx, "Alpha")) fx->SetFloat(h, filter.alpha);
    if (d3dx::D3DXHANDLE h = named(fx, "Distortion")) fx->SetFloat(h, filter.distortion);
    if (d3dx::D3DXHANDLE h = named(fx, "OverlayAlpha")) fx->SetFloat(h, filter.overlayAlpha);
    if (d3dx::D3DXHANDLE h = named(fx, "RenderTargetSize")) {
        const float size[2] = {float(width), float(height)};
        fx->SetFloatArray(h, size, 2);
    }
    IDirect3DBaseTexture9* overlay = filter.overlay ? gpu::d3d9::texture(filter.overlay) : nullptr;
    IDirect3DBaseTexture9* distort = filter.distort ? gpu::d3d9::texture(filter.distort) : nullptr;
    if (d3dx::D3DXHANDLE h = named(fx, "RenderTarget")) fx->SetTexture(h, impl_->copy);
    if (d3dx::D3DXHANDLE h = named(fx, "OverlayTexture")) fx->SetTexture(h, overlay ? overlay : impl_->white);
    if (d3dx::D3DXHANDLE h = named(fx, "DistortTexture")) fx->SetTexture(h, distort ? distort : impl_->flat);

    struct Vertex {
        float x, y, z;
        DWORD colour;
        float u, v;
    };
    const float px = 1.0f / float(width), py = 1.0f / float(height);
    const Vertex quad[4] = {{-1 - px, 1 + py, 0, 0xFFFFFFFF, 0, 0},
                            {1 - px, 1 + py, 0, 0xFFFFFFFF, 1, 0},
                            {-1 - px, -1 + py, 0, 0xFFFFFFFF, 0, 1},
                            {1 - px, -1 + py, 0, 0xFFFFFFFF, 1, 1}};
    UINT passes = 0;
    if (SUCCEEDED(fx->Begin(&passes, 0))) {
        for (UINT p = 0; p < passes; ++p)
            if (SUCCEEDED(fx->BeginPass(p))) {
                // The pass sets ZENABLE / ZWRITEENABLE for the game's main depth buffer; this target has none bound.
                d->SetRenderState(D3DRS_ZENABLE, FALSE);
                d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
                d->SetVertexDeclaration(nullptr);
                d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
                d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
                fx->EndPass();
            }
        fx->End();
    }
    // Let go of the frame copy so the next StretchRect into it is not a read of a bound texture.
    if (d3dx::D3DXHANDLE h = named(fx, "RenderTarget")) fx->SetTexture(h, nullptr);
    gpu::EndRenderPass(pass);
}

}  // namespace render
