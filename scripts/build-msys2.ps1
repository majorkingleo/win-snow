#requires -Version 5.1
<#
.SYNOPSIS
  Build WinSnow natively on Windows with MSYS2/MinGW-w64 (MSYS2 in D:\msys64).

.DESCRIPTION
  Starts MSYS2 bash with MSYSTEM=MINGW64 and runs the existing build scripts
  with the native tool names (g++, windres, strip). Same approach as
  Serial2ChannelFox/scripts/build.ps1 in serial2channel.

  Target:
    Test      native engine/config tests (scripts/test-engine-linux.sh)
    Snow      build-win32/wsnow.exe
    Fox       FOX 2 library for the settings window (extern/fox-toolkit-phase2)
    Settings  build-win32/wsnow-settings.exe (builds FOX first when missing)
    All       Test, Snow, Settings (default)
    Release   tests, both exes, then dist/winsnow-<version>-win64/ and the zip

.EXAMPLE
  .\scripts\build-msys2.ps1
  .\scripts\build-msys2.ps1 -Target Snow -Clean
  .\scripts\build-msys2.ps1 -Target Snow -Console -Run
#>
[CmdletBinding()]
param(
  [ValidateSet('All', 'Test', 'Snow', 'Fox', 'Settings', 'Release')]
  [string]$Target = 'All',
  [switch]$Clean,
  [switch]$Console,
  [switch]$Run
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$msysRoot = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'D:\msys64' }
$bash = Join-Path $msysRoot 'usr\bin\bash.exe'
if (-not (Test-Path $bash)) {
  throw "MSYS2 bash not found: $bash (set MSYS2_ROOT)"
}

$env:MSYSTEM = 'MINGW64'
$env:CHERE_INVOKING = '1'

$foxDir = 'extern/fox-toolkit-phase2'
$foxBuild = "$foxDir/tmp/build-fox2-win-cmake"
$native = 'CXX=g++ WINDRES=windres STRIP=strip'
if ($Console) { $native += ' WSNOW_CONSOLE=1' }

$commands = @()
if ($Clean) {
  $commands += 'rm -rf build-win32 build-native'
}

if ($Target -in 'All', 'Test') {
  $commands += './scripts/test-engine-linux.sh'
}
if ($Target -in 'All', 'Snow') {
  $commands += "$native ./scripts/build-snow.sh"
}
if ($Target -in 'All', 'Settings', 'Fox', 'Release') {
  $commands += "[ -f $foxBuild/lib/libFOX-2.0.dll.a ] || $foxDir/scripts/build-fox2-mingw.sh --cmake --release"
}
if ($Target -in 'All', 'Settings') {
  $commands += "$native FOX_BUILD=`$PWD/$foxBuild ./scripts/build-settings.sh"
}
if ($Target -eq 'Release') {
  # release.sh builds both executables and runs the tests itself.
  $commands += "$native FOX_BUILD=`$PWD/$foxBuild ./scripts/release.sh"
}

$script = 'set -e; ' + ($commands -join '; ')

Push-Location $root
try {
  & $bash -lc $script
  if ($LASTEXITCODE -ne 0) {
    throw "build failed with exit code $LASTEXITCODE"
  }

  if ($Run) {
    $exe = Join-Path $root 'build-win32\wsnow.exe'
    if (-not (Test-Path $exe)) {
      throw "executable not found: $exe"
    }
    Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)
  }
}
finally {
  Pop-Location
}
