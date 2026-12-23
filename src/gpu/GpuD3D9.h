// GpuD3D9.h - the Direct3D 9 side of OpenRasa's GPU layer (GpuD3D9.cpp implements Gpu.h on it), for the d3d9 build's renderers:
// the D3D9 objects behind gpu:: handles. Only the d3d9 backend's files include it.
#pragma once

#include "Gpu.h"

#include <functional>
#include <string>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <d3d9.h>

namespace gpu::d3d9 {

// The device (null until ClaimWindowForDevice made it).
IDirect3DDevice9* device(Device* device);
// A texture's D3D9 texture: layer = the array layer (2D / cube arrays are one D3D9 texture per layer or per cube); null for a depth
// surface or the swapchain image.
IDirect3DBaseTexture9* texture(Texture* texture, uint32_t layer = 0);
// The surface of a mip level / layer (a cube's faces: layer = cube x 6 + face) - render targets, depth targets, the swapchain image.
// The reference is the caller's (Release it).
IDirect3DSurface9* surface(Texture* texture, uint32_t mipLevel = 0, uint32_t layer = 0);
// RGBA8 textures are stored as D3DFMT_A8R8G8B8 (the format every D3D9 device samples), so their red and blue are swapped in memory -
// uploads and downloads swap them back; a shader reading one gets the right colours through the sampler as usual.
bool swapsRedBlue(Texture* texture);
// A buffer's D3D9 vertex / index buffer (null when it is neither: storage buffers live in system memory, see cpuData).
IDirect3DVertexBuffer9* vertexBuffer(Buffer* buffer);
IDirect3DIndexBuffer9* indexBuffer(Buffer* buffer);   // 32-bit indices
// Storage buffers (no D3D9 equivalent): their bytes in system memory, for the renderer to read.
const uint8_t* cpuData(Buffer* buffer);
// What the layer holds now (a diagnostic line: textures, render targets, buffers, transfer buffers).
std::string memoryStats();
std::string deviceStats(Device* d);
// Told before (lost = true) and after (false) the device is reset (a lost device, a new back buffer size): objects the layer does not
// manage - D3DX effects (OnLostDevice / OnResetDevice) - follow. key identifies the listener for removeResetListener.
// While on, ReleaseTexture / ReleaseBuffer only note the object; turning it off releases them. The world's recording runs on its own
// thread one frame behind the main thread (main.cpp), so what the main thread lets go meanwhile may still be drawn: World turns this on
// when a recording starts and off when it has finished.
void setDeferReleases(Device* device, bool on);
void addResetListener(Device* device, void* key, std::function<void(bool lost)> listener);
void removeResetListener(Device* device, void* key);

}  // namespace gpu::d3d9
