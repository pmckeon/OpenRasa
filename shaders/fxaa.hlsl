// fxaa.hlsl - OpenRasa's FXAA (not the game's: Client.Graphics.FXAA, /cl_fxaa; AntiAliasPass with fxaa set): the finished world frame
// drawn into the UI frame through a fast approximate anti-aliasing pass in place of the game's software anti-aliasing (antialias.hlsl).
// The FXAA 3.11 quality algorithm (Timothy Lottes, NVIDIA) in compact form: luma edges against a local contrast threshold, the edge's
// direction, a 12-step search along it for its ends, the pixel moved across the edge by its distance to the nearer end (or by the
// sub-pixel term where that is larger), and one bilinear sample there. The Direct3D 9 backend (AntiAliasPassD3D9.cpp) carries the same
// code - keep them in step.

cbuffer FragmentUniforms : register(b0, space3)
{
    float4 texel;     // xy: one source texel (1 / width, 1 / height)
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutput vsMain(uint id : SV_VertexID)
{
    const float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.position = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    o.uv = p;
    return o;
}

[[vk::combinedImageSampler]] Texture2D frameTexture : register(t0, space2);
[[vk::combinedImageSampler]] SamplerState frameSampler : register(s0, space2);   // bilinear, clamp

#define FXAA_TEX(uv) frameTexture.SampleLevel(frameSampler, (uv), 0).rgb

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
    // Sub-pixel aliasing: how far the pixel stands out from its neighbourhood.
    const float lAverage = (2.0 * (lN + lS + lW + lE) + lNW + lNE + lSW + lSE) / 12.0;
    float subpix = saturate(abs(lAverage - lM) / range);
    subpix = smoothstep(0.0, 1.0, subpix);
    subpix = subpix * subpix * 0.75;
    // The edge's direction.
    const float edgeH = abs(lNW + lNE - 2.0 * lN) + 2.0 * abs(lW + lE - 2.0 * lM) + abs(lSW + lSE - 2.0 * lS);
    const float edgeV = abs(lNW + lSW - 2.0 * lW) + 2.0 * abs(lN + lS - 2.0 * lM) + abs(lNE + lSE - 2.0 * lE);
    const bool horizontal = edgeH >= edgeV;
    const float l1 = horizontal ? lN : lW, l2 = horizontal ? lS : lE;
    const float g1 = abs(l1 - lM), g2 = abs(l2 - lM);
    const bool steepest1 = g1 >= g2;
    const float gradient = 0.25 * max(g1, g2);
    float stepLength = horizontal ? rcp.y : rcp.x;
    float lLocal;
    if (steepest1)
    {
        stepLength = -stepLength;
        lLocal = 0.5 * (l1 + lM);
    }
    else
    {
        lLocal = 0.5 * (l2 + lM);
    }
    float2 current = uv;
    if (horizontal) current.y += stepLength * 0.5;
    else current.x += stepLength * 0.5;
    // Along the edge to both ends.
    const float2 offset = horizontal ? float2(rcp.x, 0.0) : float2(0.0, rcp.y);
    float2 uv1 = current - offset, uv2 = current + offset;
    float e1 = fxaaLuma(FXAA_TEX(uv1)) - lLocal, e2 = fxaaLuma(FXAA_TEX(uv2)) - lLocal;
    bool reached1 = abs(e1) >= gradient, reached2 = abs(e2) >= gradient;
    static const float quality[11] = {1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0};
    [unroll] for (int i = 0; i < 11; ++i)
    {
        if (reached1 && reached2)
            break;
        if (!reached1)
        {
            uv1 -= offset * quality[i];
            e1 = fxaaLuma(FXAA_TEX(uv1)) - lLocal;
            reached1 = abs(e1) >= gradient;
        }
        if (!reached2)
        {
            uv2 += offset * quality[i];
            e2 = fxaaLuma(FXAA_TEX(uv2)) - lLocal;
            reached2 = abs(e2) >= gradient;
        }
    }
    const float d1 = horizontal ? uv.x - uv1.x : uv.y - uv1.y, d2 = horizontal ? uv2.x - uv.x : uv2.y - uv.y;
    const bool nearer1 = d1 < d2;
    const float pixelOffset = 0.5 - min(d1, d2) / (d1 + d2);
    // Only when the nearer end's luma moves the other way from the pixel's (else the pixel is on the edge's flat side).
    const bool correct = ((nearer1 ? e1 : e2) < 0.0) != (lM < lLocal);
    const float amount = max(correct ? pixelOffset : 0.0, subpix);
    float2 finalUv = uv;
    if (horizontal) finalUv.y += amount * stepLength;
    else finalUv.x += amount * stepLength;
    return FXAA_TEX(finalUv);
}

float4 psMain(VSOutput input) : SV_Target
{
    return float4(fxaa(input.uv, texel.xy), 1.0);
}
