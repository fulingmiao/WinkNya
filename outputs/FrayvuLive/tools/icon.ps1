# Both applications use the same native artwork and ICO renderer.
param([string]$Out, [string]$TestBinary, [switch]$Shortcut)
$ErrorActionPreference='Stop'
& (Join-Path $PSScriptRoot '..\..\QingFrame\tools\icon.ps1') -Live -Shortcut:$Shortcut -TestBinary $TestBinary -Output $Out
