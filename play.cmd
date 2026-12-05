@echo off
rem Starts our build of FM3 (build\rel\fm3.exe) for testing: saves and settings in out\user, the log
rem in out\run\fm3.log, and ReGPU's debug server on (port 7341) so tools\fm3ctl.ps1 can attach.
rem Game data: the Disc 1 files hl360 installed (FM3_GAME_DIR overrides it).
setlocal
set "ROOT=%~dp0"
if not defined FM3_GAME_DIR set "FM3_GAME_DIR=%ROOT%reference\rexglue recomp reference\hl360-forza3\game\disc1"
set "FM3_USER_DIR=%ROOT%out\user"
set "REGPU_DEBUG=1"
rem Profile: "Baseline" (out\user\profiles\Baseline), a copy of hl360's Baseline save with its XUID, used since
rem session 11; the old "Player" profile has a damaged save (issue H). Set FM3_PROFILE before running to pick another.
if not defined FM3_PROFILE set "FM3_PROFILE=Baseline"
rem Test runs skip the intro movie (session 18). Set FM3_SKIP_INTRO=0 before running to see it.
if not defined FM3_SKIP_INTRO set "FM3_SKIP_INTRO=1"
rem Which build: build\rel by default (ReXenon's code since session 41); FM3_BUILD=<folder> picks another build\<folder>,
rem e.g. one configured with -DFM3_RECOMPILER=xenonrecomp for an A/B.
if not defined FM3_BUILD set "FM3_BUILD=rel"
if not exist "%ROOT%build\%FM3_BUILD%\fm3.exe" (
    echo build\%FM3_BUILD%\fm3.exe is missing: build it first ^(README.md^).
    pause
    exit /b 1
)
if not exist "%ROOT%out\run" mkdir "%ROOT%out\run"
cd /d "%ROOT%out\run"
rem FM3_MINIMIZED=1 (automated tests): fm3.exe (a console program) shares this console (start /b) instead of opening
rem its own: a new console goes to Windows Terminal, which opens on the user's desktop and takes the focus.
set "FM3_START_B="
if defined FM3_MINIMIZED if not "%FM3_MINIMIZED%"=="0" set "FM3_START_B=/b"
rem FM3_GODOT_WINDOW=1 (frame-ir play-godot.cmd, 2026-12-05: the Godot viewer is the only window): the game's console
rem hidden too (its log is out\run\fm3.log)
if "%FM3_GODOT_WINDOW%"=="1" (
    powershell -NoProfile -Command "Start-Process -FilePath '%ROOT%build\%FM3_BUILD%\fm3.exe' -ArgumentList ('\"' + $env:FM3_GAME_DIR + '\"') -WorkingDirectory '%ROOT%out\run' -WindowStyle Hidden"
    exit /b 0
)
start "" %FM3_START_B% "%ROOT%build\%FM3_BUILD%\fm3.exe" "%FM3_GAME_DIR%"
