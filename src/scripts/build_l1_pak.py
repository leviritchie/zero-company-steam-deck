#!/usr/bin/env python3
"""
Cross-platform (SteamOS/Linux & Windows) builder for Layer 1:
  - ZZZ_SteamDeck60_P.pak (V11)
  - Companion Saved/Config/Windows/{Engine,DeviceProfiles,Scalability,GameUserSettings}.ini

By default writes outputs into the repository's Layer1_Pak_And_Config directory.
Supply --src-ini (extracted SWZeroCompany/Config containing DefaultEngine.ini &
DefaultVTPools.ini) or --base-pak (e.g. SWZeroCompany-Windows.pak or an existing
ZZZ_SteamDeck60_P.pak to auto-extract those two base INIs via repak or pure-Python V11 fallback).
"""
import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import tempfile

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
PAK_MAGIC = 0x5A6F12E1


def _fnv1a_64_utf16le(path_str: str) -> int:
    h = 0xCBF29CE484222325
    for b in path_str.lower().encode("utf-16le"):
        h = ((h ^ b) * 0x00000100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def _fstring_bytes(s: str) -> bytes:
    enc = s.encode("utf-8") + b"\x00"
    return struct.pack("<i", len(enc)) + enc


def _read_fstring(buf: bytes, pos: int):
    ln, = struct.unpack_from("<i", buf, pos)
    pos += 4
    if ln == 0:
        return "", pos
    if ln < 0:
        n = (-ln) * 2
        return buf[pos : pos + n - 2].decode("utf-16le"), pos + n
    return buf[pos : pos + ln - 1].decode("utf-8"), pos + ln


def v11_unpack_uncompressed(pak_path: str, out_dir: str, only_paths=None):
    """Minimal pure-Python UE5 V11 uncompressed pak unpacker (fallback when repak is absent)."""
    with open(pak_path, "rb") as f:
        data = f.read()
    magic_pos = data.rfind(struct.pack("<I", PAK_MAGIC))
    if magic_pos < 0:
        raise ValueError(f"Not a UE pak file: {pak_path}")
    ver, idx_off, idx_sz = struct.unpack_from("<IQQ", data, magic_pos + 4)
    if ver != 11:
        raise ValueError(f"Pure-Python fallback only supports pak V11 (got V{ver}); install repak.")
    idx = data[idx_off : idx_off + idx_sz]
    p = 0
    _mp, p = _read_fstring(idx, p)
    _cnt, _seed = struct.unpack_from("<IQ", idx, p); p += 12
    has_ph, = struct.unpack_from("<I", idx, p); p += 4
    if has_ph:
        p += 16 + 20
    has_fdi, = struct.unpack_from("<I", idx, p); p += 4
    if not has_fdi:
        raise ValueError("Pak missing FullDirectoryIndex")
    fdi_off, fdi_sz = struct.unpack_from("<QQ", idx, p); p += 16
    p += 20
    enc_sz, = struct.unpack_from("<I", idx, p); p += 4
    enc = idx[p : p + enc_sz]
    fdi = data[fdi_off : fdi_off + fdi_sz]
    q = 0
    ndirs, = struct.unpack_from("<I", fdi, q); q += 4
    want = set(x.replace("\\", "/") for x in only_paths) if only_paths else None
    extracted = []
    for _ in range(ndirs):
        dname, q = _read_fstring(fdi, q)
        nfiles, = struct.unpack_from("<I", fdi, q); q += 4
        for _ in range(nfiles):
            fname, q = _read_fstring(fdi, q)
            eoff, = struct.unpack_from("<i", fdi, q); q += 4
            rel = ("" if dname == "/" else dname) + fname
            if want is not None and rel not in want:
                continue
            flags, = struct.unpack_from("<I", enc, eoff)
            if (flags & 0x0000003F) != 0:
                raise ValueError(f"Entry {rel} is compressed; install repak.")
            ep = eoff + 4
            if flags & (1 << 31):
                off, = struct.unpack_from("<I", enc, ep); ep += 4
            else:
                off, = struct.unpack_from("<Q", enc, ep); ep += 8
            if flags & (1 << 30):
                sz, = struct.unpack_from("<I", enc, ep); ep += 4
            else:
                sz, = struct.unpack_from("<Q", enc, ep); ep += 8
            # Entry header: 8(off) + 8(size) + 8(uncomp) + 4(comp_method) + 20(sha1) + 1(flags) + 4(comp_block_size) = 53 bytes
            payload_off = off + 53
            payload = data[payload_off : payload_off + sz]
            dst = os.path.join(out_dir, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as out_f:
                out_f.write(payload)
            extracted.append(rel)
    return extracted


def v11_pack_uncompressed(stage_dir: str, mount_point: str, out_pak: str):
    """Minimal pure-Python UE5 V11 uncompressed pak writer (matches repak V11 byte format)."""
    files = []
    for root, _dirs, fnames in os.walk(stage_dir):
        for fn in fnames:
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, stage_dir).replace("\\", "/")
            files.append((rel, full))
    files.sort(key=lambda x: x[0])

    data_buf = bytearray()
    enc_entries = bytearray()
    phi_entries = []
    dir_map = {"/": {}}

    for rel, full in files:
        with open(full, "rb") as f:
            payload = f.read()
        entry_off = len(data_buf)
        sz = len(payload)
        sha1 = hashlib.sha1(payload).digest()
        # FPakEntry serialized before data (offset field is 0 in header)
        data_buf += struct.pack("<QQQI", 0, sz, sz, 0) + sha1 + b"\x00" + struct.pack("<I", 0)
        data_buf += payload

        # Encoded entry (uncompressed, 32-bit offset/size, flags bits 31,30,29 set = 0xE0000000)
        enc_off = len(enc_entries)
        flags = 0xE0000000
        enc_entries += struct.pack("<III", flags, entry_off, sz)
        phi_entries.append((_fnv1a_64_utf16le(rel), enc_off))

        if "/" in rel:
            d, fn = rel.rsplit("/", 1)
            parts = d.split("/")
            acc = ""
            for part in parts:
                acc = acc + part + "/"
                dir_map.setdefault(acc, {})
            dir_map[d + "/"][fn] = enc_off
        else:
            dir_map["/"][rel] = enc_off

    # Build PathHashIndex
    phi_buf = bytearray(struct.pack("<I", len(phi_entries)))
    for h, eoff in phi_entries:
        phi_buf += struct.pack("<Qi", h, eoff)
    phi_buf += struct.pack("<I", 0)

    # Build FullDirectoryIndex
    sorted_dirs = sorted(dir_map.keys())
    fdi_buf = bytearray(struct.pack("<I", len(sorted_dirs)))
    for d in sorted_dirs:
        fdi_buf += _fstring_bytes(d)
        fmap = dir_map[d]
        fdi_buf += struct.pack("<I", len(fmap))
        for fn in sorted(fmap.keys()):
            fdi_buf += _fstring_bytes(fn) + struct.pack("<i", fmap[fn])

    idx_off = len(data_buf)
    phi_off_placeholder = len(data_buf)  # patched after computing idx_sz
    def build_idx(phi_off, fdi_off):
        b = bytearray()
        b += _fstring_bytes(mount_point)
        b += struct.pack("<IQ", len(files), 0)
        b += struct.pack("<IQQ", 1, phi_off, len(phi_buf)) + hashlib.sha1(phi_buf).digest()
        b += struct.pack("<IQQ", 1, fdi_off, len(fdi_buf)) + hashlib.sha1(fdi_buf).digest()
        b += struct.pack("<I", len(enc_entries)) + enc_entries
        b += struct.pack("<I", 0)
        return b

    idx_sz = len(build_idx(0, 0))
    phi_off = idx_off + idx_sz
    fdi_off = phi_off + len(phi_buf)
    idx_buf = build_idx(phi_off, fdi_off)
    assert len(idx_buf) == idx_sz

    # Footer V11: 16(enc_key_guid) + 1(bEncryptedIndex) + 4(magic) + 4(version) + 8(idx_off) + 8(idx_sz) + 20(idx_sha1) + 160(compression_names) = 221 bytes
    footer = (
        b"\x00" * 17
        + struct.pack("<IIQQ", PAK_MAGIC, 11, idx_off, idx_sz)
        + hashlib.sha1(idx_buf).digest()
        + b"\x00" * 160
    )
    os.makedirs(os.path.dirname(out_pak), exist_ok=True)
    with open(out_pak, "wb") as f:
        f.write(data_buf)
        f.write(idx_buf)
        f.write(phi_buf)
        f.write(fdi_buf)
        f.write(footer)


def has_repak(repak_cmd: str) -> bool:
    return bool(repak_cmd and shutil.which(repak_cmd))


def resolve_base_ini(src_ini, base_pak, repak, tmp_dir):
    if src_ini:
        cfg_dir = os.path.join(src_ini, "SWZeroCompany", "Config")
        if not os.path.isfile(os.path.join(cfg_dir, "DefaultEngine.ini")):
            cfg_dir = src_ini
        if not os.path.isfile(os.path.join(cfg_dir, "DefaultEngine.ini")):
            raise FileNotFoundError(f"DefaultEngine.ini not found under {src_ini}")
        if not os.path.isfile(os.path.join(cfg_dir, "DefaultVTPools.ini")):
            raise FileNotFoundError(f"DefaultVTPools.ini not found under {src_ini}")
        return cfg_dir

    if not base_pak:
        raise ValueError("Provide either --src-ini or --base-pak so DefaultEngine.ini & DefaultVTPools.ini can be patched.")

    extract_dir = os.path.join(tmp_dir, "base_ini_extract")
    os.makedirs(extract_dir, exist_ok=True)
    rels = ("SWZeroCompany/Config/DefaultEngine.ini", "SWZeroCompany/Config/DefaultVTPools.ini")
    if has_repak(repak):
        for rel in rels:
            subprocess.check_call([repak, "unpack", "-o", extract_dir, "-i", rel, base_pak])
    else:
        v11_unpack_uncompressed(base_pak, extract_dir, only_paths=rels)
    cfg_dir = os.path.join(extract_dir, "SWZeroCompany", "Config")
    if not os.path.isfile(os.path.join(cfg_dir, "DefaultEngine.ini")):
        raise FileNotFoundError(f"Failed to extract DefaultEngine.ini from {base_pak}")
    return cfg_dir


def main():
    ap = argparse.ArgumentParser(description="Build ZZZ_SteamDeck60_P.pak and companion Layer 1 configs (v3.3)")
    ap.add_argument("--repo-root", default=DEFAULT_REPO_ROOT, help="Repository / release root containing Layer1_Pak_And_Config")
    ap.add_argument("--repak", default=shutil.which("repak") or "repak", help="Path to repak binary (Linux or Windows)")
    ap.add_argument("--src-ini", default=None, help="Directory with extracted base DefaultEngine.ini & DefaultVTPools.ini (or parent containing SWZeroCompany/Config)")
    ap.add_argument("--base-pak", default=None, help="Optional base SWZeroCompany-Windows.pak or existing ZZZ_SteamDeck60_P.pak to auto-extract base INIs via repak")
    ap.add_argument("--stage", default=None, help="Optional staging directory (defaults to temporary directory)")
    ap.add_argument("--install-game-dir", default=None, help="Optional game root dir to copy ZZZ_SteamDeck60_P.pak into Content/Paks/~mods")
    ap.add_argument("--install-cfg-dir", default=None, help="Optional Saved/Config/Windows dir to install generated INI files into")
    args = ap.parse_args()

    pak_out_rel = os.path.join(
        args.repo_root,
        "Layer1_Pak_And_Config",
        "GameDir",
        "SWZeroCompany",
        "Content",
        "Paks",
        "~mods",
        "ZZZ_SteamDeck60_P.pak",
    )
    rel_cfg = os.path.join(args.repo_root, "Layer1_Pak_And_Config", "SavedConfig", "Windows")
    os.makedirs(os.path.dirname(pak_out_rel), exist_ok=True)
    os.makedirs(rel_cfg, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="swzc_l1_") as tmp_dir:
        src_cfg = resolve_base_ini(args.src_ini, args.base_pak, args.repak, tmp_dir)
        stage = args.stage if args.stage else os.path.join(tmp_dir, "pak_stage")
        if os.path.exists(stage):
            shutil.rmtree(stage)
        stage_cfg = os.path.join(stage, "SWZeroCompany", "Config")
        os.makedirs(stage_cfg, exist_ok=True)

        # 1. Patch DefaultEngine.ini (Startup-only ReadOnly engine switches)
        with open(os.path.join(src_cfg, "DefaultEngine.ini"), "r", encoding="utf-8") as f:
            de_src = f.read()

        engine_replacements = {
            "r.GenerateMeshDistanceFields=True": "r.GenerateMeshDistanceFields=False",
            "r.GPUCrashDebugging=True": "r.GPUCrashDebugging=False",
            "r.RayTracing=True": "r.RayTracing=False",
            "r.RayTracing.RayTracingProxies.ProjectEnabled=True": "r.RayTracing.RayTracingProxies.ProjectEnabled=False",
            "r.ReflectionMethod=1": "r.ReflectionMethod=0",
            "r.DynamicGlobalIlluminationMethod=1": "r.DynamicGlobalIlluminationMethod=0",
            "r.Shadow.Virtual.Enable=1": "r.Shadow.Virtual.Enable=0",
            "r.DistanceFields.SupportEvenIfHardwareRayTracingSupported=1": "r.DistanceFields.SupportEvenIfHardwareRayTracingSupported=0",
            "r.Nanite.AllowTessellation=1": "r.Nanite.AllowTessellation=0",
            "r.Nanite.Tessellation=1": "r.Nanite.Tessellation=0",
            "r.Nanite.VSMInvalidateOnLODDelta=True": "r.Nanite.VSMInvalidateOnLODDelta=False",
            "r.MegaLights.EnableForProject=True": "r.MegaLights.EnableForProject=False",
            "r.XeFG.OverrideSwapChain=1": "r.XeFG.OverrideSwapChain=0",
            "r.NGX.Enable=1": "r.NGX.Enable=0",
            "r.Streamline.InitializePlugin=1": "r.Streamline.InitializePlugin=0",
            "r.FidelityFX.FSR.Enabled=0": "r.FidelityFX.FSR.Enabled=0",
            "r.Lumen.TranslucencyReflections.FrontLayer.EnableForProject=True": "r.Lumen.TranslucencyReflections.FrontLayer.EnableForProject=False",
            "r.LightFunctionAtlas.SlotResolution=512": "r.LightFunctionAtlas.SlotResolution=128",
            "r.LightFunctionAtlas.Size=2": "r.LightFunctionAtlas.Size=1",
            "r.VT.MaxUploadsPerFrame=32": "r.VT.MaxUploadsPerFrame=4",
            "r.VT.MaxUploadsPerFrame.Streaming=128": "r.VT.MaxUploadsPerFrame.Streaming=16",
            "r.VT.FeedbackFactor=8": "r.VT.FeedbackFactor=16",
            "r.VT.MaxContinuousUpdatesPerFrame=4": "r.VT.MaxContinuousUpdatesPerFrame=1",
            "br.graphics.PerfTelemetryEnabled=1": "br.graphics.PerfTelemetryEnabled=0",
        }

        for old, new in engine_replacements.items():
            if old in de_src:
                de_src = de_src.replace(old, new, 1)
            else:
                assert new in de_src, f"Missing expected line in DefaultEngine.ini: {old}"

        # Ensure native FSR 3.1 FG is never hard-disabled by DefaultEngine.ini
        de_src = re.sub(r"(?m)^r\.FidelityFX\.FI\.Enabled=0\r?\n", "", de_src)
        de_src = re.sub(r"(?m)^r\.AMD\.AntiLag2=0\r?\n", "", de_src)
        if "r.FidelityFX.FI.OverrideSwapChainDX12=1" not in de_src:
            if "r.FidelityFX.FI.OverrideSwapChainDX12=0" in de_src:
                de_src = de_src.replace("r.FidelityFX.FI.OverrideSwapChainDX12=0", "r.FidelityFX.FI.OverrideSwapChainDX12=1", 1)
            else:
                de_src = de_src.replace("r.Streamline.InitializePlugin=0", "r.Streamline.InitializePlugin=0\nr.FidelityFX.FI.OverrideSwapChainDX12=1", 1)

        renderer_extra = """
r.Nanite=0
r.SkinCache.Mode=0
r.SkinCache.DefaultBehavior=0
r.HairStrands.Enable=0
r.Cloth.Enable=0
r.HologramCaptureUseMainNanitePass=0
r.HologramCaptureCopyMainSceneDepthPrePass=1
r.HologramCaptureEnableFastClear=1
r.AllowPointLightCubemapShadows=0
r.EarlyZPass=1
r.PSOPrecaching=1
r.PSOPrecache.ProxyCreationWhenPSOReady=1
r.PSOPrecache.GlobalShaders=1
r.ShaderPipelineCache.BatchTime=4
r.ShaderPipelineCache.BackgroundBatchTime=1
"""
        if "r.HologramCaptureUseMainNanitePass=0" not in de_src:
            de_src = de_src.replace("r.Shadow.Virtual.Enable=0", "r.Shadow.Virtual.Enable=0" + renderer_extra, 1)

        sys_extra = """
Slate.EnableGlobalInvalidation=1
br.graphics.NaniteTelemetryEnabled=0
br.graphics.VTWatermarkTelemetryEnabled=0
"""
        if "br.graphics.VTWatermarkTelemetryEnabled=0" not in de_src:
            de_src = de_src.replace("br.graphics.PerfTelemetryEnabled=0", "br.graphics.PerfTelemetryEnabled=0" + sys_extra, 1)

        with open(os.path.join(stage_cfg, "DefaultEngine.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(de_src)

        # 2. Load canonical 4-tier Steam Deck Scalability.ini (source of truth in SavedConfig/Windows)
        scal_src_path = os.path.join(rel_cfg, "Scalability.ini")
        if os.path.isfile(scal_src_path):
            with open(scal_src_path, "r", encoding="utf-8") as f:
                scal_ini = f.read().strip() + "\n"
        else:
            raise FileNotFoundError(f"Canonical Scalability.ini not found at {scal_src_path}")
        with open(os.path.join(stage_cfg, "DefaultScalability.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(scal_ini)

        # 3. Patch DefaultVTPools.ini so ALL VT pools scale cleanly
        with open(os.path.join(src_cfg, "DefaultVTPools.ini"), "r", encoding="utf-8") as f:
            vt_src = f.read()
        vt_src = vt_src.replace("bAllowSizeScale=False", "bAllowSizeScale=True")
        with open(os.path.join(stage_cfg, "DefaultVTPools.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(vt_src)

        # 4. Pre-init safe engine CVars (scalability-owned CVars live ONLY in Scalability.ini!)
        engine_sys_cvars = [
            "r.VT.UsePerMapPools=1",
            "r.VT.MaxUploadsPerFrame=4",
            "r.VT.MaxTilesProducedPerFrame=4",
            "r.Streaming.LimitPoolSizeToVRAM=1",
            "r.Streaming.Boost=0.8",
            "r.Streaming.AmortizeCPUToGPUCopy=1",
            "r.Streaming.MaxNumTexturesToStreamPerFrame=4",
            "gc.IncrementalBeginDestroyEnabled=1",
            "gc.AllowParallelGC=1",
            "gc.TimeLimit=2.0",
            "gc.NumRetriesBeforeForcingGC=10",
            "gc.MultithreadedDestructionEnabled=1",
            "r.PSOPrecaching=1",
            "r.PSOPrecache.ProxyCreationWhenPSOReady=1",
            "r.PSOPrecache.GlobalShaders=1",
            "r.ShaderPipelineCache.BatchTime=4",
            "r.ShaderPipelineCache.BackgroundBatchTime=1",
            "r.Nanite=0",
            "r.Nanite.Tessellation=0",
            "r.EarlyZPass=1",
            "r.HZBOcclusion=0",
            "r.ParallelShadows=1",
            "r.ParallelBasePass=1",
            "r.ParallelTranslucency=1",
            "r.RHICmdUseParallelAlgorithms=1",
            "r.DynamicGlobalIlluminationMethod=0",
            "r.Lumen.DiffuseIndirect.Allow=0",
            "r.Lumen.TranslucencyVolume.Enable=0",
            "r.ReflectionMethod=0",
            "r.Lumen.Reflections.Allow=0",
            "r.DistanceFieldAO=0",
            "r.SkyLight.RealTimeReflectionCapture=0",
            "r.SkylightIntensityMultiplier=0.72",
            "r.Shadow.Virtual.Enable=0",
            "r.AllowPointLightCubemapShadows=0",
            "r.Shadow.PerObject=0",
            "r.Shadow.CacheWholeSceneShadows=1",
            "r.Shadow.CachedShadowsCastFromMovablePrimitives=0",
            "r.Shadow.WholeSceneShadowCacheMb=32",
            "r.Shadow.CSMCaching=1",
            "r.Shadow.MaxNumPointShadowCacheUpdatesPerFrame=0",
            "r.Shadow.MaxNumSpotShadowCacheUpdatesPerFrame=2",
            "r.CapsuleShadows=1",
            "r.CapsuleShadowsFullResolution=0",
            "r.LightFunctionQuality=1",
            "r.AllowLandscapeShadows=0",
            "r.LightMaxDrawDistanceScale=1.0",
            "r.VolumetricFog=0",
            "r.VolumetricCloud=0",
            "r.Fog=1",
            "r.SkinCache.Mode=0",
            "r.SkinCache.DefaultBehavior=0",
            "r.HairStrands.Enable=0",
            "r.HairStrands.Strands=0",
            "r.Cloth.Enable=0",
            "r.HologramCaptureRenderPass=1",
            "r.HologramCaptureUseMainNanitePass=0",
            "r.HologramCaptureCopyMainSceneDepthPrePass=1",
            "r.HologramCaptureEnableFastClear=1",
            "r.HologramCapture.BloomDownsample=4",
            "r.DetailMode=2",
            "r.SceneColorFormat=3",
            "r.GBufferFormat=1",
            "r.SeparateTranslucency=1",
            "r.SeparateTranslucencyScreenPercentage=100",
            "r.TranslucentLightingVolume=0",
            "r.TranslucencyLightingVolumeDim=16",
            "r.VRS.Enable=0",
            "r.VRS.ContrastAdaptiveShading=0",
            "r.LightShaftQuality=0",
            "r.FidelityFX.FI.OverrideSwapChainDX12=1",
            "r.FidelityFX.FI.AllowAsyncWorkloads=0",
            "br.graphics.IsFSRAllowed=1",
            "br.graphics.IsFSRFGAllowed=1",
            "r.TemporalAA.Upsampling=1",
            "r.TemporalAA.R11G11B10History=1",
            "a.URO.Enable=1",
            "a.URO.ForceAnimRate=0",
            "a.URO.ForceInterpolation=1",
            "a.ParallelAnimEvaluation=1",
            "a.ParallelAnimUpdate=1",
            "a.ParallelAnimInterpolation=1",
            "a.ParallelBlendPhysics=1",
            "a.ParallelGDME=1",
            "p.ClothPhysics=0",
            "Slate.EnableGlobalInvalidation=1",
            "Slate.CopyBackbufferToSlatePostRenderTargets=1",
            "Slate.EnableRetainedRendering=1",
            "Slate.DeferRetainedRenderingRenderThread=1",
            "Slate.EnableFastWidgetPath=1",
            "Slate.BackgroundBlurDownsample=2",
            "br.graphics.PerfTelemetryEnabled=0",
            "br.graphics.NaniteTelemetryEnabled=0",
            "br.graphics.VTWatermarkTelemetryEnabled=0",
        ]

        dp_extra_cvars = [
            "r.Streaming.MaxTempMemoryAllowed=128",
            "r.AllowOcclusionQueries=0",
            "r.UseClusteredDeferredShading=0",
            "r.Tonemapper.Sharpen=0.55",
            "r.Tonemapper.Quality=2",
            "r.Tonemapper.GrainQuantization=0",
            "r.EyeAdaptationQuality=2",
            "r.DepthOfFieldQuality=0",
            "r.MotionBlurQuality=0",
            "r.LensFlareQuality=0",
            "r.SceneColorFringeQuality=0",
            "p.ChaosCloth.Enable=0",
            "a.AnimNode.RigidBody.Enable=0",
            "p.Chaos.Solver.Iterations=1",
        ]

        br_dp_cvars = [
            "br.ObjHiding.LiteMode=1",
            "br.graphics.EnableCutdownObjectHiding=1",
            "br.ObjHiding.ComponentOptimization=1",
            "br.ObjHiding.AllowIntroOutroFlashes=0",
            "br.ObjHiding.InterestRebuildInterval=0.25",
            "br.ObjectHiding.EventDrivenClean=1",
            "br.ObjHiding.SkipFloorFiltering=1",
            "br.Camera.SuspendIdleCoordinators=1",
            "br.camera.enableslowtick=1",
            "br.SignificanceManager.Enabled=1",
            "br.SignificanceManager.GateAttachedWeapons=1",
            "br.SignificanceManager.GateLastRenderedTime=1",
            "br.SignificanceManager.GateMovement=1",
            "br.SignificanceManager.TacticalDistanceDemotion=1",
            "br.npc.Optimizations=1",
            "br.EnableClearJunkAnimInstances=1",
            "br.UI.SkipSortUIInputBindings=1",
            "br.SaveGame.BackgroundSaving=1",
            "br.SaveGame.ParallelizeGathering=1",
            "br.EnableDynamicURO=1",
            "br.AI.SuspendControllerTicks=1",
            "br.UI.IndicatorInvalidationPanels=1",
            "br.portraits.renderDelta=0.1",
            "br.tactical.RagdollTimeout=2.0",
            "br.destruction.DetachedPartPhysicsTimeout=2.0",
        ]

        deck_cvars = [c for c in engine_sys_cvars if c != "r.FidelityFX.FI.AllowAsyncWorkloads=0"] + dp_extra_cvars + br_dp_cvars

        def lod_entry(grp, max_sz, bias=0, max_vt=1024):
            return (
                f'+TextureLODGroups=(Group={grp},LODBias={bias},LODBias_Smaller=-1,LODBias_Smallest=-1,'
                f'LODBias_VT={bias},NumStreamedMips=-1,MipGenSettings=TMGS_SimpleAverage,MinLODSize=1,'
                f'MaxLODSize={max_sz},MaxLODSize_Smaller=-1,MaxLODSize_Smallest=-1,MaxLODSize_VT={max_vt},'
                f'OptionalLODBias=0,OptionalMaxLODSize={max_sz},MinMagFilter="aniso",MipFilter="point",'
                f'MipLoadOptions=AllMips,HighPriorityLoad=False,DuplicateNonOptionalMips=False,'
                f'Downscale=1.000000,DownscaleOptions=SimpleAverage,VirtualTextureTileCountBias=0,'
                f'VirtualTextureTileSizeBias=0,LossyCompressionAmount=TLCA_Default,CookPlatformTilingDisabled=False,MaxAniso=4)'
            )

        tex_lods = [
            # UI stays 100% full native resolution for crystal-clear legibility!
            '+TextureLODGroups=(Group=TEXTUREGROUP_UI,NumStreamedMips=0,MipGenSettings=TMGS_NoMipMaps,TextureCompressionSettings=TC_Default)',
            '+TextureLODGroups=(Group=TEXTUREGROUP_Project01,MipGenSettings=TMGS_NoMipMaps,TextureCompressionSettings=TC_EditorIcon)',
            lod_entry("TEXTUREGROUP_Character", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_CharacterNormalMap", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_CharacterSpecular", 512, 0, 512),
            lod_entry("TEXTUREGROUP_Project13", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project14", 512, 0, 512),
            lod_entry("TEXTUREGROUP_World", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_WorldNormalMap", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_WorldSpecular", 512, 0, 512),
            lod_entry("TEXTUREGROUP_Effects", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project02", 512, 0, 512),
            lod_entry("TEXTUREGROUP_Project03", 2048, 0, 2048),
            lod_entry("TEXTUREGROUP_Project04", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project05", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project06", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project07", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project08", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project09", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project10", 1024, 0, 1024),
            lod_entry("TEXTUREGROUP_Project11", 512, 0, 512),
            lod_entry("TEXTUREGROUP_Project12", 512, 0, 512),
            lod_entry("TEXTUREGROUP_Project15", 512, 0, 512),
        ]

        dp_lines = [
            "[GlobalDefaults DeviceProfile]",
        ] + tex_lods + [
            "",
            "[DeviceProfiles]",
            "+DeviceProfileNameAndTypes=Windows_16GB,Windows",
            "+DeviceProfileNameAndTypes=Windows_12GB,Windows",
            "+DeviceProfileNameAndTypes=Windows_8GB,Windows",
            "+DeviceProfileNameAndTypes=Windows_LowMem,Windows",
            "+DeviceProfileNameAndTypes=Windows_SteamDeck,Windows",
            "",
            "[Windows DeviceProfile]",
            "DeviceType=Windows",
            "BaseProfileName=",
            "bIsVisibleForAssets=True",
            "!CVars=ClearArray",
        ] + tex_lods + ["+CVars=" + c for c in deck_cvars] + [
            "",
            "[Windows_SteamDeck DeviceProfile]",
            "DeviceType=Windows",
            "BaseProfileName=Windows",
            "bIsVisibleForAssets=True",
            "!CVars=ClearArray",
        ] + ["+CVars=" + c for c in deck_cvars] + [""]

        dp_text = "\n".join(dp_lines)
        with open(os.path.join(stage_cfg, "DefaultDeviceProfiles.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(dp_text)

        # Pack into ZZZ_SteamDeck60_P.pak (V11)
        if has_repak(args.repak):
            subprocess.check_call([args.repak, "pack", "--version", "V11", "-m", "../../../", stage, pak_out_rel])
        else:
            v11_pack_uncompressed(stage, "../../../", pak_out_rel)
        if args.install_game_dir:
            game_mods_dir = os.path.join(args.install_game_dir, "SWZeroCompany", "Content", "Paks", "~mods")
            os.makedirs(game_mods_dir, exist_ok=True)
            shutil.copy2(pak_out_rel, os.path.join(game_mods_dir, "ZZZ_SteamDeck60_P.pak"))
        print(f"Built {pak_out_rel} ({os.path.getsize(pak_out_rel):,} bytes)")

        # Write companion Saved/Config/Windows files
        eng_user = ["[/Script/Engine.RendererSettings]"] + [
            "r.GenerateMeshDistanceFields=False",
            "r.GPUCrashDebugging=False",
            "r.RayTracing=False",
            "r.RayTracing.RayTracingProxies.ProjectEnabled=False",
            "r.DynamicGlobalIlluminationMethod=0",
            "r.ReflectionMethod=0",
            "r.Shadow.Virtual.Enable=0",
            "r.Nanite=0",
            "r.Nanite.Tessellation=0",
            "r.EarlyZPass=1",
            "r.MegaLights.EnableForProject=False",
            "r.Lumen.TranslucencyReflections.FrontLayer.EnableForProject=False",
            "r.SkinCache.Mode=0",
            "r.SkinCache.DefaultBehavior=0",
            "r.HairStrands.Enable=0",
            "r.Cloth.Enable=0",
            "r.HologramCaptureRenderPass=1",
            "r.HologramCaptureUseMainNanitePass=0",
            "r.HologramCaptureCopyMainSceneDepthPrePass=1",
            "r.HologramCaptureEnableFastClear=1",
            "r.AllowPointLightCubemapShadows=0",
            "r.LightFunctionAtlas.SlotResolution=128",
            "r.LightFunctionAtlas.Size=1",
            "r.LightShaftQuality=0",
            "r.XeFG.OverrideSwapChain=0",
            "r.NGX.Enable=0",
            "r.Streamline.InitializePlugin=0",
            "r.FidelityFX.FI.OverrideSwapChainDX12=1",
            "r.PSOPrecaching=1",
            "r.PSOPrecache.ProxyCreationWhenPSOReady=1",
            "r.PSOPrecache.GlobalShaders=1",
            "r.ShaderPipelineCache.BatchTime=4",
            "r.ShaderPipelineCache.BackgroundBatchTime=1",
            "",
            "[SystemSettings]",
        ] + engine_sys_cvars + [""]

        eng_text = "\n".join(eng_user)
        targets = [rel_cfg]
        if args.install_cfg_dir:
            os.makedirs(args.install_cfg_dir, exist_ok=True)
            targets.append(args.install_cfg_dir)
        for target_dir in targets:
            with open(os.path.join(target_dir, "Engine.ini"), "w", encoding="utf-8", newline="\n") as f:
                f.write(eng_text)
            with open(os.path.join(target_dir, "DeviceProfiles.ini"), "w", encoding="utf-8", newline="\n") as f:
                f.write(dp_text)
            with open(os.path.join(target_dir, "Scalability.ini"), "w", encoding="utf-8", newline="\n") as f:
                f.write(scal_ini)

        # Default GameUserSettings.ini template (Upscaler Type, Quality, Resolution %, FrameGeneration remain unlocked in Options!)
        gus_path = os.path.join(rel_cfg, "GameUserSettings.ini")
        if os.path.isfile(gus_path):
            with open(gus_path, "r", encoding="utf-8") as f:
                gus = f.read()
            for sg_k in (
                "sg.ViewDistanceQuality", "sg.AntiAliasingQuality", "sg.ShadowQuality",
                "sg.GlobalIlluminationQuality", "sg.ReflectionQuality", "sg.PostProcessQuality",
                "sg.TextureQuality", "sg.EffectsQuality", "sg.FoliageQuality",
                "sg.ShadingQuality", "sg.LandscapeQuality",
            ):
                gus = re.sub(rf"(?m)^{re.escape(sg_k)}=.*$", f"{sg_k}=1", gus)
            gus = re.sub(r"bNaniteEnabled=.*", "bNaniteEnabled=False", gus)
            gus = re.sub(r"bObjectHidingLiteMode=.*", "bObjectHidingLiteMode=True", gus)
            gus = re.sub(r"bUserDynResEnabled=.*", "bUserDynResEnabled=False", gus)
            gus = re.sub(r"bUseDynamicResolution=.*", "bUseDynamicResolution=False", gus)
            gus = re.sub(r"TargetFrameRate=.*", "TargetFrameRate=45.000000", gus)
            gus = re.sub(r"bMotionBlurEnabled=.*", "bMotionBlurEnabled=False", gus)
            gus = re.sub(r"bFilmGrainEnabled=.*", "bFilmGrainEnabled=False", gus)
            gus = re.sub(r"bChromaticAberrationEnabled=.*", "bChromaticAberrationEnabled=False", gus)
            gus = re.sub(r"bHDROutputEnabled=.*", "bHDROutputEnabled=False", gus)
            gus = re.sub(r"bUseHDRDisplayOutput=.*", "bUseHDRDisplayOutput=False", gus)
            gus = re.sub(r"UpscaleType=TAAU\b", "UpscaleType=TAA", gus)
            gus = re.sub(r"ResolutionPercentage=.*", "ResolutionPercentage=100.000000", gus)
            gus = re.sub(r"MinResolutionPercentage=.*", "MinResolutionPercentage=50.000000", gus)
            for k, v in (
                ("bHasDoneAutoDetect", "True"),
                ("bHasEverStartedGame", "True"),
                ("bHasAcceptedEULA", "True"),
                ("bHasCompletedOOBE", "True"),
                ("Version", "5"),
            ):
                if re.search(rf"(?m)^{re.escape(k)}=", gus):
                    gus = re.sub(rf"(?m)^{re.escape(k)}=.*", f"{k}={v}", gus)
                else:
                    gus = gus.replace(
                        "[/Script/BitReactorCore.BitReactorUserSettingsLocal]\n",
                        f"[/Script/BitReactorCore.BitReactorUserSettingsLocal]\n{k}={v}\n",
                        1,
                    )
            gus = re.sub(r"FrameGeneration=.*", "FrameGeneration=Off", gus)
            gus = re.sub(r"bCanApplyFrameGeneration=.*", "bCanApplyFrameGeneration=True", gus)
            with open(gus_path, "w", encoding="utf-8", newline="\n") as f:
                f.write(gus)
            if args.install_cfg_dir:
                shutil.copy2(gus_path, os.path.join(args.install_cfg_dir, "GameUserSettings.ini"))

        print(f"Updated Layer 1 v3.3 configs in {rel_cfg}")


if __name__ == "__main__":
    main()
