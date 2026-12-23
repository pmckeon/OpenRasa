// GpuD3D9.cpp - Gpu.h (the resource half of OpenRasa's GPU layer) on Direct3D 9, for the d3d9 build (32-bit Windows, XP).
//
// Direct3D 9 has no command buffers: every call takes effect on the device at once, in call order - which is the order the Vulkan
// layer's submissions keep too, so the engine's code behaves the same. Copy passes lock and copy, a render pass sets its render
// targets and clears them, a blit is StretchRect, and submitting the command buffer that acquired the swapchain image presents it.
//
// Textures: sampled ones live in the MANAGED pool (they survive a device reset); render and depth targets in the DEFAULT pool, recreated
// (contents lost) when the device is reset - on a window size or present mode change. D3D9 has no texture arrays: a 2D array is one D3D9
// texture per layer, a cube array one cube texture per 6 layers. RGBA8 is stored as A8R8G8B8 with red and blue swapped (see GpuD3D9.h).
// Storage buffers have no D3D9 equivalent and stay in system memory. The device is created multithreaded and every call here takes the
// layer's lock, so resources may be made and uploaded from any thread, as with the Vulkan layer.
#include "GpuD3D9.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace gpu {

namespace {

thread_local std::string lastError;

void setError(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    lastError = text;
    // Logged as well (the first 200): a failed creation on a driver that runs out of memory is otherwise silent.
    static std::atomic<int> logged{0};
    if (logged++ < 200) std::fprintf(stderr, "[d3d9 error] %s\n", text);
}

constexpr D3DFORMAT kIntz = D3DFORMAT(MAKEFOURCC('I', 'N', 'T', 'Z'));   // a depth texture the pixel shaders can sample (vendor format)

struct FormatInfo {
    D3DFORMAT format;
    uint32_t blockBytes;     // bytes per pixel, or per 4 x 4 block for the compressed formats
    bool compressed;
    bool depth;
    bool swapRedBlue;
};

FormatInfo formatInfo(TextureFormat f) {
    switch (f) {
    case TEXTUREFORMAT_A8_UNORM: return {D3DFMT_A8, 1, false, false, false};
    case TEXTUREFORMAT_R8_UNORM: return {D3DFMT_L8, 1, false, false, false};
    case TEXTUREFORMAT_R8G8_UNORM: return {D3DFMT_A8L8, 2, false, false, false};
    case TEXTUREFORMAT_R8G8B8A8_UNORM:
    case TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB: return {D3DFMT_A8R8G8B8, 4, false, false, true};
    case TEXTUREFORMAT_R16_UNORM: return {D3DFMT_L16, 2, false, false, false};
    case TEXTUREFORMAT_R16G16_UNORM: return {D3DFMT_G16R16, 4, false, false, false};
    case TEXTUREFORMAT_R16G16B16A16_UNORM: return {D3DFMT_A16B16G16R16, 8, false, false, false};
    case TEXTUREFORMAT_R10G10B10A2_UNORM: return {D3DFMT_A2B10G10R10, 4, false, false, false};
    case TEXTUREFORMAT_B5G6R5_UNORM: return {D3DFMT_R5G6B5, 2, false, false, false};
    case TEXTUREFORMAT_B5G5R5A1_UNORM: return {D3DFMT_A1R5G5B5, 2, false, false, false};
    case TEXTUREFORMAT_B4G4R4A4_UNORM: return {D3DFMT_A4R4G4B4, 2, false, false, false};
    case TEXTUREFORMAT_B8G8R8A8_UNORM:
    case TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB: return {D3DFMT_A8R8G8B8, 4, false, false, false};
    case TEXTUREFORMAT_BC1_RGBA_UNORM: return {D3DFMT_DXT1, 8, true, false, false};
    case TEXTUREFORMAT_BC2_RGBA_UNORM: return {D3DFMT_DXT3, 16, true, false, false};
    case TEXTUREFORMAT_BC3_RGBA_UNORM: return {D3DFMT_DXT5, 16, true, false, false};
    case TEXTUREFORMAT_R16G16B16A16_FLOAT: return {D3DFMT_A16B16G16R16F, 8, false, false, false};
    case TEXTUREFORMAT_R32_FLOAT: return {D3DFMT_R32F, 4, false, false, false};
    case TEXTUREFORMAT_R32G32B32A32_FLOAT: return {D3DFMT_A32B32G32R32F, 16, false, false, false};
    case TEXTUREFORMAT_D16_UNORM: return {D3DFMT_D16, 2, false, true, false};
    case TEXTUREFORMAT_D24_UNORM:
    case TEXTUREFORMAT_D32_FLOAT: return {D3DFMT_D24X8, 4, false, true, false};   // D3D9 has no widely supported float depth buffer
    case TEXTUREFORMAT_D24_UNORM_S8_UINT:
    case TEXTUREFORMAT_D32_FLOAT_S8_UINT: return {D3DFMT_D24S8, 4, false, true, false};
    default: return {D3DFMT_UNKNOWN, 0, false, false, false};
    }
}

uint32_t mipSize(uint32_t size, uint32_t level) { return std::max(1u, size >> level); }

// Bytes of one row of pixels (of 4-pixel-high block rows for compressed formats) and the number of such rows.
uint32_t rowBytes(const FormatInfo& f, uint32_t width) { return f.compressed ? ((width + 3) / 4) * f.blockBytes : width * f.blockBytes; }
uint32_t rowCount(const FormatInfo& f, uint32_t height) { return f.compressed ? (height + 3) / 4 : height; }

void copyRows(uint8_t* to, uint32_t toPitch, const uint8_t* from, uint32_t fromPitch, uint32_t bytes, uint32_t rows, bool swapRedBlue) {
    for (uint32_t y = 0; y < rows; ++y) {
        uint8_t* t = to + size_t(y) * toPitch;
        const uint8_t* s = from + size_t(y) * fromPitch;
        if (!swapRedBlue) {
            std::memcpy(t, s, bytes);
            continue;
        }
        for (uint32_t x = 0; x + 3 < bytes; x += 4) {
            t[x] = s[x + 2];
            t[x + 1] = s[x + 1];
            t[x + 2] = s[x];
            t[x + 3] = s[x + 3];
        }
    }
}

}  // namespace

struct Texture {
    Device* device = nullptr;
    TextureCreateInfo info{};
    FormatInfo format{};
    bool target = false;                     // render or depth target: DEFAULT pool, recreated on reset
    bool swapchain = false;                  // the swapchain image (the back buffer)
    std::vector<IDirect3DBaseTexture9*> textures;   // one, or one per array layer / per cube of a cube array
    IDirect3DSurface9* surface = nullptr;    // a depth target without a sampleable format, or the back buffer
};

// What the layer holds (a diagnostic, memoryStats): bytes of live textures (estimated from size, format and levels), vertex / index
// buffers, storage buffers and transfer buffers.
std::atomic<int64_t> statBuffers{0}, statTextures{0}, statTextureBytes{0}, statTargetBytes{0}, statBufferBytes{0}, statCpuBytes{0}, statTransferBytes{0};

int64_t textureBytes(const TextureCreateInfo& i, const FormatInfo& f) {
    int64_t total = 0;
    uint32_t w = i.width, h = i.height, dd = i.type == TEXTURETYPE_3D ? i.layer_count_or_depth : 1;
    const int64_t layers = i.type == TEXTURETYPE_CUBE ? 6 : i.type == TEXTURETYPE_CUBE_ARRAY ? 6 * int64_t(i.layer_count_or_depth)
                         : i.type == TEXTURETYPE_2D_ARRAY ? int64_t(i.layer_count_or_depth) : 1;
    for (uint32_t level = 0; level < std::max(1u, i.num_levels); ++level) {
        const int64_t pixels = f.compressed ? int64_t((std::max(w, 1u) + 3) / 4) * ((std::max(h, 1u) + 3) / 4) : int64_t(std::max(w, 1u)) * std::max(h, 1u);
        total += pixels * f.blockBytes * std::max(dd, 1u);
        w >>= 1;
        h >>= 1;
        dd >>= 1;
    }
    return total * layers;
}

struct Buffer {
    BufferUsageFlags usage = 0;
    uint32_t size = 0;
    IDirect3DVertexBuffer9* vertices = nullptr;
    IDirect3DIndexBuffer9* indices = nullptr;
    std::vector<uint8_t> cpu;                // storage buffers
};

struct TransferBuffer {
    std::vector<uint8_t> data;
};

struct Fence {};

struct Device {
    std::recursive_mutex mutex;
    IDirect3D9* d3d = nullptr;
    IDirect3DDevice9* device = nullptr;
    D3DPRESENT_PARAMETERS present{};
    SDL_Window* window = nullptr;
    std::string name;
    std::set<Texture*> targets;              // DEFAULT-pool textures (recreated on reset)
    Texture backBuffer;
    bool inScene = false;
    bool lost = false;
    std::vector<std::pair<uint32_t, uint32_t>> dummySizes;   // depth-only passes: a colour target of the depth target's size
    std::vector<IDirect3DSurface9*> dummyTargets;
    std::vector<std::pair<void*, std::function<void(bool)>>> resetListeners;   // told before (true) and after (false) a Reset
    // exclusiveMode's last window mode and the adapter refresh rate it matched (0: none - stays a windowed device).
    int modeWidth = 0, modeHeight = 0;
    float modeRate = 0;
    UINT modeRefresh = 0;
    // Releases held back while a recording may still use the objects (setDeferReleases): done when it ends.
    bool deferReleases = false;
    std::vector<Texture*> deferredTextures;
    std::vector<Buffer*> deferredBuffers;
    // The frame queue (SubmitCommandBuffer): an event query after each Present; the previous frame's is waited for.
    IDirect3DQuery9* frameEvents[2] = {nullptr, nullptr};
    bool frameEventIssued[2] = {false, false};
    int frameEvent = 0;
};

struct CommandBuffer {
    Device* device = nullptr;
    bool presents = false;                   // acquired the swapchain image
};

struct RenderPass {
    CommandBuffer* commands = nullptr;
};

struct CopyPass {
    CommandBuffer* commands = nullptr;
};

namespace {

bool createTexture(Device* d, Texture* t) {
    const TextureCreateInfo& i = t->info;
    const FormatInfo& f = t->format;
    const DWORD usage = (i.usage & TEXTUREUSAGE_COLOR_TARGET) ? D3DUSAGE_RENDERTARGET : 0;
    const D3DPOOL pool = t->target ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED;
    const UINT levels = std::max(1u, i.num_levels);
    HRESULT hr = S_OK;
    if (f.depth) {
        if (i.usage & TEXTUREUSAGE_SAMPLER) {
            IDirect3DTexture9* tex = nullptr;
            if (SUCCEEDED(d->device->CreateTexture(i.width, i.height, 1, D3DUSAGE_DEPTHSTENCIL, kIntz, D3DPOOL_DEFAULT, &tex, nullptr))) {
                t->textures.push_back(tex);
                return true;
            }
        }
        hr = d->device->CreateDepthStencilSurface(i.width, i.height, f.format, D3DMULTISAMPLE_NONE, 0, FALSE, &t->surface, nullptr);
    } else if (i.type == TEXTURETYPE_3D) {
        IDirect3DVolumeTexture9* tex = nullptr;
        hr = d->device->CreateVolumeTexture(i.width, i.height, i.layer_count_or_depth, levels, usage, f.format, pool, &tex, nullptr);
        if (SUCCEEDED(hr)) t->textures.push_back(tex);
    } else if (i.type == TEXTURETYPE_CUBE || i.type == TEXTURETYPE_CUBE_ARRAY) {
        const uint32_t cubes = i.type == TEXTURETYPE_CUBE ? 1 : std::max(1u, i.layer_count_or_depth / 6);
        for (uint32_t c = 0; c < cubes && SUCCEEDED(hr); ++c) {
            IDirect3DCubeTexture9* tex = nullptr;
            hr = d->device->CreateCubeTexture(i.width, levels, usage, f.format, pool, &tex, nullptr);
            if (SUCCEEDED(hr)) t->textures.push_back(tex);
        }
    } else {
        const uint32_t count = i.type == TEXTURETYPE_2D_ARRAY ? std::max(1u, i.layer_count_or_depth) : 1;
        for (uint32_t k = 0; k < count && SUCCEEDED(hr); ++k) {
            IDirect3DTexture9* tex = nullptr;
            hr = d->device->CreateTexture(i.width, i.height, levels, usage, f.format, pool, &tex, nullptr);
            if (SUCCEEDED(hr)) t->textures.push_back(tex);
        }
    }
    if (FAILED(hr)) {
        setError("CreateTexture: D3D9 error 0x%08lx (%u x %u, format %d, type %d)", hr, i.width, i.height, int(i.format), int(i.type));
        return false;
    }
    return true;
}

void releaseObjects(Texture* t) {
    for (IDirect3DBaseTexture9* tex : t->textures)
        if (tex) tex->Release();
    t->textures.clear();
    if (t->surface) t->surface->Release();
    t->surface = nullptr;
}

IDirect3DSurface9* surfaceOf(Texture* t, uint32_t mip, uint32_t layer) {
    IDirect3DSurface9* s = nullptr;
    if (t->surface) {
        t->surface->AddRef();
        return t->surface;
    }
    if (t->textures.empty()) return nullptr;
    const TextureType type = t->info.type;
    if (type == TEXTURETYPE_CUBE || type == TEXTURETYPE_CUBE_ARRAY) {
        const uint32_t cube = layer / 6;
        if (cube < t->textures.size())
            static_cast<IDirect3DCubeTexture9*>(t->textures[cube])->GetCubeMapSurface(D3DCUBEMAP_FACES(layer % 6), mip, &s);
    } else if (type == TEXTURETYPE_2D || type == TEXTURETYPE_2D_ARRAY) {
        const uint32_t index = type == TEXTURETYPE_2D ? 0 : layer;
        if (index < t->textures.size()) static_cast<IDirect3DTexture9*>(t->textures[index])->GetSurfaceLevel(mip, &s);
    }
    return s;
}

void releaseDummies(Device* d) {
    for (IDirect3DSurface9* s : d->dummyTargets) s->Release();
    d->dummyTargets.clear();
    d->dummySizes.clear();
}

// A colour target for a depth-only pass (Direct3D 9 needs render target 0): one per size, never drawn to (colour writes off in the
// passes that use it).
IDirect3DSurface9* dummyTarget(Device* d, uint32_t width, uint32_t height) {
    for (size_t k = 0; k < d->dummySizes.size(); ++k)
        if (d->dummySizes[k] == std::make_pair(width, height)) return d->dummyTargets[k];
    IDirect3DSurface9* s = nullptr;
    if (FAILED(d->device->CreateRenderTarget(width, height, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &s, nullptr))) return nullptr;
    d->dummySizes.push_back({width, height});
    d->dummyTargets.push_back(s);
    return s;
}

void releaseFrameEvents(Device* d) {
    for (int i = 0; i < 2; ++i) {
        if (d->frameEvents[i]) d->frameEvents[i]->Release();
        d->frameEvents[i] = nullptr;
        d->frameEventIssued[i] = false;
    }
}

bool resetDevice(Device* d) {
    for (auto& l : d->resetListeners) l.second(true);
    releaseFrameEvents(d);
    for (Texture* t : d->targets) releaseObjects(t);
    releaseDummies(d);
    if (d->backBuffer.surface) d->backBuffer.surface->Release();
    d->backBuffer.surface = nullptr;
    const HRESULT hr = d->device->Reset(&d->present);
    if (FAILED(hr)) {
        setError("IDirect3DDevice9::Reset: 0x%08lx", hr);
        static int logged = 0;
        if (logged++ < 5) std::fprintf(stderr, "[d3d9] device reset failed: 0x%08lx\n", unsigned(hr));
        d->lost = true;
        return false;
    }
    d->lost = false;
    bool ok = true;
    for (Texture* t : d->targets) ok = createTexture(d, t) && ok;
    for (auto& l : d->resetListeners) l.second(false);
    std::fprintf(stderr, "[d3d9] device reset to %ux%u%s\n", d->present.BackBufferWidth, d->present.BackBufferHeight, ok ? "" : " (some targets not made again)");
    return ok;
}

void beginScene(Device* d) {
    if (!d->inScene && SUCCEEDED(d->device->BeginScene())) d->inScene = true;
}

// Exclusive fullscreen (the retail client's own device: Windowed FALSE at the display mode, so Present flips instead of the desktop
// compositor copying a window): an SDL fullscreen window with a display mode - not the desktop-mode borderless one, which stays a
// windowed device - and a matching adapter mode (X8R8G8B8, that size, the refresh rate nearest the window's). As SDL's own Direct3D 9
// renderer: SDL switches the display mode, the device takes the same one.
bool exclusiveMode(Device* d, SDL_Window* window, UINT& width, UINT& height, UINT& refresh) {
    if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)) return false;
    const SDL_DisplayMode* mode = SDL_GetWindowFullscreenMode(window);
    if (!mode || mode->w <= 0 || mode->h <= 0) return false;
    // The adapter's modes are looked through once per window mode (this runs every frame).
    if (mode->w == d->modeWidth && mode->h == d->modeHeight && mode->refresh_rate == d->modeRate) {
        if (!d->modeRefresh) return false;
        width = UINT(mode->w);
        height = UINT(mode->h);
        refresh = d->modeRefresh;
        return true;
    }
    d->modeWidth = mode->w;
    d->modeHeight = mode->h;
    d->modeRate = mode->refresh_rate;
    d->modeRefresh = 0;
    const UINT count = d->d3d->GetAdapterModeCount(D3DADAPTER_DEFAULT, D3DFMT_X8R8G8B8);
    bool found = false;
    float best = 0;
    for (UINT k = 0; k < count; ++k) {
        D3DDISPLAYMODE m{};
        if (FAILED(d->d3d->EnumAdapterModes(D3DADAPTER_DEFAULT, D3DFMT_X8R8G8B8, k, &m))) continue;
        if (m.Width != UINT(mode->w) || m.Height != UINT(mode->h)) continue;
        const float off = std::fabs(float(m.RefreshRate) - mode->refresh_rate);
        if (!found || off < best) {
            found = true;
            best = off;
            refresh = m.RefreshRate;
        }
    }
    if (!found) return false;
    d->modeRefresh = refresh;
    width = UINT(mode->w);
    height = UINT(mode->h);
    return true;
}

}  // namespace

// ---- device -------------------------------------------------------------------------------------------------------------------------------

SDL_WindowFlags RequiredWindowFlags() { return 0; }

Device* CreateDevice(ShaderFormat, bool, const char*, bool) {
    auto d = std::make_unique<Device>();
    d->d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d->d3d) {
        setError("Direct3DCreate9 failed (Direct3D 9 is not available)");
        return nullptr;
    }
    D3DADAPTER_IDENTIFIER9 id{};
    if (SUCCEEDED(d->d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id))) d->name = id.Description;
    d->backBuffer.device = d.get();
    d->backBuffer.swapchain = true;
    d->backBuffer.info.type = TEXTURETYPE_2D;
    d->backBuffer.info.format = TEXTUREFORMAT_B8G8R8A8_UNORM;
    d->backBuffer.info.usage = TEXTUREUSAGE_COLOR_TARGET;
    d->backBuffer.format = formatInfo(TEXTUREFORMAT_B8G8R8A8_UNORM);
    return d.release();
}

void DestroyDevice(Device* d) {
    if (!d) return;
    ReleaseWindowFromDevice(d, d->window);
    if (d->d3d) d->d3d->Release();
    delete d;
}

const char* GetDeviceDriver(Device*) { return "direct3d9"; }
const char* GetDeviceName(Device* d) { return d ? d->name.c_str() : ""; }
bool DeviceSupportsRayQueries(Device*) { return false; }
const char* GetError() { return lastError.c_str(); }

bool ClaimWindowForDevice(Device* d, SDL_Window* window) {
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    HWND hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) {
        setError("ClaimWindowForDevice: the window has no HWND");
        return false;
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    D3DPRESENT_PARAMETERS& p = d->present;
    p = {};
    p.BackBufferWidth = UINT(std::max(1, w));
    p.BackBufferHeight = UINT(std::max(1, h));
    p.BackBufferFormat = D3DFMT_X8R8G8B8;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD;
    p.hDeviceWindow = hwnd;
    p.Windowed = TRUE;
    p.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    D3DCAPS9 caps{};
    d->d3d->GetDeviceCaps(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps);
    const DWORD vertexProcessing = (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ? D3DCREATE_HARDWARE_VERTEXPROCESSING : D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    // D3DCREATE_MULTITHREADED: the device is used from several threads (the renderer's recording thread, the map scene builder's
    // thread, the main thread's UI and passes). Without it the map load crashed (2026-11-30: the builder's uploads raced the loading
    // screen's drawing) - dropping it needs every one of them behind one lock first.
    const HRESULT hr = d->d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, vertexProcessing | D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE,
                                            &p, &d->device);
    if (FAILED(hr)) {
        setError("IDirect3D9::CreateDevice: 0x%08lx", hr);
        return false;
    }
    d->window = window;
    // The adapter in use (which GPU an Optimus laptop picked: the Windows 7 test laptop's GT 540M or HD 3000).
    D3DADAPTER_IDENTIFIER9 id{};
    if (SUCCEEDED(d->d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id)))
        std::fprintf(stderr, "[d3d9] adapter %s, driver %s %u.%u.%u.%u, vendor 0x%04lx device 0x%04lx\n", id.Description, id.Driver,
                     unsigned(HIWORD(id.DriverVersion.HighPart)), unsigned(LOWORD(id.DriverVersion.HighPart)),
                     unsigned(HIWORD(id.DriverVersion.LowPart)), unsigned(LOWORD(id.DriverVersion.LowPart)), (unsigned long)id.VendorId,
                     (unsigned long)id.DeviceId);
    return true;
}

void ReleaseWindowFromDevice(Device* d, SDL_Window* window) {
    if (!d || !d->device || window != d->window) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    for (Texture* t : d->targets) releaseObjects(t);
    releaseDummies(d);
    if (d->backBuffer.surface) d->backBuffer.surface->Release();
    d->backBuffer.surface = nullptr;
    d->device->Release();
    d->device = nullptr;
    d->window = nullptr;
}

bool WindowSupportsPresentMode(Device*, SDL_Window*, PresentMode mode) { return mode != PRESENTMODE_MAILBOX; }

bool SetSwapchainParameters(Device* d, SDL_Window*, SwapchainComposition, PresentMode mode) {
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    const UINT interval = mode == PRESENTMODE_IMMEDIATE ? D3DPRESENT_INTERVAL_IMMEDIATE : D3DPRESENT_INTERVAL_ONE;
    if (d->present.PresentationInterval == interval) return true;
    d->present.PresentationInterval = interval;
    return resetDevice(d);
}

TextureFormat GetSwapchainTextureFormat(Device*, SDL_Window*) { return TEXTUREFORMAT_B8G8R8A8_UNORM; }

bool TextureSupportsFormat(Device* d, TextureFormat format, TextureType type, TextureUsageFlags usage) {
    const FormatInfo f = formatInfo(format);
    if (f.format == D3DFMT_UNKNOWN) return false;
    const D3DRESOURCETYPE resource = type == TEXTURETYPE_3D ? D3DRTYPE_VOLUMETEXTURE
                                     : type == TEXTURETYPE_CUBE || type == TEXTURETYPE_CUBE_ARRAY ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE;
    DWORD d3dUsage = 0;
    if (usage & TEXTUREUSAGE_COLOR_TARGET) d3dUsage |= D3DUSAGE_RENDERTARGET;
    if (usage & TEXTUREUSAGE_DEPTH_STENCIL_TARGET) d3dUsage |= D3DUSAGE_DEPTHSTENCIL;
    if (f.depth) return SUCCEEDED(d->d3d->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL,
                                                          D3DRTYPE_SURFACE, f.format));
    return SUCCEEDED(d->d3d->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, d3dUsage, resource, f.format));
}

// Multisampled targets are not made by this layer yet (the d3d9 renderer draws single-sampled).
bool TextureSupportsSampleCount(Device*, TextureFormat, SampleCount count) { return count == SAMPLECOUNT_1; }

// ---- resources ----------------------------------------------------------------------------------------------------------------------------

Texture* CreateTexture(Device* d, const TextureCreateInfo* info) {
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (!d->device) {
        setError("CreateTexture: no device (the window is not claimed)");
        return nullptr;
    }
    auto t = std::make_unique<Texture>();
    t->device = d;
    t->info = *info;
    t->format = formatInfo(info->format);
    if (t->format.format == D3DFMT_UNKNOWN) {
        setError("CreateTexture: format %d has no Direct3D 9 equivalent", int(info->format));
        return nullptr;
    }
    t->target = (info->usage & (TEXTUREUSAGE_COLOR_TARGET | TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) != 0;
    if (!createTexture(d, t.get())) return nullptr;
    if (t->target) d->targets.insert(t.get());
    statTextures += 1;
    (t->target ? statTargetBytes : statTextureBytes) += textureBytes(t->info, t->format);
    return t.release();
}

void releaseTextureNow(Device* d, Texture* t) {
    d->targets.erase(t);
    statTextures -= 1;
    (t->target ? statTargetBytes : statTextureBytes) -= textureBytes(t->info, t->format);
    releaseObjects(t);
    delete t;
}

Buffer* CreateBuffer(Device* d, const BufferCreateInfo* info) {
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    auto b = std::make_unique<Buffer>();
    b->usage = info->usage;
    b->size = info->size;
    const UINT size = std::max(4u, info->size);
    HRESULT hr = S_OK;
    if (info->usage & BUFFERUSAGE_VERTEX) hr = d->device->CreateVertexBuffer(size, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &b->vertices, nullptr);
    else if (info->usage & BUFFERUSAGE_INDEX) hr = d->device->CreateIndexBuffer(size, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED, &b->indices, nullptr);
    else b->cpu.assign(size, 0);
    if (FAILED(hr)) {
        setError("CreateBuffer: D3D9 error 0x%08lx (%u bytes)", hr, info->size);
        return nullptr;
    }
    (b->cpu.empty() ? statBufferBytes : statCpuBytes) += int64_t(size);
    statBuffers += 1;
    return b.release();
}

void releaseBufferNow(Device* d, Buffer* b) {
    (b->cpu.empty() ? statBufferBytes : statCpuBytes) -= int64_t(std::max(4u, b->size));
    statBuffers -= 1;
    if (b->vertices) b->vertices->Release();
    if (b->indices) b->indices->Release();
    delete b;
}

void ReleaseTexture(Device* d, Texture* t) {
    if (!t || t->swapchain) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (d->deferReleases) {
        d->deferredTextures.push_back(t);
        return;
    }
    releaseTextureNow(d, t);
}

void ReleaseBuffer(Device* d, Buffer* b) {
    if (!b) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (d->deferReleases) {
        d->deferredBuffers.push_back(b);
        return;
    }
    releaseBufferNow(d, b);
}

TransferBuffer* CreateTransferBuffer(Device*, const TransferBufferCreateInfo* info) {
    auto t = std::make_unique<TransferBuffer>();
    t->data.assign(info->size, 0);
    statTransferBytes += int64_t(info->size);
    return t.release();
}

void ReleaseTransferBuffer(Device*, TransferBuffer* buffer) {
    if (buffer) statTransferBytes -= int64_t(buffer->data.size());
    delete buffer;
}
void* MapTransferBuffer(Device*, TransferBuffer* buffer, bool) { return buffer->data.data(); }
void UnmapTransferBuffer(Device*, TransferBuffer*) {}

// ---- command buffers and passes -----------------------------------------------------------------------------------------------------------

CommandBuffer* AcquireCommandBuffer(Device* d) {
    auto c = std::make_unique<CommandBuffer>();
    c->device = d;
    return c.release();
}

RenderPass* BeginRenderPass(CommandBuffer* commands, const ColorTargetInfo* colours, uint32_t numColours, const DepthStencilTargetInfo* depth) {
    Device* d = commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (!d->device || d->lost) return new RenderPass{commands};
    beginScene(d);
    D3DCAPS9 caps{};
    d->device->GetDeviceCaps(&caps);
    const uint32_t maxTargets = std::max<uint32_t>(1, caps.NumSimultaneousRTs);
    std::vector<IDirect3DSurface9*> surfaces;
    for (uint32_t k = 0; k < numColours && k < maxTargets; ++k) surfaces.push_back(surfaceOf(colours[k].texture, colours[k].mip_level, colours[k].layer_or_depth_plane));
    IDirect3DSurface9* depthSurface = depth ? surfaceOf(depth->texture, 0, depth->layer) : nullptr;
    // Clears: one target at a time (D3D9 clears every bound target with one colour).
    for (uint32_t k = 0; k < surfaces.size(); ++k) {
        if (colours[k].load_op != LOADOP_CLEAR || !surfaces[k]) continue;
        d->device->SetRenderTarget(0, surfaces[k]);
        for (uint32_t j = 1; j < maxTargets; ++j) d->device->SetRenderTarget(j, nullptr);
        const SDL_FColor c = colours[k].clear_color;
        auto byte = [](float v) { return DWORD(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        d->device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_ARGB(byte(c.a), byte(c.r), byte(c.g), byte(c.b)), 1.0f, 0);
    }
    // Bind: render target 0 is required; a depth-only pass gets a dummy colour target of the depth target's size.
    IDirect3DSurface9* first = surfaces.empty() ? nullptr : surfaces[0];
    if (!first && depth && depth->texture) first = dummyTarget(d, depth->texture->info.width, depth->texture->info.height);
    if (first) d->device->SetRenderTarget(0, first);
    for (uint32_t j = 1; j < maxTargets; ++j) d->device->SetRenderTarget(j, j < surfaces.size() ? surfaces[j] : nullptr);
    d->device->SetDepthStencilSurface(depthSurface);
    if (depthSurface) {
        DWORD flags = 0;
        if (depth->load_op == LOADOP_CLEAR) flags |= D3DCLEAR_ZBUFFER;
        if (depth->stencil_load_op == LOADOP_CLEAR && depth->texture->info.format >= TEXTUREFORMAT_D24_UNORM_S8_UINT) flags |= D3DCLEAR_STENCIL;
        if (flags) d->device->Clear(0, nullptr, flags, 0, depth->clear_depth, depth->clear_stencil);
    }
    for (IDirect3DSurface9* s : surfaces)
        if (s) s->Release();
    if (depthSurface) depthSurface->Release();
    return new RenderPass{commands};
}

void EndRenderPass(RenderPass* pass) { delete pass; }

CopyPass* BeginCopyPass(CommandBuffer* commands) { return new CopyPass{commands}; }
void EndCopyPass(CopyPass* pass) { delete pass; }

void UploadToTexture(CopyPass* pass, const TextureTransferInfo* source, const TextureRegion* destination, bool) {
    Device* d = pass->commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    Texture* t = destination->texture;
    const FormatInfo& f = t->format;
    const uint8_t* data = source->transfer_buffer->data.data() + source->offset;
    const uint32_t pixelsPerRow = source->pixels_per_row ? source->pixels_per_row : destination->w;
    const uint32_t rowsPerLayer = source->rows_per_layer ? source->rows_per_layer : destination->h;
    const uint32_t fromPitch = rowBytes(f, pixelsPerRow);
    const uint32_t bytes = rowBytes(f, destination->w);
    const uint32_t rows = rowCount(f, destination->h);
    const uint32_t layerBytes = fromPitch * rowCount(f, rowsPerLayer);
    if (t->info.type == TEXTURETYPE_3D) {
        auto* tex = static_cast<IDirect3DVolumeTexture9*>(t->textures.empty() ? nullptr : t->textures[0]);
        D3DBOX box = {destination->x, destination->y, destination->x + destination->w, destination->y + destination->h, destination->z,
                      destination->z + std::max(1u, destination->d)};
        D3DLOCKED_BOX locked{};
        if (!tex || FAILED(tex->LockBox(destination->mip_level, &locked, &box, 0))) return;
        for (uint32_t z = 0; z < std::max(1u, destination->d); ++z)
            copyRows(static_cast<uint8_t*>(locked.pBits) + size_t(z) * locked.SlicePitch, locked.RowPitch, data + size_t(z) * layerBytes, fromPitch,
                     bytes, rows, f.swapRedBlue);
        tex->UnlockBox(destination->mip_level);
        return;
    }
    // 2D / cube / arrays: one layer (a cube face) at a time; layer count = destination->d for arrays uploaded in one go.
    const uint32_t layers = std::max(1u, destination->d);
    for (uint32_t k = 0; k < layers; ++k) {
        IDirect3DSurface9* s = surfaceOf(t, destination->mip_level, destination->layer + k);
        if (!s) {
            // Silent before; logged while the XP VM's map window intermittently draws black (user report, 2026-12-02).
            std::fprintf(stderr, "[d3d9] upload: no surface for a %u x %u texture (mip %u, layer %u)\n", t->info.width, t->info.height,
                         destination->mip_level, destination->layer + k);
            continue;
        }
        RECT rect = {LONG(destination->x), LONG(destination->y), LONG(destination->x + destination->w), LONG(destination->y + destination->h)};
        if (!t->target) {
            D3DLOCKED_RECT locked{};
            const HRESULT hr = s->LockRect(&locked, &rect, 0);
            if (SUCCEEDED(hr)) {
                copyRows(static_cast<uint8_t*>(locked.pBits), UINT(locked.Pitch), data + size_t(k) * layerBytes, fromPitch, bytes, rows, f.swapRedBlue);
                s->UnlockRect();
            } else {
                std::fprintf(stderr, "[d3d9] upload: LockRect failed 0x%08lx (%u x %u texture, region %u x %u, available texture memory %u MB)\n",
                             (unsigned long)hr, t->info.width, t->info.height, destination->w, destination->h,
                             d->device->GetAvailableTextureMem() >> 20);
            }
        } else {
            // A DEFAULT-pool target: through a system-memory surface.
            IDirect3DSurface9* staging = nullptr;
            if (SUCCEEDED(d->device->CreateOffscreenPlainSurface(destination->w, destination->h, f.format, D3DPOOL_SYSTEMMEM, &staging, nullptr))) {
                D3DLOCKED_RECT locked{};
                if (SUCCEEDED(staging->LockRect(&locked, nullptr, 0))) {
                    copyRows(static_cast<uint8_t*>(locked.pBits), UINT(locked.Pitch), data + size_t(k) * layerBytes, fromPitch, bytes, rows, f.swapRedBlue);
                    staging->UnlockRect();
                    const POINT at = {LONG(destination->x), LONG(destination->y)};
                    d->device->UpdateSurface(staging, nullptr, s, &at);
                }
                staging->Release();
            }
        }
        s->Release();
    }
}

void UploadToBuffer(CopyPass* pass, const TransferBufferLocation* source, const BufferRegion* destination, bool) {
    Device* d = pass->commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    Buffer* b = destination->buffer;
    const uint8_t* data = source->transfer_buffer->data.data() + source->offset;
    void* to = nullptr;
    if (b->vertices && SUCCEEDED(b->vertices->Lock(destination->offset, destination->size, &to, 0))) {
        std::memcpy(to, data, destination->size);
        b->vertices->Unlock();
    } else if (b->indices && SUCCEEDED(b->indices->Lock(destination->offset, destination->size, &to, 0))) {
        std::memcpy(to, data, destination->size);
        b->indices->Unlock();
    } else if (!b->cpu.empty() && destination->offset + destination->size <= b->cpu.size()) {
        std::memcpy(b->cpu.data() + destination->offset, data, destination->size);
    }
}

void CopyTextureToTexture(CopyPass* pass, const TextureLocation* source, const TextureLocation* destination, uint32_t w, uint32_t h, uint32_t,
                          bool) {
    Device* d = pass->commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    IDirect3DSurface9* from = surfaceOf(source->texture, source->mip_level, source->layer);
    IDirect3DSurface9* to = surfaceOf(destination->texture, destination->mip_level, destination->layer);
    if (from && to) {
        const RECT a = {LONG(source->x), LONG(source->y), LONG(source->x + w), LONG(source->y + h)};
        const RECT b = {LONG(destination->x), LONG(destination->y), LONG(destination->x + w), LONG(destination->y + h)};
        if (source->texture->target && destination->texture->target) {
            d->device->StretchRect(from, &a, to, &b, D3DTEXF_NONE);
        } else {
            D3DLOCKED_RECT la{}, lb{};
            if (SUCCEEDED(from->LockRect(&la, &a, D3DLOCK_READONLY))) {
                if (SUCCEEDED(to->LockRect(&lb, &b, 0))) {
                    const FormatInfo& f = source->texture->format;
                    copyRows(static_cast<uint8_t*>(lb.pBits), UINT(lb.Pitch), static_cast<const uint8_t*>(la.pBits), UINT(la.Pitch), rowBytes(f, w),
                             rowCount(f, h), false);
                    to->UnlockRect();
                }
                from->UnlockRect();
            }
        }
    }
    if (from) from->Release();
    if (to) to->Release();
}

void DownloadFromTexture(CopyPass* pass, const TextureRegion* source, const TextureTransferInfo* destination) {
    Device* d = pass->commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    Texture* t = source->texture;
    const FormatInfo& f = t->format;
    IDirect3DSurface9* s = t->swapchain ? (d->backBuffer.surface ? (d->backBuffer.surface->AddRef(), d->backBuffer.surface) : nullptr)
                                        : surfaceOf(t, source->mip_level, source->layer);
    if (!s) return;
    IDirect3DSurface9* readable = s;
    IDirect3DSurface9* staging = nullptr;
    if (t->target || t->swapchain) {
        D3DSURFACE_DESC desc{};
        s->GetDesc(&desc);
        if (FAILED(d->device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &staging, nullptr)) ||
            FAILED(d->device->GetRenderTargetData(s, staging))) {
            if (staging) staging->Release();
            s->Release();
            return;
        }
        readable = staging;
    }
    const RECT rect = {LONG(source->x), LONG(source->y), LONG(source->x + source->w), LONG(source->y + source->h)};
    D3DLOCKED_RECT locked{};
    if (SUCCEEDED(readable->LockRect(&locked, &rect, D3DLOCK_READONLY))) {
        const uint32_t pixelsPerRow = destination->pixels_per_row ? destination->pixels_per_row : source->w;
        // The swapchain is X8R8G8B8 (BGRA in memory) and reported as B8G8R8A8: no swap; RGBA8 textures swap back.
        copyRows(destination->transfer_buffer->data.data() + destination->offset, rowBytes(f, pixelsPerRow), static_cast<const uint8_t*>(locked.pBits),
                 UINT(locked.Pitch), rowBytes(f, source->w), rowCount(f, source->h), f.swapRedBlue);
        readable->UnlockRect();
    }
    if (staging) staging->Release();
    s->Release();
}

void DownloadFromBuffer(CopyPass*, const BufferRegion* source, const TransferBufferLocation* destination) {
    const Buffer* b = source->buffer;
    if (b->cpu.empty() || source->offset + source->size > b->cpu.size()) return;   // vertex / index buffers are write-only
    std::memcpy(destination->transfer_buffer->data.data() + destination->offset, b->cpu.data() + source->offset, source->size);
}

void BlitTexture(CommandBuffer* commands, const BlitInfo* info) {
    Device* d = commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (!d->device || d->lost) return;
    auto surface = [&](const BlitRegion& r) -> IDirect3DSurface9* {
        if (r.texture->swapchain) {
            if (d->backBuffer.surface) d->backBuffer.surface->AddRef();
            return d->backBuffer.surface;
        }
        return surfaceOf(r.texture, r.mip_level, r.layer_or_depth_plane);
    };
    IDirect3DSurface9* from = surface(info->source);
    IDirect3DSurface9* to = surface(info->destination);
    if (from && to) {
        const RECT a = {LONG(info->source.x), LONG(info->source.y), LONG(info->source.x + info->source.w), LONG(info->source.y + info->source.h)};
        const RECT b = {LONG(info->destination.x), LONG(info->destination.y), LONG(info->destination.x + info->destination.w),
                        LONG(info->destination.y + info->destination.h)};
        if (info->load_op == LOADOP_CLEAR) {
            const SDL_FColor c = info->clear_color;
            auto byte = [](float v) { return int(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            d->device->ColorFill(to, nullptr, D3DCOLOR_ARGB(byte(c.a), byte(c.r), byte(c.g), byte(c.b)));
        }
        d->device->StretchRect(from, &a, to, &b, info->filter == FILTER_LINEAR ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    }
    if (from) from->Release();
    if (to) to->Release();
}

// ---- the swapchain and submission ---------------------------------------------------------------------------------------------------------

bool WaitAndAcquireSwapchainTexture(CommandBuffer* commands, SDL_Window* window, Texture** texture, uint32_t* width, uint32_t* height) {
    Device* d = commands->device;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    *texture = nullptr;
    if (!d->device || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) return false;
    // A lost device (another application took a fullscreen display, a display mode change) is reset once it can be.
    const HRESULT state = d->device->TestCooperativeLevel();
    if (state == D3DERR_DEVICELOST) return false;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0 || h <= 0) return false;
    UINT backWidth = UINT(w), backHeight = UINT(h), refresh = 0;
    const BOOL windowed = exclusiveMode(d, window, backWidth, backHeight, refresh) ? FALSE : TRUE;
    if (state == D3DERR_DEVICENOTRESET || d->lost || windowed != d->present.Windowed || backWidth != d->present.BackBufferWidth ||
        backHeight != d->present.BackBufferHeight || refresh != d->present.FullScreen_RefreshRateInHz) {
        const bool switched = windowed != d->present.Windowed;
        d->present.Windowed = windowed;
        d->present.BackBufferWidth = backWidth;
        d->present.BackBufferHeight = backHeight;
        d->present.FullScreen_RefreshRateInHz = refresh;
        if (switched) std::fprintf(stderr, "[d3d9] %s\n", windowed ? "windowed device" : "exclusive fullscreen device");
        if (!resetDevice(d)) return false;
    }
    if (!d->backBuffer.surface && FAILED(d->device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &d->backBuffer.surface))) return false;
    d->backBuffer.info.width = d->present.BackBufferWidth;
    d->backBuffer.info.height = d->present.BackBufferHeight;
    commands->presents = true;
    *texture = &d->backBuffer;
    if (width) *width = d->present.BackBufferWidth;
    if (height) *height = d->present.BackBufferHeight;
    return true;
}

bool SubmitCommandBuffer(CommandBuffer* commands) {
    Device* d = commands->device;
    bool ok = true;
    if (commands->presents) {
        std::lock_guard<std::recursive_mutex> lock(d->mutex);
        if (d->inScene) {
            d->device->EndScene();
            d->inScene = false;
        }
        const HRESULT hr = d->device->Present(nullptr, nullptr, nullptr, nullptr);
        if (hr == D3DERR_DEVICELOST) d->lost = true;
        ok = SUCCEEDED(hr) || hr == D3DERR_DEVICELOST;
        // OpenRasa: at most one frame queued ahead of the GPU. Without a limit the driver lets the CPU run up to three frames ahead
        // (Direct3D 9's default render-ahead), which on a GPU-bound PC is that many frames between the mouse and the picture: mouse look
        // went on turning for a moment after the mouse stopped (laptop, GT 540M, ~50 fps; user report 2026-12-21 - "stops immediately"
        // in retail, whose own limit is NOT traced). An event query after each Present; the previous frame's is waited for.
        if (!d->lost) {
            IDirect3DQuery9*& q = d->frameEvents[d->frameEvent];
            if (!q && FAILED(d->device->CreateQuery(D3DQUERYTYPE_EVENT, &q))) q = nullptr;
            if (q && SUCCEEDED(q->Issue(D3DISSUE_END))) d->frameEventIssued[d->frameEvent] = true;
            d->frameEvent ^= 1;
            IDirect3DQuery9* previous = d->frameEvents[d->frameEvent];
            if (previous && d->frameEventIssued[d->frameEvent]) {
                for (int spins = 0; spins < 200000; ++spins) {   // a lost device or a hung query must not hold the frame for ever
                    const HRESULT r = previous->GetData(nullptr, 0, D3DGETDATA_FLUSH);
                    if (r != S_FALSE) break;
                    if (spins > 64) Sleep(0);
                }
                d->frameEventIssued[d->frameEvent] = false;
            }
        }
    }
    delete commands;
    return ok;
}

Fence* SubmitCommandBufferAndAcquireFence(CommandBuffer* commands) {
    SubmitCommandBuffer(commands);
    return new Fence;
}

bool WaitForIdle(Device*) { return true; }       // calls take effect in order; reads (locks) wait for the GPU themselves
bool WaitForFences(Device*, bool, Fence* const*, uint32_t) { return true; }
void ReleaseFence(Device*, Fence* fence) { delete fence; }

// ---- GpuD3D9.h ----------------------------------------------------------------------------------------------------------------------------

namespace d3d9 {

IDirect3DDevice9* device(Device* d) { return d ? d->device : nullptr; }

IDirect3DBaseTexture9* texture(Texture* t, uint32_t layer) {
    if (!t || t->textures.empty()) return nullptr;
    const uint32_t index = t->info.type == TEXTURETYPE_CUBE_ARRAY ? layer / 6 : t->info.type == TEXTURETYPE_2D_ARRAY ? layer : 0;
    return index < t->textures.size() ? t->textures[index] : nullptr;
}

IDirect3DSurface9* surface(Texture* t, uint32_t mipLevel, uint32_t layer) {
    if (!t) return nullptr;
    if (t->swapchain) {
        if (t->surface) t->surface->AddRef();
        return t->surface;
    }
    return surfaceOf(t, mipLevel, layer);
}

bool swapsRedBlue(Texture* t) { return t && t->format.swapRedBlue; }
IDirect3DVertexBuffer9* vertexBuffer(Buffer* b) { return b ? b->vertices : nullptr; }
IDirect3DIndexBuffer9* indexBuffer(Buffer* b) { return b ? b->indices : nullptr; }
const uint8_t* cpuData(Buffer* b) { return b && !b->cpu.empty() ? b->cpu.data() : nullptr; }

}  // namespace d3d9

}  // namespace gpu

namespace gpu::d3d9 {
std::string memoryStats() {
    char text[320];
    std::snprintf(text, sizeof text, "textures %lld (%lld MB, targets %lld MB), buffers %lld (vertex / index %lld MB, storage %lld MB), transfer %lld MB",
                  (long long)statTextures.load(), (long long)(statTextureBytes.load() >> 20), (long long)(statTargetBytes.load() >> 20),
                  (long long)statBuffers.load(), (long long)(statBufferBytes.load() >> 20), (long long)(statCpuBytes.load() >> 20),
                  (long long)(statTransferBytes.load() >> 20));
    return text;
}

// The device's own view (a diagnostic): IDirect3DDevice9::GetAvailableTextureMem (the driver's estimate, MB) and whether it is lost.
std::string deviceStats(Device* d) {
    if (!d) return "no device";
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    if (!d->device) return "no device";
    char text[128];
    std::snprintf(text, sizeof text, "available texture memory %u MB, cooperative level 0x%08lx, lost %d", d->device->GetAvailableTextureMem() >> 20,
                  (unsigned long)d->device->TestCooperativeLevel(), int(d->lost));
    return text;
}
}  // namespace gpu::d3d9

namespace gpu::d3d9 {
void setDeferReleases(Device* d, bool on) {
    if (!d) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    d->deferReleases = on;
    if (on) return;
    for (Texture* t : d->deferredTextures) releaseTextureNow(d, t);
    d->deferredTextures.clear();
    for (Buffer* b : d->deferredBuffers) releaseBufferNow(d, b);
    d->deferredBuffers.clear();
}
void addResetListener(Device* d, void* key, std::function<void(bool lost)> listener) {
    if (!d) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    d->resetListeners.emplace_back(key, std::move(listener));
}
void removeResetListener(Device* d, void* key) {
    if (!d) return;
    std::lock_guard<std::recursive_mutex> lock(d->mutex);
    auto& v = d->resetListeners;
    v.erase(std::remove_if(v.begin(), v.end(), [key](const auto& l) { return l.first == key; }), v.end());
}
}  // namespace gpu::d3d9
