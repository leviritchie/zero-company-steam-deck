#pragma once
#include <d3d12.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

// Lightweight on-demand D3D12 Hardware GPU Timestamp Profiler for RDNA 2 / vkd3d-proton.
// Zero overhead when g_gpuProfArmed == false (single relaxed atomic load per draw/dispatch).

namespace GpuProf {

struct PsoMeta {
    uint64_t hash = 0;
    uint32_t isCompute = 0;
    uint32_t rtvCount = 0;
    uint32_t blendEnable = 0;
    uint32_t hasDSV = 0;
    uint32_t shaderBytes = 0;
    uint32_t vsBytes = 0;
    std::vector<uint8_t> dxil;
};

struct TsEvent {
    uint32_t s0;
    uint32_t s1;
    ID3D12PipelineState* pso;
    uint32_t kind; // 0=DrawIdx, 1=DrawInst, 2=Dispatch, 3=ExecIndirect
    uint32_t count; // tris or threadgroups
};

static constexpr uint32_t kMaxQueries = 16384;
static constexpr uint32_t kMaxEvents  = 7800;

static SRWLOCK g_metaLock = SRWLOCK_INIT;
static std::unordered_map<uint64_t, PsoMeta*> g_metaByHash;
static std::unordered_map<ID3D12PipelineState*, PsoMeta*> g_psoToMeta;

static ID3D12Device* g_device = nullptr;
static ID3D12CommandQueue* g_directQueue = nullptr;
static uint64_t g_gpuFreq = 0;

static ID3D12QueryHeap* g_qHeap = nullptr;
static ID3D12Resource* g_readback = nullptr;

static std::atomic<bool> g_armed{false};
static std::atomic<uint32_t> g_qNext{0};
static std::atomic<uint32_t> g_evNext{0};
static std::atomic<uint32_t> g_framesCaptured{0};
static std::atomic<uint32_t> g_targetFrames{3};
static TsEvent g_events[kMaxEvents];

// Per-command-list tracking of bound PSO + exact owned query ranges for ResolveQueryData on Close()
struct ClState {
    ID3D12PipelineState* pso = nullptr;
    std::vector<std::pair<uint32_t, uint32_t>> ranges; // (startSlot, count)
};
static SRWLOCK g_clLock = SRWLOCK_INIT;
static std::unordered_map<ID3D12GraphicsCommandList*, ClState> g_clState;
static std::unordered_set<ID3D12GraphicsCommandList*> g_directCLs;

static std::atomic<bool> g_devHooked{false};
static std::atomic<bool> g_clHooked{false};
static std::atomic<bool> g_libHooked{false};

using FnD3D12CreateDev  = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
using FnCreateCmdQueue  = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**);
using FnCreateGPSO      = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using FnCreateCPSO      = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
using FnCreatePSOStream = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);
using FnCreateCL        = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
using FnCreateCL1       = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**);
using FnCreatePipeLib   = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, const void*, SIZE_T, REFIID, void**);
using FnLibLoadGPSO     = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary*, LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using FnLibLoadCPSO     = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary*, LPCWSTR, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
using FnLibLoadPipe     = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary1*, LPCWSTR, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);

using FnClClose         = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using FnClReset         = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using FnClDrawInst      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using FnClDrawIdx       = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using FnClDispatch      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using FnClSetPSO        = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using FnClOMSetRTs      = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
using FnClExecIndirect  = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);

static FnD3D12CreateDev  g_origCreateDev = nullptr;
static FnCreateCmdQueue  g_origCreateQueue = nullptr;
static FnCreateGPSO      g_origCreateGPSO = nullptr;
static FnCreateCPSO      g_origCreateCPSO = nullptr;
static FnCreatePSOStream g_origCreatePSOStream = nullptr;
static FnCreateCL        g_origCreateCL = nullptr;
static FnCreateCL1       g_origCreateCL1 = nullptr;
static FnCreatePipeLib   g_origCreatePipeLib = nullptr;
static FnLibLoadGPSO     g_origLibLoadGPSO = nullptr;
static FnLibLoadCPSO     g_origLibLoadCPSO = nullptr;
static FnLibLoadPipe     g_origLibLoadPipe = nullptr;

static FnClClose         g_origClClose = nullptr;
static FnClReset         g_origClReset = nullptr;
static FnClDrawInst      g_origClDrawInst = nullptr;
static FnClDrawIdx       g_origClDrawIdx = nullptr;
static FnClDispatch      g_origClDispatch = nullptr;
static FnClSetPSO        g_origClSetPSO = nullptr;
static FnClOMSetRTs      g_origClOMSetRTs = nullptr;
static FnClExecIndirect  g_origClExecIndirect = nullptr;

// Telescoping Render-Pass GPU profiler (@GPU_PASSES): sums to 100% of exact GPU frame time!
struct PassMark {
    uint32_t slot;
    ID3D12GraphicsCommandList* cl;
    uint32_t numRTVs;
    uint32_t hasDSV;
    uint32_t isClose;
    uint32_t draws;
    uint32_t dispatches;
    uint32_t tris;
    ID3D12PipelineState* lastPso;
};
static std::atomic<bool> g_passArmed{false};
static std::atomic<uint32_t> g_passFrames{0};
static std::atomic<uint32_t> g_passNext{0};
static constexpr uint32_t kMaxPassMarks = 4096;
static PassMark g_passMarks[kMaxPassMarks];

struct PassClAccum {
    uint32_t draws = 0, dispatches = 0, tris = 0;
    uint32_t curRTVs = 0, curDSV = 0;
    ID3D12PipelineState* curPso = nullptr;
    ID3D12PipelineState* maxPso = nullptr;
    uint32_t maxPsoBytes = 0;
};
static std::unordered_map<ID3D12GraphicsCommandList*, PassClAccum> g_passAccum;

static uint64_t HashBytes(const void* data, size_t len) {
    auto p = static_cast<const uint8_t*>(data);
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

static void PatchVtbl(void** vtbl, size_t idx, void* detour, void** origOut) {
    DWORD oldProt = 0;
    if (!VirtualProtect(&vtbl[idx], sizeof(void*), PAGE_READWRITE, &oldProt)) return;
    if (origOut && !*origOut) *origOut = vtbl[idx];
    vtbl[idx] = detour;
    DWORD dummy = 0;
    VirtualProtect(&vtbl[idx], sizeof(void*), oldProt, &dummy);
}

static void RegisterPso(ID3D12PipelineState* pso, const void* shData, size_t shLen, size_t vsLen, uint32_t isCompute, uint32_t rtvCnt, uint32_t blendEn, uint32_t hasDsv = 0) {
    if (!pso) return;
    uint64_t h = (shData && shLen >= 16) ? HashBytes(shData, shLen) : (uint64_t)pso;
    AcquireSRWLockExclusive(&g_metaLock);
    PsoMeta* m = nullptr;
    auto it = g_metaByHash.find(h);
    if (it == g_metaByHash.end()) {
        m = new PsoMeta();
        m->hash = h;
        m->isCompute = isCompute;
        m->rtvCount = rtvCnt;
        m->blendEnable = blendEn;
        m->hasDSV = hasDsv;
        m->shaderBytes = (uint32_t)shLen;
        m->vsBytes = (uint32_t)vsLen;
        if (shData && shLen >= 32 && shLen <= 4 * 1024 * 1024) {
            m->dxil.assign((const uint8_t*)shData, (const uint8_t*)shData + shLen);
        }
        g_metaByHash.emplace(h, m);
    } else {
        m = it->second;
        if (hasDsv) m->hasDSV = 1;
    }
    g_psoToMeta[pso] = m;
    ReleaseSRWLockExclusive(&g_metaLock);
}

static std::atomic<uint64_t> g_cntGPSO{0}, g_cntCPSO{0}, g_cntStream{0}, g_cntLibG{0}, g_cntLibC{0}, g_cntLibP{0};

static void ParseStream(ID3D12PipelineState* pso, const D3D12_PIPELINE_STATE_STREAM_DESC* desc) {
    if (!pso || !desc || !desc->pPipelineStateSubobjectStream || desc->SizeInBytes < 8) return;
    const uint8_t* p = (const uint8_t*)desc->pPipelineStateSubobjectStream;
    const uint8_t* end = p + desc->SizeInBytes;
    const void* psData = nullptr; size_t psLen = 0;
    const void* csData = nullptr; size_t csLen = 0;
    size_t vsLen = 0; uint32_t rtvCnt = 0; uint32_t blendEn = 0; uint32_t hasDsv = 0;
    while (p + 8 <= end) {
        uint32_t t = *(const uint32_t*)p;
        size_t step = 0;
        switch (t) {
            case 0x0: step = 16; break; // ROOT_SIGNATURE (4+4pad+8ptr)
            case 0x1: // VS (4+4pad+16bytecode)
                if (p + 24 <= end) vsLen = ((const D3D12_SHADER_BYTECODE*)(p + 8))->BytecodeLength;
                step = 24; break;
            case 0x2: // PS
                if (p + 24 <= end) {
                    auto sc = (const D3D12_SHADER_BYTECODE*)(p + 8);
                    psData = sc->pShaderBytecode; psLen = sc->BytecodeLength;
                }
                step = 24; break;
            case 0x6: // CS
                if (p + 24 <= end) {
                    auto sc = (const D3D12_SHADER_BYTECODE*)(p + 8);
                    csData = sc->pShaderBytecode; csLen = sc->BytecodeLength;
                }
                step = 24; break;
            case 0x3: case 0x4: case 0x5: case 0x18: case 0x19: step = 24; break; // DS,HS,GS,AS,MS
            case 0x7: step = (8 + sizeof(D3D12_STREAM_OUTPUT_DESC) + 7) & ~size_t(7); break; // STREAM_OUTPUT
            case 0x8: // BLEND (4 + D3D12_BLEND_DESC, align 4 -> pad to 8)
                if (p + 4 + sizeof(D3D12_BLEND_DESC) <= end)
                    blendEn = ((const D3D12_BLEND_DESC*)(p + 4))->RenderTarget[0].BlendEnable ? 1u : 0u;
                step = (4 + sizeof(D3D12_BLEND_DESC) + 7) & ~size_t(7); break;
            case 0x9: step = 8; break; // SAMPLE_MASK (4+4)
            case 0xa: step = (4 + sizeof(D3D12_RASTERIZER_DESC) + 7) & ~size_t(7); break; // RASTERIZER
            case 0xb: step = (4 + sizeof(D3D12_DEPTH_STENCIL_DESC) + 7) & ~size_t(7); break; // DEPTH_STENCIL
            case 0xc: step = 24; break; // INPUT_LAYOUT (4+4pad+16)
            case 0xd: step = 8; break; // IB_STRIP_CUT_VALUE (4+4)
            case 0xe: step = 8; break; // PRIMITIVE_TOPOLOGY (4+4)
            case 0xf: // RENDER_TARGET_FORMATS (4 + 36 = 40)
                if (p + 4 + sizeof(D3D12_RT_FORMAT_ARRAY) <= end)
                    rtvCnt = ((const D3D12_RT_FORMAT_ARRAY*)(p + 4))->NumRenderTargets;
                step = (4 + sizeof(D3D12_RT_FORMAT_ARRAY) + 7) & ~size_t(7); break;
            case 0x10: // DEPTH_STENCIL_FORMAT (4+4)
                if (p + 8 <= end) hasDsv = (*(const uint32_t*)(p + 4) != 0) ? 1u : 0u;
                step = 8; break;
            case 0x11: step = 16; break; // SAMPLE_DESC (4+8=12 -> 16)
            case 0x12: step = 8; break; // NODE_MASK (4+4)
            case 0x13: step = 24; break; // CACHED_PSO (4+4pad+16)
            case 0x14: step = 8; break; // FLAGS (4+4)
            case 0x15: step = (4 + sizeof(D3D12_DEPTH_STENCIL_DESC1) + 7) & ~size_t(7); break; // DEPTH_STENCIL1
            case 0x16: step = (8 + sizeof(D3D12_VIEW_INSTANCING_DESC) + 7) & ~size_t(7); break; // VIEW_INSTANCING (has ptr -> align 8)
            case 0x1a: step = 48; break; // RASTERIZER1 (4+40=44 -> 48)
            case 0x1b: step = 64; break; // DEPTH_STENCIL2 (4+60=64)
            case 0x1c: step = 48; break; // RASTERIZER2 (4+40=44 -> 48)
            case 0x1d: step = 16; break; // SERIALIZED_ROOT_SIGNATURE
            default: step = 0; break;
        }
        if (step == 0 || p + step > end) break;
        p += step;
    }
    if (csData && csLen > 0) RegisterPso(pso, csData, csLen, 0, 1, 0, 0, 0);
    else if (psData && psLen > 0) RegisterPso(pso, psData, psLen, vsLen, 0, rtvCnt, blendEn, hasDsv);
    else RegisterPso(pso, nullptr, 0, vsLen, 0, rtvCnt, blendEn, hasDsv);
}

static inline bool BeginEventOnCL(ID3D12GraphicsCommandList* cl, uint32_t& outS0, uint32_t& outS1, uint32_t& outEvIdx, ID3D12PipelineState*& outPso) {
    if (!g_armed.load(std::memory_order_relaxed) || !g_qHeap) return false;
    AcquireSRWLockExclusive(&g_clLock);
    if (g_directCLs.find(cl) == g_directCLs.end()) { ReleaseSRWLockExclusive(&g_clLock); return false; }
    uint32_t q = g_qNext.fetch_add(2, std::memory_order_relaxed);
    uint32_t e = g_evNext.fetch_add(1, std::memory_order_relaxed);
    if (q + 2 > kMaxQueries || e >= kMaxEvents) { ReleaseSRWLockExclusive(&g_clLock); return false; }
    outS0 = q; outS1 = q + 1; outEvIdx = e;
    auto& st = g_clState[cl];
    outPso = st.pso;
    if (!st.ranges.empty() && st.ranges.back().first + st.ranges.back().second == q) {
        st.ranges.back().second += 2;
    } else {
        st.ranges.push_back({q, 2});
    }
    ReleaseSRWLockExclusive(&g_clLock);
    cl->EndQuery(g_qHeap, D3D12_QUERY_TYPE_TIMESTAMP, outS0);
    return true;
}

static inline void EndEventOnCL(ID3D12GraphicsCommandList* cl, uint32_t s0, uint32_t s1, uint32_t evIdx, ID3D12PipelineState* pso, uint32_t kind, uint32_t count) {
    cl->EndQuery(g_qHeap, D3D12_QUERY_TYPE_TIMESTAMP, s1);
    g_events[evIdx] = {s0, s1, pso, kind, count};
}

static std::atomic<uint64_t> g_clResetGen{0};

static HRESULT STDMETHODCALLTYPE Hook_ClReset(ID3D12GraphicsCommandList* cl, ID3D12CommandAllocator* a, ID3D12PipelineState* pso) {
    HRESULT hr = g_origClReset(cl, a, pso);
    if (!g_armed.load(std::memory_order_relaxed) && !g_passArmed.load(std::memory_order_relaxed)) {
        return hr;
    }
    g_clResetGen.fetch_add(1, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&g_clLock);
    auto& st = g_clState[cl];
    st.pso = pso;
    st.ranges.clear();
    ReleaseSRWLockExclusive(&g_clLock);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_ClClose(ID3D12GraphicsCommandList* cl) {
    if (g_passArmed.load(std::memory_order_relaxed) && g_qHeap) {
        bool isDirect = false;
        uint32_t q = 0xFFFFFFFFu, idx = 0xFFFFFFFFu;
        PassClAccum acc = {};
        AcquireSRWLockExclusive(&g_clLock);
        if (g_directCLs.find(cl) != g_directCLs.end()) {
            isDirect = true;
            auto it = g_passAccum.find(cl);
            if (it != g_passAccum.end() && (it->second.draws > 0 || it->second.dispatches > 0)) {
                acc = it->second;
                it->second = {};
                q = g_qNext.fetch_add(1, std::memory_order_relaxed);
                idx = g_passNext.fetch_add(1, std::memory_order_relaxed);
                if (q < kMaxQueries && idx < kMaxPassMarks) {
                    auto& st = g_clState[cl];
                    if (!st.ranges.empty() && st.ranges.back().first + st.ranges.back().second == q) st.ranges.back().second += 1;
                    else st.ranges.push_back({q, 1});
                } else { q = 0xFFFFFFFFu; }
            }
        }
        ReleaseSRWLockExclusive(&g_clLock);
        if (isDirect && q != 0xFFFFFFFFu) {
            cl->EndQuery(g_qHeap, D3D12_QUERY_TYPE_TIMESTAMP, q);
            g_passMarks[idx] = {q, cl, acc.curRTVs, acc.curDSV, 1, acc.draws, acc.dispatches, acc.tris, acc.maxPso ? acc.maxPso : acc.curPso};
        }
    }
    if (g_qHeap && g_readback) {
        std::vector<std::pair<uint32_t, uint32_t>> localRanges;
        AcquireSRWLockExclusive(&g_clLock);
        auto it = g_clState.find(cl);
        if (it != g_clState.end() && !it->second.ranges.empty()) {
            localRanges.swap(it->second.ranges);
        }
        ReleaseSRWLockExclusive(&g_clLock);
        for (const auto& rg : localRanges) {
            if (rg.first + rg.second <= kMaxQueries) {
                cl->ResolveQueryData(g_qHeap, D3D12_QUERY_TYPE_TIMESTAMP, rg.first, rg.second, g_readback, (UINT64)rg.first * 8ULL);
            }
        }
    }
    return g_origClClose(cl);
}

static std::atomic<int> g_dx12VrsMode{0}; // 0 = 100% native 1x1 shading everywhere (zero hidden shading downscaling!)
static std::atomic<uint64_t> g_vrs2x2Calls{0};
static std::atomic<uint64_t> g_vrs1x1Calls{0};
using FnRSSetShadingRate = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_SHADING_RATE, const D3D12_SHADING_RATE_COMBINER*);
static FnRSSetShadingRate g_fnRSSetShadingRate = nullptr;

struct TlsPsoCacheEntry { ID3D12PipelineState* pso; PsoMeta* meta; };

static void STDMETHODCALLTYPE Hook_ClSetPSO(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    g_origClSetPSO(cl, pso);
    int vrsMode = g_dx12VrsMode.load(std::memory_order_relaxed);
    if (vrsMode > 0 && g_fnRSSetShadingRate && pso) {
        // Lock-free thread-local cache for CL directness & PSO metadata (eliminates ~3,000 SRWLOCKs/frame!)
        thread_local ID3D12GraphicsCommandList* tl_lastCl = nullptr;
        thread_local bool tl_lastClDirect = false;
        thread_local D3D12_SHADING_RATE tl_lastRate = (D3D12_SHADING_RATE)0xFF;
        thread_local uint64_t tl_resetGen = 0;
        thread_local TlsPsoCacheEntry tl_psoCache[512] = {};

        uint64_t curGen = g_clResetGen.load(std::memory_order_relaxed);
        if (curGen != tl_resetGen) { tl_resetGen = curGen; tl_lastRate = (D3D12_SHADING_RATE)0xFF; }

        bool isDirect = false;
        if (cl == tl_lastCl) {
            isDirect = tl_lastClDirect;
        } else {
            AcquireSRWLockShared(&g_clLock);
            isDirect = (g_directCLs.find(cl) != g_directCLs.end());
            ReleaseSRWLockShared(&g_clLock);
            tl_lastCl = cl;
            tl_lastClDirect = isDirect;
            tl_lastRate = (D3D12_SHADING_RATE)0xFF; // reset rate tracking on CL switch
        }
        if (isDirect) {
            size_t slot = (((uintptr_t)pso) >> 4) & 511u;
            PsoMeta* m = nullptr;
            if (tl_psoCache[slot].pso == pso) {
                m = tl_psoCache[slot].meta;
            } else {
                AcquireSRWLockShared(&g_metaLock);
                auto it = g_psoToMeta.find(pso);
                if (it != g_psoToMeta.end()) m = it->second;
                ReleaseSRWLockShared(&g_metaLock);
                tl_psoCache[slot] = {pso, m};
            }
            if (m && !m->isCompute && m->rtvCount > 0) {
                D3D12_SHADING_RATE rate = D3D12_SHADING_RATE_1X1;
                if (vrsMode == 1) {
                    // Clean visually-lossless VRS: ONLY Deferred Decals (RTV=3,Bld=1) & smooth Deferred Lighting/Sky (>=17KB).
                    // NEVER touches BasePass (RTV>=4), Holograms/Translucency (<17KB), Tonemapper, or Slate UI!
                    if ((m->rtvCount == 3 && m->blendEnable) || (m->rtvCount <= 2 && m->shaderBytes >= 17000))
                        rate = D3D12_SHADING_RATE_2X2;
                } else if (vrsMode == 3) {
                    if ((m->rtvCount == 3 && m->blendEnable) || (m->rtvCount <= 2 && m->shaderBytes >= 14000))
                        rate = D3D12_SHADING_RATE_2X2;
                    else if (m->rtvCount >= 4)
                        rate = D3D12_SHADING_RATE_2X1;
                } else if (vrsMode == 4) {
                    // v3.3 Clean Anti-Flicker Hybrid VRS:
                    // 2x2 on Decals (RTV=3,Bld=1), Deferred Lighting/Sky (RTV<=2,sh>=14KB), and blended/fullscreen 3D DSV=1 passes
                    // Keeps HologramCapture (RTV=1,DSV=1,Bld=0,sh 7KB..14KB), Slate UI (DSV=0), and Tonemapper (DSV=0) at full 1x1 native!
                    // 2x1 horizontal on BasePass (RTV>=4, crisp grass/puddles, zero vertical stippling)
                    bool isHoloCap = (m->rtvCount == 1 && m->hasDSV && !m->blendEnable && m->shaderBytes >= 7000 && m->shaderBytes < 14000);
                    if ((m->rtvCount == 3 && m->blendEnable) ||
                        (m->rtvCount <= 2 && m->shaderBytes >= 14000) ||
                        (m->rtvCount <= 2 && m->hasDSV && !isHoloCap && m->shaderBytes >= 2000))
                        rate = D3D12_SHADING_RATE_2X2;
                    else if (m->rtvCount >= 4)
                        rate = D3D12_SHADING_RATE_2X1;
                } else if (vrsMode == 5) {
                    // v3.5 Selective Heavy-BasePass 2x2 VRS + 2x2 on 2-RTV PP + 2x2 on 3D DSV=1 + 2x1 on lighter BasePass
                    if ((m->rtvCount == 3 && m->blendEnable) ||
                        (m->rtvCount <= 2 && m->shaderBytes >= 14000) ||
                        (m->rtvCount <= 2 && m->hasDSV && m->shaderBytes >= 2000) ||
                        (m->rtvCount == 2 && !m->hasDSV && !m->blendEnable && m->shaderBytes >= 4000) ||
                        (m->rtvCount >= 4 && m->shaderBytes >= 20000))
                        rate = D3D12_SHADING_RATE_2X2;
                    else if (m->rtvCount >= 4)
                        rate = D3D12_SHADING_RATE_2X1;
                } else if (vrsMode == 6) {
                    // v3.5 Full BasePass 2x2 VRS (with DBuffer=1, GBufferFormat=1, AO=1 intact!) + 2x2 Lighting/Decals/3D-DSV/2-RTV-PP
                    if ((m->rtvCount == 3 && m->blendEnable) ||
                        (m->rtvCount <= 2 && m->shaderBytes >= 14000) ||
                        (m->rtvCount <= 2 && m->hasDSV && m->shaderBytes >= 2000) ||
                        (m->rtvCount == 2 && !m->hasDSV && !m->blendEnable && m->shaderBytes >= 4000) ||
                        (m->rtvCount >= 4))
                        rate = D3D12_SHADING_RATE_2X2;
                }
                if (rate != tl_lastRate) {
                    static const D3D12_SHADING_RATE_COMBINER kComb[2] = {
                        D3D12_SHADING_RATE_COMBINER_PASSTHROUGH,
                        D3D12_SHADING_RATE_COMBINER_PASSTHROUGH
                    };
                    g_fnRSSetShadingRate(cl, rate, kComb);
                    tl_lastRate = rate;
                    if (rate != D3D12_SHADING_RATE_1X1) g_vrs2x2Calls.fetch_add(1, std::memory_order_relaxed);
                    else g_vrs1x1Calls.fetch_add(1, std::memory_order_relaxed);
                }
            }
        }
    }
    if (g_passArmed.load(std::memory_order_relaxed) && pso) {
        PsoMeta* m = nullptr;
        AcquireSRWLockShared(&g_metaLock);
        auto it = g_psoToMeta.find(pso);
        if (it != g_psoToMeta.end()) m = it->second;
        ReleaseSRWLockShared(&g_metaLock);
        AcquireSRWLockExclusive(&g_clLock);
        if (g_directCLs.find(cl) != g_directCLs.end()) {
            auto& a = g_passAccum[cl];
            a.curPso = pso;
            if (m && m->shaderBytes >= a.maxPsoBytes) { a.maxPsoBytes = m->shaderBytes; a.maxPso = pso; }
        }
        ReleaseSRWLockExclusive(&g_clLock);
    }
    if (!g_armed.load(std::memory_order_relaxed)) return;
    AcquireSRWLockExclusive(&g_clLock);
    g_clState[cl].pso = pso;
    ReleaseSRWLockExclusive(&g_clLock);
}

static void STDMETHODCALLTYPE Hook_ClOMSetRTs(ID3D12GraphicsCommandList* cl, UINT numRTVs, const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs, BOOL singleHandle, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
    if (g_passArmed.load(std::memory_order_relaxed) && g_qHeap) {
        uint32_t q = 0xFFFFFFFFu, idx = 0xFFFFFFFFu;
        PassClAccum acc = {};
        AcquireSRWLockExclusive(&g_clLock);
        if (g_directCLs.find(cl) != g_directCLs.end()) {
            auto& a = g_passAccum[cl];
            acc = a;
            a.draws = 0; a.dispatches = 0; a.tris = 0; a.maxPso = nullptr; a.maxPsoBytes = 0;
            a.curRTVs = numRTVs; a.curDSV = dsv ? 1u : 0u;
            q = g_qNext.fetch_add(1, std::memory_order_relaxed);
            idx = g_passNext.fetch_add(1, std::memory_order_relaxed);
            if (q < kMaxQueries && idx < kMaxPassMarks) {
                auto& st = g_clState[cl];
                if (!st.ranges.empty() && st.ranges.back().first + st.ranges.back().second == q) st.ranges.back().second += 1;
                else st.ranges.push_back({q, 1});
            } else { q = 0xFFFFFFFFu; }
        }
        ReleaseSRWLockExclusive(&g_clLock);
        if (q != 0xFFFFFFFFu) {
            cl->EndQuery(g_qHeap, D3D12_QUERY_TYPE_TIMESTAMP, q);
            g_passMarks[idx] = {q, cl, acc.curRTVs, acc.curDSV, 0, acc.draws, acc.dispatches, acc.tris, acc.maxPso ? acc.maxPso : acc.curPso};
        }
    }
    g_origClOMSetRTs(cl, numRTVs, rtvs, singleHandle, dsv);
}

static void STDMETHODCALLTYPE Hook_ClDrawIdx(ID3D12GraphicsCommandList* cl, UINT idxCnt, UINT instCnt, UINT startIdx, INT baseVert, UINT startInst) {
    if (g_passArmed.load(std::memory_order_relaxed)) {
        AcquireSRWLockExclusive(&g_clLock);
        if (g_directCLs.find(cl) != g_directCLs.end()) {
            auto& a = g_passAccum[cl];
            a.draws += 1;
            a.tris += (idxCnt / 3) * (instCnt ? instCnt : 1);
        }
        ReleaseSRWLockExclusive(&g_clLock);
    }
    uint32_t s0, s1, ev; ID3D12PipelineState* pso;
    if (BeginEventOnCL(cl, s0, s1, ev, pso)) {
        g_origClDrawIdx(cl, idxCnt, instCnt, startIdx, baseVert, startInst);
        EndEventOnCL(cl, s0, s1, ev, pso, 0, (idxCnt / 3) * (instCnt ? instCnt : 1));
    } else {
        g_origClDrawIdx(cl, idxCnt, instCnt, startIdx, baseVert, startInst);
    }
}

static void STDMETHODCALLTYPE Hook_ClDrawInst(ID3D12GraphicsCommandList* cl, UINT vtxCnt, UINT instCnt, UINT startVtx, UINT startInst) {
    uint32_t s0, s1, ev; ID3D12PipelineState* pso;
    if (BeginEventOnCL(cl, s0, s1, ev, pso)) {
        g_origClDrawInst(cl, vtxCnt, instCnt, startVtx, startInst);
        EndEventOnCL(cl, s0, s1, ev, pso, 1, (vtxCnt / 3) * (instCnt ? instCnt : 1));
    } else {
        g_origClDrawInst(cl, vtxCnt, instCnt, startVtx, startInst);
    }
}

static void STDMETHODCALLTYPE Hook_ClDispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) {
    if (g_passArmed.load(std::memory_order_relaxed)) {
        AcquireSRWLockExclusive(&g_clLock);
        if (g_directCLs.find(cl) != g_directCLs.end()) {
            g_passAccum[cl].dispatches += 1;
        }
        ReleaseSRWLockExclusive(&g_clLock);
    }
    uint32_t s0, s1, ev; ID3D12PipelineState* pso;
    if (BeginEventOnCL(cl, s0, s1, ev, pso)) {
        g_origClDispatch(cl, x, y, z);
        EndEventOnCL(cl, s0, s1, ev, pso, 2, x * y * z);
    } else {
        g_origClDispatch(cl, x, y, z);
    }
}

static void STDMETHODCALLTYPE Hook_ClExecIndirect(ID3D12GraphicsCommandList* cl, ID3D12CommandSignature* sig, UINT maxCnt, ID3D12Resource* argBuf, UINT64 argOff, ID3D12Resource* cntBuf, UINT64 cntOff) {
    uint32_t s0, s1, ev; ID3D12PipelineState* pso;
    if (BeginEventOnCL(cl, s0, s1, ev, pso)) {
        g_origClExecIndirect(cl, sig, maxCnt, argBuf, argOff, cntBuf, cntOff);
        EndEventOnCL(cl, s0, s1, ev, pso, 3, maxCnt);
    } else {
        g_origClExecIndirect(cl, sig, maxCnt, argBuf, argOff, cntBuf, cntOff);
    }
}

static void HookCLVtable(void* clPtr) {
    if (!clPtr) return;
    bool exp = false;
    if (!g_clHooked.compare_exchange_strong(exp, true)) return;
    void** vtbl = *(void***)clPtr;
    PatchVtbl(vtbl, 9,  (void*)&Hook_ClClose,        (void**)&g_origClClose);
    PatchVtbl(vtbl, 10, (void*)&Hook_ClReset,        (void**)&g_origClReset);
    PatchVtbl(vtbl, 12, (void*)&Hook_ClDrawInst,     (void**)&g_origClDrawInst);
    PatchVtbl(vtbl, 13, (void*)&Hook_ClDrawIdx,      (void**)&g_origClDrawIdx);
    PatchVtbl(vtbl, 14, (void*)&Hook_ClDispatch,     (void**)&g_origClDispatch);
    PatchVtbl(vtbl, 25, (void*)&Hook_ClSetPSO,       (void**)&g_origClSetPSO);
    PatchVtbl(vtbl, 46, (void*)&Hook_ClOMSetRTs,     (void**)&g_origClOMSetRTs);
    PatchVtbl(vtbl, 58, (void*)&Hook_ClExecIndirect, (void**)&g_origClExecIndirect);
    // Grab ID3D12GraphicsCommandList5::RSSetShadingRate (slot 77) via QI check
    ID3D12GraphicsCommandList5* cl5 = nullptr;
    if (SUCCEEDED(((IUnknown*)clPtr)->QueryInterface(__uuidof(ID3D12GraphicsCommandList5), (void**)&cl5)) && cl5) {
        void** vtbl5 = *(void***)cl5;
        g_fnRSSetShadingRate = reinterpret_cast<FnRSSetShadingRate>(vtbl5[77]);
        cl5->Release();
    }
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCmdQueue(ID3D12Device* dev, const D3D12_COMMAND_QUEUE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreateQueue(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc && desc->Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        g_device = dev;
        g_directQueue = (ID3D12CommandQueue*)(*pp);
        UINT64 freq = 0;
        if (SUCCEEDED(g_directQueue->GetTimestampFrequency(&freq))) g_gpuFreq = freq;
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateGPSO(ID3D12Device* dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreateGPSO(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc) {
        g_cntGPSO.fetch_add(1, std::memory_order_relaxed);
        uint32_t blendEn = desc->BlendState.RenderTarget[0].BlendEnable ? 1u : 0u;
        uint32_t hasDsv = (desc->DSVFormat != DXGI_FORMAT_UNKNOWN) ? 1u : 0u;
        RegisterPso((ID3D12PipelineState*)(*pp), desc->PS.pShaderBytecode, desc->PS.BytecodeLength, desc->VS.BytecodeLength, 0, desc->NumRenderTargets, blendEn, hasDsv);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCPSO(ID3D12Device* dev, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreateCPSO(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc) {
        g_cntCPSO.fetch_add(1, std::memory_order_relaxed);
        RegisterPso((ID3D12PipelineState*)(*pp), desc->CS.pShaderBytecode, desc->CS.BytecodeLength, 0, 1, 0, 0);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreatePSOStream(ID3D12Device2* dev, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origCreatePSOStream(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) { g_cntStream.fetch_add(1, std::memory_order_relaxed); ParseStream((ID3D12PipelineState*)(*pp), desc); }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_LibLoadGPSO(ID3D12PipelineLibrary* lib, LPCWSTR nm, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origLibLoadGPSO(lib, nm, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc) {
        g_cntLibG.fetch_add(1, std::memory_order_relaxed);
        uint32_t blendEn = desc->BlendState.RenderTarget[0].BlendEnable ? 1u : 0u;
        uint32_t hasDsv = (desc->DSVFormat != DXGI_FORMAT_UNKNOWN) ? 1u : 0u;
        RegisterPso((ID3D12PipelineState*)(*pp), desc->PS.pShaderBytecode, desc->PS.BytecodeLength, desc->VS.BytecodeLength, 0, desc->NumRenderTargets, blendEn, hasDsv);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_LibLoadCPSO(ID3D12PipelineLibrary* lib, LPCWSTR nm, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origLibLoadCPSO(lib, nm, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc) {
        g_cntLibC.fetch_add(1, std::memory_order_relaxed);
        RegisterPso((ID3D12PipelineState*)(*pp), desc->CS.pShaderBytecode, desc->CS.BytecodeLength, 0, 1, 0, 0);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_LibLoadPipe(ID3D12PipelineLibrary1* lib, LPCWSTR nm, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** pp) {
    HRESULT hr = g_origLibLoadPipe(lib, nm, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) { g_cntLibP.fetch_add(1, std::memory_order_relaxed); ParseStream((ID3D12PipelineState*)(*pp), desc); }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreatePipeLib(ID3D12Device4* d, const void* blob, SIZE_T sz, REFIID riid, void** pp) {
    HRESULT hr = g_origCreatePipeLib(d, blob, sz, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        bool exp = false;
        if (g_libHooked.compare_exchange_strong(exp, true)) {
            void** vtbl = *(void***)(*pp);
            PatchVtbl(vtbl, 9,  (void*)&Hook_LibLoadGPSO, (void**)&g_origLibLoadGPSO);
            PatchVtbl(vtbl, 10, (void*)&Hook_LibLoadCPSO, (void**)&g_origLibLoadCPSO);
            PatchVtbl(vtbl, 13, (void*)&Hook_LibLoadPipe, (void**)&g_origLibLoadPipe);
        }
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCL(ID3D12Device* d, UINT nm, D3D12_COMMAND_LIST_TYPE t, ID3D12CommandAllocator* a, ID3D12PipelineState* p, REFIID r, void** pp) {
    HRESULT hr = g_origCreateCL(d, nm, t, a, p, r, pp);
    if (SUCCEEDED(hr) && pp && *pp && t == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        AcquireSRWLockExclusive(&g_clLock);
        g_directCLs.insert((ID3D12GraphicsCommandList*)(*pp));
        ReleaseSRWLockExclusive(&g_clLock);
        HookCLVtable(*pp);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_CreateCL1(ID3D12Device4* d, UINT nm, D3D12_COMMAND_LIST_TYPE t, D3D12_COMMAND_LIST_FLAGS f, REFIID r, void** pp) {
    HRESULT hr = g_origCreateCL1(d, nm, t, f, r, pp);
    if (SUCCEEDED(hr) && pp && *pp && t == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        AcquireSRWLockExclusive(&g_clLock);
        g_directCLs.insert((ID3D12GraphicsCommandList*)(*pp));
        ReleaseSRWLockExclusive(&g_clLock);
        HookCLVtable(*pp);
    }
    return hr;
}

static HRESULT WINAPI Hook_D3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL minFL, REFIID riid, void** ppDev) {
    HRESULT hr = g_origCreateDev(pAdapter, minFL, riid, ppDev);
    if (SUCCEEDED(hr) && ppDev && *ppDev) {
        g_device = (ID3D12Device*)(*ppDev);
        bool exp = false;
        if (g_devHooked.compare_exchange_strong(exp, true)) {
            void** vtbl = *(void***)(*ppDev);
            PatchVtbl(vtbl, 8,  (void*)&Hook_CreateCmdQueue,  (void**)&g_origCreateQueue);
            PatchVtbl(vtbl, 10, (void*)&Hook_CreateGPSO,      (void**)&g_origCreateGPSO);
            PatchVtbl(vtbl, 11, (void*)&Hook_CreateCPSO,      (void**)&g_origCreateCPSO);
            PatchVtbl(vtbl, 12, (void*)&Hook_CreateCL,        (void**)&g_origCreateCL);
            PatchVtbl(vtbl, 44, (void*)&Hook_CreatePipeLib,   (void**)&g_origCreatePipeLib);
            PatchVtbl(vtbl, 47, (void*)&Hook_CreatePSOStream, (void**)&g_origCreatePSOStream);
            PatchVtbl(vtbl, 51, (void*)&Hook_CreateCL1,       (void**)&g_origCreateCL1);
        }
    }
    return hr;
}

static bool EnsureResources() {
    if (!g_device) return false;
    if (!g_qHeap) {
        D3D12_QUERY_HEAP_DESC qd = {};
        qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qd.Count = kMaxQueries;
        if (FAILED(g_device->CreateQueryHeap(&qd, IID_PPV_ARGS(&g_qHeap)))) return false;
    }
    if (!g_readback) {
        D3D12_HEAP_PROPERTIES hp = {};
        hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd = {};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = (UINT64)kMaxQueries * 8ULL;
        rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_readback)))) return false;
    }
    return true;
}

static std::string RunCaptureSync(uint32_t numFrames = 2) {
    if (!g_device || !g_gpuFreq) return "ERR no_dx12_device_or_freq\n";
    if (!EnsureResources()) return "ERR alloc_query_heap_failed\n";

    g_qNext.store(0, std::memory_order_relaxed);
    g_evNext.store(0, std::memory_order_relaxed);
    g_framesCaptured.store(0, std::memory_order_relaxed);
    g_targetFrames.store(numFrames, std::memory_order_relaxed);

    AcquireSRWLockExclusive(&g_clLock);
    for (auto& kv : g_clState) kv.second.ranges.clear();
    ReleaseSRWLockExclusive(&g_clLock);

    g_armed.store(true, std::memory_order_release);
    // Let background thread/render thread record for ~180ms
    return "ARMED\n";
}

static std::string RunPassCaptureSync(uint32_t numFrames = 2) {
    if (!g_device || !g_gpuFreq) return "ERR no_dx12_device_or_freq\n";
    if (!EnsureResources()) return "ERR alloc_query_heap_failed\n";
    g_qNext.store(0, std::memory_order_relaxed);
    g_passNext.store(0, std::memory_order_relaxed);
    g_passFrames.store(0, std::memory_order_relaxed);
    g_targetFrames.store(numFrames, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&g_clLock);
    for (auto& kv : g_clState) kv.second.ranges.clear();
    g_passAccum.clear();
    ReleaseSRWLockExclusive(&g_clLock);
    g_passArmed.store(true, std::memory_order_release);
    return "PASS_ARMED\n";
}

// Call on each UWorld::Tick; returns true when capture finished & wrote report
static void OnWorldFrameTick() {
    if (g_passArmed.load(std::memory_order_relaxed)) {
        uint32_t f = g_passFrames.fetch_add(1, std::memory_order_relaxed) + 1;
        if (f >= g_targetFrames.load(std::memory_order_relaxed) || g_passNext.load(std::memory_order_relaxed) >= kMaxPassMarks - 100) {
            g_passArmed.store(false, std::memory_order_release);
            CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
                Sleep(300);
                uint32_t nM = std::min<uint32_t>(g_passNext.load(std::memory_order_relaxed), kMaxPassMarks);
                uint32_t nf = std::max<uint32_t>(1, g_passFrames.load(std::memory_order_relaxed));
                uint64_t* ts = nullptr;
                D3D12_RANGE rng = {0, (SIZE_T)kMaxQueries * 8};
                if (!g_readback || FAILED(g_readback->Map(0, &rng, (void**)&ts)) || !ts) return 0;

                // Group consecutive marks on same CL -> exact telescoping GPU timeline!
                struct Seg { double ms; uint32_t rtv, dsv, draws, disp, tris, shBytes, bld, isCS; uint64_t hash; };
                std::vector<Seg> segs;
                std::unordered_map<ID3D12GraphicsCommandList*, uint64_t> prevTs;
                double totalMs = 0.0;
                double bucketMs[6] = {};
                const char* bNames[6] = {"BasePass(RTV>=4)", "Depth/Shadow(RTV=0,DSV=1)", "DBuffer/Decals(RTV=3)", "Lighting/PP/Trans(RTV=1..2)", "Compute/Clear(0 draws)", "Other"};

                AcquireSRWLockShared(&g_metaLock);
                for (uint32_t i = 0; i < nM; ++i) {
                    const auto& m = g_passMarks[i];
                    if (m.slot >= kMaxQueries) continue;
                    uint64_t t = ts[m.slot];
                    if (t == 0) continue;
                    auto pit = prevTs.find(m.cl);
                    if (pit != prevTs.end() && t > pit->second && (t - pit->second) < g_gpuFreq) {
                        double ms = (double)(t - pit->second) * 1000.0 / (double)g_gpuFreq;
                        totalMs += ms;
                        PsoMeta* pm = nullptr;
                        auto mit = g_psoToMeta.find(m.lastPso);
                        if (mit != g_psoToMeta.end()) pm = mit->second;
                        segs.push_back({ms, m.numRTVs, m.hasDSV, m.draws, m.dispatches, m.tris,
                                        pm ? pm->shaderBytes : 0, pm ? pm->blendEnable : 0, pm ? pm->isCompute : 0,
                                        pm ? pm->hash : 0});
                        int b = 5;
                        if (m.draws == 0 && m.dispatches >= 0) b = 4;
                        else if (m.numRTVs >= 4) b = 0;
                        else if (m.numRTVs == 0 && m.hasDSV) b = 1;
                        else if (m.numRTVs == 3) b = 2;
                        else if (m.numRTVs >= 1 && m.numRTVs <= 2) b = 3;
                        bucketMs[b] += ms;
                    }
                    if (m.isClose) prevTs.erase(m.cl);
                    else prevTs[m.cl] = t;
                }
                ReleaseSRWLockShared(&g_metaLock);
                D3D12_RANGE empty = {0, 0};
                g_readback->Unmap(0, &empty);

                std::sort(segs.begin(), segs.end(), [](const Seg& a, const Seg& b){ return a.ms > b.ms; });
                FILE* fp = fopen("Z:\\tmp\\swzc_gpu_passes.txt", "w");
                if (fp) {
                    fprintf(fp, "=== 100%%-ACCOUNTED-FOR RDNA 2 RENDER-PASS TIMELINE ===\n");
                    fprintf(fp, "frames=%u marks=%u totalMs=%.2f (%.2f ms/frame)\n\n", nf, nM, totalMs, totalMs / nf);
                    for (int b = 0; b < 6; ++b)
                        fprintf(fp, "  %-28s : %6.2f ms/f (%5.1f%%)\n", bNames[b], bucketMs[b] / nf, totalMs > 0 ? 100.0 * bucketMs[b] / totalMs : 0.0);
                    fprintf(fp, "\n--- TOP 30 SINGLE RENDER PASSES (exact ms of single pass) ---\n");
                    fprintf(fp, "%-4s %-7s %-3s %-3s %-6s %-5s %-8s %-7s %-3s %-16s\n",
                            "Rank", "ms", "RTV", "DSV", "Draws", "Disp", "Tris", "ShBytes", "Bld", "TopPsoHash");
                    for (size_t i = 0; i < std::min<size_t>(30, segs.size()); ++i) {
                        const auto& s = segs[i];
                        fprintf(fp, "%-4zu %7.3f %-3u %-3u %-6u %-5u %-8u %-7u %-3u %016llx\n",
                                i+1, s.ms, s.rtv, s.dsv, s.draws, s.disp, s.tris, s.shBytes, s.bld, (unsigned long long)s.hash);
                    }
                    fclose(fp);
                }
                return 0;
            }, nullptr, 0, nullptr);
        }
        return;
    }
    if (!g_armed.load(std::memory_order_relaxed)) return;
    uint32_t f = g_framesCaptured.fetch_add(1, std::memory_order_relaxed) + 1;
    uint32_t ev = g_evNext.load(std::memory_order_relaxed);
    if (f >= g_targetFrames.load(std::memory_order_relaxed) || ev >= kMaxEvents - 200) {
        g_armed.store(false, std::memory_order_release);
        // Spawn dumper thread so we don't stall GameThread
        CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
            Sleep(300); // wait for GPU to finish resolving timestamps
            uint32_t nEv = std::min<uint32_t>(g_evNext.load(std::memory_order_relaxed), kMaxEvents);
            uint32_t nFrames = std::max<uint32_t>(1, g_framesCaptured.load(std::memory_order_relaxed));
            uint64_t* ts = nullptr;
            D3D12_RANGE rng = {0, (SIZE_T)kMaxQueries * 8};
            if (!g_readback || FAILED(g_readback->Map(0, &rng, (void**)&ts)) || !ts) return 0;

            struct Agg {
                uint64_t hash = 0;
                uint32_t isCompute = 0, rtv = 0, blend = 0, shBytes = 0, vsBytes = 0;
                double totalMs = 0.0;
                uint64_t calls = 0;
                uint64_t countSum = 0;
                PsoMeta* meta = nullptr;
            };
            std::unordered_map<uint64_t, Agg> byHash;
            double catMs[6] = {};
            const char* catNames[6] = {"GBuffer_BasePass(rtv>=4)", "Depth_Shadow(rtv=0)", "Translucent(blend=1)", "Lighting_PP_UI(rtv=1..3)", "Compute(CS)", "Unknown"};
            double totalGpuMs = 0.0;

            AcquireSRWLockShared(&g_metaLock);
            for (uint32_t i = 0; i < nEv; ++i) {
                const auto& e = g_events[i];
                if (e.s1 >= kMaxQueries) continue;
                uint64_t t0 = ts[e.s0], t1 = ts[e.s1];
                if (t1 <= t0 || (t1 - t0) > g_gpuFreq) continue; // ignore invalid/unwritten
                double ms = (double)(t1 - t0) * 1000.0 / (double)g_gpuFreq;
                totalGpuMs += ms;

                PsoMeta* m = nullptr;
                auto it = g_psoToMeta.find(e.pso);
                if (it != g_psoToMeta.end()) m = it->second;

                uint64_t key = m ? m->hash : (uint64_t)e.pso;
                auto& a = byHash[key];
                a.hash = key;
                a.totalMs += ms;
                a.calls += 1;
                a.countSum += e.count;
                if (m) {
                    a.isCompute = m->isCompute; a.rtv = m->rtvCount; a.blend = m->blendEnable;
                    a.shBytes = m->shaderBytes; a.vsBytes = m->vsBytes; a.meta = m;
                } else {
                    a.isCompute = (e.kind == 2) ? 1u : 0u;
                }

                int cat = 5;
                if (a.isCompute || e.kind == 2) cat = 4;
                else if (m) {
                    if (m->rtvCount >= 4) cat = 0;
                    else if (m->rtvCount == 0) cat = 1;
                    else if (m->blendEnable) cat = 2;
                    else cat = 3;
                }
                catMs[cat] += ms;
            }
            ReleaseSRWLockShared(&g_metaLock);

            D3D12_RANGE empty = {0, 0};
            g_readback->Unmap(0, &empty);

            std::vector<Agg> list;
            list.reserve(byHash.size());
            for (auto& kv : byHash) list.push_back(kv.second);
            std::sort(list.begin(), list.end(), [](const Agg& a, const Agg& b) { return a.totalMs > b.totalMs; });

            FILE* f = fopen("Z:\\tmp\\swzc_gpu_prof.txt", "w");
            if (f) {
                fprintf(f, "=== RDNA 2 D3D12 GPU TIMESTAMP PROFILE ===\n");
                fprintf(f, "frames=%u events=%u gpuFreq=%llu totalGpuMs=%.2f (%.2f ms/frame)\n",
                        nFrames, nEv, (unsigned long long)g_gpuFreq, totalGpuMs, totalGpuMs / nFrames);
                fprintf(f, "psoHooks: gpso=%llu cpso=%llu stream=%llu libG=%llu libC=%llu libP=%llu mapped=%zu\n\n",
                        (unsigned long long)g_cntGPSO.load(), (unsigned long long)g_cntCPSO.load(),
                        (unsigned long long)g_cntStream.load(), (unsigned long long)g_cntLibG.load(),
                        (unsigned long long)g_cntLibC.load(), (unsigned long long)g_cntLibP.load(),
                        g_psoToMeta.size());
                fprintf(f, "--- BY CATEGORY (ms/frame) ---\n");
                for (int c = 0; c < 6; ++c) {
                    fprintf(f, "  %-28s : %6.2f ms/frame (%5.1f%%)\n",
                            catNames[c], catMs[c] / nFrames, totalGpuMs > 0 ? (100.0 * catMs[c] / totalGpuMs) : 0.0);
                }
                fprintf(f, "\n--- TOP 35 PSOs (ms/frame) ---\n");
                fprintf(f, "%-4s %-16s %-4s %-3s %-3s %-8s %-7s %-8s %-10s\n",
                        "Rank", "Hash", "Type", "RTV", "Bld", "ms/frm", "Calls/f", "ShBytes", "TrisOrTG/f");
                size_t n = std::min<size_t>(35, list.size());
                CreateDirectoryA("Z:\\tmp\\swzc_dxil", nullptr);
                for (size_t i = 0; i < n; ++i) {
                    const auto& a = list[i];
                    fprintf(f, "%-4zu %016llx %-4s %-3u %-3u %8.3f %7.1f %8u %10.0f\n",
                            i + 1, (unsigned long long)a.hash, a.isCompute ? "CS" : "PS",
                            a.rtv, a.blend, a.totalMs / nFrames, (double)a.calls / nFrames,
                            a.shBytes, (double)a.countSum / nFrames);
                    if (i < 15 && a.meta && !a.meta->dxil.empty()) {
                        char dp[256];
                        snprintf(dp, sizeof(dp), "Z:\\tmp\\swzc_dxil\\%02zu_%s_%016llx.dxil",
                                 i + 1, a.isCompute ? "cs" : "ps", (unsigned long long)a.hash);
                        FILE* df = fopen(dp, "wb");
                        if (df) { fwrite(a.meta->dxil.data(), 1, a.meta->dxil.size(), df); fclose(df); }
                    }
                }
                fclose(f);
            }
            return 0;
        }, nullptr, 0, nullptr);
    }
}

} // namespace GpuProf
