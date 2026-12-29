# Run on a release build, from a machine with the same MSVC tools as build.cmd.
# This checks the loader boundary. It cannot simulate running on Windows 7.
param([Parameter(Mandatory=$true)][string]$BuildFolder)
$ErrorActionPreference='Stop'
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$dump=(Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Sort-Object FullName -Descending | Select-Object -First 1).FullName
if(!$dump){throw 'Install the MSVC x64 build tools'}
$rules=@{
    'WinkNya.exe'=@('kernel32','user32','gdi32','gdiplus','shell32','shlwapi','comdlg32','ole32','oleaut32','winmm','advapi32','comctl32')
    'WinkNyaMedia.dll'=@('kernel32','ole32','bcrypt','advapi32','user32')
}
foreach($file in $rules.Keys){
    $path=(Resolve-Path -LiteralPath (Join-Path $BuildFolder $file)).Path
    $parts=& $dump /nologo /headers /imports $path
    if($LASTEXITCODE -ne 0){throw "dumpbin failed for $file"}
    if(!($parts -match '^\s*8664 machine ') -or !($parts -match '^\s*6\.0[01] subsystem version') -or
       !($parts -match '^\s*6\.0[01] operating system version')){
        throw "Expected x64 PE with OS and subsystem version at most 6.01 in $file"
    }
    $imports=@(foreach($line in $parts){
        if($line -match '^\s+(\S+)\.dll\s*$'){$matches[1]}
    })
    if(!($imports -contains 'kernel32')){throw "Missing import list for $file"}
    foreach($library in $imports){
        if($library -notin $rules[$file]){throw "Review dependency on $library in $file"}
    }
    # Newer functions may be used through optional probes, never direct imports.
    $newer='(CreateFile2|GetSystemTimePreciseAsFileTime|WaitOnAddress|WakeByAddressSingle|WakeByAddressAll|SetDefaultDllDirectories|AddDllDirectory|GetDpiForWindow|GetDpiForSystem|AdjustWindowRectExForDpi|SetProcessDpiAwarenessContext|GetSystemMetricsForDpi|SetThreadDescription|GetTempPath2W|GetOverlappedResultEx|IsWow64Process2|GetCurrentPackageFullName|GetThreadInformation|SetThreadInformation|GetProcessInformation|SetProcessInformation|SetThreadDpiAwarenessContext|GetSystemCpuSetInformation|GetCurrentThreadStackLimits)'
    $incompatible=$parts -match "^\s+[0-9A-F]+\s+$newer\s*$"
    if($incompatible){throw "Newer direct import in $file $incompatible"}
    Write-Host "PASS $file x64 OS and subsystem, direct imports $($imports -join ' ')"
}
$studio=& $dump /nologo /dependents (Join-Path $BuildFolder 'WinkNyaStudio.dll')
if($LASTEXITCODE -or !($studio -match '^\s*mfplat\.dll\s*$') -or !($studio -match '^\s*d3d11\.dll\s*$')){
    throw 'Full studio dependencies missing from release build'
}
Write-Host 'PASS Media Foundation and Direct3D are isolated in the optional studio module.'
