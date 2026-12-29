param(
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Star Wars Zero Company"
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$LocalCfg = Join-Path $env:LOCALAPPDATA "SWZeroCompany\Saved\Config\Windows"
$ReleaseZipUrl = "https://github.com/leviritchie/zero-company-steam-deck/releases/latest/download/SWZeroCompany_SteamDeck60.zip"

if (-not (Test-Path (Join-Path $GameDir "SWZeroCompany"))) {
    $candidates = @(
        "C:\Program Files (x86)\Steam\steamapps\common\Star Wars Zero Company",
        "D:\SteamLibrary\steamapps\common\Star Wars Zero Company",
        "V:\SteamLibrary\steamapps\common\Star Wars Zero Company"
    )
    foreach ($c in $candidates) {
        if (Test-Path (Join-Path $c "SWZeroCompany")) { $GameDir = $c; break }
    }
}
if (-not (Test-Path (Join-Path $GameDir "SWZeroCompany"))) {
    throw "Game directory not found: $GameDir. Pass -GameDir '<path>'."
}

$PayloadDir = $Root
$TempDir = $null
$NeedDownload = -not (
    (Test-Path (Join-Path $PayloadDir "Layer1_Pak_And_Config\GameDir\SWZeroCompany\Content\Paks\~mods\ZZZ_SteamDeckV3_Meshes_P.utoc")) -and
    (Test-Path (Join-Path $PayloadDir "Layer2_Runtime_Optimizer\GameDir\SWZeroCompany\Binaries\Win64\version.dll"))
)
if ($NeedDownload) {
    Write-Host "Downloading latest v3.3 release bundle from GitHub Releases..."
    $TempDir = Join-Path $env:TEMP ("swzc_deck60_" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $TempDir | Out-Null
    $zipPath = Join-Path $TempDir "bundle.zip"
    Invoke-WebRequest -Uri $ReleaseZipUrl -OutFile $zipPath -UseBasicParsing
    Expand-Archive -Path $zipPath -DestinationPath (Join-Path $TempDir "ext") -Force
    $sub = Join-Path $TempDir "ext\SWZeroCompany_SteamDeck60"
    $PayloadDir = if (Test-Path $sub) { $sub } else { Join-Path $TempDir "ext" }
}

try {
    $ModsDst = Join-Path $GameDir "SWZeroCompany\Content\Paks\~mods"
    New-Item -ItemType Directory -Force -Path $ModsDst | Out-Null
    New-Item -ItemType Directory -Force -Path $LocalCfg | Out-Null

    foreach ($f in @("Engine.ini","DeviceProfiles.ini","Scalability.ini","GameUserSettings.ini")) {
        $dst = Join-Path $LocalCfg $f
        if ((Test-Path $dst) -and -not (Test-Path "$dst.orig.bak")) {
            Copy-Item $dst "$dst.orig.bak" -Force
            Write-Host "Backed up $f -> $f.orig.bak"
        }
    }

    # Archive legacy WindowsEngine.ini in BOTH Engine\Config and SWZeroCompany\Config
    foreach ($sub in @("Engine\Config","SWZeroCompany\Config")) {
        $sd = Join-Path $GameDir $sub
        if (Test-Path $sd) {
            Get-ChildItem $sd -Recurse -File -Filter "WindowsEngine.ini" -ErrorAction SilentlyContinue | ForEach-Object {
                Move-Item $_.FullName "$($_.FullName).old.bak" -Force
                Write-Host "[OK] Archived legacy $($_.FullName)"
            }
        }
    }

    # Remove legacy v2.0 mesh archive if present
    foreach ($old in @("ZZZ_SteamDeckV2_Meshes_P.utoc","ZZZ_SteamDeckV2_Meshes_P.ucas","ZZZ_SteamDeckV2_Meshes_P.pak")) {
        $op = Join-Path $ModsDst $old
        if (Test-Path $op) { Remove-Item $op -Force }
    }

    # Layer 1
    $ModsSrc = Join-Path $PayloadDir "Layer1_Pak_And_Config\GameDir\SWZeroCompany\Content\Paks\~mods"
    Copy-Item (Join-Path $ModsSrc "ZZZ_SteamDeck60_P.pak") (Join-Path $ModsDst "ZZZ_SteamDeck60_P.pak") -Force
    foreach ($meshFile in @("ZZZ_SteamDeckV3_Meshes_P.utoc","ZZZ_SteamDeckV3_Meshes_P.ucas","ZZZ_SteamDeckV3_Meshes_P.pak")) {
        $mp = Join-Path $ModsSrc $meshFile
        if (Test-Path $mp) {
            Copy-Item $mp (Join-Path $ModsDst $meshFile) -Force
        }
    }
    foreach ($cfg in @("Engine.ini","DeviceProfiles.ini","Scalability.ini")) {
        Copy-Item (Join-Path $PayloadDir "Layer1_Pak_And_Config\SavedConfig\Windows\$cfg") (Join-Path $LocalCfg $cfg) -Force
    }
    $gusDst = Join-Path $LocalCfg "GameUserSettings.ini"
    if (-not (Test-Path $gusDst)) {
        Copy-Item (Join-Path $PayloadDir "Layer1_Pak_And_Config\SavedConfig\Windows\GameUserSettings.ini") $gusDst -Force
    } else {
        $txt = Get-Content $gusDst -Raw
        $txt = [regex]::Replace($txt, '(?m)^UpscaleType=TAAU\s*$', 'UpscaleType=TAA')
        $txt = [regex]::Replace($txt, '(?m)^MinResolutionPercentage=100(\.0+)?\s*$', 'MinResolutionPercentage=50.000000')
        $txt = [regex]::Replace($txt, '(?m)^bCanApplyFrameGeneration=.*$', 'bCanApplyFrameGeneration=True')
        $txt = [regex]::Replace($txt, '(?m)^bUserDynResEnabled=.*$', 'bUserDynResEnabled=False')
        $txt = [regex]::Replace($txt, '(?m)^bUseDynamicResolution=.*$', 'bUseDynamicResolution=False')
        Set-Content -Path $gusDst -Value $txt -NoNewline
        Write-Host "[OK] Preserved existing GameUserSettings.ini (upscaling & personal settings kept)"
    }
    Write-Host "[OK] Installed Layer 1 (ZZZ_SteamDeck60_P.pak + ZZZ_SteamDeckV3_Meshes_P.* + Configs)"

    # Layer 2 (UE4SS-FREE native C++20 version.dll)
    $Win64Dst = Join-Path $GameDir "SWZeroCompany\Binaries\Win64"
    $L2Src = Join-Path $PayloadDir "Layer2_Runtime_Optimizer\GameDir\SWZeroCompany\Binaries\Win64"
    Copy-Item (Join-Path $L2Src "version.dll") (Join-Path $Win64Dst "version.dll") -Force

    # Migrate legacy SWZC_DeckOptimizer Lua users off UE4SS (keep UE4SS only if other mods exist)
    $Ue4ssDst = Join-Path $Win64Dst "ue4ss"
    if (Test-Path $Ue4ssDst) {
        $OldMod = Join-Path $Ue4ssDst "Mods\SWZC_DeckOptimizer"
        if (Test-Path $OldMod) {
            Remove-Item $OldMod -Recurse -Force
            Write-Host "[OK] Removed legacy SWZC_DeckOptimizer Lua mod"
        }
        $modsTxt = Join-Path $Ue4ssDst "Mods\mods.txt"
        if (Test-Path $modsTxt) {
            $c = Get-Content $modsTxt -Raw
            $c = [regex]::Replace($c, '(?m)^SWZC_DeckOptimizer\s*:\s*1', 'SWZC_DeckOptimizer : 0')
            Set-Content -Path $modsTxt -Value $c -NoNewline
        }
        $iniBak = Join-Path $Ue4ssDst "UE4SS-settings.ini.orig.bak"
        if (Test-Path $iniBak) {
            Move-Item $iniBak (Join-Path $Ue4ssDst "UE4SS-settings.ini") -Force
        }
        $otherMods = @()
        $modsDir = Join-Path $Ue4ssDst "Mods"
        if (Test-Path $modsDir) {
            $otherMods = Get-ChildItem $modsDir -Directory | Where-Object { $_.Name -ne "shared" }
        }
        if ($otherMods.Count -eq 0) {
            $dwm = Join-Path $Win64Dst "dwmapi.dll"
            if (Test-Path $dwm) { Remove-Item $dwm -Force }
            Remove-Item $Ue4ssDst -Recurse -Force
            Write-Host "[OK] Removed legacy UE4SS runtime (no other mods installed)"
        }
    }
    Write-Host "[OK] Installed Layer 2 (UE4SS-free native C++20 version.dll)"
    Write-Host "Done! v3.3 installed. Tip: Native scalability + Steam Deck Optimization menu unlocked in Options -> Graphics."
} finally {
    if ($TempDir -and (Test-Path $TempDir)) { Remove-Item -Recurse -Force $TempDir }
}
