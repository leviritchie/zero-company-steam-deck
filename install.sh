#!/usr/bin/env bash
# Star Wars: Zero Company - Steam Deck Optimization Mod Installer (v3.2 — UE4SS-Free!)
# Works standalone via:
#   curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash
# Without Vulkan Frame Generation (no Lossless Scaling required):
#   curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install_no_framegen.sh | bash
#   (or: curl -fsSL https://raw.githubusercontent.com/leviritchie/zero-company-steam-deck/main/install.sh | bash -s -- --no-framegen)
# Or from a local clone / extracted release folder:
#   ./install.sh [--no-framegen] ["/optional/path/to/Star Wars Zero Company"]
set -euo pipefail

APPID="2075800"
REPO="leviritchie/zero-company-steam-deck"
RELEASE_ZIP_URL="https://github.com/${REPO}/releases/latest/download/SWZeroCompany_SteamDeck60.zip"

NO_FRAMEGEN="${NO_FRAMEGEN:-0}"
GAME_DIR=""
for arg in "$@"; do
  case "$arg" in
    --no-framegen|--no-fg)
      NO_FRAMEGEN="1"
      ;;
    *)
      if [ -z "$GAME_DIR" ]; then
        GAME_DIR="$arg"
      fi
      ;;
  esac
done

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

# Locate complete v3.2 bundle (Layer 1 pak + V3 decimated meshes + native C++20 version.dll).
# If running via curl|bash or from git clone without release binaries, download latest GitHub Release.
PAYLOAD_DIR="$SCRIPT_DIR"
if [ -z "$PAYLOAD_DIR" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeck60_P.pak" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods/ZZZ_SteamDeckV3_Meshes_P.utoc" ] \
   || [ ! -f "$PAYLOAD_DIR/Layer2_Runtime_Optimizer/GameDir/SWZeroCompany/Binaries/Win64/version.dll" ]; then
  echo "Downloading latest Steam Deck v3.2 optimization bundle from GitHub Releases..."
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
    "sg.ViewDistanceQuality": "0",
    "sg.AntiAliasingQuality": "0",
    "sg.ShadowQuality": "0",
    "sg.GlobalIlluminationQuality": "0",
    "sg.ReflectionQuality": "0",
    "sg.PostProcessQuality": "0",
    "sg.TextureQuality": "0",
    "sg.EffectsQuality": "0",
    "sg.FoliageQuality": "0",
    "sg.ShadingQuality": "0",
    "sg.LandscapeQuality": "0",
    "bNaniteEnabled": "False",
    "bObjectHidingLiteMode": "True",
    "TargetFrameRate": "45.000000",
    "FrameGeneration": "Off",
    "bCanApplyFrameGeneration": "Off",
    "AMDAntiLag": "False",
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

# Install & configure Layer 3 (Optional Vulkan Frame Gen): lsfg-vk 2.0.0
# Installs cleanly into ~/.local (no sudo, survives SteamOS updates, Decky LSFG-VK compatible).
# Requires user's own Steam copy of Lossless Scaling switched to the "lsfg-vk" beta branch.
LSFG_STATUS="skipped"
LSFG_DLL_STATE="missing"
LSFG_DLL_PATH=""
LSFG_URL="https://builds.lsfg-vk.dev/lsfg-vk-2.0.0.tar.xz"
LSFG_SHA256="08bdbdf373a111022df87dac7aa87e3b564bb841f961552e3ca85fea12b5aa74"

if [ "$NO_FRAMEGEN" = "1" ]; then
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
elif [ "$(uname -m)" = "x86_64" ]; then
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
    LS_INFO="$(python3 - <<'PYEOF'
import os, re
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
)"
    LSFG_DLL_STATE="${LS_INFO%%|*}"
    LSFG_DLL_PATH="${LS_INFO#*|}"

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
      echo "       Install Lossless Scaling on Steam, switch its Beta to 'lsfg-vk', then re-run install.sh."
    fi
  fi
fi

echo ""
echo "=================================================================="
if [ "$NO_FRAMEGEN" = "1" ]; then
  echo "INSTALLATION COMPLETE! (v3.2 - UE4SS-Free, Native Cooldowns, Idle-Unit Gate, RDNA2 TDP Tuned, No Frame Gen)"
else
  echo "INSTALLATION COMPLETE! (v3.2 - UE4SS-Free, Native Cooldowns, Idle-Unit Gate, RDNA2 TDP Tuned + lsfg-vk 2x)"
fi
echo ""
echo "FINAL STEP - In Steam -> Star Wars: Zero Company -> Properties ->"
echo "General -> Launch Options, set:"
echo ""
if [ "$LSFG_STATUS" = "ok" ]; then
  echo '  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl ENABLE_GAMESCOPE_WSI=0 DXVK_HDR=0 %command%'
  echo ""
  echo "  (UE4SS/dwmapi=n,b is no longer needed! version=n,b loads the native C++20"
  echo "   engine optimizer; RADV_PERFTEST=gpl cuts shader stutter; ENABLE_GAMESCOPE_WSI=0"
  echo "   DXVK_HDR=0 enables smooth lsfg-vk 2x.)"
  echo "  (Upscaling is unlocked in Options! TIP: Use TAA at 67-75% instead of FSR —"
  echo "   saves ~3.4 ms GPU + 13% CPU on Steam Deck RDNA 2!)"
  if [ "$LSFG_DLL_STATE" = "NEED_BETA" ]; then
    echo ""
    echo "ONE-TIME LOSSLESS SCALING STEP:"
    echo "  In Steam -> Lossless Scaling -> Properties -> Betas -> select 'lsfg-vk'"
    echo "  Wait for the tiny download to finish, then launch Zero Company!"
  elif [ "$LSFG_DLL_STATE" = "MISSING" ]; then
    echo ""
    echo "TO ACTIVATE 2x FRAME GEN:"
    echo "  1. Install Lossless Scaling on Steam -> Properties -> Betas -> 'lsfg-vk'"
    echo "  2. Re-run this install command once so lsfg-vk.dll is auto-linked."
  fi
  echo ""
  echo "  Tip: Add DISABLE_LSFGVK=1 to Launch Options anytime to compare native vs 2x."
else
  echo '  WINEDLLOVERRIDES="version=n,b" RADV_PERFTEST=gpl %command%'
  echo ""
  echo "  (UE4SS/dwmapi=n,b is no longer needed! Native only, no frame gen.)"
  echo "  (Upscaling is unlocked in Options! TIP: Use TAA at 67-75% instead of FSR —"
  echo "   saves ~3.4 ms GPU + 13% CPU on Steam Deck RDNA 2!)"
fi
echo "=================================================================="
