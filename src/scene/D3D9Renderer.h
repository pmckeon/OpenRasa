#pragma once

#include "Renderer.h"

// The Direct3D 9 backend of Renderer (the d3d9 build: 32-bit Windows, XP). It draws the frame with the game's own effects (effects.glm,
// see render/GameEffects.h), as tabula_rasa.exe does. So far: model pieces SceneView hands over as GamePieces (static, opaque) with
// their effect's forward technique (RenderMode 0 - the game's renderer with deferred lighting off), lit by the sky's hemispheric and
// combined directional light; the frame is cleared to the sky colour. The generic mesh draws (draw, drawAdditive, drawTransporter ...) are
// accepted and dropped: game pieces cover them (drawGameTransporter, drawGameDecal).
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <unordered_set>
#include <thread>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include <memory>

namespace gamefx {
struct PassData;
}
struct IDirect3DBaseTexture9;
struct IDirect3DTexture9;
struct IDirect3DSurface9;
struct IDirect3DVertexBuffer9;
struct IDirect3DVertexDeclaration9;
namespace d3dx {
struct ID3DXEffect;
}
struct GpuPassTimer;   // OPENRASA_GPUTIME (D3D9Renderer.cpp)

class D3D9Renderer final : public Renderer {
public:
    explicit D3D9Renderer(gpu::Device* device);
    ~D3D9Renderer() override;
    D3D9Renderer(const D3D9Renderer&) = delete;
    D3D9Renderer& operator=(const D3D9Renderer&) = delete;

    gpu::Device* device() const override { return device_; }
    void resize(uint32_t width, uint32_t height) override;
    gpu::Texture* colourTarget() const override { return colour_; }
    void setDeferred(bool on) override { deferred_ = on; }
    void setAnisotropy(int level) override { anisotropy_ = level; }   // applied at the frame's recording (GameEffects::setAnisotropy)
    void setBloom(float strength) override { bloomWanted_ = strength; }   // taken with the frame (takeQueuedFrame)
    void setBloomView(int view) override { bloomViewWanted_ = view; }
    void setSoftParticles(float fadeMetres) override { softWanted_ = fadeMetres; }   // taken with the frame
    // The frame queued since the last recording started (beginFrame .. the draw calls) becomes the recorded one: recordAsync takes it
    // (on the caller's thread, the recording thread being idle), as does a direct record(). The main thread then queues the next frame
    // while this one records (main.cpp's d3d9 loop, one frame behind).
    // Deferred lighting (render mode 5, the game's DeferredLightingPhase) when Client.Graphics.DeferredLighting is on and the device can
    // (four render targets, Shader Model 3); otherwise every frame is the fallback renderer's.
    bool deferred() const override { return deferredActive(); }
    // Client.Graphics.HardwareFSAA without deferred lighting (the game: the device's multisample type, + 0x2f0, and a device reset): the
    // forward frame drawn into multisampled colour / depth surfaces of that count and resolved into the colour target (StretchRect).
    void setMultisample(uint32_t samples) override { requestedSamples_ = samples; }
    // Client.Graphics.Refractions (render settings bit 18): the water phase's refraction technique and the refraction phase's pieces.
    void setRefractions(bool on) override { refractions_ = on; }
    // Client.Graphics.Reflections (bit 17): an OpenRasa extra - the water's reflective technique with a reflection rendered across the
    // nearest water plane (decoded from the game's unused path: WaterPhase::UpdateReflectionScene, TRWaterReflectClip.fx).
    void setWaterReflections(bool on) override { reflections_ = on; }
    bool gbufferView() const override { return false; }
    uint32_t width() const override { return width_; }
    uint32_t height() const override { return height_; }

    GpuMesh createMesh(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices, bool lines) override;
    void destroyMesh(GpuMesh& mesh) override;
    uint64_t localShadowPassesRecorded() const override { return localShadowPasses_; }
    gpu::Buffer* createSkinBuffer(const std::vector<SkinVertex>& vertices) override;
    void destroyBuffer(gpu::Buffer*& buffer) override;
    // Bone palettes: the frame's skin matrices (one per bone, model space); setSkin names the palette a skinned game piece takes.
    uint32_t addBones(const std::vector<Mat4>& skinMatrices) override;
    void setSkin(gpu::Buffer*, uint32_t boneBase, bool) override { skinBase_ = int64_t(boneBase); }
    void clearSkin() override { skinBase_ = -1; }
    void setSway(const Vec4f& sway) override { sway_ = sway; }
    void setClutterFade(float fadeDistance) override { clutterFade_ = fadeDistance; }
    void setNextFading(int) override {}
    // The camera profile's body (TRCamera::AttachBody: phase "HUD" - the sniper reticle, the mech cockpit): its pieces go to phase 6,
    // drawn last with PhaseHUD.fx (no depth test or writes, SRCALPHA / INVSRCALPHA, alpha test > 1, no fog).
    void beginHudPhase() override { hudPhase_ = true; }
    void endHudPhase() override { hudPhase_ = false; }
    void setNextSky() override {}
    void setNextCastsNoShadow() override {}   // the piece's effect decides (no RenderMode 1 technique: no shadow)
    void setAddedBlend(bool) override {}

    void beginFrame(const Mat4& viewProjection, const tr::Vec3& cameraPosition, const SceneLighting& lighting) override;
    void setCameraAxes(const tr::Vec3& right, const tr::Vec3& up, const tr::Vec3& forward) override;
    void drawRefract(const GpuMesh&, const Mat4&, const RefractMaterial&) override {}
    void drawWater(const GpuMesh&, const Mat4&, const WaterMaterial&) override {}
    void setProjection(const Mat4&) override {}
    void setShadowCasting(bool on) override { castShadows_ = on; }
    void setShadowOnly(bool on) override { shadowOnly_ = on; }
    // The forward point lights of the body being drawn (SceneView::forwardLightMask - the game's LightTriage choice): slot bits.
    void setForwardLightMask(uint32_t mask) override { forwardMask_ = mask; }
    bool shadowOnly() const override { return shadowOnly_; }
    bool sunMapCovers(const tr::Vec3& centre, float radius) const override;
    void draw(const GpuMesh& mesh, const Mat4& model, const Vec4f& tint, bool lit, gpu::Texture* texture = nullptr, bool alphaTest = false,
              const Vec4f& hue = Vec4f{0, 0, 0, 0}, gpu::Texture* glow = nullptr, bool twoSided = false, float alphaReference = 0.5f,
              gpu::Texture* normalMap = nullptr, gpu::Texture* glossMap = nullptr, bool environment = false,
              const TrMaterial* trMaterial = nullptr, bool hairCutout = false, gpu::Texture* palDecal = nullptr) override;
    void drawTranslucent(const GpuMesh&, const Mat4&, const Vec4f&, gpu::Texture* = nullptr, gpu::Texture* = nullptr, int = 0, bool = false,
                         const TrMaterial* = nullptr) override {}
    void drawFadingForward(const GpuMesh&, const Mat4&, const Vec4f&, gpu::Texture*, const TrMaterial&, bool, int = 1, float = 0.0f, bool = false,
                           bool = false, float = 0.0f) override {}
    void drawAdditiveForward(const GpuMesh&, const Mat4&, const Vec4f&, gpu::Texture*, const TrMaterial&, bool, int, bool) override {}
    void drawAdditive(const GpuMesh&, const Mat4&, const Vec4f&, gpu::Texture*, bool = false, gpu::Texture* = nullptr, int = 0, bool = false,
                      const TrMaterial* = nullptr) override {}
    void drawTransporter(const GpuMesh&, const Mat4&, const TransporterOverlay&, bool) override {}
    void drawAnisoAdditive(const GpuMesh&, const Mat4&, const AnisoMaterial&, bool = false, bool = false) override {}
    void drawSkyEmissive(const GpuMesh&, const Mat4&, const Vec4f&, gpu::Texture*, bool, gpu::Texture* = nullptr, gpu::Texture* = nullptr,
                         uint32_t = 0) override {}
    void drawEmissive(const GpuMesh&, const Mat4&, const Vec4f&, const Vec4f&, gpu::Texture*, bool, gpu::Texture* = nullptr,
                      gpu::Texture* = nullptr, uint32_t = 0) override {}
    void drawTerrain(const GpuMesh& mesh, const TerrainMaterial& material) override;
    bool prepareTerrain(const GpuMesh& mesh) override;
    bool drawsGamePieces() const override { return true; }
    bool legacyLightFrame() const override { return !deferredActive(); }
    void drawGamePiece(const GamePiece& piece, const Mat4& world, float fade, const Vec4f& hue, const GameUv* uv = nullptr) override;
    void prepareGamePiece(const GamePiece& piece) override {
        if (!madePieces_.count(&piece)) in_.prepare.push_back(&piece);
    }
    void drawGameSkyPiece(const GamePiece& piece, const Mat4& world, const Vec4f& matDiffuse, const GameUv* uv = nullptr) override;
    void drawGameTransporter(const GamePiece& piece, const Mat4& world, const TransporterOverlay& overlay) override;
    void drawGameDecal(const GamePiece& piece, const Mat4& world, const Vec4f& matDiffuse, const GameUv* uv = nullptr) override;
    void setGameTerrain(const tr::Terrain* terrain, const std::vector<tr::TextureLayer>* layers) override;
    void setTerrainTriangles(const GpuMesh& mesh, const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices) override;
    void drawParticles(const std::vector<MeshVertex>& vertices, gpu::Texture* texture, uint32_t blendType, bool fog = true, bool sky = false) override;
    // Placed lights' globe maps (Tex_Globe): cube k at index k + 1, 2D (spot) cookie k at index k + 1 - the deferred light passes' globes.
    void setGlobeMaps(const std::vector<std::vector<tr::Rgba8>>& faces, uint32_t size) override;
    void setCookieMaps(const std::vector<std::vector<tr::Rgba8>>& layers, uint32_t size) override;
    void drawLocalShadowCaster(const GpuMesh& mesh, const Mat4& model, gpu::Texture* alphaTexture, float alphaReference, bool terrain, bool twoSided,
                               uint32_t lightMask) override;
    void drawGameLocalShadowCaster(const GamePiece& piece, const Mat4& world, uint32_t lightMask) override;
    // The region's environment cube (gGlobalEnvTexture, RegionManagerClient::TransitionEnvironmentMap).
    void setEnvironmentMap(gpu::Texture* cube) override { in_.environment = cube; }
    void record(gpu::CommandBuffer* commands) override;
    // The scene recorded on the renderer's own thread, as VulkanRenderer does (the device is made with D3DCREATE_MULTITHREADED). Direct3D 9's
    // calls are immediate, so the caller must not touch the device until waitRecord: main.cpp builds the UI (CPU only) meanwhile and waits
    // before the world texture's blit.
    void recordAsync() override;
    void waitRecord() override;

    void setPvsTree(const std::vector<PvsNodeGpu>&, uint32_t) override {}
    void recordPvsView(const Mat4&, const tr::Vec3&, uint32_t) override {}
    void clearPvsRow() override {}
    std::vector<uint32_t> downloadPvsRow() override { return {}; }

    size_t queuedDraws() const override { return queued_; }
    size_t queuedParticleVertices() const override { return in_.particleVertices.size(); }

private:
    void uploadBuffer(gpu::Buffer* buffer, const void* data, uint32_t size);
    struct PieceObjects;
    PieceObjects* objectsOf(const GamePiece& piece);
    IDirect3DBaseTexture9* textureNamed(const std::string& name, int parameterType);
    void setFrameParameters();
    // gfxLightTriage (2007 build, SetCurrent 0x0093c940): the lights reaching a piece, per type (Directional, Hemispheric, Point),
    // handed to its passes in order; triage() decides whether a pass is drawn (ePassResult bits: 1 render, 2 repeat) and sets the
    // global effect's light parameters and gNum<Type>Lights for it.
    struct LightsLeft {
        int32_t remaining[3] = {0, 0, 0};
        int32_t next[3] = {0, 0, 0};
        int32_t total = 0;
    };
    uint32_t triage(const gamefx::PassData& pass, LightsLeft& left);
    void setLight(int type, int slot, int light);
    struct QueuedPiece;
    void drawPieces();
    void drawGroup(const std::vector<const QueuedPiece*>& group, const char* phaseEffectName, int techniqueMode);
    void drawQueued(const QueuedPiece& q, int techniqueMode);
    void endOpenEffect();
    void drawOverlay(const QueuedPiece& q);
    std::vector<TransporterOverlay> overlays_;     // this frame's transporter overlays (QueuedPiece::overlay)
    std::vector<const GamePiece*> prepare_;        // this frame's prepareGamePiece pieces (their objects made after the frame, a few ms' worth)
    // Pieces whose objects are made (objectsOf, recording thread: piecesMadeNow_ under piecesMadeMutex_; moved into madePieces_ by
    // beginFrame, main thread), so prepareGamePiece passes on only the others. A freed piece's address taken by a new one only costs
    // that piece its early making.
    std::mutex piecesMadeMutex_;
    std::vector<const GamePiece*> piecesMadeNow_;
    std::unordered_set<const GamePiece*> madePieces_;
    IDirect3DTexture9* overlayStandIns_[3] = {nullptr, nullptr, nullptr};   // black, grey 0.5, clear: a missing layer's texture
    void sortForRuns(std::vector<const QueuedPiece*>& group);
    // An effect parameter's handle by name or semantic, looked up once (D3DX searches the effect's parameters by string every call): keyed
    // by the effect and the name pointer, confirmed by the name itself.
    const char* named(d3dx::ID3DXEffect* fx, const char* name);
    const char* semantic(d3dx::ID3DXEffect* fx, const char* name);
    struct HandleKey {
        const void* fx;
        const char* name;
        bool semantic;
        bool operator==(const HandleKey& o) const { return fx == o.fx && name == o.name && semantic == o.semantic; }
    };
    struct HandleKeyHash {
        size_t operator()(const HandleKey& k) const {
            return std::hash<const void*>()(k.fx) ^ (std::hash<const void*>()(k.name) * 31u) ^ size_t(k.semantic);
        }
    };
    std::unordered_map<HandleKey, std::pair<std::string, const char*>, HandleKeyHash> handleCache_;
    void workerLoop();
    std::unique_ptr<std::thread> worker_;
    std::mutex workerMutex_;
    std::condition_variable workerWake_, workerDone_;
    bool workerBusy_ = false, workerStop_ = false;
    FrameStats workerStats_;
    std::exception_ptr workerError_;
    // drawQueued: per material effect, the bytes its value loop last set on each parameter (by parameter index; cleared when anything
    // else writes it), the piece whose values it holds and whether something else wrote one since.
    struct EffectValues {
        std::vector<uint32_t> held;                          // per parameter: the valueId it holds from a material (0: unknown)
        std::vector<void*> heldTextures;                     // per texture parameter of PieceObjects::textures: what the effect holds
        uint64_t last = 0;                                   // PieceObjects::serial of the piece whose values it holds
        bool dirty = true;
    };
    // One per effect for the whole device: the effects are shared by every renderer (GameEffects::get(device)), so one renderer's
    // writes are what another's next draw finds. Renderers never record at the same time (main.cpp waits for the world's recording
    // before the UI's scene views draw).
    static std::unordered_map<d3dx::ID3DXEffect*, EffectValues>& valueCache();
    d3dx::ID3DXEffect* openFx_ = nullptr;     // drawQueued's run: the effect Begun, its technique and pass count
    const void* openTechnique_ = nullptr;     // a D3DXHANDLE
    unsigned openPasses_ = 0;
    int openPass_ = -1;
    // The buffers drawQueued last bound in the current group (drawGroup clears them): a run of the same piece binds them once.
    const void* boundDeclaration_ = nullptr;
    const void* boundVertices_ = nullptr;
    const void* boundIndices_ = nullptr;
    unsigned boundStride_ = 0;
    int terrainPrepareBudget_ = 3;   // blocks prepareTerrain may make masks for this frame   // drawQueued's single-pass technique pass left open over a run (-1: none)
    void copyFrame();
    bool renderReflection(const std::vector<const QueuedPiece*>& opaque, const std::vector<const QueuedPiece*>& water,
                          const std::vector<const QueuedPiece*>& sky);
    gpu::Texture* frameCopy_ = nullptr;         // the water / refraction phases' copy of the frame
    gpu::Texture* reflection_ = nullptr;        // the reflection (option) and its depth
    gpu::Texture* reflectionDepth_ = nullptr;
    std::atomic<bool> refractions_{true};     // set on the main thread, read by the recording
    std::atomic<bool> reflections_{false};
    void releaseTargets();
    struct QueuedPiece {
        const GamePiece* piece;
        Mat4 world;                 // gWorldMatrix (a skinned piece: its palette's slot 0, as the game's c94)
        Vec4f hue;                  // w > 0.5: the Hue parameter's colour
        std::vector<Mat4> palette;  // skinned: world x skin matrix per palette slot (gWorldMatrixArray)
        int phase = 0;              // 0 Opaque, 1 Translucent, 2 Additive (a fading opaque piece: Translucent), 3 Water, 4 Refraction,
                                    // 5 Sky, 6 HUD
        Vec4f skyDiffuse;           // Sky: MatDiffuse (SkyLayer::UpdateColor)
        float fade = 1;             // the body's opacity: MatDiffuse.a x it (GraphicsUtil::SetOpacity)
        float depth = 0;            // distance from the eye (Translucent: far to near)
        uint16_t points[4] = {0, 0, 0, 0};  // its forward point lights (SceneLighting light indices)
        int pointCount = 0;
        GameUv uv;                  // animated TexCoordTransforms
        Vec4f sway{0, 0, 0, 0};     // Renderer::setSway when queued: w 1 = gSwayRate / gSwayAmplitude = x / y (clutter: its container's)
        float clutterFade = 0;      // Renderer::setClutterFade when queued: the container's fade distance (0: not clutter)
        bool caster = true;         // the body casts into the sun's map (its class: Renderer::setShadowCasting)
        bool shadowOnly = false;    // only in the sun's map (out of the view; Renderer::setShadowOnly)
        uint32_t localMask = 0;     // a placed-light shadow caster: bit s = into shadow light s's map
        bool setDiffuse = false;    // drawGameDecal: MatDiffuse = skyDiffuse
        int overlay = -1;           // a transporter overlay over the piece (index into the frame's overlays), drawn with TRTransporter(2).fx
        Mat4 node;                  // gInvWorldScale's matrix: the piece's world (static), the body's placement (skinned - the hologram
                                    // trace: c106 = 1 / the entity scale, while gWorldMatrix is palette slot 0's)
    };
    std::vector<Mat4> bones_;       // this frame's skin matrices (addBones)
    uint32_t forwardMask_ = 0xffffffffu;
    const QueuedPiece* currentPiece_ = nullptr;   // the piece whose passes triage() is serving
    int64_t skinBase_ = -1;         // the palette setSkin named, -1 none
    std::vector<QueuedPiece> pieces_;
    std::function<bool(const GpuMesh&)> sunShadowCull_;   // renderSunShadow: a terrain block reaching the sun map's square
    // Particle quads and billboard sprites (drawParticles): world-space triangles, drawn after the Additive phase (sky layers' own
    // systems after the Sky phase) - see drawParticleBatches.
    struct ParticleBatch {
        uint32_t first = 0, count = 0;
        gpu::Texture* texture = nullptr;
        uint32_t blendType = 0;
        bool fog = true, sky = false;
    };
    std::vector<MeshVertex> particleVertices_;
    std::vector<ParticleBatch> particleBatches_;
    void drawParticleBatches(bool sky);
    // What the draw calls queue for a frame, filled on the main thread into in_ and swapped into the members below (which the recording
    // reads) when a recording starts (takeQueuedFrame) - so the next frame is queued while one records.
    struct Frame {
        std::vector<QueuedPiece> pieces;
        std::vector<GpuMesh> terrainBlocks, terrainShadowBlocks;
        std::vector<QueuedPiece> localCasters;
        std::vector<std::pair<GpuMesh, uint32_t>> localTerrainCasters;
        std::vector<MeshVertex> particleVertices;
        std::vector<ParticleBatch> particleBatches;
        std::vector<TransporterOverlay> overlays;
        std::vector<const GamePiece*> prepare;   // prepareGamePiece's pieces, nearest first
        SceneLighting lighting;
        Mat4 viewProjection = identityMatrix();
        Mat4 view = identityMatrix();
        tr::Vec3 eye{0, 0, 0}, cameraEye{0, 0, 0};
        gpu::Texture* environment = nullptr;
        bool terrainNormalGlowSpec = false;
    };
    Frame in_;
    void takeQueuedFrame();
    void recordFrame();
    void waitIdle();
    // Terrain (TRTerrainClient's Terrain_Normal): the blocks queued this frame and, per block, the client's alpha masks - the base mask
    // (255 where terrain exists) and one per texture layer present (relative opacity, tr::slotRelativeOpacity), one texel per sample.
    struct TerrainMasks;
    TerrainMasks* masksOf(const GpuMesh& mesh, bool pin = false);
    void drawTerrainBlocks(int passes = 3);   // bit 0: pass 0 (depth, the base mask), bit 1: the layer passes
    struct { int64_t frames = 0, terrainDraws = 0, terrainTriangles = 0, pieceDraws = 0, pieceTriangles = 0; } drawStats;   // the memory report's draw counts
    // ---- Deferred lighting (TRasa::DeferredLightingPhase, 2007 build; the targets and pass order from tabula_rasa.2.trace) ----
    // The G-buffer: four screen-sized render targets drawn at once (MRT_One .. MRT_Four: diffuse A8R8G8B8, glow / specular A8R8G8B8,
    // normal A8R8G8B8, depth R32F) over the frame's depth-stencil; the light buffers: two A2R10G10B10 accumulation targets (light,
    // specular - CreateHDRRenderTargets, GetBestAccumulationRenderTargetFormat); the full-screen quad (s_quadVB, 4 x float3).
    bool deferredActive() const;
    bool ensureDeferredTargets();
    void releaseDeferredTargets();
    // OpenRasa's bloom (setBloom; trrender's bloom.hlsl, here as an effect compiled from source by d3dx9_33): deferred frames only.
    // bloomCopy copies the frame target into bloomBase_ (after the translucent phase) / bloomMid_ (after the additive pieces) /
    // bloomNow_ (before the HUD phase); drawBloom
    // extracts, blurs and adds it over the frame target. Targets A8R8G8B8 (D3DPOOL_DEFAULT, released with the deferred targets).
    bool ensureBloom();
    void bloomCopy(IDirect3DTexture9* to);
    void drawBloom();
    // OpenRasa's soft particles (setSoftParticles; trrender scene.hlsl psSoftParticle, here an effect compiled from source): deferred
    // frames only - the G-buffer's depth target is the depth they read (forward frames have none to sample).
    float softWanted_ = 0.0f;            // setSoftParticles (main thread)
    float softFade_ = 0.0f;              // this frame's longest fade (m)
    IDirect3DTexture9* softDepth_ = nullptr;   // this frame's depth to sample (gbuffer_[3] on a deferred frame)
    bool softFailed_ = false;
    d3dx::ID3DXEffect* softFx_ = nullptr;
    float softA_ = 0.0f, softB_ = 0.0f;   // this frame's depth = a + b / view depth
    float bloomWanted_ = 0.0f;           // setBloom (main thread)
    int bloomViewWanted_ = 0;            // setBloomView (main thread)
    int bloomView_ = 0;                  // this frame's
    float bloomStrength_ = 0.0f;         // this frame's
    bool bloomFloat_ = false;            // the levels are 16-bit float (their alpha carries the glow's distance)
    bool bloomFailed_ = false;           // the effect did not compile: no bloom
    d3dx::ID3DXEffect* bloomFx_ = nullptr;
    IDirect3DTexture9* bloomBase_ = nullptr;
    IDirect3DTexture9* bloomMid_ = nullptr;
    IDirect3DTexture9* bloomNow_ = nullptr;
    IDirect3DTexture9* bloomHalf_ = nullptr;
    IDirect3DTexture9* bloomHalfBlur_ = nullptr;   // the half level's horizontal blur
    IDirect3DTexture9* bloomQuarter_[2] = {nullptr, nullptr};
    IDirect3DTexture9* bloomEighth_[2] = {nullptr, nullptr};
    void setDeferredInputs(d3dx::ID3DXEffect* fx);
    void drawFullScreenQuad();
    void drawDeferredLights();
    void drawComposite();
    bool ensureLightVolumes();
    bool renderSunShadow();
    void drawDisplayDebug();
    void drawOverdrawDisplay(int mode);
    void drawScreenQuad(d3dx::ID3DXEffect* fx);
    // Placed-light shadow maps: kept between frames, keyed by their place in SceneView's shadow layout (localShadowRect + cube).
    struct LocalMap {
        struct IDirect3DBaseTexture9* texture = nullptr;   // R32F 2D or cube
        uint32_t size = 0;
        bool cube = false;
        bool used = false;
        uint64_t lastUsed = 0;                          // localShadowFrame_ when it was last a shadow light's map
        int64_t bytes() const { return int64_t(size) * size * 4 * (cube ? 6 : 1); }
    };
    void evictLocalShadows();
    uint64_t localShadowFrame_ = 0;                     // renderLocalShadows calls (the maps' age clock)
    void renderLocalShadows();
    void releaseLocalShadows();
    Mat4 localShadowViewMatrix(int light, int face) const;
    std::map<uint64_t, LocalMap> localMaps_;
    std::map<uint32_t, IDirect3DSurface9*> localDepths_;   // a depth buffer per map size
    LocalMap* lightMap_[SceneLighting::maxLocalLights] = {};   // this frame: placed light i's map (null: none)
    std::vector<QueuedPiece> localCasters_;
    std::vector<std::pair<GpuMesh, uint32_t>> localTerrainCasters_;
    std::atomic<uint64_t> localShadowPasses_{0};   // localShadowPassesRecorded: back to 0 when the maps are lost (SceneView then draws them all again)
    IDirect3DTexture9* sunMap_ = nullptr;
    IDirect3DSurface9* sunDepth_ = nullptr;
    uint32_t sunMapSize_ = 0;
    Mat4 sunView_ = identityMatrix();
    Mat4 sunViewProjection_ = identityMatrix();
    bool sunShadowReady_ = false;      // this frame's sun map is drawn
    bool lastDeferredFrame_ = false;   // the last frame's path (logged when it changes)
    bool terrainShadow_ = false;       // drawTerrainBlocks: Terrain_ShadowMap into the sun's map
    int anisotropy_ = 0;         // wanted (main thread)
    int anisotropyApplied_ = -1; // last given to the effects (recording thread)
    bool terrainNormalGlowSpec_ = false;   // the terrain material's Terrain_Deferred_NormalGlowSpec (/dl_hqt)
    bool deferredWaterFrame_ = false;  // drawQueued: water / lava in a deferred frame (DeferredMode 1, the G-buffer depth)
    Vec4f sway_{0, 0, 0, 0};           // setSway: the next pieces' sway
    float clutterFade_ = 0;            // setClutterFade: the next pieces' container fade distance
    bool castShadows_ = true;
    bool hudPhase_ = false;
    std::atomic<uint32_t> requestedSamples_{0};   // setMultisample (main thread)
    IDirect3DSurface9* msColour_ = nullptr;        // the multisampled targets (D3DPOOL_DEFAULT: released when the device is lost)
    IDirect3DSurface9* msDepth_ = nullptr;
    uint32_t msSamples_ = 0, msWidth_ = 0, msHeight_ = 0;
    void releaseMultisample();            // beginHudPhase .. endHudPhase: queued pieces are the HUD phase's          // setShadowCasting: later pieces go into the sun's map
    std::vector<GpuMesh> terrainShadowBlocks_;   // terrain blocks only in the sun's shadow (drawTerrain with setShadowOnly)
    void drawPlacedLights();
    IDirect3DVertexBuffer9* volumeVertices_[3] = {nullptr, nullptr, nullptr};   // sphere, cone, box
    std::vector<gpu::Texture*> globes_;    // cube globes, index k - 1
    std::vector<gpu::Texture*> cookies_;   // 2D globes, index k - 1
    void releaseGlobes();
    struct IDirect3DIndexBuffer9* volumeIndices_[3] = {nullptr, nullptr, nullptr};
    bool runDeferredEffect(const char* name, const std::function<void(d3dx::ID3DXEffect*)>& setup, const std::function<void()>& draw);
    IDirect3DTexture9* gbuffer_[4] = {nullptr, nullptr, nullptr, nullptr};
    IDirect3DTexture9* accumulation_[2] = {nullptr, nullptr};
    IDirect3DVertexBuffer9* quad_ = nullptr;
    IDirect3DVertexDeclaration9* quadDeclaration_ = nullptr;
    uint32_t deferredWidth_ = 0, deferredHeight_ = 0;
    mutable std::atomic<int> deferredCapable_{-1};    // -1 not checked, 0 no, 1 yes
    std::atomic<bool> deferredFailed_{false};         // the targets could not be made: fallback frames from now on
    int pieceRenderMode_ = 0;             // drawQueued: 0 forward techniques, 5 the G-buffer (deferred) technique
    bool terrainDeferred_ = false;        // drawTerrainBlocks: Terrain_Deferred into the G-buffer
    void releaseTerrainMasks();
    std::vector<GpuMesh> terrainBlocks_;
    uint64_t terrainMaskEpoch_ = 0;   // counts the main terrain passes (TerrainMasks::usedEpoch)
    std::map<std::string, std::unique_ptr<TerrainMasks>> terrainMasks_;   // guarded by masksMutex_ (prepareTerrain runs on the main thread)
    std::mutex masksMutex_;
    // Each terrain block's triangles (setTerrainTriangles: x / z of its vertices and its indices), by its vertex buffer; guarded by
    // masksMutex_, dropped by destroyMesh. masksOf lists each layer's triangles from them.
    struct TerrainTriangles {
        std::vector<float> xz;
        std::vector<uint32_t> indices;
    };
    std::unordered_map<const void*, TerrainTriangles> terrainTriangles_;
    // A block's masks before they are uploaded (computeMasks / uploadMasks).
    struct MaskBuild {
        uint32_t column0 = 0, row0 = 0, width = 0, height = 0, textureWidth = 0, textureHeight = 0;
        std::vector<std::pair<int, std::vector<uint8_t>>> regions;   // the base mask (-1) then each layer present: texlayers.tab entry, bytes
        std::vector<uint32_t> lists;                                  // the layers' triangles, one list after another
        std::vector<std::pair<uint32_t, uint32_t>> ranges;            // per layer region: first index, triangle count
        bool listsMade = false;
    };
    static MaskBuild computeMasks(const GpuMesh& mesh, const tr::Terrain& t, const std::vector<tr::TextureLayer>* layers,
                                  const TerrainTriangles& triangles);
    std::unique_ptr<TerrainMasks> uploadMasks(MaskBuild& build);
    // The mask worker (prepareTerrain queues, the worker computes, prepareTerrain / masksOf upload); guarded by masksMutex_.
    struct MaskJob {
        GpuMesh mesh;
        TerrainTriangles triangles;
        MaskBuild build;
        bool done = false;
        int age = 0;   // eviction passes since it finished
    };
    std::map<std::string, std::shared_ptr<MaskJob>> maskJobs_;
    std::deque<std::shared_ptr<MaskJob>> maskQueue_;
    std::unique_ptr<std::thread> maskWorker_;
    std::condition_variable maskWake_, maskIdle_;
    bool maskStop_ = false;
    int maskBusy_ = 0;
    void maskWorkerLoop();
    void clearMaskJobs();
    const tr::Terrain* terrain_ = nullptr;
    const std::vector<tr::TextureLayer>* terrainLayers_ = nullptr;
    IDirect3DVertexDeclaration9* terrainDeclaration_ = nullptr;
    // The device's textures, shared by every D3D9Renderer on it (the world's and each UI scene view's): one copy of a texture however
    // many views show it, as the game's texture factory keeps one per asset. Freed with the last renderer.
    struct TextureCache {
        std::map<std::string, IDirect3DBaseTexture9*> textures;   // by lower-case name + parameter type; null = did not load
        int quality = -1;           // the level the textures were loaded at (SceneView::factoryTextureQuality: 0 Low, 1 Medium, 2 High)
        uint32_t generation = 0;    // raised when they are let go (a quality change): pieces fetch theirs again
        bool reloadVolumes = false; // a device reset happened: the volume textures are loaded again (see the reset listener)
        ~TextureCache();
    };
    static std::shared_ptr<TextureCache> sharedTextureCache(gpu::Device* device);
    std::shared_ptr<TextureCache> cache_;
    std::map<std::string, IDirect3DBaseTexture9*>& textures_;
    int& textureQuality_;
    uint32_t& textureGeneration_;
    Mat4 viewProjection_ = identityMatrix();
    // Direct3D 9 samples a pixel at its top-left corner, Direct3D 10+ / Vulkan at its centre. Views rasterised into width_ x height_
    // targets (the main view, the water reflection, scene widgets) are moved half a pixel up and left so pixels sample the scene where
    // the Vulkan renderer's do (rasterViewProjection); shadow maps are not (screenView_ false - their lookups expect Direct3D 9's grid).
    bool screenView_ = true;
    Mat4 rasterViewProjection() const;
    Mat4 view_ = identityMatrix();
    tr::Vec3 eye_{0, 0, 0};
    tr::Vec3 cameraEye_{0, 0, 0};       // the frame's camera (gReferencePoint; eye_ moves to a light or the mirror in their passes)
    double time_ = 0;
    gpu::Device* device_;
    gpu::Texture* colour_ = nullptr;
    gpu::Texture* depth_ = nullptr;
    gpu::Texture* environment_ = nullptr;
    uint32_t width_ = 0, height_ = 0;
    std::atomic<bool> deferred_{true};
    bool shadowOnly_ = false;
    SceneLighting lighting_;
    size_t queued_ = 0;
    uint64_t frames_ = 0;
    std::unique_ptr<GpuPassTimer> gpuTimer_;   // OPENRASA_GPUTIME: the GPU's time per pass (D3D9 timestamp queries)
    void gpuMark(int pass);
};
