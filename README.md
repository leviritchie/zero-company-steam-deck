# Star Wars: Zero Company — Steam Deck OLED Optimization Mod (v3.2)

Optimizes **Star Wars: Zero Company** (UE 5.6.1, Steam AppID `2075800`, Build `26445778`) with a **UE4SS-free, zero-dependency native C++20 engine overhaul (`version.dll`)** targeting **real Steam Deck OLED 15W TDP bottlenecks** — Zen 2 Game-thread overhead, RDNA 2 FSR compute tax, draw-call submission, and shadow casting — while preserving visual identity and **unlocking in-game upscaling options** (**FSR / XeSS / TSR / TAA**, quality preset, and resolution scale in the normal Options menu).

> **Note:** `v3.2` completely replaces UE4SS (`dwmapi.dll`) and `SWZC_DeckOptimizer` Lua with a single native C++20 `version.dll`. Running `install.sh` upgrades cleanly in place and removes legacy `v1.x`/`v2.0` files automatically.

---

## What's New in v3.2 (Real Steam Deck OLED Hardware-Profiled Release)

Live profiling directly on a **Steam Deck OLED (SteamOS 3.9.6, 15W TDP, Proton 11.0, `DISABLE_LSFGVK=1`)** uncovered two critical findings that `v3.2` directly targets:

- **AMD FSR compute tax on RDNA 2:** `amd_fidelityfx_upscaler_dx12.dll` costs **`~3.4 ms` GPU + `~13%` CPU** and pins GPU SCLK to `1528 MHz`, starving Zen 2 down to `1995 MHz`. Switching to **`TAA` (`r.TemporalAA.Upsampling=1`)** lifted locked-camera FPS from **`46.1 → 54.6 FPS`** at `100%` (`1280×800`) and **`55.0 → 66.2 FPS`** at `67%` (`858×536`), letting Zen 2 boost to `3340 MHz` while keeping GPU at `1052 MHz`.
- **Recommended in-game setting on Steam Deck OLED:** **TAA** at **`67–75%`** resolution scale (all upscalers — FSR / XeSS / TSR / TAA — remain fully unlocked in the Options menu).

### `v3.2` Upgrades
1. **Native `FTickTaskManager` Cooldowns (`version.dll`):**
   - Applies tick intervals natively via `UActorComponent::SetComponentTickIntervalAndCooldown` and `SetComponentTickEnabled` (`natCd=3,294`), eliminating TaskGraph and SRWLOCK churn on skipped frames.
2. **Dynamic Idle-Unit `CharacterMovementComponent` Gating (`version.dll`):**
   - Throttles stationary units (`Velocity == 0 && Acceleration == 0`) to `10 Hz` with `dt` accumulation and flushes immediately when movement begins (kill-switch: `SWZC_NO_IDLEMOVE=1`).
3. **Steam-Deck-Calibrated Tick & Blueprint Intervals:**
   - Tuned intervals for `C_CameraComposerCoordinator`, `BP_ObjectHidingComponent`, `ABrunoWorldSpaceCursor`, `Char_Enemy_`, `WBP_UnitFlag_v2`, `WBP_OverallUILayout`, `BR_PreAnimUpdate`, and `BP_TacticalRegionBox`.
4. **Proven RDNA 2 / 15W TDP GPU Tuning (Visual Identity Preserved):**
   - `r.Shadow.CachedShadowsCastFromMovablePrimitives=0` (cuts shadowed primitives by ~41% while preserving grounded character, cover, and building shadows).
   - `r.AmbientOcclusionMaxQuality=25` + `r.AmbientOcclusion.Denoiser=0`, `r.Bloom.ScreenPercentage=25`, `r.ViewDistanceScale=0.55`, `r.SkeletalMeshLODBias=1` + `r.SkeletalMeshLODRadiusScale=0.45`, `a.URO.ForceAnimRate=3`.
   - Fast `TAAU` defaults (`r.TemporalAA.Upsampling=1`, `r.TemporalAA.R11G11B10History=1`, `r.TemporalAA.Quality=1`).
5. **Stale `WindowsEngine.ini` Cleanup in Installers:**
   - Case-insensitively archives/removes stale `WindowsEngine.ini` files under **both** `Engine/Config` and `SWZeroCompany/Config`, which previously locked `r.ScreenPercentage` at `SetBySystemSettingsIni` and silently blocked Options-menu upscaling toggles.

### Core Architecture (from `v3.0` / `v3.1`)
- **UE4SS-free native C++20 `version.dll`:** Zero Lua/UE4SS overhead, no `dwmapi=n,b` needed.
- **Expanded spatial ISM batching (`48m` cells + `OverrideMaterials` + plain `StaticMeshActor` `Movable`):** Saves `780` draws on `SK_Brentaal_010` and `1,602` draws on `SK_Serolonis_010` (automatically skips `HUB_Root`).
- **2,274 offline decimated meshes (`ZZZ_SteamDeckV3_Meshes_P.{pak,utoc,ucas}`):** Source triangles cut `7.10M → 1.65M` (`-76.8%`).
- **Two-tier small-prop shadow pruning:** Strips `CastShadow` on small clutter (`Bounds.SphereRadius < 220 cm`) while preserving grounded shadows on all characters, droids, weapons, cover, doors, vehicles, buildings, and crates.
- **Native `ProcessLocalScriptFunction` Blueprint/UMG governor + in-DLL telemetry:** Logs `fps`, `avgMs`, `p99Ms`, `natCd`, and `bpSkip` every 15 seconds to `SWZC_DeckNative.log`.

---

## Install / Update on Steam Deck (1 Command)

1. **Launch *Star Wars: Zero Company* once** on your Steam Deck to the main menu, then quit (creates Proton prefix `compatdata/2075800`).
2. Switch to **Desktop Mode** (`STEAM` → **Power** → **Switch to Desktop**), open **Konsole**, and pick **Option A** (with 2× Vulkan Frame Gen) or **Option B** (native/upscaled only, no Lossless Scaling required):

### Option A — With Vulkan Frame Gen (`lsfg-vk 2×`, Recommended for Steam Deck OLED 90 Hz)
- Prerequisite: Install **Lossless Scaling** on Steam → **Properties → Betas** → select **`lsfg-vk`**.
- Run in **Konsole**:
  ```bash
  curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash
  ```
- In Gaming Mode → **Star Wars: Zero Company → Properties → General → Launch Options**, set:
  ```text
  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ENABLE_GAMESCOPE_WSI=0 DXVK_HDR=0 %command%
  ```
  *(Note: `dwmapi=n,b` from v1.x/v2.0 is no longer needed! Insert `DISABLE_LSFGVK=1` in ALL CAPS anywhere before `%command%` to toggle frame gen off.)*
- **SteamOS Quick Access (`...`):** **Frame Limit** → **90 FPS / Disable**, **TDP Limit** Off, **Scaling Filter** `Linear`.

### Option B — No Frame Gen (No Lossless Scaling Required)
- Run in **Konsole**:
  ```bash
  curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_no_framegen.sh | bash
  ```
- In Gaming Mode → **Star Wars: Zero Company → Properties → General → Launch Options**, set:
  ```text
  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl %command%
  ```

*(For non-standard Steam library paths, append `| bash -s -- "/path/to/Star Wars Zero Company"`.)*

---

## Uninstall (1 Command)

```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/uninstall.sh | bash
```
Then clear `WINEDLLOVERRIDES` / `RADV_PERFTEST` / `ENABLE_GAMESCOPE_WSI` / `DXVK_HDR` from Steam Launch Options.

---

## Windows / Windows Handhelds Install

Download `SWZeroCompany_SteamDeck60.zip` from [Releases](https://github.com/leviritchie/zero-company-steam-deck/releases/latest), extract it, and run:
```powershell
powershell -ExecutionPolicy Bypass -File .\install_windows.ps1 -GameDir "C:\Program Files (x86)\Steam\steamapps\common\Star Wars Zero Company"
```
To uninstall:
```powershell
powershell -ExecutionPolicy Bypass -File .\uninstall_windows.ps1 -GameDir "<path>" -RemoveUE4SS
```

---

## 1. Real Steam Deck OLED Hardware Telemetry (`v3.1` Baseline Profiling)

Measured directly on **Steam Deck OLED (Galileo, SteamOS 3.9.6, 15W TDP, Proton 11.0, `DISABLE_LSFGVK=1`)** on `SK_Brentaal_010_Root` with no frame gen — this profiling motivated `v3.2`:

| Setting (`SK_Brentaal_010_Root`) | Render Res | Camera | 15s FPS | avgMs | p99Ms | `stat unit` Game / GPU | GPU Busy / SCLK | CPU % / MHz |
|---|---|---|---:|---:|---:|---|---|---|
| `100%` + FSR ON | `1280×800` | Full tactical | 45.4 | 22.03 | 31.60 | 17.97 / 20.98 ms | 99.4% @ 1392 MHz | 75.7% @ 2619 MHz |
| `67%` + FSR ON | `858×536` | Full tactical | 55.0 | 18.18 | 23.18 | 18.60 / 17.43 ms | 92.8% @ 1138 MHz | 78.2% @ 3120 MHz |
| `100%` + FSR ON | `1280×800` | Locked cam | 46.1 | 21.71 | 31.67 | 17.71 / 22.61 ms | 96.4% @ 1528 MHz | 65.3% @ 1995 MHz |
| `100%` + **TAA** (FSR OFF) | `1280×800` | Locked cam | **54.6** | **18.32** | **24.01** | 16.51 / 19.47 ms | 95.1% @ 1448 MHz | 65.9% @ 2376 MHz |
| `67%` + **TAA** (FSR OFF) | `858×536` | Locked cam | **66.2** | **15.11** | **19.39** | 15.49 / 14.26 ms | 92.7% @ 1052 MHz | 65.4% @ 3340 MHz |
| `50%` + **TAA** (FSR OFF) | `640×400` | Locked cam | **67.6** | **14.79** | **18.39** | 16.19 / 12.50 ms | 71.6% @ 943 MHz | 65.3% @ 3494 MHz |

*Real Steam Deck OLED `v3.2` full-tactical-view re-profiling is next.*

---

## 2. Local Desktop Regression & Directional CPU-Delta Check (`v3.1` vs `v3.2`)

Measured on **i5-11600K pinned to `4c/8t`** + **RTX 5070 Ti** at `100%` native `1280×800` + TAA. These numbers validate **crash safety, hook offsets, visual integrity, and directional Game-thread CPU deltas — NOT literal Steam Deck FPS**:

| Scene / Metric (`100%` Native `1280×800`) | v3.1 | v3.2 | Delta |
|---|---:|---:|---:|
| **`SK_Brentaal_010` — Pan FPS (4c/8t)** | 93.9 | **108.0** | **+15.0%** |
| **`SK_Brentaal_010` — Pan `1%` / `0.1%` Low / Max** | 57.6 / 47.0 / 21.28 ms | **72.5 / 60.3 / 16.60 ms** | **+25.9% / +28.3% / -22.0%** |
| **`SK_Brentaal_010` — Pan CPU (`PresentMon`)** | 10.21 ms | **8.79 ms** | **-13.9%** |
| **`SK_Brentaal_010` — Still `stat unit` Draws / Prims** | 2,063 / 696.8K | **1,737 / 388.9K** | **-15.8% / -44.2%** |
| **`SK_Brentaal_010` — Still `stat unit` Game** | 8.25 ms | **7.51 ms** | **-9.0%** |
| **`SK_Serolonis_010` — Pan FPS (4c/8t)** | 104.3 | **119.2** | **+14.3%** |
| **`SK_Serolonis_010` — Pan `1%` / `0.1%` Low / Max** | 67.3 / 54.6 / 18.32 ms | **80.5 / 69.4 / 14.41 ms** | **+19.6% / +27.1% / -21.3%** |
| **`SK_Serolonis_010` — Pan CPU (`PresentMon`)** | 9.16 ms | **7.76 ms** | **-15.3%** |
| **`HUB_Root` — Still `stat unit` Draws / Prims** | 746 / 488.8K | **668 / 354.3K** | **-10.5% / -27.5%** |

---

## Verifying v3.2 Loaded

Check `<game dir>/SWZeroCompany/Binaries/Win64/SWZC_DeckNative.log`:
```text
[SWZC_DeckNative v3.2] UE4SS-FREE engine optimizer loaded (... noIdleMove=0)
[HOOKS] TickGov(Comp=1 Actor=1) BpGov=1(ue4ss=0) WorldTick=1
[PROPS] ... cmcVel=208 cmcAcc=808
[OPT Pass1 MISSION] ... smShPrune=128 ... ism=871 comps->91 buckets (-780 draws!)
[STATS] fps=... avgMs=... p99Ms=... ticksSkipped=... natCd=3294 bpSkip=...
```
