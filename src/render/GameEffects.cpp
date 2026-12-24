// GameEffects.cpp - see GameEffects.h.
#include "GameEffects.h"
#include "DevEnv.h"

#include "../engine/Assets.h"
#include "../gpu/GpuD3D9.h"

#include "asciichar.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace gamefx {

namespace {

const char* const kSuffixes[] = {"", "SP_1", "SP_2", "SP_2a", "SP_2b", "SP_3"};

std::string& errorText() {
    static std::string text;
    return text;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(tr::asciiToLower(static_cast<unsigned char>(c)));
    return s;
}

uint32_t u32(const std::vector<uint8_t>& d, size_t at) {
    uint32_t v = 0;
    if (at + 4 <= d.size()) std::memcpy(&v, d.data() + at, 4);
    return v;
}

// The fx_2_0 effect inside a compiled file: the XFIB chunk (tag, chunk size, version 3, 0, byte count, bytes) inside XFPC. Chunks are
// walked from the file's 8-byte "CHNKBLXX" header: XFPC is entered, every other chunk skipped by its size.
bool effectBytes(const std::vector<uint8_t>& d, const uint8_t*& data, uint32_t& size) {
    if (d.size() < 8 || std::memcmp(d.data(), "CHNKBLXX", 8) != 0) return false;
    size_t at = 8;
    size_t end = d.size();
    while (at + 16 <= end) {
        const uint32_t chunkSize = u32(d, at + 4);
        const uint32_t version = u32(d, at + 8);
        const size_t body = at + 16;
        if (std::memcmp(d.data() + at, "XFPC", 4) == 0 && version == 3) {
            end = std::min(end, at + 16 + size_t(chunkSize));
            at = body;
            continue;
        }
        if (std::memcmp(d.data() + at, "XFIB", 4) == 0 && version == 3) {
            const uint32_t n = u32(d, body);
            if (body + 4 + n > d.size()) return false;
            data = d.data() + body + 4;
            size = n;
            return true;
        }
        if (chunkSize == 0) return false;
        at = body + chunkSize;
    }
    return false;
}

int32_t annotationInt(d3dx::ID3DXEffect* fx, d3dx::D3DXHANDLE technique, const char* name, int32_t fallback) {
    d3dx::D3DXHANDLE a = fx->GetAnnotationByName(technique, name);
    if (!a) return fallback;
    INT v = 0;
    if (SUCCEEDED(fx->GetInt(a, &v))) return v;
    FLOAT f = 0;
    if (SUCCEEDED(fx->GetFloat(a, &f))) return int32_t(f);
    return fallback;
}

float annotationFloat(d3dx::ID3DXEffect* fx, d3dx::D3DXHANDLE technique, const char* name, float fallback) {
    d3dx::D3DXHANDLE a = fx->GetAnnotationByName(technique, name);
    if (!a) return fallback;
    FLOAT f = 0;
    if (SUCCEEDED(fx->GetFloat(a, &f))) return f;
    INT v = 0;
    if (SUCCEEDED(fx->GetInt(a, &v))) return float(v);
    return fallback;
}

// Per device, kept until the process ends: releasing D3DX objects from a static destructor could run after the device is gone.
std::map<IDirect3DDevice9*, GameEffects*>& registry() {
    static auto* r = new std::map<IDirect3DDevice9*, GameEffects*>;
    return *r;
}

}  // namespace

const Technique* Effect::find(int32_t renderMode, int32_t transformMode, int32_t techniqueMode, float threshold) const {
    const auto it = lists.find((transformMode + renderMode * 4) * 3 + techniqueMode);
    if (it == lists.end() || it->second.empty()) return nullptr;
    if (threshold > 0)
        for (const Technique* t : it->second)
            if (t->complexity <= threshold) return t;
    return threshold > 0 ? it->second.back() : it->second.front();
}

const std::string& GameEffects::error() { return errorText(); }

GameEffects* GameEffects::get(gpu::Device* device) {
    IDirect3DDevice9* d3d = gpu::d3d9::device(device);
    if (!d3d) return nullptr;
    auto& r = registry();
    auto it = r.find(d3d);
    if (it != r.end()) return it->second;
    GameEffects* effects = new GameEffects(d3d);
    if (!effects->init()) {
        std::fprintf(stderr, "[gamefx] %s\n", errorText().c_str());
        delete effects;
        effects = nullptr;
    }
    if (effects) {
        // ID3DXEffect::OnLostDevice before IDirect3DDevice9::Reset, OnResetDevice after it (the D3DX contract; the game's effEffect
        // follows the device the same way): without it Reset can fail and the device stays lost (a fullscreen window losing focus
        // drew black from then on).
        gpu::d3d9::addResetListener(device, effects, [effects](bool lost) { effects->deviceReset(lost); });
    }
    return r[d3d] = effects;
}

// Forwards everything to the device; the only change is the anisotropic minification filter (setAnisotropy).
struct GameEffects::StateManager final : d3dx::ID3DXEffectStateManager {
    IDirect3DDevice9* d = nullptr;
    DWORD level = 0;      // 0 = off
    DWORD maxLevel = 0;   // the device's MaxAnisotropy, 0 without anisotropic minification
    bool depthOnly = false;                         // setDepthOnly
    bool fadeBlend = false, blendFactorCaps = false;   // setFadeBlend; D3DPBLENDCAPS_BLENDFACTOR (0x2000) in both blend caps
    DWORD factor = 0xFFFFFFFF;
    DWORD src = D3DBLEND_ONE, dst = D3DBLEND_ZERO;  // SRCBLEND / DESTBLEND as the effects last set them
    DWORD blendEnable = FALSE;                      // ALPHABLENDENABLE likewise (fade blend forces it on: the Pal forward passes clear it)
    DWORD savedEnable = FALSE, savedSrc = D3DBLEND_ONE, savedDst = D3DBLEND_ZERO;   // the blend before setFadeBlend(true), put back by (false)
    // The fade blend: an opaque or alpha-blended pass (blending off, ONE / ZERO, SRCALPHA / INVSRCALPHA) becomes BLENDFACTOR /
    // INVBLENDFACTOR; an added pass (ONE / ONE, SRCALPHA / ONE - the Pal point-light passes) adds BLENDFACTOR x its colour.
    DWORD fadeSrc() const { return !blendEnable || src == D3DBLEND_ONE || src == D3DBLEND_SRCALPHA ? DWORD(D3DBLEND_BLENDFACTOR) : src; }
    DWORD fadeDst() const { return !blendEnable || dst == D3DBLEND_ZERO || dst == D3DBLEND_INVSRCALPHA ? DWORD(D3DBLEND_INVBLENDFACTOR) : dst; }
    void applyFade() {
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, fadeSrc());
        d->SetRenderState(D3DRS_DESTBLEND, fadeDst());
    }

    explicit StateManager(IDirect3DDevice9* device) : d(device) {   // 0x400 = D3DPTFILTERCAPS_MINFANISOTROPY
        D3DCAPS9 caps = {};
        if (SUCCEEDED(d->GetDeviceCaps(&caps)) && (caps.TextureFilterCaps & 0x400)) maxLevel = caps.MaxAnisotropy;
        blendFactorCaps = (caps.SrcBlendCaps & 0x2000) && (caps.DestBlendCaps & 0x2000);
    }
    // Lives as long as its GameEffects: the effects' references are not counted.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override {
        if (out) *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE s, const D3DMATRIX* m) override { return d->SetTransform(s, m); }
    HRESULT STDMETHODCALLTYPE SetMaterial(const D3DMATERIAL9* m) override { return d->SetMaterial(m); }
    HRESULT STDMETHODCALLTYPE SetLight(DWORD i, const D3DLIGHT9* l) override { return d->SetLight(i, l); }
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD i, BOOL on) override { return d->LightEnable(i, on); }
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE s, DWORD v) override {
        if (depthOnly) {
            if (s == D3DRS_COLORWRITEENABLE) v = 0;
            else if (s == D3DRS_ZWRITEENABLE) v = TRUE;
            else if (s == D3DRS_ALPHABLENDENABLE) v = FALSE;
        }
        if (!depthOnly && (s == D3DRS_ALPHABLENDENABLE || s == D3DRS_SRCBLEND || s == D3DRS_DESTBLEND)) {
            (s == D3DRS_ALPHABLENDENABLE ? blendEnable : s == D3DRS_SRCBLEND ? src : dst) = v;
            if (fadeBlend) {
                applyFade();
                return S_OK;
            }
        }
        return d->SetRenderState(s, v);
    }
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD stage, IDirect3DBaseTexture9* t) override { return d->SetTexture(stage, t); }
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE t, DWORD v) override {
        return d->SetTextureStageState(stage, t, v);
    }
    HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) override {
        if (level > 1 && sampler < 16) {   // pixel samplers only (vertex texture samplers are D3DVERTEXTEXTURESAMPLER0 = 257 on)
            if (type == D3DSAMP_MINFILTER && value == D3DTEXF_LINEAR) {
                d->SetSamplerState(sampler, D3DSAMP_MAXANISOTROPY, level);
                return d->SetSamplerState(sampler, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC);
            }
            if (type == D3DSAMP_MAXANISOTROPY && value < level) value = level;
        }
        return d->SetSamplerState(sampler, type, value);
    }
    HRESULT STDMETHODCALLTYPE SetNPatchMode(FLOAT n) override { return d->SetNPatchMode(n); }
    HRESULT STDMETHODCALLTYPE SetFVF(DWORD fvf) override { return d->SetFVF(fvf); }
    HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* s) override { return d->SetVertexShader(s); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT r, const FLOAT* v, UINT n) override { return d->SetVertexShaderConstantF(r, v, n); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT r, const INT* v, UINT n) override { return d->SetVertexShaderConstantI(r, v, n); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT r, const BOOL* v, UINT n) override { return d->SetVertexShaderConstantB(r, v, n); }
    HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* s) override { return d->SetPixelShader(s); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT r, const FLOAT* v, UINT n) override { return d->SetPixelShaderConstantF(r, v, n); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT r, const INT* v, UINT n) override { return d->SetPixelShaderConstantI(r, v, n); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT r, const BOOL* v, UINT n) override { return d->SetPixelShaderConstantB(r, v, n); }
};

GameEffects::GameEffects(IDirect3DDevice9* device) : device_(device), stateManager_(new StateManager(device)) {}

void GameEffects::setAnisotropy(int level) {
    DWORD l = level >= 16 ? 16 : level >= 8 ? 8 : level >= 4 ? 4 : level >= 2 ? 2 : 0;
    if (l > stateManager_->maxLevel) l = stateManager_->maxLevel;
    if (l != stateManager_->level)
        std::fprintf(stderr, "[gamefx] anisotropic filtering %lux (device maximum %lu)\n", static_cast<unsigned long>(l),
                     static_cast<unsigned long>(stateManager_->maxLevel));
    stateManager_->level = l;
}

void GameEffects::setDepthOnly(bool on) {
    StateManager& m = *stateManager_;
    if (m.depthOnly == on) return;
    m.depthOnly = on;
    m.d->SetRenderState(D3DRS_COLORWRITEENABLE, on ? 0 : 0xF);
    m.d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    m.d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}

void GameEffects::setFadeBlend(bool on, float factor) {
    StateManager& m = *stateManager_;
    if (!m.blendFactorCaps) return;
    const DWORD f = DWORD(std::lround(std::min(std::max(factor, 0.0f), 1.0f) * 255.0f));
    const DWORD colour = f << 24 | f << 16 | f << 8 | f;
    if (on == m.fadeBlend && (!on || colour == m.factor)) return;
    if (on && colour != m.factor) m.d->SetRenderState(D3DRS_BLENDFACTOR, colour), m.factor = colour;
    if (on != m.fadeBlend) {
        m.fadeBlend = on;
        if (on) {
            // The blend in force now - the phase effect's (PhaseTranslucent: SRCALPHA / INVSRCALPHA), which the translucent pieces' own
            // passes rely on and do not set - is what (false) puts back. Putting back what the fading piece's passes set left their
            // blend (opaque, or added) on every later translucent piece: glass went opaque or nearly vanished.
            m.savedEnable = m.blendEnable, m.savedSrc = m.src, m.savedDst = m.dst;
            m.applyFade();
        } else {
            m.blendEnable = m.savedEnable, m.src = m.savedSrc, m.dst = m.savedDst;
            m.d->SetRenderState(D3DRS_ALPHABLENDENABLE, m.blendEnable);
            m.d->SetRenderState(D3DRS_SRCBLEND, m.src);
            m.d->SetRenderState(D3DRS_DESTBLEND, m.dst);
        }
    }
}

bool GameEffects::fadeBlendSupported() const { return stateManager_->blendFactorCaps; }

GameEffects::~GameEffects() {
    for (auto& e : effects_)
        if (e.second && e.second->fx) e.second->fx->Release();
    if (global_ && global_->fx) global_->fx->Release();
    for (auto& l : libraries_)
        if (l->fx) l->fx->Release();
    if (pool_) pool_->Release();
    delete stateManager_;
}

void GameEffects::deviceReset(bool lost) {
    auto each = [lost](Effect* e) {
        if (!e || !e->fx) return;
        if (lost) e->fx->OnLostDevice();
        else e->fx->OnResetDevice();
    };
    for (auto& e : effects_) each(e.second.get());
    each(global_.get());
    for (auto& l : libraries_) each(l.get());
}

const char* GameEffects::profileSuffix() const { return kSuffixes[profile_]; }

bool GameEffects::init() {
    const d3dx::Library* x = d3dx::library();
    if (!x) {
        errorText() = d3dx::libraryError();
        return false;
    }
    // effEffectFactory::QueryMachineProfile: the device's pixel shader major version (D3DCAPS9 PixelShaderVersion byte 1).
    D3DCAPS9 caps = {};
    device_->GetDeviceCaps(&caps);
    const unsigned major = (caps.PixelShaderVersion >> 8) & 0xff;
    if (major == 1) profile_ = 1;
    else if (major == 2) {
        const char* ps = x->GetPixelShaderProfile(device_);
        profile_ = (ps && std::strcmp(ps, "ps_2_a") == 0) ? 3 : (ps && std::strcmp(ps, "ps_2_b") == 0) ? 4 : 2;
    } else if (major >= 3) profile_ = 5;
    if (!profile_) {
        errorText() = "Unknown shader profile found (no pixel shader support)";
        return false;
    }
    if (FAILED(x->CreateEffectPool(&pool_))) {
        errorText() = "D3DXCreateEffectPool failed";
        return false;
    }
    // The shader libraries: every .shc base name, in the profile chosen per file.
    std::map<std::string, std::string> bases;   // lower-case base -> base as named
    for (const std::string& n : engine::assets().namesWithExtension(".shc")) {
        const std::string l = lower(n);
        const size_t sp = l.rfind("sp_");
        if (sp == std::string::npos) continue;
        bases.emplace(l.substr(0, sp), n.substr(0, sp));
    }
    for (const auto& b : bases) {
        const std::string file = compiledFile(b.second, ".shc");
        if (file.empty()) continue;
        std::unique_ptr<Effect> lib = load(b.second, file);
        if (lib) libraries_.push_back(std::move(lib));
    }
    const std::string globalFile = compiledFile("PalGlobalEffect", ".fxc");
    if (!globalFile.empty()) global_ = load("PalGlobalEffect.fx", globalFile);
    if (!global_) {
        errorText() = "Failed to load Global Effect (PalGlobalEffect)";
        return false;
    }
    std::fprintf(stderr, "[gamefx] profile %s, %zu shader libraries, global effect %s\n", profileSuffix(), libraries_.size(),
                 globalFile.c_str());
    return true;
}

std::string GameEffects::compiledFile(const std::string& base, const char* extension) const {
    for (int p = profile_; p >= 1; --p) {
        const std::string name = base + kSuffixes[p] + extension;
        if (engine::assets().exists(name)) return name;
    }
    return {};
}

std::unique_ptr<Effect> GameEffects::load(const std::string& name, const std::string& file) {
    std::vector<uint8_t> bytes;
    if (!engine::assets().tryRead(file, bytes)) return nullptr;
    const uint8_t* data = nullptr;
    uint32_t size = 0;
    if (!effectBytes(bytes, data, size)) {
        std::fprintf(stderr, "[gamefx] %s: no XFIB effect chunk\n", file.c_str());
        return nullptr;
    }
    d3dx::ID3DXEffect* fx = nullptr;
    d3dx::ID3DXBuffer* errors = nullptr;
    const HRESULT hr = d3dx::library()->CreateEffect(device_, data, size, nullptr, nullptr, 0x9000, pool_, &fx, &errors);
    if (FAILED(hr) || !fx) {
        std::fprintf(stderr, "[gamefx] %s: D3DXCreateEffect failed (0x%08lx)%s%s\n", file.c_str(), static_cast<unsigned long>(hr),
                     errors ? ": " : "", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
        if (errors) errors->Release();
        if (fx) fx->Release();
        return nullptr;
    }
    if (errors) errors->Release();
    fx->SetStateManager(stateManager_);
    std::unique_ptr<Effect> e(new Effect);
    e->name = name;
    e->file = file;
    e->fx = fx;
    d3dx::D3DXEFFECT_DESC desc = {};
    fx->GetDesc(&desc);
    if (d3dx::D3DXHANDLE phase = fx->GetParameterByName(nullptr, "Phase")) {
        const char* s = nullptr;
        if (SUCCEEDED(fx->GetString(phase, &s)) && s) e->phase = s;
    }
    e->techniques.reserve(desc.Techniques);
    for (UINT i = 0; i < desc.Techniques; ++i) {
        d3dx::D3DXHANDLE h = fx->GetTechnique(i);
        if (!h) continue;
        if (FAILED(fx->ValidateTechnique(h))) {
            ++e->rejected;
            continue;
        }
        d3dx::D3DXTECHNIQUE_DESC td = {};
        fx->GetTechniqueDesc(h, &td);
        Technique t;
        t.handle = h;
        t.name = td.Name ? td.Name : "";
        t.passes = td.Passes;
        t.renderMode = annotationInt(fx, h, "RenderMode", 0);
        t.transformMode = annotationInt(fx, h, "TransformMode", 0);
        t.techniqueMode = annotationInt(fx, h, "TechniqueMode", 0);
        t.groupId = annotationInt(fx, h, "GroupID", -1);
        t.complexity = annotationFloat(fx, h, "ComplexityFactor", 0);
        static const char* const lightTypes[3] = {"Directional", "Hemispheric", "Point"};
        for (UINT p = 0; p < td.Passes; ++p) {
            d3dx::D3DXHANDLE ph = fx->GetPass(h, p);
            PassData pd;
            pd.flags = annotationInt(fx, ph, "PassFlags", 1);
            for (int k = 0; k < 3; ++k) {
                pd.lightCount[k] = annotationInt(fx, ph, (std::string("LightCount_") + lightTypes[k]).c_str(), 0);
                pd.lightSupport[k] = annotationInt(fx, ph, (std::string("LightSupport_") + lightTypes[k]).c_str(), 0);
            }
            t.passData.push_back(pd);
        }
        e->techniques.push_back(t);
    }
    // The lists, as FUN_005c1d40 files them: the first technique with a GroupID fixes its (render mode, transform mode) slot's group.
    std::map<int32_t, int32_t> slotGroup;
    for (const Technique& t : e->techniques) {
        const int32_t slot = t.transformMode + t.renderMode * 4;
        if (t.groupId >= 0) {
            const auto g = slotGroup.find(slot);
            if (g == slotGroup.end()) slotGroup[slot] = t.groupId;
            else if (g->second != t.groupId) {
                ++e->rejected;
                continue;
            }
        }
        std::vector<const Technique*>& list = e->lists[slot * 3 + t.techniqueMode];
        auto at = std::find_if(list.begin(), list.end(), [&](const Technique* o) { return o->complexity < t.complexity; });
        list.insert(at, &t);
    }
    return e;
}

Effect* GameEffects::effect(const std::string& name) {
    const std::string key = lower(name);
    auto it = effects_.find(key);
    if (it != effects_.end()) return it->second.get();
    std::string base = name;
    if (base.size() > 3 && lower(base.substr(base.size() - 3)) == ".fx") base.resize(base.size() - 3);
    const std::string file = compiledFile(base, ".fxc");
    std::unique_ptr<Effect> e = file.empty() ? nullptr : load(name, file);
    if (!e) std::fprintf(stderr, "[gamefx] effect %s: %s\n", name.c_str(), file.empty() ? "no compiled file" : "did not load");
    return (effects_[key] = std::move(e)).get();
}

void GameEffects::dump(const std::string& name) {
    d3dx::ID3DXEffect* fx = nullptr;
    std::string file;
    if (lower(name) == "palglobaleffect.fx") {
        fx = global();
        file = global_->file;
    } else if (Effect* e = effect(name)) {
        fx = e->fx;
        file = e->file;
    }
    if (!fx) return;
    d3dx::D3DXEFFECT_DESC desc = {};
    fx->GetDesc(&desc);
    std::fprintf(stderr, "[gamefx] dump %s: %u parameters, %u techniques\n", file.c_str(), desc.Parameters, desc.Techniques);
    static const char* const classes[] = {"scalar", "vector", "rows", "columns", "object", "struct"};
    for (UINT i = 0; i < desc.Parameters; ++i) {
        d3dx::D3DXHANDLE h = fx->GetParameter(nullptr, i);
        d3dx::D3DXPARAMETER_DESC p = {};
        fx->GetParameterDesc(h, &p);
        std::fprintf(stderr, "[gamefx]   %-32s %-24s %s type %d %ux%u x%u%s%s", p.Name ? p.Name : "", p.Semantic ? p.Semantic : "",
                     unsigned(p.Class) < 6 ? classes[p.Class] : "?", int(p.Type), p.Rows, p.Columns, p.Elements,
                     (p.Flags & 1) ? " shared" : "", p.StructMembers ? " {" : "");
        // An array's members are those of its first element.
        d3dx::D3DXHANDLE s = p.Elements ? fx->GetParameterElement(h, 0) : h;
        for (UINT m = 0; m < p.StructMembers; ++m) {
            d3dx::D3DXPARAMETER_DESC md = {};
            fx->GetParameterDesc(fx->GetParameter(s, m), &md);
            std::fprintf(stderr, " %s %ux%u;", md.Name ? md.Name : "", md.Rows, md.Columns);
        }
        std::fprintf(stderr, "%s", p.StructMembers ? " }" : "");
        for (UINT a = 0; a < p.Annotations; ++a) {      // its annotations (name = string or number)
            d3dx::D3DXHANDLE ah = fx->GetAnnotation(h, a);
            d3dx::D3DXPARAMETER_DESC ad = {};
            if (FAILED(fx->GetParameterDesc(ah, &ad)) || !ad.Name) continue;
            const char* text = nullptr;
            FLOAT f = 0;
            if (ad.Type == d3dx::D3DXPT_STRING && SUCCEEDED(fx->GetString(ah, &text)) && text) std::fprintf(stderr, " @%s=\"%s\"", ad.Name, text);
            else if (SUCCEEDED(fx->GetFloat(ah, &f))) std::fprintf(stderr, " @%s=%g", ad.Name, f);
            else std::fprintf(stderr, " @%s", ad.Name);
        }
        std::fprintf(stderr, "\n");
    }
    for (UINT i = 0; i < desc.Techniques; ++i) {
        d3dx::D3DXHANDLE h = fx->GetTechnique(i);
        d3dx::D3DXTECHNIQUE_DESC t = {};
        fx->GetTechniqueDesc(h, &t);
        std::fprintf(stderr, "[gamefx]   technique %s: %u passes, RenderMode %d TransformMode %d TechniqueMode %d CF %g%s\n", t.Name, t.Passes,
                     annotationInt(fx, h, "RenderMode", 0), annotationInt(fx, h, "TransformMode", 0),
                     annotationInt(fx, h, "TechniqueMode", 0), annotationFloat(fx, h, "ComplexityFactor", 0),
                     SUCCEEDED(fx->ValidateTechnique(h)) ? "" : " (not valid)");
        // Each pass's annotations (PassFlags, LightCount_<type>, LightSupport_<type> - the engine's PassData).
        for (UINT pass = 0; pass < t.Passes; ++pass) {
            d3dx::D3DXHANDLE ph = fx->GetPass(h, pass);
            d3dx::D3DXPASS_DESC pd = {};
            fx->GetPassDesc(ph, &pd);
            std::string line;
            for (UINT a = 0; a < pd.Annotations; ++a) {
                d3dx::D3DXHANDLE ah = fx->GetAnnotation(ph, a);
                d3dx::D3DXPARAMETER_DESC ad = {};
                if (FAILED(fx->GetParameterDesc(ah, &ad)) || !ad.Name) continue;
                char value[64] = "?";
                INT n = 0;
                FLOAT f = 0;
                const char* text = nullptr;
                if (ad.Type == d3dx::D3DXPT_STRING && SUCCEEDED(fx->GetString(ah, &text)) && text) std::snprintf(value, sizeof value, "\"%s\"", text);
                else if (ad.Type == d3dx::D3DXPT_FLOAT && SUCCEEDED(fx->GetFloat(ah, &f))) std::snprintf(value, sizeof value, "%g", f);
                else if (SUCCEEDED(fx->GetInt(ah, &n))) std::snprintf(value, sizeof value, "%d", n);
                line += std::string(" ") + ad.Name + "=" + value;
            }
            std::fprintf(stderr, "[gamefx]     pass %u %s:%s\n", pass, pd.Name ? pd.Name : "", line.c_str());
        }
        // OPENRASA_FXDISASM=<technique>: its passes' shaders, disassembled.
        const char* want = devEnv("OPENRASA_FXDISASM");
        if (!want || !t.Name || std::strcmp(want, t.Name) != 0) continue;
        for (UINT pass = 0; pass < t.Passes; ++pass) {
            d3dx::D3DXPASS_DESC pd = {};
            fx->GetPassDesc(fx->GetPass(h, pass), &pd);
            for (const DWORD* code : {pd.pVertexShaderFunction, pd.pPixelShaderFunction}) {
                d3dx::ID3DXBuffer* text = nullptr;
                if (code && SUCCEEDED(d3dx::library()->DisassembleShader(code, FALSE, nullptr, &text)) && text) {
                    std::fprintf(stderr, "[gamefx] pass %u (%s):\n%s\n", pass, pd.Name ? pd.Name : "",
                                 static_cast<const char*>(text->GetBufferPointer()));
                    text->Release();
                }
            }
        }
    }
}

void GameEffects::loadAllAndReport() {
    std::map<std::string, std::string> bases;
    for (const std::string& n : engine::assets().namesWithExtension(".fxc")) {
        const std::string l = lower(n);
        const size_t sp = l.rfind("sp_");
        if (sp != std::string::npos) bases.emplace(l.substr(0, sp), n.substr(0, sp));
    }
    size_t loaded = 0, failed = 0, techniques = 0, rejected = 0, emptyDeferred = 0;
    for (const auto& b : bases) {
        Effect* e = effect(b.second + ".fx");
        if (!e) {
            ++failed;
            continue;
        }
        ++loaded;
        techniques += e->techniques.size();
        rejected += e->rejected;
        if (!e->find(5, 0) && !e->find(0, 0)) ++emptyDeferred;
    }
    std::fprintf(stderr, "[gamefx] test: %zu effects (%s), %zu loaded, %zu failed; %zu techniques valid, %zu rejected; %zu with no static "
                         "deferred or forward technique\n",
                 bases.size(), profileSuffix(), loaded, failed, techniques, rejected, emptyDeferred);
    for (const auto& l : libraries_)
        std::fprintf(stderr, "[gamefx]   library %s: %zu techniques\n", l->file.c_str(), l->techniques.size());
}

}  // namespace gamefx
