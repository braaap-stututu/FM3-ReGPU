# Steam Deck optimisations (branch `deck`)

Optimisations measured on a Steam Deck OLED under Proton, kept apart from the defaults every other PC gets: they are
switched on by the **Steam Deck profile** (`src/deck.cpp`) and nowhere else, so the high-end set on `main` is untouched.
All of them are visually lossless: they change how the game reaches the picture (waits, decoder bookkeeping, image
layouts, compiler flags), and each was checked against the picture or the audio samples (below).

## How it turns on

- `settings.ini` `deck=auto|on|off` (default `auto`); `FM3_DECK=0|1` overrides it.
- `auto`: on when the game runs under Wine/Proton (`wine_get_version` in ntdll) on a Steam Deck APU (CPU name
  "AMD Custom APU 0405", LCD, or "AMD Custom APU 0932", OLED).
- The profile only sets environment defaults: a switch set by the player or a test script wins. The log says what it
  did: `deck: Steam Deck profile on (...)` and the switches it set.

## Why the Deck is different: power

The Deck's APU shares one power limit (15 W) between the CPU and the GPU. In FM3's benchmark race (720p, 2x MSAA) it
sits at 15.0 W the whole time, the GPU is 90-99% busy at only ~800 of its 1,600 MHz, and the CPU cores run at 3.2 GHz.
The GPU is the side that limits the frame, but the CPU's watts set the GPU's clock: one extra busy core (a `yes` loop
during the race) cost 6% fps (GPU 834 -> 709 MHz). So on the Deck **CPU work that isn't needed costs frames**, even
though the CPU isn't the bottleneck, and every millisecond of GPU work is a frame-time millisecond.

Measured with `work/scripts/deck/fm3bench.sh` (the game's own benchmark race on a throwaway copy of the profile, plus
telemetry: GPU clock, APU power, temperature, per-thread CPU), interleaved A/B rounds.

## What the profile does

| Switch | What | Deck result |
|---|---|---|
| `FM3_XMA_REUSE=1` | A retired XMA decoder is reset in place (FFmpeg flush, private context restored from a snapshot taken at open, stream frames emptied) instead of being freed and a new one opened. In a race FM3 restarts ~160 audio streams a second (engine sounds); each new FFmpeg XMA2 context is ~8 MB of allocations that Wine maps, faults in and zeroes. | XMA decoder thread 40% -> 10% of a core. **Exact**: `FM3_XMA_REUSE_VERIFY=1` decodes every packet of a reused codec with a freshly opened twin too: 10,000 packets from 4,478 reused codecs, 0 differ. |
| `REGPU_WINE_WAITS=1` (ReGPU) | Short sleeps and timed waits without wineserver timers: vblank ticks (720 Hz at the 360 cap), the frame limiter, the command processor's idle sleep, FM3's ring waits and guest sleeps use `NtDelayExecution` (a nanosleep in Wine) and `NtWaitForSingleObject` with a timeout (one ntsync ioctl). A waitable timer is a wineserver object: each wait was a round trip to the server process. | The game's own timer requests to wineserver: gone (left: Proton's steam.exe helper and the input driver's). Wine only: on Windows these calls are coarser, so it stays off there even when set. |
| frame cap 120 | When `settings.ini` asks for more (121-360) and `FM3_MAX_FPS` isn't set, in memory only (the file keeps its value). The Deck's screen shows at most 90 frames a second (OLED; LCD 60), so frames past 120 are never seen. At a cap of 144 or less ReGPU's vblank ticks at twice the cap instead of 720 Hz and its command processor sleeps when idle (`src/gpu_host.cpp`): CPU work the Deck pays for in GPU clock. | Race +8% on its own; the race never reached 120. |
| `REGPU_VK_NO_MSAA_GENERAL=1` (ReGPU) | Multisampled EDRAM colour surfaces in the optimal layouts instead of `GENERAL`. `GENERAL` is the default because AMD's **Windows** driver decompressed the whole surface at every resolve (9800X3D iGPU 22 -> 56 fps); RADV doesn't, and in `GENERAL` it can't fast-clear, so the main scene's clear after each resolve was a full-bandwidth clear. | Main clear 0.66 -> 0.23 ms; race +4.3% (GPU 9.80 -> 9.25 ms a frame). Picture: the frozen grid differs from the GENERAL build in 15 isolated pixels of 518,400 outside the crowd, as two boots of the same build do. |

### Results (benchmark race, 1280x720, 2x MSAA, Deck OLED, Proton 11, on AC power)

**What you run** (`deck-build/fm3.exe`: the Deck profile + the PGO build below) against the **official 0.43.0-beta
`fm3.exe`**, three interleaved rounds each, the same settings.ini (cap 360; the profile lowers it to 120):

| | 0.43.0-beta | **Deck build** | Change |
|---|---|---|---|
| fps (rounds) | 88.4 (86.8, 91.7, 86.8) | **116.3** (117.2, 115.7, 115.9) | **+31.6%** |
| lowest second | 78.7 | 105.1 | +34% |
| p99 frame time | 17.6 ms | 10.9 ms | -38% |
| GPU ms/frame | 10.2 | 7.5 | |
| GPU clock (same 15 W) | ~810 MHz | ~980 MHz | |

**At a 90 fps cap** (the OLED's refresh; `FM3_MAX_FPS=90`, 2 rounds each): 0.43.0-beta can't quite hold it (88.9 /
89.3 fps, lowest second 83-86, p99 15.7 ms) at the full 15.6 W; the Deck build holds 89.9 / 89.9 (lowest second 88+, p99
12.7-13.0 ms) at **12.9 W, -17% APU power**, 4 C cooler: battery life.

Where it comes from (each A/B'd on its own, interleaved): XMA reuse + Wine waits +5.4%; optimal MSAA layouts +4.3%;
the 120 cap +8%; ReGPU PGO +6.1%; game-code PGO +2.5%; the XMA stream-0 restore and the cached wait switch ~+2%.

**Picture:** the frozen test grid of the Deck build against 0.43.0-beta at the same frame cap differs in 52 isolated
pixels of 499,200 outside the animated crowd, as two boots of one build do. (Different caps freeze the grid at a slightly
different instant of the idle animations, cars and foliage: 0.43.0-beta at 360 against itself at 120 differs in 2,460
pixels. That is the cap, which any player can set in the launcher, not the renderer.) Audio: the XMA reuse is
bit-exact (`FM3_XMA_REUSE_VERIFY`: 10,000 packets, 0 differ).

The race differs a little from run to run (AI cars: 2,250-2,560 draws a frame), so single runs vary by ±3%.

## The Deck build: profile-guided optimisation (PGO)

The draw thread became the limit once the profile was on, so the Deck build is compiled with clang's PGO, recorded on
the Deck: `pgo/deck.profdata` covers ReGPU and the recompiled game code (one benchmark race, instrumented build). Same
code and floating point, different layout and inlining: the picture can't change.

| Benchmark race (with the profile) | fps (3 interleaved rounds) |
|---|---|
| standard build | 106.9 (107.6, 108.0, 105.1) |
| ReGPU PGO | 113.4 (113.5, 113.2, 113.6): +6.1% |
| ReGPU + game code PGO | 116.9 (116.3, 116.4, 117.9): +2.5% on top |

Build it (in the distrobox, see `work/scripts/deck/README.md`):
```
cmake -S . -B build/deck -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$REGPU_TOOLCHAIN \
  -DREGPU_DXC_EXE=/usr/bin/dxc -DFM3_PGO=use -DFM3_PGO_PROFILE=$PWD/pgo/deck.profdata \
  -DFM3_PGO_PPC=use -DFM3_PGO_PPC_PROFILE=$PWD/pgo/deck.profdata
ninja -C build/deck fm3
```
Re-record after large changes (stale functions just build without profile data): `-DFM3_PGO=gen -DFM3_PGO_PPC=gen`
in `build/pgo` (needs LLVM's Windows `clang_rt.profile-x86_64.lib`, also linked as `clang_rt.profile.lib` in the build
folder), then `work/scripts/deck/pgo-record.sh deck.profdata`. Code the race never ran (menus, other modes) is built
as cold: smaller, possibly a little slower; the front end is capped at 120 fps anyway.

## Errors and render checks on the Deck (22 Nov, night)

- **Vulkan validation under Proton:** the Khronos layer (copied from the regpu distrobox to `work/tools/vk-validation`)
  loads through the host loader that winevulkan uses: `VK_ADD_LAYER_PATH=<folder> VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
  VK_KHRONOS_VALIDATION_DEBUG_ACTION=VK_DBG_LAYER_ACTION_LOG_MSG VK_KHRONOS_VALIDATION_LOG_FILENAME=<file>` on the
  benchmark race (fm3bench.sh passes extra variables through).
  - Core validation: 0 messages.
  - Synchronization validation: SYNC-HAZARD-WRITE-AFTER-WRITE in the presenter (overlays blitted over the picture and
    over one another without barriers; the compile overlay overlaps the fps panel). **Fixed** in ReGPU (barriers before
    each overlay and after the letterbox clear; `REGPU_NO_OVERLAY_BARRIER=1` = before). Not Deck-specific: every
    platform has it, so it belongs on `vulkan`/`main` too. Now 0 messages.
  - AMD best practices: advice only (non-fast-clear colours chosen by the game, primitive restart, dynamic state,
    storage usage on render targets); the guest-memory import's expected `VK_ERROR_INVALID_EXTERNAL_HANDLE`; new
    resolve images made readable before their first resolve (UNDEFINED -> read-only).
- **Tour screenshots** (`work/scripts/deck/render_check.py` flags magenta, flat blocks, black/white frames): see the
  tour below.

## Sped-up AI tour of every track (`work/scripts/deck/tour.py`)

A Python port of `tools/tour.ps1` Start-AiTour for the Deck: FM3's race AI drives the player's car
(`FM3_AI_PLAYER=1`) in a Free Play quick race on every layout of every environment, in the Acura #66 ARX-02a (R1, the
fastest class). During each race the game runs fast-forward (`FM3_FIXED_DT_HZ=60`, new in `src/hooks/frame_time.cpp`:
every frame is exactly 1/60 s of game time, the console's own step, so physics behaves as at 60 fps while game time
runs at fps/60 times real time; `FM3_GAME_SPEED=x` multiplies it further). Amalfi Coast's 2-lap race: 43 s real time
uncapped. **Tours run at a 60 fps cap** (the user's request: the Deck stays cool; uncapped only for optimisation tests):
`tour.py --cap 60 --speed 2` = 2/60 s of game time a frame, 2x real time (physics steps as at 30 fps on the console;
the AI still wins races: Amalfi Coast 1st, 77 s a race).
Shots every ~45 s of each race and at the finish go to `work/deck-run/tour/<run>/`, the journal has the times.

**The full tour (22 Nov, 02:00-09:42):** every environment, every layout, on the Deck build. Environments 0-2
uncapped (run `full1`, stopped at the user's request), 3-24 at the 60 cap with `--speed 2 --reboot-every 3` (run
`full2`): 154 races, ~7 h. Races took 26 s (drag strips) to 245 s real time; the AI won most of them.
- **Render:** no fault found. `render_check.py` over all ~400 shots flagged only pre-race shots that are 99% black
  (8 of ~120). The same race on the official 0.43.0-beta build with `FM3_DECK=0` gives the same black first shot,
  a black start shot and the same mid-race fade; shots 4-20 s later show the fly-over normally. These are the game's
  fade-ins, caught by the shot timing. Race shots looked right (cockpit, bonnet, chase and mirror views; Sunset
  Peninsula's oval is pale concrete, bright in the cockpit view by design).
- **Stability:** no crash or hang of the game in ~7 h.
- **One AI stall:** Sedona layouts 9 and 10 (drag strips): the AI crawls in 1st gear at 1-18 mph and stops at 65%
  progress at the same spot (26 game minutes on layout 9; layout 10 again in run `sedona2`). Sedona layouts 11+ untested.
  An AI driving problem, not the renderer. `tour.py --race-timeout` (default 12 min) now ends such a race, and
  `--layout-from` resumes an environment part-way.
- **Layout limit:** the tours raced at most 20 layouts an environment (the old loop limit; now 60). Benchmark,
  Fujimi Kaido and Rally di Positano reached it, so their layouts 20+ were queued afterwards (runs `rest-1`,
  `rest-4`, `rest-14`), with the remaining Sedona layouts (`sedona2`).
  Result: Benchmark had 1 more layout (20), Rally di Positano 1 more (20), Fujimi Kaido a few more; no stuck or failed races (the
  screenshot check of these runs was not finished). From about Fujimi layout 25 on, the script re-raced the last layout up to its 60 limit (same corner,
  same minimap): `tour_state.py --more` does not see the end of Fujimi's list. To fix before the next tour.

## Looked at and left alone

- **Spinning:** the command processor's idle spin and the draw-thread hand-off spin (`REGPU_CP_SPIN_MS`,
  `REGPU_HANDOFF_SPIN=0`): no measurable change.
- **Write-watch faults under Wine:** ~10 us each (VirtualProtect 3.6 us), a few hundred a second: negligible.
- **Zero-copy guest memory:** RADV under Wine refuses to import FM3's guest memory (Wine sections are shared memory;
  amdgpu's user-pointer import takes anonymous memory only; `work/scripts/deck/tests/import_test.cpp`). The guest
  memory must be a section (the 360's physical memory is seen at three addresses), so vertex data goes through the
  vertex arena on the Deck. Not changeable from the game.
- **Depth clears of aliased surfaces:** no measurable GPU time.
- **Upscalers:** FSR 1 87 fps and FSR 3 72 fps against 90 native: their passes cost the Deck's GPU more than the smaller
  scene saves. Hyper "low" (35% scene) reaches 105 fps but is visibly softer: not lossless, not in the profile.
- **A Zen 2 build** (`-march=znver2`, without FMA and FP contraction, so bit-identical arithmetic): 92.7 / 95.3 against
  92.8 / 92.8 fps at the same settings: no gain (faster CPU code saves CPU time, not the watts that set the GPU clock).
  Not kept.
- **A memo in front of the index arena's map** (the profile put that map at ~6% of the draw thread): 116.9 / 116.4 /
  117.9 against 117.8 / 117.1 / 123.7 fps: no gain; reverted.
- **Thread placement** (ReGPU's draw thread alone on a core, its SMT sibling idle): 113.0 / 113.8 against 114.8 /
  111.3 fps: no change.
- **RADV options** (`RADV_PERFTEST=dccmsaa`, `pswave32`, `nggc`): all within noise (the draw thread was the limit).
- **Per-shader register statistics:** `VK_AMD_shader_info` isn't passed through by winevulkan.

## Tools (in the project folder, `work/scripts/deck/`, not in this repo)

- `fm3bench.sh <label> [seconds] [VAR=value ...]`: the benchmark race with telemetry; `FM3_EXE_DIR`, `FM3_USER`,
  `FM3_RUN` pick the build and folders.
- `fm3shot.sh <out.png> [VAR=value ...]`: the frozen test grid's picture through the debug server; compare with
  `tools/analysis/pngdiff_mask.py` (two shots of the same build as the noise pair).
- `telemetry.sh`: GPU clock, APU power, GPU busy, temperature, per-thread CPU and wineserver's CPU while fm3.exe runs.
- `tests/wine_costs.cpp`, `tests/import_test.cpp`: what Wine's operations cost on the Deck; whether RADV imports which
  memory.
- Building on the Deck: `work/scripts/deck/README.md` (clang-cl + xwin in a distrobox).
