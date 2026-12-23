// GameEffects.h - the game's own compiled effects (effects.glm .fxc / .shc) on the d3d9 renderer, loaded the way tabula_rasa.exe loads
// them (2007 build with its PDB: effGlobalEffect::LoadGlobalEffect, effShaderLibrary::LoadShaderLibFiles,
// effDeviceEffect::LoadCompiledEffect, effEffectFactory::QueryMachineProfile; retail technique table FUN_005c1d40):
//
//   - one global effect pool (D3DXCreateEffectPool); every effect is created into it, so parameters and shaders declared shared are
//     common to all - the material effects' shared vertex shaders live in the shader libraries;
//   - the shader libraries (*.shc: TRTransform, PalDiffMap, TRBillboard, ...) are loaded first and kept, then PalGlobalEffect;
//   - a compiled file is a chunk file: "CHNKBLXX", an XFPC chunk (version 3) holding a PrecompFXData chunk (skipped) and an XFIB chunk
//     (version 3) whose payload is a byte count and the fx_2_0 effect, created with D3DXCreateEffect(flags 0x9000 =
//     D3DXSHADER_NO_PRESHADER | D3DXSHADER_OPTIMIZATION_LEVEL3 in the 2007 build when shaders are optimised);
//   - the profile: SP_1 for a ps_1_x card, SP_2 / SP_2a / SP_2b for ps_2_0 / ps_2_a / ps_2_b (D3DXGetPixelShaderProfile), SP_3 for
//     ps_3_0; a file missing in that profile falls back to the next lower one (UNVERIFIED: BindBestCompiledProfile's order not read);
//   - each technique that validates is filed by its annotations RenderMode / TransformMode / TechniqueMode, highest ComplexityFactor
//     first; the first technique with a GroupID fixes the group of its (render mode, transform mode) slot.
#pragma once

#include "D3dx9.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gpu {
struct Device;
}

namespace gamefx {

// A pass's PassData, from its annotations (effPassAdapter, 2007 build): PassFlags (ePassFlags: ePassRequired 1, eStateOnly 2,
// ePassLighting 0x1000, ePassRepeatable 0x2000, ePassContinued 0x4000, ePassShadowed 0x8000) and per light type LightCount_<type> /
// LightSupport_<type> (eLightSupportVariable 0, Fill 1, Exact 2). Types in gfxLightImplFactory order: Directional, Hemispheric, Point.
struct PassData {
    int32_t flags = 1;              // a pass without PassFlags taken as required (UNVERIFIED: PassData's default not read)
    int32_t lightCount[3] = {0, 0, 0};
    int32_t lightSupport[3] = {0, 0, 0};
};

struct Technique {
    d3dx::D3DXHANDLE handle = nullptr;
    std::string name;
    int32_t renderMode = 0;       // 0 forward, 1 shadow map, 2 overdraw, 3 complexity, 4 water penetrate, 5 deferred
    int32_t transformMode = 0;    // 0 static, 1 skinned, 2 morph indexed, 3 morph non-indexed
    int32_t techniqueMode = 0;
    int32_t groupId = -1;         // -1: none
    float complexity = 0;
    uint32_t passes = 0;
    std::vector<PassData> passData;   // one per pass
};

struct Effect {
    std::string name;              // as a material names it: "TRDiffMapVertColor.fx"
    std::string file;              // the compiled file used: "TRDiffMapVertColorSP_2b.fxc"
    d3dx::ID3DXEffect* fx = nullptr;
    std::vector<Technique> techniques;   // every technique that validated, file order
    std::string phase;             // the effect's own Phase parameter ("" when none)
    // The engine's lists: index (transformMode + renderMode x 4) x 3 + techniqueMode, highest ComplexityFactor first.
    std::map<int32_t, std::vector<const Technique*>> lists;
    uint32_t rejected = 0;         // techniques that failed ValidateTechnique or were dropped by the group rule

    // The technique the engine would choose for that slot: the first with ComplexityFactor <= threshold (none: the last), null when
    // the slot is empty (GetTechniqueByRenderMode; the main view's threshold is 100 at every quality level but the lowest).
    const Technique* find(int32_t renderMode, int32_t transformMode, int32_t techniqueMode = 0, float threshold = 100) const;
};

class GameEffects {
public:
    // The device's effects, made on first use (null until the device exists or when d3dx9_33.dll is missing - see error()).
    static GameEffects* get(gpu::Device* device);

    ~GameEffects();

    const char* profileSuffix() const;   // "SP_2b", ...
    d3dx::ID3DXEffect* global() const { return global_ ? global_->fx : nullptr; }
    size_t libraryCount() const { return libraries_.size(); }

    // An effect by the name a material gives ("TRDiffMapVertColor.fx"), loaded on first use; null when no compiled file exists or it
    // does not load (logged once).
    Effect* effect(const std::string& name);

    // Loads every compiled effect the archives hold and logs how many load and how many techniques validate (OPENRASA_FXTEST=1).
    void loadAllAndReport();
    // Logs an effect's parameters (name, semantic, class, type, size, shared) and techniques (OPENRASA_FXDUMP=<name>,<name>...).
    void dump(const std::string& name);

    static const std::string& error();

    // OpenRasa: anisotropic filtering, level 2 / 4 / 8 / 16 (0 or 1 = off, retail). Every effect sends its states through one state
    // manager (ID3DXEffectStateManager) that passes them to the device unchanged, except that while a level is set a sampler's
    // MINFILTER LINEAR becomes ANISOTROPIC with MAXANISOTROPY = the level (capped by the device; nothing without
    // D3DPTFILTERCAPS_MINFANISOTROPY). Effects set their sampler states at every BeginPass, so a change applies at once.
    void setAnisotropy(int level);

    // OpenRasa's fade-band fix (trrender Renderer::setNextFadeBand) through the same state manager. setDepthOnly: the effects' passes
    // draw depth only (COLORWRITEENABLE 0, ZWRITEENABLE TRUE, ALPHABLENDENABLE FALSE whatever they set) - a fading opaque piece's
    // pre-pass; off puts back 0xF / TRUE / FALSE (the next pass sets its own). setFadeBlend: blending by a constant (D3DRS_BLENDFACTOR =
    // factor) where the pass blends by the source alpha (SRCALPHA -> BLENDFACTOR, INVSRCALPHA -> INVBLENDFACTOR), applied at once and at
    // every later pass; nothing without D3DPBLENDCAPS_BLENDFACTOR (fadeBlendSupported).
    void setDepthOnly(bool on);
    void setFadeBlend(bool on, float factor);
    bool fadeBlendSupported() const;

    // The device is about to be reset (lost = true) / has been reset: every effect's OnLostDevice / OnResetDevice.
    void deviceReset(bool lost);

private:
    explicit GameEffects(IDirect3DDevice9* device);
    bool init();
    // The compiled file for a base name ("TRDiffMapVertColor") and extension: the profile's, else the next lower one's.
    std::string compiledFile(const std::string& base, const char* extension) const;
    std::unique_ptr<Effect> load(const std::string& name, const std::string& file);

    IDirect3DDevice9* device_ = nullptr;
    struct StateManager;
    StateManager* stateManager_ = nullptr;   // released after every effect
    d3dx::ID3DXEffectPool* pool_ = nullptr;
    int profile_ = 0;   // 1 SP_1, 2 SP_2, 3 SP_2a, 4 SP_2b, 5 SP_3
    std::vector<std::unique_ptr<Effect>> libraries_;
    std::unique_ptr<Effect> global_;
    std::map<std::string, std::unique_ptr<Effect>> effects_;   // by lower-case name; null entry = tried and failed
};

}  // namespace gamefx
