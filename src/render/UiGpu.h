// UiGpu.h - draws UiCanvas's quads (Options::quads); the Vulkan backend (UiGpuVulkan.cpp): one draw per quad (shaders/ui.hlsl), scissored to its clip, with
// the pipeline of its blend (SRCALPHA / INVSRCALPHA, SRCALPHA / ONE, ONE / ONE). Textures are uploaded once per image (by its serial)
// and released when no quad has used them for a while.
#pragma once

#include <memory>
#include "../engine/UiCanvas.h"
#include "Gpu.h"

#include <SDL3/SDL.h>

#include <map>
#include <vector>

namespace render {

class UiGpu {
public:
    UiGpu(gpu::Device* device, gpu::TextureFormat targetFormat);
    ~UiGpu();
    UiGpu(const UiGpu&) = delete;
    UiGpu& operator=(const UiGpu&) = delete;

    // Uploads the textures the quads need (a copy pass on commands; call before the render pass).
    void prepare(gpu::CommandBuffer* commands, const std::vector<UiCanvas::Quad>& quads);
    // Draws the quads into an open render pass over a width x height target.
    void draw(gpu::CommandBuffer* commands, gpu::RenderPass* pass, const std::vector<UiCanvas::Quad>& quads, int width, int height);

private:
    struct Impl;   // the backend's state (UiGpuVulkan.cpp)
    std::unique_ptr<Impl> impl_;
};

}  // namespace render
