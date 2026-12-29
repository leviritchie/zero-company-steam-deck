// SWZC_DeckNative v3.3 — Zero-Dependency, UE4SS-FREE Native C++20 Engine Optimizer (version.dll)
// Star Wars: Zero Company (UE 5.6.1, Steam Build 26445778)
//
// v3.2 Steam Deck OLED Telemetry-Tuned Release (visual-identity preserving; upscaling unlocked!):
//   1. Pillar 1 Per-Material Quality Split (World=Low 0, Characters/Hair/Weapons/Holograms/UI=Med 2)
//   2. Native FTickTaskManager Cooldowns + Idle-Unit CMC Gating + Deeper BP/UMG Governor
//   3. Two-Tier Small-Prop Shadow Pruning (Bounds.SphereRadius < 220 cm, keeps chars/cover/buildings)
//   4. Expanded Spatial ISM Batcher (48m cells, OverrideMaterials + safe plain StaticMeshActor Movable)
//   5. Real-Hardware RDNA 2 / 15W TDP Tuning (CachedMovable=0, Denoiser=0 AO, Bloom 25%, TAAU-ready)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "gpu_prof_addon.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <atomic>
#include <cmath>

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
FWD_DWORD_EXPORT(GetFileVersionInfoSizeExW, (DWORD a, LPCWSTR b, DWORD c, LPDWORD d), (a, b, c, d))
FWD_DWORD_EXPORT(VerFindFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerFindFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerInstallFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerInstallFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DWORD_EXPORT(VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD_DWORD_EXPORT(VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD_BOOL_EXPORT(VerQueryValueA, (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD_BOOL_EXPORT(VerQueryValueW, (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

// ---------------------------------------------------------------------------
// Logger & Env Toggles
// ---------------------------------------------------------------------------
static SRWLOCK g_logLock = SRWLOCK_INIT;
static wchar_t g_logPath[MAX_PATH] = {};
static int64_t g_qpcFreq = 1;
static bool g_optNoIsm = false;
static bool g_optNoTickGov = false;
static bool g_optNoCoord = false;
static bool g_optNoBpGov = false;
static bool g_optNoShPrune = false;
static bool g_optNoIdleMove = false;
// v3.4 Persistent Menu-Controlled Steam Deck Settings (SWZC_DeckNative.ini)
static wchar_t g_iniPath[MAX_PATH] = {};
static std::atomic<int32_t> g_optLocalLightCull{0};  // 0=Off (shadow trim only), 1=Balanced (<600cm), 2=Aggressive (<1200cm)
static std::atomic<bool> g_optSmartMoveCache{true};  // BP_SATA_Move world-cursor-dirty cache
static std::atomic<bool> g_optMatSplit{true};        // Pillar 1 Hero/World material quality split
static std::atomic<int32_t> g_optFsr3Async{0};       // r.FidelityFX.FI.AllowAsyncWorkloads (0=Sync recommended on Deck)
static std::atomic<bool> g_fgForceCanApply{false};
static std::atomic<bool> g_fgLockOn{false};
static std::atomic<uint64_t> g_ffxSwapChainCalls{0};
static std::atomic<int64_t> g_ffxSwapChainLastHr{0};
static std::atomic<uint64_t> g_ffxCustomPresentPtr{0};
static std::atomic<uint32_t> g_fgLastMode{0};
static std::atomic<uint32_t> g_fgLastCanApply{0};
static std::atomic<uint32_t> g_fgLastAppActive{0};
static std::atomic<uint64_t> g_ffxInterpViewCalls{0};
static std::atomic<uint64_t> g_ffxInterpViewOk{0};
static std::atomic<uint64_t> g_ffxInterpFrameCalls{0};
static wchar_t g_benchCmdPath[MAX_PATH] = {};
static wchar_t g_benchRespPath[MAX_PATH] = {};
static int64_t g_lastBenchPollQpc = 0;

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

static bool EnvFlagOn(const char* name) {
    char buf[16] = {};
    DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    return (n > 0 && buf[0] == '1');
}

// ---------------------------------------------------------------------------
// Patching & AOB Helpers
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

static void* InstallTrampoline(void* target, void* detour, size_t stealLen, void** origOut) {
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
// UE 5.6.1 Structs & Verified Function Pointers (Build 26445778)
// ---------------------------------------------------------------------------
struct FString {
    wchar_t* Data = nullptr;
    int32_t Num = 0;
    int32_t Max = 0;
    FString() = default;
    FString(const wchar_t* s) {
        if (s && s[0]) {
            Data = const_cast<wchar_t*>(s);
            Num = static_cast<int32_t>(wcslen(s)) + 1;
            Max = Num;
        }
    }
};

struct alignas(16) FTransform64 {
    uint8_t raw[96]; // exact 6x16-byte layout read from USceneComponent+0x1E0 (execK2_GetComponentToWorld)
};

struct FLinearColor { float R, G, B, A; };

struct FUObjectItem {
    void* Object;
    int32_t Flags;
    int32_t ClusterRootIndex;
    int32_t SerialNumber;
    int32_t Pad; // sizeof == 24
};

struct TUObjectArray {
    FUObjectItem** Objects;
    FUObjectItem* PreAllocatedObjects;
    int32_t MaxElements;
    int32_t NumElements;
    int32_t MaxChunks;
    int32_t NumChunks;
};

struct FStaticConstructObjectParams {
    const void* Class;
    void* Outer;
    uint64_t Name; // FName (0 = auto unique)
    uint32_t SetFlags;
    uint32_t InternalSetFlags;
    bool bCopyTransientsFromClassDefaults;
    bool bAssumeTemplateIsArchetype;
    uint8_t Pad[6];
    void* Template;
    void* InstanceGraph;
    void* ExternalPackage;
    void* SubobjectOverrides;
    uint8_t Tail[0x40];
};

using FnGetPathName = FString* (__fastcall*)(const void* Obj, FString* OutStr, const void* StopOuter);
using FnFMemoryFree = void(__fastcall*)(void* Ptr);
using FnGetMatRes = void* (__fastcall*)(const void* Obj, int32_t FeatureLevel, uint8_t QualityLevel);
using FnFNameToStr = FString* (__fastcall*)(const void* FNamePtr, FString* OutStr);
using FnExecConsole = void(__fastcall*)(const void* WorldCtx, const FString* Cmd, void* SpecificPC);
using FnSkyRecapture = void(__fastcall*)(void* SkyLight);
using FnLightSetCastSh = void(__fastcall*)(void* LightComp, uint8_t bCast);
using FnSceneSetVis = void(__fastcall*)(void* SceneComp, uint8_t bVis, uint8_t bProp);
using FnPrimSetColl = void(__fastcall*)(void* PrimComp, uint8_t CollType);
using FnSMCSetMesh = uint8_t(__fastcall*)(void* SMC, void* NewMesh);
using FnRegComp = void(__fastcall*)(void* Comp);
using FnISMCGetCls = void* (__fastcall*)();
using FnISMCAddInst = int32_t(__fastcall*)(void* ISMC, const FTransform64* Xform, uint8_t bWorldSpace);
using FnISMCPreAlloc = void(__fastcall*)(void* ISMC, int32_t Num);
using FnAddInstComp = void(__fastcall*)(void* Actor, void* Comp);
using FnSetMaterial = void(__fastcall*)(void* Comp, int32_t ElementIndex, void* Mat);
using FnMarkRenderDirty = void(__fastcall*)(void* Comp);
using FnSetCompTickInterval = void(__fastcall*)(void* Comp, float Interval);
using FnSetCompTickEnabled = void(__fastcall*)(void* Comp, uint8_t bEnabled);
using FnProcessLocalScript = void(__fastcall*)(void* Context, void* Stack, void* Result);
using FnStaticConstruct = void* (__fastcall*)(const FStaticConstructObjectParams* Params);
using FnTickExec = void(__fastcall*)(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent);
using FnWorldTick = void(__fastcall*)(void* world, int32_t tickType, float dt);

static uintptr_t g_exeBase = 0;
static FnGetPathName g_getPathName = nullptr;
static FnFMemoryFree g_ueFree = nullptr;
static FnFNameToStr g_fnameToStr = nullptr;
static FnExecConsole g_execConsole = nullptr;
static FnSkyRecapture g_skyRecapture = nullptr;
static FnLightSetCastSh g_lightSetCastSh = nullptr;
static FnSceneSetVis g_sceneSetVis = nullptr;
static FnPrimSetColl g_primSetColl = nullptr;
static FnSMCSetMesh g_smcSetMesh = nullptr;
static FnRegComp g_regComp = nullptr;
static FnISMCGetCls g_ismcGetCls = nullptr;
static FnISMCAddInst g_ismcAddInst = nullptr;
static FnISMCPreAlloc g_ismcPreAlloc = nullptr;
static FnAddInstComp g_addInstComp = nullptr;
static FnSetMaterial g_setMaterial = nullptr;
static FnMarkRenderDirty g_markRenderDirty = nullptr;
static FnSetCompTickInterval g_setCompTickInterval = nullptr;
static FnSetCompTickEnabled g_setCompTickEnabled = nullptr;
static FnStaticConstruct g_staticConstruct = nullptr;
static const uint8_t* g_globalMatQuality = nullptr;
static void** g_pGWorld = nullptr;
static TUObjectArray* g_objObjects = nullptr;

// Safe POD helpers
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
static bool SafeReadFStringToStd(const FString& fs, std::string& out, bool lower) {
    out.clear();
    if (!fs.Data || fs.Num <= 1 || fs.Num >= 2048) return false;
    out.reserve(static_cast<size_t>(fs.Num));
    for (int32_t i = 0; i < fs.Num - 1; ++i) {
        wchar_t ch = fs.Data[i];
        if (lower && ch >= L'A' && ch <= L'Z') ch = ch + (L'a' - L'A');
        out.push_back((ch < 128) ? static_cast<char>(ch) : '_');
    }
    return !out.empty();
}
static std::string ObjPathLower(const void* obj) {
    if (!obj || !g_getPathName || !g_ueFree) return "";
    FString path;
    if (!SafeGetPathName(obj, &path)) return "";
    std::string out;
    SafeReadFStringToStd(path, out, true);
    SafeUeFree(path.Data);
    return out;
}
static bool SafeFNameToStrCall(const void* fnamePtr, FString* out) {
    __try { g_fnameToStr(fnamePtr, out); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeReadPropMetaCall(const uint8_t* prop, int32_t* off, uint8_t* bo, uint8_t* bm, uint8_t* fm) {
    __try {
        *off = *reinterpret_cast<const int32_t*>(prop + 0x44);
        *bo = *(prop + 0x71);
        *bm = *(prop + 0x72);
        *fm = *(prop + 0x73);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static std::string FNameToLower(const void* fnamePtr) {
    if (!fnamePtr || !g_fnameToStr || !g_ueFree) return "";
    FString fs;
    if (!SafeFNameToStrCall(fnamePtr, &fs)) return "";
    std::string out;
    SafeReadFStringToStd(fs, out, true);
    SafeUeFree(fs.Data);
    return out;
}

// Dynamic FProperty resolver (verified UE 5.6.1 offsets from UE4SS log!)
struct PropInfo { int32_t offset = -1; uint8_t byteOff = 0; uint8_t byteMask = 0; uint8_t fieldMask = 0; };
static PropInfo FindPropOffset(const void* uclass, const char* targetLower) {
    PropInfo res;
    const uint8_t* cls = static_cast<const uint8_t*>(uclass);
    int guard = 0;
    while (cls && guard++ < 16) {
        const uint8_t* prop = static_cast<const uint8_t*>(SafeReadPtr(cls, 0x70)); // UStruct::PropertyLink
        int pguard = 0;
        while (prop && pguard++ < 512) {
            std::string nm = FNameToLower(prop + 0x20); // FField::NamePrivate
            if (nm == targetLower) {
                if (!SafeReadPropMetaCall(prop, &res.offset, &res.byteOff, &res.byteMask, &res.fieldMask))
                    res.offset = -1;
                return res;
            }
            prop = static_cast<const uint8_t*>(SafeReadPtr(prop, 0x48)); // PropertyLinkNext
        }
        cls = static_cast<const uint8_t*>(SafeReadPtr(cls, 0x40)); // SuperStruct
    }
    return res;
}

static bool IsSubclassOf(const void* cls, const void* targetCls) {
    const void* cur = cls;
    int g = 0;
    while (cur && g++ < 16) {
        if (cur == targetCls) return true;
        cur = SafeReadPtr(cur, 0x40); // SuperStruct
    }
    return false;
}

// ---------------------------------------------------------------------------
// 1. Pillar 1: Per-Material Quality Split (World=0, Hero/Weapons/Holos/UI=2)
// ---------------------------------------------------------------------------
static SRWLOCK g_matLock = SRWLOCK_INIT;
static std::unordered_map<const void*, uint8_t> g_matCache;
static std::atomic<uint64_t> g_heroMed{0}, g_worldLow{0}, g_matCalls{0};

static bool ContainsAny(const std::string& s, const char* const* needles, size_t n) {
    for (size_t i = 0; i < n; ++i) if (s.find(needles[i]) != std::string::npos) return true;
    return false;
}

static uint8_t ClassifyMaterial(const void* obj) {
    std::string lower = ObjPathLower(obj);
    if (lower.empty()) return 0;
    static const char* const kHero[] = {
        "/characters/","mm_ch_","mi_ch_","skin","_head","/head","head_","hair","eyeball","eye_","_eye",
        "iris","cornea","lash","brow","teeth","tongue","_face","/face","face_","beard","stubble",
        "armor","/weapons/","weapon","blaster","lightsaber","saber","droid","astromech","hologram",
        "holo_","_holo","portrait","hawks","togruta","twilek","metahuman","cloak","cape","cloth",
        "/ui/","/slate/","tactical/targeting","mm_movement","tactical_outlines",
        "sata","broccoli","tactical","grid","range","selection","highlight","indicator","outline",
        "cursor","path","reticle","marker","beacon","zone","region","fx_ui","decal_ui","bp_ui_",
        "/fx/","/vfx/","niagara","cover_ui","move_"
    };
    static const char* const kWorld[] = {
        "/environments/","mm_landscapes","mm_rocks","mm_foliage","mm_decals","cliffrock","embankment",
        "girder","greeb","easyfog","hideableflash","procplanet"
    };
    uint8_t tier = 0;
    if (ContainsAny(lower, kWorld, sizeof(kWorld)/sizeof(kWorld[0]))) tier = 0;
    else if (ContainsAny(lower, kHero, sizeof(kHero)/sizeof(kHero[0]))) tier = 2;
    if (tier == 2) g_heroMed.fetch_add(1, std::memory_order_relaxed);
    else g_worldLow.fetch_add(1, std::memory_order_relaxed);
    return tier;
}

static uint8_t GetTargetQuality(const void* obj, uint8_t reqQ) {
    g_matCalls.fetch_add(1, std::memory_order_relaxed);
    uint8_t globalQ = g_globalMatQuality ? *g_globalMatQuality : 0;
    if (!g_optMatSplit.load(std::memory_order_relaxed)) return (reqQ == 4) ? globalQ : reqQ;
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
// 2. Native C++ Blueprint & Component Tick Governor (with dt accumulation!)
// ---------------------------------------------------------------------------
struct InstState { int64_t lastQpc = 0; float accumDt = 0.0f; };
static SRWLOCK g_clsPolicyLock = SRWLOCK_INIT;
static std::unordered_map<const void*, int32_t> g_clsPolicyMs; // -1=disable, 0=full-rate, >0=min interval ms
static SRWLOCK g_instLock = SRWLOCK_INIT;
static std::unordered_map<const void*, InstState> g_instState;
static std::unordered_set<const void*> g_nativeIntApplied;
static const void* g_cmcCls = nullptr;
static PropInfo g_cmcVel, g_cmcAcc;
static std::atomic<uint64_t> g_ticksSkipped{0}, g_ticksPassed{0};
static std::atomic<uint64_t> g_nativeCooldowns{0};
static FnTickExec g_origCompTick = nullptr;
static FnTickExec g_origActorTick = nullptr;

static void SafeSetCompTickInterval(void* comp, float sec) {
    if (!comp || !g_setCompTickInterval) return;
    __try { g_setCompTickInterval(comp, sec); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void SafeSetCompTickEnabled(void* comp, uint8_t en) {
    if (!comp || !g_setCompTickEnabled) return;
    __try { g_setCompTickEnabled(comp, en); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static bool SafeIsCmcStationary(const void* comp, int32_t velOff, int32_t accOff) {
    __try {
        auto p = static_cast<const uint8_t*>(comp);
        double vx = *reinterpret_cast<const double*>(p + velOff);
        double vy = *reinterpret_cast<const double*>(p + velOff + 8);
        double vz = *reinterpret_cast<const double*>(p + velOff + 16);
        double ax = *reinterpret_cast<const double*>(p + accOff);
        double ay = *reinterpret_cast<const double*>(p + accOff + 8);
        double az = *reinterpret_cast<const double*>(p + accOff + 16);
        if (!std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(vz) ||
            !std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(az)) return false;
        return (vx*vx + vy*vy + vz*vz < 1.0) && (ax*ax + ay*ay + az*az < 1.0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int32_t ResolveClassPolicyMs(const void* uclass) {
    if (!uclass) return 0;
    std::string p = ObjPathLower(uclass);
    if (p.empty()) return 0;

    // HARD NEVER-THROTTLE SAFETY LIST
    static const char* const kNever[] = {
        "skeletalmeshcomponent", "bp_brunoplayercontroller",
        "bp_camerapuckpawn", "bp_brunoplayercameramanager", "bp_simplecamera",
        "projectilemovementcomponent", "niagaracomponent",
        "bp_galaxymap_locationrenderer", "crowdfollowingcomponent", "br_camroid_cinematic"
    };
    if (ContainsAny(p, kNever, sizeof(kNever)/sizeof(kNever[0]))) return 0;

    if (p.find("bp_editortickable") != std::string::npos) return -1; // dead editor component in shipping!
    if (p.find("bp_objecthidingcomponent") != std::string::npos) return 50; // 20 Hz wall fade
    // NEVER throttle movement, characters, animations, timelines, cameras, cursors, or UI!
    if (p.find("bp_sata_move") != std::string::npos) return 0;
    if (p.find("c_cameracomposercoordinator") != std::string::npos) return 0;
    if (p.find("abrunoworldspacecursor") != std::string::npos) return 0;
    if (p.find("char_enemy_") != std::string::npos) return 0;
    if (p.find("bp_weaponfirecomponent") != std::string::npos) return 0;
    if (p.find("timelinecomponent") != std::string::npos) return 0;
    if (p.find("amc_worldframe") != std::string::npos) return 0;
    if (p.find("c_worldframecomponent") != std::string::npos) return 0;
    if (p.find("bp_ambientweathercontroller") != std::string::npos) return 50;
    if (p.find("bp_fx_env_ambienteffect") != std::string::npos) return 50;
    if (p.find("bp_objectivehighlight_cameratarget") != std::string::npos) return 50;
    if (p.find("bpc_actorboundsfedsystem") != std::string::npos) return 80;
    if (p.find("bpc_tauntfxcomponent") != std::string::npos) return 80;
    if (p.find("bp_ambientcombatcomponent") != std::string::npos) return 100;
    if (p.find("c_stagesnapping") != std::string::npos) return 100;
    if (p.find("bp_door_") != std::string::npos) return 0;
    if (p.find("bp_unitflagcomponent") != std::string::npos) return 0;
    if (p.find("bp_physicalanimcomponent") != std::string::npos) return 0;
    if (p.find("physicalanimationcomponent") != std::string::npos) return 0;
    if (p.find("akcomponent") != std::string::npos) return 60;
    if (p.find("foleycomponent") != std::string::npos) return 60;
    if (p.find("gearkitcomponent") != std::string::npos) return 80;
    if (p.find("interactcomponent") != std::string::npos) return 80;
    if (p.find("openablecomponent") != std::string::npos) return 80;
    if (p.find("footstepcomponent") != std::string::npos) return 80;
    if (p.find("aklatereverbcomponent") != std::string::npos) return 150;
    if (p.find("akroomcomponent") != std::string::npos) return 150;
    if (p.find("akportalcomponent") != std::string::npos) return 150;
    if (p.find("aksurfacereflectorsetcomponent") != std::string::npos) return 150;
    if (p.find("earlyreflectionscomponent") != std::string::npos) return 66;
    if (p.find("servosoundcomponent") != std::string::npos) return 80;
    if (p.find("motorsoundcomponent") != std::string::npos) return 80;
    if (p.find("surfacesoundcomponent") != std::string::npos) return 80;
    if (p.find("linebatchcomponent") != std::string::npos) return 50;
    if (p.find("widgetownercomponent") != std::string::npos) return 33;
    if (p.find("behaviortreecomponent") != std::string::npos) return 66;
    if (p.find("gameeventtelemetry") != std::string::npos) return -1;
    // HUB background tickers
    if (p.find("rotatingmovementcomponent") != std::string::npos) return 40;
    if (p.find("lightboommath") != std::string::npos) return 50;
    if (p.find("bp_armoryweaponrender") != std::string::npos) return 50;
    if (p.find("bp_galaxymapscreensaver") != std::string::npos) return 50;
    if (p.find("hologram_curtain") != std::string::npos) return 50;
    if (p.find("bp_actorspawner") != std::string::npos) return 150;
    if (p.find("aic_planner") != std::string::npos) return 150;
    return 0;
}

static inline int32_t GetClassPolicyMs(const void* uclass) {
    if (!uclass) return 0;
    AcquireSRWLockShared(&g_clsPolicyLock);
    auto it = g_clsPolicyMs.find(uclass);
    if (it != g_clsPolicyMs.end()) { int32_t v = it->second; ReleaseSRWLockShared(&g_clsPolicyLock); return v; }
    ReleaseSRWLockShared(&g_clsPolicyLock);
    int32_t v = ResolveClassPolicyMs(uclass);
    AcquireSRWLockExclusive(&g_clsPolicyLock);
    if (g_clsPolicyMs.size() > 8192) g_clsPolicyMs.clear();
    g_clsPolicyMs.emplace(uclass, v);
    ReleaseSRWLockExclusive(&g_clsPolicyLock);
    return v;
}

static inline bool ShouldRunDynamicTick(const void* target, float& dt, int32_t minMs) {
    int64_t now = QpcNow();
    int64_t minTicks = (g_qpcFreq * (int64_t)minMs) / 1000;
    bool run = false;
    AcquireSRWLockExclusive(&g_instLock);
    if (g_instState.size() > 16384) g_instState.clear();
    auto& st = g_instState[target];
    st.accumDt += dt;
    if (st.lastQpc == 0 || (now - st.lastQpc) >= minTicks) {
        dt = st.accumDt;
        st.accumDt = 0.0f;
        st.lastQpc = now;
        run = true;
    }
    ReleaseSRWLockExclusive(&g_instLock);
    if (run) g_ticksPassed.fetch_add(1, std::memory_order_relaxed);
    else g_ticksSkipped.fetch_add(1, std::memory_order_relaxed);
    return run;
}

static inline void FlushAccumDt(const void* target, float& dt) {
    AcquireSRWLockExclusive(&g_instLock);
    auto it = g_instState.find(target);
    if (it != g_instState.end()) {
        dt += it->second.accumDt;
        it->second.accumDt = 0.0f;
        it->second.lastQpc = QpcNow();
    }
    ReleaseSRWLockExclusive(&g_instLock);
}

static inline bool ShouldRunTick(const void* target, float& dt) {
    if (g_optNoTickGov || !target) return true;
    const void* cls = SafeReadPtr(target, 0x10);
    int32_t minMs = GetClassPolicyMs(cls);
    if (minMs == 0) return true;
    if (minMs < 0) { g_ticksSkipped.fetch_add(1, std::memory_order_relaxed); return false; }
    return ShouldRunDynamicTick(target, dt, minMs);
}

// v3.3 On-Demand Zen 2 CPU Profiler (@CPU_PROF) — zero overhead when g_cpuProfArmed == false
static std::atomic<bool> g_cpuProfArmed{false};
static std::atomic<uint32_t> g_cpuProfFrames{0};
static int64_t g_cpuProfStartQpc = 0;
static std::atomic<int64_t> g_cpuWorldTickQpc{0};
static std::atomic<int64_t> g_cpuTickGroupQpc[8] = {};
static std::atomic<uint64_t> g_cpuTickGroupCalls[8] = {};
static std::atomic<int64_t> g_cpuSendEofQpc{0};
static std::atomic<uint64_t> g_cpuSendEofCalls{0};
static std::atomic<int64_t> g_cpuSlateTickQpc{0};
static std::atomic<uint64_t> g_cpuSlateTickCalls{0};
struct CpuAgg { int64_t qpc = 0; uint64_t calls = 0; };
static SRWLOCK g_cpuProfLock = SRWLOCK_INIT;
static std::unordered_map<const void*, CpuAgg> g_cpuComp, g_cpuAct, g_cpuBp;
static std::unordered_map<uintptr_t, CpuAgg> g_cpuSlate;

using FnRunTickGroup = void(__fastcall*)(void* self, int32_t Group, uint8_t bBlockUntilComplete);
using FnSendEof = void(__fastcall*)(void* world);
using FnSlateTick = void(__fastcall*)(void* slateApp, uint8_t tickType);
static FnRunTickGroup g_origRunTickGroup = nullptr;
static FnSendEof g_origSendEof = nullptr;
static FnSlateTick g_origSlateTick = nullptr;

static void __fastcall Hook_RunTickGroup(void* self, int32_t Group, uint8_t bBlockUntilComplete) {
    if (!g_cpuProfArmed.load(std::memory_order_relaxed)) {
        g_origRunTickGroup(self, Group, bBlockUntilComplete);
        return;
    }
    int64_t t0 = QpcNow();
    g_origRunTickGroup(self, Group, bBlockUntilComplete);
    int64_t dq = QpcNow() - t0;
    if (Group >= 0 && Group < 8) {
        g_cpuTickGroupQpc[Group].fetch_add(dq, std::memory_order_relaxed);
        g_cpuTickGroupCalls[Group].fetch_add(1, std::memory_order_relaxed);
    }
}

static void __fastcall Hook_SendEof(void* world) {
    if (!g_cpuProfArmed.load(std::memory_order_relaxed)) {
        g_origSendEof(world);
        return;
    }
    int64_t t0 = QpcNow();
    g_origSendEof(world);
    g_cpuSendEofQpc.fetch_add(QpcNow() - t0, std::memory_order_relaxed);
    g_cpuSendEofCalls.fetch_add(1, std::memory_order_relaxed);
}

static void __fastcall Hook_SlateTick(void* slateApp, uint8_t tickType) {
    if (!g_cpuProfArmed.load(std::memory_order_relaxed)) {
        g_origSlateTick(slateApp, tickType);
        return;
    }
    int64_t t0 = QpcNow();
    g_origSlateTick(slateApp, tickType);
    g_cpuSlateTickQpc.fetch_add(QpcNow() - t0, std::memory_order_relaxed);
    g_cpuSlateTickCalls.fetch_add(1, std::memory_order_relaxed);
}

static inline void RecordCpu(std::unordered_map<const void*, CpuAgg>& m, const void* key, int64_t dq) {
    AcquireSRWLockExclusive(&g_cpuProfLock);
    auto& a = m[key]; a.qpc += dq; a.calls += 1;
    ReleaseSRWLockExclusive(&g_cpuProfLock);
}

static void DumpCpuProfile() {
    uint32_t nf = std::max<uint32_t>(1, g_cpuProfFrames.load(std::memory_order_relaxed));
    double winMs = (double)(QpcNow() - g_cpuProfStartQpc) * 1000.0 / (double)g_qpcFreq;
    double wtMs = (double)g_cpuWorldTickQpc.load(std::memory_order_relaxed) * 1000.0 / (double)g_qpcFreq;

    FILE* f = fopen("Z:\\tmp\\swzc_cpu_prof.txt", "w");
    if (!f) return;
    fprintf(f, "=== ZEN 2 CPU GAMETHREAD PROFILE ===\n");
    fprintf(f, "frames=%u window=%.1fms avgFrame=%.2fms UWorld::Tick=%.2fms/f (non-WorldTick=%.2fms/f)\n\n",
            nf, winMs, winMs / nf, wtMs / nf, (winMs - wtMs) / nf);
    static const char* const kTGNames[8] = {
        "TG_PrePhysics", "TG_StartPhysics", "TG_DuringPhysics", "TG_EndPhysics",
        "TG_PostPhysics", "TG_PostUpdateWork", "TG_LastDemotable", "TG_NewlySpawned"
    };
    double tgSum = 0.0;
    fprintf(f, "--- PHASE BREAKDOWN (ms/frame) ---\n");
    for (int g = 0; g < 8; ++g) {
        double gms = (double)g_cpuTickGroupQpc[g].load(std::memory_order_relaxed) * 1000.0 / (double)g_qpcFreq / nf;
        uint64_t gc = g_cpuTickGroupCalls[g].load(std::memory_order_relaxed);
        tgSum += gms;
        if (gc > 0 || gms > 0.001) {
            fprintf(f, "  %-22s %6.3f ms/f (%5.1f calls/f)\n", kTGNames[g], gms, (double)gc / nf);
        }
    }
    double eofMs = (double)g_cpuSendEofQpc.load(std::memory_order_relaxed) * 1000.0 / (double)g_qpcFreq / nf;
    double slateTickMs = (double)g_cpuSlateTickQpc.load(std::memory_order_relaxed) * 1000.0 / (double)g_qpcFreq / nf;
    fprintf(f, "  %-22s %6.3f ms/f\n", "Sum(RunTickGroup)", tgSum);
    fprintf(f, "  %-22s %6.3f ms/f (%5.1f calls/f)\n", "SendAllEndOfFrameUpd", eofMs, (double)g_cpuSendEofCalls.load() / nf);
    fprintf(f, "  %-22s %6.3f ms/f (%5.1f calls/f)\n", "FSlateApplication::Tick", slateTickMs, (double)g_cpuSlateTickCalls.load() / nf);
    fprintf(f, "  %-22s %6.3f ms/f\n\n", "Other UWorld::Tick", (wtMs / nf) - tgSum - eofMs);

    auto dumpPtrMap = [&](const char* title, std::unordered_map<const void*, CpuAgg>& mp) {
        std::vector<std::pair<const void*, CpuAgg>> v(mp.begin(), mp.end());
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.qpc > b.second.qpc; });
        double tot = 0; for (auto& x : v) tot += (double)x.second.qpc * 1000.0 / (double)g_qpcFreq;
        fprintf(f, "--- %s (total=%.2f ms/frame) ---\n", title, tot / nf);
        for (size_t i = 0; i < std::min<size_t>(20, v.size()); ++i) {
            double ms = (double)v[i].second.qpc * 1000.0 / (double)g_qpcFreq / nf;
            std::string nm = ObjPathLower(v[i].first);
            fprintf(f, "  %2zu. %6.3f ms/f (%6.1f calls/f) %s\n", i + 1, ms, (double)v[i].second.calls / nf, nm.c_str());
        }
        fprintf(f, "\n");
    };

    AcquireSRWLockExclusive(&g_cpuProfLock);
    dumpPtrMap("COMP TICKS (UActorComponent)", g_cpuComp);
    dumpPtrMap("ACTOR TICKS (AActor)", g_cpuAct);
    dumpPtrMap("BP/UMG (ProcessLocalScriptFunction)", g_cpuBp);
    {
        std::vector<std::pair<uintptr_t, CpuAgg>> v(g_cpuSlate.begin(), g_cpuSlate.end());
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.qpc > b.second.qpc; });
        double tot = 0; for (auto& x : v) tot += (double)x.second.qpc * 1000.0 / (double)g_qpcFreq;
        fprintf(f, "--- SLATE PAINT (SWidget vtable RVA, total=%.2f ms/frame) ---\n", tot / nf);
        for (size_t i = 0; i < std::min<size_t>(15, v.size()); ++i) {
            double ms = (double)v[i].second.qpc * 1000.0 / (double)g_qpcFreq / nf;
            uintptr_t rva = (v[i].first > g_exeBase) ? (v[i].first - g_exeBase) : v[i].first;
            fprintf(f, "  %2zu. %6.3f ms/f (%6.1f calls/f) vtbl_rva=0x%08llX\n", i + 1, ms, (double)v[i].second.calls / nf, (unsigned long long)rva);
        }
    }
    g_cpuComp.clear(); g_cpuAct.clear(); g_cpuBp.clear(); g_cpuSlate.clear();
    ReleaseSRWLockExclusive(&g_cpuProfLock);
    fclose(f);
}

// v3.3 Dynamic Camera-Moving Gate: tracks BP_CameraPuckPawn RootComponent translation
// When camera is moving/panning (or within 300ms of movement), C_CameraComposerCoordinator runs at 100% native Hz (0ms)!
// When camera is completely stationary, it drops to 66ms (15 Hz), saving ~2.1 ms/frame on Zen 2 with ZERO panning stutter!
static std::atomic<int64_t> g_lastCamMoveQpc{0};
static double g_prevCamX = 0.0, g_prevCamY = 0.0, g_prevCamZ = 0.0;
static bool g_hasPrevCam = false;
static const void* g_camCoordCls = nullptr;
static const void* g_camPuckCls = nullptr;
static const void* g_camMgrCls = nullptr;
static const void* g_skelCls = nullptr;
static const void* g_cursorCls = nullptr;
static const void* g_sataMoveCls = nullptr;
static int32_t g_cursorRootOff = -1;
static double g_prevWCurX = 0.0, g_prevWCurY = 0.0, g_prevWCurZ = 0.0;
static bool g_hasPrevWCur = false;
static std::atomic<int64_t> g_lastWCurMoveQpc{0};
static int32_t g_rootCompOff = -1;
static int32_t g_attParOffGlobal = 200; // dynamically verified = 200 on SK_Brentaal_010

static inline bool IsAnyCamKeyHeld() {
    return (GetAsyncKeyState('W') & 0x8000) || (GetAsyncKeyState('A') & 0x8000) ||
           (GetAsyncKeyState('S') & 0x8000) || (GetAsyncKeyState('D') & 0x8000) ||
           (GetAsyncKeyState('Q') & 0x8000) || (GetAsyncKeyState('E') & 0x8000) ||
           (GetAsyncKeyState(VK_UP) & 0x8000) || (GetAsyncKeyState(VK_DOWN) & 0x8000) ||
           (GetAsyncKeyState(VK_LEFT) & 0x8000) || (GetAsyncKeyState(VK_RIGHT) & 0x8000) ||
           (GetAsyncKeyState(VK_MBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
}

// Disabled by default (0): never throttle unit movement or skeletal animations!
static std::atomic<int32_t> g_idleAnimMs{0};
static SRWLOCK g_statOwnerLock = SRWLOCK_INIT;
static std::unordered_set<const void*> g_stationaryOwners;

// v3.4 Stationary Cursor Gate
static POINT g_prevCursorPt = {-99999, -99999};
static std::atomic<int64_t> g_lastCursorMoveQpc{0};

// v3.4 SceneCapture2D Rate Limiter (FScene::UpdateSceneCaptureContents @ 0x05C63A60, steal=21)
using FnUpdateSceneCap = void(__fastcall*)(void* scene, void* capComp, void* renderBuilder);
static FnUpdateSceneCap g_origUpdateSceneCap = nullptr;
static std::atomic<int32_t> g_sceneCapMinMs{100}; // 10 Hz for UI 3D portraits/captures
static std::atomic<uint64_t> g_scPass{0}, g_scSkip{0};
static SRWLOCK g_scLock = SRWLOCK_INIT;
static std::unordered_map<const void*, int64_t> g_scLastQpc;

static void __fastcall Hook_UpdateSceneCap(void* scene, void* capComp, void* renderBuilder) {
    int32_t minMs = g_sceneCapMinMs.load(std::memory_order_relaxed);
    if (minMs > 0 && capComp) {
        int64_t now = QpcNow();
        int64_t minQpc = (g_qpcFreq * minMs) / 1000;
        bool skip = false;
        AcquireSRWLockExclusive(&g_scLock);
        auto it = g_scLastQpc.find(capComp);
        if (it != g_scLastQpc.end() && (now - it->second) < minQpc) {
            skip = true;
        } else {
            g_scLastQpc[capComp] = now;
        }
        ReleaseSRWLockExclusive(&g_scLock);
        if (skip) {
            g_scSkip.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_scPass.fetch_add(1, std::memory_order_relaxed);
    g_origUpdateSceneCap(scene, capComp, renderBuilder);
}

static bool SafeReadActorPos(const void* actor, int32_t rootOff, double& ox, double& oy, double& oz) {
    if (!actor || rootOff < 0) return false;
    __try {
        const void* root = *reinterpret_cast<const void* const*>(reinterpret_cast<const uint8_t*>(actor) + rootOff);
        if (!root || reinterpret_cast<uintptr_t>(root) < 0x100000) return false;
        const double* tr = reinterpret_cast<const double*>(reinterpret_cast<const uint8_t*>(root) + 0x200);
        ox = tr[0]; oy = tr[1]; oz = tr[2];
        return std::isfinite(ox) && std::isfinite(oy) && std::isfinite(oz);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void __fastcall Hook_CompTick(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent) {
    void* target = const_cast<void*>(SafeReadPtr(self, 0x28));
    bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
    const void* cls = target ? SafeReadPtr(target, 0x10) : nullptr;
    if (!g_optNoTickGov && target && cls) {
        // NOTE: Do NOT throttle CharacterMovementComponent or USkeletalMeshComponent (tactical movement uses root/spline motion!)
        int32_t minMs = GetClassPolicyMs(cls);
        if (minMs < 0) {
            SafeSetCompTickEnabled(target, 0);
            g_ticksSkipped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (minMs > 0) {
            bool applyNow = false;
            AcquireSRWLockExclusive(&g_instLock);
            if (g_nativeIntApplied.size() > 32768) g_nativeIntApplied.clear();
            if (g_nativeIntApplied.insert(target).second) applyNow = true;
            ReleaseSRWLockExclusive(&g_instLock);
            if (applyNow) {
                SafeSetCompTickInterval(target, static_cast<float>(minMs) / 1000.0f);
                g_nativeCooldowns.fetch_add(1, std::memory_order_relaxed);
            }
            g_ticksPassed.fetch_add(1, std::memory_order_relaxed);
            int64_t t0 = prof ? QpcNow() : 0;
            g_origCompTick(self, dt, tickType, myThread, graphEvent);
            if (prof && cls) RecordCpu(g_cpuComp, cls, QpcNow() - t0);
            return;
        }
    }
    int64_t t0 = prof ? QpcNow() : 0;
    g_origCompTick(self, dt, tickType, myThread, graphEvent);
    if (prof && cls) RecordCpu(g_cpuComp, cls, QpcNow() - t0);
}

static void __fastcall Hook_ActorTick(void* self, float dt, int32_t tickType, void* myThread, void* graphEvent) {
    const void* target = SafeReadPtr(self, 0x28);
    if (target) {
        const void* cls = SafeReadPtr(target, 0x10);
        if (cls) {
            // Track world-space cursor translation (works identically for Steam Deck thumbsticks, trackpad, AND mouse!)
            if (cls == g_cursorCls || (!g_cursorCls && ObjPathLower(cls).find("abrunoworldspacecursor") != std::string::npos)) {
                g_cursorCls = cls;
                if (g_cursorRootOff < 0) {
                    PropInfo rp = FindPropOffset(cls, "rootcomponent");
                    if (rp.offset >= 0) {
                        g_cursorRootOff = rp.offset;
                        LogLine("[CURSOR] Resolved ABrunoWorldSpaceCursor::RootComponent offset=0x%X", g_cursorRootOff);
                    }
                }
                double cx = 0, cy = 0, cz = 0;
                if (SafeReadActorPos(target, g_cursorRootOff, cx, cy, cz)) {
                    if (!g_hasPrevWCur || fabs(cx - g_prevWCurX) > 0.5 || fabs(cy - g_prevWCurY) > 0.5 || fabs(cz - g_prevWCurZ) > 0.5) {
                        g_prevWCurX = cx; g_prevWCurY = cy; g_prevWCurZ = cz;
                        g_hasPrevWCur = true;
                        g_lastWCurMoveQpc.store(QpcNow(), std::memory_order_relaxed);
                    }
                }
                // Always run ABrunoWorldSpaceCursor at 100% native Hz!
                bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
                int64_t t0 = prof ? QpcNow() : 0;
                g_origActorTick(self, dt, tickType, myThread, graphEvent);
                if (prof) RecordCpu(g_cpuAct, cls, QpcNow() - t0);
                return;
            }
            // Smart World-Cursor-Dirty Cache for BP_SATA_Move (saves ~11 ms/frame when tile hasn't changed, 0ms latency when moving!)
            if (!g_optNoTickGov && g_optSmartMoveCache.load(std::memory_order_relaxed) &&
                (cls == g_sataMoveCls || (!g_sataMoveCls && ObjPathLower(cls).find("bp_sata_move") != std::string::npos))) {
                g_sataMoveCls = cls;
                int64_t now = QpcNow();
                bool curDirty = !g_hasPrevWCur || (now - g_lastWCurMoveQpc.load(std::memory_order_relaxed)) < (g_qpcFreq * 200 / 1000);
                if (!curDirty) {
                    if (!ShouldRunDynamicTick(target, dt, 250)) return;
                } else {
                    FlushAccumDt(target, dt);
                }
                bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
                int64_t t0 = prof ? QpcNow() : 0;
                g_origActorTick(self, dt, tickType, myThread, graphEvent);
                if (prof) RecordCpu(g_cpuAct, cls, QpcNow() - t0);
                return;
            }
        }
    }
    if (!ShouldRunTick(target, dt)) return;
    bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
    int64_t t0 = prof ? QpcNow() : 0;
    g_origActorTick(self, dt, tickType, myThread, graphEvent);
    if (prof && target) {
        const void* cls = SafeReadPtr(target, 0x10);
        if (cls) RecordCpu(g_cpuAct, cls, QpcNow() - t0);
    }
}

// ---------------------------------------------------------------------------
// 2B. Native Blueprint / UMG Function Governor (ProcessLocalScriptFunction)
//     Only installed when UE4SS.dll is NOT loaded and SWZC_NO_BPGOV != 1.
// ---------------------------------------------------------------------------
static FnProcessLocalScript g_origBpFunc = nullptr;
static SRWLOCK g_bpPolicyLock = SRWLOCK_INIT;
static std::unordered_map<const void*, int32_t> g_bpFnPolicyMs;
struct BpKey {
    const void* ctx;
    const void* fn;
    bool operator==(const BpKey& o) const { return ctx == o.ctx && fn == o.fn; }
};
struct BpKeyHash {
    size_t operator()(const BpKey& k) const {
        return std::hash<const void*>()(k.ctx) ^ (std::hash<const void*>()(k.fn) << 1);
    }
};
static SRWLOCK g_bpInstLock = SRWLOCK_INIT;
static std::unordered_map<BpKey, int64_t, BpKeyHash> g_bpInstLastQpc;
static std::atomic<uint64_t> g_bpSkipped{0};

static int32_t ResolveBpFuncPolicyMs(const void* fn) {
    if (!fn) return 0;
    std::string p = ObjPathLower(fn);
    if (p.empty()) return 0;
    if (p.find("sm_unitreaction") != std::string::npos && p.find(":tick") != std::string::npos) return 50;
    if (p.find("sm_unitstance") != std::string::npos && p.find(":tick") != std::string::npos) return 50;
    if (p.find("bp_fx_cs_decal_base") != std::string::npos && p.find("updatefunc") != std::string::npos) return 50;
    if (p.find("bp_tacticalregionbox") != std::string::npos && p.find("setvisualelements") != std::string::npos) return 50;
    if (p.find("c_cameraviewevaluator") != std::string::npos && (p.find("determine view validity") != std::string::npos || p.find("evaluateview") != std::string::npos)) return 100;
    return 0;
}

static inline int32_t GetBpFuncPolicyMs(const void* fn) {
    if (!fn) return 0;
    AcquireSRWLockShared(&g_bpPolicyLock);
    auto it = g_bpFnPolicyMs.find(fn);
    if (it != g_bpFnPolicyMs.end()) {
        int32_t v = it->second;
        ReleaseSRWLockShared(&g_bpPolicyLock);
        return v;
    }
    ReleaseSRWLockShared(&g_bpPolicyLock);
    int32_t v = ResolveBpFuncPolicyMs(fn);
    AcquireSRWLockExclusive(&g_bpPolicyLock);
    if (g_bpFnPolicyMs.size() > 16384) g_bpFnPolicyMs.clear();
    g_bpFnPolicyMs.emplace(fn, v);
    ReleaseSRWLockExclusive(&g_bpPolicyLock);
    return v;
}

static void __fastcall Hook_BPFunc(void* Context, void* Stack, void* Result) {
    if (!g_optNoBpGov && Context && Stack) {
        const void* fn = SafeReadPtr(Stack, 0x10); // FFrame::Node
        int32_t minMs = GetBpFuncPolicyMs(fn);
        if (minMs > 0) {
            int64_t now = QpcNow();
            int64_t minTicks = (g_qpcFreq * (int64_t)minMs) / 1000;
            bool skip = false;
            AcquireSRWLockExclusive(&g_bpInstLock);
            if (g_bpInstLastQpc.size() > 16384) g_bpInstLastQpc.clear();
            auto& last = g_bpInstLastQpc[BpKey{Context, fn}];
            if (last != 0 && (now - last) < minTicks) {
                skip = true;
            } else {
                last = now;
            }
            ReleaseSRWLockExclusive(&g_bpInstLock);
            if (skip) {
                g_bpSkipped.fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
    }
    bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
    int64_t t0 = prof ? QpcNow() : 0;
    g_origBpFunc(Context, Stack, Result);
    if (prof && Stack) {
        const void* fn = SafeReadPtr(Stack, 0x10);
        if (fn) RecordCpu(g_cpuBp, fn, QpcNow() - t0);
    }
}

// ---------------------------------------------------------------------------
// 3. Map-Load Native Optimizer + Runtime ISM Batcher (via UWorld::Tick)
// ---------------------------------------------------------------------------
static FnWorldTick g_origWorldTick = nullptr;
static void* g_lastWorld = nullptr;
static int64_t g_worldLoadQpc = 0;
static bool g_didPass1 = false, g_didPass2 = false;
static std::unordered_set<void*> g_batchedOrigins;
static std::atomic<int64_t> g_lastStatsQpc{0};
static int64_t g_prevWorldFrameQpc = 0;
static std::vector<float> g_frameTimesMs;

static void ExecCvar(void* world, const wchar_t* cmd) {
    if (!world || !g_execConsole || !cmd) return;
    FString fs(cmd);
    __try { g_execConsole(world, &fs, nullptr); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void ApplyNonUpscalingCVars(void* world) {
    static const wchar_t* const kCvars[] = {
        L"r.Nanite 0",
        L"r.Nanite.Tessellation 0",
        L"r.DynamicGlobalIlluminationMethod 0",
        L"r.Lumen.DiffuseIndirect.Allow 0",
        L"r.Lumen.TranslucencyVolume.Enable 0",
        L"r.ReflectionMethod 0",
        L"r.Lumen.Reflections.Allow 0",
        L"r.DistanceFieldAO 0",
        L"r.SkyLight.RealTimeReflectionCapture 0",
        L"r.SkylightIntensityMultiplier 0.72",
        L"r.LightShaftQuality 0",
        L"r.Shadow.Virtual.Enable 0",
        L"r.AllowPointLightCubemapShadows 0",
        L"r.Shadow.PerObject 0",
        L"r.Shadow.CacheWholeSceneShadows 1",
        L"r.Shadow.CachedShadowsCastFromMovablePrimitives 0",
        L"r.Shadow.WholeSceneShadowCacheMb 32",
        L"r.Shadow.CSMCaching 1",
        L"r.Shadow.MaxNumPointShadowCacheUpdatesPerFrame 0",
        L"r.Shadow.MaxNumSpotShadowCacheUpdatesPerFrame 2",
        L"r.CapsuleShadows 1",
        L"r.CapsuleShadowsFullResolution 0",
        L"r.LightFunctionQuality 1",
        L"r.AllowLandscapeShadows 0",
        L"r.LightMaxDrawDistanceScale 1.0",
        L"r.VolumetricFog 0",
        L"r.VolumetricCloud 0",
        L"r.Fog 1",
        L"r.HairStrands.Enable 0",
        L"r.HairStrands.Strands 0",
        L"r.Cloth.Enable 0",
        L"r.HologramCaptureRenderPass 1",
        L"r.HologramCaptureUseMainNanitePass 0",
        L"r.HologramCaptureCopyMainSceneDepthPrePass 1",
        L"r.HologramCaptureEnableFastClear 1",
        L"r.HologramCapture.BloomDownsample 4",
        L"r.DetailMode 2",
        L"r.SkinCache.Mode 0",
        L"r.SkinCache.DefaultBehavior 0",
        L"r.SceneColorFormat 3",
        L"r.GBufferFormat 1",
        L"r.SeparateTranslucency 1",
        L"r.SeparateTranslucencyScreenPercentage 100",
        L"r.TranslucentLightingVolume 0",
        L"r.TranslucencyLightingVolumeDim 16",
        L"r.UseClusteredDeferredShading 0",
        L"r.TemporalAA.Upsampling 1",
        L"r.TemporalAA.R11G11B10History 1",
        L"r.DepthOfFieldQuality 0",
        L"r.MotionBlurQuality 0",
        L"r.LensFlareQuality 0",
        L"r.SceneColorFringeQuality 0",
        L"r.Tonemapper.Sharpen 0.55",
        L"r.Tonemapper.Quality 2",
        L"br.graphics.IsFSRAllowed 1",
        L"br.graphics.IsFSRFGAllowed 1",
        L"Slate.EnableGlobalInvalidation 1",
        L"Slate.CopyBackbufferToSlatePostRenderTargets 1",
        L"Slate.EnableRetainedRendering 1",
        L"Slate.DeferRetainedRenderingRenderThread 1",
        L"Slate.EnableFastWidgetPath 1",
        L"Slate.BackgroundBlurDownsample 2",
        L"r.EarlyZPass 1",
        L"r.EarlyZPassMovable 0",
        L"r.HZBOcclusion 0",
        L"r.AllowOcclusionQueries 0",
        L"r.ParallelShadows 1",
        L"r.ParallelBasePass 1",
        L"r.ParallelTranslucency 1",
        L"r.RHICmdUseParallelAlgorithms 1",
        L"r.Streaming.MaxTempMemoryAllowed 128",
        L"r.Streaming.AmortizeCPUToGPUCopy 1",
        L"r.Streaming.MaxNumTexturesToStreamPerFrame 4",
        L"r.VT.MaxUploadsPerFrame 4",
        L"r.VT.MaxTilesProducedPerFrame 4",
        L"gc.IncrementalBeginDestroyEnabled 1",
        L"gc.AllowParallelGC 1",
        L"gc.TimeLimit 2.0",
        L"gc.NumRetriesBeforeForcingGC 10",
        L"gc.MultithreadedDestructionEnabled 1",
        L"r.PSOPrecaching 1",
        L"r.PSOPrecache.ProxyCreationWhenPSOReady 1",
        L"r.PSOPrecache.GlobalShaders 1",
        L"r.ShaderPipelineCache.BatchTime 4",
        L"r.ShaderPipelineCache.BackgroundBatchTime 1",
        L"a.URO.Enable 1",
        L"a.URO.ForceAnimRate 0",
        L"a.URO.ForceInterpolation 1",
        L"a.ParallelAnimEvaluation 1",
        L"a.ParallelAnimUpdate 1",
        L"a.ParallelAnimInterpolation 1",
        L"a.ParallelBlendPhysics 1",
        L"a.ParallelGDME 1",
        L"p.ClothPhysics 0",
        L"p.ChaosCloth.Enable 0",
        L"a.AnimNode.RigidBody.Enable 0",
        L"p.Chaos.Solver.Iterations 1",
        L"br.graphics.EnableCutdownObjectHiding 1",
        L"br.ObjectHiding.EventDrivenClean 1",
        L"br.ObjHiding.SkipFloorFiltering 1",
        L"br.Camera.SuspendIdleCoordinators 1",
        L"br.camera.enableslowtick 1",
        L"br.SignificanceManager.Enabled 1",
        L"br.SignificanceManager.GateAttachedWeapons 1",
        L"br.SignificanceManager.GateLastRenderedTime 1",
        L"br.SignificanceManager.GateMovement 1",
        L"br.SignificanceManager.TacticalDistanceDemotion 1",
        L"br.npc.Optimizations 1",
        L"br.EnableClearJunkAnimInstances 1",
        L"br.UI.SkipSortUIInputBindings 1",
        L"br.SaveGame.BackgroundSaving 1",
        L"br.SaveGame.ParallelizeGathering 1",
        L"br.graphics.PerfTelemetryEnabled 0",
        L"br.graphics.NaniteTelemetryEnabled 0",
        L"br.graphics.VTWatermarkTelemetryEnabled 0",
    };
    for (auto c : kCvars) ExecCvar(world, c);
    wchar_t fgAsync[64];
    swprintf_s(fgAsync, L"r.FidelityFX.FI.AllowAsyncWorkloads %d", g_optFsr3Async.load(std::memory_order_relaxed) ? 1 : 0);
    ExecCvar(world, fgAsync);
}

static bool ReadUObjSlot(int32_t idx, void*& outObj, int32_t& outFlags) {
    outObj = nullptr;
    outFlags = 0;
    __try {
        int32_t chunkIdx = idx >> 16;
        int32_t within = idx & 0xFFFF;
        if (chunkIdx < 0 || chunkIdx >= g_objObjects->NumChunks) return false;
        FUObjectItem* chunk = g_objObjects->Objects[chunkIdx];
        if (!chunk) return false;
        FUObjectItem& it = chunk[within];
        outObj = it.Object;
        outFlags = it.Flags;
        return outObj != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool SafeReadFTransform(const void* comp, FTransform64& out) {
    __try {
        memcpy(out.raw, static_cast<const uint8_t*>(comp) + 0x1E0, 96);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool SafeWriteU8(void* obj, int32_t off, uint8_t val) {
    if (!obj || off < 0) return false;
    __try {
        *(static_cast<uint8_t*>(obj) + off) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void SafeSetBoolProp(void* obj, const PropInfo& pi, bool val) {
    if (!obj || pi.offset < 0) return;
    __try {
        uint8_t* p = static_cast<uint8_t*>(obj) + pi.offset + pi.byteOff;
        uint8_t mask = pi.fieldMask ? pi.fieldMask : 0xFF;
        if (val) *p = (*p & ~mask) | (pi.byteMask ? pi.byteMask : 1);
        else *p = (*p & ~mask);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

struct IsmKey {
    void* mesh;
    uint8_t castShadow;
    int32_t cellX;
    int32_t cellY;
    uint64_t matHash;
    bool operator==(const IsmKey& o) const {
        return mesh == o.mesh && castShadow == o.castShadow &&
               cellX == o.cellX && cellY == o.cellY && matHash == o.matHash;
    }
};
struct IsmKeyHash {
    size_t operator()(const IsmKey& k) const {
        size_t h = std::hash<void*>()(k.mesh);
        h ^= (size_t(k.castShadow) << 1);
        h ^= (std::hash<int32_t>()(k.cellX) + 0x9e3779b9 + (h << 6) + (h >> 2));
        h ^= (std::hash<int32_t>()(k.cellY) + 0x9e3779b9 + (h << 6) + (h >> 2));
        h ^= (static_cast<size_t>(k.matHash) + 0x9e3779b9 + (h << 6) + (h >> 2));
        return h;
    }
};
struct IsmBucketData {
    std::vector<void*> comps;
    int32_t ovCount = 0;
    void* ovMats[8] = {};
};
static uint64_t HashOverrideMats(void* const* mats, int32_t count) {
    uint64_t h = 1469598103934665603ULL;
    for (int32_t i = 0; i < count; ++i) {
        uint64_t v = reinterpret_cast<uintptr_t>(mats[i]);
        for (int b = 0; b < 8; ++b) {
            h ^= (v & 0xFFULL);
            h *= 1099511628211ULL;
            v >>= 8;
        }
    }
    return h;
}

static bool SafeReadNumObjs(int32_t* out) {
    __try { *out = g_objObjects->NumElements; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeSetSkyAndRecap(void* sl, int32_t colOff, FLinearColor col) {
    __try {
        *reinterpret_cast<FLinearColor*>(static_cast<uint8_t*>(sl) + colOff) = col;
        if (g_skyRecapture) g_skyRecapture(sl);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeReadLightSh(void* l, int32_t radOff, uint8_t* castSh, float* rad) {
    __try {
        *castSh = ((*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(l) + 0x26C)) >> 1) & 1;
        if (radOff >= 0) *rad = *reinterpret_cast<const float*>(static_cast<const uint8_t*>(l) + radOff);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeSceneSetVis(void* obj, uint8_t vis) {
    if (!obj || !g_sceneSetVis) return false;
    __try { g_sceneSetVis(obj, vis, 0); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeTrimLight(void* l) {
    __try { if (g_lightSetCastSh) g_lightSetCastSh(l, 0); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeReadSmcMeta(void* sm, int32_t mobOff, int32_t attParOff,
                            uint8_t* vis, uint8_t* castSh, void** mesh,
                            int32_t* ovNum, void* ovMats[8],
                            void** owner, uint8_t* mob,
                            double* sphereRad, void** attParent) {
    __try {
        auto p = static_cast<uint8_t*>(sm);
        *vis = (p[0x1A0] >> 5) & 1;
        if (!*vis) return true;
        *castSh = (p[0x26E] >> 2) & 1;
        *mesh = *reinterpret_cast<void**>(p + 0x5E0);
        int32_t n = *reinterpret_cast<int32_t*>(p + 0x590);
        *ovNum = n;
        if (n > 0 && n <= 8) {
            void** arr = *reinterpret_cast<void***>(p + 0x588);
            if (arr) {
                for (int32_t i = 0; i < n; ++i) ovMats[i] = arr[i];
            } else {
                *ovNum = 0;
            }
        }
        *owner = *reinterpret_cast<void**>(p + 0xA0);
        if (mobOff >= 0) *mob = *(p + mobOff);
        *sphereRad = *reinterpret_cast<const double*>(p + 0x138); // USceneComponent::Bounds.SphereRadius
        *attParent = (attParOff >= 0) ? *reinterpret_cast<void**>(p + attParOff) : nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafePruneSmcShadow(void* sm) {
    __try {
        auto p = static_cast<uint8_t*>(sm);
        if (((p[0x26E] >> 2) & 1) == 0) return false;
        p[0x26E] &= ~0x04;
        if (g_markRenderDirty) g_markRenderDirty(sm);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void* SafeGetIsmcCls() {
    __try { return g_ismcGetCls(); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void* SafeConstructObj(const FStaticConstructObjectParams* params) {
    __try { return g_staticConstruct(params); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static bool SafeSetupIsmc(void* ismc, void* hostOwner, void* mesh, uint8_t castSh, int32_t mobOff,
                          int32_t ovCount, void* const* ovMats, int32_t preAllocCount) {
    __try {
        if (g_addInstComp && hostOwner) g_addInstComp(hostOwner, ismc);
        g_smcSetMesh(ismc, mesh);
        if (g_setMaterial && ovCount > 0 && ovMats) {
            for (int32_t i = 0; i < ovCount; ++i) {
                if (ovMats[i]) g_setMaterial(ismc, i, ovMats[i]);
            }
        }
        g_primSetColl(ismc, 0);
        auto ip = static_cast<uint8_t*>(ismc);
        if (castSh) ip[0x26E] |= 0x04; else ip[0x26E] &= ~0x04;
        if (mobOff >= 0) ip[mobOff] = 0;
        g_regComp(ismc);
        if (g_ismcPreAlloc && preAllocCount > 0) g_ismcPreAlloc(ismc, preAllocCount);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeAddInstAndHide(void* ismc, void* orig, const FTransform64* xf) {
    __try {
        g_ismcAddInst(ismc, xf, 1);
        g_sceneSetVis(orig, 0, 0);
        static_cast<uint8_t*>(orig)[0x26E] &= ~0x04;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void RunNativeMapOptimizePass(void* world, const std::string& wnameLow, int passIdx) {
    bool isHub = (wnameLow.find("hub_root") != std::string::npos);
    if (passIdx == 1) ApplyNonUpscalingCVars(world);
    if (!g_objObjects || !g_objObjects->Objects) return;

    int32_t numObjs = 0;
    if (!SafeReadNumObjs(&numObjs) || numObjs <= 0 || numObjs > 2000000) return;

    static const void* s_skyCls = nullptr;
    static const void* s_ptCls = nullptr;
    static const void* s_spCls = nullptr;
    static const void* s_rcCls = nullptr;
    static const void* s_skCls = nullptr;
    static const void* s_smCls = nullptr;
    static PropInfo s_skyBlack, s_skyCol, s_lightRad, s_skUro, s_skVisTick, s_mob, s_attPar;
    static bool s_propsInit = false;

    std::vector<void*> skies, lights, skels, smcs;
    std::unordered_map<const void*, int> clsTag;

    for (int32_t i = 0; i < numObjs; ++i) {
        void* obj = nullptr;
        int32_t flags = 0;
        if (!ReadUObjSlot(i, obj, flags)) continue;
        if (flags & (0x04000000 | 0x08000000 | 0x20000000)) continue;
        const void* cls = SafeReadPtr(obj, 0x10);
        if (!cls) continue;

        int tag = 0;
        auto it = clsTag.find(cls);
        if (it != clsTag.end()) {
            tag = it->second;
        } else {
            std::string cp = ObjPathLower(cls);
            if (cp == "/script/engine.skylightcomponent") { s_skyCls = cls; tag = 1; }
            else if (cp == "/script/engine.pointlightcomponent") { s_ptCls = cls; tag = 2; }
            else if (cp == "/script/engine.spotlightcomponent") { s_spCls = cls; tag = 2; }
            else if (cp == "/script/engine.rectlightcomponent") { s_rcCls = cls; tag = 2; }
            else if (cp == "/script/engine.skeletalmeshcomponent" ||
                     (cp.find("skeletalmeshcomponent") != std::string::npos && cp.find("default__") == std::string::npos)) {
                if (!s_skCls || cp == "/script/engine.skeletalmeshcomponent") s_skCls = cls;
                tag = 3;
            }
            else if (cp == "/script/engine.staticmeshcomponent") { s_smCls = cls; tag = 4; }
            else if (cp == "/script/engine.charactermovementcomponent") { g_cmcCls = cls; tag = 5; }
            clsTag.emplace(cls, tag);
        }
        if (tag == 1) skies.push_back(obj);
        else if (tag == 2) lights.push_back(obj);
        else if (tag == 3) skels.push_back(obj);
        else if (tag == 4) smcs.push_back(obj);
    }

    if (!s_propsInit && s_skyCls && s_skCls && s_smCls) {
        s_skyBlack = FindPropOffset(s_skyCls, "blowerhemisphereisblack");
        s_skyCol = FindPropOffset(s_skyCls, "lowerhemispherecolor");
        if (s_ptCls) s_lightRad = FindPropOffset(s_ptCls, "attenuationradius");
        s_skUro = FindPropOffset(s_skCls, "benableupdaterateoptimizations");
        s_skVisTick = FindPropOffset(s_skCls, "visibilitybasedanimtickoption");
        s_mob = FindPropOffset(s_smCls, "mobility");
        s_attPar = FindPropOffset(s_smCls, "attachparent");
        if (g_cmcCls) {
            g_cmcVel = FindPropOffset(g_cmcCls, "velocity");
            g_cmcAcc = FindPropOffset(g_cmcCls, "acceleration");
        }
        s_propsInit = true;
        LogLine("[PROPS] skyBlack=%d skyCol=%d lightRad=%d skUro=%d skVis=%d mob=%d attPar=%d cmcVel=%d cmcAcc=%d",
                s_skyBlack.offset, s_skyCol.offset, s_lightRad.offset, s_skUro.offset, s_skVisTick.offset, s_mob.offset, s_attPar.offset, g_cmcVel.offset, g_cmcAcc.offset);
    }

    int skyCnt = 0;
    if (passIdx == 1 && s_skyBlack.offset >= 0 && s_skyCol.offset >= 0) {
        FLinearColor col = {0.24f, 0.22f, 0.20f, 1.0f};
        const char* tag = "Neutral warm";
        if (isHub) { col = {0.26f, 0.24f, 0.22f, 1.0f}; tag = "HUB tungsten"; }
        else if (wnameLow.find("serolonis") != std::string::npos || wnameLow.find("desert") != std::string::npos) {
            col = {0.36f, 0.21f, 0.13f, 1.0f}; tag = "Serolonis terracotta";
        } else if (wnameLow.find("brentaal") != std::string::npos || wnameLow.find("umbara") != std::string::npos) {
            col = {0.18f, 0.22f, 0.26f, 1.0f}; tag = "Cool stone/rain";
        }
        for (void* sl : skies) {
            std::string op = ObjPathLower(sl);
            if (op.find("default__") != std::string::npos) continue;
            SafeSetBoolProp(sl, s_skyBlack, false);
            if (SafeSetSkyAndRecap(sl, s_skyCol.offset, col)) skyCnt++;
        }
        ExecCvar(world, L"r.SkylightRecapture");
        LogLine("[SKY] bounce=[%s] updated=%d", tag, skyCnt);
    }

    float radCut = isHub ? 350.0f : 1200.0f;
    int32_t cullMode = g_optLocalLightCull.load(std::memory_order_relaxed);
    float cullRad = isHub ? 0.0f : ((cullMode == 1) ? 600.0f : ((cullMode == 2) ? 1200.0f : 0.0f));
    int shTrim = 0, lCull = 0;
    for (void* l : lights) {
        std::string lp = ObjPathLower(l);
        if (lp.empty() || lp.find("default__") != std::string::npos) continue;
        if (lp.find("char") != std::string::npos || lp.find("hero") != std::string::npos ||
            lp.find("key") != std::string::npos || lp.find("rim") != std::string::npos ||
            lp.find("hawk") != std::string::npos || lp.find("holo") != std::string::npos ||
            lp.find("portrait") != std::string::npos || lp.find("custom") != std::string::npos) continue;
        uint8_t castSh = 0;
        float rad = 1000.0f;
        if (!SafeReadLightSh(l, s_lightRad.offset, &castSh, &rad)) continue;
        if (castSh && rad < radCut && SafeTrimLight(l)) shTrim++;
        if (cullRad > 0.0f && rad > 1.0f && rad < cullRad) {
            if (g_sceneSetVis) { SafeSceneSetVis(l, 0); lCull++; }
        }
    }

    int skCnt = 0, skVisCnt = 0;
    if (s_skUro.offset >= 0 || s_skVisTick.offset >= 0) {
        for (void* sk : skels) {
            std::string op = ObjPathLower(sk);
            if (op.find("default__") != std::string::npos) continue;
            if (s_skUro.offset >= 0) {
                SafeSetBoolProp(sk, s_skUro, true);
                skCnt++;
            }
            // Offscreen skeletal mesh animation culling (OnlyTickPoseWhenRendered = 3) for non-hero/non-cinematic meshes
            if (s_skVisTick.offset >= 0 && op.find("hero") == std::string::npos && op.find("hawk") == std::string::npos &&
                op.find("cinematic") == std::string::npos && op.find("portrait") == std::string::npos) {
                if (SafeWriteU8(sk, s_skVisTick.offset, 3)) skVisCnt++;
            }
        }
    }

    // Upgrade B: Two-tier visual-identity-preserving small-prop shadow pruning (< 220cm sphere radius)
    // Runs BEFORE ISM bucketing so pruned clutter cleanly enters castShadow=0 ISM buckets!
    int smShPrune = 0;
    if (!g_optNoShPrune) {
        static const char* const kKeepShTokens[] = {
            "cover","door","destruct","interact","char","hero","weapon","droid",
            "vehicle","holo","portrait","barge","turret","reactor","wall","pillar",
            "column","arch","building","bunker","roof","tower","bridge","crate",
            "box","container","barricade","stair","ramp","gate"
        };
        for (void* sm : smcs) {
            if (g_batchedOrigins.count(sm)) continue;
            uint8_t vis = 0, castSh = 0, mob = 2;
            void* mesh = nullptr;
            int32_t ovNum = 0;
            void* ovMats[8] = {};
            void* owner = nullptr;
            double sphereRad = 0.0;
            void* attParent = nullptr;
            if (!SafeReadSmcMeta(sm, s_mob.offset, s_attPar.offset, &vis, &castSh, &mesh, &ovNum, ovMats, &owner, &mob, &sphereRad, &attParent)) continue;
            if (!vis || !castSh || !mesh || !owner) continue;
            if (!(sphereRad > 0.1 && sphereRad < 220.0)) continue;
            std::string op = ObjPathLower(owner);
            std::string mp = ObjPathLower(mesh);
            if (ContainsAny(op, kKeepShTokens, sizeof(kKeepShTokens)/sizeof(kKeepShTokens[0])) ||
                ContainsAny(mp, kKeepShTokens, sizeof(kKeepShTokens)/sizeof(kKeepShTokens[0]))) continue;
            if (SafePruneSmcShadow(sm)) smShPrune++;
        }
    }

    // Upgrade A: Expanded Spatial ISM Batcher (48m cells, OverrideMaterials, safe plain StaticMeshActor Movable)
    int ismBuckets = 0, ismComps = 0, ismSaved = 0;
    int eligibleSmc = 0, bucketsGe4 = 0, ovBatched = 0, movBatched = 0;
    int rejVis = 0, rejMob = 0, rejTok = 0, rejPath = 0, rejScale = 0;
    bool hasIsmcCls = false;
    if (!g_optNoIsm && !isHub && g_ismcGetCls && g_staticConstruct && g_smcSetMesh && g_primSetColl && g_regComp && g_ismcAddInst && g_sceneSetVis) {
        static const char* const kSkipTokens[] = {
            "default__","hideable","objecthiding","cover","door","destruct","interact",
            "char","hero","weapon","droid","vehicle","holo","portrait","cinematic",
            "preview","sky","decal","fog","water","bp_sata","bp_preview"
        };
        std::unordered_map<IsmKey, IsmBucketData, IsmKeyHash> buckets;
        for (void* sm : smcs) {
            if (g_batchedOrigins.count(sm)) continue;
            uint8_t vis = 0, castSh = 0, mob = 2;
            void* mesh = nullptr;
            int32_t ovNum = 0;
            void* ovMats[8] = {};
            void* owner = nullptr;
            double sphereRad = 0.0;
            void* attParent = nullptr;
            if (!SafeReadSmcMeta(sm, s_mob.offset, s_attPar.offset, &vis, &castSh, &mesh, &ovNum, ovMats, &owner, &mob, &sphereRad, &attParent)) { rejVis++; continue; }
            if (!vis || !mesh || !owner || ovNum < 0 || ovNum > 8) { rejVis++; continue; }

            bool mobOk = (mob == 0 || mob == 1);
            bool isMovSma = false;
            if (!mobOk && mob == 2 && attParent == nullptr) {
                std::string ocls = ObjPathLower(SafeReadPtr(owner, 0x10));
                if (ocls == "/script/engine.staticmeshactor") {
                    mobOk = true;
                    isMovSma = true;
                }
            }
            if (!mobOk) { rejMob++; continue; }

            std::string op = ObjPathLower(owner);
            if (op.empty() || ContainsAny(op, kSkipTokens, sizeof(kSkipTokens)/sizeof(kSkipTokens[0]))) { rejTok++; continue; }
            if (op.find("/temp/") == std::string::npos && op.find("/game/game/maps/") == std::string::npos) { rejPath++; continue; }

            FTransform64 xf;
            if (!SafeReadFTransform(sm, xf)) { rejScale++; continue; }
            double tx = 0.0, ty = 0.0, sx = 1.0, sy = 1.0, sz = 1.0;
            memcpy(&tx, xf.raw + 0x20, sizeof(double));
            memcpy(&ty, xf.raw + 0x28, sizeof(double));
            memcpy(&sx, xf.raw + 0x40, sizeof(double));
            memcpy(&sy, xf.raw + 0x48, sizeof(double));
            memcpy(&sz, xf.raw + 0x50, sizeof(double));
            if (!std::isfinite(tx) || !std::isfinite(ty) ||
                !std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz) ||
                (sx * sy * sz) <= 0.0001) { rejScale++; continue; }

            int32_t cellX = static_cast<int32_t>(std::floor(tx / 9600.0));
            int32_t cellY = static_cast<int32_t>(std::floor(ty / 9600.0));
            uint64_t mHash = (ovNum > 0) ? HashOverrideMats(ovMats, ovNum) : 0ULL;
            eligibleSmc++;
            if (ovNum > 0) ovBatched++;
            if (isMovSma) movBatched++;
            auto& b = buckets[IsmKey{mesh, castSh, cellX, cellY, mHash}];
            if (b.comps.empty() && ovNum > 0) {
                b.ovCount = ovNum;
                for (int32_t i = 0; i < ovNum; ++i) b.ovMats[i] = ovMats[i];
            }
            b.comps.push_back(sm);
        }

        for (auto& kv : buckets) {
            if (kv.second.comps.size() >= 2) bucketsGe4++;
        }

        void* ismcCls = SafeGetIsmcCls();
        hasIsmcCls = (ismcCls != nullptr);
        if (ismcCls) {
            for (auto& kv : buckets) {
                auto& bd = kv.second;
                auto& list = bd.comps;
                if (list.size() < 2) continue;
                void* hostOwner = const_cast<void*>(SafeReadPtr(list[0], 0xA0));
                if (!hostOwner) continue;

                FStaticConstructObjectParams params = {};
                params.Class = ismcCls;
                params.Outer = hostOwner;
                void* ismc = SafeConstructObj(&params);
                if (!ismc || !SafeSetupIsmc(ismc, hostOwner, kv.first.mesh, kv.first.castShadow, s_mob.offset,
                                            bd.ovCount, bd.ovMats, static_cast<int32_t>(list.size()))) continue;

                int added = 0;
                for (void* orig : list) {
                    FTransform64 xf;
                    if (!SafeReadFTransform(orig, xf)) continue;
                    if (SafeAddInstAndHide(ismc, orig, &xf)) {
                        g_batchedOrigins.insert(orig);
                        added++;
                    }
                }
                if (added > 1) {
                    ismBuckets++;
                    ismComps += added;
                    ismSaved += (added - 1);
                }
            }
        }
    }

    LogLine("[OPT Pass%d %s] sky=%d shTrim=%d lCull=%d smShPrune=%d skelURO=%d smc=%d elig=%d (ov=%d mov=%d) rej(vis=%d mob=%d tok=%d path=%d sc=%d) b4=%d cls=%d ism=%d comps->%d buckets (-%d draws!)",
            passIdx, isHub ? "HUB" : "MISSION", skyCnt, shTrim, lCull, smShPrune, skCnt,
            (int)smcs.size(), eligibleSmc, ovBatched, movBatched,
            rejVis, rejMob, rejTok, rejPath, rejScale,
            bucketsGe4, hasIsmcCls ? 1 : 0,
            ismComps, ismBuckets, ismSaved);
}

// ---------------------------------------------------------------------------
// 4. v3.4 Persistent INI (SWZC_DeckNative.ini) + Native BitReactor Graphics
//    Menu Injection (Option 2) + Native FSR 3.1 FrameGen Hooks & Diagnostics
// ---------------------------------------------------------------------------
using FnFMemMalloc = void* (__fastcall*)(size_t Count, uint32_t Alignment);
using FnFMemRealloc = void* (__fastcall*)(void* Orig, size_t Count, uint32_t Alignment);
using FnFTextFromStr = void* (__fastcall*)(void* OutFText, const wchar_t* Str);
using FnFTextAssign = void* (__fastcall*)(void* DstFText, const void* SrcFText);
using FnFNameCtor = void (__fastcall*)(uint64_t* OutFName, const wchar_t* Str, int32_t FindType);
using FnStaticDupObj = void* (__fastcall*)(const void* Src, void* DestOuter, uint64_t DestName, uint32_t FlagMask, void* DestClass, int32_t DupMode, uint32_t InternalFlagsMask);
using FnFUObjSetFlags = void (__fastcall*)(FUObjectItem* Item, int32_t Flags);
using FnAllocSerial = int32_t (__fastcall*)(void* Unused, int32_t ObjIndex);
using FnFindFrag = void* (__fastcall*)(const void* Def, uint8_t bExact);
using FnGetNestedFrag = void* (__fastcall*)(const void* Def);
using FnOptionsVMGetFrag = void* (__fastcall*)(const void* VM);
using FnOptionsVMChanged = void (__fastcall*)(void* VM, const void* AssetId, const FString* OldV, const FString* NewV);
using FnOptionsVMRefresh = void (__fastcall*)(void* VM);
using FnFragSetValue = uint8_t (__fastcall*)(const void* Self, const FString* NewVal);
using FnFragGetStr = uint8_t (__fastcall*)(const void* Self, FString* OutVal);
using FnFragApply = uint8_t (__fastcall*)(const void* Self);
using FnFragGetVis = uint8_t (__fastcall*)(const void* Self);
using FnSetFrameGen = void (__fastcall*)(void* Self, const uint8_t* pMode);
using FnFFXCreateCustomPresent = void* (__fastcall*)(void* Self, void* Backend, uint32_t Flags, uint64_t RenderSize, uint64_t DisplaySize, void* P5, void* P6, int32_t Fmt, int32_t Api);
using FnFFXCreateSwapChainForHwnd = HRESULT (__fastcall*)(void* Self, void* pDevice, HWND hWnd, const void* pDesc, const void* pFsDesc, void* pOutput, void** ppSwapChain);
using FnFFXInterpFrame = void (__fastcall*)(void* Self, void* GraphBuilder);
using FnFFXInterpView = uint8_t (__fastcall*)(void* Self, void* GraphBuilder, void* CustomPresent, const void* SceneView, const void* ViewData, void* Tex1, void* Tex2, void* Tex3, uint32_t ViewIdx);

static FnFMemMalloc g_ueMalloc = nullptr;
static FnFMemRealloc g_ueRealloc = nullptr;
static FnFTextFromStr g_ftextFromStr = nullptr;
static FnFTextAssign g_ftextAssign = nullptr;
static FnFNameCtor g_fnameCtor = nullptr;
static FnStaticDupObj g_staticDupObj = nullptr;
static FnFUObjSetFlags g_fuobjSetFlags = nullptr;
static FnAllocSerial g_allocSerial = nullptr;
static FnFindFrag g_findUiFrag = nullptr;
static FnFindFrag g_findOptFrag = nullptr;
static FnGetNestedFrag g_getNestedFrag = nullptr;
static FnOptionsVMGetFrag g_vmGetOptFrag = nullptr;
static FnOptionsVMChanged g_vmValueChanged = nullptr;

static FnFragSetValue g_origFragSetVal = nullptr;
static FnFragGetStr g_origFragGetCur = nullptr;
static FnFragApply g_origFragApply = nullptr;
static FnFragGetStr g_origFragGetDef = nullptr;
static FnFragGetVis g_origFragGetVis = nullptr;
static FnOptionsVMRefresh g_origOptionsVMRefresh = nullptr;
static FnSetFrameGen g_origSetFrameGen = nullptr;
static FnFFXCreateCustomPresent g_origCreateCustomPresent = nullptr;
static FnFFXCreateSwapChainForHwnd g_origCreateSwapChainForHwnd = nullptr;
static FnFFXInterpFrame g_origInterpFrame = nullptr;
static FnFFXInterpView g_origInterpView = nullptr;

struct DeckOptionChoice {
    const wchar_t* display;
    const wchar_t* desc;
    const wchar_t* value;
};

struct DeckSettingSpec {
    int32_t id;
    const wchar_t* assetName;
    const wchar_t* iniKey;
    const wchar_t* title;
    const wchar_t* desc;
    const wchar_t* defaultVal;
    const DeckOptionChoice* choices;
    int32_t numChoices;
};

static const DeckOptionChoice kOptsVrs[] = {
    {L"Off",          L"Full 1x1 native shading everywhere (sharpest, honest default).", L"0"},
    {L"Lighting 2x2", L"Variable Rate Shading 2x2 on lighting/decal passes only.",       L"1"},
    {L"Hybrid",       L"2x1 BasePass + 2x2 lighting (excludes hologram capture).",       L"4"},
};
static const DeckOptionChoice kOptsLightCull[] = {
    {L"Off",        L"Keep all local lights visible (shadow trim only).",                L"0"},
    {L"Balanced",   L"Cull tiny non-hero fill lights (<600 cm radius).",                 L"1"},
    {L"Aggressive", L"Cull small non-hero local lights (<1200 cm radius).",              L"2"},
};
static const DeckOptionChoice kOptsBoolOnOff[] = {
    {L"Off", L"Disabled.", L"0"},
    {L"On",  L"Enabled.",  L"1"},
};
static const DeckOptionChoice kOptsPortraitHz[] = {
    {L"10 Hz",  L"Limit 3D UI portrait/capture updates to 10 Hz (recommended).",         L"100"},
    {L"20 Hz",  L"Limit 3D UI portrait/capture updates to 20 Hz.",                       L"50"},
    {L"Native", L"Update 3D UI captures every frame (higher GPU/CPU cost).",             L"0"},
};
static const DeckOptionChoice kOptsFsr3Async[] = {
    {L"Sync (Off)",  L"Synchronous FSR 3.1 Frame Gen (safer on RDNA 2 / vkd3d-proton).", L"0"},
    {L"Async (On)",  L"Enable async compute workloads for FSR 3.1 Frame Gen.",           L"1"},
};

static const DeckSettingSpec kDeckSettings[] = {
    {0, L"US_Deck_VRS",         L"DX12VRSMode",          L"DX12 Variable Rate Shading",
     L"Hardware Tier-2 VRS shading rate override (live). Off = honest native shading.", L"0", kOptsVrs, 3},
    {1, L"US_Deck_LightCull",   L"LocalLightCull",       L"Local Light Culling",
     L"Cull tiny non-hero local fill lights to recover GPU time (live).", L"0", kOptsLightCull, 3},
    {2, L"US_Deck_MoveCache",   L"SmartMoveCache",       L"Smart Move-Path Cache",
     L"Cache tactical movement pathing while cursor tile is unchanged (0ms when moving).", L"1", kOptsBoolOnOff, 2},
    {3, L"US_Deck_PortraitHz",  L"PortraitCapMs",        L"Portrait Capture Limit",
     L"Rate-limit 3D UI portrait/scene captures (live).", L"100", kOptsPortraitHz, 3},
    {4, L"US_Deck_MatSplit",    L"MaterialSplit",        L"Hero/World Material Split",
     L"Keep hero/weapon/hologram materials Medium while world props use Low.", L"1", kOptsBoolOnOff, 2},
    {5, L"US_Deck_ISM",         L"ISMBatching",          L"Spatial ISM Batching",
     L"Batch repeated static props to cut draw calls (applies on next map load).", L"1", kOptsBoolOnOff, 2},
    {6, L"US_Deck_ShadowPrune", L"SmallPropShadowPrune", L"Small-Prop Shadow Pruning",
     L"Drop shadows on tiny clutter (<220 cm); applies on next map load.", L"1", kOptsBoolOnOff, 2},
    {7, L"US_Deck_FSR3Async",   L"FSR3AsyncCompute",     L"FSR 3.1 FG Async Compute",
     L"Toggle r.FidelityFX.FI.AllowAsyncWorkloads for native FSR 3.1 Frame Gen (live).", L"0", kOptsFsr3Async, 2},
};
static constexpr int32_t kNumDeckSettings = sizeof(kDeckSettings) / sizeof(kDeckSettings[0]);

static int32_t ReadIniInt(const wchar_t* key, int32_t defVal) {
    if (!g_iniPath[0]) return defVal;
    return static_cast<int32_t>(GetPrivateProfileIntW(L"DeckNative", key, defVal, g_iniPath));
}
static void WriteIniInt(const wchar_t* key, int32_t val) {
    if (!g_iniPath[0]) return;
    wchar_t buf[32];
    swprintf_s(buf, L"%d", val);
    WritePrivateProfileStringW(L"DeckNative", key, buf, g_iniPath);
}

static void LoadDeckIni() {
    GpuProf::g_dx12VrsMode.store(ReadIniInt(L"DX12VRSMode", 0), std::memory_order_relaxed);
    g_optLocalLightCull.store(ReadIniInt(L"LocalLightCull", 0), std::memory_order_relaxed);
    g_optSmartMoveCache.store(ReadIniInt(L"SmartMoveCache", 1) != 0, std::memory_order_relaxed);
    g_sceneCapMinMs.store(ReadIniInt(L"PortraitCapMs", 100), std::memory_order_relaxed);
    g_optMatSplit.store(ReadIniInt(L"MaterialSplit", 1) != 0, std::memory_order_relaxed);
    if (!EnvFlagOn("SWZC_NO_ISM")) g_optNoIsm = (ReadIniInt(L"ISMBatching", 1) == 0);
    if (!EnvFlagOn("SWZC_NO_SHPRUNE")) g_optNoShPrune = (ReadIniInt(L"SmallPropShadowPrune", 1) == 0);
    g_optFsr3Async.store(ReadIniInt(L"FSR3AsyncCompute", 0) != 0 ? 1 : 0, std::memory_order_relaxed);
    LogLine("[INI] vrs=%d lightCull=%d moveCache=%d portraitMs=%d matSplit=%d ism=%d shPrune=%d fsr3Async=%d",
            GpuProf::g_dx12VrsMode.load(), g_optLocalLightCull.load(),
            g_optSmartMoveCache.load()?1:0, g_sceneCapMinMs.load(),
            g_optMatSplit.load()?1:0, g_optNoIsm?0:1, g_optNoShPrune?0:1,
            g_optFsr3Async.load());
}

static int32_t GetDeckSettingInt(int32_t id) {
    switch (id) {
        case 0: return GpuProf::g_dx12VrsMode.load(std::memory_order_relaxed);
        case 1: return g_optLocalLightCull.load(std::memory_order_relaxed);
        case 2: return g_optSmartMoveCache.load(std::memory_order_relaxed) ? 1 : 0;
        case 3: return g_sceneCapMinMs.load(std::memory_order_relaxed);
        case 4: return g_optMatSplit.load(std::memory_order_relaxed) ? 1 : 0;
        case 5: return g_optNoIsm ? 0 : 1;
        case 6: return g_optNoShPrune ? 0 : 1;
        case 7: return g_optFsr3Async.load(std::memory_order_relaxed) ? 1 : 0;
        default: return 0;
    }
}

static void ApplyLocalLightCullLive(int32_t mode) {
    if (!g_lastWorld || !g_objObjects || !g_objObjects->Objects || !g_sceneSetVis) return;
    std::string wn = ObjPathLower(g_lastWorld);
    bool isHub = (wn.find("hub_root") != std::string::npos);
    float cullRad = isHub ? 0.0f : ((mode == 1) ? 600.0f : ((mode == 2) ? 1200.0f : 0.0f));
    int32_t numObjs = 0;
    if (!SafeReadNumObjs(&numObjs) || numObjs <= 0 || numObjs > 2000000) return;
    const void* ptCls = nullptr;
    int32_t radOff = -1;
    std::unordered_map<const void*, bool> clsIsLight;
    int changed = 0;
    for (int32_t i = 0; i < numObjs; ++i) {
        void* obj = nullptr; int32_t flags = 0;
        if (!ReadUObjSlot(i, obj, flags)) continue;
        if (flags & (0x04000000 | 0x08000000 | 0x20000000)) continue;
        const void* cls = SafeReadPtr(obj, 0x10);
        if (!cls) continue;
        auto it = clsIsLight.find(cls);
        bool isL = false;
        if (it != clsIsLight.end()) isL = it->second;
        else {
            std::string cp = ObjPathLower(cls);
            if (cp == "/script/engine.pointlightcomponent") { ptCls = cls; isL = true; }
            else if (cp == "/script/engine.spotlightcomponent" || cp == "/script/engine.rectlightcomponent") isL = true;
            clsIsLight.emplace(cls, isL);
        }
        if (!isL) continue;
        if (radOff < 0 && ptCls) radOff = FindPropOffset(ptCls, "attenuationradius").offset;
        std::string lp = ObjPathLower(obj);
        if (lp.empty() || lp.find("default__") != std::string::npos) continue;
        if (lp.find("char") != std::string::npos || lp.find("hero") != std::string::npos ||
            lp.find("key") != std::string::npos || lp.find("rim") != std::string::npos ||
            lp.find("hawk") != std::string::npos || lp.find("holo") != std::string::npos ||
            lp.find("portrait") != std::string::npos || lp.find("custom") != std::string::npos) continue;
        uint8_t cs = 0; float rad = 1000.0f;
        if (!SafeReadLightSh(obj, radOff, &cs, &rad)) continue;
        bool hide = (cullRad > 0.0f && rad > 1.0f && rad < cullRad);
        if (SafeSceneSetVis(obj, hide ? 0 : 1)) changed++;
    }
    LogLine("[MENU] Live LocalLightCull=%d (rad<%.0f) updated=%d lights", mode, cullRad, changed);
}

static void SetDeckSettingInt(int32_t id, int32_t val) {
    if (id < 0 || id >= kNumDeckSettings) return;
    WriteIniInt(kDeckSettings[id].iniKey, val);
    switch (id) {
        case 0: GpuProf::g_dx12VrsMode.store(val, std::memory_order_relaxed); break;
        case 1:
            g_optLocalLightCull.store(val, std::memory_order_relaxed);
            ApplyLocalLightCullLive(val);
            break;
        case 2: g_optSmartMoveCache.store(val != 0, std::memory_order_relaxed); break;
        case 3: g_sceneCapMinMs.store(val, std::memory_order_relaxed); break;
        case 4:
            g_optMatSplit.store(val != 0, std::memory_order_relaxed);
            AcquireSRWLockExclusive(&g_matLock);
            g_matCache.clear();
            ReleaseSRWLockExclusive(&g_matLock);
            break;
        case 5: g_optNoIsm = (val == 0); break;
        case 6: g_optNoShPrune = (val == 0); break;
        case 7:
            g_optFsr3Async.store(val != 0 ? 1 : 0, std::memory_order_relaxed);
            if (g_lastWorld) {
                ExecCvar(g_lastWorld, val ? L"r.FidelityFX.FI.AllowAsyncWorkloads 1" : L"r.FidelityFX.FI.AllowAsyncWorkloads 0");
            }
            break;
    }
    LogLine("[MENU] Set %ls = %d", kDeckSettings[id].iniKey, val);
}

struct WeakVmRef { void* vm = nullptr; int32_t idx = -1; int32_t serial = 0; };
static SRWLOCK g_deckMenuLock = SRWLOCK_INIT;
static std::unordered_map<const void*, int32_t> g_deckFrags;
static std::unordered_map<const void*, WeakVmRef> g_fragToVm;
static bool g_deckMenuInjected = false;
static int64_t g_lastMenuTryQpc = 0;

static void* SafeUeMalloc(size_t sz, uint32_t align) {
    __try { return g_ueMalloc(sz, align); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void* SafeFindUiFrag(const void* def) {
    if (!def || !g_findUiFrag) return nullptr;
    __try { return g_findUiFrag(def, 0); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void* SafeFindOptFrag(const void* def) {
    if (!def || !g_findOptFrag) return nullptr;
    __try { return g_findOptFrag(def, 0); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void* SafeGetNestedFrag(const void* def) {
    if (!def || !g_getNestedFrag) return nullptr;
    __try { return g_getNestedFrag(def); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void* SafeUeRealloc(void* orig, size_t sz, uint32_t align) {
    __try { return g_ueRealloc(orig, sz, align); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static bool SafeSetFStringUe(FString* dst, const wchar_t* src) {
    if (!dst || !g_ueMalloc || !g_ueFree) return false;
    __try {
        if (dst->Data) { g_ueFree(dst->Data); dst->Data = nullptr; dst->Num = 0; dst->Max = 0; }
        if (!src) return true;
        size_t len = wcslen(src);
        int32_t num = static_cast<int32_t>(len + 1);
        wchar_t* mem = static_cast<wchar_t*>(g_ueMalloc(static_cast<size_t>(num) * sizeof(wchar_t), 8));
        if (!mem) return false;
        memcpy(mem, src, static_cast<size_t>(num) * sizeof(wchar_t));
        dst->Data = mem;
        dst->Num = num;
        dst->Max = num;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeInitFTextUe(void* dstFText, const wchar_t* src) {
    if (!dstFText || !g_ftextFromStr) return false;
    __try {
        g_ftextFromStr(dstFText, src ? src : L"");
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeAssignFTextUe(void* dstFText, const wchar_t* src) {
    if (!dstFText || !g_ftextFromStr || !g_ftextAssign) return false;
    __try {
        uint8_t tmp[16] = {};
        g_ftextFromStr(tmp, src ? src : L"");
        g_ftextAssign(dstFText, tmp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static int32_t SafeGetObjIndex(const void* obj) {
    __try { return *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(obj) + 0x0C); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static FUObjectItem* SafeGetObjItem(int32_t idx) {
    if (idx < 0 || !g_objObjects || !g_objObjects->Objects) return nullptr;
    __try {
        if (idx >= g_objObjects->MaxElements) return nullptr;
        int32_t ci = idx >> 16, wi = idx & 0xFFFF;
        if (ci < 0 || ci >= g_objObjects->NumChunks) return nullptr;
        FUObjectItem* chunk = g_objObjects->Objects[ci];
        return chunk ? &chunk[wi] : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static bool SafeRootUObject(void* obj) {
    if (!obj || !g_fuobjSetFlags) return false;
    int32_t idx = SafeGetObjIndex(obj);
    FUObjectItem* item = SafeGetObjItem(idx);
    if (!item) return false;
    __try {
        if (item->Object != obj) return false;
        g_fuobjSetFlags(item, 0x40000000); // EInternalObjectFlags::RootSet (registers in RootObjects!)
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void* SafeDupObj(const void* src, void* outer, const wchar_t* name) {
    if (!src || !outer || !g_staticDupObj || !g_fnameCtor) return nullptr;
    __try {
        uint64_t fn = 0;
        g_fnameCtor(&fn, name, 1); // FNAME_Add
        return g_staticDupObj(src, outer, fn, 0, nullptr, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static bool SafeAppendSoftObjPtr(void* nestedFrag, void* targetDef) {
    if (!nestedFrag || !targetDef || !g_ueRealloc || !g_allocSerial || !g_fnameCtor) return false;
    __try {
        auto p = static_cast<uint8_t*>(nestedFrag);
        void* oldData = *reinterpret_cast<void**>(p + 0x28);
        int32_t oldNum = *reinterpret_cast<int32_t*>(p + 0x30);
        if (oldNum < 0 || oldNum > 512) return false;
        int32_t newNum = oldNum + 1;
        uint8_t* newData = static_cast<uint8_t*>(g_ueRealloc(oldData, static_cast<size_t>(newNum) * 40, 8));
        if (!newData) return false;
        uint8_t* elem = newData + static_cast<size_t>(oldNum) * 40;
        memset(elem, 0, 40);
        int32_t idx = *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(targetDef) + 0x0C);
        int32_t serial = g_allocSerial(nullptr, idx);
        uint64_t pkgName = 0;
        g_fnameCtor(&pkgName, L"/Engine/Transient", 1);
        *reinterpret_cast<int32_t*>(elem + 0x00) = idx;
        *reinterpret_cast<int32_t*>(elem + 0x04) = serial;
        *reinterpret_cast<uint64_t*>(elem + 0x08) = pkgName;
        *reinterpret_cast<void**>(p + 0x28) = newData;
        *reinterpret_cast<int32_t*>(p + 0x30) = newNum;
        *reinterpret_cast<int32_t*>(p + 0x34) = newNum;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeSetFragments2(void* def, void* f0, void* f1) {
    if (!def || !f0 || !f1 || !g_ueMalloc) return false;
    __try {
        void** arr = static_cast<void**>(g_ueMalloc(2 * sizeof(void*), 8));
        if (!arr) return false;
        arr[0] = f0;
        arr[1] = f1;
        auto p = static_cast<uint8_t*>(def);
        *reinterpret_cast<void***>(p + 0x40) = arr;
        *reinterpret_cast<int32_t*>(p + 0x48) = 2;
        *reinterpret_cast<int32_t*>(p + 0x4C) = 2;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeClearNestedArray(void* nestedFrag) {
    if (!nestedFrag) return false;
    __try {
        auto p = static_cast<uint8_t*>(nestedFrag);
        *reinterpret_cast<void**>(p + 0x28) = nullptr;
        *reinterpret_cast<int32_t*>(p + 0x30) = 0;
        *reinterpret_cast<int32_t*>(p + 0x34) = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeSetOptionsArray(void* optFrag, const DeckSettingSpec& spec) {
    if (!optFrag || !g_ueMalloc) return false;
    __try {
        size_t bytes = static_cast<size_t>(spec.numChoices) * 48;
        uint8_t* buf = static_cast<uint8_t*>(g_ueMalloc(bytes, 8));
        if (!buf) return false;
        memset(buf, 0, bytes);
        for (int32_t i = 0; i < spec.numChoices; ++i) {
            uint8_t* e = buf + static_cast<size_t>(i) * 48;
            SafeInitFTextUe(e + 0x00, spec.choices[i].display);
            SafeInitFTextUe(e + 0x10, spec.choices[i].desc);
            SafeSetFStringUe(reinterpret_cast<FString*>(e + 0x20), spec.choices[i].value);
        }
        auto p = static_cast<uint8_t*>(optFrag);
        *reinterpret_cast<void**>(p + 0x68) = buf;
        *reinterpret_cast<int32_t*>(p + 0x70) = spec.numChoices;
        *reinterpret_cast<int32_t*>(p + 0x74) = spec.numChoices;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static int32_t LookupDeckFragId(const void* frag) {
    if (!frag) return -1;
    AcquireSRWLockShared(&g_deckMenuLock);
    auto it = g_deckFrags.find(frag);
    int32_t id = (it != g_deckFrags.end()) ? it->second : -1;
    ReleaseSRWLockShared(&g_deckMenuLock);
    return id;
}
static bool SafeNotifyVmChanged(WeakVmRef ref) {
    if (!ref.vm || ref.serial == 0 || !g_vmValueChanged) return false;
    FUObjectItem* item = SafeGetObjItem(ref.idx);
    if (!item) return false;
    __try {
        if (item->Object == ref.vm && item->SerialNumber == ref.serial &&
            !(item->Flags & (0x04000000 | 0x08000000 | 0x20000000))) {
            g_vmValueChanged(ref.vm, nullptr, nullptr, nullptr);
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
static bool SafeVmReadSerial(void* vm, int32_t& idx, int32_t& serial) {
    idx = SafeGetObjIndex(vm);
    FUObjectItem* item = SafeGetObjItem(idx);
    if (!item) return false;
    __try {
        if (item->Object == vm) { serial = item->SerialNumber; return serial != 0; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}

static uint8_t __fastcall Hook_FragGetVis(const void* self) {
    if (LookupDeckFragId(self) >= 0) return 0; // ESettingVisiblityType::Visible
    return g_origFragGetVis(self);
}
static uint8_t __fastcall Hook_FragApply(const void* self) {
    if (LookupDeckFragId(self) >= 0) return 1;
    return g_origFragApply(self);
}
static uint8_t __fastcall Hook_FragGetCur(const void* self, FString* outVal) {
    int32_t id = LookupDeckFragId(self);
    if (id >= 0) {
        wchar_t buf[32];
        swprintf_s(buf, L"%d", GetDeckSettingInt(id));
        return SafeSetFStringUe(outVal, buf) ? 1 : 0;
    }
    return g_origFragGetCur(self, outVal);
}
static uint8_t __fastcall Hook_FragGetDef(const void* self, FString* outVal) {
    int32_t id = LookupDeckFragId(self);
    if (id >= 0) {
        return SafeSetFStringUe(outVal, kDeckSettings[id].defaultVal) ? 1 : 0;
    }
    return g_origFragGetDef(self, outVal);
}
static uint8_t __fastcall Hook_FragSetVal(const void* self, const FString* newVal) {
    int32_t id = LookupDeckFragId(self);
    if (id >= 0) {
        std::string s;
        if (newVal && SafeReadFStringToStd(*newVal, s, false)) {
            int32_t v = atoi(s.c_str());
            SetDeckSettingInt(id, v);
        }
        WeakVmRef ref;
        AcquireSRWLockShared(&g_deckMenuLock);
        auto it = g_fragToVm.find(self);
        if (it != g_fragToVm.end()) ref = it->second;
        ReleaseSRWLockShared(&g_deckMenuLock);
        SafeNotifyVmChanged(ref);
        return 1;
    }
    return g_origFragSetVal(self, newVal);
}
static void __fastcall Hook_OptionsVMRefresh(void* vm) {
    g_origOptionsVMRefresh(vm);
    if (!vm || !g_vmGetOptFrag) return;
    void* frag = nullptr;
    __try { frag = g_vmGetOptFrag(vm); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!frag || LookupDeckFragId(frag) < 0) return;
    int32_t idx = -1, serial = 0;
    if (SafeVmReadSerial(vm, idx, serial)) {
        AcquireSRWLockExclusive(&g_deckMenuLock);
        g_fragToVm[frag] = {vm, idx, serial};
        ReleaseSRWLockExclusive(&g_deckMenuLock);
    }
}

static void TryInjectDeckMenuSettings() {
    if (g_deckMenuInjected || !g_objObjects || !g_objObjects->Objects || !g_staticDupObj || !g_findUiFrag || !g_findOptFrag || !g_getNestedFrag) return;
    int32_t numObjs = 0;
    if (!SafeReadNumObjs(&numObjs) || numObjs <= 0 || numObjs > 2000000) return;

    void* usGraphics = nullptr;
    void* usQuality = nullptr;
    void* usBoolTmpl = nullptr;
    void* usBoolFallback = nullptr;
    std::unordered_map<const void*, bool> clsIsDef;

    for (int32_t i = 0; i < numObjs; ++i) {
        void* obj = nullptr; int32_t flags = 0;
        if (!ReadUObjSlot(i, obj, flags)) continue;
        if (flags & (0x04000000 | 0x08000000 | 0x20000000)) continue;
        const void* cls = SafeReadPtr(obj, 0x10);
        if (!cls) continue;
        bool isDef = false;
        auto it = clsIsDef.find(cls);
        if (it != clsIsDef.end()) isDef = it->second;
        else {
            std::string cp = ObjPathLower(cls);
            isDef = (cp.find("bitreactorusersettingdefinition") != std::string::npos);
            clsIsDef.emplace(cls, isDef);
        }
        if (!isDef) continue;
        std::string p = ObjPathLower(obj);
        if (p.find("default__") != std::string::npos) continue;
        if (p.size() >= 12 && p.compare(p.size() - 12, 12, ".us_graphics") == 0) usGraphics = obj;
        else if (p.size() >= 20 && p.compare(p.size() - 20, 20, ".us_graphics_quality") == 0) usQuality = obj;
        else if (p.find(".us_graphics_quality_objecthiding") != std::string::npos) usBoolTmpl = obj;
        else if (!usBoolFallback) {
            void* of = SafeFindOptFrag(obj);
            if (of && ObjPathLower(SafeReadPtr(of, 0x10)).find("optionsfragmentbool") != std::string::npos) {
                usBoolFallback = obj;
            }
        }
    }
    if (!usBoolTmpl) usBoolTmpl = usBoolFallback;
    if (!usGraphics || !usQuality || !usBoolTmpl) return;

    void* gfxNested = SafeGetNestedFrag(usGraphics);
    void* qOuter = const_cast<void*>(SafeReadPtr(usQuality, 0x20));
    void* tOuter = const_cast<void*>(SafeReadPtr(usBoolTmpl, 0x20));
    void* origQUi = SafeFindUiFrag(usQuality);
    void* origQNested = SafeGetNestedFrag(usQuality);
    void* origTUi = SafeFindUiFrag(usBoolTmpl);
    void* origTOpt = SafeFindOptFrag(usBoolTmpl);
    if (!gfxNested || !qOuter || !tOuter || !origQUi || !origQNested || !origTUi || !origTOpt) return;

    void* deckHeader = SafeDupObj(usQuality, qOuter, L"US_Graphics_SteamDeck");
    if (!deckHeader) { LogLine("[MENU] ERR dup deckHeader failed"); g_deckMenuInjected = true; return; }
    SafeRootUObject(deckHeader);

    void* hdrUi = SafeFindUiFrag(deckHeader);
    void* hdrNested = SafeGetNestedFrag(deckHeader);
    if (!hdrUi || hdrUi == origQUi) hdrUi = SafeDupObj(origQUi, deckHeader, L"DeckHdrUI");
    if (!hdrNested || hdrNested == origQNested) hdrNested = SafeDupObj(origQNested, deckHeader, L"DeckHdrNested");
    if (!hdrUi || !hdrNested) { LogLine("[MENU] ERR header fragments invalid"); g_deckMenuInjected = true; return; }
    SafeRootUObject(hdrUi);
    SafeRootUObject(hdrNested);
    SafeSetFragments2(deckHeader, hdrUi, hdrNested);
    SafeClearNestedArray(hdrNested);
    auto hdrUiBytes = static_cast<uint8_t*>(hdrUi);
    SafeAssignFTextUe(hdrUiBytes + 0x28, L"Steam Deck Optimization");
    SafeAssignFTextUe(hdrUiBytes + 0x48, L"Engine-level optimizations for Steam Deck OLED. Saved to SWZC_DeckNative.ini.");
    SafeAssignFTextUe(hdrUiBytes + 0x58, L"Engine-level optimizations for Steam Deck OLED. Saved to SWZC_DeckNative.ini.");

    int injected = 0;
    for (int32_t i = 0; i < kNumDeckSettings; ++i) {
        const auto& spec = kDeckSettings[i];
        void* rowDef = SafeDupObj(usBoolTmpl, tOuter, spec.assetName);
        if (!rowDef) continue;
        SafeRootUObject(rowDef);
        void* rowUi = SafeFindUiFrag(rowDef);
        void* rowOpt = SafeFindOptFrag(rowDef);
        if (!rowUi || rowUi == origTUi) rowUi = SafeDupObj(origTUi, rowDef, L"DeckRowUI");
        if (!rowOpt || rowOpt == origTOpt) rowOpt = SafeDupObj(origTOpt, rowDef, L"DeckRowOpt");
        if (!rowUi || !rowOpt) continue;
        SafeRootUObject(rowUi);
        SafeRootUObject(rowOpt);
        SafeSetFragments2(rowDef, rowUi, rowOpt);
        auto rb = static_cast<uint8_t*>(rowUi);
        SafeAssignFTextUe(rb + 0x28, spec.title);
        SafeAssignFTextUe(rb + 0x48, spec.desc);
        SafeAssignFTextUe(rb + 0x58, spec.desc);
        if (!SafeSetOptionsArray(rowOpt, spec)) continue;
        AcquireSRWLockExclusive(&g_deckMenuLock);
        g_deckFrags[rowOpt] = spec.id;
        ReleaseSRWLockExclusive(&g_deckMenuLock);
        if (SafeAppendSoftObjPtr(hdrNested, rowDef)) injected++;
    }
    if (injected > 0 && SafeAppendSoftObjPtr(gfxNested, deckHeader)) {
        g_deckMenuInjected = true;
        LogLine("[MENU] Injected Steam Deck Optimization section + %d native rows into US_Graphics!", injected);
    } else {
        LogLine("[MENU] ERR inject failed (injected=%d)", injected);
        g_deckMenuInjected = true;
    }
}

// Native FSR 3.1 Frame Generation Hooks & Diagnostics
static HRESULT __fastcall Hook_FFXCreateSwapChainForHwnd(void* self, void* pDevice, HWND hWnd, const void* pDesc, const void* pFsDesc, void* pOutput, void** ppSwapChain) {
    HRESULT hr = g_origCreateSwapChainForHwnd(self, pDevice, hWnd, pDesc, pFsDesc, pOutput, ppSwapChain);
    uint64_t n = g_ffxSwapChainCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    g_ffxSwapChainLastHr.store(static_cast<int64_t>(hr), std::memory_order_relaxed);
    bool fgDll = (GetModuleHandleW(L"amd_fidelityfx_framegeneration_dx12.dll") != nullptr);
    LogLine("[FG] FFX CreateSwapChainForHwnd #%llu hr=0x%08lX fgDll=%d outSC=%p",
            (unsigned long long)n, (unsigned long)hr, fgDll ? 1 : 0, ppSwapChain ? *ppSwapChain : nullptr);
    return hr;
}
static void* __fastcall Hook_FFXCreateCustomPresent(void* self, void* backend, uint32_t flags, uint64_t renderSz, uint64_t displaySz, void* p5, void* p6, int32_t fmt, int32_t api) {
    void* ret = g_origCreateCustomPresent(self, backend, flags, renderSz, displaySz, p5, p6, fmt, api);
    g_ffxCustomPresentPtr.store(reinterpret_cast<uint64_t>(ret), std::memory_order_relaxed);
    LogLine("[FG] FFX CreateCustomPresent ret=%p flags=0x%X r=%ux%u d=%ux%u fmt=%d api=%d",
            ret, flags, (uint32_t)(renderSz & 0xFFFFFFFF), (uint32_t)(renderSz >> 32),
            (uint32_t)(displaySz & 0xFFFFFFFF), (uint32_t)(displaySz >> 32), fmt, api);
    return ret;
}
static void __fastcall Hook_SetFrameGeneration(void* self, const uint8_t* pMode) {
    uint8_t mode = 0, canApply = 0, appActive = 0;
    uint8_t localMode = 0;
    const uint8_t* passMode = pMode;
    if (self && pMode) {
        __try {
            mode = *pMode;
            canApply = *(static_cast<const uint8_t*>(self) + 0x392);
            appActive = *(static_cast<const uint8_t*>(self) + 0x393);
            if (g_fgLockOn.load(std::memory_order_relaxed) && appActive != 0) {
                localMode = 1;
                passMode = &localMode;
                mode = 1;
                *(static_cast<uint8_t*>(self) + 0x392) = 1;
                canApply = 1;
            } else if (g_fgForceCanApply.load(std::memory_order_relaxed) && mode != 0 && appActive != 0) {
                *(static_cast<uint8_t*>(self) + 0x392) = 1;
                canApply = 1;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    g_fgLastMode.store(mode, std::memory_order_relaxed);
    g_fgLastCanApply.store(canApply, std::memory_order_relaxed);
    g_fgLastAppActive.store(appActive, std::memory_order_relaxed);
    LogLine("[FG] SetFrameGeneration(mode=%u) canApply=%u appActive=%u force=%d lock=%d",
            mode, canApply, appActive, g_fgForceCanApply.load(std::memory_order_relaxed)?1:0, g_fgLockOn.load(std::memory_order_relaxed)?1:0);
    g_origSetFrameGen(self, passMode);
}
static void __fastcall Hook_FFXInterpFrame(void* self, void* gb) {
    g_ffxInterpFrameCalls.fetch_add(1, std::memory_order_relaxed);
    g_origInterpFrame(self, gb);
}
static uint8_t __fastcall Hook_FFXInterpView(void* self, void* gb, void* cp, const void* sv, const void* vd, void* t1, void* t2, void* t3, uint32_t vi) {
    g_ffxInterpViewCalls.fetch_add(1, std::memory_order_relaxed);
    uint8_t ok = g_origInterpView(self, gb, cp, sv, vd, t1, t2, t3, vi);
    if (ok) g_ffxInterpViewOk.fetch_add(1, std::memory_order_relaxed);
    return ok;
}
static std::string BuildFgStatus() {
    bool fgDll = (GetModuleHandleW(L"amd_fidelityfx_framegeneration_dx12.dll") != nullptr);
    int32_t fiEnabled = -1, ovSCVar = -1, ovSCData = -1, fsrAllowed = -1, fsrFgAllowed = -1, fsrFgGate = -1;
    __try {
        using FnGetInt = int32_t(__fastcall*)(void*);
        void* cv1 = *reinterpret_cast<void**>(g_exeBase + 0x0F5266B0);
        if (cv1) { void** vt = *reinterpret_cast<void***>(cv1); fiEnabled = reinterpret_cast<FnGetInt>(vt[0xC0/8])(cv1); }
        void* cv2 = *reinterpret_cast<void**>(g_exeBase + 0x0F526740);
        if (cv2) { void** vt = *reinterpret_cast<void***>(cv2); ovSCVar = reinterpret_cast<FnGetInt>(vt[0xC0/8])(cv2); }
        int32_t* pOv = *reinterpret_cast<int32_t**>(g_exeBase + 0x0F526748);
        if (pOv) ovSCData = *pOv;
        uint8_t* p1 = *reinterpret_cast<uint8_t**>(g_exeBase + 0x0F527048);
        if (p1) fsrAllowed = *p1;
        uint8_t* p2 = *reinterpret_cast<uint8_t**>(g_exeBase + 0x0F527030);
        if (p2) fsrFgAllowed = *p2;
        uint8_t* p3 = *reinterpret_cast<uint8_t**>(g_exeBase + 0x0F527018);
        if (p3) fsrFgGate = *p3;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    char b[460];
    snprintf(b, sizeof(b),
             "FG dllLoaded=%d swapChainCalls=%llu swapChainHr=0x%08lX customPresent=0x%llX interpF=%llu interpV=%llu interpOk=%llu lastMode=%u canApply=%u appActive=%u force=%d fiEnabled=%d ovSC=%d/%d fsrA=%d fsrFgA=%d fsrFgGate=%d\n",
             fgDll?1:0,
             (unsigned long long)g_ffxSwapChainCalls.load(std::memory_order_relaxed),
             (unsigned long)g_ffxSwapChainLastHr.load(std::memory_order_relaxed),
             (unsigned long long)g_ffxCustomPresentPtr.load(std::memory_order_relaxed),
             (unsigned long long)g_ffxInterpFrameCalls.load(std::memory_order_relaxed),
             (unsigned long long)g_ffxInterpViewCalls.load(std::memory_order_relaxed),
             (unsigned long long)g_ffxInterpViewOk.load(std::memory_order_relaxed),
             g_fgLastMode.load(), g_fgLastCanApply.load(), g_fgLastAppActive.load(),
             g_fgForceCanApply.load()?1:0, fiEnabled, ovSCVar, ovSCData, fsrAllowed, fsrFgAllowed, fsrFgGate);
    return b;
}

static void SafeCallSetFfxFg(uint8_t on) {
    __try {
        using FnSetFfxFg = void(__fastcall*)(uint8_t);
        auto fn = reinterpret_cast<FnSetFfxFg>(g_exeBase + 0x08C8BFD0);
        // Bounce so 0x08C8BFD0 never early-returns when fiEnabled == on but ovSC != on
        fn(on ? 0 : 1);
        fn(on ? 1 : 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void PollBenchCommandPipe(void* world, int64_t now) {
    if (!g_benchCmdPath[0] || !g_benchRespPath[0]) return;
    if ((now - g_lastBenchPollQpc) < (g_qpcFreq * 150) / 1000) return;
    g_lastBenchPollQpc = now;

    if (GetFileAttributesW(g_benchCmdPath) == INVALID_FILE_ATTRIBUTES) return;

    HANDLE h = CreateFileW(g_benchCmdPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[8192];
    DWORD bytesRead = 0;
    BOOL okRead = ReadFile(h, buf, sizeof(buf) - 1, &bytesRead, nullptr);
    CloseHandle(h);
    DeleteFileW(g_benchCmdPath);
    if (!okRead || bytesRead == 0) return;
    buf[bytesRead] = '\0';

    std::string resp;
    std::string wname = ObjPathLower(world);
    const char* p = buf;
    while (*p) {
        const char* nl = strpbrk(p, "\r\n");
        std::string line = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        p = nl ? (nl + 1) : (p + strlen(p));
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.erase(line.begin());
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        if (line == "@PING") {
            resp += "PONG WORLD=" + wname + "\n";
        } else if (line == "@SET_NO_ISM 1") {
            g_optNoIsm = true;
            resp += "OK NO_ISM=1\n";
        } else if (line == "@SET_NO_ISM 0") {
            g_optNoIsm = false;
            resp += "OK NO_ISM=0\n";
        } else if (line == "@SET_NO_TICKGOV 1") {
            g_optNoTickGov = true;
            resp += "OK NO_TICKGOV=1\n";
        } else if (line == "@SET_NO_TICKGOV 0") {
            g_optNoTickGov = false;
            resp += "OK NO_TICKGOV=0\n";
        } else if (line == "@SET_NO_COORD 1") {
            g_optNoCoord = true;
            AcquireSRWLockExclusive(&g_clsPolicyLock);
            g_clsPolicyMs.clear();
            ReleaseSRWLockExclusive(&g_clsPolicyLock);
            resp += "OK NO_COORD=1\n";
        } else if (line == "@GPU_PROF") {
            resp += GpuProf::RunCaptureSync(2);
        } else if (line == "@GPU_PASSES") {
            resp += GpuProf::RunPassCaptureSync(2);
        } else if (line == "@CPU_PROF") {
            AcquireSRWLockExclusive(&g_cpuProfLock);
            g_cpuComp.clear(); g_cpuAct.clear(); g_cpuBp.clear(); g_cpuSlate.clear();
            ReleaseSRWLockExclusive(&g_cpuProfLock);
            for (int g = 0; g < 8; ++g) { g_cpuTickGroupQpc[g].store(0); g_cpuTickGroupCalls[g].store(0); }
            g_cpuSendEofQpc.store(0); g_cpuSendEofCalls.store(0);
            g_cpuSlateTickQpc.store(0); g_cpuSlateTickCalls.store(0);
            g_cpuProfFrames.store(0, std::memory_order_relaxed);
            g_cpuWorldTickQpc.store(0, std::memory_order_relaxed);
            g_cpuProfStartQpc = QpcNow();
            g_cpuProfArmed.store(true, std::memory_order_release);
            resp += "CPU_PROF_ARMED\n";
        } else if (line.rfind("@SET_DX12_VRS ", 0) == 0) {
            int m = atoi(line.c_str() + 14);
            GpuProf::g_dx12VrsMode.store(m, std::memory_order_relaxed);
            char b[128];
            snprintf(b, sizeof(b), "OK DX12_VRS=%d fn=%d v2x2=%llu v1x1=%llu\n",
                     m, GpuProf::g_fnRSSetShadingRate ? 1 : 0,
                     (unsigned long long)GpuProf::g_vrs2x2Calls.load(),
                     (unsigned long long)GpuProf::g_vrs1x1Calls.load());
            resp += b;
        } else if (line.rfind("@SET_IDLE_ANIM ", 0) == 0) {
            int m = atoi(line.c_str() + 15);
            g_idleAnimMs.store(m, std::memory_order_relaxed);
            char b[96];
            snprintf(b, sizeof(b), "OK IDLE_ANIM=%d statOwners=%zu\n", m, g_stationaryOwners.size());
            resp += b;
        } else if (line.rfind("@SET_SCENECAP_MS ", 0) == 0) {
            int m = atoi(line.c_str() + 17);
            g_sceneCapMinMs.store(m, std::memory_order_relaxed);
            char b[128];
            snprintf(b, sizeof(b), "OK SCENECAP_MS=%d pass=%llu skip=%llu\n",
                     m, (unsigned long long)g_scPass.load(), (unsigned long long)g_scSkip.load());
            resp += b;
        } else if (line == "@FG_STATUS") {
            resp += BuildFgStatus();
        } else if (line.rfind("@FG_FORCE_CAN_APPLY ", 0) == 0) {
            bool on = (atoi(line.c_str() + 20) != 0);
            g_fgForceCanApply.store(on, std::memory_order_relaxed);
            resp += on ? "OK FG_FORCE_CAN_APPLY=1\n" : "OK FG_FORCE_CAN_APPLY=0\n";
        } else if (line.rfind("@SET_FG ", 0) == 0) {
            int on = atoi(line.c_str() + 8);
            g_fgLockOn.store(on != 0, std::memory_order_relaxed);
            SafeCallSetFfxFg(on ? 1 : 0);
            resp += BuildFgStatus();
        } else if (line == "@MENU_STATUS") {
            char b[128];
            snprintf(b, sizeof(b), "MENU injected=%d frags=%zu vms=%zu\n",
                     g_deckMenuInjected?1:0, g_deckFrags.size(), g_fragToVm.size());
            resp += b;
        } else if (line == "@SET_NO_COORD 0") {
            g_optNoCoord = false;
            AcquireSRWLockExclusive(&g_clsPolicyLock);
            g_clsPolicyMs.clear();
            ReleaseSRWLockExclusive(&g_clsPolicyLock);
            resp += "OK NO_COORD=0\n";
        } else {
            int wlen = MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, nullptr, 0);
            if (wlen > 1) {
                std::wstring wline(static_cast<size_t>(wlen), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, line.c_str(), -1, &wline[0], wlen);
                ExecCvar(world, wline.c_str());
                LogLine("[BENCH] Exec: %s", line.c_str());
            }
            resp += "CMD " + line + "\n";
        }
    }

    wname = ObjPathLower(world);
    resp += "WORLD=" + wname + "\n@DONE\n";

    std::wstring tmpPath = std::wstring(g_benchRespPath) + L".tmp";
    HANDLE hw = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hw != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hw, resp.data(), static_cast<DWORD>(resp.size()), &written, nullptr);
        CloseHandle(hw);
        MoveFileExW(tmpPath.c_str(), g_benchRespPath, MOVEFILE_REPLACE_EXISTING);
    }
}

static void __fastcall Hook_WorldTick(void* world, int32_t tickType, float dt) {
    bool cprof = g_cpuProfArmed.load(std::memory_order_relaxed);
    int64_t wt0 = cprof ? QpcNow() : 0;
    g_origWorldTick(world, tickType, dt);
    if (!world || !g_pGWorld || world != *g_pGWorld) return;
    if (cprof) {
        g_cpuWorldTickQpc.fetch_add(QpcNow() - wt0, std::memory_order_relaxed);
        uint32_t f = g_cpuProfFrames.fetch_add(1, std::memory_order_relaxed) + 1;
        if (f >= 120) {
            g_cpuProfArmed.store(false, std::memory_order_release);
            DumpCpuProfile();
        }
    }

    int64_t now = QpcNow();
    if (g_prevWorldFrameQpc != 0) {
        double fms = (double)(now - g_prevWorldFrameQpc) * 1000.0 / (double)g_qpcFreq;
        if (fms > 0.2 && fms < 500.0 && g_frameTimesMs.size() < 16384) {
            g_frameTimesMs.push_back(static_cast<float>(fms));
        }
    }
    g_prevWorldFrameQpc = now;

    if (world != g_lastWorld) {
        g_lastWorld = world;
        g_worldLoadQpc = now;
        g_didPass1 = false;
        g_didPass2 = false;
        g_batchedOrigins.clear();
        g_frameTimesMs.clear();
        AcquireSRWLockExclusive(&g_instLock);
        g_instState.clear();
        g_nativeIntApplied.clear();
        ReleaseSRWLockExclusive(&g_instLock);
        AcquireSRWLockExclusive(&g_bpInstLock);
        g_bpInstLastQpc.clear();
        ReleaseSRWLockExclusive(&g_bpInstLock);
        AcquireSRWLockExclusive(&g_statOwnerLock);
        g_stationaryOwners.clear();
        ReleaseSRWLockExclusive(&g_statOwnerLock);
        AcquireSRWLockExclusive(&g_scLock);
        g_scLastQpc.clear();
        ReleaseSRWLockExclusive(&g_scLock);
        std::string wn = ObjPathLower(world);
        LogLine("[WORLD] Entered %s", wn.c_str());
        if (wn.find("mainmenu") != std::string::npos ||
            wn.find("psoloader") != std::string::npos ||
            wn.find("entry") != std::string::npos) {
            g_didPass1 = true;
            g_didPass2 = true;
        }
    }

    PollBenchCommandPipe(world, now);
    GpuProf::OnWorldFrameTick();

    if (!g_deckMenuInjected && (now - g_lastMenuTryQpc) >= g_qpcFreq) {
        g_lastMenuTryQpc = now;
        TryInjectDeckMenuSettings();
    }

    double sinceMs = (double)(now - g_worldLoadQpc) * 1000.0 / (double)g_qpcFreq;
    if (!g_didPass1 && sinceMs >= 2000.0) {
        g_didPass1 = true;
        RunNativeMapOptimizePass(world, ObjPathLower(world), 1);
    } else if (!g_didPass2 && sinceMs >= 6500.0) {
        g_didPass2 = true;
        RunNativeMapOptimizePass(world, ObjPathLower(world), 2);
    }

    int64_t prevLog = g_lastStatsQpc.load(std::memory_order_relaxed);
    if ((now - prevLog) >= g_qpcFreq * 15) {
        g_lastStatsQpc.store(now, std::memory_order_relaxed);
        double avgMs = 0.0, fps = 0.0, p99Ms = 0.0;
        if (!g_frameTimesMs.empty()) {
            double sum = 0.0;
            for (float v : g_frameTimesMs) sum += v;
            avgMs = sum / (double)g_frameTimesMs.size();
            fps = (avgMs > 0.001) ? (1000.0 / avgMs) : 0.0;
            std::sort(g_frameTimesMs.begin(), g_frameTimesMs.end());
            size_t idx = (size_t)((double)(g_frameTimesMs.size() - 1) * 0.99);
            p99Ms = g_frameTimesMs[idx];
            g_frameTimesMs.clear();
        }
        LogLine("[STATS] fps=%.1f avgMs=%.2f p99Ms=%.2f matCalls=%llu heroMed=%llu worldLow=%llu ticksPassed=%llu ticksSkipped=%llu natCd=%llu bpSkip=%llu",
                fps, avgMs, p99Ms,
                (unsigned long long)g_matCalls.load(std::memory_order_relaxed),
                (unsigned long long)g_heroMed.load(std::memory_order_relaxed),
                (unsigned long long)g_worldLow.load(std::memory_order_relaxed),
                (unsigned long long)g_ticksPassed.load(std::memory_order_relaxed),
                (unsigned long long)g_ticksSkipped.load(std::memory_order_relaxed),
                (unsigned long long)g_nativeCooldowns.load(std::memory_order_relaxed),
                (unsigned long long)g_bpSkipped.load(std::memory_order_relaxed));
    }
}

// ---------------------------------------------------------------------------
// Bootstrap
// ---------------------------------------------------------------------------
// v3.3 Slate SImGuiWidget Paint Skip (debug ImGui ticking in Shipping)
using FnSlatePaint = int32_t(__fastcall*)(void* self, void* a2, void* a3, void* a4, void* a5, int32_t layerId, void* a7, uint8_t a8);
static FnSlatePaint g_origSlatePaint = nullptr;
static std::atomic<uint64_t> g_imguiSkipped{0};

static int32_t __fastcall Hook_SlatePaint(void* self, void* a2, void* a3, void* a4, void* a5, int32_t layerId, void* a7, uint8_t a8) {
    uintptr_t vtbl = self ? reinterpret_cast<uintptr_t>(SafeReadPtr(self, 0)) : 0;
    if (vtbl == g_exeBase + 0x0DDF4CD0) {
        g_imguiSkipped.fetch_add(1, std::memory_order_relaxed);
        return layerId;
    }
    bool prof = g_cpuProfArmed.load(std::memory_order_relaxed);
    int64_t t0 = prof ? QpcNow() : 0;
    int32_t r = g_origSlatePaint(self, a2, a3, a4, a5, layerId, a7, a8);
    if (prof && vtbl) {
        int64_t dq = QpcNow() - t0;
        AcquireSRWLockExclusive(&g_cpuProfLock);
        auto& a = g_cpuSlate[vtbl]; a.qpc += dq; a.calls += 1;
        ReleaseSRWLockExclusive(&g_cpuProfLock);
    }
    return r;
}

static DWORD WINAPI InitThread(LPVOID) {
    // Hook D3D12CreateDevice ASAP before UE creates its DX12 device (unless SWZC_NO_DX12HOOK=1)!
    if (!EnvFlagOn("SWZC_NO_DX12HOOK")) {
        if (HMODULE d3d12 = LoadLibraryW(L"d3d12.dll")) {
            if (void* pCreateDev = reinterpret_cast<void*>(GetProcAddress(d3d12, "D3D12CreateDevice"))) {
                InstallTrampoline(pCreateDev, (void*)&GpuProf::Hook_D3D12CreateDevice, 15, (void**)&GpuProf::g_origCreateDev);
            }
        }
    }
    // Install native FSR 3.1 Frame Generation hooks ASAP before swapchain creation!
    g_exeBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    InstallTrampoline((void*)(g_exeBase + 0x09F53580), (void*)&Hook_FFXCreateSwapChainForHwnd, 18, (void**)&g_origCreateSwapChainForHwnd);
    InstallTrampoline((void*)(g_exeBase + 0x09F55E70), (void*)&Hook_FFXCreateCustomPresent, 17, (void**)&g_origCreateCustomPresent);
    InstallTrampoline((void*)(g_exeBase + 0x08CD4FC0), (void*)&Hook_SetFrameGeneration, 16, (void**)&g_origSetFrameGen);
    InstallTrampoline((void*)(g_exeBase + 0x09F59D80), (void*)&Hook_FFXInterpFrame, 16, (void**)&g_origInterpFrame);
    InstallTrampoline((void*)(g_exeBase + 0x09F57CA0), (void*)&Hook_FFXInterpView, 18, (void**)&g_origInterpView);
    Sleep(150);
    LARGE_INTEGER fq;
    QueryPerformanceFrequency(&fq);
    g_qpcFreq = fq.QuadPart ? fq.QuadPart : 1;
    g_lastStatsQpc.store(QpcNow());

    g_optNoIsm = EnvFlagOn("SWZC_NO_ISM");
    g_optNoTickGov = EnvFlagOn("SWZC_NO_TICKGOV");
    g_optNoCoord = EnvFlagOn("SWZC_NO_COORD");
    g_optNoBpGov = EnvFlagOn("SWZC_NO_BPGOV");
    g_optNoShPrune = EnvFlagOn("SWZC_NO_SHPRUNE");
    g_optNoIdleMove = EnvFlagOn("SWZC_NO_IDLEMOVE");
    GetEnvironmentVariableW(L"SWZC_BENCH_CMD", g_benchCmdPath, MAX_PATH);
    GetEnvironmentVariableW(L"SWZC_BENCH_RESP", g_benchRespPath, MAX_PATH);

    HMODULE exe = GetModuleHandleW(nullptr);
    g_exeBase = reinterpret_cast<uintptr_t>(exe);
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(exe, exePath, MAX_PATH);
    std::wstring pathStr(exePath);
    std::wstring dir = pathStr.substr(0, pathStr.find_last_of(L"\\/"));
    swprintf_s(g_logPath, L"%s\\SWZC_DeckNative.log", dir.c_str());
    swprintf_s(g_iniPath, L"%s\\SWZC_DeckNative.ini", dir.c_str());
    DeleteFileW(g_logPath);

    std::wstring low = pathStr;
    std::transform(low.begin(), low.end(), low.begin(), ::towlower);
    if (low.find(L"swzerocompany") == std::wstring::npos) return 0;

    LogLine("[SWZC_DeckNative v3.3] UE4SS-FREE engine optimizer loaded (base=0x%llX noISM=%d noTickGov=%d noCoord=%d noBpGov=%d noShPrune=%d noIdleMove=%d dx12=%d fgHooks=%d/%d/%d)",
            (unsigned long long)g_exeBase, g_optNoIsm?1:0, g_optNoTickGov?1:0, g_optNoCoord?1:0, g_optNoBpGov?1:0, g_optNoShPrune?1:0, g_optNoIdleMove?1:0,
            GpuProf::g_origCreateDev?1:0, g_origCreateSwapChainForHwnd?1:0, g_origCreateCustomPresent?1:0, g_origSetFrameGen?1:0);
    LoadDeckIni();

    // 1. Pillar 1 Material Quality Split
    uint8_t* pMatGet = FindPatternInModule(exe, "48 89 5C 24 08 0F B6 05 ?? ?? ?? ?? 41 80 F8 04 44 8B 91 68 02 00 00 8B DA 45 0F B6");
    uint8_t* pInstGet = FindPatternInModule(exe, "48 83 EC 28 F6 81 70 01 00 00 01 44 8B DA 74 65 0F B6 05 ?? ?? ?? ?? 41 80 F8 04 44");
    uint8_t* pGetPath = FindPatternInModule(exe, "40 53 48 83 EC 20 48 8B DA 49 8B C0 33 D2 4C 8B C3 48 89 13 48 89 53 08");
    uint8_t* pFree = FindPatternInModule(exe, "48 85 C9 74 2E 53 48 83 EC 20 48 8B D9 48 8B 0D ?? ?? ?? ?? 48 85 C9 75");
    if (!pMatGet || !pInstGet || !pGetPath || !pFree) {
        LogLine("[ABORT] Core AOB missing!");
        return 0;
    }
    int32_t rel = 0; memcpy(&rel, pMatGet + 8, 4);
    g_globalMatQuality = pMatGet + 12 + rel;
    g_getPathName = reinterpret_cast<FnGetPathName>(pGetPath);
    g_ueFree = reinterpret_cast<FnFMemoryFree>(pFree);
    WriteAbsJmp14(pMatGet, (void*)&Hook_UMat_Get);
    WriteAbsJmp14(pInstGet, (void*)&Hook_UMI_Get);
    LogLine("[P1] Material split ACTIVE (globalQ=%u)", *g_globalMatQuality);

    // 2. Verified UE 5.6.1 Build 26445778 RVAs
    g_fnameToStr = reinterpret_cast<FnFNameToStr>(g_exeBase + 0x0436DDE0);
    g_execConsole = reinterpret_cast<FnExecConsole>(g_exeBase + 0x07264B10);
    g_skyRecapture = reinterpret_cast<FnSkyRecapture>(g_exeBase + 0x06F30660);
    g_lightSetCastSh = reinterpret_cast<FnLightSetCastSh>(g_exeBase + 0x06E9F4C0);
    g_sceneSetVis = reinterpret_cast<FnSceneSetVis>(g_exeBase + 0x06EF44D0);
    g_primSetColl = reinterpret_cast<FnPrimSetColl>(g_exeBase + 0x075B7F20);
    g_smcSetMesh = reinterpret_cast<FnSMCSetMesh>(g_exeBase + 0x06F655F0);
    g_regComp = reinterpret_cast<FnRegComp>(g_exeBase + 0x06DFA010);
    g_ismcGetCls = reinterpret_cast<FnISMCGetCls>(g_exeBase + 0x061C5180);
    g_ismcAddInst = reinterpret_cast<FnISMCAddInst>(g_exeBase + 0x0715B940);
    g_ismcPreAlloc = reinterpret_cast<FnISMCPreAlloc>(g_exeBase + 0x0715B5C0);
    g_addInstComp = reinterpret_cast<FnAddInstComp>(g_exeBase + 0x06BB75C0);
    g_setMaterial = reinterpret_cast<FnSetMaterial>(g_exeBase + 0x06EAB110);
    g_markRenderDirty = reinterpret_cast<FnMarkRenderDirty>(g_exeBase + 0x06DFB0F0);
    g_setCompTickInterval = reinterpret_cast<FnSetCompTickInterval>(g_exeBase + 0x06DF9A60);
    g_setCompTickEnabled = reinterpret_cast<FnSetCompTickEnabled>(g_exeBase + 0x06DF9850);
    g_staticConstruct = reinterpret_cast<FnStaticConstruct>(g_exeBase + 0x045E55A0);
    g_pGWorld = reinterpret_cast<void**>(g_exeBase + 0x0F519D68);
    g_objObjects = reinterpret_cast<TUObjectArray*>(g_exeBase + 0x0F11A090 + 0x10);

    // Option 2: Native BitReactor Graphics Menu Injection RVAs (Build 26445778)
    g_ueMalloc = reinterpret_cast<FnFMemMalloc>(g_exeBase + 0x041FF8A0);
    g_ueRealloc = reinterpret_cast<FnFMemRealloc>(g_exeBase + 0x041FF9C0);
    g_ftextFromStr = reinterpret_cast<FnFTextFromStr>(g_exeBase + 0x04237790);
    g_ftextAssign = reinterpret_cast<FnFTextAssign>(g_exeBase + 0x041B3510);
    g_fnameCtor = reinterpret_cast<FnFNameCtor>(g_exeBase + 0x0436D740);
    g_staticDupObj = reinterpret_cast<FnStaticDupObj>(g_exeBase + 0x045E1C20);
    g_fuobjSetFlags = reinterpret_cast<FnFUObjSetFlags>(g_exeBase + 0x044DD2F0);
    g_allocSerial = reinterpret_cast<FnAllocSerial>(g_exeBase + 0x045D3A30);
    g_findUiFrag = reinterpret_cast<FnFindFrag>(g_exeBase + 0x08C70490);
    g_findOptFrag = reinterpret_cast<FnFindFrag>(g_exeBase + 0x08CE3060);
    g_getNestedFrag = reinterpret_cast<FnGetNestedFrag>(g_exeBase + 0x08CEA5D0);
    g_vmGetOptFrag = reinterpret_cast<FnOptionsVMGetFrag>(g_exeBase + 0x098FBF10);
    g_vmValueChanged = reinterpret_cast<FnOptionsVMChanged>(g_exeBase + 0x098E5BF0);

    // 3. Install Tick Governor + BP Function Governor (skip BP hook if UE4SS is loaded!) + Menu + UWorld::Tick trampolines
    InstallTrampoline((void*)(g_exeBase + 0x08CEAD60), (void*)&Hook_FragSetVal, 15, (void**)&g_origFragSetVal);
    InstallTrampoline((void*)(g_exeBase + 0x08CEAFC0), (void*)&Hook_FragGetCur, 16, (void**)&g_origFragGetCur);
    InstallTrampoline((void*)(g_exeBase + 0x08CEB1E0), (void*)&Hook_FragApply, 15, (void**)&g_origFragApply);
    InstallTrampoline((void*)(g_exeBase + 0x08CEB250), (void*)&Hook_FragGetDef, 16, (void**)&g_origFragGetDef);
    InstallTrampoline((void*)(g_exeBase + 0x08CEB480), (void*)&Hook_FragGetVis, 18, (void**)&g_origFragGetVis);
    InstallTrampoline((void*)(g_exeBase + 0x098E5500), (void*)&Hook_OptionsVMRefresh, 20, (void**)&g_origOptionsVMRefresh);
    if (!g_optNoTickGov) {
        InstallTrampoline((void*)(g_exeBase + 0x06DF9390), (void*)&Hook_CompTick, 15, (void**)&g_origCompTick);
        InstallTrampoline((void*)(g_exeBase + 0x06BAC890), (void*)&Hook_ActorTick, 14, (void**)&g_origActorTick);
    }
    bool hasUe4ss = (GetModuleHandleW(L"UE4SS.dll") != nullptr);
    if (!g_optNoBpGov && !hasUe4ss) {
        InstallTrampoline((void*)(g_exeBase + 0x045B8520), (void*)&Hook_BPFunc, 15, (void**)&g_origBpFunc);
    }
    InstallTrampoline((void*)(g_exeBase + 0x047B56B0), (void*)&Hook_SlatePaint, 15, (void**)&g_origSlatePaint);
    InstallTrampoline((void*)(g_exeBase + 0x05C63A60), (void*)&Hook_UpdateSceneCap, 21, (void**)&g_origUpdateSceneCap);
    InstallTrampoline((void*)(g_exeBase + 0x07846390), (void*)&Hook_RunTickGroup, 14, (void**)&g_origRunTickGroup);
    InstallTrampoline((void*)(g_exeBase + 0x072BB850), (void*)&Hook_SendEof, 17, (void**)&g_origSendEof);
    InstallTrampoline((void*)(g_exeBase + 0x0488CD10), (void*)&Hook_SlateTick, 18, (void**)&g_origSlateTick);
    InstallTrampoline((void*)(g_exeBase + 0x072BC5C0), (void*)&Hook_WorldTick, 18, (void**)&g_origWorldTick);
    LogLine("[HOOKS] TickGov(Comp=%d Actor=%d) BpGov=%d(ue4ss=%d) Slate=%d ScCap=%d Phase=%d/%d/%d Menu=%d/%d/%d/%d/%d/%d WorldTick=%d",
            g_origCompTick?1:0, g_origActorTick?1:0, g_origBpFunc?1:0, hasUe4ss?1:0, g_origSlatePaint?1:0,
            g_origUpdateSceneCap?1:0, g_origRunTickGroup?1:0, g_origSendEof?1:0, g_origSlateTick?1:0,
            g_origFragSetVal?1:0, g_origFragGetCur?1:0, g_origFragApply?1:0, g_origFragGetDef?1:0, g_origFragGetVis?1:0, g_origOptionsVMRefresh?1:0,
            g_origWorldTick?1:0);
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
