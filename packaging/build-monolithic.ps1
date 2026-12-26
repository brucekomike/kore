param(
    [Parameter(Mandatory = $true)][string]$SourceDir,
    [Parameter(Mandatory = $true)][string]$OutputExe,
    [string]$Version = "0.1.0"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$workDir = Join-Path $env:TEMP "kore-monolithic-build"
if (Test-Path $workDir) { Remove-Item -Recurse -Force $workDir }
New-Item -ItemType Directory -Force -Path $workDir | Out-Null

$zipPath = Join-Path $workDir "kore-payload.zip"
Write-Host "Creating payload archive..."
Compress-Archive -Path (Join-Path $SourceDir "*") -DestinationPath $zipPath -CompressionLevel Optimal -Force

$hash = (Get-FileHash $zipPath -Algorithm SHA256).Hash.Substring(0, 12).ToLowerInvariant()
$tag = "$Version-$hash"

$rcContent = @"
IDI_ICON1 ICON "$($scriptDir -replace '\\', '\\')\\..\\assets\\icons\\icon.ico"
101 RCDATA "$($zipPath -replace '\\', '\\')"
"@
$rcPath = Join-Path $workDir "stub.rc"
$resPath = Join-Path $workDir "stub.res"
Set-Content -Path $rcPath -Value $rcContent -Encoding ASCII

$tagHeader = Join-Path $workDir "payload_tag.h"
Set-Content -Path $tagHeader -Value "#define KORE_PAYLOAD_TAG L`"$tag`"" -Encoding ASCII

$stubCpp = Join-Path $scriptDir "monolithic-stub.cpp"
$outDir = Split-Path -Parent $OutputExe
if ($outDir -and -not (Test-Path $outDir)) {
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
}

Write-Host "Compiling resource..."
& rc.exe /nologo /fo $resPath $rcPath
if ($LASTEXITCODE -ne 0) { throw "rc.exe failed" }

Write-Host "Compiling monolithic launcher (tag: $tag)..."
& cl.exe /nologo /O2 /MT /std:c++17 /EHsc /I"$workDir" `
    $stubCpp $resPath `
    /Fe:"$OutputExe" `
    /Fo:"$workDir\\" `
    /link /SUBSYSTEM:WINDOWS user32.lib shell32.lib
if ($LASTEXITCODE -ne 0) { throw "cl.exe failed" }

Remove-Item -Recurse -Force $workDir
Write-Host "Built: $OutputExe"
