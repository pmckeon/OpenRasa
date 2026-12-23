// Heap audit (a diagnostic, built only with -DOPENRASA_HEAPAUDIT=ON): which code holds the process's heap memory.
//
// Every loaded module's import table entries that point at the heap functions (RtlAllocateHeap / RtlReAllocateHeap / RtlFreeHeap, which
// kernel32's HeapAlloc / HeapReAlloc / HeapFree forward to, and kernel32's own HeapFree / HeapReAlloc where they are not forwarders) are
// pointed at hooks that record each live block with the call stack it was made from (RtlCaptureStackBackTrace: needs frame pointers,
// so the audit build compiles with /Oy-). The static C runtime's malloc / operator new and the statically linked Python go through the
// exe's own import table; d3d9.dll and the driver through theirs (their stacks stop where their code has no frame pointers, but the
// first frame - the caller - is right). Modules loaded later are patched by a rescan once a second. Blocks made before a module was
// patched are not counted (their frees are ignored).
//
// OPENRASA_HEAPAUDIT=<seconds>[,<seconds>...] writes heapaudit_<seconds>.txt into the working directory at those times after start:
// per call stack the live bytes and blocks, frames as <module>+<offset>, and the VirtualAlloc reservations of 1 MB or more ("V" lines;
// thread stacks and heap segments are made inside ntdll and do not show); tools/heapaudit.py resolves them with OpenRasa.map.
// The bookkeeping lives in VirtualAlloc'd memory (about 160 MB of address space) and never calls the heap.
// Build: cmake --preset release-xp -B out/build/release-xp-audit -DOPENRASA_HEAPAUDIT=ON (from the XP compiler environment).
#if defined(_WIN32) && defined(OPENRASA_HEAPAUDIT)
#include <windows.h>
#include "DevEnv.h"
#include <psapi.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

typedef PVOID(NTAPI* AllocFn)(PVOID, ULONG, SIZE_T);
typedef PVOID(NTAPI* ReAllocFn)(PVOID, ULONG, PVOID, SIZE_T);
typedef BOOLEAN(NTAPI* RtlFreeFn)(PVOID, ULONG, PVOID);
typedef BOOL(WINAPI* K32FreeFn)(HANDLE, DWORD, LPVOID);
typedef LPVOID(WINAPI* K32ReAllocFn)(HANDLE, DWORD, LPVOID, SIZE_T);
typedef USHORT(WINAPI* CaptureFn)(ULONG, ULONG, PVOID*, PULONG);
typedef LPVOID(WINAPI* VAllocFn)(LPVOID, SIZE_T, DWORD, DWORD);
typedef BOOL(WINAPI* VFreeFn)(LPVOID, SIZE_T, DWORD);

AllocFn realAlloc = nullptr;
ReAllocFn realReAlloc = nullptr;
RtlFreeFn realFree = nullptr;
K32FreeFn k32Free = nullptr;
K32ReAllocFn k32ReAlloc = nullptr;
CaptureFn capture = nullptr;
VAllocFn realVAlloc[2] = {};      // kernel32's and kernelbase's exports (other modules import either)
VFreeFn realVFree[2] = {};

constexpr int kFrames = 24;
constexpr uint32_t kLiveCap = 1u << 23;      // 8 M live blocks
constexpr uint32_t kStackCap = 1u << 19;     // 512 K distinct stacks

struct Live { uintptr_t ptr; uint32_t size; uint32_t stack; };
struct Stack { uint32_t hash; uint32_t frames; void* pc[kFrames]; int64_t bytes; int64_t blocks; int64_t peakBytes; };

Live* live = nullptr;
Stack* stacks = nullptr;
uint32_t* stackIndex = nullptr;              // open addressing over stack ids + 1
uint32_t stackCount = 0;
uint32_t liveCount = 0;
int64_t untrackedFrees = 0, overflow = 0;
CRITICAL_SECTION lock;
bool ready = false;

void* reserve(size_t bytes) {
    VAllocFn va = realVAlloc[0] ? realVAlloc[0] : &VirtualAlloc;
    return va(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

void release(void* p) {
    VFreeFn vf = realVFree[0] ? realVFree[0] : &VirtualFree;
    vf(p, 0, MEM_RELEASE);
}

// Address space reservations of 1 MB or more (VirtualAlloc with MEM_RESERVE), with the stack that made them.
struct Reservation { uintptr_t base; uint32_t size; uint32_t stack; };
constexpr int kReservations = 8192;
Reservation reservations[kReservations];
int reservationCount = 0;

uint32_t hashPtr(uintptr_t p) { uint32_t x = uint32_t(p) * 2654435761u; return x ^ (x >> 15); }

uint32_t stackFor(void** pc, uint32_t n) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; ++i) h = (h ^ uint32_t(uintptr_t(pc[i]))) * 16777619u;
    for (uint32_t i = h & (2 * kStackCap - 1);; i = (i + 1) & (2 * kStackCap - 1)) {
        uint32_t id = stackIndex[i];
        if (id == 0) {
            if (stackCount >= kStackCap - 1) return 0;          // stack 0 = "table full"
            id = ++stackCount;
            Stack& s = stacks[id];
            s.hash = h; s.frames = n;
            std::memcpy(s.pc, pc, n * sizeof(void*));
            stackIndex[i] = id;
            return id;
        }
        const Stack& s = stacks[id];
        if (s.hash == h && s.frames == n && std::memcmp(s.pc, pc, n * sizeof(void*)) == 0) return id;
    }
}

void addLive(void* p, SIZE_T size, uint32_t stack) {
    if (liveCount >= kLiveCap - kLiveCap / 4) { ++overflow; return; }
    for (uint32_t i = hashPtr(uintptr_t(p)) & (kLiveCap - 1);; i = (i + 1) & (kLiveCap - 1)) {
        if (live[i].ptr == 0 || live[i].ptr == uintptr_t(p)) {
            if (live[i].ptr == 0) ++liveCount;
            else { Stack& o = stacks[live[i].stack]; o.bytes -= live[i].size; --o.blocks; }
            live[i] = { uintptr_t(p), uint32_t(size), stack };
            Stack& s = stacks[stack];
            s.bytes += size; ++s.blocks;
            if (s.bytes > s.peakBytes) s.peakBytes = s.bytes;
            return;
        }
    }
}

void removeLive(void* p) {
    uint32_t i = hashPtr(uintptr_t(p)) & (kLiveCap - 1);
    for (;; i = (i + 1) & (kLiveCap - 1)) {
        if (live[i].ptr == 0) { ++untrackedFrees; return; }
        if (live[i].ptr == uintptr_t(p)) break;
    }
    Stack& s = stacks[live[i].stack];
    s.bytes -= live[i].size; --s.blocks;
    --liveCount;
    // backward-shift deletion (linear probing without tombstones)
    uint32_t j = i;
    for (;;) {
        live[i].ptr = 0;
        for (;;) {
            j = (j + 1) & (kLiveCap - 1);
            if (live[j].ptr == 0) return;
            uint32_t k = hashPtr(live[j].ptr) & (kLiveCap - 1);
            if (i <= j ? (i < k && k <= j) : (i < k || k <= j)) continue;
            break;
        }
        live[i] = live[j];
        i = j;
    }
}

// The hooks. The bookkeeping never calls the heap, so a hook cannot re-enter itself.
uint32_t captureStack() {
    void* pc[kFrames];
    USHORT n = capture ? capture(0, kFrames, pc, nullptr) : 0;     // the hook's own frames come first (heapaudit.py skips them)
    return stackFor(pc, n);
}

PVOID NTAPI hookAlloc(PVOID heap, ULONG flags, SIZE_T size) {
    PVOID p = realAlloc(heap, flags, size);
    if (p && ready) {
        uint32_t s = captureStack();
        EnterCriticalSection(&lock);
        addLive(p, size, s);
        LeaveCriticalSection(&lock);
    }
    return p;
}

PVOID NTAPI hookReAlloc(PVOID heap, ULONG flags, PVOID old, SIZE_T size) {
    PVOID p = realReAlloc(heap, flags, old, size);
    if (p && ready) {
        uint32_t s = captureStack();
        EnterCriticalSection(&lock);
        if (old) removeLive(old);
        addLive(p, size, s);
        LeaveCriticalSection(&lock);
    }
    return p;
}

LPVOID WINAPI hookK32ReAlloc(HANDLE heap, DWORD flags, LPVOID old, SIZE_T size) {
    LPVOID p = k32ReAlloc(heap, flags, old, size);
    if (p && ready) {
        uint32_t s = captureStack();
        EnterCriticalSection(&lock);
        if (old) removeLive(old);
        addLive(p, size, s);
        LeaveCriticalSection(&lock);
    }
    return p;
}

BOOLEAN NTAPI hookFree(PVOID heap, ULONG flags, PVOID p) {
    if (p && ready) { EnterCriticalSection(&lock); removeLive(p); LeaveCriticalSection(&lock); }
    return realFree(heap, flags, p);
}

BOOL WINAPI hookK32Free(HANDLE heap, DWORD flags, LPVOID p) {
    if (p && ready) { EnterCriticalSection(&lock); removeLive(p); LeaveCriticalSection(&lock); }
    return k32Free(heap, flags, p);
}

template <int I>
LPVOID WINAPI hookVAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protect) {
    LPVOID p = realVAlloc[I](address, size, type, protect);
    if (p && ready && (type & MEM_RESERVE) && size >= (1u << 20)) {
        uint32_t s = captureStack();
        EnterCriticalSection(&lock);
        if (reservationCount < kReservations) reservations[reservationCount++] = { uintptr_t(p), uint32_t(size), s };
        LeaveCriticalSection(&lock);
    }
    return p;
}

template <int I>
BOOL WINAPI hookVFree(LPVOID address, SIZE_T size, DWORD type) {
    if (address && ready && (type & MEM_RELEASE)) {
        EnterCriticalSection(&lock);
        for (int i = 0; i < reservationCount; ++i)
            if (reservations[i].base == uintptr_t(address)) { reservations[i] = reservations[--reservationCount]; break; }
        LeaveCriticalSection(&lock);
    }
    return realVFree[I](address, size, type);
}

const VAllocFn hookVAlloc0 = &hookVAlloc<0>, hookVAlloc1 = &hookVAlloc<1>;
const VFreeFn hookVFree0 = &hookVFree<0>, hookVFree1 = &hookVFree<1>;

HMODULE ntdll = nullptr, kernel32 = nullptr, kernelbase = nullptr;

void patchModule(HMODULE m) {
    if (!m || m == ntdll || m == kernel32 || m == kernelbase) return;
    auto* base = reinterpret_cast<uint8_t*>(m);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return;
    for (auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        for (auto* t = reinterpret_cast<uintptr_t*>(base + imp->FirstThunk); *t; ++t) {
            uintptr_t to = 0;
            if (*t == uintptr_t(realAlloc)) to = uintptr_t(&hookAlloc);
            else if (*t == uintptr_t(realReAlloc)) to = uintptr_t(&hookReAlloc);
            else if (*t == uintptr_t(realFree)) to = uintptr_t(&hookFree);
            else if (k32Free && *t == uintptr_t(k32Free)) to = uintptr_t(&hookK32Free);
            else if (k32ReAlloc && *t == uintptr_t(k32ReAlloc)) to = uintptr_t(&hookK32ReAlloc);
            else if (realVAlloc[0] && *t == uintptr_t(realVAlloc[0])) to = uintptr_t(hookVAlloc0);
            else if (realVAlloc[1] && *t == uintptr_t(realVAlloc[1])) to = uintptr_t(hookVAlloc1);
            else if (realVFree[0] && *t == uintptr_t(realVFree[0])) to = uintptr_t(hookVFree0);
            else if (realVFree[1] && *t == uintptr_t(realVFree[1])) to = uintptr_t(hookVFree1);
            if (!to) continue;
            DWORD old;
            if (VirtualProtect(t, sizeof *t, PAGE_READWRITE, &old)) { *t = to; VirtualProtect(t, sizeof *t, old, &old); }
        }
    }
}

void patchAll() {
    HMODULE mods[1024]; DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return;
    for (DWORD i = 0; i < need / sizeof(HMODULE) && i < 1024; ++i) patchModule(mods[i]);
}

// Module name + offset of an address (resolved at dump time).
void describe(void* pc, char* out, size_t n) {
    HMODULE m = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &m) && m) {
        char path[MAX_PATH]; DWORD l = GetModuleFileNameA(m, path, MAX_PATH);
        const char* name = path;
        for (DWORD i = 0; i < l; ++i) if (path[i] == '\\' || path[i] == '/') name = path + i + 1;
        std::snprintf(out, n, "%s+%lx", name, (unsigned long)(uintptr_t(pc) - uintptr_t(m)));
    } else {
        std::snprintf(out, n, "?%p", pc);
    }
}

void dump(int seconds) {
    // Copy the table under the lock, write it without (fprintf uses the heap).
    EnterCriticalSection(&lock);
    uint32_t n = stackCount;
    Stack* copy = static_cast<Stack*>(reserve(size_t(n + 1) * sizeof(Stack)));
    if (copy) std::memcpy(copy, stacks, size_t(n + 1) * sizeof(Stack));
    uint32_t blocks = liveCount; int64_t frees = untrackedFrees, over = overflow;
    int nres = reservationCount;
    Reservation* res = static_cast<Reservation*>(reserve(size_t(nres + 1) * sizeof(Reservation)));
    if (res) std::memcpy(res, reservations, size_t(nres) * sizeof(Reservation));
    LeaveCriticalSection(&lock);
    if (!copy) return;
    int64_t total = 0;
    for (uint32_t i = 0; i <= n; ++i) total += copy[i].bytes;
    char name[64]; std::snprintf(name, sizeof name, "heapaudit_%d.txt", seconds);
    if (FILE* f = std::fopen(name, "w")) {
        std::fprintf(f, "# live %lld bytes in %u blocks, %u stacks; untracked frees %lld, table overflow %lld\n",
                     (long long)total, blocks, n, (long long)frees, (long long)over);
        PROCESS_MEMORY_COUNTERS_EX pmc{}; pmc.cb = sizeof pmc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof pmc))
            std::fprintf(f, "# private %llu MB\n", (unsigned long long)(pmc.PrivateUsage >> 20));
        for (uint32_t i = 0; i <= n; ++i) {
            const Stack& s = copy[i];
            if (s.bytes <= 0 && s.peakBytes < (1 << 20)) continue;
            std::fprintf(f, "%lld %lld %lld", (long long)s.bytes, (long long)s.blocks, (long long)s.peakBytes);
            for (uint32_t k = 0; k < s.frames; ++k) { char d[160]; describe(s.pc[k], d, sizeof d); std::fprintf(f, " %s", d); }
            std::fputc('\n', f);
        }
        // reservations: "V <bytes> <base> <frames>"
        for (int i = 0; res && i < nres; ++i) {
            const Stack& s = copy[res[i].stack <= n ? res[i].stack : 0];
            std::fprintf(f, "V %u %08lx", res[i].size, (unsigned long)res[i].base);
            for (uint32_t k = 0; k < s.frames; ++k) { char d[160]; describe(s.pc[k], d, sizeof d); std::fprintf(f, " %s", d); }
            std::fputc('\n', f);
        }
        std::fclose(f);
    }
    release(copy);
    if (res) release(res);
}

DWORD WINAPI auditThread(LPVOID arg) {
    const char* spec = static_cast<const char*>(arg);
    int times[32]; int count = 0;
    for (const char* c = spec; *c && count < 32;) {
        times[count++] = std::atoi(c);
        while (*c && *c != ',') ++c;
        if (*c == ',') ++c;
    }
    DWORD start = GetTickCount();
    int next = 0;
    while (next < count) {
        Sleep(1000);
        patchAll();                               // modules loaded since (d3d9.dll, the driver, ...)
        if (int(GetTickCount() - start) >= times[next] * 1000) dump(times[next++]);
    }
    return 0;
}

struct Installer {
    Installer() {
        const char* spec = devEnv("OPENRASA_HEAPAUDIT");
        if (!spec || !*spec) return;
        ntdll = GetModuleHandleA("ntdll.dll");
        kernel32 = GetModuleHandleA("kernel32.dll");
        kernelbase = GetModuleHandleA("kernelbase.dll");
        realAlloc = reinterpret_cast<AllocFn>(GetProcAddress(ntdll, "RtlAllocateHeap"));
        realReAlloc = reinterpret_cast<ReAllocFn>(GetProcAddress(ntdll, "RtlReAllocateHeap"));
        realFree = reinterpret_cast<RtlFreeFn>(GetProcAddress(ntdll, "RtlFreeHeap"));
        capture = reinterpret_cast<CaptureFn>(GetProcAddress(ntdll, "RtlCaptureStackBackTrace"));
        // kernel32's own HeapFree / HeapReAlloc when they are not forwarders to ntdll (other modules' tables may hold them).
        auto k32free = reinterpret_cast<K32FreeFn>(GetProcAddress(kernel32, "HeapFree"));
        auto k32realloc = reinterpret_cast<K32ReAllocFn>(GetProcAddress(kernel32, "HeapReAlloc"));
        if (uintptr_t(k32free) != uintptr_t(realFree)) k32Free = k32free;
        if (uintptr_t(k32realloc) != uintptr_t(realReAlloc)) k32ReAlloc = k32realloc;
        if (!realAlloc || !realReAlloc || !realFree) return;
        realVAlloc[0] = reinterpret_cast<VAllocFn>(GetProcAddress(kernel32, "VirtualAlloc"));
        realVFree[0] = reinterpret_cast<VFreeFn>(GetProcAddress(kernel32, "VirtualFree"));
        if (kernelbase) {
            realVAlloc[1] = reinterpret_cast<VAllocFn>(GetProcAddress(kernelbase, "VirtualAlloc"));
            realVFree[1] = reinterpret_cast<VFreeFn>(GetProcAddress(kernelbase, "VirtualFree"));
            if (realVAlloc[1] == realVAlloc[0]) realVAlloc[1] = nullptr;
            if (realVFree[1] == realVFree[0]) realVFree[1] = nullptr;
        }
        live = static_cast<Live*>(reserve(size_t(kLiveCap) * sizeof(Live)));
        stacks = static_cast<Stack*>(reserve(size_t(kStackCap) * sizeof(Stack)));
        stackIndex = static_cast<uint32_t*>(reserve(size_t(2 * kStackCap) * sizeof(uint32_t)));
        if (!live || !stacks || !stackIndex) return;
        InitializeCriticalSection(&lock);
        patchAll();
        ready = true;
        CreateThread(nullptr, 0, auditThread, const_cast<char*>(spec), 0, nullptr);
    }
};

#pragma warning(disable : 4073)
#pragma init_seg(lib)
Installer installer;

}   // namespace
#endif
