// ScreenFilterPassVulkan.cpp - the Vulkan backend of ScreenFilterPass.h.
#include "ScreenFilterPass.h"
#include "GpuPipeline.h"
#include "Gpu.h"

#include "UiShaders.h"
#include "Renderer.h"

#include <cstring>
#include <stdexcept>
#include <memory>
#include <string>

namespace render {
namespace {

gpu::Shader* shader(gpu::Device* device, const unsigned char* dxil, size_t dxilSize, const unsigned char* spirv, size_t spirvSize,
                      gpu::ShaderStage stage, uint32_t samplers, uint32_t uniforms) {
    const gpu::ShaderFormat formats = gpu::GetShaderFormats(device);
    gpu::ShaderCreateInfo info = {};
    if (formats & gpu::SHADERFORMAT_SPIRV) {
        info.code = spirv;
        info.code_size = spirvSize;
        info.format = gpu::SHADERFORMAT_SPIRV;
    } else {
        info.code = dxil;
        info.code_size = dxilSize;
        info.format = gpu::SHADERFORMAT_DXIL;
    }
    info.entrypoint = stage == gpu::SHADERSTAGE_VERTEX ? "vsMain" : "psMain";
    info.stage = stage;
    info.num_samplers = samplers;
    info.num_uniform_buffers = uniforms;
    gpu::Shader* s = gpu::CreateShader(device, &info);
    if (!s) throw std::runtime_error(std::string("screen filter shader: ") + gpu::GetError());
    return s;
}

// A 1 x 1 RGBA8 texture of one colour (the filter's stand-in when its overlay / distortion map is missing).
gpu::Texture* pixel(gpu::Device* device, const uint8_t rgba[4]) {
    gpu::TextureCreateInfo info = {};
    info.type = gpu::TEXTURETYPE_2D;
    info.format = gpu::TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = gpu::TEXTUREUSAGE_SAMPLER;
    info.width = info.height = 1;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    gpu::Texture* texture = gpu::CreateTexture(device, &info);
    gpu::TransferBufferCreateInfo t = {};
    t.usage = gpu::TRANSFERBUFFERUSAGE_UPLOAD;
    t.size = 4;
    gpu::TransferBuffer* transfer = gpu::CreateTransferBuffer(device, &t);
    if (!texture || !transfer) throw std::runtime_error(std::string("screen filter texture: ") + gpu::GetError());
    std::memcpy(gpu::MapTransferBuffer(device, transfer, false), rgba, 4);
    gpu::UnmapTransferBuffer(device, transfer);
    gpu::CommandBuffer* commands = gpu::AcquireCommandBuffer(device);
    gpu::CopyPass* copy = gpu::BeginCopyPass(commands);
    gpu::TextureTransferInfo source = {};
    source.transfer_buffer = transfer;
    gpu::TextureRegion region = {};
    region.texture = texture;
    region.w = region.h = region.d = 1;
    gpu::UploadToTexture(copy, &source, &region, false);
    gpu::EndCopyPass(copy);
    gpu::SubmitCommandBuffer(commands);
    gpu::ReleaseTransferBuffer(device, transfer);
    return texture;
}

}  // namespace

struct ScreenFilterPass::Impl {
    gpu::Device* device_;
    gpu::TextureFormat format_;
    gpu::Shader* vertex_ = nullptr;
    gpu::Shader* fragment_ = nullptr;
    gpu::GraphicsPipeline* blended_ = nullptr;
    gpu::GraphicsPipeline* additive_ = nullptr;
    gpu::Sampler* clamp_ = nullptr;
    gpu::Sampler* wrap_ = nullptr;
    gpu::Texture* copy_ = nullptr;
    gpu::Texture* white_ = nullptr;
    gpu::Texture* flat_ = nullptr;
    int copyWidth_ = 0, copyHeight_ = 0;
};

ScreenFilterPass::ScreenFilterPass(gpu::Device* device, gpu::TextureFormat targetFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device_ = device;
    impl_->format_ = targetFormat;
    impl_->vertex_ = shader(device, screenFilterVertexDxil, sizeof screenFilterVertexDxil, screenFilterVertexSpirv, sizeof screenFilterVertexSpirv,
                     gpu::SHADERSTAGE_VERTEX, 0, 0);
    impl_->fragment_ = shader(device, screenFilterFragmentDxil, sizeof screenFilterFragmentDxil, screenFilterFragmentSpirv,
                       sizeof screenFilterFragmentSpirv, gpu::SHADERSTAGE_FRAGMENT, 3, 1);
    for (int additive = 0; additive < 2; ++additive) {
        gpu::ColorTargetDescription target = {};
        target.format = targetFormat;
        target.blend_state.enable_blend = true;
        target.blend_state.src_color_blendfactor = gpu::BLENDFACTOR_SRC_ALPHA;
        target.blend_state.dst_color_blendfactor = additive ? gpu::BLENDFACTOR_ONE : gpu::BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.color_blend_op = gpu::BLENDOP_ADD;
        target.blend_state.src_alpha_blendfactor = gpu::BLENDFACTOR_ZERO;   // the frame keeps its alpha
        target.blend_state.dst_alpha_blendfactor = gpu::BLENDFACTOR_ONE;
        target.blend_state.alpha_blend_op = gpu::BLENDOP_ADD;
        gpu::GraphicsPipelineCreateInfo info = {};
        info.vertex_shader = impl_->vertex_;
        info.fragment_shader = impl_->fragment_;
        info.primitive_type = gpu::PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = gpu::CULLMODE_NONE;
        info.target_info.num_color_targets = 1;
        info.target_info.color_target_descriptions = &target;
        (additive ? impl_->additive_ : impl_->blended_) = gpu::CreateGraphicsPipeline(device, &info);
        if (!(additive ? impl_->additive_ : impl_->blended_)) throw std::runtime_error(std::string("screen filter pipeline: ") + gpu::GetError());
    }
    gpu::SamplerCreateInfo s = {};
    s.min_filter = s.mag_filter = gpu::FILTER_LINEAR;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = gpu::SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    impl_->clamp_ = gpu::CreateSampler(device, &s);
    s.address_mode_u = s.address_mode_v = s.address_mode_w = gpu::SAMPLERADDRESSMODE_REPEAT;   // sampler states NOT traced
    impl_->wrap_ = gpu::CreateSampler(device, &s);
    const uint8_t white[4] = {255, 255, 255, 255}, flat[4] = {128, 128, 255, 255};
    impl_->white_ = pixel(device, white);
    impl_->flat_ = pixel(device, flat);
}

ScreenFilterPass::~ScreenFilterPass() {
    for (gpu::GraphicsPipeline* p : {impl_->blended_, impl_->additive_})
        if (p) gpu::ReleaseGraphicsPipeline(impl_->device_, p);
    for (gpu::Sampler* s : {impl_->clamp_, impl_->wrap_})
        if (s) gpu::ReleaseSampler(impl_->device_, s);
    for (gpu::Texture* t : {impl_->copy_, impl_->white_, impl_->flat_})
        if (t) gpu::ReleaseTexture(impl_->device_, t);
    if (impl_->vertex_) gpu::ReleaseShader(impl_->device_, impl_->vertex_);
    if (impl_->fragment_) gpu::ReleaseShader(impl_->device_, impl_->fragment_);
}

void ScreenFilterPass::draw(gpu::CommandBuffer* commands, gpu::Texture* target, int width, int height, const Filter& filter) {
    if (width <= 0 || height <= 0) return;
    if (!impl_->copy_ || impl_->copyWidth_ != width || impl_->copyHeight_ != height) {
        if (impl_->copy_) gpu::ReleaseTexture(impl_->device_, impl_->copy_);
        gpu::TextureCreateInfo info = {};
        info.type = gpu::TEXTURETYPE_2D;
        info.format = impl_->format_;
        info.usage = gpu::TEXTUREUSAGE_SAMPLER;
        info.width = Uint32(width);
        info.height = Uint32(height);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        impl_->copy_ = gpu::CreateTexture(impl_->device_, &info);
        impl_->copyWidth_ = width;
        impl_->copyHeight_ = height;
        if (!impl_->copy_) return;
    }
    // The game's RenderTarget: a copy of the frame so far (WaterPhase::InitRefractionScene's).
    gpu::CopyPass* copy = gpu::BeginCopyPass(commands);
    gpu::TextureLocation from = {}, to = {};
    from.texture = target;
    to.texture = impl_->copy_;
    gpu::CopyTextureToTexture(copy, &from, &to, Uint32(width), Uint32(height), 1, false);
    gpu::EndCopyPass(copy);

    gpu::ColorTargetInfo t = {};
    t.texture = target;
    t.load_op = gpu::LOADOP_LOAD;
    t.store_op = gpu::STOREOP_STORE;
    gpu::RenderPass* pass = gpu::BeginRenderPass(commands, &t, 1, nullptr);
    gpu::BindGraphicsPipeline(pass, filter.technique == 1 ? impl_->additive_ : impl_->blended_);
    const gpu::TextureSamplerBinding bindings[3] = {{impl_->copy_, impl_->clamp_}, {filter.overlay ? filter.overlay : impl_->white_, impl_->wrap_},
                                                      {filter.distort ? filter.distort : impl_->flat_, impl_->wrap_}};
    for (int k = 0; k < 3; ++k) countTextureBind();
    gpu::BindFragmentSamplers(pass, 0, bindings, 3);
    const float uniforms[12] = {1.0f / float(width), 1.0f / float(height), 0, 0,
                                filter.intensity, filter.alpha, filter.distortion, filter.overlayAlpha,
                                float(filter.base), float(filter.variant), 0, 0};
    gpu::PushFragmentUniformData(commands, 0, uniforms, sizeof uniforms);
    countDraw(3);
    gpu::DrawPrimitives(pass, 3, 1, 0, 0);
    gpu::EndRenderPass(pass);
}

}  // namespace render
