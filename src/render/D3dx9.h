// D3dx9.h - the part of D3DX 9 the d3d9 renderer uses (effects), declared here and loaded at run time from the same d3dx9_33.dll the
// original client uses (installed by the game's DirectX runtime; Windows XP SP3 and later), so the build needs no DirectX SDK.
//
// The interfaces follow Wine's d3dx9effect.h (Copyright 2010 Christian Costa, LGPL 2.1 or later) at D3DX_SDK_VERSION 33: ID3DXEffect has
// DeleteParameterBlock (26+) and SetRawValue (27+). Method order is the vtable order and must not change.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <d3d9.h>

namespace d3dx {

typedef const char* D3DXHANDLE;

enum D3DXPARAMETER_CLASS {
    D3DXPC_SCALAR, D3DXPC_VECTOR, D3DXPC_MATRIX_ROWS, D3DXPC_MATRIX_COLUMNS, D3DXPC_OBJECT, D3DXPC_STRUCT,
    D3DXPC_FORCE_DWORD = 0x7fffffff
};

enum D3DXPARAMETER_TYPE {
    D3DXPT_VOID, D3DXPT_BOOL, D3DXPT_INT, D3DXPT_FLOAT, D3DXPT_STRING, D3DXPT_TEXTURE, D3DXPT_TEXTURE1D, D3DXPT_TEXTURE2D,
    D3DXPT_TEXTURE3D, D3DXPT_TEXTURECUBE, D3DXPT_SAMPLER, D3DXPT_SAMPLER1D, D3DXPT_SAMPLER2D, D3DXPT_SAMPLER3D, D3DXPT_SAMPLERCUBE,
    D3DXPT_PIXELSHADER, D3DXPT_VERTEXSHADER, D3DXPT_PIXELFRAGMENT, D3DXPT_VERTEXFRAGMENT, D3DXPT_UNSUPPORTED,
    D3DXPT_FORCE_DWORD = 0x7fffffff
};

// Begin flags.
constexpr DWORD FX_DONOTSAVESTATE = 1u << 0;
constexpr DWORD FX_DONOTSAVESHADERSTATE = 1u << 1;
constexpr DWORD FX_DONOTSAVESAMPLERSTATE = 1u << 2;

struct D3DXMACRO {
    const char* Name;
    const char* Definition;
};

struct D3DXEFFECT_DESC {
    const char* Creator;
    UINT Parameters;
    UINT Techniques;
    UINT Functions;
};

struct D3DXPARAMETER_DESC {
    const char* Name;
    const char* Semantic;
    D3DXPARAMETER_CLASS Class;
    D3DXPARAMETER_TYPE Type;
    UINT Rows;
    UINT Columns;
    UINT Elements;
    UINT Annotations;
    UINT StructMembers;
    DWORD Flags;
    UINT Bytes;
};

struct D3DXTECHNIQUE_DESC {
    const char* Name;
    UINT Passes;
    UINT Annotations;
};

struct D3DXPASS_DESC {
    const char* Name;
    UINT Annotations;
    const DWORD* pVertexShaderFunction;
    const DWORD* pPixelShaderFunction;
};

struct D3DXFUNCTION_DESC {
    const char* Name;
    UINT Annotations;
};

struct ID3DXBuffer : IUnknown {
    virtual void* STDMETHODCALLTYPE GetBufferPointer() = 0;
    virtual DWORD STDMETHODCALLTYPE GetBufferSize() = 0;
};

struct ID3DXEffectPool : IUnknown {};

// The state manager an effect sends every state, texture and shader constant through instead of the device (SetStateManager).
struct ID3DXEffectStateManager : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMaterial(const D3DMATERIAL9* material) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetLight(DWORD index, const D3DLIGHT9* light) = 0;
    virtual HRESULT STDMETHODCALLTYPE LightEnable(DWORD index, BOOL enable) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE state, DWORD value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTexture(DWORD stage, IDirect3DBaseTexture9* texture) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetNPatchMode(FLOAT segments) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFVF(DWORD fvf) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* shader) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT reg, const FLOAT* data, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT reg, const INT* data, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT reg, const BOOL* data, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* shader) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT reg, const FLOAT* data, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT reg, const INT* data, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT reg, const BOOL* data, UINT count) = 0;
};

struct ID3DXBaseEffect : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetDesc(D3DXEFFECT_DESC* desc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParameterDesc(D3DXHANDLE parameter, D3DXPARAMETER_DESC* desc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTechniqueDesc(D3DXHANDLE technique, D3DXTECHNIQUE_DESC* desc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPassDesc(D3DXHANDLE pass, D3DXPASS_DESC* desc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFunctionDesc(D3DXHANDLE shader, D3DXFUNCTION_DESC* desc) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetParameter(D3DXHANDLE parameter, UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetParameterByName(D3DXHANDLE parameter, const char* name) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetParameterBySemantic(D3DXHANDLE parameter, const char* semantic) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetParameterElement(D3DXHANDLE parameter, UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetTechnique(UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetTechniqueByName(const char* name) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetPass(D3DXHANDLE technique, UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetPassByName(D3DXHANDLE technique, const char* name) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetFunction(UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetFunctionByName(const char* name) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetAnnotation(D3DXHANDLE object, UINT index) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetAnnotationByName(D3DXHANDLE object, const char* name) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetValue(D3DXHANDLE parameter, const void* data, UINT bytes) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetValue(D3DXHANDLE parameter, void* data, UINT bytes) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBool(D3DXHANDLE parameter, BOOL b) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetBool(D3DXHANDLE parameter, BOOL* b) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBoolArray(D3DXHANDLE parameter, const BOOL* b, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetBoolArray(D3DXHANDLE parameter, BOOL* b, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetInt(D3DXHANDLE parameter, INT n) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetInt(D3DXHANDLE parameter, INT* n) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetIntArray(D3DXHANDLE parameter, const INT* n, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetIntArray(D3DXHANDLE parameter, INT* n, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFloat(D3DXHANDLE parameter, FLOAT f) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFloat(D3DXHANDLE parameter, FLOAT* f) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFloatArray(D3DXHANDLE parameter, const FLOAT* f, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFloatArray(D3DXHANDLE parameter, FLOAT* f, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVector(D3DXHANDLE parameter, const float* vector4) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetVector(D3DXHANDLE parameter, float* vector4) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVectorArray(D3DXHANDLE parameter, const float* vector4s, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetVectorArray(D3DXHANDLE parameter, float* vector4s, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrix(D3DXHANDLE parameter, const D3DMATRIX* matrix) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrix(D3DXHANDLE parameter, D3DMATRIX* matrix) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrixArray(D3DXHANDLE parameter, const D3DMATRIX* matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrixArray(D3DXHANDLE parameter, D3DMATRIX* matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrixPointerArray(D3DXHANDLE parameter, const D3DMATRIX** matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrixPointerArray(D3DXHANDLE parameter, D3DMATRIX** matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrixTranspose(D3DXHANDLE parameter, const D3DMATRIX* matrix) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrixTranspose(D3DXHANDLE parameter, D3DMATRIX* matrix) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrixTransposeArray(D3DXHANDLE parameter, const D3DMATRIX* matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrixTransposeArray(D3DXHANDLE parameter, D3DMATRIX* matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMatrixTransposePointerArray(D3DXHANDLE parameter, const D3DMATRIX** matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMatrixTransposePointerArray(D3DXHANDLE parameter, D3DMATRIX** matrix, UINT count) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetString(D3DXHANDLE parameter, const char* string) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetString(D3DXHANDLE parameter, const char** string) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTexture(D3DXHANDLE parameter, IDirect3DBaseTexture9* texture) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTexture(D3DXHANDLE parameter, IDirect3DBaseTexture9** texture) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPixelShader(D3DXHANDLE parameter, IDirect3DPixelShader9** shader) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetVertexShader(D3DXHANDLE parameter, IDirect3DVertexShader9** shader) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetArrayRange(D3DXHANDLE parameter, UINT start, UINT end) = 0;
};

struct ID3DXEffect : ID3DXBaseEffect {
    virtual HRESULT STDMETHODCALLTYPE GetPool(ID3DXEffectPool** pool) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTechnique(D3DXHANDLE technique) = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE GetCurrentTechnique() = 0;
    virtual HRESULT STDMETHODCALLTYPE ValidateTechnique(D3DXHANDLE technique) = 0;
    virtual HRESULT STDMETHODCALLTYPE FindNextValidTechnique(D3DXHANDLE technique, D3DXHANDLE* next) = 0;
    virtual BOOL STDMETHODCALLTYPE IsParameterUsed(D3DXHANDLE parameter, D3DXHANDLE technique) = 0;
    virtual HRESULT STDMETHODCALLTYPE Begin(UINT* passes, DWORD flags) = 0;
    virtual HRESULT STDMETHODCALLTYPE BeginPass(UINT pass) = 0;
    virtual HRESULT STDMETHODCALLTYPE CommitChanges() = 0;
    virtual HRESULT STDMETHODCALLTYPE EndPass() = 0;
    virtual HRESULT STDMETHODCALLTYPE End() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** device) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnLostDevice() = 0;
    virtual HRESULT STDMETHODCALLTYPE OnResetDevice() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetStateManager(ID3DXEffectStateManager* manager) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetStateManager(ID3DXEffectStateManager** manager) = 0;
    virtual HRESULT STDMETHODCALLTYPE BeginParameterBlock() = 0;
    virtual D3DXHANDLE STDMETHODCALLTYPE EndParameterBlock() = 0;
    virtual HRESULT STDMETHODCALLTYPE ApplyParameterBlock(D3DXHANDLE block) = 0;
    virtual HRESULT STDMETHODCALLTYPE DeleteParameterBlock(D3DXHANDLE block) = 0;
    virtual HRESULT STDMETHODCALLTYPE CloneEffect(IDirect3DDevice9* device, ID3DXEffect** effect) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetRawValue(D3DXHANDLE parameter, const void* data, UINT byteOffset, UINT bytes) = 0;
};

// The functions, from d3dx9_33.dll. load() is false (and every pointer null) when the DLL or a function is missing; error() says why.
struct Library {
    HRESULT(WINAPI* CreateEffectPool)(ID3DXEffectPool** pool) = nullptr;
    HRESULT(WINAPI* CreateEffect)(IDirect3DDevice9* device, const void* data, UINT size, const D3DXMACRO* defines, void* include, DWORD flags,
                                  ID3DXEffectPool* pool, ID3DXEffect** effect, ID3DXBuffer** errors) = nullptr;
    const char*(WINAPI* GetPixelShaderProfile)(IDirect3DDevice9* device) = nullptr;
    const char*(WINAPI* GetVertexShaderProfile)(IDirect3DDevice9* device) = nullptr;
    HRESULT(WINAPI* DisassembleShader)(const DWORD* shader, BOOL colourCode, const char* comments, ID3DXBuffer** out) = nullptr;
    HRESULT(WINAPI* CreateTextureFromFileInMemoryEx)(IDirect3DDevice9* device, const void* data, UINT size, UINT width, UINT height, UINT mips,
                                                     DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter,
                                                     D3DCOLOR colourKey, void* info, PALETTEENTRY* palette,
                                                     IDirect3DTexture9** texture) = nullptr;
    HRESULT(WINAPI* CreateCubeTextureFromFileInMemoryEx)(IDirect3DDevice9* device, const void* data, UINT size, UINT edge, UINT mips,
                                                         DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter,
                                                         D3DCOLOR colourKey, void* info, PALETTEENTRY* palette,
                                                         IDirect3DCubeTexture9** texture) = nullptr;
    HRESULT(WINAPI* CreateVolumeTextureFromFileInMemoryEx)(IDirect3DDevice9* device, const void* data, UINT size, UINT width, UINT height,
                                                           UINT depth, UINT mips, DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter,
                                                           DWORD mipFilter, D3DCOLOR colourKey, void* info, PALETTEENTRY* palette,
                                                           IDirect3DVolumeTexture9** texture) = nullptr;
};

// D3DX_DEFAULT for sizes / mip counts / filters, D3DX_FROM_FILE for sizes and formats.
constexpr UINT DEFAULT = UINT(-1);
constexpr UINT DEFAULT_NONPOW2 = UINT(-2);
constexpr UINT FROM_FILE = UINT(-3);

// The library, loaded on first use (null when it cannot be).
const Library* library();
const char* libraryError();

}  // namespace d3dx
