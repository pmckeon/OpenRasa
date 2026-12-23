// D3D9Renderer.cpp - see D3D9Renderer.h.
#include "D3D9Renderer.h"
#include "DevEnv.h"

#include "../engine/Assets.h"
#include "../gpu/GpuD3D9.h"
#include "../render/GameEffects.h"
#include "GpuTexture.h"
#include "SceneView.h"
#include "dds.h"

#include <chrono>

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <map>
#include <set>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <stdexcept>
#include <string>
#include <thread>
#include <memory>

namespace {

// The deferred light volumes, as the original client uploads them (tabula_rasa.2.trace calls 43659 / 43665 / 43678 / 43690 / 43696).
const float kSphereVertices[114] = {
    0.0f, 1.06f, 0.0f, 1.06f, 0.0f, 0.0f, 0.0f, 0.0f, -1.06f,
    -1.06f, 0.0f, 0.0f, 0.0f, 0.0f, 1.06f, 0.0f, -1.06f, 0.0f,
    0.5247832f, 0.9209791f, 0.0f, 0.0f, 0.9209791f, -0.5247832f, 0.6119913f, 0.6119913f, -0.6119913f,
    0.0f, 0.5247832f, -0.9209791f, 0.9209791f, 0.5247832f, 0.0f, 0.5247832f, 0.0f, -0.9209791f,
    0.9209791f, 0.0f, -0.5247832f, -0.5247832f, 0.9209791f, 0.0f, -0.6119913f, 0.6119913f, -0.6119913f,
    -0.9209791f, 0.5247832f, 0.0f, -0.9209791f, 0.0f, -0.5247832f, -0.5247832f, 0.0f, -0.9209791f,
    0.0f, 0.9209791f, 0.5247832f, -0.6119913f, 0.6119913f, 0.6119913f, 0.0f, 0.5247832f, 0.9209791f,
    -0.5247832f, 0.0f, 0.9209791f, -0.9209791f, 0.0f, 0.5247832f, 0.6119913f, 0.6119913f, 0.6119913f,
    0.9209791f, 0.0f, 0.5247832f, 0.5247832f, 0.0f, 0.9209791f, 0.0f, -0.9209791f, -0.5247832f,
    0.5247832f, -0.9209791f, 0.0f, 0.6119913f, -0.6119913f, -0.6119913f, 0.9209791f, -0.5247832f, 0.0f,
    0.0f, -0.5247832f, -0.9209791f, -0.5247832f, -0.9209791f, 0.0f, -0.6119913f, -0.6119913f, -0.6119913f,
    -0.9209791f, -0.5247832f, 0.0f, 0.0f, -0.9209791f, 0.5247832f, -0.6119913f, -0.6119913f, 0.6119913f,
    0.0f, -0.5247832f, 0.9209791f, 0.6119913f, -0.6119913f, 0.6119913f,
};
const uint16_t kSphereIndices[216] = {
    0, 6, 7, 7, 8, 9, 7, 6, 8, 6, 10, 8, 9, 11, 2, 9, 8, 11,
    8, 12, 11, 8, 10, 12, 10, 1, 12, 0, 7, 13, 13, 14, 15, 13, 7, 14,
    7, 9, 14, 15, 16, 3, 15, 14, 16, 14, 17, 16, 14, 9, 17, 9, 2, 17,
    0, 13, 18, 18, 19, 20, 18, 13, 19, 13, 15, 19, 20, 21, 4, 20, 19, 21,
    19, 22, 21, 19, 15, 22, 15, 3, 22, 0, 18, 6, 6, 23, 10, 6, 18, 23,
    18, 20, 23, 10, 24, 1, 10, 23, 24, 23, 25, 24, 23, 20, 25, 20, 4, 25,
    5, 26, 27, 27, 28, 29, 27, 26, 28, 26, 30, 28, 29, 12, 1, 29, 28, 12,
    28, 11, 12, 28, 30, 11, 30, 2, 11, 5, 31, 26, 26, 32, 30, 26, 31, 32,
    31, 33, 32, 30, 17, 2, 30, 32, 17, 32, 16, 17, 32, 33, 16, 33, 3, 16,
    5, 34, 31, 31, 35, 33, 31, 34, 35, 34, 36, 35, 33, 22, 3, 33, 35, 22,
    35, 21, 22, 35, 36, 21, 36, 4, 21, 5, 27, 34, 34, 37, 36, 34, 27, 37,
    27, 29, 37, 36, 25, 4, 36, 37, 25, 37, 24, 25, 37, 29, 24, 29, 1, 24,
};
const float kConeVertices[180] = {
    0.0f, 0.0f, 1.0f, 0.4206888f, -0.3056483f, 1.0f, 0.52f, 0.0f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.52f, 0.0f, 1.0f, 0.4206888f, -0.3056483f, 1.0f,
    0.0f, 0.0f, 1.0f, 0.1606888f, -0.4945494f, 1.0f, 0.4206888f, -0.3056483f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.4206888f, -0.3056483f, 1.0f, 0.1606888f, -0.4945494f, 1.0f,
    0.0f, 0.0f, 1.0f, -0.1606888f, -0.4945494f, 1.0f, 0.1606888f, -0.4945494f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.1606888f, -0.4945494f, 1.0f, -0.1606888f, -0.4945494f, 1.0f,
    0.0f, 0.0f, 1.0f, -0.4206889f, -0.3056483f, 1.0f, -0.1606888f, -0.4945494f, 1.0f,
    0.0f, 0.0f, 0.0f, -0.1606888f, -0.4945494f, 1.0f, -0.4206889f, -0.3056483f, 1.0f,
    0.0f, 0.0f, 1.0f, -0.52f, 4.545984e-08f, 1.0f, -0.4206889f, -0.3056483f, 1.0f,
    0.0f, 0.0f, 0.0f, -0.4206889f, -0.3056483f, 1.0f, -0.52f, 4.545984e-08f, 1.0f,
    0.0f, 0.0f, 1.0f, -0.4206888f, 0.3056484f, 1.0f, -0.52f, 4.545984e-08f, 1.0f,
    0.0f, 0.0f, 0.0f, -0.52f, 4.545984e-08f, 1.0f, -0.4206888f, 0.3056484f, 1.0f,
    0.0f, 0.0f, 1.0f, -0.1606889f, 0.4945494f, 1.0f, -0.4206888f, 0.3056484f, 1.0f,
    0.0f, 0.0f, 0.0f, -0.4206888f, 0.3056484f, 1.0f, -0.1606889f, 0.4945494f, 1.0f,
    0.0f, 0.0f, 1.0f, 0.1606889f, 0.4945494f, 1.0f, -0.1606889f, 0.4945494f, 1.0f,
    0.0f, 0.0f, 0.0f, -0.1606889f, 0.4945494f, 1.0f, 0.1606889f, 0.4945494f, 1.0f,
    0.0f, 0.0f, 1.0f, 0.420689f, 0.3056481f, 1.0f, 0.1606889f, 0.4945494f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.1606889f, 0.4945494f, 1.0f, 0.420689f, 0.3056481f, 1.0f,
    0.0f, 0.0f, 1.0f, 0.52f, -9.091968e-08f, 1.0f, 0.420689f, 0.3056481f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.420689f, 0.3056481f, 1.0f, 0.52f, -9.091968e-08f, 1.0f,
};
const float kBoxVertices[72] = {
    -0.5f, 0.5f, 0.0f, 0.5f, 0.5f, 0.0f, -0.5f, -0.5f, 0.0f,
    0.5f, -0.5f, 0.0f, -0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 0.0f,
    -0.5f, -0.5f, 1.0f, 0.5f, -0.5f, 1.0f, -0.5f, -0.5f, 1.0f,
    -0.5f, 0.5f, 1.0f, -0.5f, -0.5f, 0.0f, -0.5f, 0.5f, 0.0f,
    0.5f, 0.5f, 1.0f, -0.5f, 0.5f, 1.0f, 0.5f, -0.5f, 1.0f,
    -0.5f, -0.5f, 1.0f, -0.5f, 0.5f, 1.0f, 0.5f, 0.5f, 1.0f,
    -0.5f, 0.5f, 0.0f, 0.5f, 0.5f, 0.0f, 0.5f, 0.5f, 0.0f,
    0.5f, 0.5f, 1.0f, 0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 1.0f,
};
const uint16_t kBoxIndices[36] = {
    0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7, 8, 9, 10, 10, 9, 11,
    12, 13, 14, 14, 13, 15, 16, 17, 18, 18, 17, 19, 20, 21, 22, 22, 21, 23,
};

// Logged before it is thrown: an exception that reaches a C frame (a Python binding, an SDL callback) ends in std::terminate with no
// exception left to report.
[[noreturn]] void fail(const char* what) {
    const std::string message = std::string(what) + ": " + gpu::GetError();
    std::fprintf(stderr, "[d3d9] %s\n", message.c_str());
    std::fflush(stderr);
    throw std::runtime_error(message);
}

std::string lower(std::string s) {   // ASCII only, as std::tolower in the "C" locale (the CRT's per-character locale lookups cost ~5 % of an XP frame)
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

// OpenRasa's matrices are column-vector (clip = M p); the game's shaders take row-vector matrices (p M, translation in the last row).
D3DMATRIX d3dMatrix(const Mat4& m) {
    const Vec4f* rows[4] = {&m.row0, &m.row1, &m.row2, &m.row3};
    D3DMATRIX d;
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = rows[c]->x;
        d.m[1][c] = rows[c]->y;
        d.m[2][c] = rows[c]->z;
        d.m[3][c] = rows[c]->w;
    }
    return d;
}

// An affine matrix's inverse (3 x 3 part inverted, translation brought back).
Mat4 affineInverse(const Mat4& m) {
    const float a = m.row0.x, b = m.row0.y, c = m.row0.z, d = m.row1.x, e = m.row1.y, f = m.row1.z, g = m.row2.x, h = m.row2.y, i = m.row2.z;
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    const float k = std::fabs(det) > 1e-20f ? 1.0f / det : 0.0f;
    Mat4 r = identityMatrix();
    r.row0 = {(e * i - f * h) * k, (c * h - b * i) * k, (b * f - c * e) * k, 0};
    r.row1 = {(f * g - d * i) * k, (a * i - c * g) * k, (c * d - a * f) * k, 0};
    r.row2 = {(d * h - e * g) * k, (b * g - a * h) * k, (a * e - b * d) * k, 0};
    const tr::Vec3 t{m.row0.w, m.row1.w, m.row2.w};
    r.row0.w = -(r.row0.x * t.x + r.row0.y * t.y + r.row0.z * t.z);
    r.row1.w = -(r.row1.x * t.x + r.row1.y * t.y + r.row1.z * t.z);
    r.row2.w = -(r.row2.x * t.x + r.row2.y * t.y + r.row2.z * t.z);
    return r;
}

// A general 4 x 4 inverse (Gauss-Jordan with partial pivoting); the identity when the matrix is singular.
Mat4 fullInverse(const Mat4& m) {
    float a[4][8];
    const Vec4f* rows[4] = {&m.row0, &m.row1, &m.row2, &m.row3};
    for (int r = 0; r < 4; ++r) {
        const float v[4] = {rows[r]->x, rows[r]->y, rows[r]->z, rows[r]->w};
        for (int c = 0; c < 4; ++c) {
            a[r][c] = v[c];
            a[r][c + 4] = r == c ? 1.0f : 0.0f;
        }
    }
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
        if (std::fabs(a[pivot][c]) < 1e-20f) return identityMatrix();
        if (pivot != c)
            for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[pivot][k]);
        const float k0 = 1.0f / a[c][c];
        for (int k = 0; k < 8; ++k) a[c][k] *= k0;
        for (int r = 0; r < 4; ++r)
            if (r != c && a[r][c] != 0.0f) {
                const float f = a[r][c];
                for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
            }
    }
    Mat4 out;
    Vec4f* outRows[4] = {&out.row0, &out.row1, &out.row2, &out.row3};
    for (int r = 0; r < 4; ++r) *outRows[r] = Vec4f{a[r][4], a[r][5], a[r][6], a[r][7]};
    return out;
}

// OPENRASA_D3D9_MEMLOG=1 (a diagnostic): what the renderers hold, printed every 10 s.
std::atomic<int64_t> memPieces{0}, memBufferBytes{0}, memCpuBytes{0}, memTextures{0}, memTextureBytes{0};
// With it, a thread walks the process's own address space every 100 ms (VirtualQuery up to the highest application address - 2 GB on
// 32-bit XP, 4 GB for a large-address-aware program on 64-bit Windows): the space in use and the largest free block, with their worst
// values, printed with the rest. The peak catches the transient ones (map loads).
std::atomic<int64_t> addressUsed{0}, addressPeak{0}, addressLargest{0}, addressSmallestLargest{0}, addressLimit{0};
void sampleAddressSpace() {
    SYSTEM_INFO info = {};
    GetSystemInfo(&info);
    const uintptr_t top = uintptr_t(info.lpMaximumApplicationAddress);
    addressLimit = int64_t(top) + 1;
    for (;;) {
        int64_t used = 0, largest = 0;
        uintptr_t at = 0;
        MEMORY_BASIC_INFORMATION m;
        while (at < top && VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m) == sizeof m) {
            const int64_t size = int64_t(m.RegionSize);
            if (m.State == MEM_FREE) largest = std::max(largest, size);
            else used += size;
            const uintptr_t next = uintptr_t(m.BaseAddress) + m.RegionSize;
            if (next <= at) break;
            at = next;
        }
        addressUsed = used;
        addressLargest = largest;
        if (used > addressPeak) addressPeak = used;
        if (addressSmallestLargest == 0 || largest < addressSmallestLargest) addressSmallestLargest = largest;
        Sleep(100);
    }
}
bool memLog() {
    static const bool on = [] {
        // OPENRASA_D3D9_MEMLOG=1: the report with the process heaps walked; 2 (main.cpp sets it for OpenRasa.diag): without the heap walk.
        const char* v = devEnv("OPENRASA_D3D9_MEMLOG");
        const bool yes = v && (*v == '1' || *v == '2');
        if (yes) std::thread(sampleAddressSpace).detach();
        return yes;
    }();
    return on;
}

template <typename T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

std::unordered_map<const void*, int64_t>& textureFileBytes() {
    static std::unordered_map<const void*, int64_t> m;
    return m;
}
void forgetTexture(IDirect3DBaseTexture9*& t) {
    if (!t) return;
    auto& m = textureFileBytes();
    if (const auto it = m.find(t); it != m.end()) {
        memTextures -= 1;
        memTextureBytes -= it->second;
        m.erase(it);
    }
    release(t);
}

}  // namespace

D3D9Renderer::TextureCache::~TextureCache() {
    for (auto& t : textures) forgetTexture(t.second);
}

std::shared_ptr<D3D9Renderer::TextureCache> D3D9Renderer::sharedTextureCache(gpu::Device* device) {
    static std::map<gpu::Device*, std::weak_ptr<TextureCache>> caches;
    std::shared_ptr<TextureCache> cache = caches[device].lock();
    if (!cache) caches[device] = cache = std::make_shared<TextureCache>();
    return cache;
}

D3D9Renderer::D3D9Renderer(gpu::Device* device)
    : cache_(sharedTextureCache(device)), textures_(cache_->textures), textureQuality_(cache_->quality),
      textureGeneration_(cache_->generation), device_(device) {
    // The deferred targets are D3DPOOL_DEFAULT: let go when the device is lost, made again at the next deferred frame.
    gpu::d3d9::addResetListener(device_, this, [this](bool lost) {
        if (lost) {
            releaseDeferredTargets();
            releaseMultisample();
            releaseLocalShadows();
            localShadowPasses_ = 0;
            // OPENRASA_GPUTIME's timestamp queries: with them alive IDirect3DDevice9::Reset fails (D3DERR_INVALIDCALL, seen on the
            // RTX 2070 and the laptop's HD 3000), and every later reset with it. Made again at the next frame.
            gpuTimer_.reset();
        } else {
            // The laptop's Intel HD 3000 (2026-12-23): after IDirect3DDevice9::Reset the managed volume textures come
            // back as garbage - the water's body (volume map x diffuse) turned clear with rainbow speckles, every alt-tab out of the
            // XP build; NVIDIA and Vulkan were fine. They are loaded again from their files at the next frame.
            cache_->reloadVolumes = true;
        }
    });
    // The game's effects, loaded as the client loads them (see GameEffects.h); OPENRASA_FXTEST=1 loads all of them and reports.
    if (gamefx::GameEffects* effects = gamefx::GameEffects::get(device_)) {
        const char* test = devEnv("OPENRASA_FXTEST");
        if (test && *test && *test != '0') effects->loadAllAndReport();
        if (const char* dump = devEnv("OPENRASA_FXDUMP")) {
            std::string list = dump;
            for (size_t at = 0; at < list.size();) {
                size_t comma = list.find(',', at);
                if (comma == std::string::npos) comma = list.size();
                if (comma > at) effects->dump(list.substr(at, comma - at));
                at = comma + 1;
            }
        }
    }
}

// A GamePiece's Direct3D objects and its prepared material: every non-shared numeric parameter of its effect with the effect's
// default value, then the piece's own values over them (effEffectImpl keeps such a buffer per material - GetDefaultParamValues - and
// sets it whole), and its textures.
struct D3D9Renderer::PieceObjects {
    IDirect3DVertexBuffer9* vertices = nullptr;
    IDirect3DIndexBuffer9* indices = nullptr;
    IDirect3DVertexDeclaration9* declaration = nullptr;
    uint32_t triangles = 0;
    int64_t bufferBytes = 0;                      // OPENRASA_D3D9_MEMLOG
    // The stored positions' bounding sphere in piece space (the sun shadow pass's cull); radius < 0: not known (never culled).
    float centreX = 0, centreY = 0, centreZ = 0, radius = -1.0f;
    gamefx::Effect* effect = nullptr;
    const gamefx::Technique* forward = nullptr;   // the forward technique of the piece's transform mode (static 0 / skinned 1)
    struct Value {
        d3dx::D3DXHANDLE handle;
        std::vector<uint8_t> bytes;
        uint32_t index = 0;          // the parameter's index in the effect (EffectValues::held)
        uint32_t id = 0;             // its bytes' interned id (valueId): equal ids, equal bytes
    };
    std::vector<Value> values;
    std::vector<uint32_t> materialValues;   // the values drawQueued sets from the material (all but the world transforms)
    uint32_t parameterCount = 0;                         // the effect's parameters (EffectValues::held's size)
    uint64_t serial = 0;                                 // never reused (a new piece may get a freed one's address)
    std::vector<std::pair<d3dx::D3DXHANDLE, IDirect3DBaseTexture9*>> textures;   // owned by D3D9Renderer::textures_
    std::vector<std::pair<std::string, int>> textureNames;   // per entry of textures: the file and its parameter type
    std::vector<uint32_t> textureIndex;                      // per entry of textures: its parameter's index (EffectValues::heldTextures)
    uint32_t textureGeneration = 0;                          // D3D9Renderer::textureGeneration_ the textures were taken at
    d3dx::D3DXHANDLE world = nullptr, inverseWorld = nullptr, worldView = nullptr, inverseWorldScale = nullptr;
    d3dx::D3DXHANDLE worldArray = nullptr, worldArrayPacked = nullptr, hue = nullptr, diffuse = nullptr;
    d3dx::D3DXHANDLE texTransform[4] = {nullptr, nullptr, nullptr, nullptr};   // TexCoordTransform0..3
    d3dx::D3DXHANDLE swayRate = nullptr, swayAmplitude = nullptr;              // gSwayRate / gSwayAmplitude (TRDiffMapVertColorWave)
    d3dx::D3DXHANDLE startFade = nullptr, fadeRate = nullptr, referencePoint = nullptr;   // gStartFadeDist / gFadeRate / gReferencePoint
    bool materialFade = false;                  // the material sets gStartFadeDist / gFadeRate itself (then left as it is)
    bool ok = false;
    ~PieceObjects() {
        if (bufferBytes) {
            memPieces -= 1;
            memBufferBytes -= bufferBytes;
        }
        release(vertices);
        release(indices);
        release(declaration);
    }
};

// OPENRASA_GPUTIME=1 (developer builds): the GPU's own time for each pass of the frame, from D3D9 timestamp queries (D3DQUERYTYPE_TIMESTAMP
// inside a TIMESTAMPDISJOINT pair, ticks from TIMESTAMPFREQ). A mark is issued after each pass; the queries of a frame are read back
// GPU_FRAMES frames later without waiting (a frame whose results are not in yet is skipped, not waited for), and the means over 2 s
// are logged with the frame-to-frame time (the GPU's whole frame: the scene, the UI and the present's copy). The time between two
// marks is the GPU work the device calls between them made.
struct GpuPassTimer {
    static constexpr int kPasses = 14;
    static constexpr int kFrames = 4;
    static constexpr const char* names[kPasses] = {"start", "terrain (overdraw view)", "opaque", "terrain", "sun shadow", "placed shadows", "lights",
                                                   "composite", "water", "sky", "translucent", "additive+particles", "refraction", "hud"};
    struct Frame {
        IDirect3DQuery9* disjoint = nullptr;
        IDirect3DQuery9* frequency = nullptr;
        IDirect3DQuery9* stamps[kPasses] = {};
        bool used[kPasses] = {};
        bool pending = false;
        uint64_t number = 0;
    };
    Frame frames[kFrames];
    Frame* current = nullptr;
    bool failed = false;
    double sums[kPasses] = {}, frameSum = 0;
    int counted = 0, frameCounted = 0;
    uint64_t lastStart = 0, lastNumber = 0, lastFrequency = 0;
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    uint32_t width = 0, height = 0;

    ~GpuPassTimer() {
        for (Frame& f : frames) {
            if (f.disjoint) f.disjoint->Release();
            if (f.frequency) f.frequency->Release();
            for (IDirect3DQuery9* q : f.stamps)
                if (q) q->Release();
        }
    }
    bool create(IDirect3DDevice9* d) {
        for (Frame& f : frames) {
            if (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &f.disjoint)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &f.frequency)))
                return false;
            for (IDirect3DQuery9*& q : f.stamps)
                if (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &q))) return false;
        }
        return true;
    }
    // The frame's results, when the GPU has them (S_FALSE: not yet).
    bool collect(Frame& f) {
        BOOL disjoint = TRUE;
        UINT64 frequency = 0, stamp[kPasses] = {};
        if (f.disjoint->GetData(&disjoint, sizeof disjoint, 0) != S_OK || f.frequency->GetData(&frequency, sizeof frequency, 0) != S_OK)
            return false;
        for (int i = 0; i < kPasses; ++i)
            if (f.used[i] && f.stamps[i]->GetData(&stamp[i], sizeof stamp[i], 0) != S_OK) return false;
        f.pending = false;
        if (disjoint || frequency == 0 || !f.used[0]) return true;   // the clock changed meanwhile: dropped
        const double toMs = 1000.0 / double(frequency);
        UINT64 previous = stamp[0];
        for (int i = 1; i < kPasses; ++i) {
            if (!f.used[i]) continue;
            sums[i] += double(stamp[i] - previous) * toMs;
            previous = stamp[i];
        }
        ++counted;
        if (lastNumber + 1 == f.number && lastFrequency == frequency && stamp[0] > lastStart) {
            frameSum += double(stamp[0] - lastStart) * toMs;
            ++frameCounted;
        }
        lastStart = stamp[0];
        lastNumber = f.number;
        lastFrequency = frequency;
        return true;
    }
    void report() {
        const auto now = std::chrono::steady_clock::now();
        if (now - since < std::chrono::seconds(2) || counted == 0) return;
        since = now;
        std::string line;
        double total = 0;
        char part[96];
        for (int i = 1; i < kPasses; ++i) {
            const double ms = sums[i] / counted;
            total += ms;
            std::snprintf(part, sizeof part, " %s %.2f", names[i], ms);
            line += part;
            sums[i] = 0;
        }
        std::fprintf(stderr, "[gputime] %ux%u, %d frames: scene %.2f ms =%s; frame to frame %.2f ms\n", width, height, counted, total,
                     line.c_str(), frameCounted ? frameSum / frameCounted : 0.0);
        counted = frameCounted = 0;
        frameSum = 0;
    }
};

void D3D9Renderer::gpuMark(int pass) {
    GpuPassTimer* t = gpuTimer_.get();
    if (!t || !t->current) return;
    t->current->stamps[pass]->Issue(D3DISSUE_END);
    t->current->used[pass] = true;
}

D3D9Renderer::~D3D9Renderer() {
    if (maskWorker_) {
        {
            std::lock_guard<std::mutex> lock(masksMutex_);
            maskStop_ = true;
        }
        maskWake_.notify_all();
        maskWorker_->join();
    }
    if (worker_) {
        {
            std::lock_guard<std::mutex> lock(workerMutex_);
            workerStop_ = true;
            workerWake_.notify_one();
        }
        worker_->join();
    }
    gpu::d3d9::removeResetListener(device_, this);
    releaseLocalShadows();
    releaseGlobes();
    releaseDeferredTargets();
    release(quad_);
    release(quadDeclaration_);
    for (int k = 0; k < 3; ++k) {
        release(volumeVertices_[k]);
        release(volumeIndices_[k]);
    }
    releaseTargets();
    releaseTerrainMasks();
    release(terrainDeclaration_);
    for (IDirect3DTexture9*& t : overlayStandIns_) release(t);
    releaseMultisample();
    if (colour_) gpu::ReleaseTexture(device_, colour_);
    if (depth_) gpu::ReleaseTexture(device_, depth_);
}

void D3D9Renderer::resize(uint32_t width, uint32_t height) {
    width = std::max(width, 1u);
    height = std::max(height, 1u);
    if (colour_ && width == width_ && height == height_) return;
    waitIdle();   // the targets a recording may still draw into
    if (colour_) gpu::ReleaseTexture(device_, colour_);
    if (depth_) gpu::ReleaseTexture(device_, depth_);
    releaseTargets();
    gpu::TextureCreateInfo info = {};
    info.type = gpu::TEXTURETYPE_2D;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.format = gpu::TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = gpu::TEXTUREUSAGE_COLOR_TARGET | gpu::TEXTUREUSAGE_SAMPLER;
    colour_ = gpu::CreateTexture(device_, &info);
    if (!colour_) fail("gpu::CreateTexture (colour target)");
    info.format = gpu::TEXTUREFORMAT_D24_UNORM_S8_UINT;
    info.usage = gpu::TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depth_ = gpu::CreateTexture(device_, &info);
    if (!depth_) fail("gpu::CreateTexture (depth target)");
    width_ = width;
    height_ = height;
}

void D3D9Renderer::uploadBuffer(gpu::Buffer* buffer, const void* data, uint32_t size) {
    gpu::TransferBufferCreateInfo transferInfo = {};
    transferInfo.usage = gpu::TRANSFERBUFFERUSAGE_UPLOAD;
    transferInfo.size = size;
    gpu::TransferBuffer* transfer = gpu::CreateTransferBuffer(device_, &transferInfo);
    std::memcpy(gpu::MapTransferBuffer(device_, transfer, false), data, size);
    gpu::UnmapTransferBuffer(device_, transfer);
    gpu::CommandBuffer* commands = gpu::AcquireCommandBuffer(device_);
    gpu::CopyPass* copy = gpu::BeginCopyPass(commands);
    gpu::TransferBufferLocation source = {};
    source.transfer_buffer = transfer;
    gpu::BufferRegion destination = {};
    destination.buffer = buffer;
    destination.size = size;
    gpu::UploadToBuffer(copy, &source, &destination, false);
    gpu::EndCopyPass(copy);
    gpu::SubmitCommandBuffer(commands);
    gpu::ReleaseTransferBuffer(device_, transfer);
}

GpuMesh D3D9Renderer::createMesh(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices, bool lines) {
    GpuMesh mesh;
    mesh.lines = lines;
    mesh.indexCount = uint32_t(indices.size());
    if (vertices.empty() || indices.empty()) return mesh;
    float lo[3] = {vertices[0].positionX, vertices[0].positionY, vertices[0].positionZ}, hi[3] = {lo[0], lo[1], lo[2]};
    for (const MeshVertex& v : vertices) {
        const float p[3] = {v.positionX, v.positionY, v.positionZ};
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], p[k]);
            hi[k] = std::max(hi[k], p[k]);
        }
    }
    mesh.centreX = (lo[0] + hi[0]) * 0.5f;
    mesh.centreY = (lo[1] + hi[1]) * 0.5f;
    mesh.centreZ = (lo[2] + hi[2]) * 0.5f;
    mesh.halfX = (hi[0] - lo[0]) * 0.5f;
    mesh.halfZ = (hi[2] - lo[2]) * 0.5f;
    float r2 = 0;
    for (const MeshVertex& v : vertices) {
        const float dx = v.positionX - mesh.centreX, dy = v.positionY - mesh.centreY, dz = v.positionZ - mesh.centreZ;
        r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
    }
    mesh.radius = std::sqrt(r2);
    gpu::BufferCreateInfo info = {};
    info.usage = gpu::BUFFERUSAGE_VERTEX;
    info.size = uint32_t(vertices.size() * sizeof(MeshVertex));
    mesh.vertices = gpu::CreateBuffer(device_, &info);
    info.usage = gpu::BUFFERUSAGE_INDEX;
    info.size = uint32_t(indices.size() * sizeof(uint32_t));
    mesh.indices = gpu::CreateBuffer(device_, &info);
    if (!mesh.vertices || !mesh.indices) {
        destroyMesh(mesh);
        fail("gpu::CreateBuffer");
    }
    uploadBuffer(mesh.vertices, vertices.data(), uint32_t(vertices.size() * sizeof(MeshVertex)));
    uploadBuffer(mesh.indices, indices.data(), uint32_t(indices.size() * sizeof(uint32_t)));
    return mesh;
}

void D3D9Renderer::setTerrainTriangles(const GpuMesh& mesh, const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices) {
    if (!mesh.vertices) return;
    TerrainTriangles t;
    t.xz.reserve(vertices.size() * 2);
    for (const MeshVertex& v : vertices) t.xz.push_back(v.positionX), t.xz.push_back(v.positionZ);
    t.indices = indices;
    std::lock_guard<std::mutex> lock(masksMutex_);
    terrainTriangles_[mesh.vertices] = std::move(t);
}

void D3D9Renderer::destroyMesh(GpuMesh& mesh) {
    if (mesh.vertices) {
        std::lock_guard<std::mutex> lock(masksMutex_);
        terrainTriangles_.erase(mesh.vertices);
    }
    if (mesh.vertices) gpu::ReleaseBuffer(device_, mesh.vertices);
    if (mesh.indices) gpu::ReleaseBuffer(device_, mesh.indices);
    mesh = GpuMesh();
}

gpu::Buffer* D3D9Renderer::createSkinBuffer(const std::vector<SkinVertex>& vertices) {
    if (vertices.empty()) return nullptr;
    gpu::BufferCreateInfo info = {};
    info.usage = gpu::BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    info.size = uint32_t(vertices.size() * sizeof(SkinVertex));
    gpu::Buffer* buffer = gpu::CreateBuffer(device_, &info);
    if (!buffer) fail("gpu::CreateBuffer (skin)");
    uploadBuffer(buffer, vertices.data(), info.size);
    return buffer;
}

void D3D9Renderer::destroyBuffer(gpu::Buffer*& buffer) {
    if (buffer) gpu::ReleaseBuffer(device_, buffer);
    buffer = nullptr;
}

void D3D9Renderer::beginFrame(const Mat4& viewProjection, const tr::Vec3& cameraPosition, const SceneLighting& lighting) {
    in_.lighting = lighting;
    terrainPrepareBudget_ = 6;   // prepareTerrain's uploads this frame (main thread; the masks themselves are computed on the worker)
    bones_.clear();
    skinBase_ = -1;
    in_.viewProjection = viewProjection;
    in_.eye = cameraPosition;
    in_.cameraEye = cameraPosition;
    queued_ = 0;
    in_.pieces.clear();
    in_.terrainBlocks.clear();
    in_.terrainShadowBlocks.clear();
    in_.localCasters.clear();
    in_.localTerrainCasters.clear();
    in_.particleVertices.clear();
    in_.particleBatches.clear();
    in_.overlays.clear();
    in_.prepare.clear();
    {
        std::lock_guard<std::mutex> lock(piecesMadeMutex_);
        madePieces_.insert(piecesMadeNow_.begin(), piecesMadeNow_.end());
        piecesMadeNow_.clear();
    }
}

// Whether a body out of view reaches this frame's sun map - the square renderSunShadow fits (its size from the shadow-distance limit,
// centred shadowAhead ahead of the camera, across the light), so SceneView queues it as a shadow-only caster. Before, this said no
// to everything: trees above the camera cast their dappled shadows only while some of them was on screen, so a small change of
// pitch turned the shadows on the ground on and off (Alia Das, 2026-12-11).
bool D3D9Renderer::sunMapCovers(const tr::Vec3& c, float radius) const {
    const SceneLighting& l = in_.lighting;
    if (!l.sunShadows || l.towardsLight.y <= 0.02f) return false;
    int s = int(l.sunShadowLimit / 0.035f);
    s = (s + 64) >= 0 ? (s + 64) >> 7 : -((-(s + 64) + 127) >> 7);
    const uint32_t size = std::min(uint32_t(std::max(s, 1)) << 7, 2048u);
    const float width = float(size) * 0.035f;
    const float extent = width * 0.5f;
    const float ahead = 28.0f * std::clamp((width - 15.0f) / 58.0f, 0.0f, 1.0f);
    const tr::Vec3 forward = scaled(normalized(l.towardsLight), -1.0f);
    const tr::Vec3 right = normalized(cross(std::fabs(forward.y) > 0.99f ? tr::Vec3{0, 0, 1} : tr::Vec3{0, 1, 0}, forward));
    const tr::Vec3 up = cross(forward, right);
    const tr::Vec3 level{l.cameraForward.x, 0, l.cameraForward.z};
    const float levelLength = std::sqrt(level.x * level.x + level.z * level.z);
    const tr::Vec3 centre = levelLength > 1e-4f ? add(in_.eye, scaled(level, ahead / levelLength)) : in_.eye;
    const tr::Vec3 d = subtract(c, centre);
    return std::fabs(dot(d, right)) <= extent + radius && std::fabs(dot(d, up)) <= extent + radius;
}

void D3D9Renderer::setCameraAxes(const tr::Vec3& right, const tr::Vec3& up, const tr::Vec3& forward) { in_.view = viewLH(in_.eye, right, up, forward); }

uint32_t D3D9Renderer::addBones(const std::vector<Mat4>& skinMatrices) {
    const uint32_t base = uint32_t(bones_.size());
    bones_.insert(bones_.end(), skinMatrices.begin(), skinMatrices.end());
    return base;
}

void D3D9Renderer::drawGamePiece(const GamePiece& piece, const Mat4& world, float fade, const Vec4f& hue, const GameUv* uv) {
    // The fade band (translucent forward drawing) comes later; a body faded out is not drawn.
    if (fade <= 0.01f) return;
    auto skinOf = [&](int bone, Mat4& out) {
        if (skinBase_ < 0 || bone < 0 || size_t(skinBase_) + size_t(bone) >= bones_.size()) return false;
        out = bones_[size_t(skinBase_) + size_t(bone)];
        return true;
    };
    QueuedPiece q{&piece, multiply(world, piece.boneWorld), hue, {}};
    // GraphicsUtil::SetOpacity (FUN_007ffd80 / FUN_007ffb90): a body below full opacity has MatDiffuse.a = its opacity on every piece
    // with a "Diffuse" parameter, and its Opaque-phase pieces move to the Translucent phase (drawn forward, blended).
    q.node = piece.palette.empty() ? q.world : world;
    if (uv) q.uv = *uv;
    // Its point lights: of the lights the triage names (setForwardLightMask: two light indices + 1; 0xffffffff = no body: every light of
    // the nearest 32), the point lights a forward pass may take - RenderMode 0 or 2 (the fallback renderer's legacy mode;
    // LightMaster::UpdateTriage / AcceptLightByRenderMode). SceneLighting: localSpot.w -2 = point, localBackColour.w 1 = RenderMode 1
    // (deferred only).
    auto takePoint = [&](int i) {
        if (i >= 0 && i < in_.lighting.localCount && q.pointCount < 4 && in_.lighting.localSpot[i].w == -2.0f &&
            in_.lighting.localBackColour[i].w != 1.0f)
            q.points[q.pointCount++] = uint16_t(i);
    };
    if (forwardMask_ == 0xffffffffu) {
        for (int i = 0; i < in_.lighting.localCount && i < 32; ++i) takePoint(i);
    } else {
        takePoint(int(forwardMask_ & 0xffffu) - 1);
        takePoint(int(forwardMask_ >> 16) - 1);
    }
    q.fade = std::min(fade, 1.0f);
    q.caster = castShadows_;
    q.sway = sway_;
    q.clutterFade = clutterFade_;
    q.shadowOnly = shadowOnly_;
    q.phase = piece.phase;
    if (q.fade < 0.999f && q.phase == 0) q.phase = 1;
    if (hudPhase_) {
        q.phase = 6;
        q.caster = false;
    }
    {
        const float dx = world.row0.w - in_.eye.x, dy = world.row1.w - in_.eye.y, dz = world.row2.w - in_.eye.z;
        q.depth = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    if (!piece.palette.empty()) {
        // gWorldMatrixArray[slot] = world x the slot's skin matrix (posed bone world x inverse bind) - the skinned vertex shaders blend
        // three of them per vertex (BLENDINDICES bytes 0 / 1 with the two stored weights, byte 2 with 1 - their sum).
        q.palette.resize(piece.palette.size());
        for (size_t i = 0; i < piece.palette.size(); ++i) {
            Mat4 skin = i < piece.restPalette.size() ? piece.restPalette[i] : identityMatrix();
            skinOf(piece.palette[i], skin);
            q.palette[i] = multiply(world, skin);
        }
        q.world = q.palette[0];
    } else if (piece.skinBone >= 0) {
        Mat4 skin;
        if (skinOf(piece.skinBone, skin)) q.world = multiply(multiply(world, skin), multiply(piece.skinBack, piece.boneWorld));
    }
    in_.pieces.push_back(std::move(q));
    ++queued_;
}

// A sky layer's piece (TRasa::SkyLayer: GraphicsUtil::SetPhase(body, "Sky", true) puts every piece of the layer's body in the Sky phase,
// with its AlphaBlendEnable parameter true; SkyLayer::UpdateColor sets MatDiffuse / MatEmissive by name on them). Drawn in queue order
// (the layers in the .sky file's order), lit by the frame's forward hemispheric and directional light only.
void D3D9Renderer::drawGameSkyPiece(const GamePiece& piece, const Mat4& world, const Vec4f& matDiffuse, const GameUv* uv) {
    const size_t before = in_.pieces.size();
    drawGamePiece(piece, world, 1.0f, Vec4f{0, 0, 0, 0}, uv);
    if (in_.pieces.size() == before) return;
    QueuedPiece& q = in_.pieces.back();
    q.phase = 5;
    q.pointCount = 0;
    q.skyDiffuse = matDiffuse;
}

// A transporter overlay (SfxTransporterVFXProduct / SfxTransporter2VFXProduct): the piece queued once more, in the Additive phase (both
// effects' Phase is "Additive": PhaseAdditive's SRCALPHA / ONE, no depth writes), to be drawn with the overlay's effect (drawOverlay).
void D3D9Renderer::drawGameTransporter(const GamePiece& piece, const Mat4& world, const TransporterOverlay& overlay) {
    const size_t before = in_.pieces.size();
    drawGamePiece(piece, world, 1.0f, Vec4f{0, 0, 0, 0});
    if (in_.pieces.size() == before) return;
    QueuedPiece& q = in_.pieces.back();
    q.phase = 2;
    q.pointCount = 0;
    q.caster = false;
    q.overlay = int(in_.overlays.size());
    in_.overlays.push_back(overlay);
}

// A targeting decal (UserController::InitTargetBodies keeps the first piece's MatDiffuse handle and sets the colour and alpha on it).
void D3D9Renderer::drawGameDecal(const GamePiece& piece, const Mat4& world, const Vec4f& matDiffuse, const GameUv* uv) {
    const size_t before = in_.pieces.size();
    drawGamePiece(piece, world, 1.0f, Vec4f{0, 0, 0, 0}, uv);
    if (in_.pieces.size() == before) return;
    QueuedPiece& q = in_.pieces.back();
    q.skyDiffuse = matDiffuse;
    q.setDiffuse = true;
    q.caster = false;
}

IDirect3DBaseTexture9* D3D9Renderer::textureNamed(const std::string& name, int parameterType) {
    const std::string key = lower(name) + char('0' + parameterType);
    auto it = textures_.find(key);
    if (it != textures_.end()) return it->second;
    IDirect3DBaseTexture9* texture = nullptr;
    std::vector<uint8_t> bytes;
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    const d3dx::Library* x = d3dx::library();
    // The texture quality (BindTextureBasedOnQuality 0x006a1750; see SceneView::readTexture): Low - "<name>_low<.ext>" in its place when
    // it exists; Medium - a mipmapped texture over 512 loads without its top level (the load callback 0x006a1570 sets the mip filter
    // D3DX_SKIP_DDS_MIP_LEVELS(1, D3DX_FILTER_BOX) - 2D, cube and volume alike), not on a _low file; High - as stored.
    bool low = false;
    if (textureQuality_ == 0 && !name.empty()) {
        const std::string l = lower(name);
        const size_t dot = l.rfind('.');
        low = dot != std::string::npos && engine::assets().tryRead(l.substr(0, dot) + "_low" + l.substr(dot), bytes);
    }
    if (d && x && !name.empty() && (low || engine::assets().tryRead(name, bytes))) {
        UINT mipFilter = d3dx::DEFAULT;
        if (textureQuality_ == 1 && !low) {
            try {
                const tr::DdsHeader h = tr::readDdsHeader(bytes);
                if (h.mipCount > 1 && (h.width > 512 || h.height > 512)) mipFilter = (1u << 26) | 5u;   // D3DX_SKIP_DDS_MIP_LEVELS(1, BOX)
            } catch (const std::exception&) {
            }
        }
        // As effTextureImpl::Load (2007 build, 0x00954be0) without a load context: width / height / depth 0 - the file's size rounded up to
        // powers of two (a 2048 x 1188 character-select backdrop is 2048 x 2048; VMware's XP device refuses it at its stored size) -,
        // format D3DX_FROM_FILE, the file's mip levels (the engine asks D3DX_FROM_FILE for an eTEX_MIPMAPPED texture, else 1 - which
        // textures carry the flag is not traced), managed, filters D3DX_DEFAULT.
        const D3DFORMAT fromFile = D3DFORMAT(d3dx::FROM_FILE);
        HRESULT hr = E_FAIL;
        if (parameterType == d3dx::D3DXPT_TEXTURECUBE) {
            IDirect3DCubeTexture9* t = nullptr;
            hr = x->CreateCubeTextureFromFileInMemoryEx(d, bytes.data(), UINT(bytes.size()), 0, d3dx::FROM_FILE, 0, fromFile,
                                                        D3DPOOL_MANAGED, d3dx::DEFAULT, mipFilter, 0, nullptr, nullptr, &t);
            texture = t;
        } else if (parameterType == d3dx::D3DXPT_TEXTURE3D) {
            IDirect3DVolumeTexture9* t = nullptr;
            hr = x->CreateVolumeTextureFromFileInMemoryEx(d, bytes.data(), UINT(bytes.size()), 0, 0, 0, d3dx::FROM_FILE, 0, fromFile, D3DPOOL_MANAGED, d3dx::DEFAULT,
                                                          mipFilter, 0, nullptr, nullptr, &t);
            // OpenRasa: a device without compressed volume textures (VMware's XP driver refuses the water's DXT5 volume maps,
            // D3DERR_NOTAVAILABLE - the water then has no body colour) gets them decompressed. The engine asks for the file's format
            // only, so the original would lose them there too (UNVERIFIED).
            if (FAILED(hr))
                hr = x->CreateVolumeTextureFromFileInMemoryEx(d, bytes.data(), UINT(bytes.size()), 0, 0, 0, d3dx::FROM_FILE, 0, D3DFMT_A8R8G8B8,
                                                              D3DPOOL_MANAGED, d3dx::DEFAULT, mipFilter, 0, nullptr, nullptr, &t);
            texture = t;
        } else {
            IDirect3DTexture9* t = nullptr;
            hr = x->CreateTextureFromFileInMemoryEx(d, bytes.data(), UINT(bytes.size()), 0, 0, d3dx::FROM_FILE, 0,
                                                    fromFile, D3DPOOL_MANAGED, d3dx::DEFAULT, mipFilter, 0, nullptr, nullptr, &t);
            texture = t;
        }
        if (FAILED(hr)) {
            std::fprintf(stderr, "[d3d9] texture %s did not load (0x%08lx)\n", name.c_str(), static_cast<unsigned long>(hr));
            texture = nullptr;
        }
    }
    if (texture) {
        memTextures += 1;
        memTextureBytes += int64_t(bytes.size());
        textureFileBytes()[texture] = int64_t(bytes.size());
    }
    return textures_[key] = texture;
}

namespace {
// One id per distinct byte string of a material value (made once, when a piece's objects are), so drawQueued compares ids, not bytes.
uint32_t valueId(const std::vector<uint8_t>& bytes) {
    static std::mutex lock;
    static std::unordered_map<std::string, uint32_t> ids;
    std::lock_guard<std::mutex> guard(lock);
    const auto it = ids.emplace(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()), uint32_t(ids.size() + 1));
    return it.first->second;
}
}  // namespace

D3D9Renderer::PieceObjects* D3D9Renderer::objectsOf(const GamePiece& piece) {
    if (piece.gpu) return static_cast<PieceObjects*>(piece.gpu.get());
    auto objects = std::make_shared<PieceObjects>();
    piece.gpu = objects;
    {
        std::lock_guard<std::mutex> lock(piecesMadeMutex_);
        piecesMadeNow_.push_back(&piece);
    }
    PieceObjects& o = *objects;
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    if (!d || !effects || piece.vertexCount == 0 || piece.indices.size() < 3) return &o;
    o.effect = effects->effect(piece.effect);
    if (!o.effect) return &o;
    // TransformMode 1 (skinned: the palette in gWorldMatrixArray) for a skinned piece, else 0.
    o.forward = o.effect->find(0, piece.palette.empty() ? 0 : 1);
    if (!o.forward) return &o;
    d3dx::ID3DXEffect* fx = o.effect->fx;
    // Geometry: the stored bytes in their own layout (stream 0).
    std::vector<D3DVERTEXELEMENT9> elements;
    for (const tr::VertexElement& e : piece.layout)
        elements.push_back(D3DVERTEXELEMENT9{0, WORD(e.offset), BYTE(e.type), BYTE(e.method), BYTE(e.usage), BYTE(e.usageIndex)});
    elements.push_back(D3DVERTEXELEMENT9{0xFF, 0, D3DDECLTYPE_UNUSED, 0, 0, 0});
    if (FAILED(d->CreateVertexDeclaration(elements.data(), &o.declaration))) return &o;
    const UINT vbSize = UINT(piece.vertices.size());
    void* p = nullptr;
    if (FAILED(d->CreateVertexBuffer(vbSize, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &o.vertices, nullptr)) ||
        FAILED(o.vertices->Lock(0, vbSize, &p, 0)))
        return &o;
    std::memcpy(p, piece.vertices.data(), vbSize);
    o.vertices->Unlock();
    // The bounding sphere of the stored positions (POSITION 0 as FLOAT3): the box's middle and its farthest vertex.
    for (const tr::VertexElement& e : piece.layout) {
        if (e.usage != D3DDECLUSAGE_POSITION || e.usageIndex != 0 || e.type != D3DDECLTYPE_FLOAT3 || piece.stride < e.offset + 12) continue;
        float lo[3] = {3.4e38f, 3.4e38f, 3.4e38f}, hi[3] = {-3.4e38f, -3.4e38f, -3.4e38f};
        auto at = [&](uint32_t i, int c) {
            float f;
            std::memcpy(&f, piece.vertices.data() + size_t(i) * piece.stride + e.offset + 4 * c, 4);
            return f;
        };
        const uint32_t count = std::min<uint32_t>(piece.vertexCount, uint32_t(piece.vertices.size() / std::max(piece.stride, 1u)));
        for (uint32_t i = 0; i < count; ++i)
            for (int c = 0; c < 3; ++c) {
                lo[c] = std::min(lo[c], at(i, c));
                hi[c] = std::max(hi[c], at(i, c));
            }
        if (count == 0) break;
        o.centreX = 0.5f * (lo[0] + hi[0]);
        o.centreY = 0.5f * (lo[1] + hi[1]);
        o.centreZ = 0.5f * (lo[2] + hi[2]);
        float r2 = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const float dx = at(i, 0) - o.centreX, dy = at(i, 1) - o.centreY, dz = at(i, 2) - o.centreZ;
            r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
        }
        o.radius = std::sqrt(r2);
        break;
    }
    // 16-bit indices when they fit (older cards cap 32-bit indices; the game's own index chunks are 16-bit).
    const bool shortIndices = piece.vertexCount <= 0xFFFF;
    const UINT ibSize = UINT(piece.indices.size() * (shortIndices ? 2 : 4));
    if (FAILED(d->CreateIndexBuffer(ibSize, D3DUSAGE_WRITEONLY, shortIndices ? D3DFMT_INDEX16 : D3DFMT_INDEX32, D3DPOOL_MANAGED, &o.indices, nullptr)) ||
        FAILED(o.indices->Lock(0, ibSize, &p, 0)))
        return &o;
    if (shortIndices)
        for (size_t k = 0; k < piece.indices.size(); ++k) static_cast<uint16_t*>(p)[k] = uint16_t(piece.indices[k]);
    else
        std::memcpy(p, piece.indices.data(), ibSize);
    o.indices->Unlock();
    o.triangles = uint32_t(piece.indices.size() / 3);
    o.bufferBytes = int64_t(vbSize) + int64_t(ibSize);
    memCpuBytes += int64_t(piece.vertices.size() + piece.indices.size() * sizeof(piece.indices[0]));
    // The managed buffers hold the geometry now (and keep it across a device reset): the piece's copy goes.
    std::vector<uint8_t>().swap(piece.vertices);
    std::vector<uint32_t>().swap(piece.indices);
    memPieces += 1;
    memBufferBytes += o.bufferBytes;
    // The material: the effect's defaults for every non-shared numeric parameter, then the piece's values.
    float modulate = 0.5f;   // gModulateScale (effGlobalEffect::LoadGlobalEffect reads it; 0.5 in PalGlobalEffect)
    if (d3dx::ID3DXEffect* global = effects->global())
        if (d3dx::D3DXHANDLE h = global->GetParameterByName(nullptr, "gModulateScale")) global->GetFloat(h, &modulate);
    d3dx::D3DXEFFECT_DESC desc = {};
    fx->GetDesc(&desc);
    std::map<std::string, size_t> valueOf;
    for (UINT i = 0; i < desc.Parameters; ++i) {
        d3dx::D3DXHANDLE h = fx->GetParameter(nullptr, i);
        d3dx::D3DXPARAMETER_DESC pd = {};
        if (FAILED(fx->GetParameterDesc(h, &pd)) || (pd.Flags & 1) || pd.Class == d3dx::D3DXPC_OBJECT || pd.Class == d3dx::D3DXPC_STRUCT ||
            pd.Bytes == 0 || !pd.Name)
            continue;
        PieceObjects::Value v{h, std::vector<uint8_t>(pd.Bytes), i};
        if (FAILED(fx->GetValue(h, v.bytes.data(), pd.Bytes))) continue;
        valueOf[pd.Name] = o.values.size();
        o.values.push_back(std::move(v));
    }
    {
        // A piece's objects are shared by every renderer on the device (a model a UI scene view showed first, then the world): each
        // renderer keeps its own EffectValues and looks them up when drawing.
        o.parameterCount = desc.Parameters;
        static std::atomic<uint64_t> nextSerial{0};
        o.serial = ++nextSerial;
    }
    for (const tr::GeoParameter& gp : piece.parameters) {
        d3dx::D3DXHANDLE h = fx->GetParameterByName(nullptr, gp.key.c_str());
        if (!h) continue;
        d3dx::D3DXPARAMETER_DESC pd = {};
        if (FAILED(fx->GetParameterDesc(h, &pd)) || (pd.Flags & 1)) continue;
        if (pd.Type >= d3dx::D3DXPT_TEXTURE && pd.Type <= d3dx::D3DXPT_TEXTURECUBE) {
            o.textures.push_back({h, textureNamed(gp.value, int(pd.Type))});
            o.textureNames.push_back({gp.value, int(pd.Type)});
            uint32_t index = 0;
            while (index < desc.Parameters && fx->GetParameter(nullptr, index) != h) ++index;
            o.textureIndex.push_back(index);
            continue;
        }
        const auto vi = valueOf.find(gp.key);
        if (vi == valueOf.end()) continue;
        std::vector<uint8_t>& bytes = o.values[vi->second].bytes;
        if (pd.Type == d3dx::D3DXPT_BOOL && bytes.size() >= 4) {
            const BOOL b = gp.value == "true" ? TRUE : FALSE;
            std::memcpy(bytes.data(), &b, 4);
        } else if (pd.Type == d3dx::D3DXPT_INT && bytes.size() >= 4) {
            const INT n = std::atoi(gp.value.c_str());
            std::memcpy(bytes.data(), &n, 4);
        } else if (pd.Type == d3dx::D3DXPT_FLOAT) {
            std::vector<float> f;
            const char* c = gp.value.c_str();
            char* end = nullptr;
            for (float x = std::strtof(c, &end); end != c; x = std::strtof(c, &end)) {
                f.push_back(x);
                c = end;
            }
            // effEffectImpl::SetColor (FUN_005bd040): a parameter whose semantic contains "HueColor" (Hue: HueColor, Hue2: HueColor2)
            // has rgb - 0.5; one whose semantic contains Diffuse / Ambient / Emissive rgb x gModulateScale.
            if (pd.Class == d3dx::D3DXPC_VECTOR && f.size() >= 3) {
                const std::string semantic = pd.Semantic ? pd.Semantic : "";
                if (semantic.find("HueColor") != std::string::npos)
                    for (int k = 0; k < 3; ++k) f[size_t(k)] -= 0.5f;
                else if (semantic.find("Diffuse") != std::string::npos || semantic.find("Ambient") != std::string::npos ||
                         semantic.find("Emissive") != std::string::npos)
                    for (int k = 0; k < 3; ++k) f[size_t(k)] *= modulate;
            }
            std::memcpy(bytes.data(), f.data(), std::min(bytes.size(), f.size() * sizeof(float)));
        }
    }
    o.world = semantic(fx, "World");
    o.inverseWorld = semantic(fx, "InvWorld");
    o.worldView = semantic(fx, "WorldView");
    o.inverseWorldScale = semantic(fx, "InvWorldScale");
    o.worldArray = semantic(fx, "WorldArray");
    o.worldArrayPacked = semantic(fx, "WorldArrayPacked");
    o.hue = semantic(fx, "HueColor");
    o.diffuse = semantic(fx, "Diffuse");
    o.swayRate = named(fx, "gSwayRate");
    o.swayAmplitude = named(fx, "gSwayAmplitude");
    // Only the Wave effect's vertex shaders read the clutter fade (TRTerrain declares the names too, unused by its shaders).
    if (named(fx, "gSwayRate")) {
        o.startFade = named(fx, "gStartFadeDist");
        o.fadeRate = named(fx, "gFadeRate");
        o.referencePoint = named(fx, "gReferencePoint");
        for (const PieceObjects::Value& v : o.values) o.materialFade = o.materialFade || v.handle == o.startFade || v.handle == o.fadeRate;
    }
    for (int k = 0; k < 4; ++k) o.texTransform[k] = fx->GetParameterByName(nullptr, ("TexCoordTransform" + std::to_string(k)).c_str());
    o.textureGeneration = textureGeneration_;
    for (uint32_t k = 0; k < o.values.size(); ++k) {
        PieceObjects::Value& v = o.values[k];
        v.id = valueId(v.bytes);
        if (v.handle == o.world || v.handle == o.inverseWorld || v.handle == o.worldView || v.handle == o.inverseWorldScale) continue;
        o.materialValues.push_back(k);
    }
    o.ok = true;
    return &o;
}

// The view-projection geometry is rasterised with: in a screen view clip x moved left and y up by half a pixel (1 / width and 1 / height
// in NDC, times w), so a Direct3D 9 pixel (sampled at its corner) covers what a Vulkan pixel (sampled at its centre) covers. Without it the
// XP build's picture sat half a pixel off the Vulkan build's (measured on the login screen, 2026-11-30). The game's own picture is the
// unconverted one: SceneView moves the projection it hands both builds by that half pixel to match retail. (The login screen's dark skyline
// line was not this: the UI blended the scene by the alpha the game's shaders write - see UiRender.cpp, unbuffered SceneViews.)
// What reads positions back from the screen (gInvViewProjectionMatrix, the water's InvProjection, the
// light passes' ProjToLightView) keeps the unshifted matrix: a pixel's centre uv then names the point it was rasterised at.
Mat4 D3D9Renderer::rasterViewProjection() const {
    if (!screenView_ || width_ == 0 || height_ == 0) return viewProjection_;
    Mat4 m = viewProjection_;
    const float sx = 1.0f / float(width_), sy = 1.0f / float(height_);
    m.row0 = Vec4f{m.row0.x - m.row3.x * sx, m.row0.y - m.row3.y * sx, m.row0.z - m.row3.z * sx, m.row0.w - m.row3.w * sx};
    m.row1 = Vec4f{m.row1.x + m.row3.x * sy, m.row1.y + m.row3.y * sy, m.row1.z + m.row3.z * sy, m.row1.w + m.row3.w * sy};
    return m;
}

void D3D9Renderer::setFrameParameters() {
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    d3dx::ID3DXEffect* g = effects ? effects->global() : nullptr;
    if (!g) return;
    auto handle = [&](const char* name) { return g->GetParameterByName(nullptr, name); };
    const D3DMATRIX vp = d3dMatrix(rasterViewProjection());
    const D3DMATRIX v = d3dMatrix(view_);
    g->SetMatrix(handle("gViewProjectionMatrix"), &vp);
    g->SetMatrix(handle("gViewMatrix"), &v);
    const D3DMATRIX ivp = d3dMatrix(fullInverse(viewProjection_));
    g->SetMatrix(handle("gInvViewProjectionMatrix"), &ivp);   // the deferred light passes rebuild positions from depth with it
    const float eye[3] = {eye_.x, eye_.y, eye_.z};
    g->SetFloatArray(handle("gWorldEyePos"), eye, 3);
    g->SetFloat(handle("gTime"), float(time_));
    // Fog: exp-squared by density from a start distance, towards the fog colour.
    g->SetBool(handle("gFogEnable"), lighting_.fog ? TRUE : FALSE);
    g->SetFloat(handle("gFogDensity"), lighting_.fog ? lighting_.fogDensity : 0.0f);
    g->SetFloat(handle("gFogStartDist"), lighting_.fogStart);
    const float fog[4] = {lighting_.fogColour.x, lighting_.fogColour.y, lighting_.fogColour.z, lighting_.fogColour.w};
    g->SetFloatArray(handle("gFogColor"), fog, 4);
    // The forward lights are set per pass by triage().
    // The environment cube the Pal / TR env materials reflect (shared, sampled through EnvMapSampler / gGlobalEnvTexture).
    if (d3dx::D3DXHANDLE env = handle("gGlobalEnvTexture"))
        g->SetTexture(env, environment_ ? gpu::d3d9::texture(environment_) : nullptr);
    // effGlobalEffect::BeginGlobalEffect: the global effect's pass sets the baseline render states (CULLMODE CCW ...), begun without
    // saving state so they stay.
    UINT passes = 0;
    if (SUCCEEDED(g->Begin(&passes, d3dx::FX_DONOTSAVESTATE))) {
        if (passes > 0 && SUCCEEDED(g->BeginPass(0))) g->EndPass();
        g->End();
    }
}

// A light of a type into the global effect's slot (light -1 = a null light: black, gfxLightImplFactory's fill). The forward lights
// (gfxLightImplHemispheric / gfxLightImplDirectional): light 0 of Hemispheric = the sky's hemispheric light, of Directional = the
// combined directional light; Direction = the way the light travels (the forward vertex shaders take N . -Direction). No point lights
// yet.
void D3D9Renderer::setLight(int type, int slot, int light) {
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    d3dx::ID3DXEffect* g = effects ? effects->global() : nullptr;
    if (!g) return;
    // The light structs' member handles, looked up once per global effect and slot (by name for every pass of every piece before).
    struct Handles {
        d3dx::D3DXHANDLE hemi = nullptr, colorTop = nullptr, colorBottom = nullptr;
        d3dx::D3DXHANDLE dir = nullptr, color = nullptr, direction = nullptr, tanTheta = nullptr;
        d3dx::D3DXHANDLE point = nullptr;
    };
    static d3dx::ID3DXEffect* handlesOf = nullptr;
    static std::vector<Handles> handles;
    if (g != handlesOf) {
        handles.clear();
        handlesOf = g;
    }
    if (slot < 0) return;
    if (size_t(slot) >= handles.size()) {
        const size_t from = handles.size();
        handles.resize(size_t(slot) + 1);
        for (size_t k = from; k < handles.size(); ++k) {
            Handles& h = handles[k];
            h.hemi = g->GetParameterElement(g->GetParameterByName(nullptr, "gHemiLight"), UINT(k));
            if (h.hemi) {
                h.colorTop = g->GetParameterByName(h.hemi, "colorTop");
                h.colorBottom = g->GetParameterByName(h.hemi, "colorBottom");
            }
            h.dir = g->GetParameterElement(g->GetParameterByName(nullptr, "gDirLight"), UINT(k));
            if (h.dir) {
                h.color = g->GetParameterByName(h.dir, "Color");
                h.direction = g->GetParameterByName(h.dir, "Direction");
                h.tanTheta = g->GetParameterByName(h.dir, "fTanTheta");
            }
            h.point = g->GetParameterElement(g->GetParameterByName(nullptr, "gPointLight"), UINT(k));
        }
    }
    const Handles& hs = handles[size_t(slot)];
    if (type == 1) {
        d3dx::D3DXHANDLE hemi = hs.hemi;
        if (!hemi) return;
        const bool on = light == 0;
        const float top[4] = {on ? lighting_.hemiTop.x : 0, on ? lighting_.hemiTop.y : 0, on ? lighting_.hemiTop.z : 0, 1};
        const float bottom[4] = {on ? lighting_.hemiBottom.x : 0, on ? lighting_.hemiBottom.y : 0, on ? lighting_.hemiBottom.z : 0, 1};
        g->SetFloatArray(hs.colorTop, top, 4);
        g->SetFloatArray(hs.colorBottom, bottom, 4);
    } else if (type == 0) {
        d3dx::D3DXHANDLE dir = hs.dir;
        if (!dir) return;
        const bool on = light == 0;
        const float colour[4] = {on ? lighting_.forwardColour.x : 0, on ? lighting_.forwardColour.y : 0, on ? lighting_.forwardColour.z : 0, 1};
        const tr::Vec3 t = normalized(lighting_.forwardTowards);
        const float travel[3] = {-t.x, -t.y, -t.z};
        g->SetFloatArray(hs.color, colour, 4);
        g->SetFloatArray(hs.direction, travel, 3);
        g->SetFloat(hs.tanTheta, 0.0f);
    } else if (type == 2) {
        // gfxLightImplPoint::SetActive (2007 build, 0x007d4ec0): its ShaderLight (Position, Range, Color, Ambient, fMultiplier, Atten1,
        // Atten2, Radius - 64 bytes) into gPointLight[slot] whole. TRasa::LightImplPoint's legacy implementation (AllocateLegacyImpl /
        // SetLegacyRangeAndAttenuation, 0x0083f000 / 0x0083ed70): Color = the light's colour, Ambient black, fMultiplier = its
        // intensity, Range = its range, Atten1 = (1 - FalloffPercent) x range; Atten2 and Radius keep the constructor's 0 (0x007d58e0).
        // Here Color carries colour x intensity and fMultiplier 1 (the shaders take their product).
        d3dx::D3DXHANDLE point = hs.point;
        if (!point) return;
        float s[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        const int i = currentPiece_ && light >= 0 && light < currentPiece_->pointCount ? currentPiece_->points[light] : -1;
        if (i >= 0) {
            const Vec4f& p = lighting_.localPosition[i];
            const Vec4f& c = lighting_.localColour[i];
            s[0] = p.x; s[1] = p.y; s[2] = p.z; s[3] = p.w;     // Position, Range
            s[4] = c.x; s[5] = c.y; s[6] = c.z; s[7] = 1;       // Color
            s[12] = 1;                                          // fMultiplier
            s[13] = c.w;                                        // Atten1
        }
        g->SetValue(point, s, sizeof s);
    }
}

const char* D3D9Renderer::named(d3dx::ID3DXEffect* fx, const char* name) {
    if (!fx || !name) return nullptr;
    auto& e = handleCache_[HandleKey{fx, name, false}];
    if (e.first.empty() || std::strcmp(e.first.c_str(), name) != 0) e = {name, fx->GetParameterByName(nullptr, name)};
    return e.second;
}

const char* D3D9Renderer::semantic(d3dx::ID3DXEffect* fx, const char* name) {
    if (!fx || !name) return nullptr;
    auto& e = handleCache_[HandleKey{fx, name, true}];
    if (e.first.empty() || std::strcmp(e.first.c_str(), name) != 0) e = {name, fx->GetParameterBySemantic(nullptr, name)};
    return e.second;
}

uint32_t D3D9Renderer::triage(const gamefx::PassData& pass, LightsLeft& left) {
    uint32_t result = 1;                                   // ePassResultRender
    if (!(pass.flags & 1)) {                               // not ePassRequired: drawn only for lights it takes
        if (left.total == 0) return 0;
        result = 0;
        for (int k = 0; k < 3; ++k) {
            if (pass.lightSupport[k] == 2 && left.remaining[k] < pass.lightCount[k]) return 0;   // eLightSupportExact
            if (left.remaining[k] > 0 && pass.lightCount[k] > 0) result = 1;
        }
        if (!result) return 0;
    }
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    d3dx::ID3DXEffect* g = effects ? effects->global() : nullptr;
    static const char* const counts[3] = {"gNumDirLights", "gNumHemiLights", "gNumPointLights"};
    // Their handles looked up once per global effect (by name every pass of every piece was ~2 % of an XP frame).
    static d3dx::ID3DXEffect* countsOf = nullptr;
    static d3dx::D3DXHANDLE countHandles[3] = {};
    if (g && g != countsOf) {
        for (int k = 0; k < 3; ++k) countHandles[k] = g->GetParameterByName(nullptr, counts[k]);
        countsOf = g;
    }
    for (int k = 0; k < 3; ++k) {
        int32_t used = 0;
        if (left.total != 0) {
            int32_t n = left.remaining[k];
            if (pass.lightCount[k] < n) {
                n = pass.lightCount[k];
                if (pass.flags & 0x2000) result |= 2;        // ePassRepeatable: the rest in another round
            }
            for (; used < n; ++used) setLight(k, used, left.next[k] + used);
            if (!(pass.flags & 0x4000)) {                    // not ePassContinued: the lights are used up
                left.remaining[k] -= n;
                left.total -= n;
                left.next[k] += n;
            }
        }
        if (pass.lightSupport[k] == 1)                       // eLightSupportFill: null lights up to the count
            for (; used < pass.lightCount[k]; ++used) setLight(k, used, -1);
        if (g) g->SetInt(countHandles[k], used);
    }
    return result;
}

// ---- Terrain ----------------------------------------------------------------------------------------------------------------------

// A terrain block's alpha masks (alphamaskmgr / TerrainLoaderClient::BuildHeightFieldAndAlphaMasks, FUN_00743230): one texel per sample
// over the block's sample rectangle, the base mask 255 where terrain exists (Terrain_Normal's first pass discards below 0.5 - the holes),
// and one mask per texture layer present with the layer's relative opacity (tr::slotRelativeOpacity). Masks are A8R8G8B8 with the mask in alpha (the
// shaders read .w); A8 is not available on every DX9 card.
// The masks of a block are stacked in one texture (a region of textureHeight rows each: the base mask first, then one per layer), more
// only past the device's MaxTextureHeight: the XP VM spent ~190 ms on the first use of the ~140 small mask textures a terrain rebuild
// made (every 30 m of movement - a stutter every ~4 s when running, user report 2026-11-25), a cost per texture, not per byte (UNVERIFIED
// split). gAlphaMat picks the region (drawTerrainBlocks).
struct D3D9Renderer::TerrainMasks {
    uint32_t column0 = 0, row0 = 0, width = 0, height = 0;
    uint32_t textureWidth = 0, textureHeight = 0;   // a mask region's size: width / height rounded up to a power of two
    struct Region {
        IDirect3DTexture9* texture = nullptr;       // the stacked texture holding it (owned by atlases)
        uint32_t atlasHeight = 0;                   // that texture's height
        uint32_t offset = 0;                        // the region's first row in it
        // A layer's triangles in layerIndices (first index, triangle count); all = the block's own index buffer, every triangle.
        uint32_t firstIndex = 0, triangles = 0;
        bool all = true;
    };
    std::vector<IDirect3DTexture9*> atlases;
    IDirect3DIndexBuffer9* layerIndices = nullptr;  // every layer's triangle list, one after another (setTerrainTriangles' blocks)
    Region base;
    std::vector<std::pair<int, Region>> layers;     // texlayers.tab entry, its mask's region
    bool used = false;
    uint64_t usedEpoch = 0;                         // terrainMaskEpoch_ when a pass (main or sun shadow) last drew its block
    bool pinned = false;                            // prepared for a block not drawn yet (prepareTerrain)
    uint64_t pinnedEpoch = 0;                       // terrainMaskEpoch_ when prepareTerrain last asked for it
    ~TerrainMasks() {
        for (IDirect3DTexture9* a : atlases) release(a);
        release(layerIndices);
    }
};

void D3D9Renderer::releaseTerrainMasks() {
    std::lock_guard<std::mutex> lock(masksMutex_);
    terrainMasks_.clear();
}

void D3D9Renderer::setGameTerrain(const tr::Terrain* terrain, const std::vector<tr::TextureLayer>* layers) {
    waitIdle();   // a recording reads the terrain and its masks
    clearMaskJobs();   // the worker reads it too
    terrain_ = terrain;
    terrainLayers_ = layers;
    releaseTerrainMasks();
    terrainBlocks_.clear();
    in_.terrainBlocks.clear();
    madePieces_.clear();   // a new map: the old pieces are gone (their addresses may come back as new pieces)
    std::lock_guard<std::mutex> lock(piecesMadeMutex_);
    piecesMadeNow_.clear();
}

void D3D9Renderer::drawTerrain(const GpuMesh& mesh, const TerrainMaterial& material) {
    if (!mesh.vertices || !mesh.indices || mesh.lines) return;
    in_.terrainNormalGlowSpec = material.normalGlowSpec;
    if (shadowOnly_) {
        in_.terrainShadowBlocks.push_back(mesh);
        return;
    }
    in_.terrainBlocks.push_back(mesh);
    ++queued_;
}

namespace {
std::string terrainMaskKey(const GpuMesh& mesh) {   // the block's buffer and placement as raw bytes (formatting them took ~3 % of an XP frame)
    char key[sizeof(void*) + 4 * sizeof(float)];
    const void* vertices = static_cast<const void*>(mesh.vertices);
    const float values[4] = {mesh.centreX, mesh.centreZ, mesh.radius, mesh.centreY};
    std::memcpy(key, &vertices, sizeof vertices);
    std::memcpy(key + sizeof vertices, values, sizeof values);
    return std::string(key, sizeof key);
}
}  // namespace

// Renderer::prepareTerrain: a block about to be drawn gets its masks ahead - computed on the mask worker, then uploaded here a few blocks a
// frame, each stacked texture uploaded at once (PreLoad) rather than at its first draw - and keeps them while it is asked for (pinned).
bool D3D9Renderer::prepareTerrain(const GpuMesh& mesh) {
    if (!terrain_ || !terrainLayers_ || !mesh.vertices) return true;
    {
        std::lock_guard<std::mutex> lock(masksMutex_);
        if (auto it = terrainMasks_.find(terrainMaskKey(mesh)); it != terrainMasks_.end()) {
            it->second->pinned = true;
            it->second->pinnedEpoch = terrainMaskEpoch_;
            return true;
        }
    }
    // The masks' CPU half on the worker (nearest first, as asked); a finished one is uploaded here, a few a frame.
    {
        const std::string key = terrainMaskKey(mesh);
        std::lock_guard<std::mutex> lock(masksMutex_);
        auto j = maskJobs_.find(key);
        if (j == maskJobs_.end()) {
            auto job = std::make_shared<MaskJob>();
            job->mesh = mesh;
            if (auto tt = terrainTriangles_.find(mesh.vertices); tt != terrainTriangles_.end()) job->triangles = tt->second;
            maskJobs_[key] = job;
            maskQueue_.push_back(job);
            if (!maskWorker_) maskWorker_ = std::make_unique<std::thread>([this] { maskWorkerLoop(); });
            maskWake_.notify_one();
            return false;
        }
        if (!j->second->done) return false;
    }
    if (terrainPrepareBudget_ <= 0) return false;
    --terrainPrepareBudget_;
    TerrainMasks* m = masksOf(mesh, true);
    for (IDirect3DTexture9* atlas : m->atlases) atlas->PreLoad();
    // The block's own buffers too: their first draw cost the XP VM ~40 ms on the frame the new blocks took over.
    if (IDirect3DVertexBuffer9* vb = gpu::d3d9::vertexBuffer(mesh.vertices)) vb->PreLoad();
    if (IDirect3DIndexBuffer9* ib = gpu::d3d9::indexBuffer(mesh.indices)) ib->PreLoad();
    return true;
}

// Thread-safe (prepareTerrain on the main thread, the terrain pass on the recording thread): looked up under masksMutex_, built outside
// it, put in under it again (a block built by both meanwhile keeps the first). pin: prepared ahead of its draw (pinned as it goes in).
// Thread-safe (prepareTerrain on the main thread, the terrain pass on the recording thread): looked up under masksMutex_, built outside
// it, put in under it again (a block built by both meanwhile keeps the first). pin: prepared ahead of its draw (pinned as it goes in).
D3D9Renderer::TerrainMasks* D3D9Renderer::masksOf(const GpuMesh& mesh, bool pin) {
    const std::string key = terrainMaskKey(mesh);
    TerrainTriangles triangles;
    std::shared_ptr<MaskJob> job;
    {
        std::lock_guard<std::mutex> lock(masksMutex_);
        auto it = terrainMasks_.find(key);
        if (it != terrainMasks_.end()) {
            if (pin) it->second->pinned = true, it->second->pinnedEpoch = terrainMaskEpoch_;
            return it->second.get();
        }
        if (auto j = maskJobs_.find(key); j != maskJobs_.end() && j->second->done) job = j->second;
        if (!job)
            if (auto tt = terrainTriangles_.find(mesh.vertices); tt != terrainTriangles_.end()) triangles = tt->second;
    }
    MaskBuild built = job ? std::move(job->build) : computeMasks(mesh, *terrain_, terrainLayers_, triangles);
    std::unique_ptr<TerrainMasks> masks = uploadMasks(built);
    masks->pinned = pin;
    std::lock_guard<std::mutex> lock(masksMutex_);
    if (job) maskJobs_.erase(key);
    std::unique_ptr<TerrainMasks>& slot = terrainMasks_[key];
    if (pin) masks->pinnedEpoch = terrainMaskEpoch_;
    if (!slot) slot = std::move(masks);
    else if (pin) slot->pinned = true, slot->pinnedEpoch = terrainMaskEpoch_;
    return slot.get();
}

// The mask worker: computes queued blocks' masks (computeMasks) in the order prepareTerrain asked for them (nearest first).
void D3D9Renderer::maskWorkerLoop() {
    for (;;) {
        std::shared_ptr<MaskJob> job;
        const tr::Terrain* terrain = nullptr;
        const std::vector<tr::TextureLayer>* layers = nullptr;
        {
            std::unique_lock<std::mutex> lock(masksMutex_);
            maskWake_.wait(lock, [&] { return maskStop_ || !maskQueue_.empty(); });
            if (maskStop_) return;
            job = std::move(maskQueue_.front());
            maskQueue_.pop_front();
            terrain = terrain_;
            layers = terrainLayers_;
            ++maskBusy_;
        }
        if (terrain) job->build = computeMasks(job->mesh, *terrain, layers, job->triangles);
        job->triangles = TerrainTriangles();
        {
            std::lock_guard<std::mutex> lock(masksMutex_);
            job->done = true;
            --maskBusy_;
        }
        maskIdle_.notify_all();
    }
}

// Drops every queued or finished job and waits for the one in hand (a new terrain, the renderer's end).
void D3D9Renderer::clearMaskJobs() {
    std::unique_lock<std::mutex> lock(masksMutex_);
    maskQueue_.clear();
    maskIdle_.wait(lock, [&] { return maskBusy_ == 0; });
    maskJobs_.clear();
}

// The CPU half of a block's masks (thread-safe: reads the terrain only): the sample rectangle, every mask's bytes and each layer's
// triangle list. uploadMasks makes the textures and the index buffer from it. Split (2026-12-21) so that the CPU part runs on the
// renderer's worker thread: built on the main thread three blocks a frame, every terrain rebuild (each 30 m walked) gave the XP build
// about a second of uneven frames.
D3D9Renderer::MaskBuild D3D9Renderer::computeMasks(const GpuMesh& mesh, const tr::Terrain& t, const std::vector<tr::TextureLayer>* layers,
                                                   const TerrainTriangles& triangles) {
    MaskBuild out;
    MaskBuild& m = out;
    const float spacing = t.header.spacing > 0 ? t.header.spacing : 1.0f;
    // The block's sample rectangle from its bounding sphere (generous: the masks only have to cover it).
    auto clampIndex = [](float v, uint32_t count) { return uint32_t(std::clamp(v, 0.0f, float(count ? count - 1 : 0))); };
    m.column0 = clampIndex(std::floor((mesh.centreX - mesh.radius - t.worldX(0)) / spacing) - 1, t.columns);
    m.row0 = clampIndex(std::floor((mesh.centreZ - mesh.radius - t.worldZ(0)) / spacing) - 1, t.rows);
    const uint32_t column1 = clampIndex(std::ceil((mesh.centreX + mesh.radius - t.worldX(0)) / spacing) + 1, t.columns);
    const uint32_t row1 = clampIndex(std::ceil((mesh.centreZ + mesh.radius - t.worldZ(0)) / spacing) + 1, t.rows);
    m.width = column1 - m.column0 + 1;
    m.height = row1 - m.row0 + 1;
    // Power-of-two mask textures (2026-11-20): VMware's XP driver (SVGA II, vmx_fb 12.1.8.0) supports other sizes only conditionally
    // (D3DPTEXTURECAPS_POW2 + NONPOW2CONDITIONAL, XPShare d3d9caps_out.txt), and its terrain showed a diagonal line of holes - the base
    // mask's texkill - as rows read at a stride other than the one written would (UNVERIFIED that this is the cause). The samples fill
    // the top-left width x height texels, the rest is 0 (outside the block: the rectangle has a sample's margin round its sphere).
    auto powerOfTwo = [](uint32_t v) {
        uint32_t p = 1;
        while (p < v) p <<= 1;
        return p;
    };
    m.textureWidth = powerOfTwo(m.width);
    m.textureHeight = powerOfTwo(m.height);
    const size_t texels = size_t(m.width) * m.height;
    const size_t layerCount = layers ? layers->size() : 0;
    std::vector<uint8_t> base(texels, 0);
    std::map<int, std::vector<uint8_t>> relativeOpacity;
    // Which layers the block draws (TerrainLoaderClient, FUN_00743230 / FUN_00743750): those with relative opacity on the block's OWN samples -
    // not the wider square the mask texture spans (from the bounding sphere, about twice the block's area), which drew every layer of
    // the neighbouring blocks too (tabula_rasa.23.trace at Alia Das' pond: the game's blocks take 2 - 11 draws, OpenRasa's took 12
    // on average) - and layers with the same texture, normal map, extra map and scale share one mask, so one pass.
    std::set<int> present;
    const float blockX0 = mesh.halfX > 0 ? mesh.centreX - mesh.halfX - 0.01f * spacing : -1e30f;
    const float blockX1 = mesh.halfX > 0 ? mesh.centreX + mesh.halfX + 0.01f * spacing : 1e30f;
    const float blockZ0 = mesh.halfZ > 0 ? mesh.centreZ - mesh.halfZ - 0.01f * spacing : -1e30f;
    const float blockZ1 = mesh.halfZ > 0 ? mesh.centreZ + mesh.halfZ + 0.01f * spacing : 1e30f;
    std::vector<int> sharedMask(layerCount, -1);   // a layer's mask: the first layer of the same texture, normal / extra map and scale
    for (size_t i = 0; i < layerCount; ++i) {
        const tr::TextureLayer& li = (*layers)[i];
        sharedMask[i] = int(i);
        for (size_t j = 0; j < i; ++j) {
            const tr::TextureLayer& lj = (*layers)[j];
            if (lj.textureName == li.textureName && lj.normalMap == li.normalMap && lj.extraMap == li.extraMap && lj.scale == li.scale) {
                sharedMask[i] = int(j);
                break;
            }
        }
    }
    const uint32_t boundedRows = t.boundedRows(), boundedColumns = t.boundedColumns();
    for (uint32_t z = 0; z < m.height; ++z)
        for (uint32_t x = 0; x < m.width; ++x) {
            const uint32_t row = m.row0 + z, column = m.column0 + x;
            const tr::TerrainSample& s = t.sampleAt(row, column);
            const size_t k = size_t(z) * m.width + x;
            const bool exists = row < boundedRows && column < boundedColumns && t.hasData(row, column) && tr::terrainFlag(s.word, 0);
            base[k] = exists ? 255 : 0;
            const float wx = t.worldX(column), wz = t.worldZ(row);
            const bool inBlock = wx >= blockX0 && wx <= blockX1 && wz >= blockZ0 && wz <= blockZ1;
            for (int slot = 0; slot < 4; ++slot) {
                int entry = tr::textureLayerOf(tr::sampleLayer(s, slot));
                if (entry < 0 || size_t(entry) >= layerCount) continue;
                const uint8_t c = tr::slotRelativeOpacity(s, slot);
                if (!c) continue;
                entry = sharedMask[size_t(entry)];
                if (inBlock) present.insert(entry);
                std::vector<uint8_t>& mask = relativeOpacity[entry];
                if (mask.empty()) mask.assign(texels, 0);
                mask[k] = uint8_t(std::min(255, int(mask[k]) + int(c)));   // saturating, as the client's mask build
            }
        }
    // The regions: the base mask, then the layers present (in relative opacity order) - stacked into textures by uploadMasks.
    out.regions.push_back({-1, std::move(base)});
    for (auto& cv : relativeOpacity)
        if (present.count(cv.first)) out.regions.push_back({cv.first, std::move(cv.second)});
    const std::vector<float>& xz = triangles.xz;
    const std::vector<uint32_t>& blockIndices = triangles.indices;
    if (!blockIndices.empty() && out.regions.size() > 1) {
        const size_t triangleCount = blockIndices.size() / 3;
        // The triangles' sample rectangles, clamped to the mask's.
        struct Rect {
            uint32_t c0, r0, c1, r1;
        };
        std::vector<Rect> rects(triangleCount);
        const float originX = t.worldX(m.column0), originZ = t.worldZ(m.row0);
        for (size_t k = 0; k < triangleCount; ++k) {
            float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
            for (int c = 0; c < 3; ++c) {
                const uint32_t i = blockIndices[k * 3 + size_t(c)];
                if (size_t(i) * 2 + 1 >= xz.size()) continue;
                const float u = (xz[size_t(i) * 2] - originX) / spacing, v = (xz[size_t(i) * 2 + 1] - originZ) / spacing;
                u0 = std::min(u0, u), u1 = std::max(u1, u), v0 = std::min(v0, v), v1 = std::max(v1, v);
            }
            auto cell = [](float f, uint32_t count) { return uint32_t(std::clamp(f, 0.0f, float(count - 1))); };
            rects[k] = {cell(std::floor(u0), m.width), cell(std::floor(v0), m.height), cell(std::floor(u1) + 1.0f, m.width),
                        cell(std::floor(v1) + 1.0f, m.height)};
        }
        std::vector<uint32_t>& lists = out.lists;
        std::vector<uint32_t> table((size_t(m.width) + 1) * (size_t(m.height) + 1));
        const size_t stride = size_t(m.width) + 1;
        for (size_t region = 1; region < out.regions.size(); ++region) {
            const std::vector<uint8_t>& mask = out.regions[region].second;
            // table[(r + 1) * stride + c + 1] = the nonzero texels in rows 0 .. r, columns 0 .. c.
            for (uint32_t r = 0; r < m.height; ++r) {
                uint32_t row = 0;
                for (uint32_t c = 0; c < m.width; ++c) {
                    row += mask[size_t(r) * m.width + c] ? 1u : 0u;
                    table[(size_t(r) + 1) * stride + c + 1] = table[size_t(r) * stride + c + 1] + row;
                }
            }
            const uint32_t firstIndex = uint32_t(lists.size());
            for (size_t k = 0; k < triangleCount; ++k) {
                const Rect& q = rects[k];
                const uint32_t any = table[(size_t(q.r1) + 1) * stride + q.c1 + 1] - table[size_t(q.r0) * stride + q.c1 + 1] -
                                     table[(size_t(q.r1) + 1) * stride + q.c0] + table[size_t(q.r0) * stride + q.c0];
                if (any)
                    for (int c = 0; c < 3; ++c) lists.push_back(blockIndices[k * 3 + size_t(c)]);
            }
            out.ranges.push_back({firstIndex, uint32_t((lists.size() - firstIndex) / 3)});
        }
        out.listsMade = true;
    }
    return out;
}

// The device half: the mask regions stacked in textures of at most MaxTextureHeight rows (A8, else A8L8 / A4R4G4B4 / A8R8G8B8) and the
// layers' triangle lists in one index buffer. Main or recording thread.
std::unique_ptr<D3D9Renderer::TerrainMasks> D3D9Renderer::uploadMasks(MaskBuild& b) {
    auto masks = std::make_unique<TerrainMasks>();
    TerrainMasks& m = *masks;
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    m.column0 = b.column0, m.row0 = b.row0, m.width = b.width, m.height = b.height;
    m.textureWidth = b.textureWidth, m.textureHeight = b.textureHeight;
    std::vector<std::pair<int, const std::vector<uint8_t>*>> regions;
    for (const auto& r : b.regions) regions.push_back({r.first, &r.second});
    static uint32_t maxHeight = 0;
    if (!maxHeight && d) {
        D3DCAPS9 caps = {};
        maxHeight = SUCCEEDED(d->GetDeviceCaps(&caps)) && caps.MaxTextureHeight > 0 ? uint32_t(caps.MaxTextureHeight) : 2048u;
    }
    const size_t perAtlas = std::max<size_t>(1, (maxHeight ? maxHeight : 2048u) / m.textureHeight);
    for (size_t first = 0; first < regions.size() && d; first += perAtlas) {
        const size_t count = std::min(perAtlas, regions.size() - first);
        uint32_t atlasHeight = 1;
        while (atlasHeight < uint32_t(count) * m.textureHeight) atlasHeight <<= 1;
        IDirect3DTexture9* texture = nullptr;
        static const D3DFORMAT formats[] = {D3DFMT_A8, D3DFMT_A8L8, D3DFMT_A4R4G4B4, D3DFMT_A8R8G8B8};
        static int chosen = -1;
        for (int f = chosen < 0 ? 0 : chosen; f < 4 && !texture; ++f)
            if (SUCCEEDED(d->CreateTexture(m.textureWidth, atlasHeight, 1, 0, formats[f], D3DPOOL_MANAGED, &texture, nullptr))) chosen = f;
            else texture = nullptr;
        if (!texture) break;
        m.atlases.push_back(texture);
        D3DLOCKED_RECT locked;
        if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, 0))) {
            const int bytesPerTexel = formats[chosen] == D3DFMT_A8 ? 1 : formats[chosen] == D3DFMT_A8R8G8B8 ? 4 : 2;
            for (uint32_t z = 0; z < atlasHeight; ++z) {
                uint8_t* row = static_cast<uint8_t*>(locked.pBits) + size_t(z) * size_t(locked.Pitch);
                std::memset(row, 0, size_t(m.textureWidth) * size_t(bytesPerTexel));   // alpha 0 outside the samples
                const size_t r = z / m.textureHeight, local = z % m.textureHeight;
                if (r >= count || local >= m.height) continue;
                const uint8_t* from = regions[first + r].second->data() + local * m.width;
                switch (formats[chosen]) {
                case D3DFMT_A8: std::memcpy(row, from, m.width); break;
                case D3DFMT_A8L8:
                    for (uint32_t x = 0; x < m.width; ++x) reinterpret_cast<uint16_t*>(row)[x] = uint16_t((from[x] << 8) | 0xFF);
                    break;
                case D3DFMT_A4R4G4B4:
                    for (uint32_t x = 0; x < m.width; ++x) reinterpret_cast<uint16_t*>(row)[x] = uint16_t(((from[x] >> 4) << 12) | 0x0FFF);
                    break;
                default:
                    for (uint32_t x = 0; x < m.width; ++x) reinterpret_cast<uint32_t*>(row)[x] = (uint32_t(from[x]) << 24) | 0x00FFFFFFu;
                    break;
                }
            }
            texture->UnlockRect(0);
        }
        for (size_t r = 0; r < count; ++r) {
            const TerrainMasks::Region region{texture, atlasHeight, uint32_t(r) * m.textureHeight};
            if (regions[first + r].first < 0) m.base = region;
            else m.layers.push_back({regions[first + r].first, region});
        }
    }
    // Each layer's triangles: those whose ground has the layer (TerrainGeoPieceClient's per-layer draws take only the nodes using the
    // layer - the forest spot's frame: ~5 layer triangles per terrain triangle in retail, 8.4 when every layer drew the whole block, which
    // shaded the block's whole screen area once per layer). The masks are single-level and filtered bilinearly with texel centres on the
    // samples, so a pixel's weight comes from the samples floor(u) .. floor(u) + 1 round it: a triangle whose sample rectangle (floor of
    // its least u .. floor of its greatest + 1, and likewise in v) holds no weight adds nothing, and is left out. Summed-area tables answer
    // that per triangle.
    if (d && b.listsMade && !m.layers.empty() && b.ranges.size() == m.layers.size()) {
        for (size_t k = 0; k < m.layers.size(); ++k) {
            m.layers[k].second.firstIndex = b.ranges[k].first;
            m.layers[k].second.triangles = b.ranges[k].second;
            m.layers[k].second.all = false;
        }
        const std::vector<uint32_t>& lists = b.lists;
        IDirect3DIndexBuffer9* ib = nullptr;
        void* data = nullptr;
        if (!lists.empty() && SUCCEEDED(d->CreateIndexBuffer(UINT(lists.size() * sizeof(uint32_t)), D3DUSAGE_WRITEONLY, D3DFMT_INDEX32,
                                                             D3DPOOL_MANAGED, &ib, nullptr)) &&
            SUCCEEDED(ib->Lock(0, 0, &data, 0))) {
            std::memcpy(data, lists.data(), lists.size() * sizeof(uint32_t));
            ib->Unlock();
            m.layerIndices = ib;
        } else {
            release(ib);
            for (auto& layer : m.layers) layer.second.all = true;   // drawn whole, as before
        }
    }
    return masks;
}

void D3D9Renderer::drawTerrainBlocks(int passes) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    if (!d || !effects || !terrain_ || !terrainLayers_ || terrainBlocks_.empty()) return;
    gamefx::Effect* effect = effects->effect("TRTerrainClient.fx");
    // Terrain_Normal, or in a deferred frame Terrain_Deferred - or with /dl_hqt Terrain_Deferred_NormalGlowSpec (TerrainVisualizerClient::
    // Submit 0x0072a7b0: technique mode 1 on a deferred view with render settings bit 16).
    const bool high = terrainDeferred_ && terrainNormalGlowSpec_;
    // TerrainPhase::RenderOverdraw (2007 build 0x00611840): in render mode 2 / 3 the terrain effect's technique of that mode, pass 0
    // only, on every block.
    const int debugMode = !terrainShadow_ && !terrainDeferred_ && (pieceRenderMode_ == 2 || pieceRenderMode_ == 3) ? pieceRenderMode_ : 0;
    const gamefx::Technique* technique =
        effect ? effect->find(terrainShadow_ ? 1 : terrainDeferred_ ? 5 : debugMode, 0, high ? 1 : 0) : nullptr;
    if (!technique || technique->passes < (terrainShadow_ || debugMode ? 1u : 2u)) return;
    d3dx::ID3DXEffect* fx = effect->fx;
    // The terrain's light: the sky's hemispheric and the combined directional light in slot 0 (TerrainPhase::RenderNormal's light
    // setup is not traced - UNVERIFIED).
    setLight(0, 0, 0);
    setLight(1, 0, 0);
    if (d3dx::ID3DXEffect* g = effects->global()) {
        g->SetInt(g->GetParameterByName(nullptr, "gNumDirLights"), 1);
        g->SetInt(g->GetParameterByName(nullptr, "gNumHemiLights"), 1);
        g->SetInt(g->GetParameterByName(nullptr, "gNumPointLights"), 0);
    }
    if (!terrainDeclaration_) {
        const D3DVERTEXELEMENT9 elements[] = {{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                              {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
                                              {0xFF, 0, D3DDECLTYPE_UNUSED, 0, 0, 0}};
        if (FAILED(d->CreateVertexDeclaration(elements, &terrainDeclaration_))) return;
    }
    const d3dx::D3DXHANDLE alphaTex = named(fx, "gAlphaTex");
    const d3dx::D3DXHANDLE layerTex = named(fx, "gLayTex");
    const d3dx::D3DXHANDLE alphaMat = named(fx, "gAlphaMat");
    const d3dx::D3DXHANDLE layerMat = named(fx, "gLayMat");
    const d3dx::D3DXHANDLE normalTex = named(fx, "gNormalTex");
    const d3dx::D3DXHANDLE glowTex = named(fx, "gGlowTex");
    const tr::Terrain& t = *terrain_;
    const float spacing = t.header.spacing > 0 ? t.header.spacing : 1.0f;
    if (!terrainShadow_ && (passes & 1)) {
        std::lock_guard<std::mutex> lock(masksMutex_);
        for (auto& m : terrainMasks_) m.second->used = false;
        ++terrainMaskEpoch_;
    }
    // Inside PhaseOpaque's state-only pass: its STENCILENABLE is what makes Terrain_Normal's stencil states work (SetZBufferAndFog
    // writes 1, ALWAYS / REPLACE; EachTextureLayer tests EQUAL) - the passes set no STENCILENABLE themselves, and without it the
    // terrain left the stencil at 255 and the Sky phase drew over it.
    gamefx::Effect* phase = effects->effect("PhaseOpaque.fx");
    UINT phasePasses = 0;
    const bool phaseBegun = phase && SUCCEEDED(phase->fx->Begin(&phasePasses, 0)) && (phasePasses == 0 || SUCCEEDED(phase->fx->BeginPass(0)));
    struct PhaseEnd {
        gamefx::Effect* phase;
        bool begun;
        UINT passes;
        ~PhaseEnd() {
            if (!begun) return;
            if (passes > 0) phase->fx->EndPass();
            phase->fx->End();
        }
    } phaseEnd{phase, phaseBegun, phasePasses};
    fx->SetTechnique(technique->handle);
    // Overdraw / complexity: those techniques' vertex shader is the shared vsStaticNoLight (world x view-projection), not the terrain's
    // own (world-space vertices, no world matrix) - so the terrain's world matrix is the identity. It was the last drawn piece's (the
    // matrices are shared effect-pool parameters): the terrain was drawn somewhere else and /dl_overdraw counted no layer for it (bare
    // ground 6 layers against Vulkan's and retail's 7, 2026-11-24).
    if (debugMode) {
        const D3DMATRIX identity = d3dMatrix(identityMatrix());
        const D3DMATRIX view = d3dMatrix(view_);
        if (d3dx::D3DXHANDLE h = semantic(fx, "World")) fx->SetMatrix(h, &identity);
        if (d3dx::D3DXHANDLE h = semantic(fx, "InvWorld")) fx->SetMatrix(h, &identity);
        if (d3dx::D3DXHANDLE h = semantic(fx, "WorldView")) fx->SetMatrix(h, &view);
    }
    std::vector<const GpuMesh*> blocks;
    for (const GpuMesh& block : terrainBlocks_) blocks.push_back(&block);
    if (terrainShadow_)
        for (const GpuMesh& block : terrainShadowBlocks_) blocks.push_back(&block);
    // The blocks to draw, each with its masks, buffers and gAlphaMat.
    struct Drawn {
        const GpuMesh* block;
        TerrainMasks* masks;
        IDirect3DVertexBuffer9* vb;
        IDirect3DIndexBuffer9* ib;
        UINT vertexCount;
    };
    std::vector<Drawn> drawn;
    drawn.reserve(blocks.size());
    for (const GpuMesh* blockPointer : blocks) {
        const GpuMesh& block = *blockPointer;
        if (terrainShadow_ && sunShadowCull_ && !sunShadowCull_(block)) continue;
        TerrainMasks* m = masksOf(block);
        m->used = true;
        m->usedEpoch = terrainMaskEpoch_;
        IDirect3DVertexBuffer9* vb = gpu::d3d9::vertexBuffer(block.vertices);
        IDirect3DIndexBuffer9* ib = gpu::d3d9::indexBuffer(block.indices);
        if (!vb || !ib || !m->base.texture) continue;
        D3DVERTEXBUFFER_DESC vd;
        vb->GetDesc(&vd);
        drawn.push_back({&block, m, vb, ib, vd.Size / UINT(sizeof(MeshVertex))});
    }
    // gAlphaMat: world position -> a mask region's coordinates in its stacked texture, texel centres on the samples (row-vector matrix:
    // u from x, v from z).
    // What the effect holds already is not set again: D3DX marks every SetTexture / SetMatrix dirty and CommitChanges sends it (with the
    // sampler's states for a texture) - a block's masks share one stacked texture, and layers of the same scale one gLayMat.
    IDirect3DBaseTexture9* heldAlpha = nullptr;
    IDirect3DBaseTexture9* heldLayer = nullptr;
    float heldScale = -1.0f;
    auto setRegion = [&](const TerrainMasks& m, const TerrainMasks::Region& region) {
        D3DMATRIX am = {};
        am.m[0][0] = 1.0f / (spacing * float(m.textureWidth));
        am.m[2][1] = 1.0f / (spacing * float(region.atlasHeight));
        am.m[3][0] = (-t.worldX(0) / spacing - float(m.column0) + 0.5f) / float(m.textureWidth);
        am.m[3][1] = (-t.worldZ(0) / spacing - float(m.row0) + 0.5f + float(region.offset)) / float(region.atlasHeight);
        am.m[3][3] = 1.0f;
        fx->SetMatrix(alphaMat, &am);
        if (heldAlpha != region.texture) fx->SetTexture(alphaTex, region.texture), heldAlpha = region.texture;
    };
    // A block's layers are drawn one after another: its buffers bound once (retail: 104 stream sets for 644 terrain draws).
    IDirect3DVertexBuffer9* boundVb = nullptr;
    IDirect3DIndexBuffer9* boundIb = nullptr;
    d->SetVertexDeclaration(terrainDeclaration_);
    // A layer's own triangle list (masksOf): from the block's layerIndices, else the whole block.
    auto drawLayer = [&](const Drawn& b, const TerrainMasks::Region& region) {
        if (region.all || !b.masks->layerIndices) return false;
        if (region.triangles == 0) return true;
        if (boundVb != b.vb) d->SetStreamSource(0, b.vb, 0, UINT(sizeof(MeshVertex))), boundVb = b.vb;
        if (boundIb != b.masks->layerIndices) d->SetIndices(b.masks->layerIndices), boundIb = b.masks->layerIndices;
        countDraw(region.triangles * 3);
        ++drawStats.terrainDraws;
        drawStats.terrainTriangles += region.triangles;
        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, b.vertexCount, region.firstIndex, region.triangles);
        return true;
    };
    auto drawBlock = [&](const Drawn& b) {
        if (boundVb != b.vb) d->SetStreamSource(0, b.vb, 0, UINT(sizeof(MeshVertex))), boundVb = b.vb;
        if (boundIb != b.ib) d->SetIndices(b.ib), boundIb = b.ib;
        countDraw(b.block->indexCount);
        ++drawStats.terrainDraws;
        drawStats.terrainTriangles += b.block->indexCount / 3;
        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, b.vertexCount, 0, b.block->indexCount / 3);
    };
    // TerrainPhase::RenderDeferred / RenderShadowMap (2007 build 0x00611ce0 / 0x00611f40): the effect begun ONCE, pass-major - pass 0
    // over every block, then the layer pass over every block (each block's gAlphaMat and masks committed inside the pass). Begun per
    // block, as before, the layer passes toggled render targets 1 - 3 off and on for every block: 110 SetRenderTarget calls a frame
    // against retail's 21 at the Alia Das camp, and a state-block save per Begin (XP VM, 2026-11-24).
    UINT effectPasses = 0;
    if (drawn.empty() || FAILED(fx->Begin(&effectPasses, d3dx::FX_DONOTSAVESHADERSTATE))) return;
    // Pass 0 (SetZBufferAndFog): depth, black, the holes cut by the base mask.
    if ((passes & 1) && SUCCEEDED(fx->BeginPass(0))) {
        // /dl_overdraw(expert): the terrain marks no stencil, so the Sky phase counts over bare ground but not over models - as
        // VulkanRenderer::recordDebug (retail's bare ground 7 layers; which state leaves it unwritten in the game is NOT traced).
        if (debugMode == 2) d->SetRenderState(D3DRS_STENCILENABLE, FALSE);
        // OpenRasa fix (QoL; retail does the same as before): in the deferred frame the terrain comes after the models, and with the
        // pass's LESSEQUAL it took the pixels where it lies level with a model's floor - at low Terrain Quality + View Distance the
        // coarse ground cut squares out of floors laid on it (the Alia Das weapons tent's apron; seen in retail on a GT 540M too).
        // The fallback frame draws the terrain first and the model wins those pixels; LESS gives the deferred frame the same result.
        if (terrainDeferred_ && !terrainShadow_ && !debugMode) d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESS);
        for (const Drawn& b : drawn) {
            setRegion(*b.masks, b.masks->base);
            fx->CommitChanges();
            drawBlock(b);
        }
        fx->EndPass();
    }
    // Pass 1 (EachTextureLayer), once per layer present: layer texture x its mask x the vertex light, added.
    // TerrainPhase::RenderDeferred: the layer passes write the diffuse target alone (render targets 1 - 3 off, back after).
    // Terrain_Deferred_NormalGlowSpec's layer passes write all four targets (psTerrainDeferredHigh, ONE / ONE).
    const bool layerPass = (passes & 2) && effectPasses > 1 && !terrainShadow_ && !debugMode;
    if (layerPass && terrainDeferred_ && !high)
        for (DWORD k = 1; k < 4; ++k) d->SetRenderTarget(k, nullptr);
    if (layerPass && SUCCEEDED(fx->BeginPass(1))) {
        // TerrainGeoPieceClient::Draw (0x00844a20): in a deferred frame the layer passes write the diffuse target's rgb only - its
        // alpha is the glow's red, which the layers' added alpha would light up.
        if (terrainDeferred_ && !high) d->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
        // Each layer's texture looked up once for the pass, not once per block and layer.
        std::vector<std::pair<bool, IDirect3DBaseTexture9*>> layerTextures(terrainLayers_->size());
        for (const Drawn& b : drawn) {
            const TerrainMasks* m = b.masks;
            for (const auto& layer : m->layers) {
                const tr::TextureLayer& tl = (*terrainLayers_)[size_t(layer.first)];
                auto& cached = layerTextures[size_t(layer.first)];
                if (!cached.first) {
                    std::string file = tl.textureName;
                    const size_t slash = file.find_last_of("/\\");
                    if (slash != std::string::npos) file = file.substr(slash + 1);
                    cached = {true, textureNamed(file, d3dx::D3DXPT_TEXTURE2D)};
                }
                IDirect3DBaseTexture9* texture = cached.second;
                if (!texture || !layer.second.texture) continue;
                // gLayMat = D3DXMatrixScaling(1 / scale, 1 / scale, -1 / scale) (z mirrored; TerrainGeoPieceClient).
                const float k = tl.scale > 0 ? 1.0f / tl.scale : 1.0f;
                if (k != heldScale) {
                    D3DMATRIX lm = {};
                    lm.m[0][0] = k;
                    lm.m[1][1] = k;
                    lm.m[2][2] = -k;
                    lm.m[3][3] = 1.0f;
                    fx->SetMatrix(layerMat, &lm);
                    heldScale = k;
                }
                setRegion(*m, layer.second);
                if (heldLayer != texture) fx->SetTexture(layerTex, texture), heldLayer = texture;
                if (high) {
                    // The layer's normal map (alpha = spec power) and extra map (rgb glow, alpha = spec intensity); missing ones are
                    // normal_standin_terrain.dds / default_black.dds (TerrainLoaderClient FUN_007423f0).
                    auto mapOf = [&](const std::string& path, const char* standin) {
                        std::string f = path;
                        const size_t s = f.find_last_of("/\\");
                        if (s != std::string::npos) f = f.substr(s + 1);
                        IDirect3DBaseTexture9* tex = f.empty() ? nullptr : textureNamed(f, d3dx::D3DXPT_TEXTURE2D);
                        return tex ? tex : textureNamed(standin, d3dx::D3DXPT_TEXTURE2D);
                    };
                    fx->SetTexture(normalTex, mapOf(tl.normalMap, "normal_standin_terrain.dds"));
                    fx->SetTexture(glowTex, mapOf(tl.extraMap, "default_black.dds"));
                }
                fx->CommitChanges();
                if (!drawLayer(b, layer.second)) drawBlock(b);
            }
        }
        fx->EndPass();
        if (terrainDeferred_) d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    }
    if (layerPass && terrainDeferred_ && !high)
        for (DWORD k = 1; k < 4; ++k) {
            IDirect3DSurface9* surface = nullptr;
            if (gbuffer_[k] && SUCCEEDED(gbuffer_[k]->GetSurfaceLevel(0, &surface))) d->SetRenderTarget(k, surface);
            release(surface);
        }
    fx->End();
    // Masks of blocks no longer drawn are let go - by the frame's main terrain pass only: the sun shadow pass draws just the blocks
    // reaching its map, and letting the others' masks go there rebuilt and re-uploaded them every frame (80 ms a frame on the XP VM).
    // A block the sun pass drew last frame is kept too: the blocks only in the sun's map (out of view) were let go here every frame
    // and the sun pass rebuilt their masks - 34 ms a frame on an RTX 2070 Super at the Alia Das forest spot with the sun up.
    if (!terrainShadow_ && (passes & 2)) {
        std::lock_guard<std::mutex> lock(masksMutex_);
        for (auto it = terrainMasks_.begin(); it != terrainMasks_.end();) {
            // pinnedEpoch: prepareTerrain runs on the main thread while this thread records the frame before, so its pin can land
            // just before this pass clears it - by a single flag every other frame lost the drawn mesh's out-of-view masks, rebuilt as
            // they turned back into view (a fast turn: 5,000 rebuilds in 20 turns on the XP build).
            if (!it->second->used && it->second->usedEpoch + 1 < terrainMaskEpoch_ && !it->second->pinned &&
                it->second->pinnedEpoch + 2 < terrainMaskEpoch_) {
                it = terrainMasks_.erase(it);
                continue;
            }
            it->second->pinned = false;   // prepareTerrain pins it again next frame while its block waits
            ++it;
        }
        // Finished mask jobs nobody took (their blocks went before being asked for again).
        for (auto it = maskJobs_.begin(); it != maskJobs_.end();) {
            if (it->second->done && ++it->second->age > 120) it = maskJobs_.erase(it);
            else ++it;
        }
    }
}

void D3D9Renderer::drawPieces() {
    if (memLog()) {
        static auto last = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (now - last > std::chrono::seconds(10)) {
            last = now;
            std::fprintf(stderr, "[d3d9 mem] pieces %lld, buffers %lld MB, piece CPU copies made %lld MB, textures %lld (%lld MB as files)\n",
                         (long long)memPieces.load(), (long long)(memBufferBytes.load() >> 20), (long long)(memCpuBytes.load() >> 20),
                         (long long)memTextures.load(), (long long)(memTextureBytes.load() >> 20));
            std::fprintf(stderr, "[d3d9 mem] address space: used %lld MB (peak %lld MB) of %lld MB, largest free block %lld MB (smallest %lld MB)\n",
                         (long long)(addressUsed.load() >> 20), (long long)(addressPeak.load() >> 20), (long long)(addressLimit.load() >> 20),
                         (long long)(addressLargest.load() >> 20), (long long)(addressSmallestLargest.load() >> 20));
            std::fprintf(stderr, "[d3d9 mem] gpu layer: %s\n", gpu::d3d9::memoryStats().c_str());
            if (drawStats.frames > 0)
                std::fprintf(stderr, "[d3d9 draws] per frame: terrain %.0f draws / %.0f triangles, pieces %.0f draws / %.0f triangles, "
                             "terrain %d meshes queued\n",
                             double(drawStats.terrainDraws) / drawStats.frames, double(drawStats.terrainTriangles) / drawStats.frames,
                             double(drawStats.pieceDraws) / drawStats.frames, double(drawStats.pieceTriangles) / drawStats.frames,
                             int(terrainBlocks_.size()));
            drawStats = {};
            int64_t localBytes = 0;
            for (const auto& m : localMaps_) localBytes += m.second.bytes();
            const int64_t deferredBytes = gbuffer_[0] ? int64_t(deferredWidth_) * deferredHeight_ * 4 * 6 : 0;
            int64_t localDepthBytes = 0;
            for (const auto& dsurf : localDepths_)
                if (dsurf.second) localDepthBytes += int64_t(dsurf.first) * dsurf.first * 4;
            std::fprintf(stderr, "[d3d9 mem] deferred targets %lld MB, sun map %lld MB, placed-light maps %d (%lld MB) + depth %lld MB\n",
                         (long long)(deferredBytes >> 20), (long long)((int64_t(sunMapSize_) * sunMapSize_ * 8) >> 20), int(localMaps_.size()),
                         (long long)(localBytes >> 20), (long long)(localDepthBytes >> 20));
            static const bool walkHeaps = [] { const char* v = devEnv("OPENRASA_D3D9_MEMLOG"); return v && *v == '1'; }();
            if (walkHeaps) {
            // The process heaps: busy bytes by block size (powers of two) and the largest blocks.
            HANDLE heaps[64];
            const DWORD heapCount = GetProcessHeaps(64, heaps);
            int64_t buckets[40] = {};
            int64_t counts[40] = {};
            std::vector<int64_t> largest;
            for (DWORD h = 0; h < heapCount && h < 64; ++h) {
                if (!HeapLock(heaps[h])) continue;
                PROCESS_HEAP_ENTRY e = {};
                while (HeapWalk(heaps[h], &e))
                    if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
                        const int64_t size = int64_t(e.cbData);
                        int b = 0;
                        while (b < 39 && (int64_t(1) << (b + 1)) <= size) ++b;
                        buckets[b] += size;
                        counts[b] += 1;
                        if (size >= (1 << 20)) largest.push_back(size);
                    }
                HeapUnlock(heaps[h]);
            }
            std::string line;
            for (int b = 0; b < 40; ++b)
                if (buckets[b] >= (4 << 20)) line += " 2^" + std::to_string(b) + ":" + std::to_string(counts[b]) + "x=" + std::to_string(buckets[b] >> 20) + "MB";
            std::fprintf(stderr, "[d3d9 mem] heaps %lu:%s\n", heapCount, line.c_str());
            std::sort(largest.begin(), largest.end(), std::greater<int64_t>());
            line.clear();
            for (size_t i = 0; i < largest.size() && i < 30; ++i) line += " " + std::to_string(largest[i] >> 10) + "K";
            std::fprintf(stderr, "[d3d9 mem] largest blocks:%s\n", line.c_str());
            }
        }
    }
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || (pieces_.empty() && terrainBlocks_.empty() && particleBatches_.empty())) return;
    ++drawStats.frames;
    // A texture quality change (FUN_007be130: the factory's flags, InvalidateLockedAssets): every texture is loaded again at the new level.
    if (const int quality = ::SceneView::factoryTextureQuality.load(); quality != textureQuality_) {
        for (auto& t : textures_) forgetTexture(t.second);
        textures_.clear();
        textureQuality_ = quality;
        ++textureGeneration_;
    }
    if (cache_->reloadVolumes) {
        cache_->reloadVolumes = false;
        bool any = false;
        for (auto it = textures_.begin(); it != textures_.end();) {
            if (it->second && it->second->GetType() == D3DRTYPE_VOLUMETEXTURE) {
                forgetTexture(it->second);
                it = textures_.erase(it);
                any = true;
            } else {
                ++it;
            }
        }
        if (any) ++textureGeneration_;
    }
    // Phase times for the frame-time report (recordMs, named sun / placed / opaque / blend / submit there): [0] the sun's shadow map,
    // [1] placed-light shadow maps, [2] terrain, opaque pieces, light passes and composite, [3] the forward phases (water, sky,
    // translucent, additive, particles, refraction), [4] the command buffer's submit (record()). The device calls return once the
    // driver has taken them, so a stall waiting for the GPU lands in the phase that hit it.
    for (double& ms : recordMs) ms = 0;
    auto phaseMark = std::chrono::steady_clock::now();
    auto phaseEnd = [&](int i) {
        const auto t = std::chrono::steady_clock::now();
        recordMs[i] += std::chrono::duration<double, std::milli>(t - phaseMark).count();
        phaseMark = t;
    };
    static const bool gpuTime = devEnv("OPENRASA_GPUTIME") != nullptr;
    if (gpuTime && !gpuTimer_) {
        gpuTimer_ = std::make_unique<GpuPassTimer>();
        if (!gpuTimer_->create(d)) {
            std::fprintf(stderr, "[gputime] the device has no timestamp queries\n");
            gpuTimer_->failed = true;
        }
    }
    if (GpuPassTimer* t = gpuTimer_.get(); t && !t->failed) {
        t->current = nullptr;
        t->width = width_, t->height = height_;
        GpuPassTimer::Frame& f = t->frames[frames_ % GpuPassTimer::kFrames];
        if (!f.pending || t->collect(f)) {
            for (bool& u : f.used) u = false;
            f.number = frames_;
            f.disjoint->Issue(D3DISSUE_BEGIN);
            t->current = &f;
            gpuMark(0);
        }
    }
    setFrameParameters();
    // A deferred frame (DeferredLightingPhase, the order of tabula_rasa.2.trace): the G-buffer - its four targets bound together over
    // the frame's depth-stencil, cleared to white, depth 1, stencil 255 - takes the terrain and the opaque pieces' deferred techniques;
    // then the light buffers (cleared black) take one pass per light; then TRHDRComposite writes the lit frame into the frame's target,
    // and the forward phases (sky, water, translucent, additive, particles) draw over it as in a fallback frame.
    // VisualQuality::Apply: a view in render mode 2 / 3 (overdraw, complexity) is never deferred (FUN_007bfd10).
    const int debugMode = lighting_.debugRenderMode == 2 || lighting_.debugRenderMode == 3 ? lighting_.debugRenderMode : 0;
    const bool deferredFrame = debugMode == 0 && deferredActive() && ensureDeferredTargets();
    if (deferredFrame != lastDeferredFrame_) {
        std::fprintf(stderr, "[d3d9] deferred lighting %s\n", deferredFrame ? "on" : "off");
        lastDeferredFrame_ = deferredFrame;
    }
    IDirect3DSurface9* frameTarget = nullptr;
    if (deferredFrame) {
        d->GetRenderTarget(0, &frameTarget);
        for (DWORD k = 0; k < 4; ++k) {
            IDirect3DSurface9* surface = nullptr;
            if (SUCCEEDED(gbuffer_[k]->GetSurfaceLevel(0, &surface))) d->SetRenderTarget(k, surface);
            release(surface);
        }
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFFFFFFFF, 1.0f, 255);
        terrainDeferred_ = true;
        pieceRenderMode_ = 5;
    }
    // Overdraw / complexity: every piece, the terrain and the particles with their RenderMode 2 / 3 technique.
    if (debugMode) pieceRenderMode_ = debugMode;
    // The terrain after the opaque phase (below), as retail orders it (the forest spot's frame, 2026-11-29: the G-buffer's 283 draws are
    // the models, then the terrain's pass 0 - its last 42 - then the 352 layer draws with render targets 1 - 3 off): the opaque pieces'
    // depth rejects the ground they cover before pass 0 marks it (stencil REPLACE 1, which the layer pass tests EQUAL - pass 0 is what
    // sets that reference; the layers alone after the models drew nothing) and before a layer shades it. Drawn before the models,
    // every visible ground pixel was shaded once per layer: 5.65 ms of the GT 540M's 16 ms at the Alia Das forest spot. The overdraw /
    // complexity views keep the terrain first (TerrainPhase::RenderOverdraw - its order against the pieces NOT traced).
    if (debugMode) drawTerrainBlocks();
    gpuMark(1);
    // The phases in their priority order (PhasePriorityKey): Opaque 1.0, Water 1.95, Translucent 2.0, Additive 2.02, Refraction 3.0.
    // Opaque / Translucent / Additive are drawn inside their phase effect's state-only pass (gfxSubPhaseLegacy::RenderPieceList begins
    // the phase effect, then the pieces' own passes; a material effect's End puts the phase's states back); PhaseTranslucent's pass has
    // PrimSort 1: far to near. Water and refraction (TRasa::WaterPhase / RefractionPhase::RenderPieceList) first copy the frame
    // (UpdateRefractionScene: StretchRect of the render target into a screen-sized A8R8G8B8 texture) and draw over it.
    // The Sky phase (1.99, TRasa::SkyPhase: a legacy subphase with Sky.fx = SkySP_2b's SkyPhasePass0 - alpha blending, alpha test >= 1,
    // no depth writes, no fog, stencil EQUAL 255) draws only where nothing has drawn: the frame's stencil is cleared to 255 and the
    // opaque phase (PhaseOpaque: ALWAYS, REPLACE 0) and the terrain (SetZBufferAndFog: ALWAYS, REPLACE 1) overwrite it. The water
    // phase writes no stencil.
    std::vector<const QueuedPiece*> order[7];
    for (const QueuedPiece& q : pieces_)
        if (!q.shadowOnly) order[std::clamp(q.phase, 0, 6)].push_back(&q);
    std::stable_sort(order[1].begin(), order[1].end(), [](const QueuedPiece* a, const QueuedPiece* b) { return a->depth > b->depth; });
    sortForRuns(order[0]);
    drawGroup(order[0], "PhaseOpaque.fx", -1);
    gpuMark(2);
    if (!debugMode) drawTerrainBlocks();
    gpuMark(3);
    recordCounts[0] = order[0].size();
    recordCounts[1] = order[5].size();
    recordCounts[2] = order[1].size();
    recordCounts[3] = order[2].size();
    recordCounts[4] = particleBatches_.size();
    if (deferredFrame) {
        terrainDeferred_ = false;
        pieceRenderMode_ = 0;
        phaseEnd(2);
        sunShadowReady_ = renderSunShadow();
        gpuMark(4);
        phaseEnd(0);
        for (LocalMap*& m : lightMap_) m = nullptr;
        renderLocalShadows();
        gpuMark(5);
        phaseEnd(1);
        // The light buffers: the light (and with Specular Lighting the specular) accumulation target (FUN_00807640: render target count
        // = the specular flag + 1).
        for (DWORD k = 0; k < 4; ++k) {
            IDirect3DSurface9* surface = nullptr;
            if (k < 2 && (k == 0 || lighting_.specular)) accumulation_[k]->GetSurfaceLevel(0, &surface);
            d->SetRenderTarget(k, surface);
            release(surface);
        }
        d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
        drawDeferredLights();
        gpuMark(6);
        d->SetRenderTarget(0, frameTarget);
        d->SetRenderTarget(1, nullptr);
        drawComposite();
        gpuMark(7);
        // OPENRASA_D3D9_SHOWTARGET=<k>: the frame replaced by G-buffer target k (0 diffuse, 1 glow / specular, 2 normal) or accumulation
        // target k - 4 (4 light, 5 specular) - a diagnostic (StretchRect; the R32F depth target cannot be shown this way).
        static const int showTarget = [] { const char* v = devEnv("OPENRASA_D3D9_SHOWTARGET"); return v && *v ? std::atoi(v) : -1; }();
        if (showTarget >= 0) {
            IDirect3DTexture9* t = showTarget < 3 ? gbuffer_[showTarget] : showTarget >= 4 && showTarget < 6 ? accumulation_[showTarget - 4] : nullptr;
            IDirect3DSurface9* from = nullptr;
            if (t && SUCCEEDED(t->GetSurfaceLevel(0, &from))) d->StretchRect(from, nullptr, frameTarget, nullptr, D3DTEXF_NONE);
            release(from);
        }
        release(frameTarget);
    }
    phaseEnd(2);
    if (!order[3].empty()) {
        // UpdateTechnique: reflection only with the option (OpenRasa: the shipped game never sets a water piece's reflect flag) and
        // refraction; refraction off: the fallback (technique mode 2).
        const bool reflect = !debugMode && reflections_ && refractions_ && renderReflection(order[0], order[3], order[5]);
        copyFrame();
        deferredWaterFrame_ = deferredFrame;
        drawGroup(order[3], nullptr, refractions_ ? (reflect ? 1 : 0) : 2);
        deferredWaterFrame_ = false;
    }
    gpuMark(8);
    drawGroup(order[5], "Sky.fx", -1);
    drawParticleBatches(true);
    gpuMark(9);
    drawGroup(order[1], "PhaseTranslucent.fx", -1);
    // OpenRasa's bloom: the frame before the additive phases (drawBloom takes what they add).
    const bool bloomFrame = deferredFrame && bloomStrength_ > 0.0f && ensureBloom();
    if (bloomFrame) bloomCopy(bloomBase_);
    gpuMark(10);
    // PhaseAdditive's pass has PrimSort 0 (gfxSubPhaseLegacy::EndList: PieceSortOpaque, as the opaque phase) - sorted into runs too.
    sortForRuns(order[2]);
    drawGroup(order[2], "PhaseAdditive.fx", -1);
    if (bloomFrame) bloomCopy(bloomMid_);
    softDepth_ = deferredFrame && softFade_ > 0.0f && !debugMode ? gbuffer_[3] : nullptr;   // OpenRasa's soft particles
    drawParticleBatches(false);
    softDepth_ = nullptr;
    // The frame after the particles, before the refraction shells: they are lenses, not light - the hologram's tube draws the frame
    // behind it x MatDiffuse x 2, and counted as added light it bloomed the hologram a second time.
    if (bloomFrame) bloomCopy(bloomNow_);
    gpuMark(11);
    if (!order[4].empty() && refractions_) {
        copyFrame();
        drawGroup(order[4], nullptr, 0);
    }
    gpuMark(12);
    if (bloomFrame) drawBloom();   // over the finished scene, before the HUD phase
    drawGroup(order[6], "PhaseHUD.fx", -1);   // the camera body (PhaseHUD: PhasePriorityKey 9.9, after every scene phase)
    if (deferredFrame && lighting_.displayDebug >= 3) drawDisplayDebug();
    if (debugMode) {
        pieceRenderMode_ = 0;
        if (lighting_.debugDisplayMode >= 0) drawOverdrawDisplay(lighting_.debugDisplayMode);
    }
    phaseEnd(3);
    if (GpuPassTimer* t = gpuTimer_.get(); t && t->current) {
        gpuMark(13);
        t->current->disjoint->Issue(D3DISSUE_END);
        t->current->frequency->Issue(D3DISSUE_END);
        t->current->pending = true;
        t->current = nullptr;
        t->report();
    }
}

// PostRender_DisplayDebug::OnEvent with mode < 3 (FUN_00802f10; "PostRender_DisplayOverdraw"): the frame copied into the scratch target,
// PalUIDebug.fx with DisplayMode = the mode (0: /dl_overdraw - ps2x_Debug reads the copy's blue channel, the count the RenderMode 2
// techniques add, below 1/33 blue, below 1/20 yellow, else red; 1: /dl_complexity - the copy as it is) drawn over the frame as the
// same screen quad as drawDisplayDebug.
void D3D9Renderer::drawOverdrawDisplay(int mode) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    gamefx::Effect* effect = effects ? effects->effect("PalUIDebug.fx") : nullptr;
    if (!d || !effect || effect->techniques.empty()) return;
    copyFrame();
    if (!frameCopy_) return;
    d3dx::ID3DXEffect* fx = effect->fx;
    fx->SetTechnique(effect->techniques.front().handle);
    if (d3dx::D3DXHANDLE h = named(fx, "DisplayMode")) fx->SetInt(h, mode);
    if (d3dx::D3DXHANDLE h = named(fx, "Texture0")) fx->SetTexture(h, gpu::d3d9::texture(frameCopy_));
    drawScreenQuad(fx);
}

void D3D9Renderer::drawScreenQuad(d3dx::ID3DXEffect* fx) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    struct Vertex {
        float x, y, z;
        DWORD colour;
        float u, v;
    };
    const float px = 1.0f / float(width_), py = 1.0f / float(height_);
    const Vertex quad[4] = {{-1 - px, 1 + py, 0, 0xFFFFFFFF, 0, 0},
                            {1 - px, 1 + py, 0, 0xFFFFFFFF, 1, 0},
                            {-1 - px, -1 + py, 0, 0xFFFFFFFF, 0, 1},
                            {1 - px, -1 + py, 0, 0xFFFFFFFF, 1, 1}};
    UINT passes = 0;
    if (FAILED(fx->Begin(&passes, 0))) return;
    for (UINT pass = 0; pass < passes; ++pass)
        if (SUCCEEDED(fx->BeginPass(pass))) {
            d->SetVertexDeclaration(nullptr);
            d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
            fx->EndPass();
        }
    fx->End();
}

// The game's debug display (/dl_showdiffuse, shownormals, showdepth, showspecpower, showspecintensity, showglow, showedges,
// showdifflight, showspeclight, showlight): VisualQuality::Apply (FUN_007bfd10) installs TRasa::GraphicsUtil::PostRender_DisplayDebug
// (FUN_00802e80) in the main view's post-render slot on a deferred view only, with mode 3 .. 12; its OnEvent (FUN_00802f10), after
// every phase, draws PalUIDeferred.fx over the frame - DisplayBufferIndex = mode - 2, the deferred lighting and accumulation inputs
// (FUN_00802ad0 / FUN_00802d00) - as a screen quad (FUN_00803390: FVF XYZ | DIFFUSE | TEX1, white, uv 0 .. 1; the effect's vertex shader
// passes positions through). The quad is placed half a pixel up-left, the Direct3D 9 texel-to-pixel rule (FUN_005ac960's own vertex
// arithmetic NOT read). Modes 2 (overdraw) and complexity take PalUIDebug.fx / other render modes - not drawn.
void D3D9Renderer::drawDisplayDebug() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    gamefx::Effect* effect = effects ? effects->effect("PalUIDeferred.fx") : nullptr;
    if (!d || !effect || effect->techniques.empty()) return;
    d3dx::ID3DXEffect* fx = effect->fx;
    fx->SetTechnique(effect->techniques.front().handle);
    setDeferredInputs(fx);
    if (d3dx::D3DXHANDLE h = named(fx, "DisplayBufferIndex")) fx->SetInt(h, lighting_.displayDebug - 2);
    drawScreenQuad(fx);
}

void D3D9Renderer::releaseTargets() {
    for (gpu::Texture** t : {&frameCopy_, &reflection_, &reflectionDepth_})
        if (*t) {
            gpu::ReleaseTexture(device_, *t);
            *t = nullptr;
        }
}

namespace {
gpu::Texture* screenTarget(gpu::Device* device, uint32_t width, uint32_t height, bool depth) {
    gpu::TextureCreateInfo info = {};
    info.type = gpu::TEXTURETYPE_2D;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.format = depth ? gpu::TEXTUREFORMAT_D24_UNORM_S8_UINT : gpu::TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = depth ? gpu::TEXTUREUSAGE_DEPTH_STENCIL_TARGET : gpu::TEXTUREUSAGE_COLOR_TARGET | gpu::TEXTUREUSAGE_SAMPLER;
    return gpu::CreateTexture(device, &info);
}
}  // namespace

// WaterPhase::UpdateRefractionScene (2007 build, 0x00867730): the render target as it is now, StretchRect into the screen-sized copy
// (GraphicsUtil::GetFullScreenScratchRenderTarget, A8R8G8B8).
void D3D9Renderer::copyFrame() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || !colour_) return;
    if (!frameCopy_) frameCopy_ = screenTarget(device_, width_, height_, false);
    if (!frameCopy_) return;
    IDirect3DSurface9* from = nullptr;
    IDirect3DSurface9* to = gpu::d3d9::surface(frameCopy_);
    d->GetRenderTarget(0, &from);
    if (from && to) d->StretchRect(from, nullptr, to, nullptr, D3DTEXF_NONE);
    release(from);
    release(to);
}

// The reflection (OpenRasa extra, Client.Graphics.Reflections; the game's own path, never reached in the shipped client:
// WaterPhase::UpdateReflectionScene / InitReflectionScene, 2007 build 0x00868930 / 0x00868390): the plane through the nearest
// reflective water piece (one whose effect has WaterReflectivity - PieceWrapper::Initialize) with its local up axis as the normal
// (D3DXPlaneFromPointNormal); the scene's opaque pieces and terrain drawn mirrored across it (D3DXMatrixReflect x the camera; clip y
// negated, as the game negates the reflection view's axes - the winding is kept and the water samples the texture unflipped), then
// the water pieces themselves with TRWaterReflectClip (black where they are, ZFUNC GREATEREQUAL: what lies on the near side is
// blanked). UNVERIFIED: the game's reflection view has its own culling, near 1 and far min(main far, 300); here the main view's.
bool D3D9Renderer::renderReflection(const std::vector<const QueuedPiece*>& opaque, const std::vector<const QueuedPiece*>& water,
                                    const std::vector<const QueuedPiece*>& sky) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    if (!d || !effects) return false;
    const QueuedPiece* plane = nullptr;
    for (const QueuedPiece* q : water) {
        PieceObjects* o = objectsOf(*q->piece);
        if (!o->ok || !named(o->effect->fx, "WaterReflectivity")) continue;
        if (!plane || q->depth < plane->depth) plane = q;
    }
    if (!plane) return false;
    if (!reflection_) reflection_ = screenTarget(device_, width_, height_, false);
    if (!reflectionDepth_) reflectionDepth_ = screenTarget(device_, width_, height_, true);
    if (!reflection_ || !reflectionDepth_) return false;
    const Mat4& w = plane->world;
    const tr::Vec3 p{w.row0.w, w.row1.w, w.row2.w};
    const tr::Vec3 n = normalized(tr::Vec3{w.row0.y, w.row1.y, w.row2.y});
    const float dist = -(n.x * p.x + n.y * p.y + n.z * p.z);
    Mat4 mirror = identityMatrix();
    mirror.row0 = {1 - 2 * n.x * n.x, -2 * n.x * n.y, -2 * n.x * n.z, -2 * dist * n.x};
    mirror.row1 = {-2 * n.y * n.x, 1 - 2 * n.y * n.y, -2 * n.y * n.z, -2 * dist * n.y};
    mirror.row2 = {-2 * n.z * n.x, -2 * n.z * n.y, 1 - 2 * n.z * n.z, -2 * dist * n.z};
    Mat4 flipY = identityMatrix();
    flipY.row1.y = -1;
    const Mat4 savedViewProjection = viewProjection_, savedView = view_;
    const tr::Vec3 savedEye = eye_;
    viewProjection_ = multiply(flipY, multiply(viewProjection_, mirror));
    view_ = multiply(view_, mirror);
    eye_ = transformPoint(mirror, eye_);
    IDirect3DSurface9* oldTarget = nullptr;
    IDirect3DSurface9* oldDepth = nullptr;
    d->GetRenderTarget(0, &oldTarget);
    d->GetDepthStencilSurface(&oldDepth);
    IDirect3DSurface9* target = gpu::d3d9::surface(reflection_);
    IDirect3DSurface9* depth = gpu::d3d9::surface(reflectionDepth_);
    d->SetRenderTarget(0, target);
    d->SetDepthStencilSurface(depth);
    const SDL_FColor& c = lighting_.clearColour;
    auto byte = [](float v) { return DWORD(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, D3DCOLOR_ARGB(byte(c.a), byte(c.r), byte(c.g), byte(c.b)),
             1.0f, 255);
    setFrameParameters();
    // OpenRasa: a user clip plane at the water surface - nothing on the far side of the water from the eye reaches the reflection
    // (the game's reflection path has none; TRWaterReflectClip only blanks what the depth test catches). With shaders Direct3D 9 takes
    // the plane in clip space: q = inverse(M)^T p for clip = M x world, kept where q . clip >= 0.
    {
        float sign = n.x * savedEye.x + n.y * savedEye.y + n.z * savedEye.z + dist >= 0 ? 1.0f : -1.0f;
        const float pw[4] = {sign * n.x, sign * n.y, sign * n.z, sign * dist};
        const Mat4 inv = fullInverse(rasterViewProjection());   // the clip space the geometry is rasterised in
        const Vec4f* rows[4] = {&inv.row0, &inv.row1, &inv.row2, &inv.row3};
        float q[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            q[0] += pw[i] * rows[i]->x;
            q[1] += pw[i] * rows[i]->y;
            q[2] += pw[i] * rows[i]->z;
            q[3] += pw[i] * rows[i]->w;
        }
        d->SetClipPlane(0, q);
        d->SetRenderState(D3DRS_CLIPPLANEENABLE, D3DCLIPPLANE0);
    }
    drawTerrainBlocks();
    drawGroup(opaque, "PhaseOpaque.fx", -1);
    d->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    // The sky layers sit around the eye (SkyLayer::Update: the camera position + the offset keys) and are small (the Foreas dome is
    // ~10 m across), so mirrored as they are they would lie around the mirrored eye, metres below the water, not around the camera.
    // Moved to the mirrored eye first, the mirror brings them back around the camera with their directions reflected - the sky as
    // the water reflects it. Drawn without the clip plane (they now lie on the far side of the water).
    if (!sky.empty()) {
        const float e = n.x * savedEye.x + n.y * savedEye.y + n.z * savedEye.z + dist;
        const tr::Vec3 shift{-2 * e * n.x, -2 * e * n.y, -2 * e * n.z};
        auto moved = [&](Mat4 m) {
            m.row0.w += shift.x;
            m.row1.w += shift.y;
            m.row2.w += shift.z;
            return m;
        };
        std::vector<QueuedPiece> copies;
        copies.reserve(sky.size());
        for (const QueuedPiece* q : sky) {
            QueuedPiece c = *q;
            c.world = moved(c.world);
            c.node = moved(c.node);
            for (Mat4& p : c.palette) p = moved(p);
            copies.push_back(std::move(c));
        }
        std::vector<const QueuedPiece*> group;
        for (const QueuedPiece& c : copies) group.push_back(&c);
        drawGroup(group, "Sky.fx", -1);
    }
    if (gamefx::Effect* clip = effects->effect("TRWaterReflectClip.fx"))
        if (const gamefx::Technique* t = clip->find(0, 0, 0)) {
            d3dx::ID3DXEffect* fx = clip->fx;
            fx->SetTechnique(t->handle);
            const d3dx::D3DXHANDLE world = semantic(fx, "World");
            for (const QueuedPiece* q : water) {
                PieceObjects* o = objectsOf(*q->piece);
                if (!o->ok) continue;
                const D3DMATRIX m = d3dMatrix(q->world);
                if (world) fx->SetMatrix(world, &m);
                UINT passes = 0;
                if (FAILED(fx->Begin(&passes, d3dx::FX_DONOTSAVESHADERSTATE))) continue;
                for (UINT pass = 0; pass < passes; ++pass)
                    if (SUCCEEDED(fx->BeginPass(pass))) {
                        d->SetVertexDeclaration(o->declaration);
                        d->SetStreamSource(0, o->vertices, 0, q->piece->stride);
                        d->SetIndices(o->indices);
                        countDraw(o->triangles * 3);
                        ++drawStats.pieceDraws;
                        drawStats.pieceTriangles += o->triangles;
                        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, q->piece->vertexCount, 0, o->triangles);
                        fx->EndPass();
                    }
                fx->End();
            }
        }
    d->SetRenderTarget(0, oldTarget);
    d->SetDepthStencilSurface(oldDepth);
    release(target);
    release(depth);
    release(oldTarget);
    release(oldDepth);
    viewProjection_ = savedViewProjection;
    view_ = savedView;
    eye_ = savedEye;
    setFrameParameters();
    return true;
}

// A phase's pieces, inside its phase effect's pass when it has one.
void D3D9Renderer::drawGroup(const std::vector<const QueuedPiece*>& group, const char* phaseEffectName, int techniqueMode) {
    if (group.empty()) return;
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    gamefx::Effect* phaseEffect = effects && phaseEffectName ? effects->effect(phaseEffectName) : nullptr;
    UINT phasePasses = 0;
    const bool phaseBegun = phaseEffect && SUCCEEDED(phaseEffect->fx->Begin(&phasePasses, 0)) &&
                            (phasePasses == 0 || SUCCEEDED(phaseEffect->fx->BeginPass(0)));
    boundDeclaration_ = boundVertices_ = boundIndices_ = nullptr;
    // OpenRasa's fade-band fix (trrender Renderer::setNextFadeBand): in the Translucent phase, the fading Opaque-phase pieces' depth
    // first (their own techniques, colour off), so their blended draws below show only their front surface; those draws then blend
    // by the body's opacity (GameEffects::setFadeBlend), not the texture alpha the forward shaders write.
    const bool translucentPhase = phaseEffectName && std::strcmp(phaseEffectName, "PhaseTranslucent.fx") == 0 && pieceRenderMode_ == 0 && effects;
    auto fadeBand = [](const QueuedPiece& q) { return q.phase == 1 && q.piece->phase == 0 && q.fade < 0.999f; };
    if (translucentPhase && std::any_of(group.begin(), group.end(), [&](const QueuedPiece* q) { return fadeBand(*q); })) {
        if (phaseBegun) {
            if (phasePasses > 0) phaseEffect->fx->EndPass();
            phaseEffect->fx->End();
        }
        static int logged = 0;
        if (std::getenv("OPENRASA_FADEBANDLOG") && (logged++ % 200) == 0) {   // OPENRASA_FADEBANDLOG=1: the fade-band pieces now and then
            int n = 0;
            float lo = 1, hi = 0;
            for (const QueuedPiece* q : group)
                if (fadeBand(*q)) ++n, lo = std::min(lo, q->fade), hi = std::max(hi, q->fade);
            std::fprintf(stderr, "[d3d9] fade band: %d pieces, fade %.2f - %.2f, blend factor %s\n", n, lo, hi,
                         effects->fadeBlendSupported() ? "on" : "unsupported");
        }
        effects->setDepthOnly(true);
        for (const QueuedPiece* q : group)
            if (fadeBand(*q)) drawQueued(*q, techniqueMode);
        endOpenEffect();
        effects->setDepthOnly(false);
        if (phaseBegun && SUCCEEDED(phaseEffect->fx->Begin(&phasePasses, 0)) && phasePasses > 0) phaseEffect->fx->BeginPass(0);
        boundDeclaration_ = boundVertices_ = boundIndices_ = nullptr;
    }
    bool fading = false;
    float fadeFactor = 1.0f;
    for (const QueuedPiece* q : group) {
        if (translucentPhase) {
            // The open run's End puts back the render states its Begin saved - the blend in force then. Changing the fade blend while
            // a run is open let that End (in the next piece's drawQueued) restore the previous piece's blend over the new one: a piece
            // after a fading one was drawn with the fading one's BLENDFACTOR / INVBLENDFACTOR, not its own alpha (the Alia Das armour
            // case's glass turned nearly opaque at the angles where a fading piece sorted just before it). So end the run first.
            const bool f = fadeBand(*q);
            if (f != fading || (f && q->fade != fadeFactor)) endOpenEffect();
            fading = f, fadeFactor = q->fade;
            effects->setFadeBlend(f, q->fade);
        }
        drawQueued(*q, techniqueMode);
    }
    if (translucentPhase) endOpenEffect();
    if (translucentPhase) effects->setFadeBlend(false, 1.0f);
    endOpenEffect();
    boundDeclaration_ = boundVertices_ = boundIndices_ = nullptr;
    if (phaseBegun) {
        if (phasePasses > 0) phaseEffect->fx->EndPass();
        phaseEffect->fx->End();
    }
}

// One queued piece: its material, transforms and passes. techniqueMode -1: its forward technique.
void D3D9Renderer::drawQueued(const QueuedPiece& q, int techniqueMode) {
    if (q.overlay >= 0) {
        if (pieceRenderMode_ == 0) drawOverlay(q);
        return;
    }
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    PieceObjects* o = objectsOf(*q.piece);
    if (!o->ok) return;
    d3dx::ID3DXEffect* fx = o->effect->fx;
    // The technique: the forward one of the piece's transform mode, or for the water / refraction phases the technique mode
    // WaterPhase::PieceWrapper::UpdateTechnique picks (0 refraction, 1 reflection and refraction, 2 neither).
    const gamefx::Technique* technique = o->forward;
    // The G-buffer: the piece's deferred (RenderMode 5) technique; a piece without one is not drawn in a deferred view
    // (gfxDisplayList::AddPieceInstance -> GetTechniqueByRenderMode: an empty list, no fallback).
    if (pieceRenderMode_ == 5 || pieceRenderMode_ == 1 || pieceRenderMode_ == 2 || pieceRenderMode_ == 3) {
        // The shadow map takes RenderMode 1 techniques; an effect without one casts nothing.
        technique = o->effect->find(pieceRenderMode_, q.piece->palette.empty() ? 0 : 1, 0);
        if (!technique) return;
    }
    // PieceWrapper::Initialize: only an effect with WaterReflectivity (the water effects) refracts / reflects; any other water-phase
    // effect (TRLava) takes technique mode 2.
    if (techniqueMode >= 0 && techniqueMode < 2 && q.phase == 3 && !named(fx, "WaterReflectivity")) techniqueMode = 2;
    if (techniqueMode >= 0 && pieceRenderMode_ == 0)
        if (const gamefx::Technique* t = o->effect->find(0, q.piece->palette.empty() ? 0 : 1, techniqueMode)) technique = t;
    // gfxSubPhaseLegacy::RenderPieceList (2007 build, 0x00934650): SetTechnique and Begin (eSaveRenderState) only when the technique or
    // the effect differs from the previous piece's - a run of pieces shares one Begin / End, so its render states are saved and put
    // back once for the run, not for every piece (on the XP VM the per-piece state block cost ~6 ms of a 33 ms frame).
    if (openFx_ != fx || openTechnique_ != technique->handle) {
        endOpenEffect();
        fx->SetTechnique(technique->handle);
    }
    // The material's values: a SetValue only where the effect does not hold those bytes already (D3DX marks every value set as dirty and
    // CommitChanges / BeginPass upload them all again - ~8 % of an XP frame). valueCache_ keeps what this loop last set per effect
    // parameter; every other write below clears its entry (touch), so the next piece sets it again. The values are the effect's own
    // (non-shared) parameters, which only drawQueued writes.
    EffectValues& cache = valueCache()[fx];
    if (cache.held.size() < o->parameterCount) cache.held.resize(o->parameterCount);
    if (cache.heldTextures.size() < o->parameterCount) cache.heldTextures.resize(o->parameterCount, nullptr);
    auto touch = [&cache, o](d3dx::D3DXHANDLE h) {
        for (const PieceObjects::Value& v : o->values)
            if (v.handle == h) {
                cache.held[v.index] = 0;
                cache.dirty = true;
                return;
            }
    };
    // The effect still holds this piece's values (the last piece drawn with it, nothing written since): nothing to set.
    if (cache.last != o->serial || cache.dirty) {
        // (The world transforms - and the inverse scale where the effect has it - are left out: written below for every piece.)
        for (const uint32_t k : o->materialValues) {
            const PieceObjects::Value& v = o->values[k];
            uint32_t& held = cache.held[v.index];
            if (held == v.id) continue;
            fx->SetValue(v.handle, v.bytes.data(), UINT(v.bytes.size()));
            held = v.id;
        }
        cache.last = o->serial;
        cache.dirty = false;
    }
    // Clutter: its TribbleGeoContainer's sway replaces the material's (TribbleGeoContainer::Submit sets gSwayRate / gSwayAmplitude on
    // the effect; 0 / 0 for an entry without the Swaying flag). Renderer::setSway: (rate, amplitude, time, 1) for a swaying piece.
    if (q.sway.w > 0.5f) {
        if (o->swayRate) touch(o->swayRate), fx->SetFloat(o->swayRate, q.sway.x);
        if (o->swayAmplitude) touch(o->swayAmplitude), fx->SetFloat(o->swayAmplitude, q.sway.y);
    }
    // Clutter: its container's fade (TribbleGeoContainer::Submit: m_fStartFade = 0.8 x m_FadeDistance, m_fFadeRate = 1 / (fade -
    // start), gReferencePoint = the camera every frame); the vertex shaders fade oD0.w = 1 - saturate((|world - gReferencePoint| -
    // gStartFadeDist) x gFadeRate), which only the forward pixel shaders read. Any other piece: the effect's own 1e9 / 1e9 (no fade)
    // - the effect is shared, so a clutter draw's values are put back (UNVERIFIED: whether the game's map-placed Wave pieces share
    // their effect object with a clutter container's).
    if (o->startFade && o->fadeRate && !o->materialFade) {
        const bool clutter = q.clutterFade > 0;
        touch(o->startFade), fx->SetFloat(o->startFade, clutter ? 0.8f * q.clutterFade : 1e9f);
        touch(o->fadeRate), fx->SetFloat(o->fadeRate, clutter ? 1.0f / (0.2f * q.clutterFade) : 1e9f);
        if (clutter && o->referencePoint) {
            const float eye[3] = {cameraEye_.x, cameraEye_.y, cameraEye_.z};
            touch(o->referencePoint), fx->SetFloatArray(o->referencePoint, eye, 3);
        }
    }
    if (o->textureGeneration != textureGeneration_) {
        for (size_t k = 0; k < o->textures.size() && k < o->textureNames.size(); ++k)
            o->textures[k].second = textureNamed(o->textureNames[k].first, o->textureNames[k].second);
        o->textureGeneration = textureGeneration_;
    }
    // Textures likewise: D3DX's SetTexture AddRefs / Releases and marks the sampler dirty even for the texture it holds.
    for (size_t k = 0; k < o->textures.size(); ++k) {
        const auto& t = o->textures[k];
        void** held = k < o->textureIndex.size() && o->textureIndex[k] < cache.heldTextures.size() ? &cache.heldTextures[o->textureIndex[k]]
                                                                                                     : nullptr;
        if (held && *held == t.second && t.second) continue;
        fx->SetTexture(t.first, t.second);
        if (held) *held = t.second;
    }
    // Animated texture transforms (effUVAnimTarget::SetAnimState -> matMatrix4x4T::StoreUVTransformation): the matrix in the layout
    // a material's own TexCoordTransform value has (copied raw; the vertex shaders read it MATRIX_COLUMNS: u' = e0 u + e4 v + e8,
    // v' = e1 u + e5 v + e9).
    for (int k = 0; k < 4; ++k) {
        if (!((q.uv.mask >> k) & 1u) || !o->texTransform[k]) continue;
        float e[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        e[0] = q.uv.u[k].x; e[4] = q.uv.u[k].y; e[8] = q.uv.u[k].z;
        e[1] = q.uv.v[k].x; e[5] = q.uv.v[k].y; e[9] = q.uv.v[k].z;
        touch(o->texTransform[k]), fx->SetValue(o->texTransform[k], e, sizeof e);
    }
    if (q.phase == 5) {
        // SkyLayer::UpdateColor (retail FUN_00886000): MatDiffuse = the layer's colour and key alpha, MatEmissive = (1, 1, 1, 1), both
        // through effEffect::SetColorByName - rgb x gModulateScale (the caller hands MatDiffuse over already scaled).
        const float c[4] = {q.skyDiffuse.x, q.skyDiffuse.y, q.skyDiffuse.z, q.skyDiffuse.w};
        if (o->diffuse) touch(o->diffuse), fx->SetVector(o->diffuse, c);
        if (d3dx::D3DXHANDLE h = semantic(fx, "Emissive")) {
            const float e[4] = {0.5f, 0.5f, 0.5f, 1.0f};
            touch(h), fx->SetFloatArray(h, e, 4);
        }
        if (d3dx::D3DXHANDLE h = named(fx, "AlphaBlendEnable")) touch(h), fx->SetBool(h, TRUE);
    } else if (q.setDiffuse && o->diffuse) {
        const float c[4] = {q.skyDiffuse.x, q.skyDiffuse.y, q.skyDiffuse.z, q.skyDiffuse.w};
        touch(o->diffuse), fx->SetVector(o->diffuse, c);
    } else if (q.fade < 0.999f && o->diffuse) {
        float c[4] = {1, 1, 1, 1};
        fx->GetVector(o->diffuse, c);
        c[3] *= q.fade;
        touch(o->diffuse), fx->SetVector(o->diffuse, c);
    }
    if (q.hue.w > 0.5f && o->hue) {
        // The body's hue (HueSwapset / SetHue: bytes / 255), set as effEffectImpl::SetColor does: rgb - 0.5 (HueColor annotation).
        const float h[4] = {q.hue.x - 0.5f, q.hue.y - 0.5f, q.hue.z - 0.5f, 1.0f};
        touch(o->hue), fx->SetFloatArray(o->hue, h, 4);
    }
    if (!q.palette.empty()) {
        const UINT count = UINT(std::min<size_t>(q.palette.size(), 30));
        D3DMATRIX array[30];
        Vec4f packed[30 * 3];
        for (UINT i = 0; i < count; ++i) {
            array[i] = d3dMatrix(q.palette[i]);
            packed[3 * i] = q.palette[i].row0;
            packed[3 * i + 1] = q.palette[i].row1;
            packed[3 * i + 2] = q.palette[i].row2;
        }
        if (o->worldArray) touch(o->worldArray), fx->SetMatrixArray(o->worldArray, array, count);
        // gWorldMatrixArrayP: per bone three float4 rows of the column-vector matrix (what the shaders' dp4s take).
        if (o->worldArrayPacked) touch(o->worldArrayPacked), fx->SetValue(o->worldArrayPacked, packed, count * 3 * UINT(sizeof(Vec4f)));
    }
    const D3DMATRIX w = d3dMatrix(q.world);
    const D3DMATRIX iw = d3dMatrix(affineInverse(q.world));
    const D3DMATRIX wv = d3dMatrix(multiply(view_, q.world));
    if (o->world) fx->SetMatrix(o->world, &w);
    if (o->inverseWorld) fx->SetMatrix(o->inverseWorld, &iw);
    if (o->worldView) fx->SetMatrix(o->worldView, &wv);
    if (o->inverseWorldScale) {
        auto axis = [](float x, float y, float z) {
            const float l = std::sqrt(x * x + y * y + z * z);
            return l > 0 ? 1.0f / l : 0.0f;
        };
        const Mat4& n = q.node;
        const float s[3] = {axis(n.row0.x, n.row1.x, n.row2.x), axis(n.row0.y, n.row1.y, n.row2.y), axis(n.row0.z, n.row1.z, n.row2.z)};
        fx->SetFloatArray(o->inverseWorldScale, s, 3);   // never held (materialValues leaves it out)
    }
    UINT passes = 0;
    // Material effects are begun saving no shader state (D3DXFX_DONOTSAVESHADERSTATE: render states are put back at End).
    if (techniqueMode >= 0) {
        // The water phase's inputs (PieceWrapper::Render): the frame copy, the reflection, the copy's extent in its texture (a
        // screen-sized copy: 1, 1), DeferredMode = the view is deferred (render mode 5). In a deferred frame the pixel shaders read
        // the scene's depth from the G-buffer (MRT_Depth, the depth MRT) and turn it back into view depth with InvProjection (the
        // inverse of the main view's projection; the game rebuilds it only when the camera's change stamp moves - OpenRasa: every
        // frame).
        auto handle = [&](const char* name) { return named(fx, name); };
        std::fill(cache.heldTextures.begin(), cache.heldTextures.end(), nullptr);   // the textures below are not the piece's
        if (d3dx::D3DXHANDLE h = handle("RefractionSurface")) fx->SetTexture(h, frameCopy_ ? gpu::d3d9::texture(frameCopy_) : nullptr);
        if (d3dx::D3DXHANDLE h = handle("ReflectionSurface")) fx->SetTexture(h, reflection_ ? gpu::d3d9::texture(reflection_) : nullptr);
        if (d3dx::D3DXHANDLE h = handle("RTTextureExtents")) {
            const float e[2] = {1, 1};
            touch(h), fx->SetFloatArray(h, e, 2);
        }
        const bool deferred = deferredWaterFrame_;
        if (d3dx::D3DXHANDLE h = handle("DeferredMode")) touch(h), fx->SetInt(h, deferred ? 1 : 0);
        if (deferred) {
            auto either = [&](const char* name) {
                d3dx::D3DXHANDLE h = semantic(fx, name);
                return h ? h : handle(name);
            };
            if (d3dx::D3DXHANDLE h = either("MRT_Four")) fx->SetTexture(h, gbuffer_[3]);
            if (d3dx::D3DXHANDLE h = handle("MRT_Depth")) fx->SetTexture(h, gbuffer_[3]);
            const D3DMATRIX ip = d3dMatrix(multiply(view_, fullInverse(viewProjection_)));
            if (d3dx::D3DXHANDLE h = either("InvProjection")) touch(h), fx->SetMatrix(h, &ip);
            const float half[2] = {0.5f / float(width_), 0.5f / float(height_)};
            if (d3dx::D3DXHANDLE h = either("HalfPixelSize")) touch(h), fx->SetFloatArray(h, half, 2);
        }
    }
    if (openFx_ != fx) {
        if (FAILED(fx->Begin(&passes, d3dx::FX_DONOTSAVESHADERSTATE))) return;
        openFx_ = fx;
        openTechnique_ = technique->handle;
        openPasses_ = passes;
    } else {
        passes = openPasses_;
    }
    // gfxSubPhaseLegacy::RenderPieceList (2007 build, 0x00934650): each pass in order, through the piece's light triage - a pass
    // that takes no light it has is skipped (the Pal point-light pass with no point lights: it would add the glow map again), a
    // repeatable one runs again for the lights left, eStateOnly passes set their states without drawing, ePassShadowed ones are
    // not run here.
    LightsLeft left;
    left.remaining[0] = 1;   // the combined directional light
    left.remaining[1] = 1;   // the sky's hemispheric light
    left.remaining[2] = q.pointCount;
    left.total = 2 + q.pointCount;
    currentPiece_ = &q;
    bool laterPass = false;
    for (UINT pass = 0; pass < passes; ++pass) {
        const gamefx::PassData pd = pass < technique->passData.size() ? technique->passData[pass] : gamefx::PassData{};
        if (pd.flags & 0x8000) continue;
        bool repeat = false;
        uint32_t result = 1;
        for (int round = 0; round < 16; ++round) {
            if (!(repeat && (pd.flags & 0x4000))) result = triage(pd, left);
            if (pd.flags & 2) result = 4;
            if (!result) break;
            repeat = (result & 2) != 0;
            // A single-pass technique's pass stays open over the run (tabula_rasa.xp trace, 2026-11-24: the next piece of a run is
            // only its buffers, the changed textures and constants and the draw - CommitChanges inside the pass, no BeginPass), where
            // a BeginPass per piece sent every sampler, shader and render state of the pass again: 18 sampler states a draw against
            // retail's 4.
            if (openPass_ == int(pass)) {
                fx->CommitChanges();
            } else {
                if (openPass_ >= 0) {
                    fx->EndPass();
                    openPass_ = -1;
                }
                if (FAILED(fx->BeginPass(pass))) break;
                openPass_ = int(pass);
            }
            if (result & 1) {
                if (boundDeclaration_ != o->declaration) d->SetVertexDeclaration(o->declaration), boundDeclaration_ = o->declaration;
                if (boundVertices_ != o->vertices || boundStride_ != q.piece->stride)
                    d->SetStreamSource(0, o->vertices, 0, q.piece->stride), boundVertices_ = o->vertices, boundStride_ = q.piece->stride;
                if (boundIndices_ != o->indices) d->SetIndices(o->indices), boundIndices_ = o->indices;
                countDraw(o->triangles * 3);
                ++drawStats.pieceDraws;
                drawStats.pieceTriangles += o->triangles;
                d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, q.piece->vertexCount, 0, o->triangles);
            }
            if (passes != 1 || repeat) {
                fx->EndPass();
                openPass_ = -1;
            }
            if (pass > 0 && (result & 1)) laterPass = true;
            if (!repeat) break;
        }
    }
    // A later pass drawn (the Pal effects' PerPixel_PointLights: additive blend) leaves its render states on the device - BeginPass sets
    // only what a pass names, and the run's Begin puts the saved ones back only at its End. The next piece's first pass, which sets no
    // blend, then drew added over the frame: walls behind a point-lit piece turned pale and see-through (XP build, Lamna Armory,
    // 2026-12-23 - whenever an orange light 43 m off was in the view frustum). So the run ends here; the next piece begins again.
    if (laterPass) endOpenEffect();
}

// gfxSubPhaseLegacy::EndList (2007 build 0x00934330) sorts a phase's pieces by its phase effect's PrimSort: 0 PieceSortOpaque
// (0x009342b0: technique, effect, the piece's light set, geometry, insertion order) - PhaseOpaque, PhaseAdditive, PhaseEmissive; 1
// PieceSortTranlucent (far to near) - PhaseTranslucent; other values none (Sky.fx: 3, the layers in file order). Here: effect,
// transform mode (static / skinned - the technique) and material - the light set is not part of the key. For the opaque and additive
// phases and the sun's shadow casters, so drawQueued's runs share one Begin.
void D3D9Renderer::sortForRuns(std::vector<const QueuedPiece*>& group) {
    std::stable_sort(group.begin(), group.end(), [this](const QueuedPiece* a, const QueuedPiece* b) {
        const PieceObjects* oa = objectsOf(*a->piece);
        const PieceObjects* ob = objectsOf(*b->piece);
        const void* ea = oa->effect;
        const void* eb = ob->effect;
        if (ea != eb) return ea < eb;
        const bool sa = a->palette.empty(), sb = b->palette.empty();
        if (sa != sb) return sa;
        return oa < ob;
    });
}

// A transporter overlay over its piece: TRTransporter2.fx (TRN2) or TRTransporter.fx (TRNS), technique PerVertexTransporter of the
// piece's transform mode, over the piece's own vertex buffer. The effects' vertex shader tables (vsTableSimple / vsTableSkinned) are
// indexed by ProjectionType = the layers' projections (0 xy, 1 zy, 2 xz) as diffuse x 3 + detail (TRN2) or diffuse x 9 + detail x 3 +
// decal (TRNS); each layer's coordinates = (the world position minus Anchor, projected; 1, 1) x its UV transform (D3DX row vectors,
// SfxTransporter*Product: Scaling x translation x RotationZ - TransporterOverlay carries its first two columns); TRN2's TransporterColor.
// A missing layer: black diffuse, grey 0.5 detail, a clear decal (as the Vulkan pass).
void D3D9Renderer::drawOverlay(const QueuedPiece& q) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || q.overlay < 0 || size_t(q.overlay) >= overlays_.size()) return;
    PieceObjects* o = objectsOf(*q.piece);
    if (!o->ok) return;
    const TransporterOverlay& ov = overlays_[size_t(q.overlay)];
    const bool trns = ov.projection.w > 0.5f;
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    gamefx::Effect* effect = effects ? effects->effect(trns ? "TRTransporter.fx" : "TRTransporter2.fx") : nullptr;
    if (!effect) return;
    const gamefx::Technique* technique = effect->find(0, q.piece->palette.empty() ? 0 : 1, 0);
    if (!technique) return;
    endOpenEffect();
    if (!overlayStandIns_[0]) {
        const D3DCOLOR colours[3] = {D3DCOLOR_ARGB(255, 0, 0, 0), D3DCOLOR_ARGB(255, 128, 128, 128), D3DCOLOR_ARGB(0, 0, 0, 0)};
        for (int k = 0; k < 3; ++k)
            if (SUCCEEDED(d->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &overlayStandIns_[k], nullptr))) {
                D3DLOCKED_RECT r{};
                if (SUCCEEDED(overlayStandIns_[k]->LockRect(0, &r, nullptr, 0))) {
                    *static_cast<D3DCOLOR*>(r.pBits) = colours[k];
                    overlayStandIns_[k]->UnlockRect(0);
                }
            }
    }
    d3dx::ID3DXEffect* fx = effect->fx;
    fx->SetTechnique(technique->handle);
    const int p0 = int(ov.projection.x + 0.5f), p1 = int(ov.projection.y + 0.5f), p2 = int(ov.projection.z + 0.5f);
    if (d3dx::D3DXHANDLE h = named(fx, "ProjectionType")) fx->SetInt(h, trns ? p0 * 9 + p1 * 3 + p2 : p0 * 3 + p1);
    auto uvMatrix = [&](const char* name, const Vec4f& u, const Vec4f& v) {
        d3dx::D3DXHANDLE h = named(fx, name);
        if (!h) return;
        D3DMATRIX m{};
        m._11 = u.x, m._21 = u.y, m._31 = u.z, m._41 = u.w;
        m._12 = v.x, m._22 = v.y, m._32 = v.z, m._42 = v.w;
        m._33 = 1, m._44 = 1;
        fx->SetMatrix(h, &m);
    };
    uvMatrix("DiffMapUVTransform", ov.diffuseU, ov.diffuseV);
    uvMatrix("DetMapUVTransform", ov.detailU, ov.detailV);
    if (trns) uvMatrix("DecMapUVTransform", ov.decalU, ov.decalV);
    if (d3dx::D3DXHANDLE h = named(fx, "Anchor")) {
        const float a[4] = {ov.anchor.x, ov.anchor.y, ov.anchor.z, 1.0f};
        fx->SetFloatArray(h, a, 4);
    }
    if (d3dx::D3DXHANDLE h = named(fx, "TransporterColor")) {
        const float c[4] = {ov.colour.x, ov.colour.y, ov.colour.z, ov.colour.w};
        fx->SetFloatArray(h, c, 4);
    }
    auto tex = [](gpu::Texture* t, IDirect3DTexture9* standIn) -> IDirect3DBaseTexture9* {
        IDirect3DBaseTexture9* b = t ? gpu::d3d9::texture(t) : nullptr;
        return b ? b : standIn;
    };
    if (d3dx::D3DXHANDLE h = named(fx, "DiffuseTexture")) fx->SetTexture(h, tex(ov.diffuse, overlayStandIns_[0]));
    if (d3dx::D3DXHANDLE h = named(fx, "DetailTexture")) fx->SetTexture(h, tex(ov.detail, overlayStandIns_[1]));
    if (d3dx::D3DXHANDLE h = named(fx, "DecalTexture")) fx->SetTexture(h, tex(ov.decal, overlayStandIns_[2]));
    // The transforms, as drawQueued sets them (by semantic: World, WorldArray, WorldArrayPacked, InvWorld, WorldView).
    if (!q.palette.empty()) {
        const UINT count = UINT(std::min<size_t>(q.palette.size(), 30));
        D3DMATRIX array[30];
        Vec4f packed[30 * 3];
        for (UINT i = 0; i < count; ++i) {
            array[i] = d3dMatrix(q.palette[i]);
            packed[3 * i] = q.palette[i].row0;
            packed[3 * i + 1] = q.palette[i].row1;
            packed[3 * i + 2] = q.palette[i].row2;
        }
        if (d3dx::D3DXHANDLE h = semantic(fx, "WorldArray")) fx->SetMatrixArray(h, array, count);
        if (d3dx::D3DXHANDLE h = semantic(fx, "WorldArrayPacked")) fx->SetValue(h, packed, count * 3 * UINT(sizeof(Vec4f)));
    }
    const D3DMATRIX w = d3dMatrix(q.world), iw = d3dMatrix(affineInverse(q.world)), wv = d3dMatrix(multiply(view_, q.world));
    if (d3dx::D3DXHANDLE h = semantic(fx, "World")) fx->SetMatrix(h, &w);
    if (d3dx::D3DXHANDLE h = semantic(fx, "InvWorld")) fx->SetMatrix(h, &iw);
    if (d3dx::D3DXHANDLE h = semantic(fx, "WorldView")) fx->SetMatrix(h, &wv);
    UINT passes = 0;
    if (FAILED(fx->Begin(&passes, d3dx::FX_DONOTSAVESHADERSTATE))) return;
    for (UINT pass = 0; pass < passes; ++pass) {
        if (FAILED(fx->BeginPass(pass))) continue;
        d->SetVertexDeclaration(o->declaration);
        d->SetStreamSource(0, o->vertices, 0, q.piece->stride);
        d->SetIndices(o->indices);
        countDraw(o->triangles * 3);
        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, q.piece->vertexCount, 0, o->triangles);
        fx->EndPass();
    }
    fx->End();
    boundDeclaration_ = boundVertices_ = boundIndices_ = nullptr;
}

// The run's effect Begun by drawQueued, Ended (its render states put back) - at the end of a group or when the next piece needs another.
void D3D9Renderer::endOpenEffect() {
    if (!openFx_) return;
    if (openPass_ >= 0) openFx_->EndPass();
    openPass_ = -1;
    openFx_->End();
    openFx_ = nullptr;
    openTechnique_ = nullptr;
    openPasses_ = 0;
}

void D3D9Renderer::drawParticles(const std::vector<MeshVertex>& vertices, gpu::Texture* texture, uint32_t blendType, bool fog, bool sky) {
    if (shadowOnly_ || vertices.empty()) return;
    ParticleBatch batch;
    batch.first = uint32_t(in_.particleVertices.size());
    batch.count = uint32_t(vertices.size());
    batch.texture = texture;
    batch.blendType = blendType;
    batch.fog = fog;
    batch.sky = sky;
    // Consecutive quads of the same texture, blend, fog and phase share one draw.
    ParticleBatch* last = in_.particleBatches.empty() ? nullptr : &in_.particleBatches.back();
    if (last && last->texture == texture && last->blendType == blendType && last->fog == fog && last->sky == sky)
        last->count += batch.count;
    else
        in_.particleBatches.push_back(batch);
    in_.particleVertices.insert(in_.particleVertices.end(), vertices.begin(), vertices.end());
}

// The particle batches (the Vulkan renderer's recordParticles, the same result through the fixed-function pipeline): the game's
// PalParticleSystem pixel shader is texture x vertex colour with alpha x the vertex fog visibility (oFog, exp-squared from the fog
// start; FOGENABLE 0 in its passes), so the visibility goes into the vertex alpha here. Blend by tr::particleBlendType as the Vulkan
// pipelines: 0 additive (SRCALPHA / ONE), 3 reverse subtract (SRCALPHA / ONE, REVSUBTRACT), 1 multiply (ZERO / SRCCOLOR), others alpha
// blended (SRCALPHA / INVSRCALPHA); depth tested, no depth writes, no culling. Billboard sprites (TRSphBillboard / TRCylBillboard,
// SceneView::queueBillboards) come through here too, additive without fog. Sky systems: depth forced to the far plane (viewport
// MinZ = MaxZ = 1) and stencil EQUAL 255, i.e. only on the background, as the Sky phase draws (drawn after the whole Sky phase, not
// after each layer's own pieces as the Vulkan renderer does). UNVERIFIED against a game frame on this path.
namespace {

// scene.hlsl's psSoftParticle for Direct3D 9 (vs / ps_3_0, compiled from this source by D3DXCreateEffect): the particle quads as the
// fixed-function stage drew them (texture x vertex colour, the vertex colour alone without a texture) and faded over a tenth of the
// sprite's size (2 cm .. Soft.z) before the geometry behind - the G-buffer's depth (z / w) sampled; the hardware depth test is kept.
const char kSoftParticleEffect[] = R"FX(
float4 VP0, VP1, VP2, VP3;   // the raster view-projection, rows
float4 Soft;                 // x / y: depth = x + y / view depth; z the longest fade (m); w 1 = multiply blend
float4 Screen;               // xy: 1 / the target's size; z: 1 = textured
texture Tex; texture Depth;
sampler2D S = sampler_state { Texture = <Tex>; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = LINEAR; AddressU = WRAP; AddressV = WRAP; };
sampler2D D = sampler_state { Texture = <Depth>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
struct VO { float4 pos : POSITION; float4 colour : COLOR0; float2 uv : TEXCOORD0; float3 world : TEXCOORD1; float4 clip : TEXCOORD2; };
VO vsSoft(float3 p : POSITION, float4 colour : COLOR0, float2 uv : TEXCOORD0)
{
    VO o;
    const float4 h = float4(p, 1.0);
    o.clip = float4(dot(VP0, h), dot(VP1, h), dot(VP2, h), dot(VP3, h));
    o.pos = o.clip;
    o.colour = colour;
    o.uv = uv;
    o.world = p;
    return o;
}
float4 psSoft(VO i, float2 vpos : VPOS) : COLOR0
{
    const float3 wx = ddx(i.world), wy = ddy(i.world);
    const float2 ux = ddx(i.uv), uy = ddy(i.uv);
    const float size = sqrt(length(cross(wx, wy)) / max(abs(ux.x * uy.y - ux.y * uy.x), 1e-12));
    const float fadeDistance = clamp(0.1 * size, 0.02, Soft.z);
    float4 c = i.colour;
    if (Screen.z > 0.5)
        c *= tex2D(S, i.uv);
    const float scene = tex2D(D, (vpos + 0.5) * Screen.xy).r;
    const float sprite = i.clip.z / i.clip.w;
    const float sceneView = Soft.y / min(scene - Soft.x, -1e-7);
    const float spriteView = Soft.y / min(sprite - Soft.x, -1e-7);
    const float fade = saturate((sceneView - spriteView) / fadeDistance);
    if (Soft.w > 0.5)
        return float4(lerp(float3(1.0, 1.0, 1.0), c.rgb, fade), c.a);
    return float4(c.rgb, c.a * fade);   // every other particle blend takes SRCALPHA
}
technique Soft { pass P { VertexShader = compile vs_3_0 vsSoft(); PixelShader = compile ps_3_0 psSoft(); } }
)FX";

}  // namespace

void D3D9Renderer::drawParticleBatches(bool sky) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || particleBatches_.empty()) return;
    if (std::none_of(particleBatches_.begin(), particleBatches_.end(), [&](const ParticleBatch& b) { return b.sky == sky; })) return;
    IDirect3DStateBlock9* saved = nullptr;
    if (FAILED(d->CreateStateBlock(D3DSBT_ALL, &saved))) saved = nullptr;
    D3DVIEWPORT9 viewport = {};
    d->GetViewport(&viewport);
    if (sky) {
        D3DVIEWPORT9 farPlane = viewport;
        farPlane.MinZ = 1.0f;
        farPlane.MaxZ = 1.0f;
        d->SetViewport(&farPlane);
    }
    d->SetVertexShader(nullptr);
    d->SetPixelShader(nullptr);
    d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    const D3DMATRIX identity = d3dMatrix(identityMatrix());
    const D3DMATRIX projection = d3dMatrix(rasterViewProjection());
    d->SetTransform(D3DTS_WORLD, &identity);
    d->SetTransform(D3DTS_VIEW, &identity);
    d->SetTransform(D3DTS_PROJECTION, &projection);
    d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetRenderState(D3DRS_FOGENABLE, FALSE);
    d->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    d->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    d->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    d->SetRenderState(D3DRS_STENCILENABLE, sky ? TRUE : FALSE);
    if (sky) {
        d->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
        d->SetRenderState(D3DRS_STENCILREF, 255);
        d->SetRenderState(D3DRS_STENCILMASK, 0xff);
        d->SetRenderState(D3DRS_STENCILWRITEMASK, 0);
        d->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
        d->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
        d->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    }
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
    d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    d->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

    struct Vertex {
        float x, y, z;
        D3DCOLOR colour;
        float u, v;
    };
    std::vector<Vertex> vertices;
    const bool fogOn = lighting_.fog && lighting_.fogDensity > 0.0f;
    // Overdraw / complexity: the particle effect's RenderMode 2 / 3 technique (PalParticleSystem.fx: TROverdraw's constant-colour pixel
    // shaders and its pass states). OpenRasa's particles are expanded quads, not the effect's point-sprite vertices, so its vertex
    // shader is replaced by fixed-function transforms; every batch takes PalParticleSystem.fx's (the aligned / oriented systems' own
    // effects are not used - UNVERIFIED that their debug techniques are the same).
    d3dx::ID3DXEffect* debugFx = nullptr;
    if (pieceRenderMode_ == 2 || pieceRenderMode_ == 3) {
        gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
        gamefx::Effect* e = effects ? effects->effect("PalParticleSystem.fx") : nullptr;
        const gamefx::Technique* t = e ? e->find(pieceRenderMode_, 0) : nullptr;
        UINT passes = 0;
        if (!t || FAILED(e->fx->SetTechnique(t->handle)) || FAILED(e->fx->Begin(&passes, 0)) || passes == 0) {
            if (sky) d->SetViewport(&viewport);
            if (saved) {
                saved->Apply();
                saved->Release();
            }
            return;   // no such technique: not drawn (GetTechniqueByRenderMode's empty list)
        }
        debugFx = e->fx;
        debugFx->BeginPass(0);
        d->SetVertexShader(nullptr);
        d->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    }
    // OpenRasa's soft particles: the scene's batches through kSoftParticleEffect (its states left to the code below).
    d3dx::ID3DXEffect* softFx = nullptr;
    if (!sky && !debugFx && softDepth_ && !softFailed_) {
        if (!softFx_) {
            const d3dx::Library* x = d3dx::library();
            d3dx::ID3DXBuffer* errors = nullptr;
            if (!x || FAILED(x->CreateEffect(d, kSoftParticleEffect, UINT(sizeof kSoftParticleEffect - 1), nullptr, nullptr, 0, nullptr, &softFx_,
                                             &errors)) || !softFx_) {
                std::fprintf(stderr, "[d3d9] soft particles: their effect did not compile%s%s\n", errors ? ": " : "",
                             errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
                softFx_ = nullptr;
                softFailed_ = true;
            }
            if (errors) errors->Release();
            if (softFx_) std::fprintf(stderr, "[d3d9] soft particles: effect ready\n");
        }
        UINT passes = 0;
        if (softFx_ && SUCCEEDED(softFx_->SetTechnique(softFx_->GetTechniqueByName("Soft"))) &&
            SUCCEEDED(softFx_->Begin(&passes, d3dx::FX_DONOTSAVESTATE)) && passes > 0) {
            softFx = softFx_;
            softFx->BeginPass(0);
            auto named = [&](const char* name) { return softFx->GetParameterByName(nullptr, name); };
            const Mat4 vp = rasterViewProjection();
            const Vec4f rows[4] = {vp.row0, vp.row1, vp.row2, vp.row3};
            static const char* const rowNames[4] = {"VP0", "VP1", "VP2", "VP3"};
            for (int k = 0; k < 4; ++k) softFx->SetFloatArray(named(rowNames[k]), &rows[k].x, 4);
            // depth = a + b / view depth, from two points along the view (as VulkanRenderer's).
            const tr::Vec3 forward = normalized(tr::Vec3{view_.row2.x, view_.row2.y, view_.row2.z});
            auto clipOf = [&](float distance) {
                const float px = eye_.x + forward.x * distance, py = eye_.y + forward.y * distance, pz = eye_.z + forward.z * distance;
                return std::pair<float, float>(vp.row2.x * px + vp.row2.y * py + vp.row2.z * pz + vp.row2.w,
                                               vp.row3.x * px + vp.row3.y * py + vp.row3.z * pz + vp.row3.w);
            };
            const auto c1 = clipOf(1.0f), c2 = clipOf(2.0f);
            softA_ = (c2.first - c1.first) / (c2.second - c1.second);
            softB_ = c1.first - softA_ * c1.second;
            softFx->SetTexture(named("Depth"), softDepth_);
        }
    }
    for (const ParticleBatch& b : particleBatches_) {
        if (b.sky != sky || b.count < 3) continue;
        IDirect3DBaseTexture9* texture = b.texture ? gpu::d3d9::texture(b.texture) : nullptr;
        if (softFx) {
            auto named = [&](const char* name) { return softFx->GetParameterByName(nullptr, name); };
            softFx->SetTexture(named("Tex"), texture);
            const float soft[4] = {softA_, softB_, softFade_, b.blendType == 1 ? 1.0f : 0.0f};
            softFx->SetFloatArray(named("Soft"), soft, 4);
            const float screen[4] = {1.0f / float(viewport.Width), 1.0f / float(viewport.Height), texture ? 1.0f : 0.0f, 0};
            softFx->SetFloatArray(named("Screen"), screen, 4);
            softFx->CommitChanges();
        }
        d->SetTexture(0, texture);
        // No texture: the vertex colour alone (the Vulkan renderer's white texture).
        d->SetTextureStageState(0, D3DTSS_COLOROP, texture ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, texture ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
        const bool subtract = b.blendType == 3;
        if (debugFx) {
        } else if (b.blendType == 1) {
            d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO);
            d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
        } else {
            d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            d->SetRenderState(D3DRS_DESTBLEND, b.blendType == 0 || subtract ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
        }
        if (!debugFx) d->SetRenderState(D3DRS_BLENDOP, subtract ? D3DBLENDOP_REVSUBTRACT : D3DBLENDOP_ADD);
        vertices.resize(b.count);
        for (uint32_t i = 0; i < b.count; ++i) {
            const MeshVertex& m = particleVertices_[b.first + i];
            float alpha = float(m.colour >> 24);
            if (fogOn && b.fog) {
                const float dx = m.positionX - eye_.x, dy = m.positionY - eye_.y, dz = m.positionZ - eye_.z;
                const float x = std::max(std::sqrt(dx * dx + dy * dy + dz * dz) - lighting_.fogStart, 0.0f) * lighting_.fogDensity;
                alpha *= std::exp(-x * x);
            }
            // MeshVertex colours are packed red in the low byte; a D3DCOLOR has blue there.
            vertices[i] = Vertex{m.positionX, m.positionY, m.positionZ,
                                 D3DCOLOR_ARGB(uint32_t(alpha + 0.5f), m.colour & 0xff, (m.colour >> 8) & 0xff, (m.colour >> 16) & 0xff),
                                 m.texU, m.texV};
        }
        // DrawPrimitiveUP in pieces well under any device's MaxPrimitiveCount.
        const uint32_t triangles = b.count / 3;
        for (uint32_t t = 0; t < triangles; t += 0x8000)
            d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, std::min<uint32_t>(0x8000, triangles - t), &vertices[size_t(t) * 3], sizeof(Vertex));
    }
    if (debugFx) {
        debugFx->EndPass();
        debugFx->End();
    }
    if (softFx) {
        softFx->EndPass();
        softFx->End();
        d->SetVertexShader(nullptr);
        d->SetPixelShader(nullptr);
    }
    d->SetTexture(0, nullptr);
    if (sky) d->SetViewport(&viewport);
    if (saved) {
        saved->Apply();
        saved->Release();
    }
}

// ---- Deferred lighting ------------------------------------------------------------------------------------------------------------

bool D3D9Renderer::deferredActive() const {
    if (!deferred_ || deferredFailed_) return false;
    if (deferredCapable_ < 0) {
        // GraphicsUtil::ValidateViewForDeferredLighting / VisualQuality::IsDeferredLightingSupported: four simultaneous render targets and
        // the Shader Model 3 effects the light passes are compiled for. (The device test itself is not traced in detail - UNVERIFIED.)
        IDirect3DDevice9* d = gpu::d3d9::device(device_);
        D3DCAPS9 caps = {};
        deferredCapable_ = d && SUCCEEDED(d->GetDeviceCaps(&caps)) && caps.NumSimultaneousRTs >= 4 &&
                                   caps.PixelShaderVersion >= D3DPS_VERSION(3, 0) && caps.VertexShaderVersion >= D3DVS_VERSION(3, 0)
                               ? 1
                               : 0;
        if (!deferredCapable_) std::fprintf(stderr, "[d3d9] deferred lighting: the device cannot (needs 4 render targets and Shader Model 3)\n");
    }
    return deferredCapable_ == 1;
}

void D3D9Renderer::releaseDeferredTargets() {
    for (IDirect3DTexture9** t : {&bloomBase_, &bloomMid_, &bloomNow_, &bloomHalf_, &bloomHalfBlur_, &bloomQuarter_[0], &bloomQuarter_[1], &bloomEighth_[0],
                                  &bloomEighth_[1]})
        release(*t);
    if (bloomFx_) bloomFx_->Release();   // remade at the next bloom frame (its state blocks follow the device)
    if (softFx_) softFx_->Release();
    softFx_ = nullptr;
    bloomFx_ = nullptr;
    release(sunMap_);
    release(sunDepth_);
    sunMapSize_ = 0;
    for (IDirect3DTexture9*& t : gbuffer_) release(t);
    for (IDirect3DTexture9*& t : accumulation_) release(t);
    deferredWidth_ = deferredHeight_ = 0;
}

bool D3D9Renderer::ensureDeferredTargets() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d) return false;
    if (gbuffer_[0] && deferredWidth_ == width_ && deferredHeight_ == height_) return true;
    releaseDeferredTargets();
    static const D3DFORMAT formats[4] = {D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_R32F};
    bool ok = true;
    for (int k = 0; k < 4 && ok; ++k)
        ok = SUCCEEDED(d->CreateTexture(width_, height_, 1, D3DUSAGE_RENDERTARGET, formats[k], D3DPOOL_DEFAULT, &gbuffer_[k], nullptr));
    for (int k = 0; k < 2 && ok; ++k)
        ok = SUCCEEDED(d->CreateTexture(width_, height_, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A2R10G10B10, D3DPOOL_DEFAULT, &accumulation_[k], nullptr));
    if (ok && !quad_) {
        // s_quadVB (CreateHDRRenderTargets): (-1, 1, 0), (1, 1, 0), (-1, -1, 0), (1, -1, 0), a triangle strip.
        const float corners[12] = {-1, 1, 0, 1, 1, 0, -1, -1, 0, 1, -1, 0};
        void* p = nullptr;
        ok = SUCCEEDED(d->CreateVertexBuffer(sizeof corners, D3DUSAGE_WRITEONLY, D3DFVF_XYZ, D3DPOOL_MANAGED, &quad_, nullptr)) &&
             SUCCEEDED(quad_->Lock(0, sizeof corners, &p, 0));
        if (ok) {
            std::memcpy(p, corners, sizeof corners);
            quad_->Unlock();
        }
        const D3DVERTEXELEMENT9 elements[] = {{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                              {0xFF, 0, D3DDECLTYPE_UNUSED, 0, 0, 0}};
        ok = ok && SUCCEEDED(d->CreateVertexDeclaration(elements, &quadDeclaration_));
    }
    if (!ok) {
        std::fprintf(stderr, "[d3d9] deferred lighting: its render targets could not be made - fallback frames from now on\n");
        releaseDeferredTargets();
        deferredFailed_ = true;
        return false;
    }
    deferredWidth_ = width_;
    deferredHeight_ = height_;
    return true;
}

namespace {

// bloom.hlsl's passes for Direct3D 9 (vs_3_0 / ps_3_0), compiled from this source by D3DXCreateEffect. The quad (drawFullScreenQuad's,
// -1 .. 1) is moved half a target pixel up-left so each pixel samples its own texel centre.
const char kBloomEffect[] = R"FX(
float4 Texel;       // xy: 1 / the target's size; zw: 0.5 / the source's size (extract)
float4 Params;      // xy: the blur step in uv; z: strength
float4 InvVP0, InvVP1, InvVP2, InvVP3;   // clip -> world, rows
float4 Eye;
float4 FogColour;   // w: 1 = fog on
float4 FogRange;    // x: start, y: density
texture Tex0; texture Tex1; texture Tex2; texture Tex3; texture Tex4; texture Tex5;
sampler2D P0 = sampler_state { Texture = <Tex0>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D P1 = sampler_state { Texture = <Tex1>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D P2 = sampler_state { Texture = <Tex2>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D P3 = sampler_state { Texture = <Tex3>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D P4 = sampler_state { Texture = <Tex4>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D P5 = sampler_state { Texture = <Tex5>; MinFilter = POINT; MagFilter = POINT; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D L0 = sampler_state { Texture = <Tex0>; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D L1 = sampler_state { Texture = <Tex1>; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };
sampler2D L2 = sampler_state { Texture = <Tex2>; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE; AddressU = CLAMP; AddressV = CLAMP; };

struct VOut { float4 pos : POSITION; float2 uv : TEXCOORD0; };
VOut vsQuad(float3 p : POSITION)
{
    VOut o;
    o.pos = float4(p.x - Texel.x, p.y + Texel.y, 0.0, 1.0);
    o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    return o;
}

// One full-size pixel: P0 MRT_One (glow red in alpha), P1 MRT_Two (glow green / blue in y / z), P2 MRT_Four (depth z / w, 1 = nothing),
// P3 the frame before the additive pieces, P4 after them, P5 after the particles (bloom.hlsl's thresholds).
float3 bright(float3 added, float from, float full)
{
    added = max(added, 0.0);
    return added * saturate((max(added.r, max(added.g, added.b)) - from) / (full - from));
}
float3 standingOut(float3 added, float3 result, float over)
{
    added = max(added, 0.0);
    const float c = max(added.r, max(added.g, added.b)) - max(over, 0.1);
    return added * saturate((c - 0.05) / 0.25) * (1.0 - saturate((max(result.r, max(result.g, result.b)) - 0.7) / 0.25));
}
// A pixel's distance from the eye (depth 1, the background: 4000, bloom.hlsl BLOOM_FAR).
float distanceAt(float2 uv, float depth)
{
    if (depth >= 1.0)
        return 4000.0;
    const float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    const float4 w = float4(dot(InvVP0, clip), dot(InvVP1, clip), dot(InvVP2, clip), dot(InvVP3, clip));
    return length(Eye.xyz - w.xyz / w.w);
}
// The mean of the additive pieces' light on a ring of 8 samples 2 % of the height round uv, leaving out samples on something more
// than 0.3 m + 5 % nearer the eye than the surface at uv; all left out: own (bloom.hlsl additiveRing).
float additiveRing(float2 uv, float own)
{
    const float r = max(floor(0.02 / (Texel.w * 2.0)), 2.0);
    const float centre = distanceAt(uv, tex2Dlod(P2, float4(uv, 0.0, 0.0)).r);
    float sum = 0.0, count = 0.0;
    for (int k = 0; k < 8; ++k)
    {
        const float a = k * 0.785398163;
        const float2 q = uv + round(float2(cos(a), sin(a)) * r) * Texel.zw * 2.0;
        if (distanceAt(q, tex2Dlod(P2, float4(q, 0.0, 0.0)).r) >= centre * 0.95 - 0.3)
        {
            const float3 d = max(tex2Dlod(P4, float4(q, 0.0, 0.0)).rgb - tex2Dlod(P3, float4(q, 0.0, 0.0)).rgb, 0.0);
            sum += max(d.r, max(d.g, d.b));
            count += 1.0;
        }
    }
    return count > 0.0 ? sum / count : own;
}
// rgb the light, a the light (mean of its channels) x its distance (bloom.hlsl psBloomExtract).
float4 extractOne(float2 uv, float ring)
{
    const float3 mid = tex2D(P4, uv).rgb;
    float3 sum = standingOut(mid - tex2D(P3, uv).rgb, mid, ring) + bright(tex2D(P5, uv).rgb - mid, 0.5, 1.0);
    const float depth = tex2D(P2, uv).r;
    const float distance = distanceAt(uv, depth);
    if (depth < 1.0)
    {
        const float4 two = tex2D(P1, uv);
        const float3 glow = float3(tex2D(P0, uv).a, two.g, two.b);
        float visibility = 1.0;
        if (FogColour.w > 0.5)
        {
            const float x = max(distance - FogRange.x, 0.0) * FogRange.y;
            visibility = exp(-x * x);
        }
        sum += glow * visibility;
    }
    return float4(sum, (sum.r + sum.g + sum.b) * (1.0 / 3.0) * distance);
}
float4 psExtract(float2 uv : TEXCOORD0) : COLOR0
{
    const float2 o = Texel.zw;
    const float3 own = max(tex2D(P4, uv).rgb - tex2D(P3, uv).rgb, 0.0);
    const float ring = additiveRing(uv, max(own.r, max(own.g, own.b)));
    return (extractOne(uv + float2(-o.x, -o.y), ring) + extractOne(uv + float2(o.x, -o.y), ring) +
            extractOne(uv + float2(-o.x, o.y), ring) + extractOne(uv + float2(o.x, o.y), ring)) * 0.25;
}
float4 psDown(float2 uv : TEXCOORD0) : COLOR0 { return tex2D(L0, uv); }
float4 psBlur(float2 uv : TEXCOORD0) : COLOR0
{
    float4 c = tex2D(L0, uv) * 0.2270270270;
    c += (tex2D(L0, uv + Params.xy * 1.3846153846) + tex2D(L0, uv - Params.xy * 1.3846153846)) * 0.3162162162;
    c += (tex2D(L0, uv + Params.xy * 3.2307692308) + tex2D(L0, uv - Params.xy * 3.2307692308)) * 0.0702702703;
    return c;
}
// bloom.hlsl haloShown: none of a halo level on a pixel more than 0.3 m in front of the glow it holds (fully gone at 1.3 m).
float haloShown(float4 level, float distance)
{
    const float light = (level.r + level.g + level.b) * (1.0 / 3.0);
    if (light < 1e-4)
        return 1.0;
    return 1.0 - saturate((level.a / light - distance - 0.3) / 1.0);
}
// Three scales weighted 1 : 0.35 : 0.10 (trrender bloom.hlsl psBloomAdd, BLOOM_GAIN 1.0): L0 the half blur, L1 the quarter, L2 the eighth;
// with Params.w (16-bit float levels, which carry the glow's distance) the halos are held back from what stands in front of the glow -
// P3 the depth (MRT_Four).
float4 psAdd(float2 uv : TEXCOORD0) : COLOR0
{
    if (Eye.w > 1.5)
        return float4(tex2D(L0, uv).rgb * 4.0, 0.0);   // /dl_showbloomsource: the extract, unblurred, x 4 to be seen
    const float4 quarter = tex2D(L1, uv), eighth = tex2D(L2, uv);
    float quarterShown = 1.0, eighthShown = 1.0;
    if (Params.w > 0.5)
    {
        const float depth = tex2D(P3, uv).r;
        if (depth < 1.0)
        {
            const float distance = distanceAt(uv, depth);
            quarterShown = haloShown(quarter, distance);
            eighthShown = haloShown(eighth, distance);
        }
    }
    return float4((tex2D(L0, uv).rgb + quarter.rgb * (0.35 * quarterShown) + eighth.rgb * (0.10 * eighthShown)) * (1.0 * Params.z), 0.0);
}

#define STATES ZEnable = FALSE; ZWriteEnable = FALSE; StencilEnable = FALSE; AlphaTestEnable = FALSE; CullMode = NONE; FogEnable = FALSE; \
    SRGBWriteEnable = FALSE
technique Extract { pass P { VertexShader = compile vs_3_0 vsQuad(); PixelShader = compile ps_3_0 psExtract(); STATES; AlphaBlendEnable = FALSE; ColorWriteEnable = 15; } }
technique Down { pass P { VertexShader = compile vs_3_0 vsQuad(); PixelShader = compile ps_3_0 psDown(); STATES; AlphaBlendEnable = FALSE; ColorWriteEnable = 15; } }
technique Blur { pass P { VertexShader = compile vs_3_0 vsQuad(); PixelShader = compile ps_3_0 psBlur(); STATES; AlphaBlendEnable = FALSE; ColorWriteEnable = 15; } }
technique Add { pass P { VertexShader = compile vs_3_0 vsQuad(); PixelShader = compile ps_3_0 psAdd(); STATES; AlphaBlendEnable = TRUE;
    SrcBlend = ONE; DestBlend = ONE; BlendOp = ADD; SeparateAlphaBlendEnable = FALSE; ColorWriteEnable = 7; } }
)FX";

}  // namespace

bool D3D9Renderer::ensureBloom() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || bloomFailed_ || !quad_) return false;
    if (!bloomFx_) {
        const d3dx::Library* x = d3dx::library();
        d3dx::ID3DXBuffer* errors = nullptr;
        if (!x || FAILED(x->CreateEffect(d, kBloomEffect, UINT(sizeof kBloomEffect - 1), nullptr, nullptr, 0, nullptr, &bloomFx_, &errors)) || !bloomFx_) {
            std::fprintf(stderr, "[d3d9] bloom: its effect did not compile%s%s - no bloom\n", errors ? ": " : "",
                         errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
            if (errors) errors->Release();
            bloomFx_ = nullptr;
            bloomFailed_ = true;
            return false;
        }
        if (errors) errors->Release();
    }
    if (bloomHalf_) return true;
    const UINT hw = std::max(1u, width_ / 2), hh = std::max(1u, height_ / 2);
    const UINT qw = std::max(1u, hw / 2), qh = std::max(1u, hh / 2);
    const UINT ew = std::max(1u, qw / 2), eh = std::max(1u, qh / 2);
    auto make = [&](UINT w, UINT h, IDirect3DTexture9*& t, D3DFORMAT format = D3DFMT_A8R8G8B8) {
        return SUCCEEDED(d->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &t, nullptr));
    };
    bool ok = make(width_, height_, bloomBase_) && make(width_, height_, bloomMid_) && make(width_, height_, bloomNow_);
    // The levels in 16-bit float where the device renders to it (their alpha carries the glow's distance: the halos are held back from
    // what stands in front of it), else 8-bit as before.
    auto levels = [&](D3DFORMAT format) {
        bool all = make(hw, hh, bloomHalf_, format) && make(hw, hh, bloomHalfBlur_, format);
        for (int k = 0; k < 2 && all; ++k) all = make(qw, qh, bloomQuarter_[k], format) && make(ew, eh, bloomEighth_[k], format);
        if (!all)
            for (IDirect3DTexture9** t : {&bloomHalf_, &bloomHalfBlur_, &bloomQuarter_[0], &bloomQuarter_[1], &bloomEighth_[0], &bloomEighth_[1]})
                release(*t);
        return all;
    };
    bloomFloat_ = ok && levels(D3DFMT_A16B16G16R16F);
    if (ok && !bloomFloat_) ok = levels(D3DFMT_A8R8G8B8);
    if (!ok) {
        std::fprintf(stderr, "[d3d9] bloom: its render targets could not be made\n");
        for (IDirect3DTexture9** t : {&bloomBase_, &bloomMid_, &bloomNow_, &bloomHalf_, &bloomHalfBlur_, &bloomQuarter_[0], &bloomQuarter_[1], &bloomEighth_[0], &bloomEighth_[1]})
            release(*t);
        return false;
    }
    return true;
}

void D3D9Renderer::bloomCopy(IDirect3DTexture9* to) {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    IDirect3DSurface9* from = nullptr;
    IDirect3DSurface9* surface = nullptr;
    d->GetRenderTarget(0, &from);
    if (from && SUCCEEDED(to->GetSurfaceLevel(0, &surface))) d->StretchRect(from, nullptr, surface, nullptr, D3DTEXF_NONE);
    release(surface);
    release(from);
}

void D3D9Renderer::drawBloom() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    d3dx::ID3DXEffect* fx = bloomFx_;
    IDirect3DSurface9* frameTarget = nullptr;
    d->GetRenderTarget(0, &frameTarget);
    D3DVIEWPORT9 frameViewport{};
    d->GetViewport(&frameViewport);
    auto named = [&](const char* name) { return fx->GetParameterByName(nullptr, name); };
    const Mat4 inv = fullInverse(viewProjection_);
    const Vec4f rows[4] = {inv.row0, inv.row1, inv.row2, inv.row3};
    static const char* const rowNames[4] = {"InvVP0", "InvVP1", "InvVP2", "InvVP3"};
    for (int k = 0; k < 4; ++k) fx->SetFloatArray(named(rowNames[k]), &rows[k].x, 4);
    const float eye[4] = {eye_.x, eye_.y, eye_.z, float(bloomView_)};   // w: the debug view (psAdd)
    fx->SetFloatArray(named("Eye"), eye, 4);
    const float fog[4] = {lighting_.fogColour.x, lighting_.fogColour.y, lighting_.fogColour.z, lighting_.fog ? 1.0f : 0.0f};
    fx->SetFloatArray(named("FogColour"), fog, 4);
    const float range[4] = {lighting_.fogStart, lighting_.fogDensity, 0, 0};
    fx->SetFloatArray(named("FogRange"), range, 4);
    static const char* const texNames[6] = {"Tex0", "Tex1", "Tex2", "Tex3", "Tex4", "Tex5"};
    // One quad into target (w x h) with the technique, its textures and constants.
    auto run = [&](IDirect3DSurface9* target, UINT w, UINT h, const char* technique, IDirect3DTexture9* const* textures, int count,
                   const float texel[4], const float params[4]) {
        d->SetRenderTarget(0, target);
        const D3DVIEWPORT9 viewport{0, 0, w, h, 0.0f, 1.0f};
        d->SetViewport(&viewport);
        fx->SetTechnique(fx->GetTechniqueByName(technique));
        for (int k = 0; k < 6; ++k) fx->SetTexture(named(texNames[k]), k < count ? textures[k] : nullptr);
        fx->SetFloatArray(named("Texel"), texel, 4);
        fx->SetFloatArray(named("Params"), params, 4);
        UINT passes = 0;
        if (SUCCEEDED(fx->Begin(&passes, 0))) {
            if (SUCCEEDED(fx->BeginPass(0))) {
                drawFullScreenQuad();
                fx->EndPass();
            }
            fx->End();
        }
    };
    auto surfaceOf = [](IDirect3DTexture9* t) {
        IDirect3DSurface9* s = nullptr;
        t->GetSurfaceLevel(0, &s);
        return s;
    };
    const UINT hw = std::max(1u, width_ / 2), hh = std::max(1u, height_ / 2);
    const UINT qw = std::max(1u, hw / 2), qh = std::max(1u, hh / 2);
    const UINT ew = std::max(1u, qw / 2), eh = std::max(1u, qh / 2);
    const float none[4] = {0, 0, 0, 0};
    {
        IDirect3DTexture9* const sources[6] = {gbuffer_[0], gbuffer_[1], gbuffer_[3], bloomBase_, bloomMid_, bloomNow_};
        const float texel[4] = {1.0f / float(hw), 1.0f / float(hh), 0.5f / float(width_), 0.5f / float(height_)};
        IDirect3DSurface9* s = surfaceOf(bloomHalf_);
        run(s, hw, hh, "Extract", sources, 6, texel, none);
        release(s);
    }
    auto level = [&](IDirect3DTexture9* from, IDirect3DTexture9* const* to, UINT w, UINT h) {
        const float texel[4] = {1.0f / float(w), 1.0f / float(h), 0, 0};
        IDirect3DSurface9* s0 = surfaceOf(to[0]);
        IDirect3DSurface9* s1 = surfaceOf(to[1]);
        run(s0, w, h, "Down", &from, 1, texel, none);
        const float across[4] = {1.0f / float(w), 0, 0, 0}, down[4] = {0, 1.0f / float(h), 0, 0};
        run(s1, w, h, "Blur", &to[0], 1, texel, across);
        run(s0, w, h, "Blur", &to[1], 1, texel, down);
        release(s0);
        release(s1);
    };
    level(bloomHalf_, bloomQuarter_, qw, qh);
    level(bloomQuarter_[0], bloomEighth_, ew, eh);
    if (bloomView_ != 2) {   // the half level blurred in place (after the quarter was taken from it unblurred): the small scale
        const float texel[4] = {1.0f / float(hw), 1.0f / float(hh), 0, 0};
        const float across[4] = {1.0f / float(hw), 0, 0, 0}, down[4] = {0, 1.0f / float(hh), 0, 0};
        IDirect3DSurface9* sh = surfaceOf(bloomHalf_);
        IDirect3DSurface9* sb = surfaceOf(bloomHalfBlur_);
        run(sb, hw, hh, "Blur", &bloomHalf_, 1, texel, across);
        run(sh, hw, hh, "Blur", &bloomHalfBlur_, 1, texel, down);
        release(sh);
        release(sb);
    }
    {
        IDirect3DTexture9* const blurs[4] = {bloomHalf_, bloomQuarter_[0], bloomEighth_[0], gbuffer_[3]};
        const float texel[4] = {1.0f / float(frameViewport.Width), 1.0f / float(frameViewport.Height), 0, 0};
        const float params[4] = {0, 0, bloomView_ ? 4.0f * bloomStrength_ : bloomStrength_, bloomFloat_ ? 1.0f : 0.0f};
        if (bloomView_ != 0) {   // /dl_showbloom, /dl_showbloomsource: on black, x 4 to be seen
            d->SetRenderTarget(0, frameTarget);
            d->SetViewport(&frameViewport);
            d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
        }
        run(frameTarget, frameViewport.Width, frameViewport.Height, "Add", blurs, 4, texel, params);
    }
    d->SetRenderTarget(0, frameTarget);
    d->SetViewport(&frameViewport);
    release(frameTarget);
}


// The inputs every deferred light effect and the composite read (GraphicsUtil::SetEffectDeferredLightingParams /
// ...AccumulationParams): the G-buffer by semantic (MRT_One diffuse, MRT_Two glow / specular, MRT_Three normal, MRT_Four depth), the
// accumulation targets, HalfPixelSize (0.5 / the target size), LIGHT_MULTIPLIER / OO_LIGHT_MULTIPLIER (VisualQuality m_lightMultiplier,
// 5, and its inverse - the light buffer holds light x 0.2) and SpecularEnable (the Specular Lighting option).
void D3D9Renderer::setDeferredInputs(d3dx::ID3DXEffect* fx) {
    auto bySemantic = [&](const char* s) { return semantic(fx, s); };
    auto byName = [&](const char* s) { return named(fx, s); };
    static const char* const mrt[4] = {"MRT_One", "MRT_Two", "MRT_Three", "MRT_Four"};
    for (int k = 0; k < 4; ++k)
        if (d3dx::D3DXHANDLE h = bySemantic(mrt[k])) fx->SetTexture(h, gbuffer_[k]);
    if (d3dx::D3DXHANDLE h = bySemantic("AccumulationBuffer")) fx->SetTexture(h, accumulation_[0]);
    if (d3dx::D3DXHANDLE h = bySemantic("AccumulationBuffer2")) fx->SetTexture(h, lighting_.specular ? accumulation_[1] : nullptr);
    const float half[2] = {0.5f / float(width_), 0.5f / float(height_)};
    if (d3dx::D3DXHANDLE h = bySemantic("HalfPixelSize")) fx->SetFloatArray(h, half, 2);
    if (d3dx::D3DXHANDLE h = byName("AccumulationHalfPixelSize")) fx->SetFloatArray(h, half, 2);
    if (d3dx::D3DXHANDLE h = byName("LIGHT_MULTIPLIER")) fx->SetFloat(h, 5.0f);
    if (d3dx::D3DXHANDLE h = byName("OO_LIGHT_MULTIPLIER")) fx->SetFloat(h, 0.2f);
    if (d3dx::D3DXHANDLE h = bySemantic("SpecularEnable")) fx->SetInt(h, lighting_.specular ? 1 : 0);
}

void D3D9Renderer::drawFullScreenQuad() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    d->SetVertexDeclaration(quadDeclaration_);
    d->SetStreamSource(0, quad_, 0, 12);
    d->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2);
}

// One deferred effect drawn: its deferred technique, the common inputs, setup's parameters, every pass with draw (the effect's own
// passes set the blend, depth, stencil and culling states - the light volume passes CULL CW / ZFUNC GREATER / stencil NOTEQUAL 255 /
// ONE + ONE in the trace).
bool D3D9Renderer::runDeferredEffect(const char* name, const std::function<void(d3dx::ID3DXEffect*)>& setup, const std::function<void()>& draw) {
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    gamefx::Effect* effect = effects ? effects->effect(name) : nullptr;
    const gamefx::Technique* technique = effect ? effect->find(5, 0, 0) : nullptr;
    if (!technique) return false;
    d3dx::ID3DXEffect* fx = effect->fx;
    fx->SetTechnique(technique->handle);
    setDeferredInputs(fx);
    if (setup) setup(fx);
    UINT passes = 0;
    if (FAILED(fx->Begin(&passes, 0))) return false;
    for (UINT pass = 0; pass < passes; ++pass)
        if (SUCCEEDED(fx->BeginPass(pass))) {
            draw();
            fx->EndPass();
        }
    fx->End();
    return true;
}

// The light passes (DeferredLightingPhase::RenderPieceList): the sky's hemispheric light (TRHemiLight, LightImplHemispheric::
// SubmitGeometry: TopColor / BottomColor) and its directional lights (TRDirLight, LightImplDirectional::SubmitGeometry: LightColor,
// LightBackColor, LightDirection = the light's forward vector, the way it travels) as full-screen quads.
// Then the placed lights (drawPlacedLights); the sun light takes its shadow map (renderSunShadow) when drawn.
void D3D9Renderer::drawDeferredLights() {
    const auto quad = [this] { drawFullScreenQuad(); };
    auto colour = [this](d3dx::ID3DXEffect* fx, const char* name, const Vec4f& c) {
        const float v[4] = {c.x, c.y, c.z, 1.0f};
        if (d3dx::D3DXHANDLE h = named(fx, name)) fx->SetFloatArray(h, v, 4);
    };
    runDeferredEffect("TRHemiLight.fx", [&](d3dx::ID3DXEffect* fx) {
        colour(fx, "TopColor", lighting_.hemiTop);
        colour(fx, "BottomColor", lighting_.hemiBottom);
    }, quad);
    auto directional = [&](const tr::Vec3& towards, const Vec4f& front, const Vec4f& back, bool shadowed) {
        if (front.x + front.y + front.z + back.x + back.y + back.z <= 0.0f) return;
        runDeferredEffect("TRDirLight.fx", [&](d3dx::ID3DXEffect* fx) {
            const tr::Vec3 t = normalized(towards);
            const float travel[3] = {-t.x, -t.y, -t.z};
            if (d3dx::D3DXHANDLE h = named(fx, "LightDirection")) fx->SetFloatArray(h, travel, 3);
            colour(fx, "LightColor", front);
            colour(fx, "LightBackColor", back);
            // The sun's map (SetEffectShadows): g_ShadowViewProj, g_ShadowView, g_ShadowParams = (1 / size, 1, 400) (the trace's values),
            // g_ShadowOpacity = the sun's type-3 keys' ShadowOpacity, the map in Tex_ShadowMap2D.
            if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowMapTextureEnable")) fx->SetInt(h, shadowed ? 1 : 0);
            if (shadowed) {
                const D3DMATRIX vp = d3dMatrix(sunViewProjection_), v = d3dMatrix(sunView_);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowViewProj")) fx->SetMatrix(h, &vp);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowView")) fx->SetMatrix(h, &v);
                const float params[4] = {1.0f / float(sunMapSize_), 1.0f, shadowDepth, 0.0f};
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowParams")) fx->SetFloatArray(h, params, 4);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowOpacity")) fx->SetFloat(h, lighting_.shadowOpacity);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowSoftness")) fx->SetFloat(h, lighting_.shadowSoftness);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowMapTexture2D")) fx->SetTexture(h, sunMap_);
            }
        }, quad);
    };
    directional(lighting_.towardsLight, lighting_.sunFront, lighting_.sunBack, sunShadowReady_);
    for (int k = 0; k < lighting_.extraDirectionalCount; ++k)
        directional(lighting_.extraTowards[k], lighting_.extraFront[k], lighting_.extraBack[k], false);
    drawPlacedLights();
}

// The placed lights' volumes (LightVolume geometry: the light's transform with LightImpl*::BuildTransform's scale - point: the range
// uniformly, spot: (2 R tan(penumbra / 2), the same, R), plane: (Width, Length, Range), each at least 0.001; the light's rotation and
// position). Managed pool: they survive device resets.
bool D3D9Renderer::ensureLightVolumes() {
    if (volumeVertices_[0]) return true;
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d) return false;
    auto vb = [&](const float* data, UINT floats, IDirect3DVertexBuffer9*& out) {
        void* p = nullptr;
        const UINT bytes = floats * UINT(sizeof(float));
        if (FAILED(d->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &out, nullptr)) || FAILED(out->Lock(0, bytes, &p, 0))) return false;
        std::memcpy(p, data, bytes);
        out->Unlock();
        return true;
    };
    auto ib = [&](const uint16_t* data, UINT count, IDirect3DIndexBuffer9*& out) {
        void* p = nullptr;
        const UINT bytes = count * 2;
        if (FAILED(d->CreateIndexBuffer(bytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &out, nullptr)) || FAILED(out->Lock(0, bytes, &p, 0))) return false;
        std::memcpy(p, data, bytes);
        out->Unlock();
        return true;
    };
    const bool ok = vb(kSphereVertices, UINT(std::size(kSphereVertices)), volumeVertices_[0]) && ib(kSphereIndices, UINT(std::size(kSphereIndices)), volumeIndices_[0]) &&
                    vb(kConeVertices, UINT(std::size(kConeVertices)), volumeVertices_[1]) &&
                    vb(kBoxVertices, UINT(std::size(kBoxVertices)), volumeVertices_[2]) && ib(kBoxIndices, UINT(std::size(kBoxIndices)), volumeIndices_[2]);
    if (!ok)
        for (int k = 0; k < 3; ++k) {
            release(volumeVertices_[k]);
            release(volumeIndices_[k]);
        }
    return ok;
}

// The placed lights' passes (DeferredLightingPhase::RenderPieceList over its light volumes; SetEffectLight + LightImpl*::SubmitGeometry):
// TRPointLight / TRSpotLight / TRPlaneLight drawn over their volume - the passes cull front faces and test GREATER, so a pixel is lit
// where the scene lies inside the volume. Parameters: World = the volume's transform; Light2World = the light's frame (rotation and
// position); ProjToLightView = inverse(Light2World) x the inverse view-projection (s_invProjMatrix x the light's inverse transform);
// LightInvScale = 1 / the volume's scale; LightColor (x the intensity here, LightIntensity 1), LightRange, LightFalloff = (1 -
// FalloffPercent) x the range; spots LightCosCone / LightCosPenumbra (cos of the half angles) and LightProjDistance = 0.5 / tan(penumbra
// / 2); planes LightDimensions (Width / 2, Length / 2, Range), LightFalloffVec and LightBackColor. A frame's lights: the deferred
// frame's (RenderMode 1 or 2 - a RenderMode 0 light belongs to the fallback renderer). Globes and shadow maps: below.
void D3D9Renderer::drawPlacedLights() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    if (!d || lighting_.localCount <= 0 || !ensureLightVolumes()) return;
    for (int i = 0; i < lighting_.localCount && i < SceneLighting::maxLocalLights; ++i) {
        if (lighting_.localBackColour[i].w == 2.0f) continue;          // RenderMode 0: the fallback renderer's
        const Vec4f& position = lighting_.localPosition[i];
        const Vec4f& colour = lighting_.localColour[i];
        const Vec4f& spot = lighting_.localSpot[i];
        const Vec4f& inner = lighting_.localSpotInner[i];
        const Vec4f& r = lighting_.localRotation[i];
        const int kind = spot.w == -2.0f ? 0 : spot.w == -3.0f ? 2 : 1;   // 0 point, 1 spot, 2 plane
        const Mat4 frame = placementMatrix(tr::Vec3{position.x, position.y, position.z}, tr::Quat{r.x, r.y, r.z, r.w}, 1.0f);
        float range = position.w;
        tr::Vec3 scale{range, range, range};
        float cosPenumbra = 0, tanHalf = 0;
        if (kind == 1) {
            cosPenumbra = std::clamp(spot.w, -1.0f, 1.0f);
            tanHalf = std::tan(std::acos(cosPenumbra));
            scale = tr::Vec3{2.0f * tanHalf * range, 2.0f * tanHalf * range, range};
        } else if (kind == 2) {
            range = spot.z;
            scale = tr::Vec3{2.0f * spot.x, 2.0f * spot.y, spot.z};
        }
        scale = tr::Vec3{std::max(scale.x, 0.001f), std::max(scale.y, 0.001f), std::max(scale.z, 0.001f)};
        Mat4 world = frame;
        world.row0 = {frame.row0.x * scale.x, frame.row0.y * scale.y, frame.row0.z * scale.z, frame.row0.w};
        world.row1 = {frame.row1.x * scale.x, frame.row1.y * scale.y, frame.row1.z * scale.z, frame.row1.w};
        world.row2 = {frame.row2.x * scale.x, frame.row2.y * scale.y, frame.row2.z * scale.z, frame.row2.w};
        static const char* const effects[3] = {"TRPointLight.fx", "TRSpotLight.fx", "TRPlaneLight.fx"};
        runDeferredEffect(effects[kind], [&](d3dx::ID3DXEffect* fx) {
            auto setF = [&](const char* name, float v) {
                if (d3dx::D3DXHANDLE h = named(fx, name)) fx->SetFloat(h, v);
            };
            auto setV = [&](const char* name, const float* v, UINT n) {
                if (d3dx::D3DXHANDLE h = named(fx, name)) fx->SetFloatArray(h, v, n);
            };
            auto setM = [&](d3dx::D3DXHANDLE h, const Mat4& m) {
                if (!h) return;
                const D3DMATRIX dm = d3dMatrix(m);
                fx->SetMatrix(h, &dm);
            };
            setM(semantic(fx, "World"), world);
            setM(semantic(fx, "Light2World"), frame);
            setM(semantic(fx, "ProjToLightView"), multiply(affineInverse(frame), fullInverse(viewProjection_)));
            const float invScale[3] = {1.0f / scale.x, 1.0f / scale.y, 1.0f / scale.z};
            setV("LightInvScale", invScale, 3);
            const float c[4] = {colour.x, colour.y, colour.z, 1.0f};
            setV("LightColor", c, 4);
            setF("LightIntensity", 1.0f);
            // The globe (LightImpl*::SubmitGeometry: Use_Globe = a globe texture is set, Tex_Globe by name): a cube for point and plane
            // lights, a 2D map for spots (TRSpotLight's Tex_Globe is a 2D texture).
            gpu::Texture* globe = nullptr;
            if (kind == 1) {
                const int c = int(inner.w);
                if (c >= 1 && size_t(c) <= cookies_.size()) globe = cookies_[size_t(c - 1)];
            } else {
                const int c = int(inner.y);
                if (c >= 1 && size_t(c) <= globes_.size()) globe = globes_[size_t(c - 1)];
            }
            if (d3dx::D3DXHANDLE h = semantic(fx, "GlobeTextureEnable")) fx->SetInt(h, globe ? 1 : 0);
            if (d3dx::D3DXHANDLE h = semantic(fx, "GlobeTexture")) fx->SetTexture(h, globe ? gpu::d3d9::texture(globe) : nullptr);
            // Its shadow map (SetEffectShadows): Use_ShadowMap, the map (Tex_ShadowMap2D / Tex_ShadowMapCube), g_ShadowViewProj (2D maps),
            // g_ShadowView (a cube's: the +z face's view - the lookup's frame), g_ShadowParams = (1 / size, near, far), g_ShadowOpacity,
            // g_ShadowSoftness.
            const LocalMap* map = lightMap_[i];
            if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowMapTextureEnable")) fx->SetInt(h, map ? 1 : 0);
            setF("g_ShadowSoftness", 1.0f);
            if (map) {
                const int first = int(lighting_.localShadowBase[i].x + 0.5f) - 1;
                const Vec4f& sp = lighting_.localShadowParams[first];
                const D3DMATRIX vp = d3dMatrix(lighting_.localShadowMatrix[first]);
                const D3DMATRIX v = d3dMatrix(localShadowViewMatrix(i, map->cube ? 4 : 0));
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowViewProj")) fx->SetMatrix(h, &vp);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowView")) fx->SetMatrix(h, &v);
                const float params[4] = {1.0f / float(map->size), sp.x, sp.y, 0.0f};
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowParams")) fx->SetFloatArray(h, params, 4);
                if (d3dx::D3DXHANDLE h = semantic(fx, "ShadowOpacity")) fx->SetFloat(h, sp.z);
                setF("g_ShadowSoftness", sp.w);
                if (d3dx::D3DXHANDLE h = semantic(fx, map->cube ? "ShadowMapTextureCube" : "ShadowMapTexture2D"))
                    fx->SetTexture(h, map->texture);
            }
            if (kind == 2) {
                const float dims[3] = {spot.x, spot.y, spot.z};
                const float falloff[3] = {inner.x, inner.z, inner.w};
                setV("LightDimensions", dims, 3);
                setV("LightFalloffVec", falloff, 3);
                const Vec4f& b = lighting_.localBackColour[i];
                const float back[4] = {b.x, b.y, b.z, 1.0f};
                setV("LightBackColor", back, 4);
            } else {
                setF("LightRange", range);
                setF("LightFalloff", colour.w);
                if (kind == 1) {
                    setF("LightCosCone", inner.x);
                    setF("LightCosPenumbra", cosPenumbra);
                    setF("LightProjDistance", tanHalf > 0 ? 0.5f / tanHalf : 0.0f);
                }
            }
        }, [&] {
            if (kind == 1) {
                d->SetVertexDeclaration(quadDeclaration_);
                d->SetStreamSource(0, volumeVertices_[1], 0, 12);
                d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, UINT(std::size(kConeVertices) / 9));
            } else {
                const int v = kind == 0 ? 0 : 2;
                d->SetVertexDeclaration(quadDeclaration_);
                d->SetStreamSource(0, volumeVertices_[v], 0, 12);
                d->SetIndices(volumeIndices_[v]);
                const UINT vertices = UINT((v == 0 ? std::size(kSphereVertices) : std::size(kBoxVertices)) / 3);
                const UINT triangles = UINT((v == 0 ? std::size(kSphereIndices) : std::size(kBoxIndices)) / 3);
                d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, vertices, 0, triangles);
            }
        });
    }
}

void D3D9Renderer::releaseGlobes() {
    for (gpu::Texture* t : globes_) gpu::ReleaseTexture(device_, t);
    for (gpu::Texture* t : cookies_) gpu::ReleaseTexture(device_, t);
    globes_.clear();
    cookies_.clear();
}

void D3D9Renderer::setGlobeMaps(const std::vector<std::vector<tr::Rgba8>>& faces, uint32_t size) {
    waitIdle();   // a recording binds them
    for (gpu::Texture* t : globes_) gpu::ReleaseTexture(device_, t);
    globes_.clear();
    for (size_t k = 0; k + 6 <= faces.size(); k += 6)
        globes_.push_back(uploadRgbaCube(device_, std::vector<std::vector<tr::Rgba8>>(faces.begin() + std::ptrdiff_t(k), faces.begin() + std::ptrdiff_t(k + 6)), size));
}

void D3D9Renderer::setCookieMaps(const std::vector<std::vector<tr::Rgba8>>& layers, uint32_t size) {
    waitIdle();
    for (gpu::Texture* t : cookies_) gpu::ReleaseTexture(device_, t);
    cookies_.clear();
    for (const std::vector<tr::Rgba8>& layer : layers) cookies_.push_back(uploadRgbaTextureMipmapped(device_, layer, size, size));
}

// The sun's shadow map (DeferredLightingPhase::RenderGlobalShadowMap; tabula_rasa.7.trace, Alia Das at noon): after the G-buffer, an
// R32F target of the size the shadow-distance limit gives (2048 at ShadowDistance 100; ComputeShadowMapSize) with its own depth buffer,
// cleared to 0 / depth 1; the casters drawn with their shadow (RenderMode 1) techniques through the sun's view - orthographic, half
// width shadowExtent, 400 m deep, 300 m toward the sun from the point shadowAhead ahead of the camera (ComputeGlobalShadowMapParams; the
// Vulkan renderer's fit, the same matrix as the trace's) - the shared gViewProjectionMatrix / gViewMatrix set to it (the casters' pixel
// shaders write the distance along its axis); terrain with Terrain_ShadowMap (its holes cut by the base mask). Shadow casters: the bodies
// whose class casts (Renderer::setShadowCasting), including those only in the shadow (setShadowOnly).
bool D3D9Renderer::renderSunShadow() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    gamefx::GameEffects* effects = gamefx::GameEffects::get(device_);
    if (!d || !effects || !lighting_.sunShadows || lighting_.towardsLight.y <= 0.02f) return false;
    // The map's size (FUN_00808b70 with the limit: _ftol truncates, rounded to a multiple of 128, at most 2048) and width (0.035 m a texel).
    int s = int(lighting_.sunShadowLimit / 0.035f);
    s = (s + 64) >= 0 ? (s + 64) >> 7 : -((-(s + 64) + 127) >> 7);
    const uint32_t size = std::min(uint32_t(std::max(s, 1)) << 7, 2048u);
    if (sunMap_ && sunMapSize_ != size) {
        release(sunMap_);
        release(sunDepth_);
    }
    if (!sunMap_) {
        if (FAILED(d->CreateTexture(size, size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &sunMap_, nullptr)) ||
            FAILED(d->CreateDepthStencilSurface(size, size, D3DFMT_D24X8, D3DMULTISAMPLE_NONE, 0, TRUE, &sunDepth_, nullptr))) {
            release(sunMap_);
            release(sunDepth_);
            return false;
        }
        sunMapSize_ = size;
    }
    const float width = float(size) * 0.035f;
    const float extent = width * 0.5f;
    const float ahead = 28.0f * std::clamp((width - 15.0f) / 58.0f, 0.0f, 1.0f);
    const tr::Vec3 forward = scaled(normalized(lighting_.towardsLight), -1.0f);
    const tr::Vec3 right = normalized(cross(std::fabs(forward.y) > 0.99f ? tr::Vec3{0, 0, 1} : tr::Vec3{0, 1, 0}, forward));
    const tr::Vec3 up = cross(forward, right);
    const tr::Vec3 level{lighting_.cameraForward.x, 0, lighting_.cameraForward.z};
    const float levelLength = std::sqrt(level.x * level.x + level.z * level.z);
    const tr::Vec3 centre = levelLength > 1e-4f ? add(eye_, scaled(level, ahead / levelLength)) : eye_;
    const tr::Vec3 shadowEye = subtract(centre, scaled(forward, shadowUpSun));
    sunView_ = viewLH(shadowEye, right, up, forward);
    Mat4 ortho = identityMatrix();
    ortho.row0 = {1.0f / extent, 0, 0, 0};
    ortho.row1 = {0, 1.0f / extent, 0, 0};
    ortho.row2 = {0, 0, 1.0f / shadowDepth, 0};
    sunViewProjection_ = multiply(ortho, sunView_);

    IDirect3DSurface9* oldDepth = nullptr;
    d->GetDepthStencilSurface(&oldDepth);
    IDirect3DSurface9* target = nullptr;
    sunMap_->GetSurfaceLevel(0, &target);
    d->SetRenderTarget(0, target);
    for (DWORD k = 1; k < 4; ++k) d->SetRenderTarget(k, nullptr);
    d->SetDepthStencilSurface(sunDepth_);
    d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000, 1.0f, 0);
    // The casters' view: the shared view-projection, view and eye the casters' shaders read.
    const Mat4 savedViewProjection = viewProjection_, savedView = view_;
    const tr::Vec3 savedEye = eye_;
    viewProjection_ = sunViewProjection_;
    view_ = sunView_;
    eye_ = shadowEye;
    screenView_ = false;
    setFrameParameters();
    pieceRenderMode_ = 1;
    // The casters the shadow view sees (DeferredLightingPhase::RenderGlobalShadowMap gathers them with the shadow view, not the main
    // view's list): a bounding sphere reaching the map's square across the light. Along the light nothing is cut (the map's depth range
    // covers the scene above and below). Skinned pieces (their world is palette slot 0, the sphere is the bind pose's) and pieces
    // without a known sphere are always drawn. At ShadowDistance 0 the map is 640 texels, 22.4 m: on the XP VM the pass drew every
    // queued caster and terrain block, 6.8 ms of a 42 ms frame.
    auto inSquare = [&](const tr::Vec3& c, float r) {
        const float x = dot(subtract(c, shadowEye), right), y = dot(subtract(c, shadowEye), up);
        return std::fabs(x) <= extent + r && std::fabs(y) <= extent + r;
    };
    std::vector<const QueuedPiece*> casters;
    for (const QueuedPiece& q : pieces_) {
        if (!q.caster || !(q.phase == 0 || q.phase == 1)) continue;
        if (q.palette.empty()) {
            const PieceObjects* o = objectsOf(*q.piece);
            if (o->radius >= 0.0f) {
                const Mat4& w = q.world;
                const tr::Vec3 c{w.row0.x * o->centreX + w.row0.y * o->centreY + w.row0.z * o->centreZ + w.row0.w,
                                 w.row1.x * o->centreX + w.row1.y * o->centreY + w.row1.z * o->centreZ + w.row1.w,
                                 w.row2.x * o->centreX + w.row2.y * o->centreY + w.row2.z * o->centreZ + w.row2.w};
                auto axis = [](float a, float b, float c) { return std::sqrt(a * a + b * b + c * c); };
                const float scale = std::max({axis(w.row0.x, w.row1.x, w.row2.x), axis(w.row0.y, w.row1.y, w.row2.y),
                                              axis(w.row0.z, w.row1.z, w.row2.z)});
                if (!inSquare(c, o->radius * scale)) continue;
            }
        }
        casters.push_back(&q);
    }
    sortForRuns(casters);
    drawGroup(casters, nullptr, -1);
    sunShadowCull_ = [inSquare](const GpuMesh& block) {
        return block.radius <= 0.0f || inSquare(tr::Vec3{block.centreX, block.centreY, block.centreZ}, block.radius);
    };
    terrainShadow_ = true;
    drawTerrainBlocks();
    terrainShadow_ = false;
    sunShadowCull_ = nullptr;
    pieceRenderMode_ = 0;
    viewProjection_ = savedViewProjection;
    view_ = savedView;
    eye_ = savedEye;
    screenView_ = true;
    setFrameParameters();
    d->SetDepthStencilSurface(oldDepth);
    release(oldDepth);
    release(target);
    return true;
}

// ---- Placed-light shadow maps ------------------------------------------------------------------------------------------------------

void D3D9Renderer::drawGameLocalShadowCaster(const GamePiece& piece, const Mat4& world, uint32_t lightMask) {
    if (lightMask == 0) return;
    const size_t before = in_.pieces.size();
    const bool shadowOnly = shadowOnly_;
    shadowOnly_ = false;
    drawGamePiece(piece, world, 1.0f, Vec4f{0, 0, 0, 0}, nullptr);
    shadowOnly_ = shadowOnly;
    if (in_.pieces.size() == before) return;
    QueuedPiece q = std::move(in_.pieces.back());
    in_.pieces.pop_back();
    --queued_;
    q.localMask = lightMask;
    in_.localCasters.push_back(std::move(q));
}

void D3D9Renderer::drawLocalShadowCaster(const GpuMesh& mesh, const Mat4&, gpu::Texture*, float, bool terrain, bool, uint32_t lightMask) {
    if (terrain && lightMask != 0 && mesh.vertices && mesh.indices && !mesh.lines) in_.localTerrainCasters.push_back({mesh, lightMask});
}

void D3D9Renderer::releaseLocalShadows() {
    for (auto& m : localMaps_) release(m.second.texture);
    localMaps_.clear();
    for (auto& d : localDepths_) release(d.second);
    localDepths_.clear();
}

// A placed light's view of the scene for its map: the frame SceneView::lighting gives it (point: the six world-axis faces with the
// Direct3D cube face up vectors; spot / plane: the light's rotation's x / y / z axes, z the way it shines) at the light's position.
Mat4 D3D9Renderer::localShadowViewMatrix(int light, int face) const {
    const Vec4f& p = lighting_.localPosition[light];
    const tr::Vec3 position{p.x, p.y, p.z};
    if (lighting_.localSpot[light].w == -2.0f) {
        static const tr::Vec3 faces[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        static const tr::Vec3 ups[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
        const tr::Vec3 right = normalized(cross(ups[face], faces[face])), up = cross(faces[face], right);
        return viewLH(position, right, up, faces[face]);
    }
    const Vec4f& r = lighting_.localRotation[light];
    const Mat4 frame = rotationMatrix(tr::Quat{r.x, r.y, r.z, r.w});
    const tr::Vec3 right = normalized(tr::Vec3{frame.row0.x, frame.row1.x, frame.row2.x});
    const tr::Vec3 up = normalized(tr::Vec3{frame.row0.y, frame.row1.y, frame.row2.y});
    const tr::Vec3 forward = normalized(tr::Vec3{frame.row0.z, frame.row1.z, frame.row2.z});
    return viewLH(position, right, up, forward);
}

// The shadow lights' maps (DeferredLightingPhase::Render2DShadowMap / RenderCubeShadowMap; the firing-range and great-stairs traces): an
// R32F 2D map (spot: perspective over the penumbra, plane: orthographic) or cube (point: six 90-degree faces) of the size SceneView
// chose, cleared to 0 / depth 1, the light's casters drawn with their RenderMode 1 techniques through its view (the shared
// gViewProjectionMatrix / gViewMatrix / gWorldEyePos), terrain with Terrain_ShadowMap. A static light's map is kept and drawn again only
// when SceneView asks (localShadowRedraw; its maps are keyed by their place in SceneView's shadow layout), as the game draws a static
// light's map once.
void D3D9Renderer::renderLocalShadows() {
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    ++localShadowFrame_;
    if (!d || lighting_.localShadowCount <= 0) {
        localCasters_.clear();
        localTerrainCasters_.clear();
        evictLocalShadows();
        return;
    }
    IDirect3DSurface9* oldDepth = nullptr;
    d->GetDepthStencilSurface(&oldDepth);
    const Mat4 savedViewProjection = viewProjection_, savedView = view_;
    const tr::Vec3 savedEye = eye_;
    std::vector<QueuedPiece> savedPieces;
    std::vector<GpuMesh> savedBlocks, savedShadowBlocks;
    bool drew = false;
    for (int i = 0; i < lighting_.localCount && i < SceneLighting::maxLocalLights; ++i) {
        const Vec4f& base = lighting_.localShadowBase[i];
        if (base.x < 0.5f) continue;
        const int first = int(base.x + 0.5f) - 1, views = int(base.y + 0.5f), bit = int(base.z + 0.5f);
        if (first < 0 || first + views > SceneLighting::maxLocalShadows) continue;
        const bool cube = views == 6;
        const Vec4f& rect = lighting_.localShadowRect[first];
        const uint32_t size = uint32_t(rect.z + 0.5f);
        if (size == 0) continue;
        const uint64_t key = (uint64_t(uint32_t(rect.x)) << 40) | (uint64_t(uint32_t(rect.y)) << 20) | (uint64_t(size) << 1) | (cube ? 1u : 0u);
        LocalMap& map = localMaps_[key];
        map.used = true;
        map.lastUsed = localShadowFrame_;
        bool fresh = false;
        if (!map.texture) {
            HRESULT hr = cube ? d->CreateCubeTexture(size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT,
                                                     reinterpret_cast<IDirect3DCubeTexture9**>(&map.texture), nullptr)
                              : d->CreateTexture(size, size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT,
                                                 reinterpret_cast<IDirect3DTexture9**>(&map.texture), nullptr);
            if (FAILED(hr)) {
                map.texture = nullptr;
                continue;
            }
            fresh = true;
        }
        map.size = size;
        map.cube = cube;
        lightMap_[i] = &map;
        const bool redraw = fresh || ((lighting_.localShadowRedraw >> uint32_t(bit)) & 1u) != 0;
        if (!redraw) continue;
        IDirect3DSurface9*& depth = localDepths_[size];
        if (!depth && FAILED(d->CreateDepthStencilSurface(size, size, D3DFMT_D24X8, D3DMULTISAMPLE_NONE, 0, TRUE, &depth, nullptr))) {
            depth = nullptr;
            continue;
        }
        if (!drew) {
            // The pieces and terrain lists stand in for this light's casters while it is drawn.
            savedPieces.swap(pieces_);
            savedBlocks.swap(terrainBlocks_);
            savedShadowBlocks.swap(terrainShadowBlocks_);
            drew = true;
        }
        pieces_.clear();
        for (const QueuedPiece& q : localCasters_)
            if ((q.localMask >> uint32_t(bit)) & 1u) pieces_.push_back(q);
        terrainBlocks_.clear();
        for (const auto& t : localTerrainCasters_)
            if ((t.second >> uint32_t(bit)) & 1u) terrainBlocks_.push_back(t.first);
        for (int v = 0; v < views; ++v) {
            IDirect3DSurface9* target = nullptr;
            if (cube)
                static_cast<IDirect3DCubeTexture9*>(map.texture)->GetCubeMapSurface(D3DCUBEMAP_FACES(v), 0, &target);
            else
                static_cast<IDirect3DTexture9*>(map.texture)->GetSurfaceLevel(0, &target);
            if (!target) continue;
            d->SetRenderTarget(0, target);
            for (DWORD k = 1; k < 4; ++k) d->SetRenderTarget(k, nullptr);
            d->SetDepthStencilSurface(depth);
            d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000, 1.0f, 0);
            viewProjection_ = lighting_.localShadowMatrix[first + v];
            view_ = localShadowViewMatrix(i, v);
            eye_ = tr::Vec3{lighting_.localPosition[i].x, lighting_.localPosition[i].y, lighting_.localPosition[i].z};
            screenView_ = false;
            setFrameParameters();
            pieceRenderMode_ = 1;
            std::vector<const QueuedPiece*> group;
            for (const QueuedPiece& q : pieces_) group.push_back(&q);
            drawGroup(group, nullptr, -1);
            pieceRenderMode_ = 0;
            terrainShadow_ = true;
            drawTerrainBlocks();
            terrainShadow_ = false;
            release(target);
        }
    }
    if (drew) {
        pieces_.swap(savedPieces);
        terrainBlocks_.swap(savedBlocks);
        terrainShadowBlocks_.swap(savedShadowBlocks);
        viewProjection_ = savedViewProjection;
        view_ = savedView;
        eye_ = savedEye;
        screenView_ = true;
        setFrameParameters();
    }
    d->SetDepthStencilSurface(oldDepth);
    release(oldDepth);
    localCasters_.clear();
    localTerrainCasters_.clear();
    ++localShadowPasses_;
    evictLocalShadows();
}

// Placed-light shadow maps are keyed by their place in SceneView's layout, which moves on as lights come and go, so the set only grows.
// A safety cap for the XP build's 2 GB of address space: over 48 MB in all, the least recently used maps not used this frame are
// released. Measured 2026-11-18 (Alia Das, Bootcamp's firing range and back): at most 30 maps, 5 MB - the cap is not reached in normal
// play. SceneView keeps drawn maps in its own cache and would not draw a released one again, so the pass counter is put back to 0, which
// makes it forget its cache and draw every shadow light's map again (as after a lost device) - a one-frame cost, which is why idle maps
// are not released on age. Not the game's: it keeps a static light's map for the light's lifetime.
void D3D9Renderer::evictLocalShadows() {
    // The game keeps a map per shadow-casting light while the light exists and gives shadows to at most 12 lights at a time; this
    // cache also holds maps of lights no longer chosen. 16 MB (48 before 2026-11-19): video memory is what runs out first on small cards
    // (VMware's XP driver: 128 MB, the game's own recommended minimum) - an evicted static map is simply drawn again when its light
    // is chosen again.
    constexpr int64_t budget = 16ll << 20;
    int64_t total = 0;
    for (const auto& m : localMaps_) total += m.second.bytes();
    if (total <= budget) return;
    bool evicted = false;
    while (total > budget) {
        auto oldest = localMaps_.end();
        for (auto it = localMaps_.begin(); it != localMaps_.end(); ++it)
            if (it->second.lastUsed < localShadowFrame_ && (oldest == localMaps_.end() || it->second.lastUsed < oldest->second.lastUsed))
                oldest = it;
        if (oldest == localMaps_.end()) break;       // every map is in use this frame
        total -= oldest->second.bytes();
        release(oldest->second.texture);
        localMaps_.erase(oldest);
        evicted = true;
    }
    if (evicted) {
        if (memLog())
            std::fprintf(stderr, "[d3d9 mem] placed-light shadow maps released, %d kept (%lld MB)\n", int(localMaps_.size()), (long long)(total >> 20));
        localShadowPasses_ = 0;       // released maps were not used this frame: lightMap_ points only at kept ones
    }
}

// TRHDRComposite (DeferredLightingPhase::FinishHDR): albedo x light x LIGHT_MULTIPLIER + glow + specular, fogged, into the frame's target.
void D3D9Renderer::drawComposite() {
    runDeferredEffect("TRHDRComposite.fx", nullptr, [this] { drawFullScreenQuad(); });
}

void D3D9Renderer::draw(const GpuMesh&, const Mat4&, const Vec4f&, bool, gpu::Texture*, bool, const Vec4f&, gpu::Texture*, bool, float,
                        gpu::Texture*, gpu::Texture*, bool, const TrMaterial*, bool, gpu::Texture*) {
    ++queued_;
}

// The queued frame (in_) becomes the one the recording reads (the members); in_ keeps the old one's storage for the next frame.
void D3D9Renderer::takeQueuedFrame() {
    std::swap(pieces_, in_.pieces);
    std::swap(terrainBlocks_, in_.terrainBlocks);
    std::swap(terrainShadowBlocks_, in_.terrainShadowBlocks);
    std::swap(localCasters_, in_.localCasters);
    std::swap(localTerrainCasters_, in_.localTerrainCasters);
    std::swap(particleVertices_, in_.particleVertices);
    std::swap(particleBatches_, in_.particleBatches);
    std::swap(overlays_, in_.overlays);
    std::swap(prepare_, in_.prepare);
    lighting_ = in_.lighting;
    viewProjection_ = in_.viewProjection;
    view_ = in_.view;
    eye_ = in_.eye;
    cameraEye_ = in_.cameraEye;
    environment_ = in_.environment;
    terrainNormalGlowSpec_ = in_.terrainNormalGlowSpec;
    bloomStrength_ = bloomWanted_;
    bloomView_ = bloomViewWanted_;
    softFade_ = softWanted_;
    // The recording thread is idle here: the effects' state manager takes the anisotropy for the frame about to be recorded.
    if (anisotropy_ != anisotropyApplied_) {
        anisotropyApplied_ = anisotropy_;
        if (gamefx::GameEffects* effects = gamefx::GameEffects::get(device_)) effects->setAnisotropy(anisotropy_);
    }
}

// The recording thread finished (main thread): what changes the renderer's lasting state waits for it.
void D3D9Renderer::waitIdle() {
    if (!worker_) return;
    std::unique_lock<std::mutex> lock(workerMutex_);
    workerDone_.wait(lock, [this] { return !workerBusy_; });
}

void D3D9Renderer::record(gpu::CommandBuffer*) {
    waitIdle();
    takeQueuedFrame();
    recordFrame();
}

void D3D9Renderer::recordFrame() {
    if (!colour_) return;
    gpu::CommandBuffer* commands = gpu::AcquireCommandBuffer(device_);
    gpu::ColorTargetInfo colour = {};
    colour.texture = colour_;
    colour.clear_color = lighting_.clearColour;
    // Overdraw / complexity (render mode 2 / 3): cleared black. The overdraw techniques add (ONE / ONE, no depth test - the passes'
    // states read at run time) a colour whose blue is 0.01 per layer and PalUIDebug.fx's thresholds count from 0, so over the fog colour
    // every pixel read as overdrawn. The game's main view clear in these modes is NOT traced (gfxView's default clear colour is white,
    // 2007 build gfxView::gfxView) - UNVERIFIED.
    if (lighting_.debugRenderMode == 2 || lighting_.debugRenderMode == 3) colour.clear_color = SDL_FColor{0, 0, 0, 1};
    colour.load_op = gpu::LOADOP_CLEAR;
    colour.store_op = gpu::STOREOP_STORE;
    gpu::DepthStencilTargetInfo depth = {};
    depth.texture = depth_;
    depth.clear_depth = 1.0f;
    depth.load_op = gpu::LOADOP_CLEAR;
    depth.store_op = gpu::STOREOP_STORE;
    depth.stencil_load_op = gpu::LOADOP_CLEAR;
    depth.clear_stencil = 255;   // the Sky phase draws where the stencil is still 255 (see drawPieces)
    {
        static const auto start = std::chrono::steady_clock::now();
        time_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }
    gpu::RenderPass* pass = gpu::BeginRenderPass(commands, &colour, 1, &depth);
    // Hardware FSAA (forward frames only - with deferred lighting the option is supersampling, done by the caller's scaled view): the
    // pass drawn into multisampled surfaces, cleared as the targets were, then resolved into colour_.
    IDirect3DDevice9* d = gpu::d3d9::device(device_);
    const uint32_t samples = requestedSamples_;
    bool multisampled = false;
    if (d && samples > 1 && !deferredActive()) {
        if (!msColour_ || msSamples_ != samples || msWidth_ != width_ || msHeight_ != height_) {
            releaseMultisample();
            const D3DMULTISAMPLE_TYPE type = D3DMULTISAMPLE_TYPE(samples);
            if (FAILED(d->CreateRenderTarget(width_, height_, D3DFMT_A8R8G8B8, type, 0, FALSE, &msColour_, nullptr)) ||
                FAILED(d->CreateDepthStencilSurface(width_, height_, D3DFMT_D24S8, type, 0, TRUE, &msDepth_, nullptr)))
                releaseMultisample();
            else
                msSamples_ = samples, msWidth_ = width_, msHeight_ = height_;
        }
        if (msColour_ && msDepth_) {
            d->SetRenderTarget(0, msColour_);
            d->SetDepthStencilSurface(msDepth_);
            auto byte = [](float v) { return DWORD(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            const SDL_FColor c = colour.clear_color;
            d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, D3DCOLOR_ARGB(byte(c.a), byte(c.r), byte(c.g), byte(c.b)),
                     1.0f, 255);
            multisampled = true;
        }
    } else if (msColour_ && samples <= 1) {
        releaseMultisample();
    }
    drawPieces();
    if (multisampled) {
        IDirect3DSurface9* resolved = gpu::d3d9::surface(colour_);
        if (resolved) d->StretchRect(msColour_, nullptr, resolved, nullptr, D3DTEXF_NONE);
        release(resolved);
    }
    gpu::EndRenderPass(pass);
    const auto submitStart = std::chrono::steady_clock::now();
    gpu::SubmitCommandBuffer(commands);
    recordMs[4] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitStart).count();
    // Pieces that may come into view soon (prepareGamePiece): their objects - buffers, declaration, material values, textures - made
    // now, 2 ms' worth a frame. Made at their first draw, a turn round brought hundreds into one frame (the XP build: 30 - 40 ms, running
    // and turning round, 2026-12-22); the game builds a body's graphics objects when the body is created (the static grid's creates, a few a frame).
    const auto prepareStart = std::chrono::steady_clock::now();
    for (const GamePiece* piece : prepare_) {
        if (piece->gpu) continue;
        objectsOf(*piece);
        if (std::chrono::steady_clock::now() - prepareStart > std::chrono::milliseconds(2)) break;
    }
    ++frames_;
}

std::unique_ptr<Renderer> createRenderer(gpu::Device* device) { return std::make_unique<D3D9Renderer>(device); }
void D3D9Renderer::releaseMultisample() {
    release(msColour_);
    release(msDepth_);
    msSamples_ = msWidth_ = msHeight_ = 0;
}

// gfxAdapter::FillModeInfo (0x00677620): the multisample types 2 .. 16 the device takes for both the colour and the depth format
// (CheckDeviceMultiSampleType, windowed - the back buffer's format and this renderer's colour / depth targets).
std::vector<uint32_t> rendererSupportedSampleCounts(gpu::Device* device) {
    std::vector<uint32_t> out;
    IDirect3DDevice9* d = gpu::d3d9::device(device);
    IDirect3D9* d3d = nullptr;
    if (!d || FAILED(d->GetDirect3D(&d3d)) || !d3d) return out;
    D3DDEVICE_CREATION_PARAMETERS cp{};
    d->GetCreationParameters(&cp);
    for (UINT k = 2; k <= 16; ++k) {
        DWORD q1 = 0, q2 = 0;
        if (SUCCEEDED(d3d->CheckDeviceMultiSampleType(cp.AdapterOrdinal, cp.DeviceType, D3DFMT_A8R8G8B8, TRUE, D3DMULTISAMPLE_TYPE(k), &q1)) &&
            SUCCEEDED(d3d->CheckDeviceMultiSampleType(cp.AdapterOrdinal, cp.DeviceType, D3DFMT_D24S8, TRUE, D3DMULTISAMPLE_TYPE(k), &q2)))
            out.push_back(k);
    }
    d3d->Release();
    return out;
}

void D3D9Renderer::recordAsync() {
    if (!worker_) worker_ = std::make_unique<std::thread>([this] { workerLoop(); });
    waitIdle();
    takeQueuedFrame();
    std::lock_guard<std::mutex> lock(workerMutex_);
    workerBusy_ = true;
    workerWake_.notify_one();
}

void D3D9Renderer::waitRecord() {
    if (!worker_) return;
    std::unique_lock<std::mutex> lock(workerMutex_);
    workerDone_.wait(lock, [this] { return !workerBusy_; });
    addFrameStats(workerStats_);
    workerStats_ = FrameStats();
    if (workerError_) std::rethrow_exception(std::exchange(workerError_, nullptr));
}

void D3D9Renderer::workerLoop() {
    setThreadFrameStats(&workerStats_);
    std::unique_lock<std::mutex> lock(workerMutex_);
    for (;;) {
        workerWake_.wait(lock, [this] { return workerBusy_ || workerStop_; });
        if (workerStop_) return;
        lock.unlock();
        std::exception_ptr error;
        try {
            recordFrame();   // the frame recordAsync took
        } catch (...) {
            error = std::current_exception();   // rethrown on the caller's thread by waitRecord
        }
        lock.lock();
        workerError_ = error;
        workerBusy_ = false;
        workerDone_.notify_all();
    }
}

std::unordered_map<d3dx::ID3DXEffect*, D3D9Renderer::EffectValues>& D3D9Renderer::valueCache() {
    static std::unordered_map<d3dx::ID3DXEffect*, EffectValues> cache;
    return cache;
}
