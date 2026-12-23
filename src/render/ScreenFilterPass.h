// ScreenFilterPass.h - the SCRF screen filters (shaders/screenfilter.hlsl): a copy of the finished world frame, drawn back over it through
// TRPostFX_ScreenFilter's pixel shader, blended SRCALPHA / INVSRCALPHA (technique 0) or SRCALPHA / ONE (technique 1).
#pragma once

#include <memory>
#include <SDL3/SDL.h>
#include "Gpu.h"

namespace render {

class ScreenFilterPass {
public:
    struct Filter {
        int base = 0;               // 0 Normal, 1 GreyScale, 2 White, 3 Red
        int variant = 0;            // 0 multiply, 1 add, 2 detail
        int technique = 0;          // 0 alpha blended, 1 additive
        float intensity = 0, alpha = 0, distortion = 0, overlayAlpha = 0;
        gpu::Texture* overlay = nullptr;    // nullptr: white
        gpu::Texture* distort = nullptr;    // nullptr: flat (0.5, 0.5)
    };

    ScreenFilterPass(gpu::Device* device, gpu::TextureFormat targetFormat);
    ~ScreenFilterPass();
    ScreenFilterPass(const ScreenFilterPass&) = delete;
    ScreenFilterPass& operator=(const ScreenFilterPass&) = delete;

    // Draws the filter over target (width x height), reading a copy of it.
    void draw(gpu::CommandBuffer* commands, gpu::Texture* target, int width, int height, const Filter& filter);

private:
    struct Impl;   // the backend's state (ScreenFilterPassVulkan.cpp)
    std::unique_ptr<Impl> impl_;
};

}  // namespace render
