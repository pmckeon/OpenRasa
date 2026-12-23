// UiGpuD3D9.cpp - the Direct3D 9 backend of UiGpu.h: UiCanvas's quads drawn with the fixed-function pipeline (pre-transformed vertices,
// texture stages) - stage 0 the image x the quad's colour, stage 1 the mask, stage 2 the TRUIBackgroundMask / radar mouse mask, the blend as
// the UI effects set it. An interim stand-in until the d3d9 build runs the game's own UI effects (PalUIDefault, PalUIMultiTex,
// TRUIBackgroundMask ...): not reproduced here - a tiled region of a texture atlas (drawn stretched) and ui.hlsl's wrap of animated regions.
#include "UiGpu.h"
#include "../gpu/GpuD3D9.h"
#include "Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

namespace render {

struct UiGpu::Impl {
    gpu::Texture* texture(const UiCanvas::Image* image);
    gpu::Device* device_ = nullptr;
    gpu::Texture* white_ = nullptr;
    struct Entry {
        gpu::Texture* texture = nullptr;
        uint64_t lastUsed = 0;
    };
    std::map<uint64_t, Entry> textures_;        // by image serial
    std::vector<const UiCanvas::Image*> pending_;   // to upload in prepare()
    uint64_t frame_ = 0;
    // The frame's UI vertices, written once a frame (D3DLOCK_DISCARD) and drawn per batch with DrawPrimitive: DrawPrimitiveUP copied
    // every batch through the runtime separately - about 30 us a batch on VMware's XP driver. A DEFAULT-pool buffer: let go before a
    // device reset and made again after.
    IDirect3DVertexBuffer9* vertexBuffer_ = nullptr;
    UINT vertexCapacity_ = 0;
};

namespace {

struct Vertex {
    float x, y, z, rhw;
    D3DCOLOR colour;
    float u0, v0;     // the image
    float u1, v1;     // the mask (the quad's 0..1)
    float u2, v2;     // the mouse mask
};
constexpr DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX3;

DWORD byte(float v) { return DWORD(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

}  // namespace

UiGpu::UiGpu(gpu::Device* device, gpu::TextureFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device_ = device;
    static UiCanvas::Image white;
    white.width = white.height = 1;
    white.rgba = {255, 255, 255, 255};
    white.serial = 0;
    impl_->white_ = impl_->texture(&white);   // queued for the first prepare()
    Impl* m = impl_.get();
    gpu::d3d9::addResetListener(device, m, [m](bool lost) {
        if (lost && m->vertexBuffer_) {
            m->vertexBuffer_->Release();
            m->vertexBuffer_ = nullptr;
            m->vertexCapacity_ = 0;
        }
    });
}

UiGpu::~UiGpu() {
    gpu::d3d9::removeResetListener(impl_->device_, impl_.get());
    if (impl_->vertexBuffer_) impl_->vertexBuffer_->Release();
    for (auto& e : impl_->textures_) gpu::ReleaseTexture(impl_->device_, e.second.texture);
}

gpu::Texture* UiGpu::Impl::texture(const UiCanvas::Image* image) {
    auto it = textures_.find(image->serial);
    if (it != textures_.end()) {
        it->second.lastUsed = frame_;
        return it->second.texture;
    }
    gpu::TextureCreateInfo info = {};
    info.type = gpu::TEXTURETYPE_2D;
    info.format = gpu::TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = gpu::TEXTUREUSAGE_SAMPLER;
    info.width = uint32_t(std::max(image->width, 1));
    info.height = uint32_t(std::max(image->height, 1));
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    gpu::Texture* t = gpu::CreateTexture(device_, &info);
    if (!t) std::fprintf(stderr, "[ui] no texture for %s (%u x %u)\n", image->file.c_str(), info.width, info.height);
    textures_[image->serial] = {t, frame_};
    pending_.push_back(image);
    return t;
}

void UiGpu::prepare(gpu::CommandBuffer* commands, const std::vector<UiCanvas::Quad>& quads) {
    Impl& m = *impl_;
    ++m.frame_;
    for (const UiCanvas::Quad& q : quads)
        for (const UiCanvas::Image* image : {q.image, q.mask, q.mouseMask})
            if (image) m.texture(image);
    for (auto it = m.textures_.begin(); it != m.textures_.end();) {
        if (it->second.texture != m.white_ && m.frame_ - it->second.lastUsed > 600) {
            gpu::ReleaseTexture(m.device_, it->second.texture);
            it = m.textures_.erase(it);
        } else {
            ++it;
        }
    }
    if (m.pending_.empty()) return;
    gpu::CopyPass* copy = gpu::BeginCopyPass(commands);
    for (const UiCanvas::Image* image : m.pending_) {
        auto it = m.textures_.find(image->serial);
        if (it == m.textures_.end() || !it->second.texture || image->pixels().size() < size_t(image->width) * size_t(image->height) * 4) {
            continue;
        }
        // The XP VM (VMware SVGA II) drew a correctly uploaded 1024 x 1024 managed texture black when it was uploaded with 11 - 26 MB of
        // texture memory left (the map window after some play); a device reset (alt-tab) made it draw - the runtime's system copy was
        // right (read back), the video copy was not. EvictManagedResources does the managed-pool part of that reset: every managed
        // resource is put back into video memory on its next use. VERIFIED on the VM 2026-12-04 (fired 4 times, the map drew each time).
        if (image->width >= 512 && image->height >= 512) {
            IDirect3DDevice9* dev = gpu::d3d9::device(m.device_);
            if (dev && dev->GetAvailableTextureMem() < (64u << 20)) {
                HRESULT hr = dev->EvictManagedResources();
                std::fprintf(stderr, "[ui] texture memory low: evicted managed resources (0x%08lx), now %u MB free\n", (unsigned long)hr,
                             dev->GetAvailableTextureMem() >> 20);
            }
        }
        gpu::TransferBufferCreateInfo tb = {};
        tb.usage = gpu::TRANSFERBUFFERUSAGE_UPLOAD;
        tb.size = uint32_t(image->pixels().size());
        gpu::TransferBuffer* buffer = gpu::CreateTransferBuffer(m.device_, &tb);
        std::memcpy(gpu::MapTransferBuffer(m.device_, buffer, false), image->rgba.data(), image->rgba.size());
        image->dropPixels();   // the GPU has them now; a file image decodes again if it is uploaded again
        gpu::UnmapTransferBuffer(m.device_, buffer);
        gpu::TextureTransferInfo from = {};
        from.transfer_buffer = buffer;
        gpu::TextureRegion to = {};
        to.texture = it->second.texture;
        to.w = uint32_t(image->width);
        to.h = uint32_t(image->height);
        to.d = 1;
        gpu::UploadToTexture(copy, &from, &to, false);
        gpu::ReleaseTransferBuffer(m.device_, buffer);
    }
    gpu::EndCopyPass(copy);
    m.pending_.clear();
}

void UiGpu::draw(gpu::CommandBuffer*, gpu::RenderPass*, const std::vector<UiCanvas::Quad>& quads, int width, int height) {
    Impl& m = *impl_;
    IDirect3DDevice9* d = gpu::d3d9::device(m.device_);
    if (!d) return;
    d->SetFVF(kFvf);
    d->SetVertexShader(nullptr);
    d->SetPixelShader(nullptr);
    d->SetRenderState(D3DRS_ZENABLE, FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    for (DWORD s = 0; s < 3; ++s) {
        d->SetSamplerState(s, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        d->SetSamplerState(s, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        d->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d->SetTextureStageState(s, D3DTSS_TEXCOORDINDEX, s);
        d->SetTextureStageState(s, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    // Batched (2026-11-19): every quad was its own DrawPrimitiveUP with a scissor rectangle and a dozen state calls - about 11 ms a frame
    // for the world HUD on VMware's XP driver. Each quad is now clipped to its clip rectangle on the CPU (its texture coordinates are
    // affine in the pixel position, rotated ones too, so the clipped corners carry the same values the scissored pixels had; the
    // edges are whole pixels, so the same pixel centres are covered) and consecutive quads with the same textures, blend and address
    // mode go out as one triangle list, in order.
    struct Key {
        IDirect3DBaseTexture9* main = nullptr;
        IDirect3DBaseTexture9* mask = nullptr;
        IDirect3DBaseTexture9* mouse = nullptr;
        bool radar = false;
        int blend = -1;
        DWORD address = 0;
        bool operator==(const Key& o) const {
            return main == o.main && mask == o.mask && mouse == o.mouse && radar == o.radar && blend == o.blend && address == o.address;
        }
    };
    Key current;
    bool haveState = false;
    static std::vector<Vertex> batch;   // the UI is drawn on the main thread only
    batch.clear();
    struct Run {
        Key key;
        size_t start = 0, count = 0;
    };
    static std::vector<Run> runs;
    runs.clear();
    size_t runStart = 0;
    auto flush = [&] {
        if (batch.size() > runStart) runs.push_back({current, runStart, batch.size() - runStart});
        runStart = batch.size();
    };
    auto applyState = [&](const Key& k) {
        if (!haveState || k.blend != current.blend) {
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, k.blend == 3 ? FALSE : TRUE);
            d->SetRenderState(D3DRS_SRCBLEND, k.blend == 2 ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
            d->SetRenderState(D3DRS_DESTBLEND, k.blend == 0 ? D3DBLEND_INVSRCALPHA : D3DBLEND_ONE);
        }
        d->SetTexture(0, k.main);
        if (!haveState || k.address != current.address) {
            d->SetSamplerState(0, D3DSAMP_ADDRESSU, k.address);
            d->SetSamplerState(0, D3DSAMP_ADDRESSV, k.address);
        }
        DWORD stage = 1;
        if (k.mask) {
            d->SetTexture(stage, k.mask);
            d->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            d->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            d->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, 1);
            d->SetTextureStageState(stage, D3DTSS_COLOROP, D3DTOP_MODULATE);
            d->SetTextureStageState(stage, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(stage, D3DTSS_COLORARG2, D3DTA_CURRENT);
            d->SetTextureStageState(stage, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
            d->SetTextureStageState(stage, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(stage, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
            ++stage;
        }
        if (k.mouse) {
            d->SetTexture(stage, k.mouse);
            d->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            d->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
            d->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, 2);
            d->SetTextureStageState(stage, D3DTSS_COLOROP, D3DTOP_MODULATE);
            d->SetTextureStageState(stage, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(stage, D3DTSS_COLORARG2, D3DTA_CURRENT);
            d->SetTextureStageState(stage, D3DTSS_ALPHAOP, k.radar ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
            d->SetTextureStageState(stage, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(stage, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
            ++stage;
        }
        d->SetTextureStageState(stage, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d->SetTextureStageState(stage, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        current = k;
        haveState = true;
    };
    for (const UiCanvas::Quad& q : quads) {
        const int x0 = std::max({q.clip.x0, q.rect.x0, 0}), y0 = std::max({q.clip.y0, q.rect.y0, 0});
        const int x1 = std::min({q.clip.x1, q.rect.x1, width}), y1 = std::min({q.clip.y1, q.rect.y1, height});
        if (x1 <= x0 || y1 <= y0) continue;
        if ((q.scene || q.movie) && !q.texture) continue;
        const float rw = float(q.rect.x1 - q.rect.x0), rh = float(q.rect.y1 - q.rect.y0);
        gpu::Texture* main = q.texture ? static_cast<gpu::Texture*>(q.texture) : q.image ? m.texture(q.image) : m.white_;
        const bool tiled = (q.tileU > 0 || q.tileV > 0) && q.region[0] <= 0.0f && q.region[1] <= 0.0f && q.region[2] >= 1.0f && q.region[3] >= 1.0f;
        Key key;
        key.main = gpu::d3d9::texture(main);
        key.mask = q.mask ? gpu::d3d9::texture(m.texture(q.mask)) : nullptr;
        key.mouse = q.mouseMask ? gpu::d3d9::texture(m.texture(q.mouseMask)) : nullptr;
        key.radar = q.mouseMask && q.radarMask;
        key.blend = q.blend;
        key.address = tiled || q.wrap ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP;
        if (!haveState || !(key == current)) {
            flush();
            current = key;
            haveState = true;
        }
        // ONE / ONE draws output alpha 1 (ui.hlsl flags.z): only the colour matters for that blend.
        const D3DCOLOR colour = D3DCOLOR_ARGB(byte(q.colour[3]), byte(q.colour[0]), byte(q.colour[1]), byte(q.colour[2]));
        const float mouseSize = std::max(q.mouseSize, 1.0f);
        Vertex v[4];
        const int px[2] = {x0, x1}, py[2] = {y0, y1};
        for (int k = 0; k < 4; ++k) {
            const float fx = float(px[k & 1]), fy = float(py[k >> 1]);
            const float qx = (fx - float(q.rect.x0)) / rw, qy = (fy - float(q.rect.y0)) / rh;   // the quad's 0..1 at the clipped corner
            float rx = qx, ry = qy;
            if (q.rotate) {
                const float dx = qx - q.rotation[2], dy = qy - q.rotation[3];
                rx = dx * q.rotation[0] - dy * q.rotation[1] + q.rotation[2];
                ry = dx * q.rotation[1] + dy * q.rotation[0] + q.rotation[3];
            }
            Vertex& o = v[k];
            o.x = fx - 0.5f;   // Direct3D 9 pixel centres
            o.y = fy - 0.5f;
            o.z = 0;
            o.rhw = 1;
            o.colour = colour;
            if (tiled) {
                o.u0 = q.tileU > 0 ? qx * q.tileU : rx;
                o.v0 = q.tileV > 0 ? qy * q.tileV : ry;
            } else {
                o.u0 = q.region[0] + (q.region[2] - q.region[0]) * rx;
                o.v0 = q.region[1] + (q.region[3] - q.region[1]) * ry;
            }
            o.u1 = qx;
            o.v1 = qy;
            o.u2 = (fx - q.mouseX) / mouseSize + 0.5f;
            o.v2 = (fy - q.mouseY) / mouseSize + 0.5f;
        }
        for (int k : {0, 1, 2, 2, 1, 3}) batch.push_back(v[k]);
    }
    flush();
    if (runs.empty()) {
        for (DWORD s = 0; s < 3; ++s) d->SetTexture(s, nullptr);
        return;
    }
    // The vertices into the frame's buffer (grown in powers of two), else drawn from memory as before.
    bool buffered = false;
    if (batch.size() > m.vertexCapacity_) {
        if (m.vertexBuffer_) m.vertexBuffer_->Release();
        m.vertexBuffer_ = nullptr;
        m.vertexCapacity_ = 0;
        UINT capacity = 4096;
        while (capacity < batch.size()) capacity *= 2;
        if (SUCCEEDED(d->CreateVertexBuffer(capacity * UINT(sizeof(Vertex)), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, kFvf, D3DPOOL_DEFAULT,
                                            &m.vertexBuffer_, nullptr)))
            m.vertexCapacity_ = capacity;
    }
    if (m.vertexBuffer_) {
        void* p = nullptr;
        if (SUCCEEDED(m.vertexBuffer_->Lock(0, UINT(batch.size() * sizeof(Vertex)), &p, D3DLOCK_DISCARD))) {
            std::memcpy(p, batch.data(), batch.size() * sizeof(Vertex));
            m.vertexBuffer_->Unlock();
            d->SetStreamSource(0, m.vertexBuffer_, 0, UINT(sizeof(Vertex)));
            buffered = true;
        }
    }
    haveState = false;
    for (const Run& r : runs) {
        applyState(r.key);
        countTextureBind();
        countDraw(uint32_t(r.count));
        if (buffered) d->DrawPrimitive(D3DPT_TRIANGLELIST, UINT(r.start), UINT(r.count / 3));
        else d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, UINT(r.count / 3), &batch[r.start], sizeof(Vertex));
    }
    if (buffered) d->SetStreamSource(0, nullptr, 0, 0);
    for (DWORD s = 0; s < 3; ++s) d->SetTexture(s, nullptr);
}

}  // namespace render
