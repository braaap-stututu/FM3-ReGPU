# Draws the button icon sets (PlayStation, Nintendo Switch, GameCube, keyboard) and packs them into assets\glyphs.zip,
# which fm3.exe carries as a resource (src\fm3.rc) and src\kernel\zip_overlay.cpp puts in place of the game's own
# icons when settings.ini says button_icons=<set>. The art is drawn by GlyphArt.cs next to this script: nothing comes
# from the game's files, so the zip is ours to commit.
#   powershell -ExecutionPolicy Bypass -File tools\glyphs\make_glyphs.ps1 [-Preview <folder>] [-Scale 4]
# -Preview also writes one PNG sheet a set (the textures enlarged over a checkerboard) for a look without the game.
# Needs Windows PowerShell 5.1 (System.Drawing). Rebuild fm3.exe afterwards: the zip is compiled in.
param([string]$Out = '', [string]$Preview = '', [int]$Scale = 4)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Out) { $Out = Join-Path $root 'assets\glyphs.zip' }
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if ($Preview) {
    $Preview = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Preview)
    New-Item -ItemType Directory -Force $Preview | Out-Null
}
Add-Type -AssemblyName System.Drawing, System.IO.Compression, System.IO.Compression.FileSystem
Add-Type -ReferencedAssemblies System.Drawing, System.IO.Compression, System.IO.Compression.FileSystem `
    -TypeDefinition (Get-Content (Join-Path $PSScriptRoot 'GlyphArt.cs') -Raw)
[GlyphArt]::Build($Out, $Preview, $Scale) | ForEach-Object { Write-Host "glyphs: $_" }
Write-Host ("glyphs: wrote {0} ({1:N0} bytes)" -f $Out, (Get-Item $Out).Length)
