#!/usr/bin/env python3
"""
Cross-platform POSIX release ZIP packer for SWZeroCompany_SteamDeck60.zip.
Guarantees forward-slash paths, Unix 0755 permissions on .sh scripts (0644 otherwise),
and excludes repository-only directories (.git, src, .gitignore).
"""
import argparse
import os
import stat
import zipfile

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
TOP_DIR = "SWZeroCompany_SteamDeck60"
EXCLUDE_TOP_DIRS = {".git", "src", "__pycache__"}
EXCLUDE_FILES = {".gitignore"}
MESH_FILES = (
    "ZZZ_SteamDeckV3_Meshes_P.pak",
    "ZZZ_SteamDeckV3_Meshes_P.utoc",
    "ZZZ_SteamDeckV3_Meshes_P.ucas",
)


def add_dir(zf, posix_dir):
    dinfo = zipfile.ZipInfo(posix_dir + "/")
    dinfo.create_system = 3  # Unix
    dinfo.external_attr = (stat.S_IFDIR | 0o755) << 16 | 0x10
    zf.writestr(dinfo, b"")


def add_file(zf, full_path, arcname):
    assert "\\" not in arcname, f"Backslash in {arcname}"
    finfo = zipfile.ZipInfo.from_file(full_path, arcname=arcname)
    finfo.compress_type = zipfile.ZIP_DEFLATED
    finfo.create_system = 3  # Unix
    mode = 0o755 if arcname.endswith(".sh") else 0o644
    finfo.external_attr = (stat.S_IFREG | mode) << 16
    with open(full_path, "rb") as f:
        zf.writestr(finfo, f.read())


def main():
    ap = argparse.ArgumentParser(description="Pack SWZeroCompany_SteamDeck60.zip with POSIX metadata")
    ap.add_argument("--src-root", default=DEFAULT_REPO_ROOT, help="Repo or release staging directory")
    ap.add_argument("--out-zip", default=os.path.join(DEFAULT_REPO_ROOT, "SWZeroCompany_SteamDeck60.zip"), help="Output ZIP path")
    ap.add_argument("--version-dll", default=None, help="Optional compiled version.dll to inject at Layer2_Runtime_Optimizer/GameDir/SWZeroCompany/Binaries/Win64/version.dll")
    ap.add_argument("--meshes-dir", default=None, help="Optional dir containing ZZZ_SteamDeckV3_Meshes_P.{pak,utoc,ucas} to inject into Layer1_Pak_And_Config/.../~mods/")
    args = ap.parse_args()

    src_root = os.path.abspath(args.src_root)
    out_zip = os.path.abspath(args.out_zip)
    if os.path.exists(out_zip):
        os.remove(out_zip)

    dll_arc = f"{TOP_DIR}/Layer2_Runtime_Optimizer/GameDir/SWZeroCompany/Binaries/Win64/version.dll"
    mods_arc_dir = f"{TOP_DIR}/Layer1_Pak_And_Config/GameDir/SWZeroCompany/Content/Paks/~mods"
    mesh_arcs = {f"{mods_arc_dir}/{fn}": fn for fn in MESH_FILES}

    added_dirs = set()
    added_files = set()

    def ensure_parent_dirs(arcname, zf):
        parts = arcname.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            d = "/".join(parts[:i])
            if d not in added_dirs:
                added_dirs.add(d)
                add_dir(zf, d)

    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        added_dirs.add(TOP_DIR)
        add_dir(zf, TOP_DIR)

        for dirpath, dirnames, filenames in os.walk(src_root):
            rel_dir = os.path.relpath(dirpath, src_root)
            if rel_dir == ".":
                dirnames[:] = sorted(d for d in dirnames if d not in EXCLUDE_TOP_DIRS)
            else:
                dirnames[:] = sorted(d for d in dirnames if d != "__pycache__")
            filenames.sort()

            posix_dir = TOP_DIR if rel_dir == "." else TOP_DIR + "/" + rel_dir.replace("\\", "/")
            if posix_dir not in added_dirs:
                added_dirs.add(posix_dir)
                add_dir(zf, posix_dir)

            for fn in filenames:
                if rel_dir == "." and fn in EXCLUDE_FILES:
                    continue
                if os.path.abspath(os.path.join(dirpath, fn)) == out_zip:
                    continue
                arcname = posix_dir + "/" + fn
                if args.version_dll and fn.lower().endswith(".dll"):
                    continue
                if args.meshes_dir and arcname in mesh_arcs:
                    continue
                full = os.path.join(dirpath, fn)
                add_file(zf, full, arcname)
                added_files.add(arcname)

        if args.version_dll:
            if not os.path.isfile(args.version_dll):
                raise FileNotFoundError(f"version.dll not found: {args.version_dll}")
            ensure_parent_dirs(dll_arc, zf)
            add_file(zf, args.version_dll, dll_arc)
            added_files.add(dll_arc)

        if args.meshes_dir:
            for arc, fn in mesh_arcs.items():
                fp = os.path.join(args.meshes_dir, fn)
                if not os.path.isfile(fp):
                    raise FileNotFoundError(f"Missing mesh archive: {fp}")
                ensure_parent_dirs(arc, zf)
                add_file(zf, fp, arc)
                added_files.add(arc)

    # Verify zero backslashes and valid Unix modes on every entry
    with zipfile.ZipFile(out_zip, "r") as zf:
        for info in zf.infolist():
            assert "\\" not in info.filename, f"Found backslash: {info.filename}"
            assert not info.filename.startswith(f"{TOP_DIR}/src/"), f"Unexpected src/ entry: {info.filename}"
            assert not info.filename.startswith(f"{TOP_DIR}/.git/"), f"Unexpected .git/ entry: {info.filename}"
            assert info.create_system == 3, f"Bad create_system: {info.filename}"
            perm = (info.external_attr >> 16) & 0o777
            assert perm in (0o755, 0o644), f"Bad perm {oct(perm)}: {info.filename}"
        print(f"Verified {len(zf.infolist())} POSIX zip entries in {out_zip} ({os.path.getsize(out_zip):,} bytes)")


if __name__ == "__main__":
    main()
