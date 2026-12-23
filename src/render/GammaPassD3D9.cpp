// GammaPassD3D9.cpp - the Direct3D 9 backend of GammaPass.h: the game's own way - IDirect3DDevice9::SetGammaRamp (FUN_0059cec0) with
// (i / 255)^(1 / g) per channel (FUN_0059cfa0), which Direct3D 9 applies only to an exclusive fullscreen device (a window, or OpenRasa's
// borderless fullscreen, shows the frame as it is - as retail's window did). The frame itself is copied to the swapchain unchanged.
// main.cpp calls it every frame on this build, with gamma 1 when the ramp should be flat; the ramp is set again after a device reset.
#include "GammaPass.h"
#include "../gpu/GpuD3D9.h"

#include <cmath>
#include <memory>

namespace render {

struct GammaPass::Impl {
    gpu::Device* device = nullptr;
    float applied = -1.0f;   // the gamma the device's ramp holds (-1: not set since the device was made or reset)
};

GammaPass::GammaPass(gpu::Device* device, gpu::TextureFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device = device;
    Impl* impl = impl_.get();
    gpu::d3d9::addResetListener(device, impl, [impl](bool lost) {
        if (!lost) impl->applied = -1.0f;
    });
}

GammaPass::~GammaPass() { gpu::d3d9::removeResetListener(impl_->device, impl_.get()); }

void GammaPass::draw(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, float gamma) {
    if (IDirect3DDevice9* d = gpu::d3d9::device(impl_->device)) {
        if (!(gamma > 0.01f)) gamma = 1.0f;
        if (std::fabs(gamma - impl_->applied) > 1e-4f) {
            D3DGAMMARAMP ramp{};
            for (int i = 0; i < 256; ++i) {
                const double v = std::pow(double(i) / 255.0, 1.0 / double(gamma));
                const WORD w = WORD(std::lround(std::fmin(std::fmax(v, 0.0), 1.0) * 65535.0));
                ramp.red[i] = ramp.green[i] = ramp.blue[i] = w;
            }
            d->SetGammaRamp(0, D3DSGR_NO_CALIBRATION, &ramp);
            impl_->applied = gamma;
        }
    }
    IDirect3DSurface9* s = gpu::d3d9::surface(source);
    D3DSURFACE_DESC desc{};
    if (s) {
        s->GetDesc(&desc);
        s->Release();
    }
    gpu::BlitInfo blit{};
    blit.source.texture = source;
    blit.source.w = desc.Width;
    blit.source.h = desc.Height;
    blit.destination.texture = target;
    blit.destination.w = desc.Width;
    blit.destination.h = desc.Height;
    blit.load_op = gpu::LOADOP_DONT_CARE;
    blit.filter = gpu::FILTER_NEAREST;
    gpu::BlitTexture(commands, &blit);
}

}  // namespace render
