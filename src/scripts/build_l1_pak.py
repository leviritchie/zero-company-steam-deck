#!/usr/bin/env python3
"""
Cross-platform (SteamOS/Linux & Windows) builder for Layer 1:
  - ZZZ_SteamDeck60_P.pak (V11)
  - Companion Saved/Config/Windows/{Engine,DeviceProfiles,Scalability,GameUserSettings}.ini

By default writes outputs into the repository's Layer1_Pak_And_Config directory.
Supply --src-ini (extracted SWZeroCompany/Config containing DefaultEngine.ini &
DefaultVTPools.ini) or --base-pak (e.g. SWZeroCompany-Windows.pak or an existing
ZZZ_SteamDeck60_P.pak to auto-extract those two base INIs via repak).
"""
import argparse
import os
import re
import shutil
import subprocess
import tempfile

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))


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
    for rel in ("SWZeroCompany/Config/DefaultEngine.ini", "SWZeroCompany/Config/DefaultVTPools.ini"):
        subprocess.check_call([repak, "unpack", "-o", extract_dir, "-i", rel, base_pak])
    cfg_dir = os.path.join(extract_dir, "SWZeroCompany", "Config")
    if not os.path.isfile(os.path.join(cfg_dir, "DefaultEngine.ini")):
        raise FileNotFoundError(f"Failed to extract DefaultEngine.ini from {base_pak}")
    return cfg_dir


def main():
    ap = argparse.ArgumentParser(description="Build ZZZ_SteamDeck60_P.pak and companion Layer 1 configs (v3.2)")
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
            "r.FidelityFX.FI.Enabled=0": "r.FidelityFX.FI.Enabled=0",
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
            assert old in de_src, f"Missing expected line in DefaultEngine.ini: {old}"
            de_src = de_src.replace(old, new, 1)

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
        de_src = de_src.replace("r.Shadow.Virtual.Enable=0", "r.Shadow.Virtual.Enable=0" + renderer_extra, 1)

        sys_extra = """
Slate.EnableGlobalInvalidation=1
br.graphics.NaniteTelemetryEnabled=0
br.graphics.VTWatermarkTelemetryEnabled=0
"""
        de_src = de_src.replace("br.graphics.PerfTelemetryEnabled=0", "br.graphics.PerfTelemetryEnabled=0" + sys_extra, 1)

        with open(os.path.join(stage_cfg, "DefaultEngine.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(de_src)

        # 2. Patch DefaultScalability.ini
        scal_ini = """
[TextureQuality@0]
r.Streaming.PoolSize=768
r.Streaming.MaxTempMemoryAllowed=128
r.Streaming.MipBias=0
r.VT.PoolSizeScale=0.35
r.MaxAnisotropy=4
r.VT.MaxAnisotropy=4

[TextureQuality@1]
r.Streaming.PoolSize=768
r.Streaming.MipBias=1
r.VT.PoolSizeScale=0.4
r.MaxAnisotropy=4
r.VT.MaxAnisotropy=4

[TextureQuality@2]
r.Streaming.PoolSize=1280
r.VT.PoolSizeScale=0.7

[TextureQuality@3]
r.Streaming.PoolSize=2048
r.VT.PoolSizeScale=1.0

[AntiAliasingQuality@0]
r.TSR.16BitVALU.AMD=1
r.TSR.History.R11G11B10=1
r.TSR.History.ScreenPercentage=100
r.TSR.History.UpdateQuality=0
r.TSR.ShadingRejection.Flickering=0
r.TSR.RejectionAntiAliasingQuality=0
r.TSR.ReprojectionField=0
r.TSR.Resurrection=0

[ViewDistanceQuality@0]
r.SkeletalMeshLODBias=1
r.SkeletalMeshLODRadiusScale=0.45
r.StaticMeshLODDistanceScale=3.0
r.ViewDistanceScale=0.55
r.LandscapeLODDistributionScale=0.35
r.MinScreenRadiusForDepthPrepass=0.06
r.MinScreenRadiusForLights=0.03
r.HZBOcclusion=0
foliage.LODDistanceScale=0.4

[ViewDistanceQuality@1]
r.SkeletalMeshLODBias=1
r.SkeletalMeshLODRadiusScale=0.65
r.StaticMeshLODDistanceScale=2.0
r.ViewDistanceScale=0.7

[ShadowQuality@0]
r.Shadow.Virtual.Enable=0
r.AllowPointLightCubemapShadows=0
r.Shadow.PerObject=0
r.Shadow.CacheWholeSceneShadows=1
r.Shadow.CachedShadowsCastFromMovablePrimitives=0
r.Shadow.WholeSceneShadowCacheMb=32
r.Shadow.CSMCaching=1
r.Shadow.MaxNumPointShadowCacheUpdatesPerFrame=0
r.Shadow.MaxNumSpotShadowCacheUpdatesPerFrame=2
r.Shadow.CSM.MaxCascades=1
r.Shadow.MaxResolution=256
r.Shadow.MaxCSMResolution=512
r.Shadow.RadiusThreshold=0.045
r.Shadow.DistanceScale=0.45
r.Shadow.CSM.TransitionScale=0.25
r.LightFunctionQuality=1
r.LightMaxDrawDistanceScale=1.0
r.AllowLandscapeShadows=0
r.VolumetricFog=0
r.VolumetricCloud=0
r.DistanceFieldShadowing=0
r.CapsuleShadows=1
r.CapsuleShadowsFullResolution=0

[GlobalIlluminationQuality@0]
r.DynamicGlobalIlluminationMethod=0
r.Lumen.DiffuseIndirect.Allow=0
r.Lumen.TranslucencyVolume.Enable=0
r.DistanceFieldAO=0
r.SkylightIntensityMultiplier=0.72
r.AOQuality=0

[ReflectionQuality@0]
r.ReflectionMethod=0
r.Lumen.Reflections.Allow=0
r.SSR.Quality=0
r.SkyLight.RealTimeReflectionCapture=0

[PostProcessQuality@0]
r.MotionBlurQuality=0
r.DepthOfFieldQuality=0
r.LensFlareQuality=0
r.SceneColorFringeQuality=0
r.Tonemapper.GrainQuantization=0
r.Tonemapper.Quality=2
r.Tonemapper.Sharpen=0.55
r.EyeAdaptationQuality=2
r.BloomQuality=1
r.Bloom.ScreenPercentage=25.0
r.AmbientOcclusionLevels=1
r.AmbientOcclusionMaxQuality=25
r.AmbientOcclusion.Denoiser=0
r.AmbientOcclusionRadiusScale=1.2
r.AmbientOcclusionStaticFraction=0
r.TemporalAA.Upsampling=1
r.TemporalAA.R11G11B10History=1
r.TemporalAA.Quality=1
r.RenderTargetPoolMin=150

[EffectsQuality@0]
r.TranslucentLightingVolume=0
r.TranslucencyLightingVolumeDim=16
r.RefractionQuality=0
r.SceneColorFormat=3
r.GBufferFormat=1
r.SeparateTranslucency=1
r.SeparateTranslucencyScreenPercentage=100
r.DetailMode=1
r.TranslucencyVolumeBlur=0
r.EmitterSpawnRateScale=0.35
r.ParticleLightQuality=0
fx.Niagara.QualityLevel=0
r.HeterogeneousVolumes=0
r.Decal.FadeScreenSizeMult=2.0
r.Decal.StencilSizeThreshold=0.03
r.SkyAtmosphere.AerialPerspectiveLUT.FastApplyOnOpaque=1
r.SkyAtmosphere.FastSkyLUT=1
r.SkyAtmosphere.FastSkyLUT.SampleCountMax=8.0
r.SkyAtmosphere.SampleCountMax=8.0
r.SkyAtmosphere.TransmittanceLUT.UseSmallFormat=1

[ShadingQuality@0]
r.MaterialQualityLevel=0
r.SSS.Scale=1
r.SSS.SampleSet=0
r.SSS.Quality=0
r.SSS.HalfRes=1
r.HairStrands.Enable=0
r.HairStrands.Strands=0
r.AnisotropicMaterials=0

[FoliageQuality@0]
foliage.DensityScale=0.2
foliage.MinimumScreenSize=0.06
grass.DensityScale=0.05
"""
        with open(os.path.join(stage_cfg, "DefaultScalability.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(scal_ini.strip() + "\n")

        # 3. Patch DefaultVTPools.ini so ALL VT pools scale cleanly
        with open(os.path.join(src_cfg, "DefaultVTPools.ini"), "r", encoding="utf-8") as f:
            vt_src = f.read()
        vt_src = vt_src.replace("bAllowSizeScale=False", "bAllowSizeScale=True")
        with open(os.path.join(stage_cfg, "DefaultVTPools.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(vt_src)

        # 4. Pre-init safe engine CVars vs Post-init BitReactor DeviceProfile CVars
        engine_sys_cvars = [
            "r.VT.UsePerMapPools=1",
            "r.VT.PoolSizeScale=0.35",
            "r.VT.MaxUploadsPerFrame=4",
            "r.VT.MaxTilesProducedPerFrame=4",
            "r.Streaming.PoolSize=768",
            "r.Streaming.MaxTempMemoryAllowed=128",
            "r.Streaming.MipBias=0",
            "r.Streaming.LimitPoolSizeToVRAM=1",
            "r.Streaming.Boost=0.8",
            "r.Streaming.AmortizeCPUToGPUCopy=1",
            "r.Streaming.MaxNumTexturesToStreamPerFrame=4",
            "r.MaxAnisotropy=4",
            "r.VT.MaxAnisotropy=4",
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
            "r.SSR.Quality=0",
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
            "r.Shadow.CSM.MaxCascades=1",
            "r.Shadow.MaxResolution=256",
            "r.Shadow.MaxCSMResolution=512",
            "r.Shadow.DistanceScale=0.45",
            "r.Shadow.RadiusThreshold=0.045",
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
            "r.MaterialQualityLevel=0",
            "r.SSS.Scale=1",
            "r.SSS.SampleSet=0",
            "r.SSS.Quality=0",
            "r.SSS.HalfRes=1",
            "r.DetailMode=1",
            "r.SceneColorFormat=3",
            "r.GBufferFormat=1",
            "r.SeparateTranslucency=1",
            "r.SeparateTranslucencyScreenPercentage=100",
            "r.TranslucentLightingVolume=0",
            "r.TranslucencyLightingVolumeDim=16",
            "r.VRS.Enable=0",
            "r.VRS.ContrastAdaptiveShading=0",
            "r.LightShaftQuality=0",
            "r.FidelityFX.FI.Enabled=0",
            "r.AMD.AntiLag2=0",
            "r.Tonemapper.Sharpen=0.55",
            "r.Tonemapper.Quality=2",
            "r.Tonemapper.GrainQuantization=0",
            "r.EyeAdaptationQuality=2",
            "r.BloomQuality=1",
            "r.Bloom.ScreenPercentage=25.0",
            "r.DepthOfFieldQuality=0",
            "r.MotionBlurQuality=0",
            "r.LensFlareQuality=0",
            "r.SceneColorFringeQuality=0",
            "r.AmbientOcclusionLevels=1",
            "r.AmbientOcclusionMaxQuality=25",
            "r.AmbientOcclusion.Denoiser=0",
            "r.AmbientOcclusionRadiusScale=1.2",
            "r.AmbientOcclusionStaticFraction=0",
            "r.TemporalAA.Upsampling=1",
            "r.TemporalAA.R11G11B10History=1",
            "r.TemporalAA.Quality=1",
            "r.Decal.FadeScreenSizeMult=2.0",
            "r.Decal.StencilSizeThreshold=0.03",
            "r.MinScreenRadiusForDepthPrepass=0.06",
            "r.MinScreenRadiusForLights=0.03",
            "r.SkeletalMeshLODBias=1",
            "r.SkeletalMeshLODRadiusScale=0.45",
            "r.StaticMeshLODDistanceScale=3.0",
            "r.ViewDistanceScale=0.55",
            "r.LandscapeLODDistributionScale=0.3",
            "foliage.DensityScale=0.2",
            "foliage.MinimumScreenSize=0.06",
            "grass.DensityScale=0.05",
            "foliage.LODDistanceScale=0.4",
            "fx.Niagara.QualityLevel=0",
            "r.EmitterSpawnRateScale=0.35",
            "r.ParticleLightQuality=0",
            "a.URO.Enable=1",
            "a.URO.ForceAnimRate=3",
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

        deck_cvars = engine_sys_cvars + br_dp_cvars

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
        ] + tex_lods + ["+CVars=" + c for c in deck_cvars] + [
            "",
            "[Windows_SteamDeck DeviceProfile]",
            "DeviceType=Windows",
            "BaseProfileName=Windows",
            "bIsVisibleForAssets=True",
        ] + ["+CVars=" + c for c in deck_cvars] + [""]

        dp_text = "\n".join(dp_lines)
        with open(os.path.join(stage_cfg, "DefaultDeviceProfiles.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(dp_text)

        # Pack into ZZZ_SteamDeck60_P.pak (V11)
        subprocess.check_call([args.repak, "pack", "--version", "V11", "-m", "../../../", stage, pak_out_rel])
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
            "r.FidelityFX.FI.OverrideSwapChainDX12=0",
            "r.FidelityFX.FI.Enabled=0",
            "r.AMD.AntiLag2=0",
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
                f.write(scal_ini.strip() + "\n")

        # Default GameUserSettings.ini template (Upscaler Type, Quality, Resolution % remain unlocked in Options!)
        gus_path = os.path.join(rel_cfg, "GameUserSettings.ini")
        if os.path.isfile(gus_path):
            with open(gus_path, "r", encoding="utf-8") as f:
                gus = f.read()
            gus = re.sub(r"bNaniteEnabled=.*", "bNaniteEnabled=False", gus)
            gus = re.sub(r"bObjectHidingLiteMode=.*", "bObjectHidingLiteMode=True", gus)
            gus = re.sub(r"TargetFrameRate=.*", "TargetFrameRate=45.000000", gus)
            gus = re.sub(r"bMotionBlurEnabled=.*", "bMotionBlurEnabled=False", gus)
            gus = re.sub(r"bFilmGrainEnabled=.*", "bFilmGrainEnabled=False", gus)
            gus = re.sub(r"bChromaticAberrationEnabled=.*", "bChromaticAberrationEnabled=False", gus)
            gus = re.sub(r"bHDROutputEnabled=.*", "bHDROutputEnabled=False", gus)
            gus = re.sub(r"bUseHDRDisplayOutput=.*", "bUseHDRDisplayOutput=False", gus)
            gus = re.sub(r"UpscaleType=TAAU\b", "UpscaleType=TAA", gus)
            gus = re.sub(r"ResolutionPercentage=.*", "ResolutionPercentage=75.000000", gus)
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
            gus = re.sub(r"bCanApplyFrameGeneration=.*", "bCanApplyFrameGeneration=Off", gus)
            with open(gus_path, "w", encoding="utf-8", newline="\n") as f:
                f.write(gus)
            if args.install_cfg_dir:
                shutil.copy2(gus_path, os.path.join(args.install_cfg_dir, "GameUserSettings.ini"))

        print(f"Updated Layer 1 v3.2 configs in {rel_cfg}")


if __name__ == "__main__":
    main()
