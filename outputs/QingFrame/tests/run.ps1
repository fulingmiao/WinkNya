# Uses owned windows only. Audio loopback calibration requires explicit -AppAudio.
param(
    [switch]$Endurance,
    [switch]$AppAudio,
    [switch]$MockTitle,
    [switch]$MediaSession,
    [string]$MediaFolder,
    [switch]$Offline,
    [switch]$Compatibility,
    [string]$BuildFolder
)
$ErrorActionPreference = 'Stop'
$source = Split-Path -Parent $PSScriptRoot
if (!$BuildFolder) { $BuildFolder = Join-Path $source 'build\qa' }
$BuildFolder = [IO.Path]::GetFullPath($BuildFolder)
& (Join-Path $source 'build.cmd') $BuildFolder test $MediaFolder
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }
$binary = Join-Path $BuildFolder 'QingFrameTests.exe'
$tasks = @('basic','storage','workflow','studio','layout','pointer','display','board','standalone','rates','motion','codecs','record-codecs','ui')
$tasks += 'addons','music-windows'
if ($Endurance) { $tasks += 'endurance','widget-endurance' }
if ($AppAudio) { $tasks += 'app-audio' }
if ($MediaSession) { $tasks += 'media-session' }
if ($Offline) { $tasks += 'offline' }
$skipped = @()
foreach ($task in $tasks) {
    $settings = @{
        FilePath=$binary
        WorkingDirectory=$BuildFolder
        Wait=$true
        PassThru=$true
        WindowStyle='Hidden'
    }
    if ($task -ne 'basic') { $settings.ArgumentList=$task }
    Write-Host "Running $task"
    $process = Start-Process @settings
    $path = Join-Path $BuildFolder 'test-clips\result.txt'
    $lines = @(Get-Content -LiteralPath $path -Encoding utf8)
    $lines | Write-Output
    Copy-Item -LiteralPath $path -Destination (Join-Path $BuildFolder "$task.log") -Force
    if ($process.ExitCode -ne 0) { throw "Test $task exited with $($process.ExitCode)" }
    if ($lines -match '^SKIP\b') {
        $skipped += $task
    } elseif (!($lines -match '^PASS\b')) {
        throw "No result marker from $task"
    }
}
if ($MockTitle) {
    & py -3 (Join-Path $PSScriptRoot 'title_mock.py') $binary
    if ($LASTEXITCODE -ne 0) { throw "Local title mock failed" }
}
if ($Compatibility) {
    $dir=Join-Path $BuildFolder 'compat'
    & (Join-Path $source 'build.cmd') $dir compat-test $MediaFolder
    if ($LASTEXITCODE) { throw "Compatibility test build failed" }
    $tone=Join-Path $BuildFolder 'test-clips\tone-memory.mp4'
    if (!(Test-Path -LiteralPath $tone)) { throw "Missing synthetic H.264/AAC fixture" }
    & py -3 (Join-Path $PSScriptRoot 'compat.py') (Join-Path $dir 'CompatibilityTests.exe') --h264 $tone
    if ($LASTEXITCODE) { throw "Compatibility test failed" }
    $tasks+='compatibility'
}
if ($skipped.Count) { Write-Warning "Skipped $($skipped -join ', ')" }
Write-Host "Passed $($tasks.Count - $skipped.Count) checks, skipped $($skipped.Count). Files in $BuildFolder"
