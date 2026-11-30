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
    [switch]$Uninstall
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

# Prompt for game folder if not supplied
if (!$GameDir) {
    $GameDir = Read-Host "Oyun klasor yolunu yapistirin (veya klasoru install_game.bat uzerine surukleyin)"
}
$GameDir = $GameDir.Trim('"').Trim()
if (!$GameDir -or !(Test-Path $GameDir -PathType Container)) {
    Write-Host "[ERROR] Gecerli bir klasor bulunamadi: $GameDir" -ForegroundColor Red
    exit 1
}
$GameDir = (Resolve-Path $GameDir).Path

# Helper: check if a DLL is our own wrapper (by ProductName/InternalName or size < 4 MB)
function Test-IsOurWrapper([string]$DllPath) {
    if (!(Test-Path $DllPath)) { return $false }
    $len = (Get-Item $DllPath).Length
    if ($len -lt 4MB) {
        $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($DllPath)
        if ($fvi.FileDescription -like "*RDNA*" -or $fvi.ProductName -like "*RDNA*" -or $fvi.OriginalFilename -like "*mlfg*") {
            return $true
        }
    }
    return $false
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

# Verify global cache (%LOCALAPPDATA%\RDNA3-MLFG\) has fsr402_core.dll + (for RDNA 3/2) up-to-date v1.4.6 shader packs
$ShaderPackVer = "v1.4.6"
$coreCache = Join-Path $LocalCache "fsr402_core.dll"
$r3Cache   = Join-Path $LocalCache "rdna3_island.bin"
$r2Cache   = Join-Path $LocalCache "rdna2_shaders.bin"
$verCache  = Join-Path $LocalCache "shader_pack_ver.txt"

$hasCore   = Test-Path $coreCache
$packFresh = $isRdna4 -or ((Test-Path $verCache) -and ((Get-Content $verCache -Raw -ErrorAction SilentlyContinue).Trim() -eq $ShaderPackVer))
$hasPacks  = $isRdna4 -or ((Test-Path $r3Cache) -and (Test-Path $r2Cache) -and $packFresh)
if ($isRdna4) {
    Write-Host "[ALGILANDI] RDNA 4 (RX 9000) GPU -> Native FP8 MLFG + MFG-Only modu (shader transpilation gerekmiyor!)" -ForegroundColor Green
}

# Auto-locate official AMD FSR 4.0.2 core DLL (skipping our own small proxy wrapper!)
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
            if ((Test-Path $cand) -and !(Test-IsOurWrapper $cand) -and ((Get-Item $cand).Length -gt 10MB)) {
                $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($cand)
                if ($fvi.FileVersion -like "4.0.2.*") { $Fsr402Dll = $cand; break }
            }
        }
    }
    if (!$Fsr402Dll) {
        Write-Host ""
        Write-Host "[BILGI] Bilgisayarinizda henuz tek seferlik global FSR 4.0.2 onbellegi kurulmamis." -ForegroundColor Yellow
        Write-Host "Bu islem PC basina YALNIZCA 1 KEZ yapilir; ardindan 4.0.1 / 3.1.x ve tek-DLL oyunlara direkt kurulur." -ForegroundColor Yellow
        $Fsr402Dll = Read-Host "Resmi AMD FSR 4.0.2 (4.0.2.4555) 'amd_fidelityfx_framegeneration_dx12.dll' yolunu girin"
        $Fsr402Dll = $Fsr402Dll.Trim('"').Trim()
    }
    if (!$Fsr402Dll -or !(Test-Path $Fsr402Dll)) {
        Write-Host "[ERROR] Resmi AMD FSR 4.0.2 DLL bulunamadi. Once setup_shaders.bat ile 1 kez kurun." -ForegroundColor Red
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
        & $setupScript -OrigDll $Fsr402Dll -OutDir $LocalCache
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}

# If an older install left local rdna2_shaders.bin / rdna3_island.bin inside the game folder, refresh them so the game uses v1.4.6!
foreach ($oldBin in @("rdna2_shaders.bin", "rdna3_island.bin")) {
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
