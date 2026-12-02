<#
.SYNOPSIS
    Universal 1-Click Game Installer for RDNA 4 / 3 (3.5) / 2 FSR 4.0.2 MLFG + 2x/3x/4x/DFG MFG.

.DESCRIPTION
    Automatically detects your GPU architecture (RDNA 4 Native FP8 vs RDNA 3/3.5/2) and the game's FSR DLL layout:
      - On RDNA 4 (RX 9000): skips local shader transpilation completely — runs 100% Native AMD FP8 MLFG + our MFG layer!
      - On RDNA 3/3.5 & RDNA 2: uses the globally cached %LOCALAPPDATA%\RDNA3-MLFG\fsr402_core.dll + shader packs.
      1) Modular FG DLL (amd_fidelityfx_framegeneration_dx12.dll — any version: 4.0.2, 4.0.1, 3.1.x)
      2) Single Monolithic DLL (amd_fidelityfx_dx12.dll — no separate FG DLL! Routes Upscaler to .dll.old and FG/SwapChain to FSR 4.0.2 MLFG + MFG)
      3) FFX Loader only (amd_fidelityfx_loader_dx12.dll — places modular FG DLL alongside it)
#>
param(
    [string]$GameDir = "",
    [string]$Fsr402Dll = "",
    [switch]$Uninstall,
    [switch]$NoGui
)

$ErrorActionPreference = "Stop"
$ScriptDir  = $PSScriptRoot
$LocalCache = Join-Path $env:LOCALAPPDATA "RDNA3-MLFG"

Write-Host "=====================================================================" -ForegroundColor Cyan
Write-Host "  RDNA 4 / 3 / 2 FSR 4.0.2 MLFG + 2x/3x/4x/DFG Universal Installer" -ForegroundColor Cyan
Write-Host "=====================================================================" -ForegroundColor Cyan

# Locate our built Universal Proxy DLL
$ProxyDll = ""
foreach ($c in @(
    (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll"),
    (Join-Path $ScriptDir "..\dist\amd_fidelityfx_framegeneration_dx12.dll")
)) {
    if (Test-Path $c) { $ProxyDll = (Resolve-Path $c).Path; break }
}
if (!$ProxyDll) {
    Write-Host "[ERROR] Built proxy DLL 'amd_fidelityfx_framegeneration_dx12.dll' not found next to install_game script!" -ForegroundColor Red
    exit 1
}

function Show-GameFolderPicker() {
    if ($NoGui -or ![Environment]::UserInteractive) { return "" }
    try {
        Add-Type -AssemblyName System.Windows.Forms | Out-Null
        $top = New-Object System.Windows.Forms.Form
        $top.TopMost = $true
        $top.StartPosition = "Manual"
        $top.Location = New-Object System.Drawing.Point(-32000, -32000)
        $top.Size = New-Object System.Drawing.Size(1, 1)
        $top.ShowInTaskbar = $false

        $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
        $dlg.Description = "Oyun klasorunu secin / Select the game folder (e.g. Cyberpunk 2077, Crimson Desert)"
        $dlg.ShowNewFolderButton = $false
        $res = $dlg.ShowDialog($top)
        $picked = if ($res -eq [System.Windows.Forms.DialogResult]::OK) { $dlg.SelectedPath } else { "" }
        $dlg.Dispose()
        $top.Dispose()
        return $picked
    } catch {
        return ""
    }
}

function Show-Fsr402FilePicker() {
    if ($NoGui -or ![Environment]::UserInteractive) { return "" }
    try {
        Add-Type -AssemblyName System.Windows.Forms | Out-Null
        $top = New-Object System.Windows.Forms.Form
        $top.TopMost = $true
        $top.StartPosition = "Manual"
        $top.Location = New-Object System.Drawing.Point(-32000, -32000)
        $top.Size = New-Object System.Drawing.Size(1, 1)
        $top.ShowInTaskbar = $false

        $dlg = New-Object System.Windows.Forms.OpenFileDialog
        $dlg.Title = "Resmi AMD FSR 4.0.2 (~28.3 MB) DLL Secin / Select OFFICIAL AMD FSR 4.0.2 (~28.3 MB) DLL"
        $dlg.Filter = "AMD FSR 4.0.2 DLL (amd_fidelityfx_framegeneration_dx12.dll*)|amd_fidelityfx_framegeneration_dx12.dll*;fsr402_core.dll|All DLL/Backup Files (*.dll;*.old)|*.dll;*.old|All Files (*.*)|*.*"
        $dlg.CheckFileExists = $true
        $res = $dlg.ShowDialog($top)
        $picked = if ($res -eq [System.Windows.Forms.DialogResult]::OK) { $dlg.FileName } else { "" }
        $dlg.Dispose()
        $top.Dispose()
        return $picked
    } catch {
        return ""
    }
}

# Prompt for game folder via native Windows Folder Picker (fallback to console Read-Host)
if (!$GameDir) {
    Write-Host "Oyun klasoru secim penceresi aciliyor..." -ForegroundColor Cyan
    $GameDir = Show-GameFolderPicker
    if (!$GameDir -and [Environment]::UserInteractive -and !$NoGui) {
        $GameDir = Read-Host "Oyun klasor yolunu yapistirin (veya klasoru install_game.bat uzerine surukleyin)"
    }
}
$GameDir = $GameDir.Trim('"').Trim()
if ($GameDir -and (Test-Path $GameDir -PathType Leaf)) {
    # If the user accidentally selected the game .exe or a .dll inside the folder, use its parent folder!
    $GameDir = Split-Path $GameDir -Parent
}
if (!$GameDir -or !(Test-Path $GameDir -PathType Container)) {
    Write-Host "[ERROR] Gecerli bir oyun klasoru secilmedi: $GameDir" -ForegroundColor Red
    exit 1
}
$GameDir = (Resolve-Path $GameDir).Path

# Helper: check if a DLL is our own wrapper (by ProductName/FileDescription or size < 15 MB)
function Test-IsOurWrapper([string]$DllPath) {
    if (!(Test-Path $DllPath -PathType Leaf)) { return $false }
    $len = (Get-Item $DllPath).Length
    if ($len -lt 15MB) {
        $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($DllPath)
        if ($fvi.FileDescription -like "*RDNA*" -or $fvi.ProductName -like "*RDNA*" -or $fvi.OriginalFilename -like "*mlfg*" -or $fvi.LegalCopyright -like "*Zero Derived*") {
            return $true
        }
    }
    return $false
}

function Test-OfficialFsr402Dll([string]$DllPath) {
    if (!(Test-Path $DllPath -PathType Leaf)) { return $false }
    if ((Get-Item $DllPath).Length -lt 15MB) { return $false }
    if (Test-IsOurWrapper $DllPath) { return $false }
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($DllPath)
    return ($fvi.FileVersion -like "4.0.2.*")
}

function Find-OfficialFsr402InSteamAndUserDirs() {
    $steamRoots = [System.Collections.Generic.List[string]]::new()
    try {
        $regSteam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
        if ($regSteam) { $steamRoots.Add($regSteam.Replace("/", "\")) }
    } catch {}
    foreach ($defSteam in @("C:\Program Files (x86)\Steam", "C:\Program Files\Steam")) {
        if ((Test-Path $defSteam) -and !($steamRoots -contains $defSteam)) { $steamRoots.Add($defSteam) }
    }
    $scanDirs = [System.Collections.Generic.List[string]]::new()
    foreach ($sr in $steamRoots) {
        $c0 = Join-Path $sr "steamapps\common"
        if ((Test-Path $c0) -and !($scanDirs -contains $c0)) { $scanDirs.Add($c0) }
        $vdf = Join-Path $sr "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            $txt = Get-Content $vdf -Raw -ErrorAction SilentlyContinue
            foreach ($m in [regex]::Matches($txt, '"path"\s+"([^"]+)"')) {
                $common = Join-Path ($m.Groups[1].Value.Replace("\\", "\")) "steamapps\common"
                if ((Test-Path $common) -and !($scanDirs -contains $common)) { $scanDirs.Add($common) }
            }
        }
    }
    foreach ($dir in $scanDirs) {
        $hits = Get-ChildItem $dir -Recurse -Depth 3 -File -ErrorAction SilentlyContinue |
            Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12(\.dll\.old|_orig\.dll|\.dll)|fsr402_core\.dll)$") }
        foreach ($h in $hits) {
            if (Test-OfficialFsr402Dll $h.FullName) { return $h.FullName }
        }
    }
    foreach ($uDir in @((Join-Path $env:USERPROFILE "Downloads"), (Join-Path $env:USERPROFILE "Desktop"))) {
        if (Test-Path $uDir) {
            $hits = Get-ChildItem $uDir -Recurse -Depth 1 -File -ErrorAction SilentlyContinue |
                Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12(\.dll\.old|_orig\.dll|\.dll)|fsr402_core\.dll)$") }
            foreach ($h in $hits) {
                if (Test-OfficialFsr402Dll $h.FullName) { return $h.FullName }
            }
        }
    }
    return ""
}

# Helper: locate actual FSR DLL directory (also searches up to 3 levels deep e.g. Binaries\Win64, bin\x64)
function Find-TargetDir([string]$Root) {
    $patterns = @("amd_fidelityfx_framegeneration_dx12.dll", "amd_fidelityfx_dx12.dll", "amd_fidelityfx_loader_dx12.dll", "ffx_fsr3_x64.dll")
    foreach ($p in $patterns) {
        if (Test-Path (Join-Path $Root $p)) { return $Root }
    }
    $hits = Get-ChildItem $Root -Recurse -Depth 3 -File -ErrorAction SilentlyContinue |
        Where-Object { $patterns -contains $_.Name.ToLower() } |
        Select-Object -First 1
    if ($hits) { return $hits.DirectoryName }
    return $Root
}

$TargetDir = Find-TargetDir $GameDir
if ($TargetDir -ne $GameDir) {
    Write-Host "[ALGILANDI] FSR DLL alt klasorde bulundu: $TargetDir" -ForegroundColor Cyan
}

if ($Uninstall) {
    Write-Host "Kaldiriliyor (Uninstall): $TargetDir" -ForegroundColor Yellow
    foreach ($name in @("amd_fidelityfx_framegeneration_dx12.dll", "amd_fidelityfx_dx12.dll")) {
        $cur = Join-Path $TargetDir $name
        $bak = "$cur.old"
        $orig = Join-Path $TargetDir ($name -replace '\.dll$', '_orig.dll')
        if (Test-Path $bak) {
            Move-Item $bak $cur -Force
            Write-Host "  [GERI YUKLENDI] $name <- $name.old" -ForegroundColor Green
        } elseif (Test-Path $orig) {
            Move-Item $orig $cur -Force
            Write-Host "  [GERI YUKLENDI] $name <- $([IO.Path]::GetFileName($orig))" -ForegroundColor Green
        } elseif ((Test-Path $cur) -and (Test-IsOurWrapper $cur)) {
            Remove-Item $cur -Force
            Write-Host "  [SILINDI] $name (bizim proxy)" -ForegroundColor Green
        }
    }
    Write-Host "Kaldirma tamamlandi!" -ForegroundColor Green
    exit 0
}

# 1. Detect RDNA 4 (RX 9000) GPU — RDNA 4 runs native FP8 MLFG (MFG-only, zero shader packs needed!)
$isRdna4 = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object {
    ($_.Name -match "RX 90\d\d") -or ($_.PNPDeviceID -match "VEN_1002&DEV_75[5-9][0-9A-Fa-f]")
}).Count -gt 0

# Verify global cache (%LOCALAPPDATA%\RDNA3-MLFG\) has fsr402_core.dll + (for RDNA 3/2) up-to-date v1.5.4-preview.2 shader packs
$ShaderPackVer = "v1.5.4-preview.2"
$coreCache     = Join-Path $LocalCache "fsr402_core.dll"
$r3Cache       = Join-Path $LocalCache "rdna3_island.bin"
$r2Cache       = Join-Path $LocalCache "rdna2_shaders.bin"
$r2Int8Cache   = Join-Path $LocalCache "rdna2_int8_shaders.bin"
$r2Int8SCache  = Join-Path $LocalCache "rdna2_int8_static_shaders.bin"
$verCache      = Join-Path $LocalCache "shader_pack_ver.txt"

$hasCore   = Test-OfficialFsr402Dll $coreCache
$packFresh = $isRdna4 -or ((Test-Path $verCache) -and ((Get-Content $verCache -Raw -ErrorAction SilentlyContinue).Trim() -eq $ShaderPackVer))
$hasPacks  = $isRdna4 -or ((Test-Path $r3Cache) -and (Test-Path $r2Cache) -and (Test-Path $r2Int8Cache) -and (Test-Path $r2Int8SCache) -and $packFresh)
if ($isRdna4) {
    Write-Host "[ALGILANDI] RDNA 4 (RX 9000) GPU -> Native FP8 MLFG + MFG-Only modu (shader transpilation gerekmiyor!)" -ForegroundColor Green
}

# Auto-locate official AMD FSR 4.0.2 core DLL (~28.3 MB, skipping our own ~2 MB proxy wrapper!)
if (!$hasCore -or !$hasPacks) {
    if (!$Fsr402Dll) {
        $searchCands = @(
            $coreCache,
            (Join-Path $TargetDir "amd_fidelityfx_framegeneration_dx12.dll.old"),
            (Join-Path $TargetDir "amd_fidelityfx_framegeneration_dx12_orig.dll"),
            (Join-Path $TargetDir "amd_fidelityfx_framegeneration_dx12.dll"),
            (Join-Path $GameDir   "amd_fidelityfx_framegeneration_dx12.dll.old"),
            (Join-Path $GameDir   "amd_fidelityfx_framegeneration_dx12_orig.dll"),
            (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll.old"),
            (Join-Path $ScriptDir "fsr402_core.dll")
        )
        if (Test-Path $LocalCache) {
            $cachedOld = Get-ChildItem $LocalCache -Filter "amd_ffx_fg_402_*.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($cachedOld) { $searchCands += $cachedOld.FullName }
        }
        foreach ($cand in $searchCands) {
            if (Test-OfficialFsr402Dll $cand) { $Fsr402Dll = $cand; break }
        }
    }
    if (!$Fsr402Dll) {
        Write-Host "Resmi AMD FSR 4.0.2 (~28.3 MB) DLL Steam kutuphanelerinde araniyor..." -ForegroundColor Cyan
        $Fsr402Dll = Find-OfficialFsr402InSteamAndUserDirs
    }
    if (!$Fsr402Dll) {
        Write-Host ""
        Write-Host "[BILGI] Bilgisayarinizda henuz tek seferlik global FSR 4.0.2 onbellegi kurulmamis." -ForegroundColor Yellow
        Write-Host "  DIKKAT: ZIP icinden cikan ~2 MB'lik bizim proxy DLL'imizi DEGIL," -ForegroundColor Yellow
        Write-Host "  resmi ~28.3 MB'lik AMD FSR 4.0.2 (4.0.2.4555) DLL'ini secin!" -ForegroundColor Cyan
        $Fsr402Dll = Show-Fsr402FilePicker
        if (!$Fsr402Dll -and [Environment]::UserInteractive -and !$NoGui) {
            $Fsr402Dll = Read-Host "Resmi AMD FSR 4.0.2 (~28.3 MB) 'amd_fidelityfx_framegeneration_dx12.dll' yolunu girin"
            $Fsr402Dll = $Fsr402Dll.Trim('"').Trim()
        }
    }
    if (!$Fsr402Dll -or !(Test-Path $Fsr402Dll -PathType Leaf)) {
        Write-Host "[ERROR] Resmi AMD FSR 4.0.2 (~28.3 MB) DLL bulunamadi." -ForegroundColor Red
        exit 1
    }
    if (!(Test-OfficialFsr402Dll $Fsr402Dll)) {
        $szMB = [math]::Round((Get-Item $Fsr402Dll).Length / 1MB, 2)
        Write-Host "[HATA / ERROR] Secilen dosya resmi AMD FSR 4.0.2 (~28.3 MB) DLL'i DEGIL! ($Fsr402Dll — $szMB MB)" -ForegroundColor Red
        Write-Host "  ZIP icinden cikan ~2 MB'lik proxy DLL'i degil, resmi ~28.3 MB'lik AMD FSR 4.0.2 (4.0.2.4555) DLL'ini secin!" -ForegroundColor Yellow
        exit 1
    }
    if ($hasPacks -and !$hasCore) {
        New-Item -ItemType Directory -Path $LocalCache -Force | Out-Null
        Copy-Item $Fsr402Dll $coreCache -Force
        Write-Host "[GUNCELLEME] Mevcut $ShaderPackVer shader paketleri korundu; fsr402_core.dll aninda onbellege alindi!" -ForegroundColor Green
    } else {
        $setupScript = Join-Path $ScriptDir "setup_shaders.ps1"
        if (!(Test-Path $setupScript)) { $setupScript = Join-Path $ScriptDir "..\scripts\setup_shaders.ps1" }
        if ($hasCore -and !$packFresh) {
            Write-Host "[GUNCELLEME] Yeni $ShaderPackVer hizlandirilmis RDNA 2/3 shader paketleri otomatik yenileniyor (~15 sn)..." -ForegroundColor Cyan
        } else {
            Write-Host "Global FSR 4.0.2 cekirdek & shader onbellegi olusturuluyor..." -ForegroundColor Cyan
        }
        & $setupScript -OrigDll $Fsr402Dll -OutDir $LocalCache -NoGui:$NoGui
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}

# If an older install left local .bin packs inside the game folder, refresh them so the game uses $ShaderPackVer!
foreach ($oldBin in @("rdna2_shaders.bin", "rdna2_int8_shaders.bin", "rdna2_int8_static_shaders.bin", "rdna3_island.bin")) {
    $localBin = Join-Path $TargetDir $oldBin
    $cacheBin = Join-Path $LocalCache $oldBin
    if ((Test-Path $localBin) -and (Test-Path $cacheBin)) {
        Copy-Item $cacheBin $localBin -Force
        Write-Host "  [GUNCELLENDI] Oyun klasorundeki $oldBin -> $ShaderPackVer surumune yukseltildi" -ForegroundColor Green
    }
}

Write-Host "[OK] Global FSR 4.0.2 cekirdek & shader onbellegi hazir: $LocalCache" -ForegroundColor Green

$fgDll     = Join-Path $TargetDir "amd_fidelityfx_framegeneration_dx12.dll"
$monoDll   = Join-Path $TargetDir "amd_fidelityfx_dx12.dll"
$loaderDll = Join-Path $TargetDir "amd_fidelityfx_loader_dx12.dll"
$legacyDll = Join-Path $TargetDir "ffx_fsr3_x64.dll"

$installedTarget = ""
if (Test-Path $fgDll) {
    $isUpgrade = Test-IsOurWrapper $fgDll
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($fgDll)
    if ($isUpgrade) {
        Write-Host "[GUNCELLEME: MODULER FG DLL] Eski RDNA-MLFG proxy tespit edildi -> ustune temiz guncelleniyor (.dll.old ve .ini korunur!)" -ForegroundColor Cyan
    } else {
        Write-Host "[MOD 1: MODULER FG DLL] Bulundu: amd_fidelityfx_framegeneration_dx12.dll (Surum: $($fvi.FileVersion))" -ForegroundColor Cyan
        $bak = "$fgDll.old"
        if (!(Test-Path $bak)) {
            Move-Item $fgDll $bak -Force
            Write-Host "  Yedeklendi: amd_fidelityfx_framegeneration_dx12.dll -> .dll.old" -ForegroundColor Gray
        }
    }
    Copy-Item $ProxyDll $fgDll -Force
    $installedTarget = $fgDll
    if (!$isUpgrade -and $fvi.FileVersion -notlike "4.0.2.*") {
        Write-Host "  Not: Oyun 4.0.2 disi ($($fvi.FileVersion)) surumle gelmis -> Otomatik global fsr402_core.dll kullanilacak!" -ForegroundColor Green
    }
} elseif (Test-Path $monoDll) {
    $isUpgrade = Test-IsOurWrapper $monoDll
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($monoDll)
    if ($isUpgrade) {
        Write-Host "[GUNCELLEME: TEK-DLL MONOLITIK] Eski RDNA-MLFG proxy tespit edildi -> ustune temiz guncelleniyor (.dll.old ve .ini korunur!)" -ForegroundColor Cyan
    } else {
        Write-Host "[MOD 2: TEK-DLL MONOLITIK] Bulundu: amd_fidelityfx_dx12.dll (Surum: $($fvi.FileVersion))" -ForegroundColor Cyan
        $bak = "$monoDll.old"
        if (!(Test-Path $bak)) {
            Move-Item $monoDll $bak -Force
            Write-Host "  Yedeklendi: amd_fidelityfx_dx12.dll -> amd_fidelityfx_dx12.dll.old (Upscaler korunur!)" -ForegroundColor Gray
        }
    }
    Copy-Item $ProxyDll $monoDll -Force
    $installedTarget = $monoDll
    Write-Host "  Upscaler -> orijinal amd_fidelityfx_dx12.dll.old | FG + 2x/3x/4x/DFG -> global fsr402_core.dll!" -ForegroundColor Green
} elseif (Test-Path $loaderDll) {
    Write-Host "[MOD 3: FFX LOADER] Bulundu: amd_fidelityfx_loader_dx12.dll (ayri FG DLL yoktu)" -ForegroundColor Cyan
    Copy-Item $ProxyDll $fgDll -Force
    $installedTarget = $fgDll
    Write-Host "  Eklendi: amd_fidelityfx_framegeneration_dx12.dll (FFX Loader otomatik yukleyecek!)" -ForegroundColor Green
} elseif (Test-Path $legacyDll) {
    Write-Host ""
    Write-Host "[UYARI] Bu oyun eski FFX SDK 1.0 (ffx_fsr3_x64.dll) kullaniyor — yeni FFX API (ffxCreateContext) yok!" -ForegroundColor Yellow
    Write-Host "  Bu oyunlarda dogrudan DLL degisimi calismaz. OptiScaler ile FFX API (FSR 3.1 / 4) koprusu kurup" -ForegroundColor Yellow
    Write-Host "  ardindan OptiScaler klasorundeki amd_fidelityfx_framegeneration_dx12.dll uzerine kurabilirsiniz." -ForegroundColor Yellow
    exit 2
} else {
    Write-Host "[UYARI] Klasorde bilinen bir FSR DX12 DLL bulunamadi ($TargetDir)." -ForegroundColor Yellow
    Write-Host "  Oyunun .exe dosyasinin bulundugu alt klasoru (orn. Binaries\Win64 veya bin\x64) verdiginizden emin olun." -ForegroundColor Yellow
    exit 1
}

# Copy default rdna3_mlfg.ini if not already present
$iniSrc = Join-Path $ScriptDir "rdna3_mlfg.ini"
if (!(Test-Path $iniSrc)) { $iniSrc = Join-Path $ScriptDir "..\config\rdna3_mlfg.ini" }
$iniDst = Join-Path $TargetDir "rdna3_mlfg.ini"
if ((Test-Path $iniSrc) -and !(Test-Path $iniDst)) {
    Copy-Item $iniSrc $iniDst -Force
    Write-Host "  Eklendi: rdna3_mlfg.ini (Home tusu ile oyun ici DFG / 2x / 3x / 4x / VRR menusu!)" -ForegroundColor Gray
}

Write-Host ""
Write-Host "KURULUM BASARILI!" -ForegroundColor Green
Write-Host "  Yuklenen Proxy : $installedTarget" -ForegroundColor Green
Write-Host "  Global Cekirdek: $coreCache" -ForegroundColor Green
Write-Host "  Oyun ici menu  : HOME tusu (DFG / 2x / 3x / 4x + Otomatik/Manuel VRR Cap)" -ForegroundColor Cyan
Write-Host "  Kaldirmak icin : install_game.bat -Uninstall `"$TargetDir`"" -ForegroundColor Gray
