// D3dx9.cpp - see D3dx9.h.
#include "D3dx9.h"

#include <string>

namespace d3dx {

namespace {

Library loaded;
bool loadedOk = false;
std::string loadError;

template <typename F>
bool bind(HMODULE dll, const char* name, F& out) {
    out = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
    if (!out) loadError = std::string("d3dx9_33.dll has no ") + name;
    return out != nullptr;
}

void load() {
    // The client's own D3DX (tabula_rasa.exe imports d3dx9_33.dll); the DirectX runtime the game needs installs it in the system folder.
    HMODULE dll = LoadLibraryA("d3dx9_33.dll");
    if (!dll) {
        loadError = "d3dx9_33.dll not found (install the DirectX 9.0c runtime the game came with)";
        return;
    }
    Library l;
    if (!bind(dll, "D3DXCreateEffectPool", l.CreateEffectPool) || !bind(dll, "D3DXCreateEffect", l.CreateEffect) ||
        !bind(dll, "D3DXGetPixelShaderProfile", l.GetPixelShaderProfile) ||
        !bind(dll, "D3DXGetVertexShaderProfile", l.GetVertexShaderProfile) || !bind(dll, "D3DXDisassembleShader", l.DisassembleShader) ||
        !bind(dll, "D3DXCreateTextureFromFileInMemoryEx", l.CreateTextureFromFileInMemoryEx) ||
        !bind(dll, "D3DXCreateCubeTextureFromFileInMemoryEx", l.CreateCubeTextureFromFileInMemoryEx) ||
        !bind(dll, "D3DXCreateVolumeTextureFromFileInMemoryEx", l.CreateVolumeTextureFromFileInMemoryEx))
        return;
    loaded = l;
    loadedOk = true;
}

// A function-local static loads it once (std::call_once in the v141 runtime can use Vista functions; the XP build must not).
void ensureLoaded() {
    static const bool done = (load(), true);
    (void)done;
}

}  // namespace

const Library* library() {
    ensureLoaded();
    return loadedOk ? &loaded : nullptr;
}

const char* libraryError() {
    ensureLoaded();
    return loadError.c_str();
}

}  // namespace d3dx
