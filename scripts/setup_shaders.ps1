<#
.SYNOPSIS
    Generates local RDNA 3 (rdna3_island.bin) and RDNA 2 (rdna2_shaders.bin) shader packs
    on the user's machine from their own official AMD FSR 4.0.2 DLL (~28.3 MB).

.DESCRIPTION
    Zero compiler (g++) required! Auto-locates your official AMD FSR 4.0.2 DLL (or opens a
    Windows File Picker when double-clicked), verifies it is NOT our own ~2 MB proxy DLL,
    and generates compressed shader packs into %LOCALAPPDATA%\RDNA3-MLFG\ (shared across all games).
    On RDNA 4 (RX 9000), skips shader transpilation completely (native FP8, MFG-only).
#>
param(
    [string]$OrigDll = "",
    [string]$DxcPath = "",
    [string]$ToolsDir = "",
    [string]$OutDir = "",
    [int]$Jobs = 8,
    [switch]$NoCacheCopy,
    [switch]$NoGui,
    [switch]$ForceBuildPacks
)

$ErrorActionPreference = "Stop"
$ScriptDir  = $PSScriptRoot
$LocalCache = Join-Path $env:LOCALAPPDATA "RDNA3-MLFG"

Write-Host "=====================================================================" -ForegroundColor Cyan
Write-Host "  RDNA 4 / 3 / 2 FSR 4.0.2 MLFG + MFG — Global Shader & Core Setup" -ForegroundColor Cyan
Write-Host "=====================================================================" -ForegroundColor Cyan

function Test-IsOurProxyDll([string]$Path) {
    if (!(Test-Path $Path -PathType Leaf)) { return $false }
    $len = (Get-Item $Path).Length
    if ($len -lt 15MB) {
        $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
        if ($fvi.ProductName -like "*RDNA*" -or $fvi.FileDescription -like "*RDNA*" -or $fvi.LegalCopyright -like "*Zero Derived*") {
            return $true
        }
    }
    return $false
}

function Test-OfficialFsr402Dll([string]$Path) {
    if (!(Test-Path $Path -PathType Leaf)) { return $false }
    $len = (Get-Item $Path).Length
    if ($len -lt 15MB) { return $false }
    if (Test-IsOurProxyDll $Path) { return $false }
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
    return ($fvi.FileVersion -like "4.0.2.*")
}

function Find-OfficialFsr402InDir([string]$Dir, [int]$MaxDepth = 3) {
    if (!$Dir -or !(Test-Path $Dir -PathType Container)) { return "" }
    $names = @("amd_fidelityfx_framegeneration_dx12.dll.old", "amd_fidelityfx_framegeneration_dx12_orig.dll", "fsr402_core.dll", "amd_fidelityfx_framegeneration_dx12.dll")
    foreach ($n in $names) {
        $p = Join-Path $Dir $n
        if (Test-OfficialFsr402Dll $p) { return $p }
    }
    $hits = Get-ChildItem $Dir -Recurse -Depth $MaxDepth -File -ErrorAction SilentlyContinue |
        Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12(\.dll\.old|_orig\.dll|\.dll)|fsr402_core\.dll)$") }
    foreach ($h in $hits) {
        if (Test-OfficialFsr402Dll $h.FullName) { return $h.FullName }
    }
    return ""
}

function Find-OfficialFsr402Auto() {
    # 1) Fast local & cache checks
    $fastCands = @(
        (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll.old"),
        (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12_orig.dll"),
        (Join-Path $ScriptDir "fsr402_core.dll"),
        (Join-Path (Get-Location).Path "amd_fidelityfx_framegeneration_dx12.dll.old"),
        (Join-Path (Get-Location).Path "amd_fidelityfx_framegeneration_dx12_orig.dll"),
        (Join-Path (Get-Location).Path "fsr402_core.dll"),
        (Join-Path $LocalCache "fsr402_core.dll")
    )
    foreach ($c in $fastCands) {
        if (Test-OfficialFsr402Dll $c) { return $c }
    }

    Write-Host "Resmi AMD FSR 4.0.2 (~28.3 MB) DLL otomatik araniyor (Steam kutuphaneleri & Indirilenler)..." -ForegroundColor Cyan
    # 2) Steam libraries from libraryfolders.vdf (fast, targeted steamapps\common scan only)
    $steamRoots = [System.Collections.Generic.List[string]]::new()
    try {
        $regSteam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
        if ($regSteam) { $steamRoots.Add($regSteam.Replace("/", "\")) }
    } catch {}
    foreach ($defSteam in @("C:\Program Files (x86)\Steam", "C:\Program Files\Steam")) {
        if ((Test-Path $defSteam) -and !($steamRoots -contains $defSteam)) { $steamRoots.Add($defSteam) }
    }
    $libPaths = [System.Collections.Generic.List[string]]::new()
    foreach ($sr in $steamRoots) {
        if (Test-Path (Join-Path $sr "steamapps\common")) { $libPaths.Add((Join-Path $sr "steamapps\common")) }
        $vdf = Join-Path $sr "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            $txt = Get-Content $vdf -Raw -ErrorAction SilentlyContinue
            foreach ($m in [regex]::Matches($txt, '"path"\s+"([^"]+)"')) {
                $lp = $m.Groups[1].Value.Replace("\\", "\")
                $common = Join-Path $lp "steamapps\common"
                if ((Test-Path $common) -and !($libPaths -contains $common)) { $libPaths.Add($common) }
            }
        }
    }
    foreach ($commonDir in $libPaths) {
        $found = Find-OfficialFsr402InDir $commonDir 3
        if ($found) { return $found }
    }

    # 3) User Downloads / Desktop shallow check (depth 1)
    foreach ($uDir in @((Join-Path $env:USERPROFILE "Downloads"), (Join-Path $env:USERPROFILE "Desktop"))) {
        $found = Find-OfficialFsr402InDir $uDir 1
        if ($found) { return $found }
    }
    return ""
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

# 1. Locate user's official AMD FSR 4.0.2 DLL (~28.3 MB)
if ($OrigDll) {
    $OrigDll = $OrigDll.Trim('"').Trim()
    if (Test-Path $OrigDll -PathType Container) {
        $inDir = Find-OfficialFsr402InDir $OrigDll 3
        if ($inDir) {
            $OrigDll = $inDir
        } else {
            Write-Host "[HATA / ERROR] Verilen klasorde resmi AMD FSR 4.0.2 (~28.3 MB) DLL bulunamadi: $OrigDll" -ForegroundColor Red
            exit 1
        }
    }
}

if (!$OrigDll) {
    $OrigDll = Find-OfficialFsr402Auto
}

if (!$OrigDll -or !(Test-Path $OrigDll -PathType Leaf)) {
    Write-Host ""
    Write-Host "[BILGI] Resmi AMD FSR 4.0.2 (~28.3 MB) DLL otomatik bulunamadi." -ForegroundColor Yellow
    Write-Host "  DIKKAT: ZIP icinden cikan ~2 MB'lik bizim proxy DLL'imizi DEGIL," -ForegroundColor Yellow
    Write-Host "  resmi ~28.3 MB'lik AMD FSR 4.0.2 (4.0.2.4555) 'amd_fidelityfx_framegeneration_dx12.dll' dosyasini secin!" -ForegroundColor Cyan
    Write-Host "  (Oyun klasorunuzden veya AMD FidelityFX SDK 2.x icinden alabilirsiniz.)" -ForegroundColor Gray
    Write-Host ""
    $picked = Show-Fsr402FilePicker
    if ($picked) {
        $OrigDll = $picked
    } elseif ([Environment]::UserInteractive -and !$NoGui) {
        $typed = Read-Host "Resmi AMD FSR 4.0.2 (~28.3 MB) DLL (veya FSR 4.0.2 oyun klasoru) yolunu yapistirin"
        $typed = $typed.Trim('"').Trim()
        if ($typed -and (Test-Path $typed -PathType Container)) {
            $OrigDll = Find-OfficialFsr402InDir $typed 3
        } else {
            $OrigDll = $typed
        }
    }
}

if (!$OrigDll -or !(Test-Path $OrigDll -PathType Leaf)) {
    Write-Host "[HATA / ERROR] Resmi AMD FSR 4.0.2 DLL secilmedi veya bulunamadi." -ForegroundColor Red
    exit 1
}

$OrigDllAbs = (Resolve-Path $OrigDll).Path
$OrigSize   = (Get-Item $OrigDllAbs).Length
$OrigSizeMB = [math]::Round($OrigSize / 1MB, 2)
$fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($OrigDllAbs)
$sha = (Get-FileHash $OrigDllAbs -Algorithm SHA256).Hash.ToLower()

Write-Host "Using DLL: $OrigDllAbs ($OrigSizeMB MB)" -ForegroundColor Green
Write-Host "  Detected FileVersion: $($fvi.FileVersion) | SHA-256: $sha" -ForegroundColor Gray

# Strict validation: reject our own ~2 MB proxy DLL with a crystal-clear message!
if ((Test-IsOurProxyDll $OrigDllAbs) -or ($OrigSize -lt 15MB)) {
    Write-Host ""
    Write-Host "=====================================================================" -ForegroundColor Red
    Write-Host "[HATA / ERROR] YANLIS DLL SECILDI! (Bu projenin kendi ~2 MB proxy DLL'i)" -ForegroundColor Red
    Write-Host "  You selected THIS project's own proxy DLL ($OrigSizeMB MB), NOT AMD's official DLL!" -ForegroundColor Red
    Write-Host "=====================================================================" -ForegroundColor Red
    Write-Host "  Secilen / Selected : $OrigDllAbs ($OrigSizeMB MB)" -ForegroundColor Yellow
    Write-Host "  Gerekli / Required : Resmi AMD FSR 4.0.2 (4.0.2.4555, ~28.3 MB / 29,679,376 B)" -ForegroundColor Cyan
    Write-Host ""
    Write-Host "  Cozum / Fix:" -ForegroundColor White
    Write-Host "   - ZIP arsivinden cikan ~2 MB'lik DLL'i DEGIL, resmi AMD FSR 4.0.2" -ForegroundColor Gray
    Write-Host "     destekli bir oyunun orijinal ~28.3 MB'lik 'amd_fidelityfx_framegeneration_dx12.dll'" -ForegroundColor Gray
    Write-Host "     dosyasini (veya yedeklediginiz .dll.old dosyasini) secin." -ForegroundColor Gray
    exit 1
}

if ($fvi.FileVersion -notlike "4.0.2.*") {
    Write-Host ""
    Write-Host "[HATA / ERROR] Yanlis AMD FSR Frame Generation DLL surumu!" -ForegroundColor Red
    Write-Host "  Bulunan / Found    : $($fvi.FileVersion) ($OrigDllAbs)" -ForegroundColor Red
    Write-Host "  Gerekli / Required : Resmi AMD FSR 4.0.2 (4.0.2.4555, ~28.3 MB)" -ForegroundColor Yellow
    Write-Host "  Not: Bircok oyun varsayilan olarak FSR 3.1.x veya FSR 4.0.1 ile gelir." -ForegroundColor Gray
    Write-Host "  Lutfen resmi AMD FSR 4.0.2 (4.0.2.4555) DLL dosyasini secip tekrar calistirin." -ForegroundColor Yellow
    exit 1
}

# Detect RDNA 4 (RX 9000): zero local shader packs needed! Just cache fsr402_core.dll and exit cleanly.
New-Item -ItemType Directory -Path $LocalCache -Force | Out-Null
$isRdna4 = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object {
    ($_.Name -match "RX 90\d\d") -or ($_.PNPDeviceID -match "VEN_1002&DEV_75[5-9][0-9A-Fa-f]")
}).Count -gt 0
$isCustomOutDir = $OutDir -and ([IO.Path]::GetFullPath($OutDir).TrimEnd('\') -ne [IO.Path]::GetFullPath($LocalCache).TrimEnd('\'))
if ($isRdna4 -and !$ForceBuildPacks -and !$isCustomOutDir) {
    $coreCache = Join-Path $LocalCache "fsr402_core.dll"
    if (!$NoCacheCopy -and ([IO.Path]::GetFullPath($OrigDllAbs) -ne [IO.Path]::GetFullPath($coreCache))) {
        Copy-Item $OrigDllAbs $coreCache -Force
    }
    Write-Host ""
    Write-Host "[OK] RDNA 4 (RX 9000) GPU algilandi!" -ForegroundColor Green
    Write-Host "  RDNA 4 kartlarda donanimsal FP8 dogal calistigi icin yerel .bin shader paketine GEREK YOKTUR." -ForegroundColor Green
    Write-Host "  Resmi cekirdek onbellege alindi: $coreCache" -ForegroundColor Cyan
    Write-Host "  Simdi dogrudan install_game.bat ile oyunlariniza kurabilirsiniz!" -ForegroundColor Cyan
    exit 0
}

# Default output directory is ALWAYS %LOCALAPPDATA%\RDNA3-MLFG\ (always writable, shared by all games)
$TargetDir = if ($OutDir) { $OutDir } else { $LocalCache }
New-Item -ItemType Directory -Path $TargetDir -Force | Out-Null

# 2. Locate tools_bin directory
if (!$ToolsDir) {
    foreach ($td in @((Join-Path $ScriptDir "tools_bin"), (Join-Path $ScriptDir "..\build\tools"))) {
        if (Test-Path (Join-Path $td "extract_4k_shaders.exe")) { $ToolsDir = (Resolve-Path $td).Path; break }
    }
}
if (!$ToolsDir -or !(Test-Path (Join-Path $ToolsDir "extract_4k_shaders.exe"))) {
    throw "Transpiler tools not found in 'tools_bin\'. Ensure you extracted the full release archive."
}

# 3. Locate Microsoft dxc.exe (local -> PATH -> Windows SDK -> %LOCALAPPDATA%\RDNA3-MLFG\dxc -> auto-download)
function Find-Dxc([string]$Explicit) {
    if ($Explicit -and (Test-Path $Explicit)) { return (Resolve-Path $Explicit).Path }
    $localCand = @(
        (Join-Path $ScriptDir "dxc\bin\x64\dxc.exe"),
        (Join-Path $ScriptDir "dxc\dxc.exe"),
        (Join-Path $LocalCache "dxc\bin\x64\dxc.exe")
    )
    foreach ($p in $localCand) { if (Test-Path $p) { return $p } }
    $cmd = Get-Command "dxc.exe" -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $sdk = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1
    if ($sdk) { return $sdk.FullName }
    return ""
}

$Dxc = Find-Dxc $DxcPath
if (!$Dxc) {
    Write-Host "Microsoft DirectX Shader Compiler (dxc.exe) not found locally." -ForegroundColor Yellow
    Write-Host "Downloading official Microsoft DXC release (open-source) to $LocalCache\dxc..." -ForegroundColor Cyan
    $dxcUrl = "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2502/dxc_2025_02_20.zip"
    $dxcZip = Join-Path $LocalCache "dxc.zip"
    $dxcDir = Join-Path $LocalCache "dxc"
    Invoke-WebRequest -Uri $dxcUrl -OutFile $dxcZip -UseBasicParsing
    if (Test-Path $dxcDir) { Remove-Item $dxcDir -Recurse -Force }
    Expand-Archive -Path $dxcZip -DestinationPath $dxcDir -Force
    Remove-Item $dxcZip -Force -ErrorAction SilentlyContinue
    $Dxc = Join-Path $dxcDir "bin\x64\dxc.exe"
    if (!(Test-Path $Dxc)) { throw "Failed to locate dxc.exe inside downloaded archive." }
}
Write-Host "Using DXC: $Dxc" -ForegroundColor Green

# 4. Prepare temp working directory
$WorkDir = Join-Path $env:TEMP ("rdna_mlfg_setup_" + [guid]::NewGuid().ToString("N").Substring(0, 8))
$All4kDir   = Join-Path $WorkDir "all_4k"
$All4kLlDir = Join-Path $WorkDir "all_4k_ll"
$IslandDir  = Join-Path $WorkDir "island"
$R2RawDir   = Join-Path $WorkDir "rdna2_raw"
$R2Dir      = Join-Path $WorkDir "rdna2"
$R2Int8Dir  = Join-Path $WorkDir "rdna2_int8"
$R2Int8SDir = Join-Path $WorkDir "rdna2_int8_static"
foreach ($d in @($All4kDir, $All4kLlDir, $IslandDir, $R2RawDir, $R2Dir, $R2Int8Dir, $R2Int8SDir)) {
    New-Item -ItemType Directory -Path $d -Force | Out-Null
}

function Invoke-Checked([string]$Exe, [string[]]$ArgsList) {
    & $Exe @ArgsList
    if ($LASTEXITCODE -ne 0) { throw "Tool failed (exit=$LASTEXITCODE): $Exe" }
}

function Invoke-DxcBatch([array]$Tasks, [int]$MaxJobs) {
    $running = [System.Collections.ArrayList]::new()
    $failed = 0
    $completeJob = {
        param($job)
        if ($job.Proc.ExitCode -ne 0) {
            $errText = $job.StderrTask.Result
            Write-Error "DXC failed ($($job.Label)): exit=$($job.Proc.ExitCode)`n$errText"
            return $false
        }
        if ($job.OutFile) { [System.IO.File]::WriteAllText($job.OutFile, $job.StdoutTask.Result) }
        return $true
    }
    foreach ($t in $Tasks) {
        while ($running.Count -ge $MaxJobs) {
            Start-Sleep -Milliseconds 25
            for ($i = $running.Count - 1; $i -ge 0; $i--) {
                if ($running[$i].Proc.HasExited) {
                    if (!(& $completeJob $running[$i])) { $failed++ }
                    $running.RemoveAt($i)
                }
            }
        }
        $psi = [System.Diagnostics.ProcessStartInfo]::new()
        $psi.FileName = $Dxc
        $psi.Arguments = $t.Args
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $proc = [System.Diagnostics.Process]::Start($psi)
        [void]$running.Add([pscustomobject]@{
            Proc = $proc; Label = $t.Label; OutFile = $t.OutFile;
            StdoutTask = $proc.StandardOutput.ReadToEndAsync();
            StderrTask = $proc.StandardError.ReadToEndAsync()
        })
    }
    foreach ($r in $running) {
        $r.Proc.WaitForExit()
        if (!(& $completeJob $r)) { $failed++ }
    }
    if ($failed -gt 0) { throw "DXC batch had $failed failure(s)." }
}

try {
    Write-Host "[1/4] Extracting mlfi_4k_* shaders & disassembling locally..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "extract_4k_shaders.exe") @($OrigDllAbs, $All4kDir)

    $extractedCount = (Get-ChildItem $All4kDir -Filter "mlfi_4k_pass*.dxbc" -ErrorAction SilentlyContinue).Count
    if ($extractedCount -lt 180) {
        throw "Expected 191 official AMD FSR 4.0.2 MLFG shaders, but found only $extractedCount! Ensure you selected the official ~28.3 MB AMD FSR 4.0.2 (4.0.2.4555) DLL."
    }

    $wmmaPasses = @(
        2,4,6,8,10,12,14,16,20,22,24,26,29,32,35,38,41,44,47,50,52,57,59,61,
        63,65,67,69,71,73,75,77,79,81,86,88,90,92,94,96,98,100,102,104,106,108,
        110,115,117,119,121,124,127,130,133,136,139,142,145,147,154,156,158,160,
        162,164,166,168,170,172,174,176,178,180,182,184,186,188
    )
    $islandPasses = 156..186
    $needLl = ($wmmaPasses + $islandPasses) | Sort-Object -Unique

    $disTasks = foreach ($pn in $needLl) {
        [pscustomobject]@{
            Label   = "dumpbin pass$pn"
            Args    = "-dumpbin `"$(Join-Path $All4kDir "mlfi_4k_pass$pn.dxbc")`""
            OutFile = (Join-Path $All4kLlDir "mlfi_4k_pass$pn.ll")
        }
    }
    Invoke-DxcBatch $disTasks $Jobs

    Write-Host "[2/4] Building local RDNA 3 / 3.5 FP16 island pack (31 passes)..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "transpile_fp8_island.exe") @($All4kLlDir, $IslandDir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna3_fasternet.exe")  @($IslandDir, "1", "4")
    $islTasks = foreach ($pn in $islandPasses) {
        [pscustomobject]@{
            Label   = "island pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$(Join-Path $IslandDir "mlfi_4k_pass${pn}_fp16.dxbc")`" `"$(Join-Path $IslandDir "mlfi_4k_pass${pn}_fp16.hlsl")`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $islTasks $Jobs

    $r3Out = Join-Path $TargetDir "rdna3_island.bin"
    Invoke-Checked (Join-Path $ToolsDir "pack_island.exe") @($IslandDir, $r3Out)

    Write-Host "[3/4] Building local RDNA 2 Pure-SM6.6 shader pack (93 passes)..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "transpile_rdna2_swm.exe")  @($All4kLlDir, $R2RawDir)
    Invoke-Checked (Join-Path $ToolsDir "patch_rdna2_fast_swm.exe") @($R2RawDir, $R2Dir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_conv.exe")       @($R2Dir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_fasternet.exe")  @($R2Dir)
    $r2Tasks = foreach ($pn in $wmmaPasses) {
        [pscustomobject]@{
            Label   = "rdna2 pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$(Join-Path $R2Dir "mlfi_4k_pass${pn}_rdna2.dxbc")`" `"$(Join-Path $R2Dir "mlfi_4k_pass${pn}_rdna2.hlsl")`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $r2Tasks $Jobs

    $r2Out = Join-Path $TargetDir "rdna2_shaders.bin"
    Invoke-Checked (Join-Path $ToolsDir "pack_rdna2.exe") @($R2Dir, $IslandDir, $r2Out)

    Write-Host "[3b/4] Building experimental RDNA 2 INT8 DP4A (lossy) shader pack (57 INT8 + 36 FP16 passes)..." -ForegroundColor Cyan
    Copy-Item (Join-Path $R2Dir "*.dxbc") $R2Int8Dir -Force
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_conv.exe")       @($R2Int8Dir, "--int8")
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_fasternet.exe")  @($R2Int8Dir, "--int8")
    $r2Int8Passes = @(
        4,6,12,14,22,24,26,29,32,35,38,41,44,47,50,57,59,61,63,65,67,69,71,73,75,77,79,
        86,88,90,92,94,96,98,100,102,104,106,108,115,117,119,
        121,124,127,130,133,136,139,142,145,154,156,158,160,162,164,
        166,168,170,172,174,176,178,180,182,184,186
    )
    $r2Int8Tasks = foreach ($pn in $r2Int8Passes) {
        [pscustomobject]@{
            Label   = "rdna2-int8 pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$(Join-Path $R2Int8Dir "mlfi_4k_pass${pn}_rdna2.dxbc")`" `"$(Join-Path $R2Int8Dir "mlfi_4k_pass${pn}_rdna2.hlsl")`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $r2Int8Tasks $Jobs

    $r2Int8Out = Join-Path $TargetDir "rdna2_int8_shaders.bin"
    Invoke-Checked (Join-Path $ToolsDir "pack_rdna2.exe") @($R2Int8Dir, $IslandDir, $r2Int8Out, "--int8")

    Write-Host "[3c/4] Building experimental RDNA 2 INT8-STATIC (aggressive PTQ) shader pack..." -ForegroundColor Cyan
    Copy-Item (Join-Path $R2Dir "*.dxbc") $R2Int8SDir -Force
    $R2Int8SOddDir = Join-Path $R2Int8SDir "odd"
    New-Item -ItemType Directory -Path $R2Int8SOddDir -Force | Out-Null
    Copy-Item (Join-Path $IslandDir "mlfi_4k_pass*_fp16.dxbc") $R2Int8SOddDir -Force
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_conv.exe")       @($R2Int8SDir, "--int8-static")
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_fasternet.exe")  @($R2Int8SDir, "--int8-static")
    $r2Int8STasks = @()
    foreach ($pn in $r2Int8Passes) {
        $r2Int8STasks += [pscustomobject]@{
            Label   = "rdna2-int8-static pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$(Join-Path $R2Int8SDir "mlfi_4k_pass${pn}_rdna2.dxbc")`" `"$(Join-Path $R2Int8SDir "mlfi_4k_pass${pn}_rdna2.hlsl")`""
            OutFile = $null
        }
    }
    foreach ($pn in @(159, 161, 163, 169, 171, 173, 175, 179, 181, 183)) {
        $r2Int8STasks += [pscustomobject]@{
            Label   = "rdna2-int8-static odd-noop pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -O3 -Fo `"$(Join-Path $R2Int8SOddDir "mlfi_4k_pass${pn}_fp16.dxbc")`" `"$(Join-Path $R2Int8SDir "mlfi_4k_pass${pn}_fp16.hlsl")`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $r2Int8STasks $Jobs

    $r2Int8SOut = Join-Path $TargetDir "rdna2_int8_static_shaders.bin"
    Invoke-Checked (Join-Path $ToolsDir "pack_rdna2.exe") @($R2Int8SDir, $R2Int8SOddDir, $r2Int8SOut, "--int8-static")

    Write-Host "[4/4] Caching shader packs & FSR 4.0.2 core DLL in $LocalCache (shared across ALL games)..." -ForegroundColor Cyan
    if (!$NoCacheCopy) {
        $r3Cache      = Join-Path $LocalCache "rdna3_island.bin"
        $r2Cache      = Join-Path $LocalCache "rdna2_shaders.bin"
        $r2Int8Cache  = Join-Path $LocalCache "rdna2_int8_shaders.bin"
        $r2Int8SCache = Join-Path $LocalCache "rdna2_int8_static_shaders.bin"
        $coreCache    = Join-Path $LocalCache "fsr402_core.dll"
        if ([IO.Path]::GetFullPath($r3Out) -ne [IO.Path]::GetFullPath($r3Cache))            { Copy-Item $r3Out $r3Cache -Force }
        if ([IO.Path]::GetFullPath($r2Out) -ne [IO.Path]::GetFullPath($r2Cache))            { Copy-Item $r2Out $r2Cache -Force }
        if ([IO.Path]::GetFullPath($r2Int8Out) -ne [IO.Path]::GetFullPath($r2Int8Cache))    { Copy-Item $r2Int8Out $r2Int8Cache -Force }
        if ([IO.Path]::GetFullPath($r2Int8SOut) -ne [IO.Path]::GetFullPath($r2Int8SCache))  { Copy-Item $r2Int8SOut $r2Int8SCache -Force }
        if ([IO.Path]::GetFullPath($OrigDllAbs) -ne [IO.Path]::GetFullPath($coreCache))     { Copy-Item $OrigDllAbs $coreCache -Force }
        Set-Content (Join-Path $LocalCache "shader_pack_ver.txt") "v1.5.4-preview" -NoNewline
    }
    Write-Host "SUCCESS! Local shader packs & global FSR 4.0.2 core ready:" -ForegroundColor Green
    Write-Host "  - $r3Out" -ForegroundColor Green
    Write-Host "  - $r2Out" -ForegroundColor Green
    Write-Host "  - $r2Int8Out (Experimental Safe Dynamic INT8 DP4A: RDNA2Int8=1)" -ForegroundColor Green
    Write-Host "  - $r2Int8SOut (Experimental Aggressive Static INT8 DP4A: RDNA2Int8=2)" -ForegroundColor Green
    if (!$NoCacheCopy) {
        Write-Host "  - $(Join-Path $LocalCache 'fsr402_core.dll') (enables FSR 4.0.1/3.1.x & single-DLL games!)" -ForegroundColor Green
    }
} finally {
    if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force -ErrorAction SilentlyContinue }
}
