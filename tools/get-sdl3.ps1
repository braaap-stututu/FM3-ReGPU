# SDL3 for the game's native controller support (src/input/pads.cpp: DualSense, DualShock 3 / 4, Switch Pro, Joy-Cons,
# the GameCube adapter, and Switch 2 pads over USB), fetched and built into thirdparty\sdl3 (gitignored):
#   powershell -ExecutionPolicy Bypass -File tools\get-sdl3.ps1 [-Force]
# Why built here and not the official SDL3.dll: that one is built without libusb, and SDL's driver for the Switch 2
# pads (wired) needs it. So:
#   1. libusb 1.0.30's Windows binaries (libusb's own GitHub release, SHA-256 pinned) -> thirdparty\sdl3\libusb;
#   2. the SDL source at tag release-3.4.20 (the commit is checked) -> thirdparty\sdl3\src, unchanged: SDL takes no
#      AI-written code, so nothing in it is patched here, and nothing from here goes upstream;
#   3. built with the project's toolchain (tools\vcenv.cmd: clang-cl, Ninja; static C runtime like fm3.exe) in
#      build\sdl3, with SDL_HIDAPI_LIBUSB on and libusb loaded at run time (SDL3.dll works without the libusb DLL,
#      then without the Switch 2 driver);
#   4. installed to thirdparty\sdl3\include, \lib (SDL3.lib) and \bin (SDL3.dll + libusb-1.0.dll), where CMakeLists.txt
#      looks (FM3_SDL3). Without that folder the game builds without native pads (XInput, keyboard and wheels as before).
# Licences: SDL is zlib, libusb is LGPL 2.1 (its unmodified DLL beside fm3.exe, loaded at run time): NOTICE.md.
param([switch]$Force)
$ErrorActionPreference = 'Continue' # native tools report on stderr; failures are checked by exit code
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
$dir = Join-Path $root 'thirdparty\sdl3'
$build = Join-Path $root 'build\sdl3'
$vcenv = Join-Path $PSScriptRoot 'vcenv.cmd'

$Sdl = @{ Repo = 'https://github.com/libsdl-org/SDL'; Tag = 'release-3.4.20'; Commit = 'f00dc919ca35b9756316e86c4777392de442f9b2' }
$LibUsb = @{ Url = 'https://github.com/libusb/libusb/releases/download/v1.0.30/libusb-1.0.30.7z'
    Sha256 = '7FB1DFEC805B97983763D7D0AE244320DA12ADD1003D4249C96CC4D586398C79' }

function Say([string]$t) { Write-Host "sdl3: $t" }

if (-not $Force -and (Test-Path "$dir\bin\SDL3.dll") -and (Test-Path "$dir\lib\SDL3.lib") -and (Test-Path "$dir\include\SDL3\SDL.h")) {
    Say 'already built (thirdparty\sdl3\bin\SDL3.dll); -Force rebuilds'
    return
}
New-Item -ItemType Directory -Force "$dir\downloads" | Out-Null

# ---- libusb (binaries: its DLL is loaded at run time, its header and import library are needed to build SDL)
$z = Join-Path $dir 'downloads\libusb-1.0.30.7z'
if (-not (Test-Path $z) -or (Get-FileHash $z -Algorithm SHA256).Hash -ne $LibUsb.Sha256) {
    Say 'downloading libusb-1.0.30.7z (7.5 MB)'
    & curl.exe -L --fail --retry 3 --silent --show-error -o "$z.part" $LibUsb.Url
    if ($LASTEXITCODE -ne 0) { throw "download failed: $($LibUsb.Url)" }
    $got = (Get-FileHash "$z.part" -Algorithm SHA256).Hash
    if ($got -ne $LibUsb.Sha256) { Remove-Item "$z.part"; throw "libusb-1.0.30.7z: SHA-256 mismatch ($got)" }
    Move-Item -Force "$z.part" $z
}
if (Test-Path "$dir\libusb") { Remove-Item -Recurse -Force "$dir\libusb" }
New-Item -ItemType Directory -Force "$dir\libusb" | Out-Null
& "$env:SystemRoot\System32\tar.exe" -x -f $z -C "$dir\libusb"   # (Windows' tar reads 7z)
if ($LASTEXITCODE -ne 0) { throw 'tar could not unpack libusb-1.0.30.7z (needs Windows 11 or a recent Windows 10)' }
$usbLib = Join-Path $dir 'libusb\VS2022\MS64\dll\libusb-1.0.lib'
$usbDll = Join-Path $dir 'libusb\VS2022\MS64\dll\libusb-1.0.dll'
if (-not (Test-Path $usbLib) -or -not (Test-Path $usbDll)) { throw 'the libusb archive has no VS2022\MS64\dll\libusb-1.0.{lib,dll}' }

# ---- the SDL source, at the pinned release
if (-not (Test-Path "$dir\src\CMakeLists.txt")) {
    Say "cloning SDL $($Sdl.Tag)"
    & git -c advice.detachedHead=false clone --quiet --depth 1 --branch $Sdl.Tag $Sdl.Repo "$dir\src" 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'git clone of SDL failed' }
}
$head = (& git -C "$dir\src" rev-parse HEAD).Trim()
if ($head -ne $Sdl.Commit) { throw "thirdparty\sdl3\src is at $head, not $($Sdl.Tag) ($($Sdl.Commit)): delete the folder and rerun" }
if (& git -C "$dir\src" status --porcelain) { throw 'thirdparty\sdl3\src has local changes: SDL is built unchanged (delete the folder and rerun)' }

# ---- build and install
function Fwd([string]$p) { $p -replace '\\', '/' }
if ($Force -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }
$cfg = @(
    "-S `"$(Fwd "$dir\src")`"", "-B `"$(Fwd $build)`"", '-G Ninja', '-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_C_COMPILER=clang-cl', '-DCMAKE_CXX_COMPILER=clang-cl', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded',
    '-DSDL_SHARED=ON', '-DSDL_STATIC=OFF', '-DSDL_TEST_LIBRARY=OFF', '-DSDL_TESTS=OFF', '-DSDL_EXAMPLES=OFF',
    '-DSDL_HIDAPI_LIBUSB=ON', '-DSDL_HIDAPI_LIBUSB_SHARED=ON',
    "-DLibUSB_LIBRARY=`"$(Fwd $usbLib)`"", "-DLibUSB_INCLUDE_PATH=`"$(Fwd "$dir\libusb\include")`""
) -join ' '
Say 'configuring'
& cmd /c "`"$vcenv`" cmake $cfg > `"$dir\downloads\configure.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$dir\downloads\configure.log" -Tail 30; throw 'configuring SDL failed (thirdparty\sdl3\downloads\configure.log)' }
$cache = Get-Content (Join-Path $build 'CMakeCache.txt')
$summary = Get-Content "$dir\downloads\configure.log" | Where-Object { $_ -match 'LIBUSB|libusb' }
if (-not ($summary -match 'SDL_HIDAPI_LIBUSB\s.*ON') -and -not ((Get-Content (Join-Path $build 'include-config-release\build_config\SDL_build_config.h') -ErrorAction SilentlyContinue) -match '#define HAVE_LIBUSB 1')) {
    $summary | Out-Host
    throw 'SDL configured without libusb: the Switch 2 driver would be missing'
}
Say 'building (a minute or two)'
& cmd /c "`"$vcenv`" ninja -C `"$(Fwd $build)`" > `"$dir\downloads\build.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$dir\downloads\build.log" -Tail 30; throw 'building SDL failed (thirdparty\sdl3\downloads\build.log)' }
foreach ($old in 'include', 'lib', 'bin', 'share') { if (Test-Path "$dir\$old") { Remove-Item -Recurse -Force "$dir\$old" } }
& cmd /c "`"$vcenv`" cmake --install `"$(Fwd $build)`" --prefix `"$(Fwd $dir)`" > `"$dir\downloads\install.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$dir\downloads\install.log" -Tail 20; throw 'installing SDL failed' }
Copy-Item $usbDll "$dir\bin\libusb-1.0.dll" -Force
Copy-Item "$dir\src\LICENSE.txt" "$dir\bin\SDL3-LICENSE.txt" -Force
# (libusb's binary archive has no licence file: its LGPL text from the same tag, shipped with the DLL)
& curl.exe -L --fail --retry 3 --silent --show-error -o "$dir\bin\libusb-COPYING.txt" 'https://raw.githubusercontent.com/libusb/libusb/v1.0.30/COPYING'
if ($LASTEXITCODE -ne 0) { throw 'download of libusb''s COPYING failed' }
if (-not (Test-Path "$dir\bin\SDL3.dll") -or -not (Test-Path "$dir\lib\SDL3.lib")) { throw 'the install has no bin\SDL3.dll or lib\SDL3.lib' }
Say ("done: thirdparty\sdl3\bin\SDL3.dll ({0:N0} KB) + libusb-1.0.dll; reconfigure and rebuild the game (README, Build)" -f ((Get-Item "$dir\bin\SDL3.dll").Length / 1KB))
