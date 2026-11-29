<#
.SYNOPSIS
    Reproducible clean-room build script for RDNA 3 / RDNA 2 FSR 4.0.2 MLFG + Multi-Frame Generation (2x/3x/4x).

.DESCRIPTION
    Builds all shader transpilation/generation tools from source, extracts and transpiles the required
    shaders from the user's own official AMD FSR 4.0.2 DLL (zero proprietary binaries stored in Git),
    compiles the copyright-clean thin wrapper DLL (amd_fidelityfx_framegeneration_dx12.dll), and
    optionally builds & runs the lightweight 720p DX12 SwapChain verification suite.

.PARAMETER OrigDll
    Path to your official AMD FidelityFX FSR 4.0.2 amd_fidelityfx_framegeneration_dx12.dll.
    Required unless -SkipShaders is specified and build/generated/ already exists.

.PARAMETER DxcPath
    Optional explicit path to dxc.exe (DirectX Shader Compiler). Auto-detected from PATH / Windows SDK if omitted.

.PARAMETER MingwBin
    Optional path to MinGW-w64 / w64devkit bin directory containing g++.exe and windres.exe.

.PARAMETER SkipShaders
    Skip shader extraction, transpilation, and DXC compilation if build/generated/ already exists.

.PARAMETER RunTests
    Compile and execute the lightweight 720p DX12 SwapChain verification suite (2x, 3x, 4x + ResizeBuffers).

.PARAMETER Jobs
    Parallel worker count for DXC disassembly/compilation (default: 8).
#>
param(
    [string]$OrigDll = "",
    [string]$DxcPath = "",
    [string]$MingwBin = "",
    [switch]$SkipShaders,
    [switch]$RunTests,
    [int]$Jobs = 8
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

if ($MingwBin) {
    $env:PATH = "$MingwBin;" + $env:PATH
}

function Resolve-Tool([string]$Name, [string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path $Explicit)) { throw "Specified $Name not found: $Explicit" }
        return (Resolve-Path $Explicit).Path
    }
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    if ($Name -eq "dxc.exe") {
        $sdk = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe" -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
        if ($sdk) { return $sdk.FullName }
    }
    throw "Required tool '$Name' not found. Add it to PATH or pass -DxcPath / -MingwBin."
}

$Gxx     = Resolve-Tool "g++.exe" ""
$Windres = Resolve-Tool "windres.exe" ""
$Dxc     = if (!$SkipShaders) { Resolve-Tool "dxc.exe" $DxcPath } else { "" }

$BuildDir = Join-Path $RepoRoot "build"
$ToolsDir = Join-Path $BuildDir "tools"
$WorkDir  = Join-Path $BuildDir "work"
$GenDir   = Join-Path $BuildDir "generated"
$DistDir  = Join-Path $RepoRoot "dist"

$All4kDir    = Join-Path $WorkDir "all_4k"
$All4kLlDir  = Join-Path $WorkDir "all_4k_ll"
$IslandDir   = Join-Path $WorkDir "island"
$R3OptDir    = Join-Path $WorkDir "rdna3_opt"
$R2RawDir    = Join-Path $WorkDir "rdna2_raw"
$R2Dir       = Join-Path $WorkDir "rdna2"
$MfgWorkDir  = Join-Path $WorkDir "mfg"

foreach ($d in @($BuildDir, $ToolsDir, $WorkDir, $GenDir, $DistDir, $All4kDir, $All4kLlDir, $IslandDir, $R3OptDir, $R2RawDir, $R2Dir, $MfgWorkDir)) {
    New-Item -ItemType Directory -Path $d -Force | Out-Null
}

function Invoke-Checked([string]$Exe, [string[]]$ArgsList) {
    & $Exe @ArgsList
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed (exit=$LASTEXITCODE): $Exe $($ArgsList -join ' ')"
    }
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
        if ($job.OutFile) {
            [System.IO.File]::WriteAllText($job.OutFile, $job.StdoutTask.Result)
        }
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
        $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
        $stderrTask = $proc.StandardError.ReadToEndAsync()
        [void]$running.Add([pscustomobject]@{
            Proc = $proc; Label = $t.Label; OutFile = $t.OutFile;
            StdoutTask = $stdoutTask; StderrTask = $stderrTask
        })
    }
    foreach ($r in $running) {
        $r.Proc.WaitForExit()
        if (!(& $completeJob $r)) { $failed++ }
    }
    if ($failed -gt 0) { throw "DXC batch had $failed failure(s)." }
}

# 1. Build shader pipeline tools & generate shader artifacts
if (!$SkipShaders) {
    if (!$OrigDll -or !(Test-Path $OrigDll)) {
        throw "Provide -OrigDll <path_to_official_amd_fsr_402_dll> (or pass -SkipShaders if build/generated/ already exists)."
    }
    $OrigDllAbs = (Resolve-Path $OrigDll).Path

    Write-Host "[1/6] Building shader transpilation & generation tools..." -ForegroundColor Cyan
    $toolSources = @(
        "extract_4k_shaders",
        "transpile_fp8_island",
        "gen_rdna3_wmma",
        "gen_rdna3_fasternet",
        "transpile_rdna2_swm",
        "patch_rdna2_fast_swm",
        "gen_rdna2_conv",
        "gen_rdna2_fasternet",
        "pack_rdna2",
        "pack_shader_headers",
        "gen_mfg_pass190",
        "gen_mfg_overlay"
    )
    foreach ($name in $toolSources) {
        $src = Join-Path $RepoRoot "tools\$name.cpp"
        $exe = Join-Path $ToolsDir "$name.exe"
        Invoke-Checked $Gxx @("-O2", "-std=c++17", $src, "-static-libgcc", "-static-libstdc++", "-o", $exe)
    }

    Write-Host "[2/6] Extracting mlfi_4k_* DXBC shaders & disassembling with DXC..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "extract_4k_shaders.exe") @($OrigDllAbs, $All4kDir)

    $wmmaPasses = @(
        2,4,6,8,10,12,14,16,20,22,24,26,29,32,35,38,41,44,47,50,52,57,59,61,
        63,65,67,69,71,73,75,77,79,81,86,88,90,92,94,96,98,100,102,104,106,108,
        110,115,117,119,121,124,127,130,133,136,139,142,145,147,154,156,158,160,
        162,164,166,168,170,172,174,176,178,180,182,184,186,188
    )
    $islandPasses = 156..186
    $needLlPasses = ($wmmaPasses + $islandPasses) | Sort-Object -Unique

    $disTasks = @()
    foreach ($pn in $needLlPasses) {
        $dxbc = Join-Path $All4kDir "mlfi_4k_pass$pn.dxbc"
        $ll   = Join-Path $All4kLlDir "mlfi_4k_pass$pn.ll"
        $disTasks += [pscustomobject]@{
            Label   = "dumpbin pass$pn"
            Args    = "-dumpbin `"$dxbc`""
            OutFile = $ll
        }
    }
    Invoke-DxcBatch $disTasks $Jobs

    Write-Host "[3/6] Transpiling & compiling RDNA 3 FP16 Island (31 passes) + Optimized WMMA (27 passes)..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "transpile_fp8_island.exe") @($All4kLlDir, $IslandDir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna3_fasternet.exe")  @($IslandDir, "1", "4")
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna3_wmma.exe")       @($R3OptDir)

    $r3OptPasses = @(
        50,57,59,63,65,67,69,71,73,75,77,
        86,88,92,94,96,98,100,102,104,106,
        119,154,156,166,186,188
    )
    $compileTasks = @()
    foreach ($pn in $islandPasses) {
        $hlsl = Join-Path $IslandDir "mlfi_4k_pass${pn}_fp16.hlsl"
        $dxbc = Join-Path $IslandDir "mlfi_4k_pass${pn}_fp16.dxbc"
        $compileTasks += [pscustomobject]@{
            Label   = "island pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$dxbc`" `"$hlsl`""
            OutFile = $null
        }
    }
    foreach ($pn in $r3OptPasses) {
        $hlsl = Join-Path $R3OptDir "mlfi_4k_pass${pn}_r3opt.hlsl"
        $dxbc = Join-Path $R3OptDir "mlfi_4k_pass${pn}_r3opt.dxbc"
        $compileTasks += [pscustomobject]@{
            Label   = "r3opt pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$dxbc`" `"$hlsl`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $compileTasks $Jobs

    Invoke-Checked (Join-Path $ToolsDir "pack_shader_headers.exe") @("island", $IslandDir, (Join-Path $GenDir "island_shaders_4k.h"))
    Invoke-Checked (Join-Path $ToolsDir "pack_shader_headers.exe") @("r3opt",  $R3OptDir,  (Join-Path $GenDir "rdna3_opt_shaders.h"))

    Write-Host "[4/6] Transpiling & packing RDNA 2 Pure-SM6.6 Software-WMMA shaders (93 passes)..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "transpile_rdna2_swm.exe")  @($All4kLlDir, $R2RawDir)
    Invoke-Checked (Join-Path $ToolsDir "patch_rdna2_fast_swm.exe") @($R2RawDir, $R2Dir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_conv.exe")       @($R2Dir)
    Invoke-Checked (Join-Path $ToolsDir "gen_rdna2_fasternet.exe")  @($R2Dir)

    $r2Tasks = @()
    foreach ($pn in $wmmaPasses) {
        $hlsl = Join-Path $R2Dir "mlfi_4k_pass${pn}_rdna2.hlsl"
        $dxbc = Join-Path $R2Dir "mlfi_4k_pass${pn}_rdna2.dxbc"
        $r2Tasks += [pscustomobject]@{
            Label   = "rdna2 pass$pn"
            Args    = "-T cs_6_6 -E mlfi_4k_pass$pn -enable-16bit-types -O3 -Fo `"$dxbc`" `"$hlsl`""
            OutFile = $null
        }
    }
    Invoke-DxcBatch $r2Tasks $Jobs
    Invoke-Checked (Join-Path $ToolsDir "pack_rdna2.exe") @($R2Dir, $IslandDir, (Join-Path $GenDir "rdna2_shaders.bin"))

    Write-Host "[5/6] Compiling MFG parametric pass190 (t=0.25..0.75) & DX12 Home overlay..." -ForegroundColor Cyan
    Invoke-Checked (Join-Path $ToolsDir "gen_mfg_pass190.exe") @($Dxc, $MfgWorkDir, (Join-Path $GenDir "mfg_pass190_shaders.h"))
    Invoke-Checked (Join-Path $ToolsDir "gen_mfg_overlay.exe") @($Dxc, $MfgWorkDir, (Join-Path $GenDir "mfg_overlay_shader.h"))
}

# 2. Compile resource & thin wrapper DLL
Write-Host "[6/6] Compiling amd_fidelityfx_framegeneration_dx12.dll (Public Thin Wrapper)..." -ForegroundColor Cyan
$ResObj = Join-Path $BuildDir "version_res.o"
$OutDll = Join-Path $DistDir "amd_fidelityfx_framegeneration_dx12.dll"

Invoke-Checked $Windres @((Join-Path $RepoRoot "src\version.rc"), "-I", $GenDir, "-O", "coff", "-o", $ResObj)
Invoke-Checked $Gxx @(
    "-O2", "-std=c++17", "-shared",
    "-I", (Join-Path $RepoRoot "src"),
    "-I", $GenDir,
    (Join-Path $RepoRoot "src\wrapper.cpp"),
    (Join-Path $RepoRoot "src\exports.def"),
    $ResObj,
    "-ld3d12", "-ldxgi", "-luser32", "-lgdi32",
    "-static-libgcc", "-static-libstdc++",
    "-o", $OutDll
)

Copy-Item (Join-Path $RepoRoot "config\rdna3_mlfg.ini") (Join-Path $DistDir "rdna3_mlfg.ini") -Force
$dllHash = (Get-FileHash $OutDll -Algorithm SHA256).Hash.ToLower()
Set-Content (Join-Path $DistDir "SHA256SUMS.txt") "$dllHash  amd_fidelityfx_framegeneration_dx12.dll"
Write-Host "BUILD SUCCESS: $OutDll" -ForegroundColor Green
Write-Host "SHA-256:       $dllHash" -ForegroundColor Green

# 3. Optional lightweight 720p DX12 SwapChain verification suite
if ($RunTests) {
    Write-Host "[TEST] Building & running lightweight 720p DX12 SwapChain verification suite..." -ForegroundColor Cyan
    $TestExe = Join-Path $BuildDir "test_mfg_swapchain.exe"
    Invoke-Checked $Gxx @(
        "-O2", "-std=c++17",
        "-I", (Join-Path $RepoRoot "src"),
        "-I", $GenDir,
        "-I", (Join-Path $RepoRoot "third_party\ffx_sdk"),
        (Join-Path $RepoRoot "tests\test_mfg_swapchain.cpp"),
        "-ld3d12", "-ldxgi", "-luser32", "-lgdi32",
        "-static-libgcc", "-static-libstdc++",
        "-o", $TestExe
    )

    if (!$OrigDll -or !(Test-Path $OrigDll)) {
        Write-Warning "Skipping live test execution because -OrigDll was not provided."
    } else {
        $TestRunDir = Join-Path $BuildDir "test_run"
        New-Item -ItemType Directory -Path $TestRunDir -Force | Out-Null
        Copy-Item $OutDll (Join-Path $TestRunDir "amd_fidelityfx_framegeneration_dx12.dll") -Force
        Copy-Item $OrigDll (Join-Path $TestRunDir "amd_fidelityfx_framegeneration_dx12_orig.dll") -Force

        Push-Location $TestRunDir
        try {
            foreach ($mult in @(2, 3, 4)) {
                Set-Content "rdna3_mlfg.ini" "[Settings]`r`nFrameGenMultiplier=$mult`r`nAutoVrrCap=1`r`n"
                & $TestExe
                if ($LASTEXITCODE -ne 0) { throw "test_mfg_swapchain.exe failed for ${mult}x (exit=$LASTEXITCODE)" }
                $summary = Select-String -Path "rdna3_mlfg.log" -Pattern "SwapChain copies|Destroying SwapChain" | Select-Object -Last 2
                Write-Host "  [${mult}x PASS]" -ForegroundColor Green
                $summary | ForEach-Object { Write-Host "    $($_.Line)" }
            }
        } finally {
            Pop-Location
        }
    }
}
