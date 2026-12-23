// AntiAliasPassD3D9.cpp - the Direct3D 9 backend of AntiAliasPass.h: the game's own TRAntiAlias.fx (technique tecAA, pass AntiAlias:
// ZWRITEENABLE 0, ZFUNC ALWAYS; ps_3_0) drawn as TRasa::GraphicsUtil::PostRender_AntiAlias::OnEvent (0x00803110) does - the finished
// frame as SceneTex, HalfPixelSize = (0.5 / width, 0.5 / height). Its vertex shader passes the position and texture coordinate through
// and the pixel shader adds the half pixel to the coordinate, so the quad covers the target exactly (corners at -1 / 1, uv 0 / 1).
// The effect ships only as TRAntiAliasSP_3.fxc: on a card without Shader Model 3 it does not load and the frame is copied as it is.
#include "AntiAliasPass.h"
#include "GameEffects.h"
#include "../gpu/GpuD3D9.h"

#include <cstdio>
#include <memory>

namespace render {

struct AntiAliasPass::Impl {
    gpu::Device* device = nullptr;
    d3dx::ID3DXEffect* fxaa = nullptr;   // OpenRasa's FXAA (kFxaaEffect), made on first use
    bool fxaaFailed = false;
};

namespace {

void copyTexture(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, uint32_t width, uint32_t height) {
    gpu::BlitInfo blit{};
    blit.source.texture = source;
    blit.source.w = width;
    blit.source.h = height;
    blit.destination.texture = target;
    blit.destination.w = width;
    blit.destination.h = height;
    blit.load_op = gpu::LOADOP_DONT_CARE;
    blit.filter = gpu::FILTER_NEAREST;
    gpu::BlitTexture(commands, &blit);
}

// OpenRasa's FXAA (shaders/fxaa.hlsl - keep them in step) as a vs / ps_3_0 effect compiled from source by d3dx9_33. The quad's uv is the
// pixel's top-left corner here: half a texel is added for its centre.
const char kFxaaEffect[] = R"FX(
float4 Texel;   // xy: 1 / width, 1 / height
texture SceneTex;
sampler2D S = sampler_state { Texture = <SceneTex>; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
struct VO { float4 pos : POSITION; float2 uv : TEXCOORD0; };
VO vsQuad(float3 p : POSITION, float2 uv : TEXCOORD0) { VO o; o.pos = float4(p, 1.0); o.uv = uv; return o; }
#define FXAA_TEX(uv) tex2Dlod(S, float4((uv), 0.0, 0.0)).rgb
float fxaaLuma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float3 fxaa(float2 uv, float2 rcp)
{
    const float3 rgbM = FXAA_TEX(uv);
    const float lM = fxaaLuma(rgbM);
    const float lN = fxaaLuma(FXAA_TEX(uv + float2(0, -rcp.y))), lS = fxaaLuma(FXAA_TEX(uv + float2(0, rcp.y)));
    const float lW = fxaaLuma(FXAA_TEX(uv + float2(-rcp.x, 0))), lE = fxaaLuma(FXAA_TEX(uv + float2(rcp.x, 0)));
    const float lMax = max(lM, max(max(lN, lS), max(lW, lE))), lMin = min(lM, min(min(lN, lS), min(lW, lE)));
    const float range = lMax - lMin;
    if (range < max(0.0312, lMax * 0.125))
        return rgbM;
    const float lNW = fxaaLuma(FXAA_TEX(uv + float2(-rcp.x, -rcp.y))), lNE = fxaaLuma(FXAA_TEX(uv + float2(rcp.x, -rcp.y)));
    const float lSW = fxaaLuma(FXAA_TEX(uv + float2(-rcp.x, rcp.y))), lSE = fxaaLuma(FXAA_TEX(uv + float2(rcp.x, rcp.y)));
    const float lAverage = (2.0 * (lN + lS + lW + lE) + lNW + lNE + lSW + lSE) / 12.0;
    float subpix = saturate(abs(lAverage - lM) / range);
    subpix = smoothstep(0.0, 1.0, subpix);
    subpix = subpix * subpix * 0.75;
    const float edgeH = abs(lNW + lNE - 2.0 * lN) + 2.0 * abs(lW + lE - 2.0 * lM) + abs(lSW + lSE - 2.0 * lS);
    const float edgeV = abs(lNW + lSW - 2.0 * lW) + 2.0 * abs(lN + lS - 2.0 * lM) + abs(lNE + lSE - 2.0 * lE);
    const bool horizontal = edgeH >= edgeV;
    const float l1 = horizontal ? lN : lW, l2 = horizontal ? lS : lE;
    const float g1 = abs(l1 - lM), g2 = abs(l2 - lM);
    const bool steepest1 = g1 >= g2;
    const float gradient = 0.25 * max(g1, g2);
    float stepLength = horizontal ? rcp.y : rcp.x;
    float lLocal;
    if (steepest1) { stepLength = -stepLength; lLocal = 0.5 * (l1 + lM); }
    else { lLocal = 0.5 * (l2 + lM); }
    float2 current = uv;
    if (horizontal) current.y += stepLength * 0.5;
    else current.x += stepLength * 0.5;
    const float2 offset = horizontal ? float2(rcp.x, 0.0) : float2(0.0, rcp.y);
    float2 uv1 = current - offset, uv2 = current + offset;
    float e1 = fxaaLuma(FXAA_TEX(uv1)) - lLocal, e2 = fxaaLuma(FXAA_TEX(uv2)) - lLocal;
    bool reached1 = abs(e1) >= gradient, reached2 = abs(e2) >= gradient;
    const float quality[11] = {1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0};
    for (int i = 0; i < 11; ++i)
    {
        if (!reached1) { uv1 -= offset * quality[i]; e1 = fxaaLuma(FXAA_TEX(uv1)) - lLocal; reached1 = abs(e1) >= gradient; }
        if (!reached2) { uv2 += offset * quality[i]; e2 = fxaaLuma(FXAA_TEX(uv2)) - lLocal; reached2 = abs(e2) >= gradient; }
    }
    const float d1 = horizontal ? uv.x - uv1.x : uv.y - uv1.y, d2 = horizontal ? uv2.x - uv.x : uv2.y - uv.y;
    const bool nearer1 = d1 < d2;
    const float pixelOffset = 0.5 - min(d1, d2) / (d1 + d2);
    const bool correct = ((nearer1 ? e1 : e2) < 0.0) != (lM < lLocal);
    const float amount = max(correct ? pixelOffset : 0.0, subpix);
    float2 finalUv = uv;
    if (horizontal) finalUv.y += amount * stepLength;
    else finalUv.x += amount * stepLength;
    return FXAA_TEX(finalUv);
}
float4 psFxaa(float2 uv : TEXCOORD0) : COLOR0 { return float4(fxaa(uv + 0.5 * Texel.xy, Texel.xy), 1.0); }
technique Fxaa { pass P { VertexShader = compile vs_3_0 vsQuad(); PixelShader = compile ps_3_0 psFxaa();
    ZEnable = FALSE; ZWriteEnable = FALSE; AlphaBlendEnable = FALSE; AlphaTestEnable = FALSE; CullMode = NONE; StencilEnable = FALSE;
    FogEnable = FALSE; SRGBWriteEnable = FALSE; ColorWriteEnable = 15; } }
)FX";

}  // namespace

AntiAliasPass::AntiAliasPass(gpu::Device* device, gpu::TextureFormat) : impl_(std::make_unique<Impl>()) {
    impl_->device = device;
    Impl* impl = impl_.get();
    gpu::d3d9::addResetListener(device, impl, [impl](bool lost) {
        if (impl->fxaa) lost ? impl->fxaa->OnLostDevice() : impl->fxaa->OnResetDevice();
    });
}
AntiAliasPass::~AntiAliasPass() {
    gpu::d3d9::removeResetListener(impl_->device, impl_.get());
    if (impl_->fxaa) impl_->fxaa->Release();
}

void AntiAliasPass::draw(gpu::CommandBuffer* commands, gpu::Texture* source, gpu::Texture* target, int width, int height, bool fxaa) {
    IDirect3DDevice9* d = gpu::d3d9::device(impl_->device);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(impl_->device);
    gamefx::Effect* effect = effects ? effects->effect("TRAntiAlias.fx") : nullptr;
    IDirect3DBaseTexture9* scene = source ? gpu::d3d9::texture(source) : nullptr;
    d3dx::ID3DXEffect* fxaaFx = nullptr;
    if (fxaa && d && !impl_->fxaaFailed) {
        if (!impl_->fxaa) {
            const d3dx::Library* x = d3dx::library();
            d3dx::ID3DXBuffer* errors = nullptr;
            if (!x || FAILED(x->CreateEffect(d, kFxaaEffect, UINT(sizeof kFxaaEffect - 1), nullptr, nullptr, 0, nullptr, &impl_->fxaa, &errors)) ||
                !impl_->fxaa) {
                std::fprintf(stderr, "[d3d9] FXAA: its effect did not compile%s%s - the game's anti-aliasing instead\n", errors ? ": " : "",
                             errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
                impl_->fxaa = nullptr;
                impl_->fxaaFailed = true;
            }
            if (errors) errors->Release();
        }
        fxaaFx = impl_->fxaa;
    }
    if (!d || (!fxaaFx && (!effect || effect->techniques.empty())) || !scene || width <= 0 || height <= 0) {
        copyTexture(commands, source, target, uint32_t(width), uint32_t(height));
        return;
    }
    gpu::ColorTargetInfo t = {};
    t.texture = target;
    t.load_op = gpu::LOADOP_DONT_CARE;
    t.store_op = gpu::STOREOP_STORE;
    gpu::RenderPass* pass = gpu::BeginRenderPass(commands, &t, 1, nullptr);
    d3dx::ID3DXEffect* fx = fxaaFx ? fxaaFx : effect->fx;
    fx->SetTechnique(fxaaFx ? fx->GetTechniqueByName("Fxaa") : effect->techniques.front().handle);
    if (d3dx::D3DXHANDLE h = fx->GetParameterByName(nullptr, "SceneTex")) fx->SetTexture(h, scene);
    if (d3dx::D3DXHANDLE h = fxaaFx ? fx->GetParameterByName(nullptr, "Texel") : nullptr) {
        const float texel[4] = {1.0f / float(width), 1.0f / float(height), 0, 0};
        fx->SetFloatArray(h, texel, 4);
    }
    if (d3dx::D3DXHANDLE h = fx->GetParameterByName(nullptr, "HalfPixelSize")) {
        const float half[2] = {0.5f / float(width), 0.5f / float(height)};
        fx->SetFloatArray(h, half, 2);
    }
    struct Vertex {
        float x, y, z;
        float u, v;
    };
    const Vertex quad[4] = {{-1, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {-1, -1, 0, 0, 1}, {1, -1, 0, 1, 1}};
    UINT passes = 0;
    if (SUCCEEDED(fx->Begin(&passes, 0))) {
        for (UINT p = 0; p < passes; ++p)
            if (SUCCEEDED(fx->BeginPass(p))) {
                d->SetRenderState(D3DRS_ZENABLE, FALSE);   // no depth buffer bound here (the game's pass tests ALWAYS)
                d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                d->SetVertexDeclaration(nullptr);
                d->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
                d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
                fx->EndPass();
            }
        fx->End();
    }
    if (d3dx::D3DXHANDLE h = fx->GetParameterByName(nullptr, "SceneTex")) fx->SetTexture(h, nullptr);
    gpu::EndRenderPass(pass);
}

}  // namespace render
