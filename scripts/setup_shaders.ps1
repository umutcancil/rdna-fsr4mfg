<#
.SYNOPSIS
    Generates local RDNA 3 (rdna3_island.bin) and RDNA 2 (rdna2_shaders.bin) shader packs
    on the user's machine from their own official AMD FSR 4.0.2 DLL.

.DESCRIPTION
    Zero compiler (g++) required! Uses the bundled prebuilt transpiler tools and Microsoft DXC
    to generate compressed shader packs locally into %LOCALAPPDATA%\RDNA3-MLFG\ (shared across
    all games) and into the game folder.
#>
param(
    [string]$OrigDll = "",
    [string]$DxcPath = "",
    [string]$ToolsDir = "",
    [string]$OutDir = "",
    [int]$Jobs = 8,
    [switch]$NoCacheCopy
)

$ErrorActionPreference = "Stop"
$ScriptDir = $PSScriptRoot

# 1. Locate user's official AMD FSR 4.0.2 DLL (.dll.old, _orig.dll, fsr402_core.dll, or global cache)
$LocalCache = Join-Path $env:LOCALAPPDATA "RDNA3-MLFG"
if (!$OrigDll) {
    $candidates = @(
        (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll.old"),
        (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12_orig.dll"),
        (Join-Path $ScriptDir "fsr402_core.dll"),
        (Join-Path (Get-Location).Path "amd_fidelityfx_framegeneration_dx12.dll.old"),
        (Join-Path (Get-Location).Path "amd_fidelityfx_framegeneration_dx12_orig.dll"),
        (Join-Path (Get-Location).Path "fsr402_core.dll"),
        (Join-Path $LocalCache "fsr402_core.dll")
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { $OrigDll = $c; break }
    }
}
if (!$OrigDll -or !(Test-Path $OrigDll)) {
    Write-Host "Official AMD FSR 4.0.2 DLL not found automatically." -ForegroundColor Yellow
    Write-Host "Please drag-and-drop your official AMD FSR 4.0.2 (4.0.2.4555)" -ForegroundColor Yellow
    Write-Host "  'amd_fidelityfx_framegeneration_dx12.dll' onto setup_shaders.bat," -ForegroundColor Cyan
    Write-Host "or rename it to 'amd_fidelityfx_framegeneration_dx12.dll.old' in this folder." -ForegroundColor Yellow
    Write-Host "Note: You only need to do this ONCE on your PC; it will be cached globally in:" -ForegroundColor Gray
    Write-Host "  $LocalCache\fsr402_core.dll" -ForegroundColor Gray
    exit 1
}
$OrigDllAbs = (Resolve-Path $OrigDll).Path
$TargetDir = if ($OutDir) { $OutDir } else { Split-Path $OrigDllAbs -Parent }
Write-Host "Using official AMD DLL: $OrigDllAbs" -ForegroundColor Green

# Verify this is official AMD FSR 4.0.2 (4.0.2.4555) — NOT FSR 3.1.x or FSR 4.0.1!
$fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($OrigDllAbs)
$sha = (Get-FileHash $OrigDllAbs -Algorithm SHA256).Hash.ToLower()
Write-Host "  Detected FileVersion: $($fvi.FileVersion) | SHA-256: $sha" -ForegroundColor Gray
if ($fvi.FileVersion -notlike "4.0.2.*") {
    Write-Host ""
    Write-Host "[ERROR] Wrong AMD FSR Frame Generation DLL version!" -ForegroundColor Red
    Write-Host "  Found:    $($fvi.FileVersion) ($OrigDllAbs)" -ForegroundColor Red
    Write-Host "  Required: Official AMD FSR 4.0.2 (4.0.2.4555)" -ForegroundColor Yellow
    Write-Host "  Note: Many games ship with FSR 3.1.x or FSR 4.0.1 by default." -ForegroundColor Yellow
    Write-Host "  Please place an official AMD FSR 4.0.2 (4.0.2.4555) DLL as 'amd_fidelityfx_framegeneration_dx12.dll.old' and re-run setup_shaders.bat." -ForegroundColor Yellow
    exit 1
}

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
$LocalCache = Join-Path $env:LOCALAPPDATA "RDNA3-MLFG"
New-Item -ItemType Directory -Path $LocalCache -Force | Out-Null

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
foreach ($d in @($All4kDir, $All4kLlDir, $IslandDir, $R2RawDir, $R2Dir)) {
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

    Write-Host "[2/4] Building local RDNA 3 FP16 island pack (31 passes)..." -ForegroundColor Cyan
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

    Write-Host "[4/4] Caching shader packs & FSR 4.0.2 core DLL in $LocalCache (shared across ALL games)..." -ForegroundColor Cyan
    if (!$NoCacheCopy) {
        $r3Cache   = Join-Path $LocalCache "rdna3_island.bin"
        $r2Cache   = Join-Path $LocalCache "rdna2_shaders.bin"
        $coreCache = Join-Path $LocalCache "fsr402_core.dll"
        if ([IO.Path]::GetFullPath($r3Out) -ne [IO.Path]::GetFullPath($r3Cache)) { Copy-Item $r3Out $r3Cache -Force }
        if ([IO.Path]::GetFullPath($r2Out) -ne [IO.Path]::GetFullPath($r2Cache)) { Copy-Item $r2Out $r2Cache -Force }
        if ([IO.Path]::GetFullPath($OrigDllAbs) -ne [IO.Path]::GetFullPath($coreCache)) { Copy-Item $OrigDllAbs $coreCache -Force }
        Set-Content (Join-Path $LocalCache "shader_pack_ver.txt") "v1.4.5" -NoNewline
    }
    Write-Host "SUCCESS! Local shader packs & global FSR 4.0.2 core ready:" -ForegroundColor Green
    Write-Host "  - $r3Out" -ForegroundColor Green
    Write-Host "  - $r2Out" -ForegroundColor Green
    if (!$NoCacheCopy) {
        Write-Host "  - $(Join-Path $LocalCache 'fsr402_core.dll') (enables FSR 4.0.1/3.1.x & single-DLL games!)" -ForegroundColor Green
    }
} finally {
    if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force -ErrorAction SilentlyContinue }
}
