// AntiAliasPass.h - the game's software anti-aliasing (render settings bit 6 clear, see shaders/antialias.hlsl): the world's finished
// frame drawn into the UI frame through TRAntiAlias's edge blend.
#pragma once

#include <memory>
#include <SDL3/SDL.h>
#include "Gpu.h"

namespace render {

class AntiAliasPass {
public:
    AntiAliasPass(gpu::Device* device, gpu::TextureFormat targetFormat);
    ~AntiAliasPass();
    AntiAliasPass(const AntiAliasPass&) = delete;
    AntiAliasPass& operator=(const AntiAliasPass&) = delete;

    // Draws source (width x height, the same size as target) over target (its own render pass) through the edge blend, or with fxaa
    // through OpenRasa's FXAA (shaders/fxaa.hlsl; Client.Graphics.FXAA) instead.
    void draw(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, int width, int height, bool fxaa = false);

private:
    struct Impl;   // the backend's state (AntiAliasPassVulkan.cpp)
    std::unique_ptr<Impl> impl_;
};

}  // namespace render
