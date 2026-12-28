# Star Wars: Zero Company — Steam Deck OLED Optimization Mod (v3.1)

Optimizes **Star Wars: Zero Company** (UE 5.6.1, Steam AppID `2075800`, Build `26445778`) with a **UE4SS-free, zero-dependency native C++20 engine overhaul (`version.dll`)** targeting **resolution-independent CPU, draw-call, and shadow-pass bottlenecks**, while preserving visual identity and **unlocking in-game upscaling options** (**FSR / XeSS / TSR / TAA**, quality preset, and resolution scale in the normal Options menu).

> **Note:** `v3.1` completely replaces UE4SS (`dwmapi.dll`) and `SWZC_DeckOptimizer` Lua with a single native C++20 `version.dll`. Running `install.sh` upgrades cleanly in place and removes legacy `v1.x`/`v2.0` files automatically.

---

## What's New in v3.1 (Resolution-Independent Overhaul)

Real Steam Deck telemetry on `SK_Brentaal_010` showed that dropping FSR all the way to `33.3%` (`427×267`) barely moved FPS because the game was bound by **draw-call submission, shadow casting, and Blueprint/UMG CPU overhead** rather than pixel shaders. `v3.1` attacks all four directly:

1. **Expanded Spatial ISM Batching (`48m` cells + `OverrideMaterials` + plain `StaticMeshActor` `Movable`):**
   - Copies per-component `OverrideMaterials` (up to 8 slots, FNV-1a hashed) onto batched `UInstancedStaticMeshComponent`s and safely batches static plain `StaticMeshActor`s marked `Movable` (zero Blueprint/door/destructible risk).
   - **`SK_Brentaal_010`:** `80 → 780` ISM draws saved (**~10× more!**), cutting total live `stat unit` draws **`3,498 → 2,063` (`-41.0%`)** and prims **`1,516.7K → 696.8K` (`-54.1%`)**!
   - **`SK_Serolonis_010`:** `955 → 1,602` ISM draws saved (**+67.7%!**), total live draws **`4,752 → 4,181`**.
   - Automatically skips `HUB_Root` (already capped at 120 Hz, `746` draws).
2. **Two-Tier Visual-Identity-Preserving Small-Prop Shadow Pruning:**
   - Strips `CastShadow` on small environment clutter (`Bounds.SphereRadius < 220 cm`) **before** ISM bucketing so clutter batches into `castShadow=0` buckets (`129` Brentaal, `229` Serolonis, `1,998` HUB).
   - Strictly **preserves crisp grounded shadows** on ALL characters, droids, weapons, cover, doors, vehicles, buildings, walls, pillars, roofs, and crates.
3. **Native `ProcessLocalScriptFunction` Blueprint/UMG Tick Governor + Parallel Anim:**
   - Throttles hot Blueprint/UMG functions (`SM_UnitReaction`, `SM_UnitStance`, `WBP_UnitFlag_v2`, `WBP_UnitNotifications`, `WBP_HazardFlag`, `WBP_RadialPanel`, decal update ticks) in pure C++ (`531K+` BP calls skipped alongside `2.89M+` component/actor ticks!).
   - Enables `a.ParallelAnim*`, `a.URO.ForceAnimRate=2`, `a.URO.ForceInterpolation=1`, `r.TranslucentLightingVolume=0`, and tighter CSM caching (`512`, `0.45`, `0.045`).
4. **In-DLL Real-Time Telemetry + `MinResolutionPercentage` Cleanup:**
   - Logs measured `fps`, `avgMs`, `p99Ms`, and `bpSkip` every 15 seconds to `SWZC_DeckNative.log` so you can measure exact Steam Deck impact cleanly.
   - Resets legacy `MinResolutionPercentage=100` to `50` in `GameUserSettings.ini` while keeping your chosen `UpscaleType`, `UpscaleQuality`, and `ResolutionPercentage`.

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
  *(Note: `dwmapi=n,b` from v1.x/v2.0 is no longer needed! Prepend or insert `DISABLE_LSFGVK=1` before `%command%` anytime to toggle frame gen off.)*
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

## Verified Head-to-Head Benchmarks: v3.0 vs v3.1 (100% Native `1280×800`, `4c/8t` Pinned)

Measured on **i5-11600K pinned to `4c/8t`** + **RTX 5070 Ti** at `1280×800` windowed (these measure **CPU / draw-call / relative deltas** — NOT literal Steam Deck FPS):

| Scene / Metric (`100%` Native `1280×800`) | v3.0 | v3.1 | Delta |
|---|---:|---:|---:|
| **`SK_Brentaal_010` — Still FPS (4c/8t)** | 102.7 | **110.3** | **+7.4%** |
| **`SK_Brentaal_010` — CPU / GPU (`PresentMon`)** | 9.31 / 4.21 ms | **8.43 / 3.23 ms** | **-9.5% / -23.3%** |
| **`SK_Brentaal_010` — `stat unit` Draws / Prims** | 3,498 / 1,516.7K | **2,063 / 696.8K** | **-41.0% / -54.1%** |
| **`SK_Brentaal_010` — `stat unit` Game / Draw / RHIT** | 9.19 / 4.78 / 4.09 ms | **8.25 / 4.02 / 3.07 ms** | **-10.2% / -15.9% / -24.9%** |
| **`SK_Brentaal_010` — ISM Draws Saved** | 80 | **780** | **9.8×** |
| **`SK_Serolonis_010` — Still / Pan FPS (4c/8t)** | 103.5 / 95.9 | **107.5 / 104.3** | **+3.9% / +8.8%** |
| **`SK_Serolonis_010` — Pan `1%` / `0.1%` Low / Max** | 53.7 / 46.3 / 21.60 ms | **67.3 / 54.6 / 18.32 ms** | **+25.3% / +17.9% / -15.2%** |
| **`SK_Serolonis_010` — GPU (`PresentMon`)** | 3.59 ms | **3.01 ms** | **-16.2%** |
| **`SK_Serolonis_010` — `stat unit` Draws / Prims** | 4,752 / 1,462.6K | **4,181 / 1,296.2K** | **-12.0% / -11.4%** |
| **`SK_Serolonis_010` — ISM Draws Saved** | 955 | **1,602** | **+67.7%** |
| **`HUB_Root` — Still FPS (4c/8t, 120 Hz cap)** | 120.2 | **120.3** | — |
| **`HUB_Root` — `stat unit` Draws / Prims / RHIT** | 807 / 500.9K / 2.95 ms | **746 / 488.8K / 2.68 ms** | **-7.6% / -2.4% / -9.2%** |
| **`HUB_Root` — Small-Prop Shadows Pruned** | 0 | **1,998** | — |

---

## Verifying v3.1 Loaded

Check `<game dir>/SWZeroCompany/Binaries/Win64/SWZC_DeckNative.log`:
```text
[SWZC_DeckNative v3.1] UE4SS-FREE engine optimizer loaded (...)
[HOOKS] TickGov(Comp=1 Actor=1) BpGov=1(ue4ss=0) WorldTick=1
[OPT Pass1 MISSION] ... smShPrune=128 ... ism=871 comps->91 buckets (-780 draws!)
[STATS] fps=... avgMs=... p99Ms=... ticksSkipped=... bpSkip=...
```
