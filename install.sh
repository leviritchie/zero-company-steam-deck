#!/usr/bin/env bash
# Star Wars: Zero Company - Steam Deck Optimization Mod Installer (v3.3 — UE4SS-Free!)
# Works standalone via:
#   curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash
# Force free MAKO FG 2x (no Lossless Scaling required):
#   curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_mako.sh | bash
#   (or: curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash -s -- --mako)
# Without Vulkan Frame Generation (native/upscaled only):
#   curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_no_framegen.sh | bash
#   (or: curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash -s -- --no-framegen)
# Or from a local clone / extracted release folder:
#   ./install.sh [--mako|--lsfg-vk|--no-framegen] ["/optional/path/to/Star Wars Zero Company"]
set -euo pipefail

APPID="2075800"
REPO="leviritchie/zero-company-steam-deck"
RELEASE_ZIP_URL="https://github.com/${REPO}/releases/latest/download/SWZeroCompany_SteamDeck60.zip"

NO_FRAMEGEN="${NO_FRAMEGEN:-0}"
FG_MODE="${FG_MODE:-auto}"
GAME_DIR=""
for arg in "$@"; do
  case "$arg" in
    --no-framegen|--no-fg)
      NO_FRAMEGEN="1"
      FG_MODE="none"
      ;;
    --mako)
      NO_FRAMEGEN="0"
      FG_MODE="mako"
      ;;
    --lsfg-vk|--lsfg)
      NO_FRAMEGEN="0"
      FG_MODE="lsfg-vk"
      ;;
    *)
      if [ -z "$GAME_DIR" ]; then
        GAME_DIR="$arg"
      fi
      ;;
  esac
done
if [ "$NO_FRAMEGEN" = "1" ]; then
  FG_MODE="none"
fi

SCRIPT_DIR=""
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
  SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fi

TMP_DIR=""
cleanup() {
  if [ -n "$TMP_DIR" ] && [ -d "$TMP_DIR" ]; then
    chmod -R u+rwX "$TMP_DIR" 2>/dev/null || true
    rm -rf "$TMP_DIR"
  fi
}
trap cleanup EXIT

# Locate complete v3.3 bundle (Layer 1 pak + V3 decimated meshes + native C++20 version.dll).
# If running via curl|bash or from git clone without release binaries, download latest GitHub Release.
PAYLOAD_DIR="$SCRIPT_DIR"
if [ -z "$PAYLOAD_DIR" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeck60_P.pak" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeckV3_Meshes_P.utoc" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer2_Runtime_Optimizer/GameDir/SWZeroCompany/Binaries/Win64/version.dll" ]; then
  echo "Downloading latest Steam Deck v3.3 optimization bundle from GitHub Releases..."
  TMP_DIR="$(mktemp -d)"
  curl -fsSL "$RELEASE_ZIP_URL" -o "$TMP_DIR/bundle.zip"
  unzip -qo "$TMP_DIR/bundle.zip" -d "$TMP_DIR/extracted"
  if [ -d "$TMP_DIR/extracted/SWZeroCompany_SteamDeck60" ]; then
    PAYLOAD_DIR="$TMP_DIR/extracted/SWZeroCompany_SteamDeck60"
  else
    PAYLOAD_DIR="$TMP_DIR/extracted"
  fi
  echo "[OK] Downloaded and extracted release bundle."
fi

# Auto-detect Steam library containing Star Wars Zero Company (internal SSD + microSD)
if [ -z "$GAME_DIR" ]; then
  shopt -s nullglob
  CANDIDATES=(
    "$HOME/.local/share/Steam/steamapps/common/Star Wars Zero Company"
    "$HOME/.steam/steam/steamapps/common/Star Wars Zero Company"
    "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/common/Star Wars Zero Company"
    /run/media/mmcblk0p1/steamapps/common/"Star Wars Zero Company"
    /run/media/deck/*/steamapps/common/"Star Wars Zero Company"
    /run/media/*/steamapps/common/"Star Wars Zero Company"
  )
  shopt -u nullglob
  for m in "${CANDIDATES[@]}"; do
    if [ -d "$m/SWZeroCompany" ]; then
      GAME_DIR="$m"
      break
    fi
  done
fi

if [ -z "$GAME_DIR" ] || [ ! -d "$GAME_DIR/SWZeroCompany" ]; then
  echo "ERROR: Could not automatically find 'Star Wars Zero Company'."
  echo "Pass your install path manually, e.g.:"
  echo "  curl -fsSL https://raw.githubusercontent.com/${REPO}/main/install.sh | bash -s -- \"/path/to/Star Wars Zero Company\""
  exit 1
fi

# Locate Proton compatdata prefix (check both internal Steam library and the game's own steamapps library)
GAME_STEAMAPPS="$(cd "$GAME_DIR/../.." && pwd)"
COMPAT_ROOT=""
for p in \
  "$GAME_STEAMAPPS/compatdata/$APPID" \
  "$HOME/.local/share/Steam/steamapps/compatdata/$APPID" \
  "$HOME/.steam/steam/steamapps/compatdata/$APPID" \
  "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/compatdata/$APPID"; do
  if [ -d "$p/pfx" ]; then
    COMPAT_ROOT="$p"
    break
  fi
done

if [ -z "$COMPAT_ROOT" ]; then
  COMPAT_ROOT="$HOME/.local/share/Steam/steamapps/compatdata/$APPID"
  echo "[NOTE] Proton prefix not found yet; creating config directory at:"
  echo "       $COMPAT_ROOT"
  echo "       (If the game hasn't been launched once yet, Steam will use this prefix on first launch.)"
fi

COMPAT_CFG="$COMPAT_ROOT/pfx/drive_c/users/steamuser/AppData/Local/SWZeroCompany/Saved/Config/Windows"
MODS_DIR="$GAME_DIR/SWZeroCompany/Content/Paks/~mods"
mkdir -p "$MODS_DIR"
mkdir -p "$COMPAT_CFG"

echo "Game directory:   $GAME_DIR"
echo "Proton config:    $COMPAT_CFG"

# Clean up ANY legacy WindowsEngine.ini overlay case-insensitively (both Engine/Config and SWZeroCompany/Config!)
# Stale Engine/Config/windows/WindowsEngine.ini locked r.ScreenPercentage=67 at SetBySystemSettingsIni, blocking Options-menu upscaling.
while IFS= read -r stale_ini; do
  [ -f "$stale_ini" ] || continue
  mv -f "$stale_ini" "$stale_ini.old.bak"
  echo "[OK] Archived legacy $(basename "$stale_ini") -> $stale_ini.old.bak"
done < <(find "$GAME_DIR/Engine/Config" "$GAME_DIR/SWZeroCompany/Config" -maxdepth 3 -type f -iname "WindowsEngine.ini" 2>/dev/null)

# Backup existing user configs (only once so original stock files are preserved)
for f in Engine.ini DeviceProfiles.ini Scalability.ini GameUserSettings.ini; do
  if [ -f "$COMPAT_CFG/$f" ] && [ ! -f "$COMPAT_CFG/$f.orig.bak" ]; then
    cp "$COMPAT_CFG/$f" "$COMPAT_CFG/$f.orig.bak"
    echo "Backed up $f -> $f.orig.bak"
  fi
done

# Remove legacy v2.0 decimated mesh archive if upgrading
rm -f "$MODS_DIR/ZZZ_SteamDeckV2_Meshes_P.utoc" \
      "$MODS_DIR/ZZZ_SteamDeckV2_Meshes_P.ucas" \
      "$MODS_DIR/ZZZ_SteamDeckV2_Meshes_P.pak"

# Install Layer 1: Pak + V3 Decimated/Shadow-Stripped Meshes + Engine/DeviceProfiles/Scalability
cp -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeck60_P.pak" "$MODS_DIR/"
for ext in utoc ucas pak; do
  SRC_MESH="$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeckV3_Meshes_P.$ext"
  if [ -f "$SRC_MESH" ]; then
    cp -f "$SRC_MESH" "$MODS_DIR/"
  fi
done
cp -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/SavedConfig/Windows/Engine.ini" "$COMPAT_CFG/"
cp -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/SavedConfig/Windows/DeviceProfiles.ini" "$COMPAT_CFG/"
cp -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/SavedConfig/Windows/Scalability.ini" "$COMPAT_CFG/"

# Patch existing GameUserSettings.ini in-place (preserves user upscaling, resolution %, audio, subtitles, difficulty),
# or install our clean Steam Deck v3.0 template (Version=5, UpscaleType=TAA) if none exists yet.
GUS="$COMPAT_CFG/GameUserSettings.ini"
if [ -f "$GUS" ]; then
  python3 - "$GUS" <<'PYEOF'
import re, sys
path = sys.argv[1]
txt = open(path, "r", encoding="utf-8", errors="ignore").read()
updates = {
    "sg.ViewDistanceQuality": "1",
    "sg.AntiAliasingQuality": "1",
    "sg.ShadowQuality": "1",
    "sg.GlobalIlluminationQuality": "1",
    "sg.ReflectionQuality": "1",
    "sg.PostProcessQuality": "1",
    "sg.TextureQuality": "1",
    "sg.EffectsQuality": "1",
    "sg.FoliageQuality": "1",
    "sg.ShadingQuality": "1",
    "sg.LandscapeQuality": "1",
    "bNaniteEnabled": "False",
    "bObjectHidingLiteMode": "True",
    "bUserDynResEnabled": "False",
    "bUseDynamicResolution": "False",
    "TargetFrameRate": "45.000000",
    "bCanApplyFrameGeneration": "True",
    "VSyncRate": "Off",
    "bUseVSync": "False",
    "NvidiaReflex": "Off",
    "bMotionBlurEnabled": "False",
    "bFilmGrainEnabled": "False",
    "bChromaticAberrationEnabled": "False",
    "bHDROutputEnabled": "False",
    "bUseHDRDisplayOutput": "False",
}
for k, v in updates.items():
    pat = re.compile(rf"(?m)^{re.escape(k)}=.*$")
    if pat.search(txt):
        txt = pat.sub(f"{k}={v}", txt)
# Fix legacy invalid enum value and clamped MinResolutionPercentage=100 from older templates
txt = re.sub(r"(?m)^UpscaleType=TAAU\s*$", "UpscaleType=TAA", txt)
txt = re.sub(r"(?m)^MinResolutionPercentage=100(\.0+)?\s*$", "MinResolutionPercentage=50.000000", txt)
open(path, "w", encoding="utf-8").write(txt)
PYEOF
  echo "[OK] Patched existing GameUserSettings.ini in-place (upscaling & personal settings preserved)"
else
  cp -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/SavedConfig/Windows/GameUserSettings.ini" "$GUS"
  echo "[OK] Installed clean Steam Deck v3.0 GameUserSettings.ini template"
fi
echo "[OK] Installed Layer 1 (ZZZ_SteamDeck60_P.pak + ZZZ_SteamDeckV3_Meshes_P.* + unlocked-upscaling configs)"

# Install Layer 2: UE4SS-FREE native C++20 engine optimizer (version.dll ONLY)
WIN64="$GAME_DIR/SWZeroCompany/Binaries/Win64"
L2_WIN64="$PAYLOAD_DIR/Layer2_Runtime_Optimizer/GameDir/SWZeroCompany/Binaries/Win64"
mkdir -p "$WIN64"
cp -f "$L2_WIN64/version.dll" "$WIN64/version.dll"

# Cleanly migrate existing v1.x/v2.0 users off SWZC_DeckOptimizer Lua (and remove UE4SS only if no other mods exist)
if [ -d "$WIN64/ue4ss" ]; then
  chmod -R u+rwX "$WIN64/ue4ss" 2>/dev/null || true
  if [ -d "$WIN64/ue4ss/Mods/SWZC_DeckOptimizer" ]; then
    rm -rf "$WIN64/ue4ss/Mods/SWZC_DeckOptimizer"
    echo "[OK] Removed legacy SWZC_DeckOptimizer Lua mod (now replaced by native C++20 version.dll)"
  fi
  if [ -f "$WIN64/ue4ss/Mods/mods.txt" ]; then
    sed -i 's/^SWZC_DeckOptimizer\s*:.*/SWZC_DeckOptimizer : 0/' "$WIN64/ue4ss/Mods/mods.txt" || true
  fi
  if [ -f "$WIN64/ue4ss/UE4SS-settings.ini.orig.bak" ]; then
    mv -f "$WIN64/ue4ss/UE4SS-settings.ini.orig.bak" "$WIN64/ue4ss/UE4SS-settings.ini"
  fi
  OTHER_MODS=0
  if [ -d "$WIN64/ue4ss/Mods" ]; then
    OTHER_MODS=$(find "$WIN64/ue4ss/Mods" -mindepth 1 -maxdepth 1 -type d ! -name shared | wc -l)
  fi
  if [ "$OTHER_MODS" -eq 0 ]; then
    rm -f "$WIN64/dwmapi.dll"
    rm -rf "$WIN64/ue4ss"
    echo "[OK] Removed legacy UE4SS runtime (no other mods installed — saves CPU & cuts stutter!)"
  else
    echo "[NOTE] Kept existing UE4SS runtime because other UE4SS mods are installed (SWZC_DeckOptimizer disabled)."
  fi
fi
echo "[OK] Installed Layer 2 (UE4SS-free native C++20 version.dll)"

# Install & configure Layer 3 (Optional 2x Vulkan Frame Gen):
#   - Auto mode (default): uses lsfg-vk 2.0.0 if Lossless Scaling's lsfg-vk.dll is found;
#     otherwise automatically installs FREE MAKO Renderer v5.9.0 (MAKO FG V1.34)!
#   - --mako: always installs/configures FREE MAKO Renderer v5.9.0
#   - --lsfg-vk: always configures lsfg-vk 2.0.0 (requires Lossless Scaling 'lsfg-vk' beta)
#   - --no-framegen: skips Frame Gen and removes Zero Company profiles from both configs
LSFG_STATUS="skipped"
MAKO_STATUS="skipped"
LSFG_DLL_STATE="missing"
LSFG_DLL_PATH=""
LSFG_URL="https://builds.lsfg-vk.dev/lsfg-vk-2.0.0.tar.xz"
LSFG_SHA256="08bdbdf373a111022df87dac7aa87e3b564bb841f961552e3ca85fea12b5aa74"
MAKO_URL="https://github.com/eugeniosegala/MAKO/releases/download/render-v5.9.0/MAKO-Renderer-v5.9.0-linux.tar.xz"
MAKO_SHA256="35ed0762b3381ec438ef5e6e1366f27e6706028eb7c50e30e6537c177a470dc3"

detect_lossless_scaling() {
  python3 - <<'PYEOF'
import re
from pathlib import Path

home = Path.home()
roots = []
seen = set()

def add_root(p):
    p = Path(p)
    if not p.exists():
        return
    try:
        key = str(p.resolve())
    except OSError:
        key = str(p)
    if key not in seen:
        seen.add(key)
        roots.append(p)

for c in (
    home / ".local/share/Steam",
    home / ".steam/steam",
    home / ".steam/root",
    home / ".var/app/com.valvesoftware.Steam/.local/share/Steam",
):
    add_root(c)
    for vf in (c / "steamapps/libraryfolders.vdf", c / "config/libraryfolders.vdf"):
        try:
            txt = vf.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for m in re.findall(r'(?m)^\s*"path"\s+"((?:\\.|[^"])*)"', txt):
            add_root(m.replace(r'\"', '"').replace(r'\\', '\\'))

for base in ("/run/media/mmcblk0p1", "/run/media/deck", "/run/media"):
    bp = Path(base)
    if bp.is_dir():
        if (bp / "steamapps").is_dir():
            add_root(bp)
        else:
            try:
                for child in bp.iterdir():
                    if child.is_dir() and (child / "steamapps").is_dir():
                        add_root(child)
            except OSError:
                pass

ls_dir = None
dll_ready = None
for r in roots:
    cand = r / "steamapps/common/Lossless Scaling"
    if cand.is_dir():
        if ls_dir is None:
            ls_dir = cand
        if (cand / "lsfg-vk.dll").is_file():
            dll_ready = cand / "lsfg-vk.dll"
            break

if dll_ready is not None:
    print(f"READY|{dll_ready}")
elif ls_dir is not None:
    print(f"NEED_BETA|{ls_dir / 'lsfg-vk.dll'}")
else:
    print("MISSING|")
PYEOF
}

remove_mako_profile() {
  local mako_conf="$HOME/.config/mako-render/conf.toml"
  [ -f "$mako_conf" ] || return 0
  python3 - "$mako_conf" <<'PYEOF'
import json, sys
from pathlib import Path

conf_path = Path(sys.argv[1])
try:
    import tomllib
except ImportError:
    sys.exit(0)

def toml_key(k):
    if k and all(c.isalnum() or c in "_-" for c in k):
        return k
    return json.dumps(k, ensure_ascii=False)

def toml_val(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, float):
        return repr(v)
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False).replace("\x7f", "\\u007f")
    if isinstance(v, list):
        return "[ " + ", ".join(toml_val(x) for x in v) + " ]"
    raise TypeError(type(v))

def emit_table(lines, tbl, prefix=""):
    subtables = []
    for k, v in tbl.items():
        if isinstance(v, dict):
            subtables.append((k, v))
        else:
            lines.append(f"{toml_key(k)} = {toml_val(v)}")
    for k, v in subtables:
        header = f"{prefix}.{toml_key(k)}" if prefix else toml_key(k)
        lines.extend(["", f"[{header}]"])
        emit_table(lines, v, header)

try:
    parsed = tomllib.loads(conf_path.read_text(encoding="utf-8", errors="ignore"))
except Exception:
    sys.exit(0)

if parsed.get("version") != 2:
    sys.exit(0)

profiles = parsed.get("profile", [])
kept = []
removed = False
for p in profiles:
    name = str(p.get("name", ""))
    ai = p.get("active_in", [])
    if isinstance(ai, str):
        ai = [ai]
    ai_low = [str(x).lower() for x in ai]
    if name == "Star Wars: Zero Company" or ai_low == ["swzerocompany.exe"]:
        removed = True
        continue
    kept.append(p)

if not removed:
    sys.exit(0)

lines = ["version = 2"]
for k, v in parsed.items():
    if k in ("version", "profile"):
        continue
    if isinstance(v, dict):
        lines.extend(["", f"[{toml_key(k)}]"])
        emit_table(lines, v, toml_key(k))
    else:
        lines.append(f"{toml_key(k)} = {toml_val(v)}")
for p in kept:
    lines.extend(["", "[[profile]]"])
    emit_table(lines, p, "profile")

conf_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
print("[OK] Removed Star Wars: Zero Company profile from ~/.config/mako-render/conf.toml")
PYEOF
}

if [ "$FG_MODE" = "none" ]; then
  echo ""
  echo "Skipping Vulkan Frame Generation (--no-framegen)."
  LSFG_CONF="$HOME/.config/lsfg-vk/conf.toml"
  if [ -f "$LSFG_CONF" ]; then
    python3 - "$LSFG_CONF" "$APPID" <<'PYEOF'
import json, sys
from pathlib import Path

conf_path = Path(sys.argv[1])
appid = sys.argv[2]

try:
    import tomllib
except ImportError:
    sys.exit(0)

def toml_val(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False).replace("\x7f", "\\u007f")
    if isinstance(v, list):
        return "[ " + ", ".join(toml_val(x) for x in v) + " ]"
    return str(v)

try:
    parsed = tomllib.loads(conf_path.read_text(encoding="utf-8", errors="ignore"))
except Exception:
    sys.exit(0)

if parsed.get("version") != 2:
    sys.exit(0)

g = parsed.get("global", {})
kept = []
removed = False
for p in parsed.get("profile", []):
    ai = p.get("active_in", [])
    if isinstance(ai, str):
        ai = [ai]
    ai = [str(x) for x in ai if str(x)]
    if ai == [appid]:
        removed = True
        continue
    kept.append((p, ai))

if not removed:
    sys.exit(0)

lines = ["version = 2", "", "[global]"]
if g.get("dll"):
    lines.append(f"dll = {toml_val(str(g['dll']))}")
lines.append(f"allow_fp16 = {toml_val(bool(g.get('allow_fp16', True)))}")
for p, ai in kept:
    lines.extend(["", "[[profile]]", f"name = {toml_val(str(p.get('name', '')))}"])
    if ai:
        lines.append(f"active_in = {toml_val(ai)}")
    lines.extend([
        f"pacing_mode = {toml_val(str(p.get('pacing_mode', 'vsync')))}",
        f"multiplier = {int(p.get('multiplier', 2))}",
        f"flow_scale = {float(p.get('flow_scale', 0.8))}",
        f"performance_mode = {toml_val(bool(p.get('performance_mode', False)))}",
        f"override_present_mode = {toml_val(bool(p.get('override_present_mode', True)))}",
        f"preserve_swapchain_image_count = {toml_val(bool(p.get('preserve_swapchain_image_count', False)))}",
    ])

conf_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
print("[OK] Removed previous Star Wars: Zero Company profile from ~/.config/lsfg-vk/conf.toml")
PYEOF
  fi
  remove_mako_profile
elif [ "$(uname -m)" = "x86_64" ]; then
  if [ "$FG_MODE" = "auto" ]; then
    LS_INFO="$(detect_lossless_scaling)"
    LSFG_DLL_STATE="${LS_INFO%%|*}"
    LSFG_DLL_PATH="${LS_INFO#*|}"
    if [ "$LSFG_DLL_STATE" = "READY" ]; then
      FG_MODE="lsfg-vk"
      echo ""
      echo "[AUTO] Detected Lossless Scaling lsfg-vk.dll — configuring lsfg-vk 2x."
      echo "       (Tip: Re-run with --mako anytime to try free MAKO FG V1.34 instead!)"
    else
      FG_MODE="mako"
      echo ""
      echo "[AUTO] Lossless Scaling lsfg-vk.dll not detected — installing FREE MAKO FG v5.9.0!"
      echo "       (Zero paid software required. Re-run with --lsfg-vk if you install Lossless Scaling later.)"
    fi
  fi

  if [ "$FG_MODE" = "mako" ]; then
    echo ""
    echo "Configuring FREE Vulkan Frame Generation (MAKO Renderer v5.9.0 / MAKO FG V1.34)..."
    MAKO_OK=0
    if [ -x "$HOME/.local/bin/mako-launch" ] \
       && [ -f "$HOME/.local/lib/libmako-render.so" ] \
       && [ -f "$HOME/.local/lib/mako-fg/model/weights.bin" ]; then
      echo "[OK] MAKO Renderer already installed in ~/.local (keeping existing install)."
      MAKO_OK=1
    else
      MAKO_TMP="${TMP_DIR:-$(mktemp -d)}"
      [ -z "$TMP_DIR" ] && TMP_DIR="$MAKO_TMP"
      MAKO_TAR="$MAKO_TMP/MAKO-Renderer-v5.9.0-linux.tar.xz"
      if [ -n "${MAKO_ARCHIVE_PATH:-}" ] && [ -f "$MAKO_ARCHIVE_PATH" ]; then
        cp -f "$MAKO_ARCHIVE_PATH" "$MAKO_TAR"
        MAKO_DL_OK=1
      elif curl -fsSL "$MAKO_URL" -o "$MAKO_TAR"; then
        MAKO_DL_OK=1
      else
        MAKO_DL_OK=0
        echo "[WARN] Could not download MAKO Renderer v5.9.0 from $MAKO_URL; skipping MAKO setup."
      fi
      if [ "$MAKO_DL_OK" -eq 1 ]; then
        GOT_SHA="$(sha256sum "$MAKO_TAR" | awk '{print $1}')"
        if [ "$GOT_SHA" = "$MAKO_SHA256" ]; then
          mkdir -p "$HOME/.local"
          tar -xJf "$MAKO_TAR" -C "$HOME/.local" \
            --exclude='Install MAKO Renderer' \
            --exclude='MAKO-Renderer-install-manifest.txt'
          chmod +x "$HOME/.local/bin"/mako-* "$HOME/.local/lib/mako-fg/mako-fg-host" 2>/dev/null || true
          echo "[OK] Installed MAKO Renderer v5.9.0 into ~/.local (no sudo, SteamOS-update safe)."
          MAKO_OK=1
        else
          echo "[WARN] MAKO archive checksum mismatch (expected $MAKO_SHA256, got $GOT_SHA); skipping MAKO setup."
        fi
      fi
    fi

    if [ "$MAKO_OK" -eq 1 ]; then
      mkdir -p "$HOME/.config/mako-render"
      MAKO_CONF="$HOME/.config/mako-render/conf.toml"
      if [ -f "$MAKO_CONF" ] && [ ! -f "$MAKO_CONF.orig.bak" ]; then
        cp "$MAKO_CONF" "$MAKO_CONF.orig.bak"
      fi

      python3 - "$MAKO_CONF" <<'PYEOF'
import json, sys
from pathlib import Path

conf_path = Path(sys.argv[1])
try:
    import tomllib
except ImportError:
    tomllib = None

def toml_key(k):
    if k and all(c.isalnum() or c in "_-" for c in k):
        return k
    return json.dumps(k, ensure_ascii=False)

def toml_val(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, float):
        return repr(v)
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False).replace("\x7f", "\\u007f")
    if isinstance(v, list):
        return "[ " + ", ".join(toml_val(x) for x in v) + " ]"
    raise TypeError(type(v))

def emit_table(lines, tbl, prefix=""):
    subtables = []
    for k, v in tbl.items():
        if isinstance(v, dict):
            subtables.append((k, v))
        else:
            lines.append(f"{toml_key(k)} = {toml_val(v)}")
    for k, v in subtables:
        header = f"{prefix}.{toml_key(k)}" if prefix else toml_key(k)
        lines.extend(["", f"[{header}]"])
        emit_table(lines, v, header)

global_cfg = {"allow_fp16": True}
other_profiles = []
extra_top = {}

if conf_path.is_file() and tomllib is not None:
    try:
        parsed = tomllib.loads(conf_path.read_text(encoding="utf-8", errors="ignore"))
        if parsed.get("version") == 2:
            if isinstance(parsed.get("global"), dict):
                global_cfg = dict(parsed["global"])
                global_cfg.setdefault("allow_fp16", True)
            for k, v in parsed.items():
                if k not in ("version", "global", "profile"):
                    extra_top[k] = v
            for p in parsed.get("profile", []):
                name = str(p.get("name", ""))
                ai = p.get("active_in", [])
                if isinstance(ai, str):
                    ai = [ai]
                ai_low = [str(x).lower() for x in ai]
                if name == "Star Wars: Zero Company" or ai_low == ["swzerocompany.exe"]:
                    continue
                other_profiles.append(p)
    except Exception:
        pass

swzc_profile = {
    "name": "Star Wars: Zero Company",
    "active_in": ["SWZeroCompany.exe"],
    "frame_generation_provisioned": True,
    "frame_generation_enabled": True,
    "frame_generation_model": "mako-fg",
    "multiplier": 2,
    "mako_fg_mode": "balanced",
    "flow_scale": 0.75,
    "scaling_enabled": False,
    "overlay": False,
}

lines = ["version = 2", "", "[global]"]
emit_table(lines, global_cfg, "global")
for k, v in extra_top.items():
    if isinstance(v, dict):
        lines.extend(["", f"[{toml_key(k)}]"])
        emit_table(lines, v, toml_key(k))
    else:
        lines.append(f"{toml_key(k)} = {toml_val(v)}")
for p in other_profiles + [swzc_profile]:
    lines.extend(["", "[[profile]]"])
    emit_table(lines, p, "profile")

conf_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
PYEOF
      echo "[OK] Configured ~/.config/mako-render/conf.toml (SWZeroCompany.exe -> MAKO FG V1.34, 2x Balanced, Flow 0.75, FP16)."
      MAKO_STATUS="ok"
    fi
  elif [ "$FG_MODE" = "lsfg-vk" ]; then
    echo ""
    echo "Configuring Vulkan Frame Generation (lsfg-vk 2.0.0 for Steam Deck OLED 90 Hz)..."
    LSFG_LAYER_OK=0
    if [ -f "$HOME/.local/lib/liblsfg-vk-layer.so" ] \
       && [ -f "$HOME/.local/share/vulkan/implicit_layer.d/VkLayer_LSFGVK_frame_generation.json" ] \
       && [ -x "$HOME/.local/bin/lsfg-vk-cli" ]; then
      echo "[OK] lsfg-vk 2.0.0 Vulkan layer already installed in ~/.local (keeping existing install)."
      LSFG_LAYER_OK=1
    else
      LSFG_TMP="${TMP_DIR:-$(mktemp -d)}"
      [ -z "$TMP_DIR" ] && TMP_DIR="$LSFG_TMP"
      if curl -fsSL "$LSFG_URL" -o "$LSFG_TMP/lsfg-vk-2.0.0.tar.xz"; then
        GOT_SHA="$(sha256sum "$LSFG_TMP/lsfg-vk-2.0.0.tar.xz" | awk '{print $1}')"
        if [ "$GOT_SHA" = "$LSFG_SHA256" ]; then
          mkdir -p "$HOME/.local"
          rm -f "$HOME/.local/lib/liblsfg-vk.so" \
                "$HOME/.local/share/vulkan/implicit_layer.d/VkLayer_LS_frame_generation.json"
          tar -xJf "$LSFG_TMP/lsfg-vk-2.0.0.tar.xz" -C "$HOME/.local"
          chmod +x "$HOME/.local/bin/lsfg-vk-cli" "$HOME/.local/bin/lsfg-vk-ui" 2>/dev/null || true
          echo "[OK] Installed lsfg-vk 2.0.0 Vulkan layer into ~/.local (no sudo, SteamOS-update safe)."
          LSFG_LAYER_OK=1
        else
          echo "[WARN] lsfg-vk archive checksum mismatch (expected $LSFG_SHA256, got $GOT_SHA); skipping lsfg-vk."
        fi
      else
        echo "[WARN] Could not download lsfg-vk 2.0.0 from $LSFG_URL; skipping Vulkan FG setup."
      fi
    fi

    if [ "$LSFG_LAYER_OK" -eq 1 ]; then
      if [ -z "$LSFG_DLL_PATH" ]; then
        LS_INFO="$(detect_lossless_scaling)"
        LSFG_DLL_STATE="${LS_INFO%%|*}"
        LSFG_DLL_PATH="${LS_INFO#*|}"
      fi

      mkdir -p "$HOME/.config/lsfg-vk"
      LSFG_CONF="$HOME/.config/lsfg-vk/conf.toml"
      if [ -f "$LSFG_CONF" ] && [ ! -f "$LSFG_CONF.orig.bak" ]; then
        cp "$LSFG_CONF" "$LSFG_CONF.orig.bak"
      fi

      python3 - "$LSFG_CONF" "$LSFG_DLL_PATH" "$APPID" <<'PYEOF'
import json, os, sys
from pathlib import Path

conf_path = Path(sys.argv[1])
dll_path = sys.argv[2]
appid = sys.argv[3]

try:
    import tomllib
except ImportError:
    tomllib = None

def toml_val(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False).replace("\x7f", "\\u007f")
    if isinstance(v, list):
        return "[ " + ", ".join(toml_val(x) for x in v) + " ]"
    return str(v)

global_cfg = {"dll": "", "allow_fp16": True}
profiles = {}

if conf_path.is_file() and tomllib is not None:
    raw_text = conf_path.read_text(encoding="utf-8", errors="ignore")
    try:
        parsed = tomllib.loads(raw_text)
        if parsed.get("version") == 2:
            g = parsed.get("global", {})
            global_cfg["dll"] = str(g.get("dll", "") or "")
            global_cfg["allow_fp16"] = bool(g.get("allow_fp16", True))
            for p in parsed.get("profile", []):
                name = str(p.get("name", ""))
                active_in = p.get("active_in", [])
                if isinstance(active_in, str):
                    active_in = [active_in]
                active_in = [str(x) for x in active_in if str(x)]
                if appid in active_in and len(active_in) == 1:
                    continue
                if name or active_in:
                    profiles[name] = {
                        "active_in": active_in,
                        "pacing_mode": str(p.get("pacing_mode", "vsync")),
                        "multiplier": int(p.get("multiplier", 2)),
                        "flow_scale": float(p.get("flow_scale", 0.8)),
                        "performance_mode": bool(p.get("performance_mode", False)),
                        "override_present_mode": bool(p.get("override_present_mode", True)),
                        "preserve_swapchain_image_count": bool(p.get("preserve_swapchain_image_count", False)),
                    }
        else:
            v1_bak = conf_path.with_suffix(".toml.v1.bak")
            if not v1_bak.exists():
                v1_bak.write_text(raw_text, encoding="utf-8")
    except Exception:
        pass

if dll_path and (not global_cfg["dll"] or not Path(global_cfg["dll"]).is_file()):
    global_cfg["dll"] = dll_path

profiles["Star Wars: Zero Company"] = {
    "active_in": [appid],
    "pacing_mode": "vsync",
    "multiplier": 2,
    "flow_scale": 0.75,
    "performance_mode": True,
    "override_present_mode": True,
    "preserve_swapchain_image_count": False,
}

lines = ["version = 2", "", "[global]"]
if global_cfg["dll"]:
    lines.append(f"dll = {toml_val(global_cfg['dll'])}")
lines.append(f"allow_fp16 = {toml_val(global_cfg['allow_fp16'])}")

for name in sorted(profiles.keys()):
    p = profiles[name]
    lines.extend(["", "[[profile]]", f"name = {toml_val(name)}"])
    if p["active_in"]:
        lines.append(f"active_in = {toml_val(p['active_in'])}")
    lines.extend([
        f"pacing_mode = {toml_val(p['pacing_mode'])}",
        f"multiplier = {p['multiplier']}",
        f"flow_scale = {p['flow_scale']}",
        f"performance_mode = {toml_val(p['performance_mode'])}",
        f"override_present_mode = {toml_val(p['override_present_mode'])}",
        f"preserve_swapchain_image_count = {toml_val(p['preserve_swapchain_image_count'])}",
    ])

conf_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
PYEOF

      if "$HOME/.local/bin/lsfg-vk-cli" validate --config "$LSFG_CONF" >/dev/null 2>&1; then
        echo "[OK] Configured & validated ~/.config/lsfg-vk/conf.toml (AppID $APPID -> 2x, Performance Mode, Flow Scale 0.75, FP16)."
        LSFG_STATUS="ok"
      else
        echo "[OK] Wrote ~/.config/lsfg-vk/conf.toml (AppID $APPID -> 2x, Performance Mode, Flow Scale 0.75, FP16)."
        LSFG_STATUS="ok"
      fi

      if [ "$LSFG_DLL_STATE" = "READY" ]; then
        echo "[OK] Detected Lossless Scaling lsfg-vk.dll at: $LSFG_DLL_PATH"
      elif [ "$LSFG_DLL_STATE" = "NEED_BETA" ]; then
        echo "[ACTION NEEDED] Lossless Scaling found, but it is not on the 'lsfg-vk' beta branch yet!"
        echo "                In Steam: Lossless Scaling -> Properties -> Betas -> select 'lsfg-vk'"
        echo "                (Path $LSFG_DLL_PATH is already pre-configured — just switch beta & play!)"
      else
        echo "[NOTE] Lossless Scaling not found in Steam libraries yet."
        echo "       Install Lossless Scaling on Steam (beta: 'lsfg-vk'), or re-run with --mako for FREE frame gen!"
      fi
    fi
  fi
fi

echo ""
echo "=================================================================="
if [ "$NO_FRAMEGEN" = "1" ]; then
  echo "INSTALLATION COMPLETE! (v3.3 - Native Scalability + Deck Options Menu, No Frame Gen)"
elif [ "$MAKO_STATUS" = "ok" ]; then
  echo "INSTALLATION COMPLETE! (v3.3 - Native Scalability + Deck Options Menu + FREE MAKO FG 2x)"
elif [ "$LSFG_STATUS" = "ok" ]; then
  echo "INSTALLATION COMPLETE! (v3.3 - Native Scalability + Deck Options Menu + lsfg-vk 2x)"
else
  echo "INSTALLATION COMPLETE! (v3.3 - Native Scalability + Deck Options Menu)"
fi
echo ""
echo "FINAL STEP - In Steam -> Star Wars: Zero Company -> Properties ->"
echo "General -> Launch Options, set:"
echo ""
if [ "$MAKO_STATUS" = "ok" ]; then
  echo '  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ~/.local/bin/mako-launch %command%'
  echo ""
  echo "  (No paid Lossless Scaling needed! mako-launch automatically isolates Gamescope WSI"
  echo "   and disables competing lsfg-vk layers so MAKO FG V1.34 runs cleanly.)"
  echo "  (Tip: Add DISABLE_MAKO=1 anytime to compare native vs 2x.)"
  echo "  (Options -> Graphics now unlocks native Low/Med/High/Epic tiers + Steam Deck Optimization!)"
elif [ "$LSFG_STATUS" = "ok" ]; then
  echo '  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ENABLE_GAMESCOPE_WSI=0 DXVK_HDR=0 %command%'
  echo ""
  echo "  (UE4SS/dwmapi=n,b is no longer needed! version=n,b loads the native C++20"
  echo "   engine optimizer; RADV_PERFTEST=gpl cuts shader stutter; ENABLE_GAMESCOPE_WSI=0"
  echo "   DXVK_HDR=0 enables smooth lsfg-vk 2x.)"
  echo "  (Options -> Graphics now unlocks native Low/Med/High/Epic tiers + Steam Deck Optimization!)"
  if [ "$LSFG_DLL_STATE" = "NEED_BETA" ]; then
    echo ""
    echo "ONE-TIME LOSSLESS SCALING STEP:"
    echo "  In Steam -> Lossless Scaling -> Properties -> Betas -> select 'lsfg-vk'"
    echo "  Wait for the tiny download to finish, then launch Zero Company!"
  elif [ "$LSFG_DLL_STATE" = "MISSING" ]; then
    echo ""
    echo "TO ACTIVATE 2x FRAME GEN:"
    echo "  1. Install Lossless Scaling on Steam -> Properties -> Betas -> 'lsfg-vk'"
    echo "  2. Re-run this install command (or use --mako for FREE MAKO FG 2x)."
  fi
  echo ""
  echo "  Tip: Add DISABLE_LSFGVK=1 to Launch Options anytime to compare native vs 2x."
else
  echo '  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl %command%'
  echo ""
  echo "  (UE4SS/dwmapi=n,b is no longer needed! Native only, no frame gen.)"
  echo "  (Options -> Graphics now unlocks native Low/Med/High/Epic tiers + Steam Deck Optimization!)"
fi
echo "=================================================================="
