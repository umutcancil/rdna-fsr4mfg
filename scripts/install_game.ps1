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
Write-Host "  NoExcuse (noexcuse-fg) — RDNA 4 / 3 / 2 MLFG 2x-6x / DFG Installer" -ForegroundColor Cyan
Write-Host "=====================================================================" -ForegroundColor Cyan

# Check if user opened install_game.bat directly inside an unextracted Windows ZIP preview
if ($ScriptDir -match '(?i)\\Temp[0-9]*_' -or $ScriptDir -match '(?i)\\AppData\\Local\\Temp\\Temp') {
    Write-Host "[ERROR] ZIP archive has not been extracted! Extract all files to a folder first." -ForegroundColor Red
    if (!$NoGui -and [Environment]::UserInteractive) {
        try {
            Add-Type -AssemblyName System.Windows.Forms | Out-Null
            [System.Windows.Forms.MessageBox]::Show(
                "Please extract the downloaded ZIP archive to a folder first ('Extract All'), then run install_game.bat from the extracted folder.",
                "Extract ZIP First", "OK", "Error") | Out-Null
        } catch {}
    }
    exit 1
}

# Locate our built Universal Proxy DLL (only needed for install/update)
$ProxyDll = ""
if (!$Uninstall) {
    foreach ($c in @(
        (Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll"),
        (Join-Path $ScriptDir "..\dist\amd_fidelityfx_framegeneration_dx12.dll")
    )) {
        if (Test-Path $c) { $ProxyDll = (Resolve-Path $c).Path; break }
    }
    if (!$ProxyDll) {
        Write-Host "[ERROR] Built proxy DLL 'amd_fidelityfx_framegeneration_dx12.dll' not found next to install_game script!" -ForegroundColor Red
        if (!$NoGui -and [Environment]::UserInteractive) {
            try {
                Add-Type -AssemblyName System.Windows.Forms | Out-Null
                [System.Windows.Forms.MessageBox]::Show(
                    "amd_fidelityfx_framegeneration_dx12.dll was not found in this folder. Make sure you extracted the entire ZIP archive.",
                    "Missing Proxy DLL", "OK", "Error") | Out-Null
            } catch {}
        }
        exit 1
    }
}

function Show-GameExeOrFolderPicker() {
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
        $dlg.Title = "Select Game .EXE (or FSR DLL inside the game folder)"
        $dlg.Filter = "Game EXE or FSR DLL (*.exe;*.dll)|*.exe;amd_fidelityfx*.dll;ffx_fsr3_x64.dll|All Files (*.*)|*.*"
        $dlg.CheckFileExists = $true
        $dlg.DereferenceLinks = $true
        if (Test-Path "C:\Program Files (x86)") { $dlg.InitialDirectory = "C:\Program Files (x86)" }
        $res = $dlg.ShowDialog($top)
        $picked = if ($res -eq [System.Windows.Forms.DialogResult]::OK) { $dlg.FileName } else { "" }
        $dlg.Dispose()
        $top.Dispose()
        if ($picked -and (Test-Path $picked -PathType Leaf)) { return (Split-Path $picked -Parent) }
        return $picked
    } catch {
        return ""
    }
}

$AmdSdkUrl    = "https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0"
$AmdSdkZipUrl = "https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/archive/refs/tags/v2.4.0.zip"

function Download-SdkFileRobust([string]$Url, [string]$OutFile, [long]$MinBytes = 150MB) {
    if (Test-Path $OutFile) { Remove-Item $OutFile -Force -ErrorAction SilentlyContinue }
    try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 -bor 0x3000 }
    catch { try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 } catch {} }

    $curlExe = Join-Path $env:SystemRoot "System32\curl.exe"
    if (Test-Path $curlExe) {
        $progFlag = if ($NoGui -or ![Environment]::UserInteractive) { "-sS" } else { "-#" }
        & $curlExe -fL --retry 3 --retry-delay 2 --connect-timeout 20 $progFlag -o $OutFile $Url
        if ($LASTEXITCODE -eq 0 -and (Test-Path $OutFile) -and (Get-Item $OutFile).Length -ge $MinBytes) { return $true }
        Remove-Item $OutFile -Force -ErrorAction SilentlyContinue
    }
    try {
        Invoke-WebRequest -Uri $Url -OutFile $OutFile -UseBasicParsing -TimeoutSec 600
        if ((Test-Path $OutFile) -and (Get-Item $OutFile).Length -ge $MinBytes) { return $true }
    } catch {}
    Remove-Item $OutFile -Force -ErrorAction SilentlyContinue
    try {
        $wc = New-Object System.Net.WebClient
        $wc.Headers.Add("User-Agent", "NoExcuse-FG/1.5")
        $wc.DownloadFile($Url, $OutFile)
        $wc.Dispose()
        if ((Test-Path $OutFile) -and (Get-Item $OutFile).Length -ge $MinBytes) { return $true }
    } catch {}
    Remove-Item $OutFile -Force -ErrorAction SilentlyContinue
    return $false
}

function Download-OfficialFsr402FromSdk() {
    $tmpZip = Join-Path $env:TEMP "FidelityFX-SDK-2.4.0.zip"
    Write-Host ""
    Write-Host "[DOWNLOADING] Official AMD FidelityFX SDK v2.4.0 (~242 MB, open-source GitHub)..." -ForegroundColor Cyan
    Write-Host "  Source: $AmdSdkZipUrl" -ForegroundColor Gray
    Write-Host "  (Only the official 28.3 MB FSR 4.0.2 DLL will be extracted; the temp ZIP is auto-removed.)" -ForegroundColor Gray
    if (Download-SdkFileRobust $AmdSdkZipUrl $tmpZip 150MB) {
        $ext = Expand-OfficialFsr402FromZip $tmpZip
        Remove-Item $tmpZip -Force -ErrorAction SilentlyContinue
        if ($ext) {
            Write-Host "[OK] Official AMD FSR 4.0.2 DLL extracted successfully!" -ForegroundColor Green
            return $ext
        }
    }
    Remove-Item $tmpZip -Force -ErrorAction SilentlyContinue
    return ""
}

function Show-TopMessageBox([string]$Text, [string]$Title, [string]$Buttons = "OK", [string]$Icon = "Information") {
    if ($NoGui -or ![Environment]::UserInteractive) { return "Cancel" }
    try {
        Add-Type -AssemblyName System.Windows.Forms | Out-Null
        $top = New-Object System.Windows.Forms.Form
        $top.TopMost = $true
        $top.StartPosition = "Manual"
        $top.Location = New-Object System.Drawing.Point(-32000, -32000)
        $top.Size = New-Object System.Drawing.Size(1, 1)
        $top.ShowInTaskbar = $false
        $btnEnum  = [System.Windows.Forms.MessageBoxButtons]::$Buttons
        $iconEnum = [System.Windows.Forms.MessageBoxIcon]::$Icon
        $res = [System.Windows.Forms.MessageBox]::Show($top, $Text, $Title, $btnEnum, $iconEnum)
        $top.Dispose()
        return $res.ToString()
    } catch {
        return "Cancel"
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
        $dlg.Title = "Select Official AMD FSR 4.0.2 DLL (~28.3 MB) or FidelityFX-SDK .ZIP"
        $dlg.Filter = "AMD FSR 4.0.2 DLL or SDK ZIP (*.dll;*.old;*.zip)|amd_fidelityfx_framegeneration_dx12.dll*;fsr402_core.dll;*.zip|All DLL/Backup Files (*.dll;*.old)|*.dll;*.old|All Files (*.*)|*.*"
        $dlDir = Join-Path $env:USERPROFILE "Downloads"
        if (Test-Path $dlDir) { $dlg.InitialDirectory = $dlDir }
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

function Expand-OfficialFsr402FromZip([string]$ZipPath) {
    if (!$ZipPath -or !(Test-Path $ZipPath -PathType Leaf)) { return "" }
    try {
        Add-Type -AssemblyName System.IO.Compression.FileSystem | Out-Null
        $zip = [System.IO.Compression.ZipFile]::OpenRead($ZipPath)
        try {
            $match = $zip.Entries | Where-Object {
                ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12\.dll|fsr402_core\.dll)$")
            } | Select-Object -First 1
            if (!$match) { return "" }
            $extDir = Join-Path $env:TEMP "rdna_mlfg_sdk_extract"
            New-Item -ItemType Directory -Path $extDir -Force | Out-Null
            $outDll = Join-Path $extDir "amd_fidelityfx_framegeneration_dx12.dll"
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($match, $outDll, $true)
            if (Test-OfficialFsr402Dll $outDll) { return $outDll }
            return ""
        } finally {
            $zip.Dispose()
        }
    } catch {
        return ""
    }
}

# Normalize $GameDir if already provided via CLI / drag-and-drop (do NOT open game picker yet!)
$PreGameDir = ""
$PreTargetDir = ""
if ($GameDir) {
    $PreGameDir = $GameDir.Trim('"').Trim()
    if ($PreGameDir -and (Test-Path $PreGameDir -PathType Leaf)) {
        $PreGameDir = Split-Path $PreGameDir -Parent
    }
    if ($PreGameDir -and (Test-Path $PreGameDir -PathType Container)) {
        $PreGameDir = (Resolve-Path $PreGameDir).Path
    } else {
        $PreGameDir = ""
    }
}

# Helper: check if a DLL is our own wrapper (by ProductName/FileDescription or size < 15 MB)
function Test-IsOurWrapper([string]$DllPath) {
    if (!(Test-Path $DllPath -PathType Leaf)) { return $false }
    $len = (Get-Item $DllPath).Length
    if ($len -lt 15MB) {
        $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($DllPath)
        if ($fvi.FileDescription -like "*NoExcuse*" -or $fvi.ProductName -like "*NoExcuse*" -or $fvi.FileDescription -like "*RDNA*" -or $fvi.ProductName -like "*RDNA*" -or $fvi.OriginalFilename -like "*mlfg*" -or $fvi.LegalCopyright -like "*Zero Derived*" -or $fvi.LegalCopyright -like "*versodv*") {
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

function Find-OfficialFsr402InUserDownloads() {
    foreach ($uDir in @((Join-Path $env:USERPROFILE "Downloads"), (Join-Path $env:USERPROFILE "Desktop"))) {
        if (!(Test-Path $uDir)) { continue }
        $hits = Get-ChildItem $uDir -Recurse -Depth 2 -File -ErrorAction SilentlyContinue |
            Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12(\.dll\.old|_orig\.dll|\.dll)|fsr402_core\.dll)$") }
        foreach ($h in $hits) {
            if (Test-OfficialFsr402Dll $h.FullName) { return $h.FullName }
        }
        $zips = Get-ChildItem $uDir -File -Filter "*.zip" -ErrorAction SilentlyContinue |
            Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)(fidelityfx|fsr|amd|ffx|mlfg)") } |
            Sort-Object LastWriteTime -Descending | Select-Object -First 8
        foreach ($z in $zips) {
            $ext = Expand-OfficialFsr402FromZip $z.FullName
            if ($ext) {
                Write-Host "[FOUND] Official AMD FSR 4.0.2 DLL extracted from archive: $($z.Name)" -ForegroundColor Cyan
                return $ext
            }
        }
    }
    return ""
}

function Get-KnownGameLibraryRoots() {
    $roots = [System.Collections.Generic.List[string]]::new()
    $steamRoots = [System.Collections.Generic.List[string]]::new()
    try {
        $regSteam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
        if ($regSteam) { $steamRoots.Add($regSteam.Replace("/", "\")) }
    } catch {}
    foreach ($defSteam in @("C:\Program Files (x86)\Steam", "C:\Program Files\Steam")) {
        if ((Test-Path $defSteam) -and !($steamRoots -contains $defSteam)) { $steamRoots.Add($defSteam) }
    }
    foreach ($sr in $steamRoots) {
        $c0 = Join-Path $sr "steamapps\common"
        if ((Test-Path $c0) -and !($roots -contains $c0)) { $roots.Add($c0) }
        $vdf = Join-Path $sr "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            $txt = Get-Content $vdf -Raw -ErrorAction SilentlyContinue
            foreach ($m in [regex]::Matches($txt, '"path"\s+"([^"]+)"')) {
                $common = Join-Path ($m.Groups[1].Value.Replace("\\", "\")) "steamapps\common"
                if ((Test-Path $common) -and !($roots -contains $common)) { $roots.Add($common) }
            }
        }
    }
    $epicManifestDir = "C:\ProgramData\Epic\EpicGamesLauncher\Data\Manifests"
    if (Test-Path $epicManifestDir) {
        foreach ($mf in (Get-ChildItem $epicManifestDir -Filter "*.item" -File -ErrorAction SilentlyContinue)) {
            try {
                $obj = Get-Content $mf.FullName -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
                if ($obj -and $obj.InstallLocation -and (Test-Path $obj.InstallLocation) -and !($roots -contains $obj.InstallLocation)) {
                    $roots.Add($obj.InstallLocation)
                }
            } catch {}
        }
    }
    foreach ($gogKey in @("HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games", "HKLM:\SOFTWARE\GOG.com\Games")) {
        if (Test-Path $gogKey) {
            foreach ($sub in (Get-ChildItem $gogKey -ErrorAction SilentlyContinue)) {
                try {
                    $gp = (Get-ItemProperty $sub.PSPath -ErrorAction SilentlyContinue).path
                    if ($gp -and (Test-Path $gp) -and !($roots -contains $gp)) { $roots.Add($gp) }
                } catch {}
            }
        }
    }
    foreach ($xb in @("C:\XboxGames", "D:\XboxGames", "E:\XboxGames")) {
        if ((Test-Path $xb) -and !($roots -contains $xb)) { $roots.Add($xb) }
    }
    return $roots
}

function Get-DesktopGameShortcutRoots() {
    $dirs = [System.Collections.Generic.List[string]]::new()
    try {
        $sh = New-Object -ComObject WScript.Shell
        foreach ($desk in @([Environment]::GetFolderPath("Desktop"), [Environment]::GetFolderPath("CommonDesktopDirectory"))) {
            if (!$desk -or !(Test-Path $desk)) { continue }
            foreach ($lnk in (Get-ChildItem $desk -Filter "*.lnk" -File -ErrorAction SilentlyContinue | Select-Object -First 40)) {
                try {
                    $tgt = $sh.CreateShortcut($lnk.FullName).TargetPath
                    if (!$tgt -or ($tgt -notmatch '(?i)\.exe$') -or !(Test-Path $tgt -PathType Leaf)) { continue }
                    if ($tgt -match '(?i)^[A-Z]:\\(Windows|ProgramData|Users\\[^\\]+\\AppData)\\' -or
                        $tgt -match '(?i)\\(yedek|belgeler)(\\|$)') { continue }
                    $dir = Split-Path $tgt -Parent
                    # Step up past Binaries\Win64 or bin\x64 to scan the game folder once
                    for ($u = 0; $u -lt 3; $u++) {
                        $leaf = Split-Path $dir -Leaf
                        if ($leaf -match "(?i)^(bin|bin64|x64|win64|win_x64|binaries|engine|shipping)$") {
                            $par = Split-Path $dir -Parent
                            if ($par) { $dir = $par } else { break }
                        } else { break }
                    }
                    if ($dir -and (Test-Path $dir -PathType Container) -and !($dirs -contains $dir)) {
                        $dirs.Add($dir)
                    }
                } catch {}
            }
        }
    } catch {}
    return $dirs
}

function Find-OfficialFsr402InSteamAndUserDirs() {
    $scanDirs = Get-KnownGameLibraryRoots
    foreach ($dir in $scanDirs) {
        $hits = Get-ChildItem $dir -Recurse -Depth 4 -File -ErrorAction SilentlyContinue |
            Where-Object { ($_.Length -gt 15MB) -and ($_.Name -match "(?i)^(amd_fidelityfx_framegeneration_dx12(\.dll\.old|_orig\.dll|\.dll)|fsr402_core\.dll)$") }
        foreach ($h in $hits) {
            if (Test-OfficialFsr402Dll $h.FullName) { return $h.FullName }
        }
    }
    return Find-OfficialFsr402InUserDownloads
}

function Get-InstalledFsrGames() {
    $found = [System.Collections.Generic.List[object]]::new()
    $seenDirs = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    $roots = [System.Collections.Generic.List[string]]::new()
    foreach ($r in (Get-KnownGameLibraryRoots)) { if (!($roots -contains $r)) { $roots.Add($r) } }
    foreach ($d in (Get-DesktopGameShortcutRoots)) { if (!($roots -contains $d)) { $roots.Add($d) } }
    foreach ($r in $roots) {
        $hits = Get-ChildItem $r -Recurse -Depth 4 -File -Filter "amd_fidelityfx*.dll" -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match "(?i)^amd_fidelityfx_(framegeneration_|loader_)?dx12\.dll$" }
        foreach ($h in $hits) {
            $dir = $h.DirectoryName
            if (!$seenDirs.Add($dir)) { continue }
            $gameName = Split-Path $dir -Leaf
            # Walk up past bin\x64 or Binaries\Win64 to show readable game folder name
            $p = $dir
            for ($up = 0; $up -lt 4; $up++) {
                $leaf = Split-Path $p -Leaf
                if ($leaf -match "(?i)^(bin|bin64|x64|win64|win_x64|binaries|engine|shipping)$") {
                    $p = Split-Path $p -Parent
                    if ($p) { $gameName = Split-Path $p -Leaf }
                } else { break }
            }
            $isInstalled = (Test-IsOurWrapper (Join-Path $dir "amd_fidelityfx_framegeneration_dx12.dll")) -or
                           (Test-IsOurWrapper (Join-Path $dir "amd_fidelityfx_dx12.dll"))
            $found.Add([pscustomobject]@{ Name = $gameName; Dir = $dir; Installed = $isInstalled })
        }
    }
    return $found
}

function Prompt-OfficialFsr402Dll() {
    Write-Host ""
    Write-Host "[INFO] Official AMD FSR 4.0.2 (~28.3 MB) DLL was not found during auto-scan." -ForegroundColor Yellow
    Write-Host "  (Installed games may only ship FSR 4.0.1 / 3.1.x; official 4.0.2 is required.)" -ForegroundColor Yellow
    Write-Host "  Source: $AmdSdkUrl" -ForegroundColor Cyan

    if ($NoGui -or ![Environment]::UserInteractive) { return "" }

    while ($true) {
        $msg = "Official AMD FSR 4.0.2 (~28.3 MB) DLL was not found on this PC.`r`n`r`n" +
               "What would you like to do?`r`n" +
               "- YES [Recommended]: Automatically download & set up official AMD FidelityFX SDK v2.4.0 (~242 MB, zero browser needed!)`r`n" +
               "- NO: Browse and select an existing .dll or FidelityFX-SDK .zip on my PC`r`n" +
               "- CANCEL: Abort setup"
        $ans = Show-TopMessageBox $msg "Official AMD FSR 4.0.2 Needed" "YesNoCancel" "Question"

        if ($ans -eq "Cancel") { return "" }
        if ($ans -eq "Yes") {
            $autoSdk = Download-OfficialFsr402FromSdk
            if ($autoSdk) { return $autoSdk }
            $failMsg = "Automatic SDK download failed (offline or connection blocked).`r`n`r`n" +
                       "Would you like to download it in your browser instead?`r`n" +
                       "- YES: Open direct SDK download in browser`r`n" +
                       "- NO: Browse for a local .dll or .zip file`r`n" +
                       "- CANCEL: Abort"
            $fAns = Show-TopMessageBox $failMsg "Download Failed" "YesNoCancel" "Warning"
            if ($fAns -eq "Cancel") { return "" }
            if ($fAns -eq "Yes") {
                try { Start-Process $AmdSdkZipUrl | Out-Null } catch { try { Start-Process $AmdSdkUrl | Out-Null } catch {} }
                $wRes = Show-TopMessageBox "Download started in your browser. Click OK once the download finishes." "Waiting for Download" "OKCancel" "Information"
                if ($wRes -eq "Cancel") { return "" }
                $autoFound = Find-OfficialFsr402InUserDownloads
                if ($autoFound) { return $autoFound }
            }
        }

        $picked = Show-Fsr402FilePicker
        if (!$picked) { continue }
        $picked = $picked.Trim('"').Trim()

        $resolved = $picked
        if ($picked -match "(?i)\.zip$") {
            $ext = Expand-OfficialFsr402FromZip $picked
            if ($ext) { return $ext }
            $errZip = "Could not find official AMD FSR 4.0.2 (~28.3 MB) 'amd_fidelityfx_framegeneration_dx12.dll' inside:`r`n$picked`r`n`r`n(Make sure you did NOT download GitHub 'Source code' without binaries.)`r`nTry selecting another file?"
            $rZip = Show-TopMessageBox $errZip "Invalid ZIP Archive" "RetryCancel" "Error"
            if ($rZip -eq "Cancel") { return "" }
            continue
        }
        if (Test-OfficialFsr402Dll $resolved) { return $resolved }

        $szMB = if (Test-Path $resolved -PathType Leaf) { [math]::Round((Get-Item $resolved).Length / 1MB, 2) } else { 0 }
        $verTxt = try { ([System.Diagnostics.FileVersionInfo]::GetVersionInfo($resolved)).FileVersion } catch { "unknown" }
        $why = if (Test-IsOurWrapper $resolved) {
            "You selected this project's own ~$szMB MB proxy DLL!"
        } else {
            "Selected file version is '$verTxt' ($szMB MB) — NOT official AMD FSR 4.0.2 (~28.3 MB, 4.0.2.x)!"
        }
        $errMsg = "$why`r`n`r`nFile: $resolved`r`nRequired: Official AMD FSR 4.0.2 (~28.3 MB) 'amd_fidelityfx_framegeneration_dx12.dll' or FidelityFX-SDK-2.4.0.zip`r`n`r`nTry again?"
        $rErr = Show-TopMessageBox $errMsg "Wrong DLL Selected" "RetryCancel" "Error"
        if ($rErr -eq "Cancel") { return "" }
    }
}

# Helper: locate actual FSR DLL directory (searches down up to 5 levels, or 2 parent levels if a launcher EXE was picked)
function Find-TargetDir([string]$Root) {
    $patterns = @("amd_fidelityfx_framegeneration_dx12.dll", "amd_fidelityfx_dx12.dll", "amd_fidelityfx_loader_dx12.dll", "ffx_fsr3_x64.dll")
    foreach ($p in $patterns) {
        if (Test-Path (Join-Path $Root $p)) { return $Root }
    }
    $hits = Get-ChildItem $Root -Recurse -Depth 5 -File -ErrorAction SilentlyContinue |
        Where-Object { $patterns -contains $_.Name.ToLower() } |
        Select-Object -First 1
    if ($hits) { return $hits.DirectoryName }
    # If user picked an EXE inside e.g. Binaries\Win64 or bin\, walk up 1-2 levels to find sibling FSR DLLs
    $probe = $Root
    for ($up = 0; $up -lt 2; $up++) {
        $probe = Split-Path $probe -Parent
        if (!$probe -or $probe.Length -le 4) { break }
        $upHit = Get-ChildItem $probe -Recurse -Depth 5 -File -ErrorAction SilentlyContinue |
            Where-Object { $patterns -contains $_.Name.ToLower() } |
            Select-Object -First 1
        if ($upHit) { return $upHit.DirectoryName }
    }
    return $Root
}

function Test-DirWritable([string]$Dir) {
    try {
        $p = Join-Path $Dir (".noexcuse_wtest_" + [guid]::NewGuid().ToString("N").Substring(0, 6))
        [System.IO.File]::WriteAllText($p, "ok")
        Remove-Item $p -Force -ErrorAction SilentlyContinue
        return $true
    } catch {
        return $false
    }
}

# =====================================================================
# ADIM 1/2: Global FSR 4.0.2 & Shader Onbellegi (Gerekiyorsa ilk asamada!)
# =====================================================================
$ShaderPackVer = "v1.5.5.2"
$CompatShaderPackVers = @("v1.5.5.2")
if (!$Uninstall) {
    if ($PreGameDir) { $PreTargetDir = Find-TargetDir $PreGameDir }

    # Detect RDNA 4 (RX 9000) GPU — RDNA 4 runs native FP8 MLFG (MFG-only, zero shader packs needed!)
    $isRdna4 = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object {
        ($_.Name -match "RX 90\d\d") -or ($_.PNPDeviceID -match "VEN_1002&DEV_75[5-9][0-9A-Fa-f]")
    }).Count -gt 0

    $coreCache    = Join-Path $LocalCache "fsr402_core.dll"
    $r3Cache      = Join-Path $LocalCache "rdna3_island.bin"
    $r2Cache      = Join-Path $LocalCache "rdna2_shaders.bin"
    $r2Int8Cache  = Join-Path $LocalCache "rdna2_int8_shaders.bin"
    $r2Int8SCache = Join-Path $LocalCache "rdna2_int8_static_shaders.bin"
    $verCache     = Join-Path $LocalCache "shader_pack_ver.txt"

    $hasCore   = Test-OfficialFsr402Dll $coreCache
    $packFresh = $isRdna4 -or ((Test-Path $verCache) -and ($CompatShaderPackVers -contains (Get-Content $verCache -Raw -ErrorAction SilentlyContinue).Trim()))
    $hasPacks  = $isRdna4 -or ((Test-Path $r3Cache) -and (Test-Path $r2Cache) -and (Test-Path $r2Int8Cache) -and (Test-Path $r2Int8SCache) -and $packFresh)

    Write-Host "[1/2] Checking global FSR 4.0.2 core & shader cache..." -ForegroundColor Cyan
    if ($isRdna4) {
        Write-Host "[DETECTED] RDNA 4 (RX 9000) GPU -> Native FP8 MLFG + MFG-Only mode (no shader compilation needed!)" -ForegroundColor Green
    }

    if (!$hasCore -or !$hasPacks) {
        if (!$Fsr402Dll) {
            $searchCands = [System.Collections.Generic.List[string]]::new()
            $searchCands.Add($coreCache)
            if ($PreTargetDir) {
                $searchCands.Add((Join-Path $PreTargetDir "amd_fidelityfx_framegeneration_dx12.dll.old"))
                $searchCands.Add((Join-Path $PreTargetDir "amd_fidelityfx_framegeneration_dx12_orig.dll"))
                $searchCands.Add((Join-Path $PreTargetDir "amd_fidelityfx_framegeneration_dx12.dll"))
            }
            if ($PreGameDir) {
                $searchCands.Add((Join-Path $PreGameDir "amd_fidelityfx_framegeneration_dx12.dll.old"))
                $searchCands.Add((Join-Path $PreGameDir "amd_fidelityfx_framegeneration_dx12_orig.dll"))
            }
            $searchCands.Add((Join-Path $ScriptDir "amd_fidelityfx_framegeneration_dx12.dll.old"))
            $searchCands.Add((Join-Path $ScriptDir "fsr402_core.dll"))
            if (Test-Path $LocalCache) {
                $cachedOld = Get-ChildItem $LocalCache -Filter "amd_ffx_fg_402_*.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
                if ($cachedOld) { $searchCands.Add($cachedOld.FullName) }
            }
            foreach ($cand in $searchCands) {
                if (Test-OfficialFsr402Dll $cand) { $Fsr402Dll = $cand; break }
            }
        }
        if (!$Fsr402Dll) {
            Write-Host "Scanning game libraries for official AMD FSR 4.0.2 (~28.3 MB) DLL (Steam, Epic, GOG, XboxGames, Downloads)..." -ForegroundColor Cyan
            $Fsr402Dll = Find-OfficialFsr402InSteamAndUserDirs
        }
        if (!$Fsr402Dll) {
            $Fsr402Dll = Prompt-OfficialFsr402Dll
            if (!$Fsr402Dll -and $NoGui -and [Environment]::UserInteractive) {
                $Fsr402Dll = Read-Host "Enter path to official AMD FSR 4.0.2 (~28.3 MB) DLL or FidelityFX-SDK .zip (leave empty to cancel)"
                $Fsr402Dll = $Fsr402Dll.Trim('"').Trim()
            }
        }
        if ($Fsr402Dll -and ($Fsr402Dll -match "(?i)\.zip$") -and (Test-Path $Fsr402Dll -PathType Leaf)) {
            $Fsr402Dll = Expand-OfficialFsr402FromZip $Fsr402Dll
        }
        if (!$Fsr402Dll -or !(Test-Path $Fsr402Dll -PathType Leaf)) {
            Write-Host "[CANCELLED] Official AMD FSR 4.0.2 (~28.3 MB) DLL was not selected or found." -ForegroundColor Red
            exit 1
        }
        if (!(Test-OfficialFsr402Dll $Fsr402Dll)) {
            $szMB = [math]::Round((Get-Item $Fsr402Dll).Length / 1MB, 2)
            Write-Host "[ERROR] Selected file is NOT official AMD FSR 4.0.2 (~28.3 MB)! ($Fsr402Dll — $szMB MB)" -ForegroundColor Red
            Write-Host "  Please select the official ~28.3 MB AMD FSR 4.0.2 (4.0.2.4555) DLL, NOT the ~2.6 MB proxy DLL." -ForegroundColor Yellow
            exit 1
        }
        if ($hasPacks -and !$hasCore) {
            New-Item -ItemType Directory -Path $LocalCache -Force | Out-Null
            Copy-Item $Fsr402Dll $coreCache -Force
            if ($isRdna4) {
                Write-Host "[RDNA 4] Skipped shader pack build; cached fsr402_core.dll!" -ForegroundColor Green
            } else {
                Write-Host "[UPDATED] Reused existing $ShaderPackVer shader packs; cached fsr402_core.dll!" -ForegroundColor Green
            }
        } else {
            $setupScript = Join-Path $ScriptDir "setup_shaders.ps1"
            if (!(Test-Path $setupScript)) { $setupScript = Join-Path $ScriptDir "..\scripts\setup_shaders.ps1" }
            if ($hasCore -and !$packFresh) {
                Write-Host "[UPDATE] Automatically refreshing RDNA 2/3 shader packs to $ShaderPackVer (~20 s)..." -ForegroundColor Cyan
            } else {
                Write-Host "Building global FSR 4.0.2 core & shader cache (setup_shaders.ps1)..." -ForegroundColor Cyan
            }
            & $setupScript -OrigDll $Fsr402Dll -OutDir $LocalCache -NoGui:$NoGui
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    }
    Write-Host "[OK] Global FSR 4.0.2 core & shader cache ready: $LocalCache" -ForegroundColor Green
}

# =====================================================================
# STEP 2/2: Select Game & Install / Uninstall
# =====================================================================
if ($PreGameDir) {
    $GameDir = $PreGameDir
} else {
    Write-Host ""
    if ($Uninstall) {
        Write-Host "[UNINSTALL] Select a game to remove NoExcuse from:" -ForegroundColor Yellow
        $detectedGames = @(Get-InstalledFsrGames | Where-Object { $_.Installed })
    } else {
        Write-Host "[2/2] Select a game to install NoExcuse into:" -ForegroundColor Cyan
        $detectedGames = @(Get-InstalledFsrGames)
    }
    if ($detectedGames.Count -gt 0 -and [Environment]::UserInteractive -and !$NoGui) {
        Write-Host ""
        for ($gi = 0; $gi -lt $detectedGames.Count; $gi++) {
            $g = $detectedGames[$gi]
            $tag = if ($g.Installed) { if ($Uninstall) { "[INSTALLED]" } else { "[INSTALLED - UPDATE]" } } else { "[READY]" }
            Write-Host ("  [{0}] {1}  {2}" -f ($gi + 1), $g.Name, $tag) -ForegroundColor White
            Write-Host ("      {0}" -f $g.Dir) -ForegroundColor DarkGray
        }
        Write-Host "  [E] Browse for another game (Select the game's .EXE file)" -ForegroundColor Cyan
        Write-Host "  [K] Paste a game folder path manually" -ForegroundColor Gray
        if (!$Uninstall) {
            Write-Host "  [U] Uninstall NoExcuse from a game" -ForegroundColor Yellow
        }
        $choice = (Read-Host "`nEnter choice (e.g. 1 or E)").Trim()
        if ($choice -match '^\d+$') {
            $idx = [int]$choice - 1
            if ($idx -ge 0 -and $idx -lt $detectedGames.Count) {
                $GameDir = $detectedGames[$idx].Dir
            }
        } elseif (!$Uninstall -and ($choice -match '^(?i)u$')) {
            $Uninstall = $true
            $instList = @($detectedGames | Where-Object { $_.Installed })
            if ($instList.Count -gt 0) {
                Write-Host ""
                for ($ui = 0; $ui -lt $instList.Count; $ui++) {
                    Write-Host ("  [{0}] {1} ({2})" -f ($ui + 1), $instList[$ui].Name, $instList[$ui].Dir) -ForegroundColor Yellow
                }
                Write-Host "  [E] Browse for another game (.EXE / folder)" -ForegroundColor Cyan
                $uChoice = (Read-Host "Enter number to uninstall (1-$($instList.Count)) or E").Trim()
                if ($uChoice -match '^\d+$') {
                    $uidx = [int]$uChoice - 1
                    if ($uidx -ge 0 -and $uidx -lt $instList.Count) { $GameDir = $instList[$uidx].Dir }
                } else {
                    $GameDir = Show-GameExeOrFolderPicker
                }
            } else {
                $GameDir = Show-GameExeOrFolderPicker
            }
        } elseif ($choice -match '^(?i)k$') {
            $GameDir = Read-Host "Paste the game folder path"
        } else {
            $GameDir = Show-GameExeOrFolderPicker
        }
    } else {
        $GameDir = Show-GameExeOrFolderPicker
        if (!$GameDir -and $NoGui -and [Environment]::UserInteractive) {
            $GameDir = Read-Host "Paste the game folder path (or drag & drop the folder onto install_game.bat)"
        }
    }
}
$GameDir = $GameDir.Trim('"').Trim()
if ($GameDir -and (Test-Path $GameDir -PathType Leaf)) {
    $GameDir = Split-Path $GameDir -Parent
}
if (!$GameDir -or !(Test-Path $GameDir -PathType Container)) {
    Write-Host "[CANCELLED] No valid game folder selected: $GameDir" -ForegroundColor Red
    exit 1
}
$GameDir = (Resolve-Path $GameDir).Path

$TargetDir = Find-TargetDir $GameDir
if ($TargetDir -ne $GameDir) {
    Write-Host "[DETECTED] Found FSR DLL in subfolder: $TargetDir" -ForegroundColor Cyan
}

# Self-elevate via UAC automatically if target game folder (e.g. C:\Program Files (x86)\...) requires Admin rights!
if (!(Test-DirWritable $TargetDir)) {
    Write-Host "[PERMISSION] '$TargetDir' requires Administrator rights — requesting Windows UAC elevation..." -ForegroundColor Yellow
    $elevArgs = @("-NoProfile", "-STA", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"", "-GameDir", "`"$TargetDir`"")
    if ($Fsr402Dll) { $elevArgs += @("-Fsr402Dll", "`"$Fsr402Dll`"") }
    if ($Uninstall) { $elevArgs += "-Uninstall" }
    try {
        $p = Start-Process powershell -Verb RunAs -ArgumentList $elevArgs -Wait -PassThru
        exit $p.ExitCode
    } catch {
        Write-Host "[ERROR] Administrator permission denied or cancelled." -ForegroundColor Red
        exit 1
    }
}

if ($Uninstall) {
    Write-Host "Uninstalling from: $TargetDir" -ForegroundColor Yellow
    foreach ($name in @("amd_fidelityfx_framegeneration_dx12.dll", "amd_fidelityfx_dx12.dll")) {
        $cur = Join-Path $TargetDir $name
        $bak = "$cur.old"
        $orig = Join-Path $TargetDir ($name -replace '\.dll$', '_orig.dll')
        if (Test-Path $bak) {
            Move-Item $bak $cur -Force
            Write-Host "  [RESTORED] $name <- $name.old" -ForegroundColor Green
        } elseif (Test-Path $orig) {
            Move-Item $orig $cur -Force
            Write-Host "  [RESTORED] $name <- $([IO.Path]::GetFileName($orig))" -ForegroundColor Green
        } elseif ((Test-Path $cur) -and (Test-IsOurWrapper $cur)) {
            Remove-Item $cur -Force
            Write-Host "  [REMOVED] $name (NoExcuse proxy)" -ForegroundColor Green
        }
    }
    Write-Host "Uninstall complete!" -ForegroundColor Green
    exit 0
}

# If an older install left local .bin packs inside the game folder, refresh them so the game uses $ShaderPackVer!
foreach ($oldBin in @("rdna2_shaders.bin", "rdna2_int8_shaders.bin", "rdna2_int8_static_shaders.bin", "rdna3_island.bin")) {
    $localBin = Join-Path $TargetDir $oldBin
    $cacheBin = Join-Path $LocalCache $oldBin
    if ((Test-Path $localBin) -and (Test-Path $cacheBin)) {
        Copy-Item $cacheBin $localBin -Force
        Write-Host "  [UPDATED] Upgraded in-folder $oldBin -> $ShaderPackVer" -ForegroundColor Green
    }
}

$fgDll     = Join-Path $TargetDir "amd_fidelityfx_framegeneration_dx12.dll"
$monoDll   = Join-Path $TargetDir "amd_fidelityfx_dx12.dll"
$loaderDll = Join-Path $TargetDir "amd_fidelityfx_loader_dx12.dll"
$legacyDll = Join-Path $TargetDir "ffx_fsr3_x64.dll"

$installedTarget = ""
if (Test-Path $fgDll) {
    $isUpgrade = Test-IsOurWrapper $fgDll
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($fgDll)
    if ($isUpgrade) {
        Write-Host "[UPDATE: MODULAR FG DLL] Existing NoExcuse proxy found -> clean in-place update (.dll.old & .ini preserved!)" -ForegroundColor Cyan
    } else {
        Write-Host "[MODE 1: MODULAR FG DLL] Found: amd_fidelityfx_framegeneration_dx12.dll (Version: $($fvi.FileVersion))" -ForegroundColor Cyan
        $bak = "$fgDll.old"
        if (!(Test-Path $bak)) {
            Move-Item $fgDll $bak -Force
            Write-Host "  Backed up: amd_fidelityfx_framegeneration_dx12.dll -> .dll.old" -ForegroundColor Gray
        }
    }
    Copy-Item $ProxyDll $fgDll -Force
    $installedTarget = $fgDll
    if (!$isUpgrade -and $fvi.FileVersion -notlike "4.0.2.*") {
        Write-Host "  Note: Game shipped FSR $($fvi.FileVersion) -> Automatically upgrading to global fsr402_core.dll!" -ForegroundColor Green
    }
} elseif (Test-Path $monoDll) {
    $isUpgrade = Test-IsOurWrapper $monoDll
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($monoDll)
    if ($isUpgrade) {
        Write-Host "[UPDATE: MONOLITHIC DLL] Existing NoExcuse proxy found -> clean in-place update (.dll.old & .ini preserved!)" -ForegroundColor Cyan
    } else {
        Write-Host "[MODE 2: MONOLITHIC DLL] Found: amd_fidelityfx_dx12.dll (Version: $($fvi.FileVersion))" -ForegroundColor Cyan
        $bak = "$monoDll.old"
        if (!(Test-Path $bak)) {
            Move-Item $monoDll $bak -Force
            Write-Host "  Backed up: amd_fidelityfx_dx12.dll -> amd_fidelityfx_dx12.dll.old (Upscaler preserved!)" -ForegroundColor Gray
        }
    }
    Copy-Item $ProxyDll $monoDll -Force
    $installedTarget = $monoDll
    Write-Host "  Upscaler -> original amd_fidelityfx_dx12.dll.old | FG + 2x-6x/DFG -> global fsr402_core.dll!" -ForegroundColor Green
} elseif (Test-Path $loaderDll) {
    Write-Host "[MODE 3: FFX LOADER] Found: amd_fidelityfx_loader_dx12.dll (no separate FG DLL)" -ForegroundColor Cyan
    Copy-Item $ProxyDll $fgDll -Force
    $installedTarget = $fgDll
    Write-Host "  Added: amd_fidelityfx_framegeneration_dx12.dll (auto-loaded by FFX Loader!)" -ForegroundColor Green
} elseif (Test-Path $legacyDll) {
    Write-Host ""
    Write-Host "[WARNING] This game uses legacy FFX SDK 1.0 (ffx_fsr3_x64.dll) without FFX API (ffxCreateContext)!" -ForegroundColor Yellow
    Write-Host "  Direct DLL replacement does not work on legacy SDK 1.0 titles. Use OptiScaler to bridge to FFX API," -ForegroundColor Yellow
    Write-Host "  then run install_game.bat on OptiScaler's amd_fidelityfx_framegeneration_dx12.dll." -ForegroundColor Yellow
    exit 2
} else {
    Write-Host "[WARNING] No known FidelityFX DX12 DLL found in: $TargetDir" -ForegroundColor Yellow
    Write-Host "  Make sure you selected the game's folder or .EXE (e.g. Binaries\Win64 or bin\x64)." -ForegroundColor Yellow
    exit 1
}

# Copy default rdna3_mlfg.ini if not already present
$iniSrc = Join-Path $ScriptDir "rdna3_mlfg.ini"
if (!(Test-Path $iniSrc)) { $iniSrc = Join-Path $ScriptDir "..\config\rdna3_mlfg.ini" }
$iniDst = Join-Path $TargetDir "rdna3_mlfg.ini"
if ((Test-Path $iniSrc) -and !(Test-Path $iniDst)) {
    Copy-Item $iniSrc $iniDst -Force
    Write-Host "  Added: rdna3_mlfg.ini (press Home in-game for DFG / 2x-6x / VRR menu)" -ForegroundColor Gray
}

Write-Host ""
Write-Host "INSTALL SUCCEEDED!" -ForegroundColor Green
Write-Host "  Proxy Installed : $installedTarget" -ForegroundColor Green
Write-Host "  Global Core     : $coreCache" -ForegroundColor Green
Write-Host "  In-Game Menu    : HOME key (DFG / 2x-6x + VRR Cap)" -ForegroundColor Cyan
Write-Host "  To Uninstall    : install_game.bat -Uninstall `"$TargetDir`"" -ForegroundColor Gray
