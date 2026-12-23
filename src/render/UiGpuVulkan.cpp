// UiGpuVulkan.cpp - the Vulkan backend of UiGpu.h.
#include "UiGpu.h"
#include "GpuPipeline.h"
#include "Gpu.h"

#include "UiShaders.h"
#include "Renderer.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace render {
namespace {

struct VertexUniforms {
    float rect[4];
    float screen[4];
};
struct FragmentUniforms {
    float colour[4];
    float region[4];
    float tiling[4];
    float rotation[4];
    float mouse[4];
    float flags[4];
};

gpu::Shader* shader(gpu::Device* device, const unsigned char* dxil, size_t dxilSize, const unsigned char* spirv, size_t spirvSize,
                      const char* entry, gpu::ShaderStage stage, uint32_t samplers) {
    const gpu::ShaderFormat formats = gpu::GetShaderFormats(device);
    gpu::ShaderCreateInfo info = {};
    if (formats & gpu::SHADERFORMAT_SPIRV) {
        info.code = spirv;
        info.code_size = spirvSize;
        info.format = gpu::SHADERFORMAT_SPIRV;
    } else if (formats & gpu::SHADERFORMAT_DXIL) {
        info.code = dxil;
        info.code_size = dxilSize;
        info.format = gpu::SHADERFORMAT_DXIL;
    } else {
        throw std::runtime_error("UI: the GPU takes neither SPIR-V nor DXIL shaders");
    }
    info.entrypoint = entry;
    info.stage = stage;
    info.num_samplers = samplers;
    info.num_uniform_buffers = 1;
    gpu::Shader* s = gpu::CreateShader(device, &info);
    if (!s) throw std::runtime_error(std::string("UI shader: ") + gpu::GetError());
    return s;
}

}  // namespace

struct UiGpu::Impl {
    gpu::Texture* texture(const UiCanvas::Image* image);
    gpu::Device* device_;
    gpu::Shader* vertex_ = nullptr;
    gpu::Shader* fragment_ = nullptr;
    gpu::GraphicsPipeline* pipelines_[4] = {};   // UiCanvas::Quad::blend 0 - 3
    gpu::Sampler* sampler_ = nullptr;
    gpu::Texture* white_ = nullptr;
    struct Entry {
        gpu::Texture* texture = nullptr;
        uint64_t lastUsed = 0;
    };
    std::map<uint64_t, Entry> textures_;        // by image serial
    std::vector<const UiCanvas::Image*> pending_;   // to upload in prepare()
    uint64_t frame_ = 0;
};

UiGpu::UiGpu(gpu::Device* device, gpu::TextureFormat targetFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device_ = device;
    impl_->vertex_ = shader(device, uiVertexDxil, sizeof uiVertexDxil, uiVertexSpirv, sizeof uiVertexSpirv, "vsMain", gpu::SHADERSTAGE_VERTEX, 0);
    impl_->fragment_ = shader(device, uiFragmentDxil, sizeof uiFragmentDxil, uiFragmentSpirv, sizeof uiFragmentSpirv, "psMain",
                       gpu::SHADERSTAGE_FRAGMENT, 3);
    for (int blend = 0; blend < 4; ++blend) {
        gpu::ColorTargetDescription target = {};
        target.format = targetFormat;
        target.blend_state.enable_blend = blend != 3;   // 3: opaque (a SceneView drawn in place)
        target.blend_state.color_blend_op = gpu::BLENDOP_ADD;
        target.blend_state.alpha_blend_op = gpu::BLENDOP_ADD;
        target.blend_state.src_color_blendfactor = blend == 2 ? gpu::BLENDFACTOR_ONE : gpu::BLENDFACTOR_SRC_ALPHA;
        target.blend_state.dst_color_blendfactor = blend == 0 ? gpu::BLENDFACTOR_ONE_MINUS_SRC_ALPHA : gpu::BLENDFACTOR_ONE;
        target.blend_state.src_alpha_blendfactor = gpu::BLENDFACTOR_ZERO;
        target.blend_state.dst_alpha_blendfactor = gpu::BLENDFACTOR_ONE;
        gpu::GraphicsPipelineCreateInfo info = {};
        info.vertex_shader = impl_->vertex_;
        info.fragment_shader = impl_->fragment_;
        info.primitive_type = gpu::PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = gpu::CULLMODE_NONE;
        info.target_info.num_color_targets = 1;
        info.target_info.color_target_descriptions = &target;
        impl_->pipelines_[blend] = gpu::CreateGraphicsPipeline(device, &info);
        if (!impl_->pipelines_[blend]) throw std::runtime_error(std::string("UI pipeline: ") + gpu::GetError());
    }
    gpu::SamplerCreateInfo s = {};
    s.min_filter = gpu::FILTER_LINEAR;
    s.mag_filter = gpu::FILTER_LINEAR;
    s.mipmap_mode = gpu::SAMPLERMIPMAPMODE_NEAREST;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = gpu::SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    impl_->sampler_ = gpu::CreateSampler(device, &s);
    // A 1 x 1 white texture: plain colours, unused mask slots.
    static UiCanvas::Image white;
    white.width = white.height = 1;
    white.rgba = {255, 255, 255, 255};
    white.serial = ~uint64_t(0);
    impl_->white_ = impl_->texture(&white);   // queued for the first prepare()
}

UiGpu::~UiGpu() {
    for (auto& [serial, e] : impl_->textures_) gpu::ReleaseTexture(impl_->device_, e.texture);
    for (gpu::GraphicsPipeline* p : impl_->pipelines_)
        if (p) gpu::ReleaseGraphicsPipeline(impl_->device_, p);
    if (impl_->sampler_) gpu::ReleaseSampler(impl_->device_, impl_->sampler_);
    if (impl_->vertex_) gpu::ReleaseShader(impl_->device_, impl_->vertex_);
    if (impl_->fragment_) gpu::ReleaseShader(impl_->device_, impl_->fragment_);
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
    textures_[image->serial] = {t, frame_};
    pending_.push_back(image);
    return t;
}

void UiGpu::prepare(gpu::CommandBuffer* commands, const std::vector<UiCanvas::Quad>& quads) {
    ++impl_->frame_;
    for (const UiCanvas::Quad& q : quads)
        for (const UiCanvas::Image* image : {q.image, q.mask, q.mouseMask})
            if (image) impl_->texture(image);
    // Textures no quad used for a while (text images of strings no longer shown).
    for (auto it = impl_->textures_.begin(); it != impl_->textures_.end();) {
        if (it->second.texture != impl_->white_ && impl_->frame_ - it->second.lastUsed > 600) {
            gpu::ReleaseTexture(impl_->device_, it->second.texture);
            it = impl_->textures_.erase(it);
        } else {
            ++it;
        }
    }
    if (impl_->pending_.empty()) return;
    gpu::CopyPass* copy = gpu::BeginCopyPass(commands);
    for (const UiCanvas::Image* image : impl_->pending_) {
        auto it = impl_->textures_.find(image->serial);
        if (it == impl_->textures_.end() || image->pixels().size() < size_t(image->width) * size_t(image->height) * 4) continue;
        gpu::TransferBufferCreateInfo tb = {};
        tb.usage = gpu::TRANSFERBUFFERUSAGE_UPLOAD;
        tb.size = uint32_t(image->pixels().size());
        gpu::TransferBuffer* buffer = gpu::CreateTransferBuffer(impl_->device_, &tb);
        void* mapped = gpu::MapTransferBuffer(impl_->device_, buffer, false);
        std::memcpy(mapped, image->rgba.data(), image->rgba.size());
        image->dropPixels();   // the GPU has them now; a file image decodes again if it is uploaded again
        gpu::UnmapTransferBuffer(impl_->device_, buffer);
        gpu::TextureTransferInfo from = {};
        from.transfer_buffer = buffer;
        gpu::TextureRegion to = {};
        to.texture = it->second.texture;
        to.w = uint32_t(image->width);
        to.h = uint32_t(image->height);
        to.d = 1;
        gpu::UploadToTexture(copy, &from, &to, false);
        gpu::ReleaseTransferBuffer(impl_->device_, buffer);   // released once the upload is done
    }
    gpu::EndCopyPass(copy);
    impl_->pending_.clear();
}

void UiGpu::draw(gpu::CommandBuffer* commands, gpu::RenderPass* pass, const std::vector<UiCanvas::Quad>& quads, int width, int height) {
    int bound = -1;
    for (const UiCanvas::Quad& q : quads) {
        const int x0 = std::max(q.clip.x0, 0), y0 = std::max(q.clip.y0, 0);
        const int x1 = std::min(q.clip.x1, width), y1 = std::min(q.clip.y1, height);
        if (x1 <= x0 || y1 <= y0) continue;
        if (bound != q.blend) {
            gpu::BindGraphicsPipeline(pass, impl_->pipelines_[q.blend]);
            bound = q.blend;
        }
        SDL_Rect scissor = {x0, y0, x1 - x0, y1 - y0};
        gpu::SetScissor(pass, &scissor);
        gpu::TextureSamplerBinding bindings[3] = {};
        if ((q.scene || q.movie) && !q.texture) continue;   // a SceneView whose view was not rendered, a Movie without a picture
        bindings[0].texture = q.texture ? static_cast<gpu::Texture*>(q.texture) : q.image ? impl_->texture(q.image) : impl_->white_;
        bindings[1].texture = q.mask ? impl_->texture(q.mask) : impl_->white_;
        bindings[2].texture = q.mouseMask ? impl_->texture(q.mouseMask) : impl_->white_;
        for (auto& b : bindings) b.sampler = impl_->sampler_;
        countTextureBind();
        gpu::BindFragmentSamplers(pass, 0, bindings, 3);
        VertexUniforms vu = {{float(q.rect.x0), float(q.rect.y0), float(q.rect.x1), float(q.rect.y1)}, {float(width), float(height), 0, 0}};
        gpu::PushVertexUniformData(commands, 0, &vu, sizeof vu);
        FragmentUniforms fu = {};
        std::copy(q.colour, q.colour + 4, fu.colour);
        std::copy(q.region, q.region + 4, fu.region);
        fu.tiling[0] = q.tileU;
        fu.tiling[1] = q.tileV;
        fu.tiling[2] = q.wrap ? 1.0f : 0.0f;
        std::copy(q.rotation, q.rotation + 4, fu.rotation);
        fu.mouse[0] = q.mouseX;
        fu.mouse[1] = q.mouseY;
        fu.mouse[2] = std::max(q.mouseSize, 1.0f);
        fu.flags[0] = q.mask ? 1.0f : 0.0f;
        fu.flags[1] = q.mouseMask ? (q.radarMask ? 2.0f : 1.0f) : 0.0f;
        fu.flags[2] = q.blend == 2 ? 1.0f : 0.0f;
        fu.flags[3] = q.rotate ? 1.0f : 0.0f;
        gpu::PushFragmentUniformData(commands, 0, &fu, sizeof fu);
        countDraw(6);
        gpu::DrawPrimitives(pass, 6, 1, 0, 0);
    }
}

}  // namespace render
