# Star Wars: Zero Company — Steam Deck OLED Optimization Mod (v3.0)

Optimizes **Star Wars: Zero Company** (UE 5.6.1, Steam AppID `2075800`, Build `26445778`) with a **UE4SS-free, zero-dependency native C++20 engine overhaul (`version.dll`)** while keeping the game's visual identity intact and **unlocking in-game upscaling options** (**FSR / XeSS / TSR / TAA**, quality preset, and resolution scale in the normal Options menu).

> **Note:** `v3.0` completely replaces UE4SS (`dwmapi.dll`) and `SWZC_DeckOptimizer` Lua with a single native C++20 `version.dll`. Running `install.sh` upgrades cleanly in place and removes legacy `v1.x`/`v2.0` files automatically.

---

## What's New in v3.0

1. **100% UE4SS-Free Native C++20 Engine Optimizer (`version.dll`, 249 KB):**
   - Drops RE-UE4SS (`dwmapi.dll`) and Lua completely — **no `dwmapi=n,b` Launch Option required anymore**.
   - Removes UE4SS's GameThread overhead and eliminates `0.1%` low frame-time spikes (`Serolonis` pan `0.1%` low `19.9 -> 46.3 FPS` in A/B testing with/without UE4SS).
2. **Spatial ISM Batching on Tactical Maps (GC-safe, culling-preserving):**
   - Collapses repeated static non-hideable props/rocks/walls (`>= 4` instances) into **24m × 24m spatial grid `UInstancedStaticMeshComponent` buckets** (`AActor::AddInstanceComponent` + `PreAllocateInstancesMemory`), preserving UE5 frustum/occlusion culling, collision, cover, and navmesh.
   - Skips mirrored/negative-scale meshes and automatically skips `HUB_Root` (where room culling already hits the 120 Hz cap at `2.3–3.8 ms` GPU).
3. **Native C++ Blueprint & Component Tick Governor (with `dt` accumulation):**
   - Throttles verified CPU hotspots (`C_CameraComposerCoordinator_C`, `BP_ObjectHidingComponent_C`, `BP_SATA_Move_C`, ambient/audio/HUB background tickers) and disables dead shipping editor tickers (`bp_editortickable`), skipping ~85% of targeted ticks while keeping camera/input/skeletons/weapons/UI at full rate.
4. **Expanded Offline Mesh Decimation + Small-Clutter Shadow Stripping (`ZZZ_SteamDeckV3_Meshes_P.{utoc,ucas,pak}`):**
   - Quadric-decimates **2,274 static meshes** (`7,100,211 -> 1,645,184` source tris, **76.8% reduction**) across tactical maps, HUB, and campaign biomes.
   - Strips `bCastShadow` offline on **103 tiny clutter meshes** (`< 140 cm` diagonal) while keeping grounded shadows on all characters, cover, walls, and buildings.
5. **Unlocked In-Game Upscaling Options Menu:**
   - Removed forced `r.FidelityFX.FSR.Enabled=0`, `r.ScreenPercentage`, `r.AntiAliasingMethod`, and `r.DynamicRes.OperationMode=0` locks so you can freely choose **FSR (3.1 on Steam Deck RDNA 2), XeSS, TSR, or TAA**, quality presets, and resolution scaling directly in the normal **Options** menu.
   - Fixed the fresh `GameUserSettings.ini` template (`Version=5`, valid `UpscaleType=TAA`, auto-detect/EULA/OOBE flags) so UE5 persists your chosen upscaler instead of resetting to defaults.
6. **Preserved from v2.0:**
   - Per-material quality split (**World = Low 0**, **Characters / Hair / Weapons / Holograms / UI = Medium 2**).
   - Planet-matched `SkyLight` lower-hemisphere bounce + `RecaptureSky` (0.00 ms ongoing GPU).
   - Point/Spot/Rect light shadow trim (preserves hero/key/rim/holo/portrait lights), `r.LightShaftQuality=0`, zero-stutter incremental parallel GC & PSO precaching, and optional Vulkan **`lsfg-vk 2.0.0`** 2× Frame Generation.

---

## Install Entirely on Steam Deck (1 Command)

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
  *(Note: `dwmapi=n,b` from v1.x/v2.0 is no longer needed!)*
- **SteamOS Quick Access (`...`):** **Frame Limit** → **90 FPS / Disable**, **TDP Limit** Off, **Scaling Filter** `Linear`. *(Prepend `DISABLE_LSFGVK=1` anytime to compare native vs 2×.)*

### Option B — No Frame Gen (No Lossless Scaling Required)
- Run in **Konsole** *(also removes any previous Zero Company `lsfg-vk` profile while keeping other games untouched)*:
  ```bash
  curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_no_framegen.sh | bash
  ```
- In Gaming Mode → **Star Wars: Zero Company → Properties → General → Launch Options**, set:
  ```text
  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl %command%
  ```

*(For non-standard Steam library paths, append `| bash -s -- "/path/to/Star Wars Zero Company"`. Both installers preserve your existing upscaling settings in `GameUserSettings.ini`.)*

---

## Uninstall (1 Command)

```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/uninstall.sh | bash
```
Then clear `WINEDLLOVERRIDES` / `RADV_PERFTEST` / `ENABLE_GAMESCOPE_WSI` / `DXVK_HDR` from Steam Launch Options. Original `.ini` backups are restored, `version.dll`, `ZZZ_SteamDeckV3_Meshes_P.*` (and any legacy `V2` / `SWZC_DeckOptimizer` files) are removed, and the Zero Company `lsfg-vk` profile is removed cleanly.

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

## Verification Benchmarks (Desktop 4c/8t Relative Deltas — NOT Literal Steam Deck FPS)

Measured on **i5-11600K pinned to `4c/8t`** + **RTX 5070 Ti** at `1280×800` windowed using PresentMon v2.6.1 and UE `stat unit`, with map transitions strictly verified via `WORLD=` logging (desktop numbers measure **CPU/draw-call/relative deltas** — Steam Deck RDNA 2 GPU times will be higher, where unlocked FSR Quality / Balanced in the Options menu gives extra headroom):

| Scene / Test (4c/8t Pinned) | Avg Still | Avg Pan | 1% Low (Pan/Still) | 0.1% Low / Max Spike | GPU / CPU |
|---|---:|---:|---:|---:|---:|
| **`SK_Serolonis_010` — v2.0 Baseline (100% Native, UE4SS)** | 97.7 | 86.9 | — | 30.2 / 33.10 ms | — |
| **`SK_Serolonis_010` — v3.0 + UE4SS loaded (100% Native)** | 96.8 | 90.4 | 56.0 | 19.9 / 50.13 ms | 4.37 / 9.92 ms |
| **`SK_Serolonis_010` — v3.0 UE4SS-Free, NO-ISM (100% Native)** | 100.9 | 84.9 | 54.1 | 4.3 / 231.92 ms | 3.51 / 9.47 ms |
| **`SK_Serolonis_010` — v3.0 UE4SS-Free FULL (100% Native)** | **103.5** | **95.9** | 53.7 | **46.3 / 21.60 ms** | 3.59 / **9.19 ms** |
| **`SK_Serolonis_010` — v3.0 Spatial ISM + FSR Quality (`66.7%`)** | **105.5** | **97.3** | **56.0** | 24.0 / 41.58 ms | **2.12** (`stat unit`) / **9.05 ms** |
| **`SK_Brentaal_010` — v2.0 Baseline (100% Native, UE4SS)** | 86.5 | 88.3 | — | 32.6 / 30.65 ms | — |
| **`SK_Brentaal_010` — v3.0 UE4SS-Free FULL (100% Native)** | **102.7** | **94.1** | **62.6** | **56.4 / 17.72 ms** | 4.21 / **9.31 ms** |
| **`HUB_Root` — v3.0 UE4SS-Free (ISM skipped, clean, `FSR-Q 66.7%`)** | **120.2** | — | **102.2** | **100.6 / 9.95 ms** | **2.30** (`stat unit`) / **5.92 ms** |

*(Also verified in `SWZC_DeckNative.log`: `Serolonis` spatial ISM batched `1,136` static components into `181` 24m × 24m buckets (`-955` draws), `HUB_Root` skipped ISM cleanly (`0` clipping, `807` draws, `500.9K` prims), and `stat unit` confirmed `RenderRes: 66.7% (854x534)` persists cleanly across map loads.)*

---

## Verifying v3.0 Loaded

Check `<game dir>/SWZeroCompany/Binaries/Win64/SWZC_DeckNative.log`:
```text
[SWZC_DeckNative v3.0] UE4SS-FREE engine optimizer loaded (...)
[P1] Material split ACTIVE (globalQ=1)
[HOOKS] TickGov(Comp=1 Actor=1) WorldTick=1
[OPT Pass1 MISSION] ... ism=1136 comps->181 buckets (-955 draws!)
```
If upgrading from v1.x/v2.0, `install.sh` automatically disables/removes `SWZC_DeckOptimizer` and removes `dwmapi.dll`/`ue4ss` (unless you have other third-party UE4SS mods installed).
