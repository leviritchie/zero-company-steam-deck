# Star Wars: Zero Company — Steam Deck OLED Optimization Mod (v3.3)

Optimizes **Star Wars: Zero Company** (UE 5.6.1, Steam AppID `2075800`, Build `26445778`) with a **UE4SS-free, zero-dependency native C++20 engine overhaul (`version.dll`)** targeting real **Steam Deck OLED 15W TDP** performance — while preserving crisp grounded shadows, movement holograms, full animation smoothness, and **unlocking full in-game Graphics settings plus a native `Steam Deck Optimization` section inside Options → Graphics**.

> **Note:** `v3.3` replaces legacy UE4SS (`dwmapi.dll`) and `SWZC_DeckOptimizer` Lua with a single native C++20 `version.dll`. Running `install.sh` upgrades cleanly in place.

---

## What's New in v3.3

1. **Unlocked 4-Tier Native Graphics Scalability Menu:**
   - Added `!CVars=ClearArray` in `DeviceProfiles.ini` and rebuilt `ZZZ_SteamDeck60_P.pak` (zero stale `a.URO.ForceAnimRate=3`, `r.DetailMode=0`, or FG-blocker CVars).
   - Native **Low / Medium / High / Epic** sliders now scale progressively in real time while keeping `r.SeparateTranslucencyScreenPercentage=100`, `r.DetailMode=2`, and `a.URO.ForceAnimRate=0` across all tiers for crisp movement holograms and smooth unit animation.
2. **Injected Native `Steam Deck Optimization` Section in Options → Graphics:**
   - Injects 8 native Star Wars-styled, live-toggleable rows directly into the game's Options → Graphics menu (persisted to `<GameDir>/SWZeroCompany/Binaries/Win64/SWZC_DeckNative.ini`):
     - `DX12 Variable Rate Shading` (`Off` default / `Lighting 2×2` / `Aggressive`)
     - `Local Light Culling` (`Off` default / `Balanced` / `Aggressive`)
     - `Smart Move-Path Cache` (`On` default / `Off`)
     - `Portrait Capture Limit` (`10 Hz` default / `20 Hz` / `Native`)
     - `Hero/World Material Split` (`On` default / `Off`)
     - `Spatial ISM Batching` (`On` default / `Off`)
     - `Small-Prop Shadow Pruning` (`On` default / `Off`)
     - `FSR 3.1 FG Async Compute` (`Sync (Off)` default / `Async (On)`)
3. **FREE 2× Vulkan Frame Generation via [MAKO Renderer v5.9.0](https://github.com/eugeniosegala/MAKO) (`MAKO FG V1.34`):**
   - **No Lossless Scaling required!** `install.sh` automatically configures `lsfg-vk 2×` if Lossless Scaling's `lsfg-vk.dll` is already installed, or automatically installs & configures **free MAKO FG V1.34** otherwise.
   - Dedicated flags/scripts: `install_mako.sh` (`--mako`), `--lsfg-vk`, and `install_no_framegen.sh` (`--no-framegen`).
4. **Native In-Game FSR 3.1 Frame Gen Unlocked (Default: Off):**
   - Removed hard blockers (`r.FidelityFX.FI.Enabled=0` / `r.AMD.AntiLag2=0`) and enabled `r.FidelityFX.FI.OverrideSwapChainDX12=1` so the in-game toggle is accessible. However, on Steam Deck OLED's 15W APU under Proton, native FSR 3.1 FG currently starves GPU clocks (`200–430 MHz`), so **`MAKO FG` (free) or `lsfg-vk 2×` (paid)** are strongly recommended instead.

---

## Install / Update on Steam Deck (1 Command)

1. **Launch *Star Wars: Zero Company* once** on your Steam Deck to the main menu, then quit (creates Proton prefix `compatdata/2075800`).
2. Switch to **Desktop Mode** (`STEAM` → **Power** → **Switch to Desktop**), open **Konsole**, and pick one:

### Option A — Auto (Uses `lsfg-vk 2×` if Lossless Scaling is installed, otherwise FREE `MAKO FG V1.34`)
```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash
```

### Option B — Force FREE MAKO FG 2× (No Lossless Scaling Required)
```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_mako.sh | bash
```
Launch Options in Steam → **Properties → General → Launch Options**:
```text
WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ~/.local/bin/mako-launch %command%
```
*(Add `DISABLE_MAKO=1` before `%command%` anytime to compare native vs 2×. `mako-launch` automatically isolates Gamescope WSI and disables competing `lsfg-vk` layers.)*

### Option C — Force `lsfg-vk 2×` (Requires Paid Lossless Scaling, `lsfg-vk` Beta Branch)
```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash -s -- --lsfg-vk
```
Launch Options:
```text
WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ENABLE_GAMESCOPE_WSI=0 DXVK_HDR=0 %command%
```
*(Add `DISABLE_LSFGVK=1` in ALL CAPS before `%command%` anytime to toggle frame gen off.)*

### Option D — No Frame Gen (Native / Upscaled Only)
```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_no_framegen.sh | bash
```
Launch Options:
```text
WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl %command%
```

- **SteamOS Quick Access (`...`):** **Frame Limit** → **90 FPS / Disable**, **TDP Limit** Off, **Scaling Filter** `Linear`.
- *(For non-standard Steam library paths, append `"/path/to/Star Wars Zero Company"` to the `bash` arguments.)*

---

## Uninstall (1 Command)

```bash
curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/uninstall.sh | bash
```
Then clear `WINEDLLOVERRIDES` / `RADV_PERFTEST` / `ENABLE_GAMESCOPE_WSI` / `DXVK_HDR` / `~/.local/bin/mako-launch` from Steam Launch Options.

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

## Real Steam Deck OLED Hardware Benchmarks (`v3.3`, 15W TDP, `SK_Brentaal_010_Root`)

### Native 4-Tier Scalability Sweep (`1280×800`, 100% TAA, Frame Gen OFF)

| Tier | Avg FPS | Avg Frame Time | p99 | GPU Busy / Clock |
| :--- | :---: | :---: | :---: | :---: |
| **Low (`@0`)** | **45.2** | 22.14 ms | 42.41 ms | 99% @ 1160 MHz |
| **Medium (`@1`, default)** | **43.4** | 23.04 ms | 32.92 ms | 99% @ 1123 MHz |
| **High (`@2`)** | **39.2** | 25.51 ms | 37.52 ms | 100% @ 1121 MHz |
| **Epic (`@3`)** | **33.3** | 30.01 ms | 54.21 ms | 99% @ 1176 MHz |

### Frame Generation Comparison (Steam Deck OLED, 90 Hz)

| Solution | Cost / Req. | Base FPS | Output FPS | Notes |
| :--- | :---: | :---: | :---: | :--- |
| **Native (no FG)** | Built-in | **33–45.2** | **33–45.2** | Crisp 100% TAA; `33–37` open firefight, `43.4` Med / `45.2` Low spawn |
| **MAKO FG v5.9.0 (`2× Balanced`)** | **Free** (bundled) | **35** (spawn) / **25–27** (firefight) | **70 FPS** (spawn) / **50–54 FPS** (firefight) | `~3.3 ms` FG cost; clean UI & blaster bolts; live config reload; 90 Hz auto-detected |
| **`lsfg-vk` 2× (prior baseline)** | Paid Lossless Scaling | **~44.1** | **~88–90 FPS** | Measured with earlier v3.3 spawn-view config |
| **Native in-game FSR 3.1 FG** | Built-in (unlocked) | **15.5–18.5** | **~31–37 est.** | GPU clocks collapse to `200–430 MHz` on 15W APU (`ovSC=1/1`) |

*(Tip: Leaving Options → Anti-Aliasing on **TAA** saves ~3.4 ms GPU + ~13% CPU compared to FSR upscaling on Steam Deck RDNA 2; lowering Resolution Scale to `75%` or selecting **Low** gives extra headroom for locked 70–90 FPS with 2× Frame Gen.)*

---

## Verifying v3.3 Loaded

Check `<game dir>/SWZeroCompany/Binaries/Win64/SWZC_DeckNative.log`:
```text
[SWZC_DeckNative v3.3] UE4SS-FREE engine optimizer loaded (...)
[INI] vrs=0 lightCull=0 moveCache=1 portraitMs=100 matSplit=1 ism=1 shPrune=1 fsr3Async=0
[MENU] Injected Steam Deck Optimization section + 8 native rows into US_Graphics!
[OPT Pass1 MISSION] ... smShPrune=128 ... ism=1297 comps->217 buckets (-1080 draws!)
```
And in-game under **Options → Graphics**, scroll past **Quality** to see **STEAM DECK OPTIMIZATION** with all 8 live controls.

---

## Third-Party Credits
- **[MAKO Renderer](https://github.com/eugeniosegala/MAKO)** (`v5.9.0`, `MAKO FG V1.34`) by `eugeniosegala` — downloaded directly from official GitHub Releases with SHA-256 verification.
- **[lsfg-vk](https://lsfg-vk.dev/)** (`v2.0.0`) — optional Vulkan frame-generation layer for Lossless Scaling owners.
