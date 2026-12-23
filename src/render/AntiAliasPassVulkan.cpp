// AntiAliasPassVulkan.cpp - the Vulkan backend of AntiAliasPass.h.
#include "AntiAliasPass.h"
#include "GpuPipeline.h"
#include "Gpu.h"

#include "UiShaders.h"
#include "Renderer.h"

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
    if (!s) throw std::runtime_error(std::string("anti-alias shader: ") + gpu::GetError());
    return s;
}

}  // namespace

struct AntiAliasPass::Impl {
    gpu::Device* device_;
    gpu::Shader* vertex_ = nullptr;
    gpu::Shader* fragment_ = nullptr;
    gpu::GraphicsPipeline* pipeline_ = nullptr;
    gpu::Sampler* sampler_ = nullptr;
    gpu::Shader* fxaaFragment_ = nullptr;          // OpenRasa's FXAA (fxaa.hlsl)
    gpu::GraphicsPipeline* fxaaPipeline_ = nullptr;
    gpu::Sampler* linear_ = nullptr;               // bilinear, clamp (FXAA's taps between texels)
};

AntiAliasPass::AntiAliasPass(gpu::Device* device, gpu::TextureFormat targetFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device_ = device;
    impl_->vertex_ = shader(device, antialiasVertexDxil, sizeof antialiasVertexDxil, antialiasVertexSpirv, sizeof antialiasVertexSpirv, gpu::SHADERSTAGE_VERTEX, 0, 0);
    impl_->fragment_ = shader(device, antialiasFragmentDxil, sizeof antialiasFragmentDxil, antialiasFragmentSpirv, sizeof antialiasFragmentSpirv,
                       gpu::SHADERSTAGE_FRAGMENT, 1, 1);
    gpu::ColorTargetDescription target = {};
    target.format = targetFormat;
    gpu::GraphicsPipelineCreateInfo info = {};
    info.vertex_shader = impl_->vertex_;
    info.fragment_shader = impl_->fragment_;
    info.primitive_type = gpu::PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.cull_mode = gpu::CULLMODE_NONE;
    info.target_info.num_color_targets = 1;
    info.target_info.color_target_descriptions = &target;
    impl_->pipeline_ = gpu::CreateGraphicsPipeline(device, &info);
    if (!impl_->pipeline_) throw std::runtime_error(std::string("anti-alias pipeline: ") + gpu::GetError());
    impl_->fxaaFragment_ = shader(device, fxaaFragmentDxil, sizeof fxaaFragmentDxil, fxaaFragmentSpirv, sizeof fxaaFragmentSpirv,
                                  gpu::SHADERSTAGE_FRAGMENT, 1, 1);
    info.fragment_shader = impl_->fxaaFragment_;
    impl_->fxaaPipeline_ = gpu::CreateGraphicsPipeline(device, &info);
    if (!impl_->fxaaPipeline_) throw std::runtime_error(std::string("FXAA pipeline: ") + gpu::GetError());
    gpu::SamplerCreateInfo s = {};   // point sampling: one source texel per screen pixel
    s.min_filter = gpu::FILTER_NEAREST;
    s.mag_filter = gpu::FILTER_NEAREST;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = gpu::SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    impl_->sampler_ = gpu::CreateSampler(device, &s);
    s.min_filter = gpu::FILTER_LINEAR;
    s.mag_filter = gpu::FILTER_LINEAR;
    impl_->linear_ = gpu::CreateSampler(device, &s);
}

AntiAliasPass::~AntiAliasPass() {
    if (impl_->pipeline_) gpu::ReleaseGraphicsPipeline(impl_->device_, impl_->pipeline_);
    if (impl_->sampler_) gpu::ReleaseSampler(impl_->device_, impl_->sampler_);
    if (impl_->fxaaPipeline_) gpu::ReleaseGraphicsPipeline(impl_->device_, impl_->fxaaPipeline_);
    if (impl_->fxaaFragment_) gpu::ReleaseShader(impl_->device_, impl_->fxaaFragment_);
    if (impl_->linear_) gpu::ReleaseSampler(impl_->device_, impl_->linear_);
    if (impl_->vertex_) gpu::ReleaseShader(impl_->device_, impl_->vertex_);
    if (impl_->fragment_) gpu::ReleaseShader(impl_->device_, impl_->fragment_);
}

void AntiAliasPass::draw(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, int width, int height, bool fxaa) {
    gpu::ColorTargetInfo t = {};
    t.texture = target;
    t.load_op = gpu::LOADOP_DONT_CARE;
    t.store_op = gpu::STOREOP_STORE;
    gpu::RenderPass* pass = gpu::BeginRenderPass(commands, &t, 1, nullptr);
    gpu::BindGraphicsPipeline(pass, fxaa ? impl_->fxaaPipeline_ : impl_->pipeline_);
    gpu::TextureSamplerBinding binding = {source, fxaa ? impl_->linear_ : impl_->sampler_};
    countTextureBind();
    gpu::BindFragmentSamplers(pass, 0, &binding, 1);
    const float uniforms[4] = {1.0f / float(width > 0 ? width : 1), 1.0f / float(height > 0 ? height : 1), 0, 0};
    gpu::PushFragmentUniformData(commands, 0, uniforms, sizeof uniforms);
    countDraw(3);
    gpu::DrawPrimitives(pass, 3, 1, 0, 0);
    gpu::EndRenderPass(pass);
}

}  // namespace render
