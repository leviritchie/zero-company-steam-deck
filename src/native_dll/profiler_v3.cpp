// SWZC_DeckProfiler v3.0 — Temporary Native C++20 Profiler Proxy DLL (version_prof.dll)
// Measures EXACT ground-truth hotspots on Star Wars: Zero Company (UE 5.6.1 Build 26445778):
//   1. Keeps Pillar 1 per-material quality split active (so we profile the exact v2.0 workload!)
//   2. QPC CPU tick/call profiling of:
//        - FActorComponentTickFunction::ExecuteTick (0x06DF9390) per UClass*
//        - FActorTickFunction::ExecuteTick          (0x06BAC890) per UClass*
//        - ProcessLocalScriptFunction               (0x045B8520) per UFunction*
//        - SWidget::Paint                           (0x047B56B0) per vtable
//   3. RDG Sub-Pass execution counters & CPU time (7 candidate passes w/o CVars)
//   4. DX12 PSO + DXIL Pixel Shader capture & draw/triangle attribution via D3D12CreateDevice hook
//
// Controlled via %SWZC_PROF_DIR%\prof_cmd.txt (default: <game exe dir>\SWZC_Prof\prof_cmd.txt):
//   Write "RESET" or "DUMP:<tag>" — background thread consumes command & writes dumps cleanly.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <atomic>

// ---------------------------------------------------------------------------
// Standard version.dll forwarding exports
// ---------------------------------------------------------------------------
static HMODULE g_realVersion = nullptr;
static SRWLOCK g_verLock = SRWLOCK_INIT;

static HMODULE GetRealVersion() {
    AcquireSRWLockShared(&g_verLock);
    HMODULE m = g_realVersion;
    ReleaseSRWLockShared(&g_verLock);
    if (m) return m;
    AcquireSRWLockExclusive(&g_verLock);
    if (!g_realVersion) {
        wchar_t sysDir[MAX_PATH] = {};
        GetSystemDirectoryW(sysDir, MAX_PATH);
        std::wstring p = std::wstring(sysDir) + L"\\version.dll";
        g_realVersion = LoadLibraryW(p.c_str());
    }
    m = g_realVersion;
    ReleaseSRWLockExclusive(&g_verLock);
    return m;
}

template <typename Fn>
static Fn ResolveVer(const char* name) {
    HMODULE m = GetRealVersion();
    return m ? reinterpret_cast<Fn>(GetProcAddress(m, name)) : nullptr;
}

#define FWD_BOOL_EXPORT(name, sig, args) \
    extern "C" BOOL WINAPI Proxy_##name sig { \
        using Fn = BOOL(WINAPI*) sig; \
        static Fn fn = ResolveVer<Fn>(#name); \
        return fn ? fn args : FALSE; \
    }
#define FWD_DWORD_EXPORT(name, sig, args) \
    extern "C" DWORD WINAPI Proxy_##name sig { \
        using Fn = DWORD(WINAPI*) sig; \
        static Fn fn = ResolveVer<Fn>(#name); \
        return fn ? fn args : 0; \
    }

FWD_BOOL_EXPORT(GetFileVersionInfoA, (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD_BOOL_EXPORT(GetFileVersionInfoW, (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD_BOOL_EXPORT(GetFileVersionInfoByHandle, (DWORD a, HANDLE b, LPVOID* c, PUINT d), (a, b, c, d))
FWD_BOOL_EXPORT(GetFileVersionInfoExA, (DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD_BOOL_EXPORT(GetFileVersionInfoExW, (DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD_DWORD_EXPORT(GetFileVersionInfoSizeA, (LPCSTR a, LPDWORD b), (a, b))
FWD_DWORD_EXPORT(GetFileVersionInfoSizeW, (LPCWSTR a, LPDWORD b), (a, b))
FWD_DWORD_EXPORT(GetFileVersionInfoSizeExA, (DWORD a, LPCSTR b, LPDWORD c), (a, b, c))
FWD_DWORD_EXPORT(GetFileVersionInfoSizeExW, (DWORD a, LPCWSTR b, LPDWORD c), (a, b, c))
FWD_DWORD_EXPORT(VerFindFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerFindFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerInstallFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerInstallFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD_DWORD_EXPORT(VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD_BOOL_EXPORT(VerQueryValueA, (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD_BOOL_EXPORT(VerQueryValueW, (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

// ---------------------------------------------------------------------------
// Paths & Logging
// ---------------------------------------------------------------------------
static wchar_t kOutDir[MAX_PATH] = {};
static wchar_t kDxilDir[MAX_PATH] = {};
static wchar_t kCmdPath[MAX_PATH] = {};
static SRWLOCK g_logLock = SRWLOCK_INIT;
static wchar_t g_logPath[MAX_PATH] = {};

static void LogLine(const char* fmt, ...) {
    if (!g_logPath[0]) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    size_t len = strlen(buf);
    buf[len++] = '\n';
    buf[len] = '\0';
    AcquireSRWLockExclusive(&g_logLock);
    HANDLE h = CreateFileW(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, buf, static_cast<DWORD>(len), &w, nullptr);
        CloseHandle(h);
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

static inline int64_t QpcNow() {
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}
static int64_t g_qpcFreq = 1;

// ---------------------------------------------------------------------------
// Trampoline & AOB Helpers
// ---------------------------------------------------------------------------
static bool WriteAbsJmp14(void* target, void* detour) {
    DWORD oldProt = 0;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    uint8_t stub[14] = {0xFF, 0x25, 0, 0, 0, 0};
    uint64_t addr = reinterpret_cast<uint64_t>(detour);
    memcpy(stub + 6, &addr, 8);
    memcpy(target, stub, 14);
    FlushInstructionCache(GetCurrentProcess(), target, 14);
    DWORD dummy = 0;
    VirtualProtect(target, 16, oldProt, &dummy);
    return true;
}

static void* InstallTrampoline(void* target, void* detour, size_t stealLen, void** origOut = nullptr) {
    if (!target || stealLen < 14 || stealLen > 32) return nullptr;
    uint8_t* tramp = reinterpret_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) return nullptr;
    memcpy(tramp, target, stealLen);
    tramp[stealLen] = 0xFF;
    tramp[stealLen + 1] = 0x25;
    memset(tramp + stealLen + 2, 0, 4);
    uint64_t retAddr = reinterpret_cast<uint64_t>(target) + stealLen;
    memcpy(tramp + stealLen + 6, &retAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);

    // Publish trampoline pointer BEFORE overwriting target so concurrent callers NEVER see nullptr!
    if (origOut) {
        *origOut = tramp;
        std::atomic_thread_fence(std::memory_order_release);
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(target, stealLen, PAGE_EXECUTE_READWRITE, &oldProt)) return nullptr;
    uint8_t patch[32];
    memset(patch, 0x90, stealLen);
    patch[0] = 0xFF;
    patch[1] = 0x25;
    memset(patch + 2, 0, 4);
    uint64_t dAddr = reinterpret_cast<uint64_t>(detour);
    memcpy(patch + 6, &dAddr, 8);
    memcpy(target, patch, stealLen);
    FlushInstructionCache(GetCurrentProcess(), target, stealLen);
    DWORD dummy = 0;
    VirtualProtect(target, stealLen, oldProt, &dummy);
    return tramp;
}

static bool ParsePattern(const char* pat, uint8_t* bytes, uint8_t* mask, size_t& outLen) {
    outLen = 0;
    const char* p = pat;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (*p == '?') { bytes[outLen] = 0; mask[outLen] = 0; ++p; if (*p == '?') ++p; }
        else { unsigned int v = 0; if (sscanf_s(p, "%2x", &v) != 1) return false; bytes[outLen] = (uint8_t)v; mask[outLen] = 1; p += 2; }
        if (++outLen >= 64) break;
    }
    return outLen > 0;
}

static uint8_t* FindPatternInModule(HMODULE mod, const char* pat) {
    uint8_t bytes[64], mask[64];
    size_t len = 0;
    if (!ParsePattern(pat, bytes, mask, len)) return nullptr;
    auto base = reinterpret_cast<uint8_t*>(mod);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (memcmp(sec->Name, ".text", 5) != 0) continue;
        uint8_t* start = base + sec->VirtualAddress;
        size_t size = sec->Misc.VirtualSize;
        if (size < len) continue;
        for (size_t off = 0; off <= size - len; ++off) {
            bool ok = true;
            for (size_t j = 0; j < len; ++j) if (mask[j] && start[off + j] != bytes[j]) { ok = false; break; }
            if (ok) return start + off;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// UE 5.6.1 Helpers + Pillar 1 Material Quality Split (kept active!)
// ---------------------------------------------------------------------------
struct FString { wchar_t* Data = nullptr; int32_t Num = 0; int32_t Max = 0; };
using FnGetPathName = FString* (__fastcall*)(const void* Obj, FString* OutStr, const void* StopOuter);
using FnFMemoryFree = void(__fastcall*)(void* Ptr);
using FnGetMatRes = void* (__fastcall*)(const void* Obj, int32_t FeatureLevel, uint8_t QualityLevel);

static uintptr_t g_exeBase = 0;
static FnGetPathName g_getPathName = nullptr;
static FnFMemoryFree g_ueFree = nullptr;
static const uint8_t* g_globalMatQuality = nullptr;
static SRWLOCK g_matLock = SRWLOCK_INIT;
static std::unordered_map<const void*, uint8_t> g_matCache;

static bool SafeGetPathName(const void* obj, FString* out) {
    __try { g_getPathName(obj, out, nullptr); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void SafeUeFree(void* ptr) {
    if (!ptr) return;
    __try { g_ueFree(ptr); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static const void* SafeReadPtr(const void* base, size_t off) {
    __try { return *reinterpret_cast<const void* const*>(reinterpret_cast<const uint8_t*>(base) + off); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static std::string ObjPathSafe(const void* obj) {
    if (!obj || !g_getPathName || !g_ueFree) return "<null>";
    FString path;
    if (!SafeGetPathName(obj, &path)) return "<exc>";
    std::string out;
    if (path.Data && path.Num > 1 && path.Num < 2048) {
        out.reserve(static_cast<size_t>(path.Num));
        for (int32_t i = 0; i < path.Num - 1; ++i) {
            wchar_t ch = path.Data[i];
            out.push_back((ch < 128) ? static_cast<char>(ch) : '_');
        }
    }
    SafeUeFree(path.Data);
    return out.empty() ? "<empty>" : out;
}

static bool ContainsAnyLower(const std::string& s, const char* const* needles, size_t count) {
    for (size_t i = 0; i < count; ++i) if (s.find(needles[i]) != std::string::npos) return true;
    return false;
}

static uint8_t ClassifyMaterial(const void* obj) {
    std::string lower = ObjPathSafe(obj);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c){ return (char)::tolower(c); });
    static const char* const kHero[] = {
        "/characters/","mm_ch_","mi_ch_","skin","_head","/head","head_","hair","eyeball","eye_","_eye",
        "iris","cornea","lash","brow","teeth","tongue","_face","/face","face_","beard","stubble",
        "armor","/weapons/","weapon","blaster","lightsaber","saber","droid","astromech","hologram",
        "holo_","_holo","portrait","hawks","togruta","twilek","metahuman","cloak","cape","cloth",
        "/ui/","/slate/","tactical/targeting","mm_movement","tactical_outlines"
    };
    static const char* const kWorld[] = {
        "/environments/","mm_landscapes","mm_rocks","mm_foliage","mm_decals","cliffrock","embankment",
        "girder","greeb","easyfog","hideableflash","procplanet"
    };
    if (ContainsAnyLower(lower, kWorld, sizeof(kWorld)/sizeof(kWorld[0]))) return 0;
    if (ContainsAnyLower(lower, kHero, sizeof(kHero)/sizeof(kHero[0]))) return 2;
    return 0;
}

static uint8_t GetTargetQuality(const void* obj, uint8_t reqQ) {
    uint8_t globalQ = g_globalMatQuality ? *g_globalMatQuality : 0;
    if (globalQ != 0 || (reqQ != 4 && reqQ != 0)) return (reqQ == 4) ? globalQ : reqQ;
    AcquireSRWLockShared(&g_matLock);
    auto it = g_matCache.find(obj);
    if (it != g_matCache.end()) { uint8_t q = it->second; ReleaseSRWLockShared(&g_matLock); return q; }
    ReleaseSRWLockShared(&g_matLock);
    uint8_t q = ClassifyMaterial(obj);
    AcquireSRWLockExclusive(&g_matLock);
    if (g_matCache.size() > 65536) g_matCache.clear();
    g_matCache.emplace(obj, q);
    ReleaseSRWLockExclusive(&g_matLock);
    return q;
}

static void* __fastcall LookupMatRes(void* const* arrData, int32_t arrNum, int32_t fl, uint8_t targetQ) {
    if (!arrData || arrNum <= 0 || arrNum > 256) return nullptr;
    void* fb = nullptr;
    for (int32_t i = 0; i < arrNum; ++i) {
        auto res = reinterpret_cast<uint8_t*>(arrData[i]);
        if (!res || *reinterpret_cast<int32_t*>(res + 0x24) != fl) continue;
        uint8_t ql = *(res + 0x20);
        if (ql == targetQ) return res;
        if (ql == 4) fb = res;
    }
    if (!fb && targetQ != 0) {
        for (int32_t i = 0; i < arrNum; ++i) {
            auto res = reinterpret_cast<uint8_t*>(arrData[i]);
            if (res && *reinterpret_cast<int32_t*>(res + 0x24) == fl && *(res + 0x20) == 0) return res;
        }
    }
    return fb;
}

static void* __fastcall Hook_UMat_Get(const void* self, int32_t fl, uint8_t reqQ) {
    if (!self) return nullptr;
    uint8_t q = GetTargetQuality(self, reqQ);
    auto p = reinterpret_cast<const uint8_t*>(self);
    return LookupMatRes(*reinterpret_cast<void* const* const*>(p + 0x260), *reinterpret_cast<const int32_t*>(p + 0x268), fl, q);
}

static void* __fastcall Hook_UMI_Get(const void* self, int32_t fl, uint8_t reqQ) {
    if (!self) return nullptr;
    uint8_t q = GetTargetQuality(self, reqQ);
    auto p = reinterpret_cast<const uint8_t*>(self);
    if (*(p + 0x170) & 1) {
        return LookupMatRes(*reinterpret_cast<void* const* const*>(p + 0x2D8), *reinterpret_cast<const int32_t*>(p + 0x2E0), fl, q);
    }
    const void* parent = *reinterpret_cast<const void* const*>(p + 0x128);
    if (!parent) return nullptr;
    auto vt = *reinterpret_cast<void* const* const*>(parent);
    auto fn = reinterpret_cast<FnGetMatRes>(vt[0x368 / 8]);
    return fn ? fn(parent, fl, q) : nullptr;
}

// ---------------------------------------------------------------------------
// Profiler Counters (CPU Ticks, Blueprint, Slate, RDG Passes)
// ---------------------------------------------------------------------------
struct StatEntry { uint64_t calls = 0; int64_t ticks = 0; };
static SRWLOCK g_profLock = SRWLOCK_INIT;
static std::unordered_map<const void*, StatEntry> g_compStats;
static std::unordered_map<const void*, StatEntry> g_actorStats;
static std::unordered_map<const void*, StatEntry> g_bpStats;
static std::unordered_map<const void*, StatEntry> g_slateStats;
static std::atomic<int64_t> g_profResetQpc{0};
static std::atomic<bool> g_profEnabled{false};
static std::atomic<uint64_t> g_rdgCalls[7];
static std::atomic<int64_t> g_rdgTicks[7];
static const char* const kRdgNames[7] = {
    "RenderTranslucencyLightingVolume",
    "RenderDistortion",
    "RenderLightShaftOcclusion",
    "RenderLightShaftBloom",
    "RenderLightFunctionForMaterial",
    "RenderSingleLayerWaterReflections",
    "RenderHologramVelocities",
};

// Re-entrancy guard for ProcessLocalScriptFunction (recursive BP calls!)
static thread_local int t_bpDepth = 0;
static thread_local int t_slateDepth = 0;

using FnTickExec = void(__fastcall*)(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent);
using FnBPExec = void(__fastcall*)(void* ctx, void* stack, void* result);
using FnSlatePaint = int32_t(__fastcall*)(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8);
using FnRdg4 = void(__fastcall*)(void* a, void* b, void* c, void* d);
using FnRdg6 = void(__fastcall*)(void* a, void* b, void* c, void* d, void* e, void* f);

static FnTickExec g_origCompTick = nullptr;
static FnTickExec g_origActorTick = nullptr;
static FnBPExec g_origBP = nullptr;
static FnSlatePaint g_origSlatePaint = nullptr;
static void* g_origRdg[7] = {};

static inline void RecordStat(std::unordered_map<const void*, StatEntry>& map, const void* key, int64_t dt) {
    if (!key) return;
    AcquireSRWLockExclusive(&g_profLock);
    auto& e = map[key];
    e.calls++;
    e.ticks += dt;
    ReleaseSRWLockExclusive(&g_profLock);
}

static void __fastcall Hook_CompTick(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent) {
    if (!g_profEnabled.load(std::memory_order_relaxed)) {
        g_origCompTick(self, dt, tickType, myThread, graphEvent);
        return;
    }
    const void* target = SafeReadPtr(self, 0x28);
    const void* cls = target ? SafeReadPtr(target, 0x10) : nullptr;
    int64_t t0 = QpcNow();
    g_origCompTick(self, dt, tickType, myThread, graphEvent);
    RecordStat(g_compStats, cls, QpcNow() - t0);
}

static void __fastcall Hook_ActorTick(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent) {
    if (!g_profEnabled.load(std::memory_order_relaxed)) {
        g_origActorTick(self, dt, tickType, myThread, graphEvent);
        return;
    }
    const void* target = SafeReadPtr(self, 0x28);
    const void* cls = target ? SafeReadPtr(target, 0x10) : nullptr;
    int64_t t0 = QpcNow();
    g_origActorTick(self, dt, tickType, myThread, graphEvent);
    RecordStat(g_actorStats, cls, QpcNow() - t0);
}

static void __fastcall Hook_BP(void* ctx, void* stack, void* result) {
    if (!g_profEnabled.load(std::memory_order_relaxed)) {
        g_origBP(ctx, stack, result);
        return;
    }
    const void* node = stack ? SafeReadPtr(stack, 0x10) : nullptr;
    bool top = (t_bpDepth == 0);
    t_bpDepth++;
    int64_t t0 = QpcNow();
    g_origBP(ctx, stack, result);
    int64_t dt = QpcNow() - t0;
    t_bpDepth--;
    AcquireSRWLockExclusive(&g_profLock);
    if (node) {
        auto& e = g_bpStats[node];
        e.calls++;
        if (top) e.ticks += dt;
    }
    ReleaseSRWLockExclusive(&g_profLock);
}

static int32_t __fastcall Hook_SlatePaint(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8) {
    if (!g_profEnabled.load(std::memory_order_relaxed)) {
        return g_origSlatePaint(a1, a2, a3, a4, a5, a6, a7, a8);
    }
    const void* vt = a1 ? SafeReadPtr(a1, 0) : nullptr;
    bool top = (t_slateDepth == 0);
    t_slateDepth++;
    int64_t t0 = QpcNow();
    int32_t r = g_origSlatePaint(a1, a2, a3, a4, a5, a6, a7, a8);
    int64_t dt = QpcNow() - t0;
    t_slateDepth--;
    AcquireSRWLockExclusive(&g_profLock);
    if (vt) {
        auto& e = g_slateStats[vt];
        e.calls++;
        if (top) e.ticks += dt;
    }
    ReleaseSRWLockExclusive(&g_profLock);
    return r;
}

// ABI-agnostic 22-byte machine-code counter stub:
//   +0..+7  : F0 48 FF 05 18 00 00 00  (lock inc qword ptr [rip + 0x18] -> stub+32)
//   +8..+21 : FF 25 00 00 00 00 <orig> (jmp qword ptr [rip + 0] to trampoline)
//   +32..+39: uint64_t counter
// Zero registers, zero stack, zero XMM clobbered!
static uint64_t* g_rdgStubCounters[7] = {};
static const struct { uintptr_t rva; size_t steal; } kRdgTargets[7] = {
    {0x05DFCD00, 15}, {0x0562F110, 16}, {0x057E4030, 15}, {0x057E49E0, 17},
    {0x057B1190, 15}, {0x05D93650, 17}, {0x055479C0, 20},
};

static uint64_t* InstallRdgCounterStub(void* target, size_t stealLen) {
    if (!target || stealLen < 14 || stealLen > 32) return nullptr;
    // 1. Allocate stolen-bytes trampoline back to target + stealLen
    uint8_t* tramp = reinterpret_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) return nullptr;
    memcpy(tramp, target, stealLen);
    tramp[stealLen] = 0xFF;
    tramp[stealLen + 1] = 0x25;
    memset(tramp + stealLen + 2, 0, 4);
    uint64_t retAddr = reinterpret_cast<uint64_t>(target) + stealLen;
    memcpy(tramp + stealLen + 6, &retAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);

    // 2. Allocate counter stub that jumps to tramp
    uint8_t* stub = reinterpret_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!stub) return nullptr;
    memset(stub, 0, 64);
    const uint8_t incOp[8] = {0xF0, 0x48, 0xFF, 0x05, 0x18, 0x00, 0x00, 0x00};
    memcpy(stub, incOp, 8);
    stub[8] = 0xFF;
    stub[9] = 0x25;
    memset(stub + 10, 0, 4);
    uint64_t trampAddr = reinterpret_cast<uint64_t>(tramp);
    memcpy(stub + 14, &trampAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), stub, 64);

    // 3. Patch target -> stub
    DWORD oldProt = 0;
    if (!VirtualProtect(target, stealLen, PAGE_EXECUTE_READWRITE, &oldProt)) return nullptr;
    uint8_t patch[32];
    memset(patch, 0x90, stealLen);
    patch[0] = 0xFF;
    patch[1] = 0x25;
    memset(patch + 2, 0, 4);
    uint64_t sAddr = reinterpret_cast<uint64_t>(stub);
    memcpy(patch + 6, &sAddr, 8);
    memcpy(target, patch, stealLen);
    FlushInstructionCache(GetCurrentProcess(), target, stealLen);
    DWORD dummy = 0;
    VirtualProtect(target, stealLen, oldProt, &dummy);

    return reinterpret_cast<uint64_t*>(stub + 32);
}

// ---------------------------------------------------------------------------
// DX12 PSO & DXIL Pixel Shader Capturer
// ---------------------------------------------------------------------------
struct PsInfo {
    uint64_t hash = 0;
    std::vector<uint8_t> dxil;
    uint32_t rtvCount = 0;
    uint32_t blendEnable = 0;
    uint32_t vsSize = 0;
    std::atomic<uint64_t> draws{0};
    std::atomic<uint64_t> tris{0};
};

static SRWLOCK g_dxLock = SRWLOCK_INIT;
static std::unordered_map<uint64_t, PsInfo*> g_psByHash;
static std::unordered_map<ID3D12PipelineState*, PsInfo*> g_psoToPs;
static thread_local PsInfo* t_boundPs = nullptr;
static std::atomic<uint64_t> g_dxTotalDraws{0};
static std::atomic<uint64_t> g_dxTotalPsos{0};
static std::atomic<bool> g_devHooked{false};
static std::atomic<bool> g_clHooked{false};

static uint64_t Fnv1a64(const void* data, size_t len) {
    auto p = static_cast<const uint8_t*>(data);
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

static void RegisterPsoPs(ID3D12PipelineState* pso, const void* psData, size_t psLen, size_t vsLen, uint32_t rtvCount, uint32_t blendEn) {
    if (!pso || !psData || psLen < 32 || psLen > 4 * 1024 * 1024) return;
    uint64_t h = Fnv1a64(psData, psLen);
    AcquireSRWLockExclusive(&g_dxLock);
    auto it = g_psByHash.find(h);
    PsInfo* info = nullptr;
    if (it == g_psByHash.end()) {
        info = new PsInfo();
        info->hash = h;
        info->dxil.assign(static_cast<const uint8_t*>(psData), static_cast<const uint8_t*>(psData) + psLen);
        info->rtvCount = rtvCount;
        info->blendEnable = blendEn;
        info->vsSize = static_cast<uint32_t>(vsLen);
        g_psByHash.emplace(h, info);
    } else {
        info = it->second;
    }
    g_psoToPs[pso] = info;
    g_dxTotalPsos.fetch_add(1, std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&g_dxLock);
}

using FnCreateGraphicsPSO = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using FnCreatePSOStream = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);
using FnCreateCmdList = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
using FnCreateCmdList1 = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**);
using FnSetPSO = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using FnDrawIdx = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using FnD3D12CreateDev = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

static FnCreateGraphicsPSO g_origCreateGPSO = nullptr;
static FnCreatePSOStream g_origCreatePSOStream = nullptr;
static FnCreateCmdList g_origCreateCL = nullptr;
static FnCreateCmdList1 g_origCreateCL1 = nullptr;
static FnSetPSO g_origSetPSO = nullptr;
static FnDrawIdx g_origDrawIdx = nullptr;
static FnD3D12CreateDev g_origD3D12CreateDev = nullptr;

static void PatchVtableSlot(void** vtbl, size_t idx, void* detour, void** origOut) {
    DWORD oldProt = 0;
    if (!VirtualProtect(&vtbl[idx], sizeof(void*), PAGE_READWRITE, &oldProt)) return;
    if (origOut && !*origOut) *origOut = vtbl[idx];
    vtbl[idx] = detour;
    DWORD dummy = 0;
    VirtualProtect(&vtbl[idx], sizeof(void*), oldProt, &dummy);
}

static void STDMETHODCALLTYPE Hook_SetPSO(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    g_origSetPSO(cl, pso);
    if (!g_profEnabled.load(std::memory_order_relaxed)) { t_boundPs = nullptr; return; }
    if (!pso) { t_boundPs = nullptr; return; }
    AcquireSRWLockShared(&g_dxLock);
    auto it = g_psoToPs.find(pso);
    t_boundPs = (it != g_psoToPs.end()) ? it->second : nullptr;
    ReleaseSRWLockShared(&g_dxLock);
}

static void STDMETHODCALLTYPE Hook_DrawIndexed(ID3D12GraphicsCommandList* cl, UINT idxCnt, UINT instCnt, UINT startIdx, INT baseVert, UINT startInst) {
    g_origDrawIdx(cl, idxCnt, instCnt, startIdx, baseVert, startInst);
    if (!g_profEnabled.load(std::memory_order_relaxed)) return;
    g_dxTotalDraws.fetch_add(1, std::memory_order_relaxed);
    PsInfo* ps = t_boundPs;
    if (ps) {
        ps->draws.fetch_add(1, std::memory_order_relaxed);
        ps->tris.fetch_add((uint64_t)(idxCnt / 3) * (uint64_t)(instCnt ? instCnt : 1), std::memory_order_relaxed);
    }
}

static void HookCommandListVtable(void* clPtr) {
    if (!clPtr) return;
    bool expected = false;
    if (!g_clHooked.compare_exchange_strong(expected, true)) return;
    void** vtbl = *reinterpret_cast<void***>(clPtr);
    PatchVtableSlot(vtbl, 25, (void*)&Hook_SetPSO, (void**)&g_origSetPSO);
    PatchVtableSlot(vtbl, 13, (void*)&Hook_DrawIndexed, (void**)&g_origDrawIdx);
    LogLine("[DX12] Hooked ID3D12GraphicsCommandList vtbl=%p (SetPSO[25], DrawIndexed[13])", vtbl);
}

static HRESULT STDMETHODCALLTYPE Hook_CreateGraphicsPSO(ID3D12Device* dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreateGPSO(dev, desc, riid, pp);
    static std::atomic<uint64_t> s_gcnt{0};
    uint64_t c = s_gcnt.fetch_add(1, std::memory_order_relaxed);
    if (c == 0 || c == 50 || c == 500) {
        LogLine("[DX12] CreateGraphicsPSO #%llu hr=0x%08lX psLen=%zu rtv=%u",
                (unsigned long long)c, (unsigned long)hr,
                (desc ? desc->PS.BytecodeLength : 0), (desc ? desc->NumRenderTargets : 0));
    }
    if (SUCCEEDED(hr) && pp && *pp && desc && desc->PS.pShaderBytecode && desc->PS.BytecodeLength > 0) {
        uint32_t blendEn = desc->BlendState.RenderTarget[0].BlendEnable ? 1u : 0u;
        RegisterPsoPs(reinterpret_cast<ID3D12PipelineState*>(*pp), desc->PS.pShaderBytecode, desc->PS.BytecodeLength,
                      desc->VS.BytecodeLength, desc->NumRenderTargets, blendEn);
    }
    return hr;
}

static void ParseAndRegisterPSOStream(ID3D12PipelineState* pso, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, const char* srcTag) {
    if (!pso || !desc || !desc->pPipelineStateSubobjectStream || desc->SizeInBytes < 8) return;
    static std::atomic<uint64_t> s_cnt{0};
    uint64_t c = s_cnt.fetch_add(1, std::memory_order_relaxed);
    if (c == 0 || c == 50 || c == 500) {
        LogLine("[DX12] %s call #%llu size=%zu", srcTag, (unsigned long long)c, desc->SizeInBytes);
    }
    const uint8_t* p = static_cast<const uint8_t*>(desc->pPipelineStateSubobjectStream);
    const uint8_t* end = p + desc->SizeInBytes;
    const void* psData = nullptr; size_t psLen = 0; size_t vsLen = 0; uint32_t rtvCnt = 0; uint32_t blendEn = 0;
    while (p + 8 <= end) {
        uint32_t t = *reinterpret_cast<const uint32_t*>(p);
        size_t step = 0;
        switch (t) {
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS:
                if (p + 24 <= end) vsLen = reinterpret_cast<const D3D12_SHADER_BYTECODE*>(p + 8)->BytecodeLength;
                step = 24; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
                if (p + 24 <= end) {
                    auto sc = reinterpret_cast<const D3D12_SHADER_BYTECODE*>(p + 8);
                    psData = sc->pShaderBytecode; psLen = sc->BytecodeLength;
                }
                step = 24; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS: step = 24; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: step = 40; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND:
                if (p + 8 + sizeof(D3D12_BLEND_DESC) <= end)
                    blendEn = reinterpret_cast<const D3D12_BLEND_DESC*>(p + 8)->RenderTarget[0].BlendEnable ? 1u : 0u;
                step = (8 + sizeof(D3D12_BLEND_DESC) + 7) & ~size_t(7); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: step = (8 + sizeof(D3D12_RASTERIZER_DESC) + 7) & ~size_t(7); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: step = (8 + sizeof(D3D12_DEPTH_STENCIL_DESC) + 7) & ~size_t(7); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: step = 24; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS:
                if (p + 8 + sizeof(D3D12_RT_FORMAT_ARRAY) <= end)
                    rtvCnt = reinterpret_cast<const D3D12_RT_FORMAT_ARRAY*>(p + 8)->NumRenderTargets;
                step = (8 + sizeof(D3D12_RT_FORMAT_ARRAY) + 7) & ~size_t(7); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: step = 24; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: step = 16; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: step = (8 + sizeof(D3D12_DEPTH_STENCIL_DESC1) + 7) & ~size_t(7); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: step = (8 + sizeof(D3D12_VIEW_INSTANCING_DESC) + 7) & ~size_t(7); break;
            default:
                if (t < 64) {
                    static std::atomic<uint64_t> s_seenUnk{0};
                    uint64_t bit = 1ULL << t;
                    if (!(s_seenUnk.fetch_or(bit, std::memory_order_relaxed) & bit)) {
                        LogLine("[DX12] Unknown PSO stream subobject type=%u (%s size=%zu)", t, srcTag, desc->SizeInBytes);
                    }
                }
                step = 0; break;
        }
        if (step == 0 || p + step > end) break;
        p += step;
    }
    if (psData && psLen > 0) {
        static std::atomic<uint64_t> s_psCnt{0};
        uint64_t pc = s_psCnt.fetch_add(1, std::memory_order_relaxed);
        if (pc == 0 || pc == 50 || pc == 500) {
            LogLine("[DX12] %s PS #%llu psLen=%zu rtv=%u blend=%u", srcTag, (unsigned long long)pc, psLen, rtvCnt, blendEn);
        }
        RegisterPsoPs(pso, psData, psLen, vsLen, rtvCnt, blendEn);
    }
}

static HRESULT STDMETHODCALLTYPE Hook_CreatePSOStream(ID3D12Device2* dev, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreatePSOStream(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        ParseAndRegisterPSOStream(reinterpret_cast<ID3D12PipelineState*>(*pp), desc, "CreatePSOStream");
    }
    return hr;
}

using FnCreatePipeLib = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, const void*, SIZE_T, REFIID, void**);
using FnLibLoadGPSO = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary*, LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using FnLibLoadPipe = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary1*, LPCWSTR, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);
static FnCreatePipeLib g_origCreatePipeLib = nullptr;
static FnLibLoadGPSO g_origLibLoadGPSO = nullptr;
static FnLibLoadPipe g_origLibLoadPipe = nullptr;
static std::atomic<bool> g_libHooked{false};

static HRESULT STDMETHODCALLTYPE Hook_LibLoadGPSO(ID3D12PipelineLibrary* lib, LPCWSTR nm, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origLibLoadGPSO(lib, nm, desc, riid, pp);
    static std::atomic<uint64_t> s_lg{0};
    uint64_t c = s_lg.fetch_add(1, std::memory_order_relaxed);
    if (c == 0 || c == 50 || c == 500) {
        LogLine("[DX12] LoadGraphicsPipeline #%llu hr=0x%08lX psLen=%zu rtv=%u",
                (unsigned long long)c, (unsigned long)hr, (desc ? desc->PS.BytecodeLength : 0), (desc ? desc->NumRenderTargets : 0));
    }
    if (SUCCEEDED(hr) && pp && *pp && desc && desc->PS.pShaderBytecode && desc->PS.BytecodeLength > 0) {
        uint32_t blendEn = desc->BlendState.RenderTarget[0].BlendEnable ? 1u : 0u;
        RegisterPsoPs(reinterpret_cast<ID3D12PipelineState*>(*pp), desc->PS.pShaderBytecode, desc->PS.BytecodeLength,
                      desc->VS.BytecodeLength, desc->NumRenderTargets, blendEn);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_LibLoadPipe(ID3D12PipelineLibrary1* lib, LPCWSTR nm, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origLibLoadPipe(lib, nm, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        ParseAndRegisterPSOStream(reinterpret_cast<ID3D12PipelineState*>(*pp), desc, "LoadPipeline");
    }
    return hr;
}

static void HookPipelineLibraryVtable(void* libPtr) {
    if (!libPtr) return;
    bool exp = false;
    if (!g_libHooked.compare_exchange_strong(exp, true)) return;
    void** vtbl = *reinterpret_cast<void***>(libPtr);
    PatchVtableSlot(vtbl, 9, (void*)&Hook_LibLoadGPSO, (void**)&g_origLibLoadGPSO);
    PatchVtableSlot(vtbl, 13, (void*)&Hook_LibLoadPipe, (void**)&g_origLibLoadPipe);
    LogLine("[DX12] Hooked ID3D12PipelineLibrary1 vtbl=%p (LoadGPSO[9], LoadPipeline[13])", vtbl);
}

static HRESULT STDMETHODCALLTYPE Hook_CreatePipeLib(ID3D12Device4* d, const void* blob, SIZE_T sz, REFIID riid, void** pp) {
    HRESULT hr = g_origCreatePipeLib(d, blob, sz, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) HookPipelineLibraryVtable(*pp);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCL(ID3D12Device* d, UINT nm, D3D12_COMMAND_LIST_TYPE t, ID3D12CommandAllocator* a, ID3D12PipelineState* p, REFIID r, void** pp) {
    HRESULT hr = g_origCreateCL(d, nm, t, a, p, r, pp);
    if (SUCCEEDED(hr) && pp && *pp && t == D3D12_COMMAND_LIST_TYPE_DIRECT) HookCommandListVtable(*pp);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCL1(ID3D12Device4* d, UINT nm, D3D12_COMMAND_LIST_TYPE t, D3D12_COMMAND_LIST_FLAGS f, REFIID r, void** pp) {
    HRESULT hr = g_origCreateCL1(d, nm, t, f, r, pp);
    if (SUCCEEDED(hr) && pp && *pp && t == D3D12_COMMAND_LIST_TYPE_DIRECT) HookCommandListVtable(*pp);
    return hr;
}

static void HookDeviceVtable(void* devPtr) {
    if (!devPtr) return;
    bool expected = false;
    if (!g_devHooked.compare_exchange_strong(expected, true)) return;
    void** vtbl = *reinterpret_cast<void***>(devPtr);
    PatchVtableSlot(vtbl, 10, (void*)&Hook_CreateGraphicsPSO, (void**)&g_origCreateGPSO);
    PatchVtableSlot(vtbl, 12, (void*)&Hook_CreateCL, (void**)&g_origCreateCL);
    PatchVtableSlot(vtbl, 44, (void*)&Hook_CreatePipeLib, (void**)&g_origCreatePipeLib);
    PatchVtableSlot(vtbl, 47, (void*)&Hook_CreatePSOStream, (void**)&g_origCreatePSOStream);
    PatchVtableSlot(vtbl, 51, (void*)&Hook_CreateCL1, (void**)&g_origCreateCL1);
    LogLine("[DX12] Hooked ID3D12Device vtbl=%p (CreateGPSO[10], CreateCL[12], CreatePipeLib[44], CreatePSOStream[47], CreateCL1[51])", vtbl);
}

static HRESULT WINAPI Hook_D3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL minFL, REFIID riid, void** ppDev) {
    HRESULT hr = g_origD3D12CreateDev(pAdapter, minFL, riid, ppDev);
    if (SUCCEEDED(hr) && ppDev && *ppDev) {
        LogLine("[DX12] D3D12CreateDevice succeeded -> hooking device vtable!");
        HookDeviceVtable(*ppDev);
    }
    return hr;
}

// ---------------------------------------------------------------------------
// Reset & Dump Logic
// ---------------------------------------------------------------------------
static std::atomic<bool> g_bpHooked{false};

static void ResetStats() {
    bool exp = false;
    if (g_bpHooked.compare_exchange_strong(exp, true)) {
        InstallTrampoline((void*)(g_exeBase + 0x045B8520), (void*)&Hook_BP, 15, (void**)&g_origBP);
        LogLine("[CPU] Lazy-installed ProcessLocalScriptFunction trampoline=%d orig=%p", g_origBP ? 1 : 0, g_origBP);
    }
    g_profEnabled.store(false, std::memory_order_release);
    Sleep(30);
    AcquireSRWLockExclusive(&g_profLock);
    g_compStats.clear();
    g_actorStats.clear();
    g_bpStats.clear();
    g_slateStats.clear();
    ReleaseSRWLockExclusive(&g_profLock);
    for (int i = 0; i < 7; ++i) {
        if (g_rdgStubCounters[i]) *g_rdgStubCounters[i] = 0;
    }
    AcquireSRWLockShared(&g_dxLock);
    for (auto& kv : g_psByHash) { kv.second->draws.store(0); kv.second->tris.store(0); }
    ReleaseSRWLockShared(&g_dxLock);
    g_dxTotalDraws.store(0);
    g_profResetQpc.store(QpcNow());
    g_profEnabled.store(true, std::memory_order_release);
    LogLine("[PROF] Stats RESET + ENABLED");
}

static void DumpProfile(const std::string& tag) {
    g_profEnabled.store(false, std::memory_order_release);
    Sleep(30);
    CreateDirectoryW(kOutDir, nullptr);
    CreateDirectoryW(kDxilDir, nullptr);
    double elapsedMs = (double)(QpcNow() - g_profResetQpc.load()) * 1000.0 / (double)g_qpcFreq;
    if (elapsedMs < 1.0) elapsedMs = 1.0;

    std::vector<std::pair<const void*, StatEntry>> compV, actV, bpV, slV;
    AcquireSRWLockExclusive(&g_profLock);
    compV.assign(g_compStats.begin(), g_compStats.end());
    actV.assign(g_actorStats.begin(), g_actorStats.end());
    bpV.assign(g_bpStats.begin(), g_bpStats.end());
    slV.assign(g_slateStats.begin(), g_slateStats.end());
    ReleaseSRWLockExclusive(&g_profLock);

    auto sortFn = [](const auto& a, const auto& b){ return a.second.ticks > b.second.ticks; };
    std::sort(compV.begin(), compV.end(), sortFn);
    std::sort(actV.begin(), actV.end(), sortFn);
    std::sort(bpV.begin(), bpV.end(), sortFn);
    std::sort(slV.begin(), slV.end(), sortFn);

    wchar_t wpath[MAX_PATH];
    swprintf_s(wpath, L"%s\\profile_cpu_rdg_%hs.txt", kOutDir, tag.c_str());
    FILE* f = _wfopen(wpath, L"w");
    if (f) {
        fprintf(f, "=== SWZC v3.0 PROFILE [%s] window=%.1f ms  totalDxDraws=%llu  totalPsos=%llu ===\n\n",
                tag.c_str(), elapsedMs,
                (unsigned long long)g_dxTotalDraws.load(), (unsigned long long)g_dxTotalPsos.load());
        fprintf(f, "--- RDG SUB-PASSES ---\n");
        for (int i = 0; i < 7; ++i) {
            uint64_t cnt = g_rdgStubCounters[i] ? *g_rdgStubCounters[i] : 0;
            fprintf(f, "  %-36s calls=%6llu\n", kRdgNames[i], (unsigned long long)cnt);
        }
        fprintf(f, "\n--- TOP 40 COMPONENT TICKS (by total ms) ---\n");
        for (size_t i = 0; i < std::min<size_t>(40, compV.size()); ++i) {
            double ms = (double)compV[i].second.ticks * 1000.0 / (double)g_qpcFreq;
            fprintf(f, "  %8.2f ms (%5.2f%%)  calls=%8llu  %s\n", ms, ms * 100.0 / elapsedMs,
                    (unsigned long long)compV[i].second.calls, ObjPathSafe(compV[i].first).c_str());
        }
        fprintf(f, "\n--- TOP 30 ACTOR TICKS (by total ms) ---\n");
        for (size_t i = 0; i < std::min<size_t>(30, actV.size()); ++i) {
            double ms = (double)actV[i].second.ticks * 1000.0 / (double)g_qpcFreq;
            fprintf(f, "  %8.2f ms (%5.2f%%)  calls=%8llu  %s\n", ms, ms * 100.0 / elapsedMs,
                    (unsigned long long)actV[i].second.calls, ObjPathSafe(actV[i].first).c_str());
        }
        fprintf(f, "\n--- TOP 40 BLUEPRINT FUNCTIONS (top-level inclusive ms) ---\n");
        for (size_t i = 0; i < std::min<size_t>(40, bpV.size()); ++i) {
            double ms = (double)bpV[i].second.ticks * 1000.0 / (double)g_qpcFreq;
            fprintf(f, "  %8.2f ms (%5.2f%%)  calls=%8llu  %s\n", ms, ms * 100.0 / elapsedMs,
                    (unsigned long long)bpV[i].second.calls, ObjPathSafe(bpV[i].first).c_str());
        }
        fprintf(f, "\n--- TOP 20 SLATE WIDGET VTABLES (top-level inclusive ms) ---\n");
        for (size_t i = 0; i < std::min<size_t>(20, slV.size()); ++i) {
            double ms = (double)slV[i].second.ticks * 1000.0 / (double)g_qpcFreq;
            uintptr_t rva = (uintptr_t)slV[i].first - g_exeBase;
            fprintf(f, "  %8.2f ms (%5.2f%%)  calls=%8llu  vtbl_rva=0x%llX\n", ms, ms * 100.0 / elapsedMs,
                    (unsigned long long)slV[i].second.calls, (unsigned long long)rva);
        }
        fclose(f);
    }

    // Dump Top 20 DXIL Pixel Shaders ranked by draws + tris!
    std::vector<PsInfo*> psList;
    AcquireSRWLockShared(&g_dxLock);
    for (auto& kv : g_psByHash) {
        if (kv.second->draws.load() > 0) psList.push_back(kv.second);
    }
    ReleaseSRWLockShared(&g_dxLock);
    std::sort(psList.begin(), psList.end(), [](PsInfo* a, PsInfo* b) {
        uint64_t ta = a->tris.load(), tb = b->tris.load();
        if (ta != tb) return ta > tb;
        return a->draws.load() > b->draws.load();
    });

    wchar_t jpath[MAX_PATH];
    swprintf_s(jpath, L"%s\\ps_summary_%hs.json", kDxilDir, tag.c_str());
    FILE* jf = _wfopen(jpath, L"w");
    if (jf) {
        fprintf(jf, "{\n  \"tag\": \"%s\",\n  \"window_ms\": %.1f,\n  \"unique_ps_active\": %zu,\n  \"total_draws\": %llu,\n  \"top_ps\": [\n",
                tag.c_str(), elapsedMs, psList.size(), (unsigned long long)g_dxTotalDraws.load());
        size_t nDump = std::min<size_t>(25, psList.size());
        for (size_t i = 0; i < nDump; ++i) {
            PsInfo* p = psList[i];
            fprintf(jf, "    {\"rank\": %zu, \"hash\": \"%016llx\", \"draws\": %llu, \"tris\": %llu, \"rtv_count\": %u, \"blend\": %u, \"ps_bytes\": %zu, \"vs_bytes\": %u}%s\n",
                    i, (unsigned long long)p->hash, (unsigned long long)p->draws.load(),
                    (unsigned long long)p->tris.load(), p->rtvCount, p->blendEnable, p->dxil.size(), p->vsSize,
                    (i + 1 < nDump) ? "," : "");
            if (i < 20) {
                wchar_t dpath[MAX_PATH];
                swprintf_s(dpath, L"%s\\ps_%016llx.dxil", kDxilDir, (unsigned long long)p->hash);
                FILE* df = _wfopen(dpath, L"wb");
                if (df) { fwrite(p->dxil.data(), 1, p->dxil.size(), df); fclose(df); }
            }
        }
        fprintf(jf, "  ]\n}\n");
        fclose(jf);
    }
    LogLine("[DUMP] tag=%s elapsed=%.1fms comp=%zu act=%zu bp=%zu psActive=%zu draws=%llu",
            tag.c_str(), elapsedMs, compV.size(), actV.size(), bpV.size(), psList.size(), (unsigned long long)g_dxTotalDraws.load());
}

static DWORD WINAPI CmdLoopThread(LPVOID) {
    while (true) {
        Sleep(250);
        HANDLE h = CreateFileW(kCmdPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        char buf[256] = {};
        DWORD nr = 0;
        ReadFile(h, buf, sizeof(buf) - 1, &nr, nullptr);
        CloseHandle(h);
        DeleteFileW(kCmdPath);
        std::string cmd(buf, nr);
        while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == '\n' || cmd.back() == ' ')) cmd.pop_back();
        if (cmd == "RESET") ResetStats();
        else if (cmd.rfind("DUMP:", 0) == 0) DumpProfile(cmd.substr(5));
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Bootstrap
// ---------------------------------------------------------------------------
static DWORD WINAPI InitThread(LPVOID) {
    Sleep(150);
    LARGE_INTEGER fq;
    QueryPerformanceFrequency(&fq);
    g_qpcFreq = fq.QuadPart ? fq.QuadPart : 1;
    g_profResetQpc.store(QpcNow());

    HMODULE exe = GetModuleHandleW(nullptr);
    g_exeBase = reinterpret_cast<uintptr_t>(exe);
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(exe, exePath, MAX_PATH);
    std::wstring pathStr(exePath);
    std::wstring dir = pathStr.substr(0, pathStr.find_last_of(L"\\/"));
    swprintf_s(g_logPath, L"%s\\SWZC_DeckProfV3.log", dir.c_str());
    DeleteFileW(g_logPath);

    wchar_t profEnv[MAX_PATH] = {};
    DWORD profLen = GetEnvironmentVariableW(L"SWZC_PROF_DIR", profEnv, MAX_PATH);
    if (profLen > 0 && profLen < MAX_PATH) {
        while (profLen > 0 && (profEnv[profLen - 1] == L'\\' || profEnv[profLen - 1] == L'/')) {
            profEnv[--profLen] = L'\0';
        }
        swprintf_s(kOutDir, L"%s", profEnv);
    } else {
        swprintf_s(kOutDir, L"%s\\SWZC_Prof", dir.c_str());
    }
    swprintf_s(kDxilDir, L"%s\\dxil_dump", kOutDir);
    swprintf_s(kCmdPath, L"%s\\prof_cmd.txt", kOutDir);

    std::wstring low = pathStr;
    std::transform(low.begin(), low.end(), low.begin(), ::towlower);
    if (low.find(L"swzerocompany") == std::wstring::npos) return 0;

    LogLine("[SWZC_DeckProfiler v3.0] base=0x%llX qpcFreq=%lld", (unsigned long long)g_exeBase, (long long)g_qpcFreq);

    // 1. Pillar 1 Material Quality Split (keep active!)
    uint8_t* pMatGet = FindPatternInModule(exe, "48 89 5C 24 08 0F B6 05 ?? ?? ?? ?? 41 80 F8 04 44 8B 91 68 02 00 00 8B DA 45 0F B6");
    uint8_t* pInstGet = FindPatternInModule(exe, "48 83 EC 28 F6 81 70 01 00 00 01 44 8B DA 74 65 0F B6 05 ?? ?? ?? ?? 41 80 F8 04 44");
    uint8_t* pGetPath = FindPatternInModule(exe, "40 53 48 83 EC 20 48 8B DA 49 8B C0 33 D2 4C 8B C3 48 89 13 48 89 53 08");
    uint8_t* pFree = FindPatternInModule(exe, "48 85 C9 74 2E 53 48 83 EC 20 48 8B D9 48 8B 0D ?? ?? ?? ?? 48 85 C9 75");
    if (pMatGet && pInstGet && pGetPath && pFree) {
        int32_t rel = 0; memcpy(&rel, pMatGet + 8, 4);
        g_globalMatQuality = pMatGet + 12 + rel;
        g_getPathName = reinterpret_cast<FnGetPathName>(pGetPath);
        g_ueFree = reinterpret_cast<FnFMemoryFree>(pFree);
        WriteAbsJmp14(pMatGet, (void*)&Hook_UMat_Get);
        WriteAbsJmp14(pInstGet, (void*)&Hook_UMI_Get);
        LogLine("[P1] Material split active (globalQ=%u)", *g_globalMatQuality);
    }

    // 2. Hook d3d12!D3D12CreateDevice ASAP (before UE creates its DX12 device!)
    HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
    if (d3d12) {
        void* pCreateDev = reinterpret_cast<void*>(GetProcAddress(d3d12, "D3D12CreateDevice"));
        if (pCreateDev) {
            InstallTrampoline(pCreateDev, (void*)&Hook_D3D12CreateDevice, 15, (void**)&g_origD3D12CreateDev);
            LogLine("[DX12] Hooked d3d12!D3D12CreateDevice=%p orig=%p", pCreateDev, g_origD3D12CreateDev);
        }
    }

    // 3. CPU Tick / Slate Trampolines (defer ProcessLocalScriptFunction until ResetStats so UE4SS AOB scan succeeds!)
    InstallTrampoline((void*)(g_exeBase + 0x06DF9390), (void*)&Hook_CompTick, 15, (void**)&g_origCompTick);
    InstallTrampoline((void*)(g_exeBase + 0x06BAC890), (void*)&Hook_ActorTick, 14, (void**)&g_origActorTick);
    InstallTrampoline((void*)(g_exeBase + 0x047B56B0), (void*)&Hook_SlatePaint, 15, (void**)&g_origSlatePaint);
    LogLine("[CPU] Trampolines: Comp=%d Actor=%d BP=deferred Slate=%d",
            g_origCompTick ? 1 : 0, g_origActorTick ? 1 : 0, g_origSlatePaint ? 1 : 0);

    // 4. RDG Sub-Pass ABI-agnostic counter stubs
    int rdgOk = 0;
    for (int i = 0; i < 7; ++i) {
        g_rdgStubCounters[i] = InstallRdgCounterStub((void*)(g_exeBase + kRdgTargets[i].rva), kRdgTargets[i].steal);
        if (g_rdgStubCounters[i]) rdgOk++;
    }
    LogLine("[RDG] ABI-safe counter stubs installed: %d/7", rdgOk);

    HANDLE cmdTh = CreateThread(nullptr, 0, CmdLoopThread, nullptr, 0, nullptr);
    if (cmdTh) CloseHandle(cmdTh);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        HANDLE th = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
