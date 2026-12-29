# Uses owned windows only. Audio loopback calibration requires explicit -AppAudio.
param(
    [switch]$Endurance,
    [switch]$AppAudio,
    [switch]$MockTitle,
    [switch]$MediaSession,
    [string]$MediaFolder,
    [switch]$Offline,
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
    Get-Content -LiteralPath $path -Encoding utf8
    Copy-Item -LiteralPath $path -Destination (Join-Path $BuildFolder "$task.log") -Force
    if ($process.ExitCode -ne 0) { throw "Test $task exited with $($process.ExitCode)" }
}
if ($MockTitle) {
    & py -3 (Join-Path $PSScriptRoot 'title_mock.py') $binary
    if ($LASTEXITCODE -ne 0) { throw "Local title mock failed" }
}
Write-Host "Passed $($tasks.Count) checks. Files in $BuildFolder"
