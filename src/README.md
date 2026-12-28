# Source & Build Tooling (`src/`)

Self-contained source code and cross-platform scripts for building and packaging **Star Wars: Zero Company — Steam Deck OLED Optimization Mod**.

## Layout
- `native_dll/version_v3.cpp` — Zero-dependency C++20 `version.dll` proxy & engine optimizer (`SWZC_DeckNative v3.2`).
- `native_dll/version.def` — Forwarded `version.dll` export definitions.
- `native_dll/build_v3.bat` — MSVC x64 build script for Windows.
- `native_dll/profiler_v3.cpp` — Optional QPC / RDG / DXIL profiler proxy DLL (`SWZC_PROF_DIR` env var controls output/command directory; defaults to `<exe dir>/SWZC_Prof`).
- `scripts/build_l1_pak.py` — Cross-platform builder for `ZZZ_SteamDeck60_P.pak` (V11) and companion `Saved/Config/Windows/*.ini` files.
- `scripts/pack_release_zip.py` — Cross-platform POSIX release packer for `SWZeroCompany_SteamDeck60.zip` (excludes `.git/`, `src/`, `.gitignore`; verifies forward slashes and `0755`/`0644` Unix modes).

## 1. Building `version.dll`

### Windows (MSVC)
```bat
src\native_dll\build_v3.bat
```
Produces `src\native_dll\build\version_v3.dll`.

### SteamOS / Linux Cross-Compile
`version_v3.cpp` is single-file C++20 with zero external dependencies, using MSVC SEH (`__try` / `__except`) for guarded memory reads:
- **With `llvm-mingw` (supports SEH directly):**
  ```bash
  x86_64-w64-mingw32-clang++ -std=c++20 -O2 -fms-extensions -shared -static \
    src/native_dll/version_v3.cpp src/native_dll/version.def \
    -o version.dll
  ```
- **With GNU `x86_64-w64-mingw32-g++`:** Replace the ~20 `__try` / `__except` wrappers with a lightweight `AddVectoredExceptionHandler` + `setjmp`/`longjmp` guard before compiling.

## 2. Rebuilding Layer 1 (`ZZZ_SteamDeck60_P.pak` + Configs)

Requires `repak` on `PATH` (or `--repak /path/to/repak`).

- From extracted base `DefaultEngine.ini` & `DefaultVTPools.ini`:
  ```bash
  python3 src/scripts/build_l1_pak.py --src-ini /path/to/extracted/SWZeroCompany/Config
  ```
- Or auto-extract those two base files from a game `.pak`:
  ```bash
  python3 src/scripts/build_l1_pak.py --base-pak "/path/to/SWZeroCompany-Windows.pak"
  ```
Optional flags: `--install-game-dir`, `--install-cfg-dir`, `--repo-root`, `--repak`.

## 3. Packing `SWZeroCompany_SteamDeck60.zip`

Inject a newly compiled `version.dll` and the existing IoStore decimated mesh archives (`ZZZ_SteamDeckV3_Meshes_P.{pak,utoc,ucas}`, e.g. extracted from the previous GitHub Release ZIP):
```bash
python3 src/scripts/pack_release_zip.py \
  --version-dll /path/to/version.dll \
  --meshes-dir "/path/to/extracted/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods" \
  --out-zip SWZeroCompany_SteamDeck60.zip
```
