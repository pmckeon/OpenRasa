// GammaPass.h - the display gamma: the finished frame copied to the swapchain through the game's gamma ramp (see shaders/gamma.hlsl).
#pragma once

#include <memory>
#include <SDL3/SDL.h>
#include "Gpu.h"

namespace render {

class GammaPass {
public:
    GammaPass(gpu::Device* device, gpu::TextureFormat targetFormat);
    ~GammaPass();
    GammaPass(const GammaPass&) = delete;
    GammaPass& operator=(const GammaPass&) = delete;

    // Draws source over target (its own render pass) with (c)^(1 / gamma) per channel.
    void draw(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, float gamma);

private:
    struct Impl;   // the backend's state (GammaPassVulkan.cpp)
    std::unique_ptr<Impl> impl_;
};

}  // namespace render
