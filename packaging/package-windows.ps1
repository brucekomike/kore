param(
    [string]$BuildDir = "build-win-qt6",
    [string]$StagingDir = "staging-win-qt6",
    [string]$OutputDir = "dist-win-qt6",
    [string]$Config = "Release",
    [string]$Version = ""
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Split-Path -Parent $scriptDir

function Resolve-FullPath([string]$p) {
    if ([System.IO.Path]::IsPathRooted($p)) { return $p }
    return (Join-Path $repoRoot $p)
}

$BuildDir = Resolve-FullPath $BuildDir
$StagingDir = Resolve-FullPath $StagingDir
$OutputDir = Resolve-FullPath $OutputDir

if (-not $Version) {
    $cmakeFile = Join-Path $repoRoot "CMakeLists.txt"
    $line = Select-String -Path $cmakeFile -Pattern '^project\(kore VERSION ([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
    if (-not $line) { throw "Could not determine project version from $cmakeFile" }
    $Version = $line.Matches[0].Groups[1].Value
}

Write-Host "Packaging kore v$Version (Config=$Config)"
Write-Host "  BuildDir:   $BuildDir"
Write-Host "  StagingDir: $StagingDir"
Write-Host "  OutputDir:  $OutputDir"

# Clean staging so stale files (such as vc_redist.x64.exe) never linger
if (Test-Path $StagingDir) {
    Remove-Item -Recurse -Force $StagingDir
}
New-Item -ItemType Directory -Force -Path $StagingDir | Out-Null
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

# Stage application binary directly so cmake --install's qt_generate_deploy_app_script
# does not leave duplicate bin/Qt6*d.dll and plugins/*d.dll debug files alongside our release layout
$builtExeCandidates = @(
    (Join-Path $BuildDir "$Config\kore.exe"),
    (Join-Path $BuildDir "kore.exe")
)
$builtExe = $builtExeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $builtExe) {
    throw "Built kore.exe not found in $BuildDir (checked $Config\kore.exe and kore.exe)"
}
$appExe = Join-Path $StagingDir "kore.exe"
Copy-Item -Force $builtExe $appExe

# Locate windeployqt.exe
$windeployqt = $null
$candidates = @()
if ($env:Qt6_DIR) {
    $candidates += Join-Path $env:Qt6_DIR "..\..\bin\windeployqt.exe"
}
if ($env:QT_ROOT_DIR) {
    $candidates += Join-Path $env:QT_ROOT_DIR "bin\windeployqt.exe"
}
$cacheFile = Join-Path $BuildDir "CMakeCache.txt"
if (Test-Path $cacheFile) {
    $cacheLine = Select-String -Path $cacheFile -Pattern '^Qt6_DIR:PATH=(.+)$' | Select-Object -First 1
    if ($cacheLine) {
        $qtDirFromCache = $cacheLine.Matches[0].Groups[1].Value.Trim()
        $candidates += Join-Path $qtDirFromCache "..\..\bin\windeployqt.exe"
        $candidates += Join-Path $qtDirFromCache "..\..\..\bin\windeployqt.exe"
    }
}
foreach ($candidate in $candidates) {
    if (Test-Path $candidate) {
        $windeployqt = (Resolve-Path $candidate).Path
        break
    }
}
if (-not $windeployqt) {
    $cmd = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
    if ($cmd) { $windeployqt = $cmd.Source }
}
if (-not $windeployqt -or -not (Test-Path $windeployqt)) {
    throw "windeployqt.exe not found (checked Qt6_DIR, QT_ROOT_DIR, CMakeCache.txt, and PATH)"
}

if (-not (Test-Path $appExe)) {
    throw "Expected staged executable not found: $appExe"
}

# Deploy Qt 6 + app-local MSVC CRT DLLs (no vc_redist.x64.exe)
$deployScript = Join-Path $repoRoot "cmake\DeployWindowsRuntime.cmake"
& cmake `
    "-DTARGET_EXE=$appExe" `
    "-DOUTPUT_DIR=$StagingDir" `
    "-DWINDEPLOYQT=$windeployqt" `
    "-DCONFIG=$Config" `
    "-DFULL_APP=ON" `
    -P $deployScript
if ($LASTEXITCODE -ne 0) { throw "DeployWindowsRuntime.cmake failed" }

# 1. Unified standard installer (System-wide, Per-user, and Portable modes)
$iscc = Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) {
    $isccCmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($isccCmd) { $iscc = $isccCmd.Source }
}
if (-not $iscc -or -not (Test-Path $iscc)) {
    throw "Inno Setup compiler not found: $iscc"
}
$issFile = Join-Path $scriptDir "kore-installer.iss"
& $iscc "/DMyAppVersion=$Version" "/DSourceDir=$StagingDir" "/DOutputDir=$OutputDir" $issFile
if ($LASTEXITCODE -ne 0) { throw "ISCC failed for $issFile" }

$installerPath = Join-Path $OutputDir "kore-windows.exe"
if (-not (Test-Path $installerPath)) {
    throw "Expected unified installer not found: $installerPath"
}

# 2. Monolithic self-contained single executable
$monoScript = Join-Path $scriptDir "build-monolithic.ps1"
$monoPath = Join-Path $OutputDir "kore-windows-monolithic.exe"

$hasCl = [bool](Get-Command cl.exe -ErrorAction SilentlyContinue)
$hasRc = [bool](Get-Command rc.exe -ErrorAction SilentlyContinue)
if ($hasCl -and $hasRc) {
    & $monoScript -SourceDir $StagingDir -OutputExe $monoPath -Version $Version
    if ($LASTEXITCODE -ne 0) { throw "build-monolithic.ps1 failed" }
} else {
    $vcvarsCandidates = @(
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
    )
    $vcvars = $vcvarsCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $vcvars) {
        throw "Neither cl.exe/rc.exe nor vcvars64.bat found for build-monolithic.ps1"
    }
    $psExe = (Get-Process -Id $PID).Path
    $cmdLine = "`"$vcvars`" >NUL && `"$psExe`" -NoProfile -ExecutionPolicy Bypass -File `"$monoScript`" -SourceDir `"$StagingDir`" -OutputExe `"$monoPath`" -Version `"$Version`""
    & cmd.exe /c $cmdLine
    if ($LASTEXITCODE -ne 0) { throw "build-monolithic.ps1 failed under vcvars64.bat" }
}

if (-not (Test-Path $monoPath)) {
    throw "Expected monolithic executable not found: $monoPath"
}

# Remove obsolete standalone portable artifact if left over from an earlier run
$legacyPortable = Join-Path $OutputDir "kore-windows-portable.exe"
if (Test-Path $legacyPortable) {
    Remove-Item -Force $legacyPortable
}

Write-Host "Successfully built Windows artifacts in ${OutputDir}:"
Get-Item $installerPath, $monoPath | Select-Object Name, Length
