# Research

Investigations that are not bugs yet: options, feasibility studies and leads with no code behind them. Open bugs
live in [OPEN-ISSUES.md](OPEN-ISSUES.md), vinyl/livery work in [VINYLISSUES.md](VINYLISSUES.md).

**Session 21–22 studies (2026-11-10, cloud, no code; first local steps in each):**
| Study | One-line result |
|---|---|
| [Installer](#installer-for-a-public-release-how-the-sibling-ports-do-it-session-21-2026-11-10) | FM2/FM4: Inno Setup per user, own-disc hash check, bundled Python, GitHub patch-zip updater. FH1R: builds the game on the player's PC, SignPath signing. FM3: Inno + the launcher's C# XISO/STFS, self-contained launcher; **decide: ship the exe or build locally, and signing** |
| [Half-rate shading (VRS)](#half-rate-shading-variable-rate-shading-for-weak-gpus-and-igpus-session-21-2026-11-10) | Feasible without shader changes (tier 1 per draw, live A/B); scene draws only, never liveries/pictures/HUD/alpha-tested; no VRS on Vega APUs, Polaris, RDNA1, Pascal, old Intel; render scale + FSR stays the bigger iGPU lever; measure the pixel-shader share first |
| [Telemetry to SimHub](#telemetry-out-to-simhub-forza-data-out-udp-session-21-2026-11-10) | Send FM7's 311-byte Forza "Data Out" Dash packet over UDP; SimHub's Forza profile reads it; needs FM3's car-physics object (the telemetry pages' getters are the shortcut) |
| [Benchmark tools](#benchmark-tools-the-players-car-driven-by-the-games-ai-and-a-frozen-grid-session-21-2026-11-10) | Frozen world while rendering: dt 0 in `frame_time.cpp` (small, our code). AI on the player car: FH1R's native-AI takeover (opponent factory + releasing the human override). AI throttle/brake/clutch: one float controls block per car in FH1 (+3904), very likely in FM3 too; same RE as telemetry |
| [FH1R latest + Sonic Unleashed](#fh1-reimagineds-latest-performance-work-and-sonic-unleashed-recompiled-session-22-2026-11-10) (session 22) | FH1R: CP on two threads (+13%/≥6 cores, −11% on 4), only changed register writes recorded, descriptor reuse −7%/draw, **GPU time by work kind: RT transfers were 37% of the GPU frame**; their ReGPU plugin uses `REGPU_ANISO_FROM_FETCH` (never tried on FM3), tile merge 0 gain, PGO +6%. Upstream ReGPU: 15 commits past our pin (vertex reach, view submit, one-copy queries). Unleashed: hardware MSAA resolve, pipelines built at asset load (`non_volatile_as_local` later measured as a loss by Pinyon Shift) |
| [Pinyon Shift](#pinyon-shift-fh1-recomp-performance-leads-session-22-2026-11-10) (session 22) | GPU: fetch state as shader variants (our `TFetch` branches on gamma/exp/swizzle per fetch; ~5% there), per-shader price list first, per-hash 0×Inf rule with a NaN scrub (car paint is the risky one), depth-alias copies −1.1 ms, specialised resolves. CPU: inline register save/restore, fewer MXCSR toggles, `SetPWLGamma` every frame (30% of FH1's render thread); **`non_volatile_as_local` 20–27% slower**. Stutter: wait for pipelines at submit, long-frame sampler, slow SQLite views after a race |
| [ITC-Recomp](#import-tuner-challenge-recomp-itc-recomp-its-frame-interpolation-and-other-leads-session-22-2026-11-10) (session 22) | Its frame interpolation (30 Hz logic, blended render-only frames) has **no performance merit for FM3**: FM3 already simulates every frame with a real dt, and a blended frame costs the GPU the same. Frame generation (FSR 3 FG / AMD AFMF) is the GPU-saving kind. Leads: untile by runs + SIMD swaps (33 → 10 ms texture loads), texture changes from writes (741 of 748 hash "changes" were false, row padding) |
| [Upscalers and frame generation](#upscalers-and-frame-generation-fsr-134-dlss-dlaa-xess-frame-generation-session-22-2026-11-10) | Motion vectors/jitter/scene-only upscale already in ReGPU; FSR 4 INT8 for RX 7000 via FSR SDK 2.4 + upstream's `Fsr4Evaluate`; DLSS/DLAA code exists (build switch + SDK); XeSS one new file; frame generation large (HUD-less image, mirror, pacing): use AFMF/Smooth Motion |
| [FPS counter and graph](#fps-counter-and-frame-time-graph-session-22-2026-11-10) | A ReGPU patch beside the timer panel: present intervals, 240-sample graph, redrawn ≤20/s, `REGPU_FPS` 0/1/2 + launcher |
| [Splash screens](#skipping-the-two-splash-screens-before-press-a-to-start-session-22-2026-11-10) | The boot sequence is already cut to 0.05 s each; which two screens remain needs the user's screenshots; likely the legal screens' fades or a startup/notice screen |
| [Triple screen, three instances](#triple-screen-over-a-virtual-lan-three-instances-like-three-consoles-session-22-2026-11-10) | FM3's multi-screen ran over a LAN (3 consoles); our networking is stubbed; FH1R's virtual System Link (per-instance UDP ports, virtual secure IPs) is the design; 3 user folders + 3 monitors; ~3x CPU/RAM/GPU |
| [Triple screen, one instance](#single-instance-triple-screen-session-22-2026-11-10) | 48:9 flat (needs the aspect hook) → per-screen homography warp → three projections via one clip-space matrix per view (P·R·P⁻¹), ~3x main-scene GPU |
| [Engine sound](#engine-sound-smoothing-the-cuts-session-22-2026-11-10) | FM2's fix is universal (12,541 of 18,292 engine sounds): exact trims + an offline seamless-loop table. We apply no XMA trims at all: prime suspect for the sweep; port trims first, then compare hl360 |
| [MCLA-Recomp](#midnight-club-la-recomp-mcla-recomp-performance-leads-session-25-2026-11-11) (session 25) | One guest tile instead of merging tiles (the game's tile count forced to 1 + a larger EDRAM: frames -9 to -20%, CP -28 to -35%); rectangle clears made real clears (the missing piece of our L10); Windows 11 drops `timeBeginPeriod` for hidden windows (our minimized test boots!); lock-free guest atomics; per-core-count defaults and a 4-core test method; sleeps only under a frame cap; per-frame pipeline wait budget |
| [VR](#vr-after-fh1rs-design-session-22-2026-11-10) | FH1R: virtual screen → head pose into the camera director's view matrix (two readers hooked: renderer camera + frustum) → HUD panel → true stereo by replaying the scene segment per eye with clip.x −= P00·d (+2–3 ms GPU). For FM3: OpenXR on ReGPU's D3D12 first, then find FM3's view matrix (shared RE with telemetry/ultrawide). Splash addendum: legal/ESRB likely cover the startup load |
| [Project Forza Plus 3](#project-forza-plus-3-as-an-option-session-29-2026-11-12) (session 29) | Data-only mod (18 pre-extracted DLC folders, `Media` overrides, 4 career DBs); its `default.xex` is not used. **Blockers:** Q9 re-signing (not ported), mods can't replace a whole zip or DLC files, licence masks must be FFFFFFFF. Plan: launcher installs from the player's own zip into a separate mod folder + DLC root, career-mode dropdown, separate profile; ~5 steps |
| [Cars from FM4, FH1, FH2](#cars-from-fm4-fh1-and-fh2-xbox-360-as-a-mod-2026-12-04) (2026-12-04) | Done before: GPL ForzaStudio EVO ports FM4/FH1/FH2 cars to FM3 (carbin, textures, ~99 DB rows, strings, dash) and builds FM3 DLC packages, checked in game on Xenia. FM4 Disc 1 alone has 91 cars FM3 lacks. **Recommended:** EVO as the player's converter + our DLC tile installs the package; risks: id clashes hidden by our INSERT OR IGNORE merge, EVO not seeing our unpacked packs. Own MIT converter = many sessions |
| [Ray tracing](#ray-tracing-and-screen-space-effects-session-29-2026-11-12) (session 29) | No full ray tracing or path tracing (ReGPU sees draws and shaders, not a scene; hits would need the game's pixel shaders). Realistic, all opt-in: (1) screen-space AO + reflections from depth, (2) ray-traced shadows/AO from captured vertex positions, (3) ray-traced reflections with simplified hit colour. Prerequisites: camera/projection matrices (shared with VR/telemetry/ultrawide), the scene/HUD split ReGPU already finds |
| [Vendor-specific speed-ups](#vendor-specific-speed-ups-amd-nvidia-intel-session-29-2026-11-12) (session 29) | AMD first (testable here): an RGP capture of the frozen grid for **decompress barriers** (RDNA colour/depth compression lost to copies, barriers or UAV flags), then GPU upload heaps (ReBAR), compute wave size (needs DXC), async compute, AFMF 2. NVIDIA/Intel: mostly features (DLSS/Reflex/Smooth Motion, XeSS); Arc needs ReBAR. As far as we know untried in any 360 recomp: write results up for the sibling ports. PERF-PLAN L45-L50 |
| [Linux, Proton and the Steam Deck](#linux-proton-and-the-steam-deck-session-29-2026-11-12) (session 29) | Run through Proton (vkd3d-proton on RADV), no native port. Launcher (WebView2) likely broken under Wine: run `fm3.exe` with `settings.ini` or port the launcher natively. Per-platform defaults under Wine (vertex arena write watch, sleeps, workers), Deck preset, gamescope for caps/FSR. **User has 3 dual-boot machines** (7900 XTX, 6650 XT, Deck OLED + Win11 SD): same-hardware Windows vs Proton A/Bs. PERF-PLAN L51-L53 |
| [TAAU (TAA upscaling)](#taau-taa-upscaling-session-39-2026-11-16) (session 39) | Feasible and small: our TAA already has jitter, motion vectors, depth, history and the mip bias; TAAU = the same resolve run at output size from a lower-res scene (one new compute pass + an `upscaler=taau` entry). Worth it mainly for weak GPUs (iGPU, Steam Deck): cheaper than FSR 3, much sharper than FSR 1/bilinear; on the 7900 XTX at 1440p no gain (draw-thread bound). Measure the motion vectors' cost on the iGPU first |
| [A launcher without a web view, for SteamOS game mode](#a-launcher-without-a-web-view-for-steamos-game-mode-cloud-2026-11-16) (cloud, 2026-11-16/17) | Game mode = gamescope: one app window on screen, X11 via Xwayland, **no file-picker portal**, Steam must keep tracking the process it started. Recommended: **options and installer inside `fm3.exe`** (Dear ImGui on ReGPU's D3D12 = vkd3d-proton there; the Unleashed Recompiled pattern), the existing C# launcher kept for desktop; headless `--install-disc1/2` reused. Alternative keeping C#: **Avalonia** (X11, Skia) + SDL3 for the pad. Zero-work stopgap: Steam shortcut runs `--play`, set up in desktop mode |
| [In-game options menu, quit tab and restart prompt](#in-game-options-menu-quit-tab-and-restart-prompt-cloud-2026-11-16) (cloud, 2026-11-16/17) | A **host overlay menu** (Dear ImGui on ReGPU's present, one new ReGPU host callback), not a tab in FM3's own menus (unknown UI system, fonts lack glyphs). Opened by F1 / BACK+START; while open the game gets a neutral pad (`ReadPad`) and the world is held (`FM3_FREEZE_TIME` hook). Quit = the existing `WM_CLOSE` save-and-exit. Restart prompt: every setting tagged live / restart in one shared schema; on closing the menu, restart keys that differ from the values this process **started** with list in a dialog (Restart now / Later / Undo). Restart = exit code 3 to a supervisor `fm3.exe` that relaunches (Steam keeps tracking it) |
| [Steam Deck optimisations](#steam-deck-optimisations-session-44-2026-11-18) (session 44) | Measure on the Deck first (GPU busy vs CPU; nobody knows which limits its 70-90 fps grid). Wine-specific costs never checked: high-resolution waitable timers (maybe unsupported or a wineserver round trip each wait), the vertex arena's write faults (SIGSEGV per fault under Wine), our pipeline library being a dummy under vkd3d-proton's own cache. Then a "Steam Deck" launcher preset of existing parts and opt-in 4-core thread pinning |
| [Triple screen speed](#triple-screen-speed-session-44-2026-11-18) (session 44) | Triple is draw-thread bound (~130 vs ~300 fps centre only): each side screen replays every main-view draw of FM3's 166-degree frustum, though roughly half lie off that screen. Per-screen draw threads: no (shared per-frame state, serial GPU queue, s37: workers ~2x the cost per draw). Do instead: per-screen cull from last frame's GPU answers (Hyper cull keyed by screen), then FM3's own object cull per screen, view instancing as the long shot |
| [More ways to optimise](#more-ways-to-optimise-session-45-2026-11-19) (session 45) | After the experimental branch: FM2's draw-path cuts of 15 Nov (FX +12%, +6.6%) mostly not here yet; **40% of race draws repeat an earlier draw's whole state in the frame** (a frame-wide translated-state cache); FM2's thread pinning for 4-core CPUs; the 4-entry sampler table (FM2 +5.3% GPU); Vulkan; frame generation; **Fable's review:** floats/ring writes moved to the replay thread (10-18%), no pixel shader for depth-only draws, cache keys per state part, ring-wait timer check |
| [ReXenon instead of XenonRecomp](#rexenon-instead-of-xenonrecomp-cloud-2026-11-16) (cloud, 2026-11-16/17) | Feasible and fairly cheap: ReXenon (MIT, by ReGPU's author, built for the FM2 port) already carries 4 of our 5 XenonRecomp patches (divides, MSR[EE] hook, switch on u32, VMX128/`vcmpbfp`/`vsldoi128`); the per-image name prefix is unused in FM3. Gains: fails loudly on what it can't translate, `PPC_MFTB()` replaces `patch_mftb.py`, fixed `vpkd3d128`/`dcbz`/memset-class bugs, relaxed-atomic guest accesses (FM2: main thread -10..17% CPU on Zen 3, ~0 on an FX). Risk: days old, no human playtests yet. Try it side by side (`out/ppc-rx`), not as a swap. **Done in session 41:** added beside XenonRecomp, then made the default (NOTES session 41) |
| [Intel iGPUs (Iris Xe, UHD): causes and fixes](#intel-igpus-iris-xe-uhd-causes-and-fixes-cloud-2026-11-17) (cloud, 2026-11-16/17) | A tester's i5-1135G7 (Iris Xe, 32 GB DDR4) ran far below the user's Steam Deck. On paper the GPUs are equal (~1.6 TFLOPS); the Deck has ~1.7x the memory bandwidth, RADV/ACO under Proton and a GPU we tuned for. Check first: settings, single-channel RAM (Iris Xe then runs as "UHD Graphics"), power mode, driver. Code leads (none tested on Intel): constants-driven branches specialised away (Intel's own top rule), root-signature hints, UMA paths (no vertex-arena copy, textures written in place), MSAA off + post AA, resolve shader trick, XeSS, DXC/FP16 |

## Installer for a public release: how the sibling ports do it (session 21, 2026-11-10)
Read from the public repos (`zer0ducksgiven/Forza-Motorsport-2-ReGPU`, `Aiden-Piercee/Fuzzy-Rittersport-4-ReGPU`, the
user's `Fuzzy-Rittersport-4-ReGPU-testing`, `FH1-ReImagined/ForzaHorizon1-ReImagined`; shallow clones, read only).

### FM2 (and FM4, which copied it: same `installer/fm2.iss`, minus FM2's later space check and error log)
- **Inno Setup 6** script `installer/fm2.iss`, built by `installer/build-installer.ps1 -Version x.y.z` →
  `installer/dist/FM2-Setup-<version>.exe`. **Per user, no admin rights** (`PrivilegesRequired=lowest`,
  default folder `{localappdata}\FM2`), lzma2 solid, modern wizard, start-menu and optional desktop shortcut,
  "Open the launcher" at the end. A fixed `AppId` GUID so later versions upgrade the same install.
- **No game files in the installer.** Wizard pages ask for the player's own disc image (.iso), the title update
  and an optional DLC folder. Each is **checked against the build on the page's Next button** (the disc's
  `default.xex` SHA-256 and the title update's SHA-256 are hard-coded in `setup_game.py`); a wrong disc stops there.
- The disc and title-update work runs in a **bundled Python** (the embeddable 3.12 package in the payload, with
  their `xiso.py`/`stfs.py` + `setup_game.py`: `check-iso`, `check-tu`, `install`, `space`). After the files are
  copied, the installer runs `install`: unpacks the title update to `Documents\fm2\update`, copies DLC to
  `Documents\fm2\dlc`, extracts the disc into `{app}\game`. Output goes to `{app}\out\setup.log`; a failure shows the
  log's last line. FM2 added a **6 GB free-space check** on the folder page after installs failed half-way.
- **.NET runtime:** the launcher is framework-dependent; if the .NET 10 Desktop Runtime is missing, the installer
  downloads it from `aka.ms` on the Ready page and runs it quietly (Windows asks for admin rights for that step only;
  a failed download still installs the game).
- **What ships:** `build\tu\*` (fm2.exe, its DLLs, minus `nvngx_dlss.dll` and `xenos_dis.exe`), the published
  launcher, scripts (`play.cmd`, `benchmark.cmd`, perf tests, `TESTING.md`) and `changelog.txt`. The recompiled
  exe is shipped, built by the maintainer.
- **Updates:** `tools/make_patch.py <version>` builds `FM2-<version>-patch.zip` (fm2.exe, d3dcompiler, the launcher,
  the changelog; names checked on read-back: no control characters, nothing outside the install). The launcher's
  `Updater.cs` reads `api.github.com/repos/<repo>/releases/latest`, downloads the `*-patch.zip` asset and unpacks it
  over the install; running launcher files are **renamed to `*.old`** first (Windows lets a running exe be renamed,
  not overwritten) and deleted at the next start. `--apply <zip>` applies one by hand. The exe also does a
  background update check (`src/update_check.cpp`, WinHTTP, 4 s timeouts, any failure silent). The version comes
  from fm2.exe's version resource (`ProductVersion`), else `version.txt`. A GitHub workflow posts each release to
  Discord. Lesson in `make_patch.py`: a DLL the old launcher holds open (SDL3) can't be replaced: leave unchanged
  DLLs out of the patch.
- **Linux:** `tools/make_linux.py` → `FM2-Linux-<version>.tar.gz`: the Windows exe and DLLs (no DLSS: no NGX under
  vkd3d-proton), `play.sh`/`setup.sh` for Proton, the same Python helpers, the launcher published self-contained
  for `linux-x64` (WebKitGTK).

### FH1-ReImagined (a different model)
- Also Inno Setup, per user (`{localappdata}\Programs\...`), but it ships **no game code at all, not even the
  recompiled exe**: the release holds the launcher (PyInstaller), the project's sources and a patched SDK overlay;
  **the player's machine runs the recompiler and builds the game** (~4.6 min at 4 jobs on 8 cores), resumable,
  rebuilt only when something changed. A legal choice: the shipped bytes contain nothing derived from the game.
- Built in **GitHub Actions** (`release.yml`: tests, Linux/Windows/macOS packages, Flatpak), `SHA256SUMS` over the
  release assets (`release_checksums.py`), the updater checks each download's SHA-256 (GitHub's asset digest).
- **Code signing through SignPath Foundation** (free for open-source projects): the launcher, the Inno uninstaller
  and the installer are signed in CI (`launcher/packaging/signpath/*.xml`, off until the repo variables exist;
  release signing needs a maintainer's approval per request). They also build PyInstaller's bootloader from
  source because antivirus flagged the stock one: unsigned recompiled exes get SmartScreen warnings and false
  positives.
- Installer extras: version resource on the installer (antivirus reports name it), licence page, privacy policy
  page + "Online features" opt-out, VC++ redistributable installed only when missing.

### What FM3 would need (recommendation)
1. **Inno Setup, per user, FM2's layout**, with a fixed AppId. Wizard: Disc 1 .iso (required: check `default.xex`
   SHA-256 `aa15372c…8742`, the hash in CLAUDE.md), Disc 2 .iso (optional), a free-space check (Disc 1 is 6.8 GB:
   ask for ~8 GB). **No bundled Python needed:** our launcher already reads XISO and STFS in C# (`XIso.cs`, `Stfs.cs`,
   `Disc2.cs`, `--install-disc2`); add `--check-disc1 <iso>` and `--install-disc1 <iso> <dir>` and have the installer
   call the launcher (log to `{app}\out\setup.log`, show its last line on failure, as FM2 does).
2. **Runtimes:** fm3.exe links the CRT statically (`CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded`), so no VC++
   redistributable. The launcher is framework-dependent .NET 9 (Photino needs the plain .NET runtime, not the Desktop
   one): either download it like FM2 (admin prompt) or **publish the launcher self-contained** (~70 MB more, no
   runtime step: simpler for players). WebView2 is in Windows 11; Windows 10 may need the Evergreen bootstrapper.
3. **Payload:** `fm3.exe`, `d3dcompiler_47.dll`, the FFmpeg LGPL DLLs (avcodec/avutil/swresample: ship the LGPL
   notice and a link to the exact source build), FidelityFX's signed DLLs, the launcher, `changelog.txt`, licences
   (`LICENSE`, `NOTICE.md`, `NOTICE-wheel.md`, FFmpeg, FidelityFX). Never `reference/`, `dumps/`, ISOs, `out/user`.
   Leave out debug-only scripts or keep `play.cmd` as "start without the launcher".
4. **Updates:** port the FM4 fork's `Updater.cs` (CLAUDE.md lists it as not yet ported) + a `make_patch.py`
   equivalent; give fm3.exe a version resource; a release workflow attaching the installer, the patch zip and
   `SHA256SUMS`.
5. **Decide first (user):** ship the recompiled exe (FM2/FM4) or build on the player's machine (FH1R: legally
   cleanest, but needs the LLVM/MSVC toolchain on the player's PC, and our recompile + build takes much longer
   than FH1R's). And whether to sign (SignPath Foundation application) before the first public release.
6. Before release: the user dir is `Documents\fm3` and the game runs in `{app}\out\run` (logs, captures): fine under
   `{localappdata}`, but the debug server must default off in a release build.

## Half-rate shading (variable-rate shading) for weak GPUs and iGPUs (session 21, 2026-11-10)
**Asked (user):** an option that shades at half rate on weak GPUs. The tool for it is D3D12 **variable-rate shading
(VRS)**: the pixel shader runs once per 2x1, 1x2 or 2x2 block of pixels instead of per pixel, while rasterisation,
depth and coverage stay per pixel (edges of triangles stay sharp; surfaces get softer). Nothing checked in ReGPU's
source here (the submodule isn't checked out in the cloud container); this is the design and its limits.

### What it can and can't save
- It cuts **pixel-shader work only**: 2x1/1x2 up to half, 2x2 up to a quarter, on draws where it is applied. It does
  not cut render-target writes, blending, depth traffic, resolves or texture uploads. ReGPU's render targets are
  RGBA16F + D32S8 (8 bytes a pixel each), so on a bandwidth-starved iGPU much of the frame isn't pixel-shader work.
  Games report ~5–15% overall for 2x2 on the parts of the scene they apply it to; nothing measured on FM3.
- **Our own evidence that the shader part is big:** on the 7900 XTX at 1440p 4x the main scene is 3.08 of 4.72 ms and
  the AI cars' cost is pixel shading of their materials (session 20). Whether that holds on an iGPU at 720p 1x is
  unknown: measure first (`REGPU_GPU_PASSES=1` / `REGPU_GPU_SHADERS=1` on an iGPU, or RGP/PIX).
- **Lower render scale + FSR (already in the launcher) is the stronger lever** for iGPUs: it cuts every per-pixel
  cost, bandwidth included. VRS is a finer tool on top: full resolution for edges and the HUD, cheaper shading inside
  surfaces.

### Which GPUs have it (`CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6).VariableShadingRateTier`)
- **Tier 1** (one rate per draw): Intel from Gen11 (Ice Lake) on; NVIDIA Turing and later; AMD RDNA2 and later.
- **Tier 2** (also a screen-space rate image and a per-primitive rate): NVIDIA Turing and later, AMD RDNA2 and later,
  Intel Arc. Intel Iris Xe (Tiger Lake and later laptops): at least tier 1, check the reported tier.
- **None:** AMD Vega-based APUs (Ryzen 2000–5000G/U, the common older iGPUs), Polaris (RX 400/500), RDNA1 (RX 5000),
  NVIDIA Pascal (GTX 10xx), Intel UHD before Gen11. **Many of the weakest machines can't use it**; the newer iGPUs
  can (Radeon 680M/780M/890M, Steam Deck through vkd3d-proton's `VK_KHR_fragment_shading_rate`, Iris Xe, Arc).
- So the option must hide itself when the tier is 0 (the launcher can't know: fm3.exe logs the tier and ignores the
  setting on such GPUs; or the launcher asks DXGI/D3D12 itself, like the GPU-choice study).

### How it fits ReGPU (game-neutral, behind a `REGPU_*` switch)
- **No shader changes:** per-draw rates (`RSSetShadingRate`) and the rate image (`RSSetShadingRateImage`) need only
  `ID3D12GraphicsCommandList5`, and work with ReGPU's FXC/SM 5.1 shaders (only the per-primitive `SV_ShadingRate`
  output needs SM 6.4). No pipeline (PSO) change, so no new shader or pipeline cache.
- **Recording:** set the rate before each draw it applies to, with state tracking (only on change). The draw thread
  and worker lists record through `RecordedList`: add an op for the rate, as `regpu-turbo-hyper` did for predication.
- **Which draws (the hard part: VRS must never touch what is copied out or read as data):**
  - **Never:** passes whose results the game reads back or reuses as images: livery building (2048²/1024² write-backs;
    VRS would bake soft blocks into the paint), car pictures, the 32x512 strips, the 256x256 shade map, shadow maps
    (depth-only: no pixel shader cost anyway), cube/reflection faces (maybe later: cheap and blurred already), the HUD,
    UI and text, the final composite.
  - **Yes:** the main 3D scene (FM3's 1280-pitch scene surface, both EDRAM tiles), possibly full-screen post passes
    (bloom/blur passes are low-frequency already).
  - ReGPU knows each draw's surface (EDRAM base, pitch, format, MSAA) and pass size; a host callback in
    `src/gpu_host.cpp` (FM3 rule: the scene surface, depth-tested draws) decides, as the other FM3 rules there do.
- **Modes, simplest first:**
  1. **Per draw, tier 1:** every scene draw at 2x1 or 2x2 (an "Off / Light (2x1) / Strong (2x2)" setting). Works on all
     VRS GPUs.
  2. **Rate image, tier 2:** coarse only where it shows least. Options: by depth from the previous frame (distant
     scenery and distant cars at 2x2, near the camera 1x1: PERF-PLAN V2); by screen region (the edges, where a racing
     game's motion is fastest); by the previous frame's local contrast (AMD's FidelityFX Variable Shading idea: flat
     sky, tarmac and shadow at 2x2, detail at 1x1; check whether our FidelityFX SDK 2.1 still ships it). The per-draw
     rate combines with the image (`D3D12_SHADING_RATE_COMBINER_MAX`/`PASSTHROUGH`), so excluded draws force 1x1.
- **MSAA:** weak-GPU settings run 1x MSAA, the simple case. With 4x MSAA a 2x2 coarse pixel covers 16 samples; larger
  rates with MSAA need `AdditionalShadingRatesSupported`. Allow 2x1/2x2 only, and test with MSAA on.

### FM3 risks to check
- **Alpha-tested foliage and fences** (FM3's dithered alpha to mask, OPEN-ISSUES F): `discard` is decided once per
  coarse pixel, so cut-outs get blockier. Exclude alpha-tested draws (ReGPU knows them since `regpu-split-alpha-test`).
- **Car paint and specular highlights** shimmer more when coarse; distant-only (depth image) avoids most of it.
- **Text and markings in the world** (track signs, numbers on cars): softer at 2x2; 2x1 is the safer default.
- **Texture detail:** a coarse pixel picks its mip from coarse derivatives, so textures look one mip softer there
  (expected; that is part of the saving).
- Sun-flare occlusion queries count covered samples: rasterisation is unchanged by VRS, so they should be unaffected
  (check at the Montserrat sun spot).

### Plan
1. **Measure the share** on a weak GPU (or the 7900 XTX at 720p 1x as a stand-in): GPU time of the main scene pass vs
   the rest. If pixel shading is a small share there, stop: render scale + FSR is the answer.
2. **ReGPU patch `regpu-vrs`:** `REGPU_VRS=2x1|2x2` (tier 1, per draw), **live** switch (the rate is set at record time,
   so an A/B on a paused grid is instant), a host callback choosing draws, log line with the GPU's tier.
3. **Numbers and pictures:** fps per mode on the race grid (`tools/fm3_ab.ps1`), `pngdiff.py` against off, user check
   in motion (shimmer). Then FM3's settings: `vrs=off|light|strong` in settings.ini, launcher Graphics option (hidden or
   greyed when the tier is 0), included in the Mild/Low/Extreme speed presets if it pays.
4. **Later:** the tier-2 depth image (distant = coarse), which is also PERF-PLAN V2 for the 7900 XTX.
Effort: tier 1 per draw ~1 session (patch + FM3 rule + tests); the tier-2 image another session or two.

## Telemetry out to SimHub (Forza "Data Out" UDP) (session 21, 2026-11-10)
**Asked (user):** can we send FM3's car physics/telemetry to a UDP port SimHub understands? **Yes, feasible**: SimHub
already reads Forza's own "Data Out" UDP packets (FM7, FH4/5, FM 2023), so if fm3.exe sends packets in that format,
SimHub (dashboards, bass shakers, motion, wheel LEDs) works with its existing Forza game profile. Nothing checked
against FM3's code yet (no `out/ppc` in the cloud container); the format and the plan below are from public sources.

### The format (Turn 10's documentation, as laid out in `geeooff/forza-data-web` `Core/*.cs`)
Little-endian, one datagram per update, no header:
- **Sled, bytes 0–231** (232 bytes): `s32 IsRaceOn` (1 driving, 0 menus/paused), `u32 TimestampMS`, `f32` engine max /
  idle / current RPM, acceleration XYZ and velocity XYZ (car space: X right, Y up, Z forward; m/s², m/s), angular
  velocity XYZ, yaw/pitch/roll, then per wheel (FL, FR, RL, RR): normalized suspension travel (0 stretched, 1
  compressed), tyre slip ratio, wheel rotation speed (rad/s), `s32` on rumble strip, puddle depth, surface rumble,
  slip angle, combined slip, suspension travel (m); then `s32` CarOrdinal, CarClass (0 D … 7 X), PerformanceIndex,
  DrivetrainType (0 FWD, 1 RWD, 2 AWD), NumCylinders.
- **Car Dash, bytes 232–310** (FM7's packet = **311 bytes**): `f32` position XYZ, speed (m/s), power (W), torque (N·m),
  tyre temps ×4, boost, fuel, distance travelled, best / last / current lap, current race time; `u16` lap number,
  `u8` race position, accel, brake, clutch, handbrake, gear; `s8` steer, normalized driving line, AI brake difference.
- Variants: FH4/5 insert 12 bytes after the sled (324 bytes); FM 2023 appends tyre wear ×4 and a track ordinal (331).
  **Send FM7's 311-byte Dash**: the oldest, simplest one, which SimHub's Forza Motorsport 7 profile reads.
- SimHub setup (third-party guides): the game sends to `127.0.0.1:<port>`, SimHub's Forza game settings listen on the
  same port (avoid 20127; FM7 guides use e.g. 10001). Only one listener can own a UDP port: SimHub can forward to a
  second app. FM7/FH4 needed a Windows loopback exemption because they are UWP apps; **fm3.exe is a plain Win32 exe, so
  no loopback exemption is needed.**

### What FM3 must give us, and where it probably is
- **The player's car-physics object.** FH1-ReImagined (FM4 engine, FM3's successor) reads FH1's `ICarDynamics`
  (`forza-recomp/src/platform/car_physics.h`): engine angular velocity +324 (rad/s → RPM × 60/2π), redline +452, idle
  +1228, gear byte +2240, ABS +3020, speed +3128, the processed controls (gas, brake, steer, clutch, handbrake) +3904,
  wheels from +3936 (stride 1024 on disc: rotation speed +12, normalized slip +496, slip angle +520, contact +796,
  suspension). FM3's object is very likely the same kind of thing with other offsets (the same block the AI-control
  study above needs: one piece of RE serves both).
- **The in-game telemetry pages are the shortcut.** FM3's own telemetry screen (d-pad in a race) shows RPM, gear,
  speed, G-forces, tyre temperatures, suspension travel, slip. Its HUD code reads those values through getters: find
  them (`xref.py strings` for the page's labels, `refs` to their users) and we have the field meanings and offsets
  without guessing. FH1R did the same with FH1's HUD getters.
- Fields that are easy: RPM, max/idle RPM, gear, speed, controls (accel/brake/clutch/handbrake/steer scaled to bytes),
  position, wheel speeds; velocity and acceleration can be derived from position over time if not stored, yaw/pitch/
  roll from the car's orientation matrix. Harder: tyre temps, slip values, suspension (from the telemetry-page
  getters), lap times / lap number / race position (the race's timing object), CarOrdinal (send FM3's `Data_Car` id:
  SimHub won't know FM3's car names, it only labels the car), PerformanceIndex/class (FM3 has PI and classes: from the
  car's DB row), fuel/boost/power/torque (may need more digging; 0 is acceptable to SimHub).
- `IsRaceOn`: 1 only while driving (not paused, not in menus or replays); FH1R's "driving gate" (pause, rewind,
  loading, menu) is the model.

### Plan (our own code, after the RE)
1. **RE (one local session, the user in a race):** scan memory for RPM / speed while holding revs with the virtual pad
   (session-18 recipe; compare with the telemetry page), `peek` around the hit, `FM3_WATCHW`/`FM3_WATCHRW` to find the
   physics code and the object's vtable; then the telemetry page's getters for the rest. A float scan in our debug
   tools is needed (the debug server's `find` searches text).
2. **`src/hooks/telemetry.cpp`:** a hook after FM3's physics step (or once per main-loop frame) fills the 311-byte
   packet from the player's car and sends it with a non-blocking Winsock UDP socket (`sendto`, never waits). Rate:
   FM7 sends 60 Hz; send at most 60–120 Hz even at a 360 fps cap. Off by default.
3. **Settings:** `settings.ini telemetry_udp=127.0.0.1:<port>` (+ `FM3_TELEMETRY_UDP`), launcher Settings toggle and
   port field. Loopback by default; another host allowed for a second PC running SimHub.
4. **Test without SimHub:** a small Python receiver in `tools/` that decodes the packet and prints fields (also catches
   wrong units); then SimHub's Forza Motorsport 7 profile with its dashboard.
5. Licences: the format is Turn 10's public documentation; write our own code (FH1R is GPL-3, ideas only;
   `forza-data-web` used only as a format reference).

## Benchmark tools: the player's car driven by the game's AI, and a frozen grid (session 21, 2026-11-10)
**Asked (user):** (1) let FM3's own AI ("drivatar") drive the player's car, for a benchmark with no input that is the
same every run; (2) stop the other cars on the grid from moving, for performance and visual tests without the pause
menu. This cloud session has no `out/ppc` or game image, so nothing below is checked against FM3's code yet: these are
the approaches, the evidence from other ports and our own code, and the first local steps.

### What the other ports do
- **FH1-ReImagined (FM4 engine, TU4): the native race AI drives the player car** (`forza-recomp/src/platform/
  benchmark.cpp`, `FORZA_BENCHMARK_AI=1`, docs/benchmark.md). Two hooks: (a) when the race creates the player's
  race container, they create it through **the opponent factory** instead (`sub_82A5D748`), so the player car also
  gets a native race driver (AI state machine + behaviour object), keeping the container's category 0 (player)
  because changing it broke the car's script bindings; (b) each tick they find the player vehicle in the race's
  car list (container +0x18 → AI, +0x28 behaviour vtable check; vehicle +0x3B80 controller) and, while the vehicle's
  control mode (+0x3B88) is 1 (human override), call **`sub_8250B050(vehicle, 1)`, which releases the human override**:
  the game's normal update then runs the AI and physics for that car. They measure 15 s settling + 60 s from guest
  VdSwap intervals (average, 1% low, P99, `frames.csv`, `result.json`), on a copied profile so the real save is
  untouched. Their own caveat: native AI and collisions vary, so it is a fixed event, not a deterministic replay.
- **FH1R also has a line-following autopilot** (`src/debug/autopilot.cpp`, `FORZA_AUTOPILOT=<line file>`): host code
  steers the virtual stick at a point ahead on a recorded line (pure pursuit) and holds the line's speed with the
  triggers, from the car's position (telemetry). Game-independent, but needs the car's position and a line per track.
- **FM2: a scripted benchmark** (`benchmark.cmd`): a pad-script menu tour (`FM2_TOUR=...,RACE:34,QUIT`) into a race,
  holds the throttle for 25 s, writes average fps, lows, CPU/GPU to `out\benchmark.txt`, with its own Benchmark profile.
  Also `FM2_RECORD_INPUT` / `FM2_REPLAY_INPUT` (pad input recorded and played back) and `quickrace.py` (FM2's
  `launch=true` dev command line straight into a race, with `numaicars`, `aiskill`; FM3's `launch` stalls in retail).

### (1) The player's car driven by FM3's AI: options, best first
1. **Find FM3's "hand the player car to the AI" call (FH1R's method).** Forza games let the AI drive the player's car
   after the finish line (the cool-down while results show): if FM3 does too (the user can check: finish a race and
   let go of the pad), that code path is the takeover, already built into the game. Find it locally: a write
   watch (`FM3_WATCHW`) on the player car's control-mode field, or by finding the finish handler, then call it at the
   start of the race. Does the player car have an AI driver object? In FM3 the opponents get theirs in
   `sub_822A1150` (our `ai_drivers.cpp`: driver row from `AIPlayers`); if the player has none, create one the same
   way (FH1R needed the opponent factory for that). **Effort:** 1–2 sessions of reverse engineering. **Result:** the real
   race AI on the player car, with every AI car racing too: the full race load.
2. **Developer command line options.** Turn 10's 270 options (`xref.py options`) may include one for an AI player car
   or an autopilot (FM2's parser had `aiskill`, `numaicars`). First local step: `python -I tools/analysis/xref.py
   options ai`, `... options auto`, `... options drive`, `... strings Drivatar AutoDrive Autopilot AIControl Hire`,
   then test candidates with `FM3_CMDLINE` (many are cut from retail, as `launch` and the overlays were).
3. **Host autopilot (FH1R's line follower).** Needs the player car's position and heading (a pointer chain, found
   with `find`/`peek` and watchpoints) and a line per track: record one lap of the user's driving (position + speed
   every frame) on the benchmark track, then follow it. FM3's own driving line (the assist) could be the line
   source if its data is readable. Independent of the AI's internals; ~1–2 sessions; less "real" (no racecraft).
4. **Recorded pad input** (FM2's record/replay, through our existing `FM3_TOUR` pad-script path in
   `imports_xam.cpp`). Simple, but not repeatable over a lap: the frame time varies, AI cars react, the car drifts
   off the recording within seconds. Fine for "hold the throttle down the first straight", which is what FM2's
   benchmark does.
5. **The post-race replay.** A replay plays the race back exactly, with every car, so it is the most repeatable
   moving scene the game has. Check whether FM3 can save a replay and load it later (the replay stream goes to
   `cache:\replay_stream`, FM3-QUIRKS Q8); if only the last race's replay is kept, a benchmark could drive one
   race and then measure its replay.
**Consistency:** the AI varies run to run (FH1R saw it). For A/B numbers, interleave runs and use the median, or
measure the replay (5) instead. A fixed seed for the game's `rand()` (used to pick AI drivers, `sub_8229F848`) may
make the AI more repeatable: worth a try once (1) works.
**Benchmark shell (any option):** start with our `quick_race` route (`FM3_TOUR`) or a fixed career event, a copied
profile (as FH1R: never the user's save), settle 15 s, measure 60 s from guest swap times, write a result file
(average fps, 1% low, P99), launcher button later.

### (2) Freeze the grid without pausing: options, best first
1. **Stop game time in our frame-time hook (all cars, and the world, stand still; rendering continues).**
   `src/hooks/frame_time.cpp` already sets the main loop's frame time (`f31` after `sub_821F6AF8`, at frame rates other
   than 60). A live switch (e.g. `FM3_FREEZE_TIME=1`, `Fm3 "env FM3_FREEZE_TIME 1"`) would hand the game dt = 0 (or a
   tiny value): physics, AI, the countdown, animations and particles stop, but the render thread keeps drawing
   full frames: no pause menu, no blur, the HUD as in a race, constant draws. Evidence it is safe: the comment in
   that file says the game's own millisecond dt is sometimes 0 above 60 fps, so the game already copes with dt 0
   (check that a frozen car's sounds and the camera stay sane; use 1e-6 s if 0 misbehaves). **Effort: small (an
   hour).** Also gives a free slow-motion switch (dt scale) for visual debugging. It freezes the player too, so it
   suits fps and picture A/Bs (same frame every time) more than a driving benchmark.
2. **Hold the race at the countdown.** Before "GO", every car sits on the grid with engines running, crowd and
   flags animated. Find the countdown (its timer, or the race-state change to "racing": a watchpoint on the race
   state while the countdown runs, strings like `Countdown`/`RaceStart` with `xref.py`) and keep it from finishing.
   A lifelike scene (moving crowd, engine sound), but not frame-identical. ~1 session.
3. **Only the AI cars stop, the player drives on.** Zero the AI drivers' throttle and hold their brakes (their control
   outputs, found from the AI driver object of option (1)), or give the AI cars zero speed each frame. Needs the
   same RE as (1). Useful for "drive past parked cars" visual tests.
4. Dev options (`xref.py options` for `freeze`, `noai`, `pause`, `numai`): check first, cheapest if one survives in retail.
**Recommended order:** (2.1) first (small, our own code, immediately useful for every perf/visual A/B); then the
dev-option search (1.2/2.4, one local run); then (1.1) for the real AI benchmark, which also gives (2.3).

### Controlling the AI cars' throttle, brake or clutch (session 21, user asked)
**Not checked in FM3 yet** (no `out/ppc`, game image or ReGPU source in the cloud container; our own `src/` has no FM3
car or physics address yet: the wheel code only feeds the pad). **Likely possible**, from FH1-ReImagined (FM4 engine,
FM3's successor):
- **Every car's processed controls are five floats in its car-dynamics object**: gas, brake, steer (−1..1), clutch,
  handbrake at **+3904** (`forza-recomp/src/platform/car_physics.h`, `ICarDynamics`, vtables `82003EEC`/`8223759C` on
  FH1's disc build; engine speed +324, gear byte +2240, speed +3128, wheels from +3936). FH1R's telemetry reads the
  player's; "remote-car exclusion" in their tests means the other cars have the same object.
- **Who writes them:** each vehicle has a controller (vehicle +0x3B80) and a control mode (+0x3B88: 1 = human
  override, 0 = AI). The human path fills the floats from the pad, the AI path from its driver; the physics substep
  (`sub_82D4DE30`, run by its substep loop) reads them. So **one set of fields serves human and AI cars alike**, which is
  the lever: overwrite an AI car's gas/brake/clutch after its AI wrote them and before physics reads them.
FM3's car physics is the direct ancestor of FM4's, so the same shape (a float controls block per car) is very likely;
the offsets and addresses will differ and must be found again.
**How to find it in FM3 (one local session; the game running, the user on a race grid or in free roam):**
1. **The player's controls block:** hold the throttle at known values with the virtual pad (`Fm3 "trigger R 0.25"`,
   then `0.45`, `0.55`; the session-18 engine-sound recipe) and scan guest memory for the big-endian float each time,
   keeping the addresses that follow (processed throttle may be curved: also scan for "changed in the same direction").
   Clutch the same way (`Fm3 "hold LB"` is the clutch in FM3's layout: 0 → 1). Our debug server's `find` searches text;
   a float/byte scan is a small addition (e.g. an `FM3_SCAN_F32=<value>` live switch in our code that logs matching
   addresses in the guest heaps, with a "keep only these" second pass).
2. **Neighbours:** `Fm3 "peek <block> 64"` should show gas, brake, steer, clutch, handbrake side by side (check with the
   pad: steer the stick, pull LT, press the handbrake).
3. **Writer and reader:** `FM3_WATCHW=<gas address>` + `FM3_WATCHRW=1` gives the guest call stacks of the pad path that
   writes it and the physics that reads it. An AI car's block (same offset in its own object: find the objects from
   the reader, which runs once per car) shows the AI's writer.
4. **The hook** (a `PPC_FUNC` override like `src/hooks/ai_drivers.cpp`): wrap the AI writer (or the physics step) and,
   for every car that is not the player, set gas 0 / brake 1 (cars hold still on the grid), or clutch 1 (engines rev,
   cars stay: a lively frozen grid), or scale gas (slower AI). Live switch, e.g. `FM3_AI_CONTROLS=hold|clutch|scale:0.5`.
   Tell the player's car apart by its control mode (FH1R: +0x3B88) or by the pointer found in step 1.
**Caveats:** the AI may fight a held brake (its driver logic can count a stuck car and reset or respawn it after some
seconds: watch for that); the countdown may hold the cars anyway until "GO"; FM3's AI may ignore the clutch with an
automatic gearbox (the physics probably still applies the float: check). Whatever we set, write it after the AI runs
each substep, or the AI simply overwrites it.

## VR, after FH1R's design (session 22, 2026-11-10)
Read only: FH1R `docs/vr.md` (#333, versions 1–8, ~2,300 lines; GPL-3, so design only, our own code). FH1 runs on the
FM4 engine, FM3's successor, so its camera structure is the likeliest match for FM3's. Nothing checked in FM3 yet.

### What FH1R built, in order (each step playable on its own)
1. **OpenXR session + virtual screen** (`vr_mode=screen`): the game's newest picture on a quad layer 2.2 m wide,
   2.5 m ahead, redrawn at the headset's rate whatever the game's frame rate; the desktop window stays as a mirror.
   Menus always use this screen.
2. **Head-tracked mono cockpit** (`cockpit`). Each player view has a *camera director* holding the finished view
   matrix (director + 0xF0). **Exactly two functions read it**: the one handing it to the renderer's camera and the
   one building the game-side frustum. Putting the head pose into that matrix for those two calls turns the view
   **with shadows, mirrors and culling following**, and leaves the camera's own state alone. The in-car camera
   (`CCamDriver`) gives the eye point; FOV fitted to the headset's (+5° margin); the HUD drawn into its own target
   (the frame's scene/UI split found from the front buffer's formats) and shown on a panel in front of the seat;
   camera shake/G-force lean/speed FOV off by default; recentre key; seat height; the eye's movement limited to a
   box round the seat.
3. **Depth stereo** (v3, then off by default): one picture shifted per eye by its depth, holes filled: smeared edges,
   glass and particles wrong.
4. **True stereo** (v5, default): the GPU emulation keeps the frame's commands from the scene's start to the first HUD
   draw, restores the register state and **runs that segment again for the second eye**; the game's CPU side, its
   render thread and the shadow cascades run once. The eye offset is one constant in the translated vertex shaders:
   **clip.x −= P00 × d** (d = half the eye distance; P00 read from the frame's constants; the sign from the main view
   being mirrored). Depth pre-pass, shadow mask, occlusion and the mirror stay the middle's (offsetting the shadow
   mask's lookups put shadows 30 px off). Uploads of guest memory made during the first pass are repeated in order in
   the second (per-object data rings are refilled within the frame); fences, interrupts and queries are not.
   Each eye drawn only across the columns it sees. **Cost** (RX 9060 XT, render scale 2): the second eye +2.2 ms GPU
   with the scene's MSAA off, +3.4 ms at 2x MSAA (two EDRAM tiles); +2–3 ms command processor. 72 fps held with MSAA off.
5. **Headset pacing** (v6): don't hold the GPU queue while `xrEndFrame` waits (56 → 71 fps, latency 134–153 →
   71–90 ms); ask for a refresh rate that's a whole multiple of the game's (72 fps → 72 Hz); let a headset frame wait
   up to 4 ms for a due game frame (frames shown 56–62 → 68–71 a second).
6. **The cabin** (v7–8): the game draws your own car's interior in its own pass from the in-car camera's point, and
   snaps the eye to it within 10 cm, so the whole cabin and its lighting moved with the head (nausea). Fixed by feeding
   that pass the real eye offset (`vr_cockpit_parallax`).

### How it maps to FM3 + ReGPU
| Piece | FM3/ReGPU work | Effort |
|---|---|---|
| OpenXR (D3D12) | `XR_KHR_D3D12_enable` on ReGPU's device and queue (loader is Apache-2.0); OpenXR swapchains next to `presenter.cpp`'s; a quad layer for the screen. Keep the desktop window as the mirror | Medium |
| Virtual screen | Copy the presented picture into the quad's swapchain image each headset frame | Small, after OpenXR |
| Head pose into the camera | Find FM3's equivalent of the director's view matrix and its readers: start from the in-car camera's settings (FM3's camera files/`CameraSettings`-like strings via `xref.py strings`), a float scan of the view matrix while turning the in-race camera, then `xref.py refs` for its readers. Hook those as FH1R does (pose in, restore after) | Medium–large (RE) |
| HUD on a panel | ReGPU already tells 2D/HUD draws apart (`vwide`, the HUD squeeze); render them into their own target instead of the scene's | Medium |
| FOV, shake off, recentre, seat | Hooks on the camera settings once found; FM3's camera physics options may exist in its options object (`xref.py options`) | Small–medium |
| True stereo | ReGPU records draws on its draw thread (`recorded_list.h`); replay the main view's pass range (`WidePass()` already identifies the 1280-pitch main view) for the second eye with a per-eye root constant applied to the vertex shader output (clip.x −= P00·d), as ReGPU already does for jitter and Hor+. Guest memory repeat: ReGPU translates from guest memory at draw time, so the second replay must use the first's uploads (the vertex arena and upload ring help). FM3's scene is two EDRAM tiles: each eye pays both | Large |
| Pacing | Our `frame_time.cpp` cap at the headset's rate (72/90), the FH1R lessons above | Small–medium |
| The cabin pass | Look for the same 10 cm snap in FM3's in-car view once the pose hook exists | Unknown |
**Cost on the user's PC:** today ~4.8 ms GPU a frame at 1440p 4x on a race grid. A Quest 3 wants ~2064x2208 per eye
(about 2.5x the pixels of 1440p for both eyes). Mono head tracking at 72–90 Hz is clearly in reach on a 7900 XTX with
MSAA 2x or off; true stereo roughly doubles the main scene's GPU time (FH1R: +20–30%, its scene a smaller share),
probably still fine at 72 Hz.
**Recommended order:** (1) OpenXR + virtual screen (useful alone, proves the D3D12 plumbing); (2) find FM3's view
matrix and its readers (the same RE helps telemetry, the AI benchmark and ultrawide: RESEARCH "Telemetry" and
"Ultrawide"); (3) mono head-tracked cockpit + HUD panel + comfort; (4) true stereo in ReGPU; (5) the cabin pass. Needs
a headset to test from step 1; nothing can be checked without one.

### Addendum: the ESRB and legal screens (user, session 22)
The two screens left are the **legal text and the ESRB** screen, the first two boot entries. `SetSequenceHook`
already sets their durations (6 s, 4 s) to 0.05 s with the rest, and the title screen comes ~8 s after start, so they
are on screen for longer than their entries say. Two explanations:
1. **They cover the startup load**: the sequencer can't move past an entry until the game's startup data is loaded,
   so the legal/ESRB textures stay up for the load's ~8 s whatever their duration (a console title shows its legal
   screens over loading on purpose). Then skipping them doesn't save time: the choice is legal text vs a black
   screen (or our own "Loading" panel) for those seconds, and the real fix is a faster startup load.
2. **Their entries have other timing fields** (fade-in/out or a minimum time) that we don't shorten.
**Next (local, needs a build):** log every boot entry's 240 bytes as doubles/words in `SetSequenceHook` and the log
time of the hook vs the first title frame; check `imports_io` file reads during those seconds (if the game is
reading the whole time, it's case 1). Then: case 2 → zero the extra fields; case 1 → replace the two textures with
black (or skip the entries so a black screen shows) and look at what the startup load reads.

## Upscalers and frame generation: FSR 1/3/4, DLSS, DLAA, XeSS, frame generation (session 22, 2026-11-10)
Read only (our pin `57143cb`, upstream branches, vendor docs). Nothing built or run on FM3.

### What our ReGPU already does (the hard part is done)
- **Temporal input for any upscaler:** with a temporal upscaler on, the main view's scene draws also write **motion
  vectors** (each draw's vertex shader run a second time with last frame's constants `vcPrev`, `renderer.cpp`
  ~3859–3927, ~9412) into an `R16G16_FLOAT` target, with a **Halton jitter** (`REGPU_NO_JITTER` off), the scene's depth
  and colour at render size; the upscale runs on the scene image only, and **post-processing and the HUD are drawn
  after it at full size** (~6395, ~6737). Liveries, car pictures and reflection passes are not upscaled. A generic
  `DlssSetup`/`DlssFrame` pair feeds every temporal upscaler (`TemporalEvaluate`).
- **Built in our pin:** FSR 1 (spatial, any GPU), **FSR 3.1** upscaling (FidelityFX API, `REGPU_FSR3`, on in our build
  because `thirdparty/fidelityfx/signedbin` has the DLLs), **DLSS** Super Resolution and **DLAA** (DLSS at native
  scale; `dlss.cpp`, NGX) behind `REGPU_DLSS`, which **our CMakeLists doesn't turn on** (needs NVIDIA's DLSS SDK:
  headers, `nvsdk_ngx_s.lib`, and `nvngx_dlss.dll` shipped beside `fm3.exe`; FM2 ships that DLL, so the licence
  allows redistribution).
- **Temporal upscalers turn MSAA off** (`src/settings.cpp`; the launcher greys it out). FSR is "not yet tested on FM3"
  in the launcher.

### FSR 4 (and the "lite" INT8 model)
- FSR 4 is AMD's ML upscaler, reached through the same FidelityFX API as FSR 3.1: the upscaler DLL picks the newest
  version the GPU runs. Upstream ReGPU's `engine-optimisation` branch (`5587e46`) adds it: `Fsr4Evaluate` asks the
  API for its version list and picks an "FSR 4" one (`REGPU_FSR_VERSION` to override), falling back to 3.1.
- **AMD's FSR SDK 2.4 (October 2026) ships FSR Upscaling 4.1.2 with an INT8 model for RX 7000 (RDNA 3, the user's
  7900 XTX) and RX 6000**, plus Vulkan. Our `thirdparty/fidelityfx` is SDK 2.1.0 (DLLs 2025-12-09: FSR 4 on RDNA 4
  only). The INT8 model reportedly costs ~10–20% more than FSR 3.1 (community builds; AMD's own not measured here).
- **Steps:** (1) update `thirdparty/fidelityfx` to SDK 2.4 (headers + `signedbin` DLLs; check the API version, we link
  `amd_fidelityfx_loader_dx12.lib`); (2) port `Fsr4Evaluate` + the version pick from `engine-optimisation` as a patch
  (or the L27 rebase); (3) `src/gpu_host.cpp` stops mapping `fsr4` to FSR 3, the launcher offers "FSR 4 (RX 6000 and
  newer)"; (4) test on the user's PC: picture (ghosting on cars at speed, fences, the HUD), fps vs FSR 3. Small to
  medium. The log line names the version the SDK chose.

### DLSS and DLAA
Code exists. **Steps:** NVIDIA DLSS SDK (GitHub `NVIDIA/DLSS`) into `thirdparty/dlss`, `REGPU_DLSS=ON` +
`REGPU_DLSS_DIR` in our CMakeLists, copy `nvngx_dlss.dll` post-build (as FM2/FM4 do), a launcher entry shown only for
an NVIDIA GPU (DXGI vendor `10DE`; RESEARCH "Choosing the GPU" already plans the vendor check), DLAA as quality
"native". Our project id in `dlss.cpp` is made up (fine for NGX's custom engine path). **Can't be tested on the user's
PC** (AMD): needs an RTX tester. Small.

### XeSS (Intel)
Not in ReGPU. XeSS Super Resolution runs on any GPU with Shader Model 6.4 (DP4a path; XMX on Arc): same inputs as
DLSS (colour, depth, motion vectors, jitter, render/output size). A new `xess.cpp` beside `dlss.cpp` behind the same
`DlssSetup`/`DlssFrame` and a new `Upscaler::Xess` value. Intel's XeSS SDK (GitHub `intel/xess`) ships `libxess.dll`;
the licence allows redistributing the binaries but not modifying them. Medium (one integration, the plumbing exists).
Value for us: a second ML-ish upscaler for NVIDIA GTX/AMD users without FSR 4; the user's PC would get FSR 4 instead.

### Frame generation
Frame generation renders fewer real frames and builds the in-between ones on the GPU: a real gain only when the GPU
is the limit and the frame rate is below the display's refresh rate, at the cost of latency. **At the user's
200–300 fps it adds latency for nothing** (FG targets 40–80 → 80–160 fps). Options:
| Option | Runs on | What we'd add | Effort |
|---|---|---|---|
| **AMD Fluid Motion Frames 2 / NVIDIA Smooth Motion** (driver level) | AFMF: Radeon RX 6000+ (DX11/12, fullscreen or borderless); Smooth Motion: RTX 40/50 | Nothing: a driver toggle. Try first; the HUD can wobble (no HUD-less input) | None |
| **FSR 3.1 / FSR 4 frame generation** (FidelityFX "frame generation swapchain") | Any DX12 GPU (FSR FG 4.0 ML model on newer AMD) | Replace ReGPU's swap chain (`presenter.cpp`, flip-discard, tearing) with the FidelityFX FG swap chain; per frame: depth, motion vectors, a **HUD-less** image (or the UI on its own surface), camera near/far/FOV, frame time; pacing with our vblank/cap scheme; latency (Anti-Lag 2 SDK) | Large |
| **DLSS Frame Generation** (Streamline, DLSS-G; Multi Frame Gen on RTX 50) | RTX 40/50 only | Streamline SDK + Reflex (required); same inputs as above | Large |
| **XeSS Frame Generation** (XeSS SDK 2.1+) | Any SM 6.4 GPU (compute path off Arc) | XeSS-FG + XeLL; same inputs | Large |
**The FM3-specific difficulties:**
- **A HUD-less image.** ReGPU knows where the scene ends (the upscale point), but FM3's post-processing (bloom, motion
  blur, the tonemap) is drawn after it and the HUD after that, into the same target. We'd snapshot the frame at the
  first HUD draw (ReGPU already tells HUD/2D draws apart for its widescreen squeeze, `vwide`), or composite the HUD
  separately. Wrong guesses mean a smeared speedometer or a ghosting rear-view mirror.
- **Motion vectors cover only the main view.** The rear-view mirror, the game's own motion blur and screen-space
  effects have none; FG interpolates them by optical flow alone (FSR FG) or from the vectors we give (wrong for the
  mirror). The menus have no motion vectors at all: FG should be off outside races.
- **Pacing.** Our frame-rate scheme (`frame_time.cpp`: vblank at twice the cap, `mainthread30fps`) would have to
  target half the output rate, with FG presenting the other half. The FG swap chain does its own pacing; the two must
  not fight.
- **Camera values:** FSR FG wants near/far planes and FOV (for depth-based interpolation); they'd come from the
  projection constants ReGPU already reads for the widescreen fix.

### Ranked
1. **FSR 4 via SDK 2.4** (the user's GPU gets the INT8 model; code exists upstream): the next upscaler step.
2. **Test FSR 3 on FM3 at all** (never tested): ghosting on cars, the sun flare (occlusion queries at render size),
   liveries untouched, HUD sharp. Prerequisite for 1.
3. **DLSS/DLAA build switch** (code exists; needs an NVIDIA tester).
4. **XeSS SR** (one new file; for non-RDNA users).
5. **Frame generation:** recommend the driver-level options for players who want it; build FSR FG only if low-end
   GPUs at 30–60 fps become a target (the HUD-less image is the risky part).
Sources: GamingOnLinux "AMD FSR SDK 2.4 is out with FSR Upscaling 4.1.2 for older hardware" (2026-10), AMD GPUOpen
FSR SDK page and FSR 3.1 / frame interpolation swap chain manuals, Tom's Hardware / OverClock3D on XeSS SDK 2.1 (FG on
SM 6.4 GPUs).

## FPS counter and frame-time graph (session 22, 2026-11-10)
**What exists:** ReGPU already draws two panels onto the back buffer, built with GDI on the CPU and uploaded as a
small texture: the shader-compile panel (`PrepareOverlayOn`, 520x140, `renderer.cpp` ~7398–7590) and our timer
(patch `regpu-timer-overlay`: 136x34, `PrepareTimerOn`, redrawn only when its text changes, also during
`HoldPresent`). Frame times exist twice: the debug server's `frametimes` command (`debug.cpp`: swap intervals,
average/percentiles/worst) and `Fm3 "status"` fps. FH1R's version (`54d5177`, `docs/graphics-menu.md`): Off / FPS /
FPS + graph, from guest swap intervals, a rolling second for FPS, the last 240 intervals in the graph, the range
growing to fit hitches, stale samples dropped when frames stop, white text top-right.

**Design for FM3 (a new ReGPU patch beside the timer, `regpu-perf-overlay`; small, ~200 lines):**
1. **Samples:** the interval between successive presents (`PresenterPresent`, what the player sees), in a 240-entry
   ring (lock-free: one writer). FPS = samples in the last second; also the average frame time and the 1% low.
2. **Panel:** ~300x110 at 1080p, scaled with the output height (4K would make a fixed 300 px panel tiny). Line 1
   `213 fps  4.7 ms  1% low 171`; below it the graph as a GDI polyline of the 240 intervals, with reference lines
   at the cap's period and at 16.7/33.3 ms; the scale is max(2x the median, the worst sample) so a hitch shows as a
   spike without flattening the rest. Top-right (the timer is top-left).
3. **Cost:** redraw and upload **at most 20 times a second**, not every frame (GDI + a 130 KB upload; at 360 fps
   per-frame redraws would cost real time). The copy onto the back buffer is per frame, as for the timer.
4. **Switches:** `REGPU_FPS` = 0 off / 1 FPS / 2 FPS + graph, a LiveSwitch (`Fm3 "switch REGPU_FPS 2"`);
   `settings.ini perf_overlay=off|fps|graph` → `src/gpu_host.cpp` sets it; launcher Graphics dropdown (as FH1R);
   later a hotkey (F12 is the capture key; e.g. Ctrl+F).
5. **Optional second line** with `REGPU_PERF` on: GPU ms a frame from the existing timestamps (`g_timestamps`),
   which tells GPU-bound from CPU-bound at a glance. Off by default (the perf log costs ~14%).
**Caveats:** the panel is opaque (the existing path is `CopyTextureRegion`); a see-through graph needs a small
alpha-blended draw instead (a later step). Screenshots and `Save-Fm3Shot` would include it (the timer has the same
property, which we use). Measures the host's presents, so it also counts frames the game repeated, which is what the
player sees. Zero-effort alternatives that work today: RTSS/Afterburner, AMD's Adrenalin overlay, PresentMon.

## Skipping the two splash screens before "Press A to start" (session 22, 2026-11-10)
**What we skip today** (`src/hooks/boot_options.cpp`, `skip_intro`): the boot sequence `sub_8225A870` hands the
sequencer 6 timed entries (disclaimer 6 s, ESRB 4 s when `sub_8232E0D0()` says so, Turn 10 10 s, MSGS 10 s, Dolby
5 s, the Forza intro 70 s); our hook sets every one of them to 0.05 s (FM2's method; FM2 has the same table:
3/10/10/5/79 s). The title screen comes ~8 s after start instead of ~100 s.
**So what are the two screens left?** Not known from here. The candidates, in order of likelihood:
1. **The two legal screens still flash** (disclaimer, ESRB): an entry shortened to 0.05 s still fades in and out,
   and a texture entry must load first. If so: drop the entries instead of shortening them (move the entry count
   down / make the setter see only the title entry), or set their fades to 0 if the 240-byte entry has fade fields
   (dump one entry: `Fm3 "peek <r4> 1440"` from the hook's log line).
2. **Screens outside the boot sequence:** the game's startup loading screen (shown while data loads; it can only be
   made shorter by loading faster) or a storage/profile/autosave notice (a UI flow screen: skippable with a
   pad-script press or a flow hook, as `quick_race` does with presses).
3. **The attract video** (session 19's open request) is after the title screen, not before it.
**First step (needs the user, 2 minutes):** start with `play.cmd`, screenshot each of the two screens (the timer is in
the corner) and send them; the log's `intro: skipped` line and the screenshots' times say which are inside the
sequence. Then the fix is small either way (entry removal in `SetSequenceHook`, or a UI-flow hook found with
`xref.py strings` on the screen's text).

## Triple screen over a virtual LAN: three instances like three consoles (session 22, 2026-11-10)
**How FM3 did it:** three Xbox 360s, three copies of the game, three TVs, connected over a LAN through a switch; one
console hosts (centre view), the others are clients drawing the side views (4Gamer write-up; forum posts). It is
its own multi-screen mode over the network, not the "System Link" race mode (sources disagree whether FM3 kept the
latter). FM2 had the same (centre/right views).
**Our kernel today:** networking is stubbed so the game sees no network: `NetDll_socket` fails,
`XNetGetEthernetLinkStatus` = 0 (no link), `XNetGetTitleXnAddr` = none, connect status "lost"
(`src/kernel/imports_xam.cpp` ~1226–1240). With no link the game hides LAN features, so the multi-screen option is
probably unreachable now.
**Precedent: FH1R's virtual System Link** (`forza-recomp/src/kernel/net.cpp`, FM4 engine, GPL-3: design only, our own
code). `FORZA_NET=1`: the link is reported up; the game's UDP sockets (its VDP port 1000 and broadcast port 1001) are
emulated: each instance owns one host UDP port (first free in 21300–21307) and every datagram carries a small header
with the guest source/destination ports, so three instances on **one PC** don't clash; a broadcast goes to every
port of the range on 127.0.0.1 (and to 255.255.255.255 with `FORZA_NET_LAN=1`, for other PCs);
`XNetGetTitleXnAddr` describes the instance by host IP + port; `XNetXnAddrToInAddr` maps a peer to a virtual secure
address 0.77.0.N (the game only connects to addresses starting with 0) that `sendto`/`recvfrom` translate back;
`XNetRandom` must return real random bytes (instances otherwise pick the same session nonces); key registration,
connect and QoS listen succeed; VDP is sent unencrypted. FH1R built online races and lobbies on top of it, so FM4-era
netcode runs recompiled.
**Plan for FM3:**
1. **Find FM3's multi-screen option** (local: `xref.py strings` for "monitor", "screen", "left", "right", "center";
   the options/flow strings) and which network calls it makes: a first boot with the link reported up and a call
   trace of every `NetDll_*`/`XNet*`/`XSession*` import with arguments (FH1R's `FORZA_NETTRACE` idea). Our import
   list (genstubs) shows which ones FM3 links.
2. **A virtual LAN in our kernel** (`src/kernel/net.cpp`, MIT, our own): the FH1R design above, cut to what FM3 calls
   (UDP sockets, bind, sendto/recvfrom, select/ioctl non-blocking, setsockopt broadcast, XNet address/key calls).
   Off by default (`FM3_NET=1`), so nothing changes for single-player.
3. **Three instances on one PC:** each needs its **own user folder** (saves are written on exit; three processes
   on one `out\user` would overwrite each other) and its **own window on its own monitor** (a launcher "instance"
   setting: monitor index, borderless fullscreen there; `settings.ini` per instance), the same game folder (read
   only). Launcher: a "Triple screen" button that starts three `fm3.exe` with `--user out\user1..3 --monitor 1..3`.
4. **Cost:** three full games: ~3x CPU (each has its own main loop, render thread, ReGPU CP and draw thread: ~4-5
   busy threads each → a 12+ core CPU), ~3x RAM (~7 GB private bytes each today: ~21 GB), and the GPU draws three
   scenes (each side at full resolution: roughly 3x today's GPU time; at 1440p 4x that's ~70 fps from ~210 if it
   scales linearly; 1080p sides or MSAA 2x on the sides help). Three PCs over a real LAN also work with step 2's
   broadcast option.
5. **Sync risk:** on consoles each instance ran its own simulation of the host's race at 60 Hz; our instances run at
   our unlocked rates. Cap all three at the same rate (60 first) until the side views are seen to stay in step.
**Effort:** large (networking layer + launcher), but the networking also unlocks System Link races between PCs if FM3
has them, and maybe online later (FH1R's server route).

## Single-instance triple screen (session 22, 2026-11-10)
One process, one game, three screens. Three ways, by fidelity:
1. **One very wide flat view (works mostly today):** the launcher's 32:9 aspect taken to 48:9 (5760x1080 or
   7680x1440 across three monitors as one Eyefinity/Surround display), ReGPU's Hor+ widening (`vwide`,
   `REGPU_WIDE_FOV`), plus RESEARCH "Ultrawide" step 2–3 (the game's camera aspect setter hooked so its culling
   covers the sides, FM2's `camera_aspect.cpp` method). **Limit:** a flat projection over ~150° of side-angled
   monitors stretches the sides badly and wastes pixels there; fine for flat-ish monitor setups. Cost: one scene at
   the full width (≈ the pixel count of three screens).
2. **Wide render + per-screen warp (cheap "true" triple):** render the flat wide view with a total FOV matching the
   three monitors, then re-project each side third onto its angled monitor's plane. From one eye point, re-projecting
   a planar image onto a rotated plane is an exact **homography** (no depth needed), so it's one full-screen pass per
   side screen at present time. Geometry is then correct for the angled sides; the cost is resolution: flat
   projection gives the far edges more pixels than they need and the centre fewer, and it can't reach 180°
   (practical up to ~120–130° total). Effort: medium (a presenter pass, monitor angle/bezel settings), on top of 1.
3. **Three projections, one simulation (true triple):** the main view's passes drawn three times per frame with the
   view rotated ±θ. In clip space this is cheap to express: a draw's clip position is P·V·W·x; the rotated view is
   P·R·V·W·x = (P·R·P⁻¹)·(P·V·W·x), so **every perspective draw can be turned with one 4x4 matrix applied to its
   output position in the vertex shader** (ReGPU already rewrites the output position for Hor+ and jitter), given P
   (from the projection constants). Precedent: FH1R's VR true stereo (ReIGlue 0396) runs the scene's commands once
   per eye. ReGPU would replay the main view's passes (its `WidePass()` already identifies the 1280-pitch main-view
   and post passes) into two more targets, the HUD only on the centre. Culling must cover all three views (the
   aspect-setter hook from 1 with the total FOV). View-dependent passes (motion blur, sun flare queries, screen-space
   effects) run per view; shadows and reflections once. Cost: ~3x the main scene's GPU time, ~3x its draw-thread
   work. Effort: large (ReGPU replay of a pass range with a per-replay transform), but no networking and one game.
**Recommendation:** 1 now (test 48:9 once the aspect hook exists), 2 if angled monitors look wrong, 3 only if 2's
resolution loss is unacceptable. The three-instance LAN route reproduces the console exactly but costs three games.

## Engine sound: smoothing the cuts (session 22, 2026-11-10)
**State (OPEN-ISSUES G):** at steady revs the user hears a slow tone sweep ("AAAAEEEEOOOO"), like two near-identical
layers beating; FM3's engine streams **restart every packet or few** (36 of 41 restarts after a single packet),
unlike FM2's long loops. Our decoder already: replaces the codec at a real restart (`Reset`, FFmpeg's XMA decoder
has no flush; `FM3_XMA_FLUSH_ONLY=1` = old), the seek guard, drop-ahead, an optional crossfade of every restart
(launcher "Engine sound crossfade": tried, worse).
**What FM2 did (`src/audio/xma.cpp` 81–111, 405–470; `seamless_loops.h`; `tools/mkloops.py`), and it is already
universal, not per car:** the RX-7/Supra/Evo rev hitches were the reports, but the fix covers every engine sound:
1. **Decode an engine sound as the hardware does:** at each sound start a fresh codec, and the stream's
   `trim_start` honoured: the hardware drops the packet's pre-roll; FFmpeg drops all but 128 samples, so FM2 skips
   `min(128, trim_start)` more (`PacketTrims`, `skipStart`). End trims are read from later packets.
2. **A seamless-loop table** made offline from the sound banks: each bank decoded bit-exactly
   (`tools/xmadecode.cpp`), FMOD's loop x[S:L] with S = trim_start − 128 simulated, blends of 60–800 ms tried at the
   best-matching points (FFT cross-correlation, level included), the join scored (spectral change, 20 ms loudness
   step) and kept only if clearly better than the sound's own: 12,541 of FM2's 18,292 engine sounds got one, keyed
   by a hash of the stream's first packet, applied while decoding (`PatchLoop`), with a level-keeping gain for the
   blend (`BlendGain`: correlated signals don't dip).
3. Unlisted engine sounds: the last 384 samples crossfade into the 384 FMOD skips after a restart.
**For FM3 (ranked):**
1. **Trim handling (lead, likely relevant to the sweep):** `grep trim src/audio/xma.cpp` finds nothing: we don't
   apply `trim_start`/`trim_end` at all. If FFmpeg leaves up to 128 samples of pre-roll per stream start and FM3's
   engine restarts 30+ times a second, every restart inserts ~3 ms of audio the console never plays: a periodic
   phase jump, which at a steady rate sounds like a moving comb filter: a vowel-like sweep. Port FM2's
   `PacketTrims` + `skipStart` (our own code from the description; FM2 is MIT) behind `FM3_NO_XMA_TRIM`, live A/B at
   steady revs (the session 18 setup: RSX-S, `hold LB` + `trigger R 0.45`). Small. **Do first.**
2. **Compare with hl360** at the same car and revs (open since session 18): if hl360 sweeps too, it's the game's
   granular engine and nothing to fix; if not, 1 is the prime suspect.
3. **A seamless-loop table for FM3's banks**, only if FM3's engine sounds are looped streams with audible joins
   (FM3's restart-every-packet pattern suggests the engine plays short segments instead; check `FM3_TRACE_XMA_RESTARTS`
   for restarts on one of a stream's first packets). Needs a bit-exact XMA decoder tool and numpy (ask the user), and
   FM3's engine banks' path/format (FSB version) checked. Medium.
4. **Turbo/blow-off loudness** (FM2 `car_sound.cpp`, `CarSoundStreamGain`: samples louder as decoded, with Exhaust and
   Turbo sliders added to the game's Audio options through its Lua): a mix feature, not a fix; later.

## FH1-ReImagined's latest performance work, and Sonic Unleashed Recompiled (session 22, 2026-11-10)
Read only, cloud session, no code. FH1R = `FH1-ReImagined/ForzaHorizon1-ReImagined` main `8afc41e` (2026-11-09), its
ReGPU fork `FH1-ReImagined/ReGPU` branch `fh1` (`ff39bea`), upstream `zer0ducksgiven/ReGPU` main `3fc8576`;
Unleashed = `hedge-dev/UnleashedRecomp` `cf829a9`. FH1R is GPL-3 and Unleashed GPL-3: ideas only, our own code.
Earlier FH1R findings (up to `c1ad9cc`, #607 step 2) are in the sections below and in PERF-PLAN; this covers what is new.

### FH1R since our last read (2026-11-05 → 11-09)
Their speed work is still almost all in their own Vulkan/Xenia backend (ReIGlue patches), so these are ideas to
rebuild in ReGPU, not code to port. Measured on a 7800X3D + RX 9060 XT (CPU-bound, uncapped) and a GTX 1650 Ti laptop.
1. **Command processor on two threads, on by default with ≥6 physical cores** (`0fdb852`, ReIGlue 0420, `docs/perf.md`
   "Decoding and recording on two threads"): a decoder parses PM4 against a shadow register file and records the
   register writes and the draws; a recorder applies them and runs the draws. Benchmark +13% (8 cores) / +5.8% (6 cores),
   free roam +15% (6); **4 cores without SMT: −11%** (gated by physical core count, `src/platform/cpu_cores.h`).
   ReGPU's draw thread (`REGPU_DRAW_THREAD`, FM3's default) is the same split. **Two details we don't have:**
   - **Only changed register writes are recorded** (`gpu_split_elide_unchanged_registers`, on): ~30% of the
     360k–530k register writes a frame are changes. Applies to what ReGPU's CP hands the draw thread (check what it
     copies per draw). CPU-bound only.
   - **Direct3D's coherency waits (`WAIT_REG_MEM` on `COHER_STATUS_HOST`, ~100 a frame) are answered from the shadow**
     without waiting for the recorder; memory waits poll each finished batch (≤100 µs) instead of sleeping to a vblank
     (their first build halved fps by sleeping). Check how ReGPU's CP answers these with the draw thread on.
2. **Descriptor reuse** (`0fdb852`, ReIGlue 0442–0445, "Descriptor reuse in the command processor"): constants as
   dynamic buffers with per-draw offsets (−4% per draw, the biggest part), unchanged samplers/texture requests skipped
   (−2%), texture sets memoised by exact contents per frame (≈0 alone). Together −7.4% CP time per draw, 133 → 147
   fps. A compare-with-previous-draw-only version drew wrong textures and was removed: memoise by full contents.
   Already PERF-PLAN L8; this gives the order (constants first).
3. **The swap no longer waits for the frame's replay** (`6e891d4`, now default; DLSS/VR/macOS keep the wait). Their
   +13% above includes it. PERF-PLAN L12.
4. **GPU time by kind of work** (ReIGlue 0460, `--fh1_gpu_profile`, "Where the GPU frame goes on a GTX 1650 Ti"):
   timestamps where the kind of work changes, reported as guest draws / render-target transfers / texture loads /
   resolves / uploads. **The surprise: render-target transfers (the same EDRAM bytes reinterpreted between MSAA modes
   and formats: shadow maps at 4x read as 1x, scene depth) were 5.3 of 17.7 ms, 37% of the GPU frame at render scale 2.**
   Their fix (stencil bit draws made conditional, NVIDIA only; direct texture upload at scale 1): 19.0 → 23.7 fps at
   scale 2. **For FM3:** our `REGPU_GPU_PASSES` times passes between render-target switches and resolves; check that
   ReGPU's own non-draw GPU work (EDRAM surface copies/reinterprets, MSAA resolve blits `psColor`, depth blits, upload
   copies, 1440p 4x) is in its own bucket, and measure that share on the race grid before L4/L6/V3. FM3 also draws
   at 4x MSAA with 2 EDRAM tiles: any per-tile copy scales with render scale.
5. **Main loop waits while a render pass is held >1 s** (`6b2e9d2`, #725): with a slow GPU (cold shader caches on
   an Intel UHD, WARP) the main loop free-ran ~1,300 frames, and FH1's HUD command-buffer ring (12 slots) wrapped:
   null read crash or no frame. Correctness on slow machines, not speed. FM3 has never run with seconds-long frames;
   keep in mind for iGPU first runs (OPEN-ISSUES-style crash with a cold cache).
6. **The ReGPU plugin in FH1R** (`416ad22`, `e4d18f8`; `forza-recomp/regpu-plugin/src/regpu_graphics_system.cpp`
   ~776–845). Switches it sets, with their measurements:
   - **`REGPU_ANISO_FROM_FETCH`**: ReGPU filters every linear-wrap texture at 16x anisotropic; this uses the
     fetch constant's own anisotropy (FH1: none on most ground, 2x–8x on some, what the console and Xenia give;
     16x made distant ground sharper than stock). **In our pin, never tried on FM3** (we set the launcher's
     anisotropy with `regpu::SetAnisotropy`). On a GPU-bound 1440p 4x frame 16x everywhere costs texture bandwidth:
     a cheap start-time A/B (PERF-PLAN I8). The picture moves toward the console's, softer at a distance.
   - `REGPU_NO_SETTLED_SKIP` (FH1's paint-job bake was skipped while its pipeline built). Only matters with
     `REGPU_ASYNC_PIPELINES`, which FM3 doesn't set; GameSettled also gates the draw workers (not FM3's default
     path). Note for VINYLISSUES if async pipelines ever get turned on.
   - `REGPU_NO_TILE_MERGE` on: with the stencil fix, merging FH1's three tiles **saved nothing** (FX 31.5 vs 32.8
     fps). Lowers expectations for PERF-PLAN L10.
   - `REGPU_NO_FETCH_BOUNDS` (skid marks read past the fetch constant's size and stretched to the origin): a
     correctness switch to remember if FM3's tyre marks ever stretch.
   - **PGO build of the plugin** (CMake `FORZA_REGPU_PGO`, clang `-fprofile-instr-use`, a 60 s free-roam profile
     shipped in the repo): +6% (99.3 → 105.5 fps). PERF-PLAN L23.
   - Their numbers: ReGPU on the 1650 Ti laptop 36 vs Vulkan 52 fps in the benchmark, GPU only 63–82% busy at
     35–41 W with ReGPU: "ReGPU's limit there is its CPU side". At the menu the main loop took 18.8 ms on ReGPU vs
     7.3 on Vulkan. ReGPU's CP side is what weak machines will hit first, also for FM3.

### Upstream ReGPU after our pin (57143cb → 3fc8576, 15 commits; our pin is an ancestor of main)
- `5c493d1` **vertex reach**: each draw copies only the vertices it reads (a spark draw copied its whole 2.4 MB
  particle ring; FX p99 80 → 28 ms on a wall hit, `REGPU_NO_VERTEX_REACH`), and the recorder **submits at every new
  RTV/DSV** instead of only at 64 KB (+3.8% parked, `REGPU_NO_VIEW_SUBMIT`). FM3 sparks and tyre smoke: a stutter
  lead; the vertex arena (L1) may already cover the big buffers.
- `99403c0` occlusion queries recorded with the draw workers, **the frame's counts resolved in one copy** (PERF-PLAN
  L7; our `regpu-worker-queries` / `regpu-zpd-tile-spans` patches overlap).
- `16b389b` + `8a2ae2d` fences land after the host GPU (exploded geometry when told early), interrupts don't wait for
  them (London grid 86 → 147 fps). FM3 runs early fences with our write-back fix: read before rebasing.
- `73b05f9` + `7a2c6b6` texture budget 1 GB with eviction (PERF-PLAN L17), `e25824f` DXT cube maps never take
  resolves as faces (FM2 showroom bug), `6e840c7` `regpu::SetMsaa` / `SetFullscreen` live (launcher/in-game options).
- **Rebasing our 21 patches** onto main is the way to get these; a session of its own (patch conflicts with
  zpd/worker queries and fences likely).

### Sonic Unleashed Recompiled (hedge-dev): what is different
Unleashed doesn't emulate the GPU: it **replaces the game's Direct3D calls** with its own renderer
(`UnleashedRecomp/gpu/video.cpp`, plume over D3D12/Vulkan; shaders converted offline by XenosRecomp). Not a model
for ReGPU (a PM4 emulator), but four ideas carry over:
1. **Hardware MSAA resolve** (`video.cpp` ~3378): `ResolveSubresource` when the source is multisampled and the
   formats allow (depth only on D3D12 with programmable sample positions; off on Intel, where it misbehaved), a
   shader resolve otherwise. ReGPU always resolves 4x MSAA with a shader that averages 4 `Load`s (`renderer.cpp`
   ~1652 `psColor`), even when scale is 1 and there is no clamp/gamma/swap. A hardware resolve to a 1x RGBA16F
   intermediate in the plain case: lossless (same box average), GPU-bound, likely small; worth it only if the GPU
   profile (item 4 above) shows resolves matter. PERF-PLAN L24.
2. **Pipelines compiled when an asset loads, behind its loading screen** (`EnqueuePipelineTask(DatabaseData)`,
   a custom "compiling pipelines" flag holds the game's `IsMadeAll` until the asset's pipelines are built): no hitch
   the first time a model is drawn. FM3 version: hold the race load (or a car load in the showroom) until the
   pipelines of the cars and track just loaded are built. Needs FM3's load-done flag; goes with L16 (static shader
   scan + seed). Stutter only.
3. **Low-end defaults on detection** (`ApplyLowEndDefaults`, ~1815): non-discrete GPU, under 2 GB VRAM, or D3D12
   UMA → lower settings at first run. Same as PERF-PLAN V4.
4. **Recompiler register options** (`UnleashedRecompLib/config/SWA.toml`): `skip_lr`, `skip_msr`,
   `non_argument_as_local`, `non_volatile_as_local` all **true**; FM3 has them **false** (`config/fm3.toml`: hooks
   and diagnostics read GPRs/LR from the context). Unleashed hooks through XenonRecomp's **mid-asm hooks**, which get
   the registers they name as arguments, so the rest can live in host registers. For FM3: turn on
   `non_volatile_as_local` (r14–r31, the most used) after checking which hooks and the thread sampler/caller
   walk (`FM3_SAMPLE_CALLERS`) read r14–r31 or LR from the context, and moving those to mid-asm hooks. CPU only
   (guest code: render thread t7, main loop); the user's PC is GPU-bound. **Dropped: Pinyon Shift measured
   `non_volatile_as_local` 20–27% slower (section below); PERF-PLAN L25 dropped.**
Also seen and already ours: GPU upload heap (ReBAR) for buffers (our pin uses `D3D12_HEAP_TYPE_GPU_UPLOAD`), dirty
state tracking per draw, alpha test as a shader specialisation (our `regpu-split-alpha-test`).

### What to do with this (ranked for FM3)
1. **GPU work by kind on the race grid** (extend `REGPU_GPU_PASSES` so copies, resolves, MSAA blits and uploads get
   their own buckets; the FH1R lesson is that non-draw GPU work can be a third of the frame). This decides between
   L4/L5/L6/L24/V3. Small ReGPU patch, start-time switch.
2. **`REGPU_ANISO_FROM_FETCH` A/B** (I8): one start-time switch, GPU-bound; check distant road and kerbs with pngdiff.
3. **Rebase on upstream ReGPU** (vertex reach, view submit, one-copy queries, texture budget, live MSAA/fullscreen).
4. CPU side for other machines: elide unchanged register writes on the CP → draw-thread handoff, coherency waits from
   the shadow, descriptor reuse (constants first), PGO (not `non_volatile_as_local`: a loss in Pinyon Shift).
5. Stutter: pipelines built at asset load (Unleashed), with L16.

## Pinyon Shift (FH1 recomp): performance leads (session 22, 2026-11-10)
Read only. `arcanite24/pinyon-shift` (`620e7c4`, release 0.8.2, 2026-11-07; BSD-3, so code may be adapted with its
notice), on ShiftGlue (`arcanite24/shiftglue-sdk`, its own ReXGlue/Xenia Vulkan fork, not ReGPU). FH1R took its split
command processor from here. Sources are its `docs/` (PERFORMANCE_BACKLOG, NEAR_NATIVE_RESEARCH, NEXT_LEVEL_RESEARCH,
RECOMP_OPTIMIZATION_SURVEY, LOW_SPEC_BACKLOG, AOT_PIPELINE_BACKLOG, ANDROID_ODIN_BACKLOG, DESKTOP_RENDERER_BACKLOG,
DEPTH_ALIAS_RESEARCH, MODERN_RENDERING_RESEARCH) with the commits named. **On desktop their GPU was never the limit**
(RTX 4080: SMs 20% busy, DESKTOP_RENDERER DR-0.1), so their GPU-side numbers come from GPU-bound Android/Deck/UHD 620
runs, which is the case that matches our 7900 XTX at 1440p 4x.

### GPU side (for the user's PC), checked against our pin
1. **Fetch state as shader variants** (ShiftGlue `efcbb82`, texture signedness as a specialisation constant; Odin 1x
   45.8 → 43.8 ms, ~5%, byte-identical; PB-1.8(a) lists the same kind of per-fetch waste). **Applies to ReGPU:** our
   `TFetch` (`hlsl.cpp` ~258) reads `tinfo` at run time on every fetch and branches on gamma-signed components, the
   exponent adjust and the swizzle; `TFetchRaw` switches on dimension and clamp/mirror modes. Variants keyed on the
   bound fetch constants' bits (as `regpu-split-alpha-test` keys on the alpha test) would turn those into constants.
   Car materials average ~4 fetches. Lossless. Start-time (shader cache key). Medium. PERF-PLAN L30.
2. **Per-shader price list before optimising** (Pinyon: flat pixel shaders, per-shader timestamps, knock-out by hash;
   each shader also has a "flat bound" of 0.27–0.66 ms that no edit removes: fetch and output bandwidth). Ours:
   `REGPU_GPU_SHADERS` + `gpudiff.py`, plus `Fm3 "ps <hash> float4(0,0,0,1)"` per AI-car material on the paused grid
   gives each one's ceiling. Do it before I3/L30/L5.
3. **The 0×Inf = 0 rule per shader, with one NaN scrub per output** (`b780677`): −0.02 to −0.09 ms per hot shader,
   byte-identical; globally "fast pixel math" was −10% on an Adreno 740 and noise on desktop. **Risk they hit:** pure
   IEEE everywhere smeared motion blur through a NaN (#403, `2b10c4a`), and PB-1.8 names HDR **paint and glass** as the
   0×Inf-sensitive shaders: that is our car material. Our I3 (`REGPU_PLAIN_MUL_PS`, global) should become per-hash
   with a final `isnan → 0` on each output, and be checked by pixel diff on the car paint shaders first.
4. **Depth alias copies and stencil transfers.** Pinyon: sharing one depth image between a 1x view and its 4x alias
   (draws that don't care which they use render into the 1x one) cut alias transfers 5 → 2 a frame, −1.09 ms on the
   4080 at 3x/4x (DEPTH_ALIAS_RESEARCH R01); depth+stencil in one pass with stencil export instead of 8 bit passes:
   35 → 28 ms on a Snapdragon (`3ee6536`). FH1R saw the same class of cost (30–37% of its GPU frame). For FM3: count
   ReGPU's EDRAM ownership copies per frame (the two tiles, the sun/occlusion passes): PERF-PLAN L26 measures it.
5. **Specialised resolve pipelines** (`38d55bc`/`3d69b06`: one pipeline per format/sample count instead of a generic
   shader with switches; Turnip resolves 4.83 → 3.59 ms, 4080 at 2x −0.4 ms, byte-identical). Ours: one `psColor`
   with run-time `scale/clamp/gamma/swapRB` branches averaging 4 `Load`s. Goes with L24 (hardware resolve).
6. **Reflection cube redrawn less often** (`21dc1b1`, FH1's `EnvMapFrequencyScale` 0.25: Odin 25.4 → 23.2 ms, "looks the
   same"; 0 left reflections dark) and reloading only changed cube faces (0.20 → 0.04 ms, lossless). FM3 has the car
   reflection cubes (session 9 showroom work): find the game's update rate (OPEN-ISSUES L tools, `xref.py options`).
   Visible in principle. PERF-PLAN V8.
7. **Barrier census:** on Turnip ~14.6 ms a frame was in no labelled span (drains between ~300 barrier batches);
   resolves writing textures directly took that to ~200. ReGPU already counts barriers (`REGPU_TRACE_BARRIERS`):
   log batches per frame on the grid next to L26.
**Checked, not applicable:** our pin has no per-sample shading (`SV_SampleIndex`/`sample` interpolation absent;
`SV_Depth` only for shaders that export depth, the depth-restore copies), no geometry shaders (quads are expanded by
index, which they measured as the fast way), no `SampleGrad` (implicit LOD already).
**Measured losses there (don't repeat):** skipping no-op draws (FH1 120 a frame: noise), HDR targets as B10G11R11
("shader-bound, not bandwidth": 0; bears on V3), RelaxedPrecision/spirv-opt/no robustness, shadows every other frame
(trail visibly), 4x → 2x + FXAA (fails their 40 dB picture floor), render scale below 1x on a fast GPU (0%).

### CPU side (other machines; FM3 is GPU-bound on the user's PC)
1. **Per-thread profile, then small game hooks** (their cheapest big wins): FH1 called D3D `SetPWLGamma` every frame
   with an unchanged ramp, ~30% of its render thread (`ffe6407`, skipped when unchanged); an empty array-free loop was a
   fifth of a streaming worker (`8d9030b`, mid-asm hook); their own hooks' `VirtualQuery` per pointer 6% → 1.1% with a
   page cache (`a722b98`). FM3 uses the same Xbox D3D library: check whether t7 calls `SetPWLGamma`/`SetGammaRamp`
   every frame (session 20 profile: ~33% of t7 is game work) and audit `src/hooks` for per-call `VirtualQuery`.
2. **Register save/restore inline** (NEAR_NATIVE NN-1.2): `__savegprlr_N`/`__restgprlr_N` were ~31% of all guest
   calls; copying between `ctx` and locals instead (22,060 of 22,968 functions; helper kept where the slots can be
   read) gave sim −4 to −6% instructions, render −7% per draw, `.text` +2.2%. A XenonRecomp `recompiler.cpp` patch
   (we carry 5). Medium.
3. **Fewer flush-mode (MXCSR) toggles** (ShiftGlue `99b7966`: carry the known mode across labels, −29% toggles, audio
   −6%; NN-1.1: threads that never change FPSCR skip the checks, ~−3% CPU). XenonRecomp emits
   `enable/disableFlushMode` per FP/VMX class change: same change. Small–medium.
4. **`non_volatile_as_local` measured as a loss** (NL-1.4: every correct variant 20–27% slower, `.text` 55.6 → 92.3 MB;
   the first crashed because functions read a caller's registers through `ctx`). This **overrides the Unleashed
   lead above** (PERF-PLAN L25 dropped). Also lost: CR locals synced at every call, plain (non-volatile) stack
   accesses (108–110 vs 117–119 fps), ThinLTO (neutral), devirtualisation (0.3–0.7%), MMCSS "Games" + 1 ms timer
   (worse), PGO on their GPU plugin (0; on the game −0.7% after a retest; FH1R's ReGPU PGO measured +6%).
5. **Waits:** the fence-predicate hook (spin 20 µs, then block on a "GPU wrote" signal, capped at 1 ms so the game's
   own timeout logic runs) cut process CPU 186 → 159 s with **frame time unchanged**; spin length made no difference.
   Windows `Sleep`/`SleepEx` below 1 ms rounds to a yield: use `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (`fc39661`).
   Sleeping waits won at ≤60 fps and **lost 2.4–4.5 fps at 120 fps** to a yield (LOW_SPEC LS-2.2): gate L11 by frame
   rate (our cap is 360).
6. **Frame pacing** with the sim at every other vblank (our `mainthread30fps` scheme): late swaps flipped at once when
   two guest vblanks passed (`64983a2`, p95 13.07 → 10.48 ms); vblank on a self-calibrating high-resolution timer
   (`90be82c`, lateness ~600 → 43 µs); hold the vblank while the main loop is two steps ahead (`ee41d07`, frames with
   exactly one step 87 → 98.6% at 120 fps). Check `src/hooks/frame_time.cpp`: log steps per swap. PERF-PLAN L31.
7. **Guest-native replacements with a verify mode** (`7c7d469`/`f8566cf`: strong `sub_X` overrides the weak one after
   a code-hash check; verify runs the original every Nth call and compares). CRT `pow` 2.2x, LZX 1.8–2.2x: load time
   only. Fits XenonRecomp's weak symbols; only if a profile shows a hot leaf.

### Stutter and low-spec
1. **Wait for missing pipelines at submit, not per draw** (`52b6374`: a cold drive's worst frame 305–416 → 145–166 ms,
   frames over 100 ms 6–7 → 2; warm unchanged): a frame's new pipelines build in parallel. Check whether ReGPU's draw
   thread blocks per draw (`GetPipeline` wait). PERF-PLAN L32.
2. **Hitch sampler that fires only on long frames** (`b6fd36f`: samples the title and named host threads every 1 ms once
   a frame passes N ms; named all three causes of a 28-minute session). Make `FM3_SAMPLE_THREAD` frame-time triggered.
   Small; do it first for any stutter work. PERF-PLAN L33.
3. **The game's SQLite as a hitch** (`622461e`: one view after each race took 158–186 ms; four indexes and the view
   rewritten with plain joins, same rows: 49–55 ms). FM3 runs on `gamedb.slt` too (session 15, crash C1 work): profile
   post-race and menu frames with item 2.
4. **Pipeline list as "pairs × states seen together"**, built on workers behind the title screen, with the driver cache
   loaded before the first creations (`cdde20b`); starting play before it's done was rejected (first-race stutter
   back). Even with every pipeline stored, world entry and race load still had spikes (NL-3.6). Extends our manifest.
5. **Runtime locks and per-use allocations** (Odin): file lookups under the global lock (up to 39 ms), a buffer made
   and freed per readback, textures in 64 MB blocks as they appear (5–20 ms each), a pipeline-cache save holding the
   command thread 30–40 ms every 30 s (`4d59c26`), a readback waiting for the whole queue (`a747943`). Audit ReGPU's
   cache saves and `imports_io` (mods overlay) the same way.
6. **Low-spec defaults and a laptop warning:** iGPU, under 6 GB VRAM or under 6 threads → MSAA off, 60 cap (LS-1.5).
   A GeForce 930MX rendering for an Intel-driven display stalled 550–700 ms every 6–8 frames, and the UHD 620 alone ran
   better (12.5 vs 6.8 fps): "always the dGPU" (L15) can be wrong for weak dGPUs. Losses: crowd, grass, traffic and
   post-effect cuts saved nothing measurable.
7. **Memory:** render surfaces sized to the rows actually used: at 3x 2,388 → 635 MB (NL-3.5). Texture budget rarely
   bound. At 1440p 4x our render targets probably dominate VRAM: measure by category before L17.

### Method worth copying (their benchmark)
An in-run A/B that flips the setting every 180–300 frames on a scripted route and scores disjoint A-B-A blocks with a
t-interval (adjacent pairs understated the error ~1.45x); frames banded by draw count; p95/p99/worst/over-25/50/100 ms
reported, slow frames never filtered; warm-cache runs count "draws that waited for a pipeline" instead of fps; every
run saved as JSON with commit, machine and effective settings. Our `tools/fm3_ab.ps1` does interleaved rounds: adding
the block t-interval and the tail metrics is cheap.

## Import Tuner Challenge recomp (ITC-Recomp): its frame interpolation, and other leads (session 22, 2026-11-10)
Read only. `Spooky098529/ITC-Recomp` main `b322c1d6` (2026-10-25), ReXGlue plus its own native Vulkan renderer (the
game's D3D command list replayed directly, Xenia's GPU backend not used). Docs: `docs/frame-interpolation.md`,
`tick-replay.md`, `native-renderer.md` "Performance: the render thread", `texture-handling-optimization.md`.

### How its interpolation works
Import Tuner Challenge never measures elapsed time: every main-loop pass is 1/30 s, so it can't simply run faster.
ITC keeps logic at a fixed 30 Hz and adds **render-only passes** in races: Update messages are swallowed, input is
skipped, and the game's Draw step records a fresh command list from the same tick. Every 3D transform goes through
one guest matrix multiply (`sub_8209BD50`, world × view-projection written into a constant-upload command), so a hook
there notes both inputs on each tick, pairs them with the previous tick's (keyed by operand, a stable per-projection
camera id and order; car parts by position), and the replay blends them (one tick of latency by design). Then a long
tail of fixes: per-frame counters that ran ~5x fast (blink timers, texture flipbooks, minimap blink, play time, UI
movies, cockpit dials), world-space sprites blended separately, race overlays redrawn, a rival logo. Menus stay at
30 fps (render-only passes made them flicker and repeat button presses). About 600 lines of findings.

### Does it have merit for FM3? For performance, no. Three reasons:
1. **FM3 already has what it buys.** FM3's main loop takes a real frame time (`dt` from the clock; physics sub-steps
   it), and our `src/hooks/frame_time.cpp` feeds it exact per-frame times at any cap up to 360. Every FM3 frame is a
   real simulation step, so motion is already smooth without blending. ITC needed interpolation only because its game
   has no time step to change.
2. **It doesn't make a frame cheaper.** Each in-between frame still records, translates and draws the whole scene
   (ITC's `tick-replay.md`: at ~450 fps, 14 of 15 frames are render-only, the main thread at ~88% of a core re-recording,
   the render thread redoing every draw). On the user's PC FM3 is GPU-bound (~96%), so a blended frame costs the GPU
   exactly what a simulated one does: 0 fps. On a weak CPU the limit is ReGPU's per-draw work, which every frame pays
   too. The only CPU saved is the guest simulation, which isn't FM3's limit anywhere we've measured.
3. **It costs accuracy and a lot of work.** The picture lags a tick (latency up, not down), and every frame-counted
   behaviour needs its own fix. On a ReGPU (low-level) renderer we'd also have to find FM3's matrix multiplies in
   guest code. That's a lot of risk for a game that doesn't need it.

**Where interpolation would pay** is the opposite case: a GPU-bound machine making **fewer** real frames and
generating the in-between ones. That's frame generation (FSR 3 frame generation, or AMD Fluid Motion Frames in the
driver, which needs no code from us), not ITC's method. For low-end PCs it's a possible later option (FSR 3 FG needs
motion vectors, which ReGPU's FSR 3 path already asks for); for the user's 200+ fps it adds latency for nothing.

**Ideas from it worth keeping:**
- **Per-frame-state finder** (`--find_per_frame_state` / `--find_any_steps`: values that step by ±1 a frame). It
  finds game logic that counts frames instead of time. FM3 at 360 fps could have some (UI blinks, timers, movies
  that run fast): a cheap correctness check of our frame unlock, not a speed item.
- **Refresh shadows and reflections once per simulation tick** (ITC "Ideas for lightening the render load", item 1):
  for FM3 that's V8 (reflection cube rate). Pinyon found shadows every other frame trailed visibly; reflections were fine.

### Other performance leads from ITC
- **Untile by runs, SIMD byte swaps** (`71fb4f0`): the tiled layout keeps 16 bytes contiguous (8 for 1-byte formats),
  so copy a run per computed address and byte-swap 16 bytes at a time with SSSE3 shuffles instead of an address
  computation and a `memcpy` per block. Race start, 44 textures (11 MB), one CPU: **33.2 → 9.8 ms**, checked equal on
  180,224 rows. **Applies to ReGPU:** our `texture.cpp` untile (~394–399, ~555–558) computes `TiledOffset2DInner` per
  block. A cheap CPU version of L20 (GPU untile) against streaming hitches. PERF-PLAN L34.
- **Texture changes from recorded writes, not hashing** (`texture-handling-optimization.md` "Who writes textures'
  memory"): ITC wraps the game library's memcpy (`sub_825A7410`), marks textures its writes overlap, and hashes only
  in a verify mode. Of 748 "changes" found by hashing, 741 were **false**: bytes in the row padding past an untiled
  texture's last row, which the game reused for other data, so a 200 KB texture reloaded every recheck. For ReGPU:
  check that our texture hash covers only the rows an untiled texture uses, and count reloads per frame. Our vertex
  arena already marks buffers from write faults; the same could serve textures. PERF-PLAN L35.
- **Skipping repeated state calls** (+6.5% uncapped, CPU side) and constants uploaded only where changed: same ideas
  as FH1R's descriptor reuse (L8).
- **Rejected there:** a per-frame texture time budget (visible pop-in from deferred first loads).
## Input latency: AMD Anti-Lag 2 and NVIDIA Reflex (session 21, 2026-11-11)
Question from the user: can we add AMD Anti-Lag 2 and NVIDIA Reflex? **Short answer: yes, both are possible and small, and
both are free to use (MIT).** But the latency they remove is mostly our own frame queue, so a frame-queue limit of our own
should come first: it works on every GPU and we can measure it ourselves. Research only, no code yet.

### What the two features are
Both do the same thing: when the GPU is the bottleneck, the CPU runs ahead and frames wait in queues before the GPU draws
them. Every queued frame adds a frame of input lag. The driver measures how long the GPU takes and **makes the game sleep
just before it reads input**, so that the frame reaches the GPU just as the GPU gets free. Nothing changes when the CPU
is the limit or the frame cap holds (then the queues are already empty).
- **AMD Anti-Lag 2 SDK** (GPUOpen `AntiLag2-SDK`, **MIT**, one header `ffx_antilag2_dx12.h`, no DLL to ship: it talks to
  the driver's `amdxc64.dll`). API: `Initialize(&ctx, d3d12Device)`; `Update(&ctx, enable, maxFps)` **once per frame, just
  before the game reads input** (the driver sleeps inside it; `maxFps` is an optional built-in limiter);
  `MarkEndOfFrameRendering`/`SetFrameGenFrameType` only matter with frame generation (we have none). Needs RDNA1 or newer
  (RX 5000+) and Adrenalin 24.7.1+ for DX12. **The user's RX 7900 XTX supports it, so we can test it here.**
- **NVIDIA Reflex** (low-latency part of **NVAPI**, now on GitHub as `NVIDIA/nvapi`, **MIT**, static `nvapi64.lib`, no
  DLL to ship: it calls into the driver). API: `NvAPI_D3D_SetSleepMode(device, {lowLatency, boost, minIntervalUs})`
  once; `NvAPI_D3D_Sleep(device)` **once per frame, before input**; `NvAPI_D3D_SetLatencyMarker(device, {frameID,
  SIMULATION_START/END, INPUT_SAMPLE, RENDERSUBMIT_START/END, PRESENT_START/END})` per frame (better sleep timing, and
  the latency numbers in GeForce overlay / FrameView); `NvAPI_D3D_GetLatency` reads them back. GeForce 900 series or
  newer. "Boost" keeps GPU clocks up when the CPU is the limit. **Nobody here has an NVIDIA GPU: it would need a tester.**
  (The "NVIDIA Reflex" name and logo have NVIDIA branding rules; the launcher can call it "low latency (NVIDIA)" until
  checked.)
- Driver-only switches don't help here: NVIDIA's control-panel "Low Latency Mode" does not apply to D3D12, and no driver
  can see the queues inside the guest (below).

### Where our latency is (the queue, stage by stage)
Read from our code and ReGPU's (pin 57143cb):
1. **Game main loop** (`sub_821F5DE8`, guest main thread): one iteration per guest vblank, which **we** generate
   (ReGPU `VblankLoop`, `gpu.cpp`; divider 2 + `mainthread30fps` above 60, `src/hooks/frame_time.cpp`). Reads input
   through **our** `XamInputGetState` (`src/kernel/imports_xam.cpp`).
2. **Render thread t7**: builds the PM4 stream for the main loop's frame into the guest ring, ends with `VdSwap`
   (**ours**, ReGPU `gpu.cpp`; the 360-fps limiter `PaceSwap` runs there). In a GPU-bound race t7 spends ~65% waiting
   for ring space (session 20): **the ring is full**, i.e. it holds queued work.
3. **ReGPU command processor (t9) + draw thread**: translate into D3D12 lists.
4. **D3D12 queue**: `kFrames = 3` frame slots (`renderer.cpp`); a frame waits only for the fence of the frame 3 back
   (`BeginFrameIfNeeded`), so up to ~2 frames can be queued on the GPU.
5. **Swap chain**: flip-discard, 3 buffers, tearing allowed, no frame-latency waitable object and no
   `SetMaximumFrameLatency` (`presenter.cpp`): DXGI's default of up to 3 queued presents.
At 1440p 4x MSAA in a race (~200 fps, ~5 ms a frame, GPU-bound) that is plausibly **2-4 frames = ~10-20 ms** of
avoidable lag (an estimate: not measured yet). At the cap (time trial at 360 fps, menus) the queues are mostly empty.

### How it would hook in
- **The sleep / `Update` call: at the start of the main loop's frame, before it reads input.** Two candidates, both ours:
  (a) ReGPU's `VblankLoop`, before `RaiseInterrupt` on the vblanks that release a main frame (game-neutral; the sleep
  delays the vblank, so the whole frame starts later), or (b) our frame-time hook in the main loop (`frame_time.cpp`,
  the call at `0x821F6004`). First check (log) that FM3 reads the pad after that point and only once per frame;
  `XamInputGetState` is also the place for Reflex's `INPUT_SAMPLE` marker.
- **Frame IDs**: the sim, render and present stages are 1-3 frames apart, so markers need one ID carried through:
  the swap count (`VdSwap` number = CP swap number = ReGPU frame) is the natural one; the main loop's frame gets "the
  next swap". If the main loop runs faster than t7 (it can drop frames), some IDs have no present: Reflex tolerates
  gaps, but this is the part most likely to need care.
- **Markers**: `RENDERSUBMIT_START/END` around the draw thread's frame (begin / `SubmitLists`), `PRESENT_START/END`
  around `PresenterPresent()` (ReGPU `renderer.cpp`, end of frame), all on ReGPU's `ID3D12Device` (`g_device`).
- **Code split** (ReGPU's rules): the vendor calls go in ReGPU as a game-neutral patch (`regpu-low-latency`: device,
  present markers, a `regpu::LatencyFrameStart(frameId)` entry the port calls, `REGPU_LOW_LATENCY` switch), FM3 calls it
  from its frame-start hook. Launcher: Graphics > "Low latency: off / on / on + boost" (`low_latency=` in
  settings.ini). Builds: AL2 = one header in `thirdparty/`; Reflex = the NVAPI header + `nvapi64.lib` (MIT, can live in
  `thirdparty/nvapi`). Size: roughly 150-250 lines plus the launcher option.
- **Interaction with our limiter**: `PaceSwap` (cap 360) still applies; with Anti-Lag 2 its `maxFps` (or Reflex's
  `minimumIntervalUs`) can replace it so the cap's sleep is also done at the best point.

### Do this first: our own frame-queue limit (all GPUs)
Most of the gain does not need a vendor SDK: limiting how many frames may be queued gives the same effect, roughly
"Anti-Lag 1 / Reflex without the clever timing". Options, cheapest first:
1. Swap chain with `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT` + `SetMaximumFrameLatency(1)` (one queued present).
2. Fewer frames in flight on the GPU (ReGPU `kFrames` 3 -> 2, or wait for frame N-1's fence instead of N-2's); the
   FM4 port has a `REGPU_FRAMES_AHEAD` switch (RESEARCH "ReGPU speed work", item 8) to look at.
3. **Gate the game itself**: in `VdSwap`/`PaceSwap` (or before the vblank that releases the main loop) wait until the
   host GPU has finished swap N-1. This empties the guest ring too, which (1) and (2) can't reach.
Each costs a little fps when GPU-bound (less overlap); that trade is what Reflex/Anti-Lag 2 time better. Behind an
`FM3_*`/`REGPU_*` switch, default off until measured.

### How to measure (before and after)
- **Our own probe** (new, small): timestamps per frame ID at main-loop start, `XamInputGetState`, `VdSwap`, CP swap,
  `PresenterPresent`, and GPU completion (fence); log the average of "input read -> present" and "present -> GPU done"
  every few seconds (`FM3_LATENCY_LOG=1`). Gives the queue depth in ms, any GPU.
- **Reflex markers / AMD**: with Reflex, `NvAPI_D3D_GetLatency` reports the same stages; with AMD, the Adrenalin overlay
  shows "PC latency" for Anti-Lag 2 games. PresentMon 2.x shows display latency on both (it doesn't see the guest
  stages, so read it as a lower bound).
- Test case: the paused CrownJewel race grid at 1440p 4x (GPU-bound, the case with queues) and a time trial at the 360
  cap (should change nothing). Report fps loss next to the latency gain.

### FH1R's "Use FIFO latest ready" (looked at on request, session 21)
FH1R (ReXGlue, Vulkan presenter) patch `0070-fifo-latest-ready-present-mode` + cvar
`vulkan_allow_present_mode_fifo_latest_ready` (default on; launcher Advanced, "Use FIFO latest ready"; docs
`framerate.md`, `sdk_patches.md`, their issue #80). It is a **Vulkan presentation mode**
(`VK_PRESENT_MODE_FIFO_LATEST_READY_KHR`, extension `VK_EXT/KHR_present_mode_fifo_latest_ready`): vsync without
tearing like plain FIFO, but at each vblank the display takes the **newest finished frame** and drops older queued ones,
instead of showing every queued frame in order. Plain FIFO, with a game faster than the refresh or at a rate that isn't
a divisor of it, builds a queue that delays frames and drops them unevenly (their #80: an AMD Windows driver without
MAILBOX showed 53 of 63 fps at irregular 1-5 vblanks on 144 Hz). Used only if the driver offers it, chosen after
mailbox/immediate/relaxed FIFO, else plain FIFO. FH1R itself says it was not measured on hardware yet.
**For us:** ReGPU is D3D12/DXGI, not Vulkan, so the mode doesn't exist as such. The DXGI equivalent is a flip-model
`Present(0, 0)` (sync interval 0 **without** `DXGI_PRESENT_ALLOW_TEARING`): no tearing, and a newer present replaces
one not yet shown (PresentMon lists those as "Discarded"). Today `presenter.cpp` has only `Present(1, 0)` (vsync on =
plain FIFO, up to 3 queued) and `Present(0, ALLOW_TEARING)` (vsync off, the user's setting). So a third "VSync: newest
frame" mode is a one-line present change plus a launcher choice; with it the cap would not be clamped to the refresh
(`FrameCap`), so the game draws faster than the display and each vblank shows the freshest frame (lower latency than
FIFO, no tearing, but GPU work on frames never shown, and uneven motion unless fps is well above the refresh).
Related, and possibly worth more: with vsync on, our limiter paces on the CPU clock at the refresh while `Present(1)`
paces on the real vblank; the two drift, so FIFO's queue can fill to 3 frames (~20 ms at 144 Hz) or repeat a frame. A
waitable swap chain with `SetMaximumFrameLatency(1)` (queue-limit option 1 above) fixes that for vsync-on players.
Neither matters with vsync off on a FreeSync display (the user's setup: tearing flag + VRR, cap 360).

### Recommendation (order)
1. Latency probe (measure what we have). 2. Our own queue limit (switch, A/B with the probe; every GPU).
3. **Anti-Lag 2** (testable on the user's GPU; one header). 4. **Reflex** with markers (needs an NVIDIA tester).
5. Launcher option. Risks: frame-ID mapping across the decoupled main loop / render thread; a sleep in the wrong place
   could lower fps or stutter (keep everything behind switches, default off until the user has driven with it).
Sources: GPUOpen AntiLag2-SDK README and `ffx_antilag2_dx12.h`; `NVIDIA/nvapi` `nvapi.h` (Reflex functions, "since
release 455") and its MIT `License.txt`.

## ReGPU speed work in other projects (session 19, 2026-11-10)
Survey of every branch of the reference clones (framework/ReGPU, ReGPU-fh1, FM2, PGR4, FM4, FH1R), read only. Our pin
(57143cb, a squash) already has rexglue-driver and most of engine-optimisation (draw workers + early fences, pipeline seed,
VS precompile, lean fetch v1, SIMD hashing, sampled upload reuse, lean ALU, ...). None of the FM2 "Turbo/Hyper" code is
public (session 19 implemented our own: patch regpu-turbo-hyper). Candidates, best first for FM3:
1. **FM2 vertex arena** (PORTED in session 19: patch regpu-vertex-arena) (`release-0.9.10`: a6edeb7, 0c9a747, 620a77c, 816898e, d430385, f893212; `origin/main:src/gpu/renderer.cpp`
   `struct VertexArena` ~2466): large vertex buffers kept in a 512 MB VRAM arena, recopied only after a guest write (write-watch:
   read-only pages, first write faults). FM3 logs "zero-copy vertex fetch": the GPU reads vertices over PCIe every draw. FM2:
   1.5 ms a frame on a 4070 at 1440p. Needs WriteWatch in our `src/memory.cpp` and an `NtReadFile` tweak; FM2 hit a tyre-mark
   bug with it (d430385). Less gain on iGPUs.
2. **Occlusion results resolved once a frame** (PGR4 vendored ReGPU, `REGPU_RESOLVE_EACH_QUERY` = old): ~3% on PGR4's grid.
   Touches our zpd-tile-spans and worker-queries patches.
3. **All samplers as a 4-entry table** (FM2 ce5bf5a): every fetch path 2 sample instructions instead of ~8; 4070 1440p
   213.8 -> 225.2 fps. Root signature change.
4. **Texture eviction budget** (PGR4 `EvictTextures`, `REGPU_TEXTURE_BUDGET_MB`, FM2 `FM2_TEXTURE_CACHE_MB`): for low-VRAM presets
   and long sessions.
5. **SMAA 1x** (FM2 9b6b512; ReGPU form in FM4's vendored copy, `smaa_passes.hlsl`): cheap AA for low-end presets.
6. **Laptop GPU pick** (`REGPU_ADAPTER`, ReGPU-fh1 4ead774) or exporting `NvOptimusEnablement` /
   `AmdPowerXpressRequestHighPerformance` from fm3.exe.
7. **Ring wait sleeps instead of spinning** (FM2 480e94a, `FM2_SPIN_RING_WAIT`): render-thread CPU 100% -> 36%, same fps; for
   APUs. FM3's equivalent is t7's `sub_824B5048` -> `sub_824AAA68` wait (needs FM3 addresses).
8. `REGPU_OPTIMIZE_LEVEL` (engine-optimisation afb4495, untested upstream), `REGPU_FRAMES_AHEAD` (FM4, latency only).
Don't port: `SplitMainListAsync(false)` (rexglue-driver 0bc61d1; our pin reverted it: the AMD hang), FM4's RGBA32F surfaces,
FH1R's perf branches (ReIGlue/Xenia, not ReGPU; ideas only: a 540p scene under a 720p HUD for an iGPU preset).

## 16-bit (half-precision) shaders for lower-end GPUs (session 18, 2026-11-09)
**Session 34 probe (ReGPU patch 49, `REGPU_EXP_MIN16=1`):** every pixel-shader register and ALU temporary as FXC `min16float` (an upper bound, no dataflow care): on the 9800X3D iGPU (RDNA2) the driver runs it at 16 bits (texture coordinates go blocky) and the frozen grid gets **slower**, GPU 17.9 -> 19.7 ms, from 16/32-bit conversions against the 32-bit constants. So no gain on this AMD iGPU without a careful typing pass, which has no measured upside: parked. Intel Gen9/Gen12 (2x FP16) stay untested; ReGPU has no DXC path.
**Why it lost (session 34, offline: RGA gfx1100 (RDNA3, same packed-FP16 hardware as the iGPU's RDNA2), the road shader B76C24BB and the car paint 423E6F1B, unspecialised; FXC as ReGPU compiles (`/Od`) vs DXC (`-HV 2018`: DXC's default HLSL 2021 rejects the translator's vector `?:`/`||`), each 32-bit and 16-bit (`ps_6_2 -enable-16bit-types`, real `half`)):**

| Build | VGPRs | code bytes | VALU instr. | f16 instr. | packed (`v_pk_*`) | 16/32 conversions |
|---|---|---|---|---|---|---|
| road FXC 32 / FXC min16 | 40 / 40 | 38,036 / 38,008 | 3,464 / 3,198 | 2 / 269 | 0 / 0 | 2 / 52 |
| road DXC 32 / DXC half | 43 / 38 | 34,824 / 35,656 | 3,025 / 3,079 | 2 / 259 | 0 / 0 | 2 / 63 |
| paint FXC 32 / FXC min16 | 80 / **94** | 117,056 / 120,896 | 10,405 / 10,839 | 2 / 707 | 0 / 0 | 2 / 156 |
| paint DXC 32 / DXC half | 84 / 84 | 109,092 / 110,192 | 9,689 / 9,433 | 2 / 656 | 0 / 0 | 2 / 111 |

1. **No packed math at all**, with either compiler. FP16 is only faster as `v_pk_*` (two halves per instruction); single
   `v_mul_f16`/`v_add_f16` run at the f32 rate. The translator's code works component by component through swizzles
   (`r5.zw = ...`, `.xxyy`), so the compiler finds no pairs to pack.
2. **The constants and inputs stay 32-bit** (`pc[]`, interpolators, fetch results): every mixed op becomes a
   conversion or a mixed-precision FMA (`v_fma_mix*`); 52-156 explicit conversions a shader.
3. **Xenos' multiply rule dominates the 16-bit code:** `Mul9` (0 x anything = 0) is two compares and a select per
   component; in the road shader the most common f16 op is `v_cmp_eq_f16` (74) ahead of `v_mul_f16` (46).
4. FXC's min16 build of the car paint needs **94 VGPRs instead of 80** (fewer waves in flight on 2 CUs): with (2)
   the likely cause of the measured slowdown (17.9 -> 19.7 ms).
So 16-bit needs more than a compiler switch: 16-bit constant copies, packing-friendly vector code from the
translator and plain multiplies where safe; none of it is measured to pay. **Side finding: DXC itself, 32-bit,
gives 7-13% fewer VALU instructions and 6-8% less code than FXC `/Od`** (road 3,464 -> 3,025, paint 10,405 ->
9,689; samples 236 -> 219). Not measured on a GPU: ReGPU has no DXC path (needs dxcompiler.dll + dxil.dll beside
the game, DXIL root signature check, its own shader cache), and FXC's own optimiser was measured slower before (L3).
**Built the same session (ReGPU patch 50 `regpu-dxc`, `REGPU_DXC=1`) and measured: 4K 4x races +2.2% (+1.3% at
equal draws), iGPU races -16.4%** (GPU +21%; every shader slower, also with `-Od`), 2 of 9 cached boots crashed in
AMD's driver. Off. The offline instruction counts (RDNA3 code from the dGPU's driver) did not predict the iGPU.
**Session 35: the cause was the vertex shaders.** RGA offline with the iGPU driver's own `amdxc64.dll` (`--offline
--amdxc ... -c gfx1036`) showed DXC vertex shaders at ~240 VGPRs vs FXC ~100: the wrapper's `float4 vq[3][16]`
(rectangle corners, indexed at run time) sat in scratch with FXC but in registers with DXC. Removed (ReGPU patch 51):
vertex shaders ~62 VGPRs with both; iGPU races FXC +10%, DXC +14.5% over old FXC (DXC now ahead), 4K DXC +2.5%.
The pixel-shader counts above held on the iGPU's compiler too (DXC slightly better).
The DXC driver crash (session 35): concurrent `ID3D12PipelineLibrary` loads/stores of DXIL pipelines; 5 of 16 cached boots
crashed unlocked, 0 of 16 with loads/stores serialised (ReGPU patch 52, default under DXC).

**Session 33 note (user asked about Intel HD 630 / Iris):** whether DXC alone beats FXC on Intel can't be said without
testing (no Intel GPU here): FXC's DXBC is translated by Intel's driver, DXC's DXIL is its native input but less
pre-optimised. The bigger reason for DXC there is this section's 16-bit math: Gen9 (HD 630) and Gen12 (Iris Xe) run
FP16 at twice the FP32 rate, which needs DXC (SM 6.2 native 16-bit types). Gen9's drivers are in legacy support (check
its shader-model level). Rough scale: HD 630 ~0.4 TFLOPS (like the 9800X3D's iGPU), Iris Xe ~1.7-2.2 TFLOPS. Fetch
specialisation (ReGPU patch 48: smaller code) should help Intel's small instruction caches as well. A tester's
launcher benchmark run would answer it.

**Question:** could an optional shader translation that does vertex shaders (and others) in 16-bit instead of
32-bit floats help lower-end hardware?

**Short answer:** possible as an opt-in for **pixel shaders only**, and only for values the translator can prove
don't need 32 bits. Vertex shaders in 16-bit would break the game. The likely gain is small next to lowering the
resolution with FSR, which the build already has. Read from ReGPU's translator at our pinned commit
(`thirdparty/ReGPU/src/gpu/hlsl.cpp`, `renderer.cpp`); nothing built or measured.

### What ReGPU does today
- Each Xenos shader is translated to HLSL and compiled with **FXC** (`d3dcompiler_47`) as **shader model 5.1**
  (`renderer.cpp` ~3367: `ps_5_1` / `vs_5_1`). Every guest register becomes a `float4 rN` (`hlsl.cpp` ~1215 for
  vertex shaders, ~1375 for pixel shaders).
- With FXC the only 16-bit option is **`min16float`**: a hint the driver may honour or ignore.
- Real 16-bit types (`float16_t`, `-enable-16bit-types`) need **DXC and shader model 6.2**. Moving ReGPU to DXC
  means DXIL output, a new shader cache and new compile times for every shader: a project of its own.

### Why vertex shaders can't go 16-bit
- **The vertex index travels in a float register:** `r0.x = float(vindex)` (`hlsl.cpp` ~1218), passed on to
  `VFetch(..., float index, ...)`. A 16-bit float holds whole numbers exactly only up to 2048; car models have tens
  of thousands of vertices, so fetches above 2048 would read the wrong vertices (exploded meshes).
- **Positions:** world/view positions on a track run to hundreds or thousands of metres; 16-bit keeps about
  3 significant digits, so geometry would jitter.
- **Constant indexing and loop counters** (`a0`, `aL`) are computed from floats in the translated code.
- Nearly everything in a vertex shader feeds the position, so even a careful version saves almost nothing there.

### Pixel shaders: possible, with exclusions
16-bit is usually fine for colour, lighting and blending math. Not for:
- texture coordinates on large textures (2048x2048 liveries need more than 11 bits of position within the texture);
- shadow-map depth comparisons (shadow acne);
- depth output (`SV_Depth`), kill and predicate comparisons, anything that feeds an index.

So the translator needs a small dataflow pass: mark every register that (transitively) feeds texture coordinates,
depth, `a0`/`aL`, predicates or kills as 32-bit, and declare the rest `min16float4`.

### What it would gain
- **NVIDIA** reports no minimum-precision support on desktop GPUs and runs `min16float` at 32-bit: a GTX
  1050/1650 or MX laptop chip gains nothing (and loses nothing).
- **AMD** (Vega, RDNA, incl. APUs such as the 780M) and **Intel** iGPUs (Gen 8 and later) can use it. Check at run
  time with `D3D12_FEATURE_D3D12_OPTIONS` → `MinPrecisionSupport`.
- **Only passes limited by shader math or register pressure gain.** Rough estimate from what other games report: a
  few percent to the low teens on such passes, nothing on passes limited by memory bandwidth or fill rate.
- **Proton / Steam Deck:** not known whether vkd3d-proton and the driver there use the hint.

### Better levers for low-end hardware (already in the build)
- Lower internal resolution with **FSR upscaling**: pixel cost drops roughly with the pixel count.
- **MSAA 1x**.
- The CPU side: on fast GPUs FM3 was bound by ReGPU's command processor (OPEN-ISSUES P); a slow 4-core CPU will
  likely hit that before shader math.

### If we build it
1. **Measure first:** on a low-end AMD or Intel GPU, profile a race (Radeon GPU Profiler or PIX) and check whether
   pixel-shader math is actually the limit.
2. **Opt-in switch in ReGPU** (game-neutral, per ReGPU's CLAUDE.md), e.g. `REGPU_HALF_PRECISION=ps`: pixel shaders
   only, with the dataflow pass above, active only when the GPU reports support.
3. **Separate shader cache:** the cache key (`ShaderCachePath`, `renderer.cpp` ~3313) must include the switch, or
   cached 32-bit and 16-bit shaders mix.
4. **Per-shader opt-out by hash**, and numeric screenshot comparisons as in session 8 (`tools/analysis/`):
   liveries, shadows, sun glare, reflections.
5. **Launcher option** ("Low-precision shaders") only if step 1 shows a gain.

## Music plays briefly, then not again for the session (session 18, 2026-11-09)
**Seen (user):** music plays for a very short while, if at all, and is not heard again for the rest of the session.
hl360 plays music normally, so the cause is in our build.

**Solved (session 18, 2026-11-10; user-confirmed in menus and races):** lead 2 was right, plus a second cause: the codec pool made the streamer's start loop give up, and the seek guard flushed the music codec between its one-packet buffers. Details: NOTES.md session log "music fixed". Lead 1 (APC) was not it. The rest of this section is the original study.

**Ruled out (code read):** the music-player stub (`XMPGetPlaybackController` in `src/kernel/imports_xam.cpp`
answers "title controls playback, not taken over": FM4's fix for menu music cutting in and out); the FM2 easter-egg
music mute (`DealerMutesMusic()` returns false in `src/hooks/common/diagnostics.cpp`); category volume
(`XAudioGetVoiceCategoryVolume` reports 1.0).

**Lead 1 (strongest): no APC support anywhere in our kernel.** hl360 (ReXGlue, from Xenia) runs completion
callbacks. Ours skips them and logs once:
- `NtReadFile with an APC routine is not supported` (`src/kernel/imports_io.cpp` ~373): if the music streamer
  reads each chunk with a completion callback, it never hears back after the first chunks.
- `NtSetTimerEx with an APC routine (...) is not supported` (`src/kernel/imports_ke.cpp` ~797): a periodic timer
  callback that never fires would stall it the same way.

**Check:** `Select-String -Path out\run\fm3.log, out\run\fm3.prev.log, out\logs\*.log -Pattern "with an APC routine"`.
A hit names the call; the fix is to queue the callback to the calling thread and run it at that thread's next
alertable wait (`KeDelayExecutionThread`, `KeWaitFor*`, `NtWaitFor*`, `NtSignalAndWaitForSingleObjectEx` with
`alertable` set), as Xenia does, with a log line per delivery.

**Lead 2: our XMA decoder drops the stream.** FM4's drop-ahead and seek-guard fixes (we carry both) restart the
decoder when the title clears a stream's input bits or a packet doesn't seem to follow; FM2 (which has neither)
found that music streams in packet pairs with a seek between them (`92420c5`). Live A/B while music is silent:
`Fm3 "switch FM3_NO_XMA_DROP_AHEAD 1"`, then `Fm3 "switch FM3_NO_XMA_SEEK_GUARD 1"`; watch the `xma: 5 s:` lines.
Also `set FM3_TRACE_READS=music` in `play.cmd` to see whether music-file reads continue or stop (assumes loose
`.xma` files under `Media\Audio\Music`, as `imports_io.cpp` expects; not checked for FM3).

## Local multiplayer / split screen (session 18, 2026-11-09)
Neither sibling port has it. **FM2** merges every controller into player 1 (`fcdb0f8`, `f332752`: a second pad
was a signed-out player 2, career locked) and states "FM2 has no split screen". **FM4** signs in one profile on the
controller that last pressed Start or A (`d90ae09`); our FM3 code is ported from it.

**Our state:** each XInput pad is its own guest user (`ReadPad`, `XInputIndex` in `src/kernel/imports_xam.cpp`),
so player 2's input reaches the game, but only one user is ever signed in (`IsSignedIn`). Never tested.

**First step:** start split screen with two pads and `FM3_TRACE_XAM=1`, to see whether FM3 accepts a signed-out
player 2 or needs a second signed-in profile (not known). Then the rendering side: two viewports per frame, a path
no ReGPU port has tested.

## Frame rate with AI cars: ~200 fps in races vs ~300 in time trial (session 18, 2026-11-09)
**Seen (user):** races with AI cars ~200 fps, time trial without AI ~300 fps (RX 7900 XTX, 1440p 4x MSAA, cap 360).
That is 5.0 vs 3.3 ms a frame: AI cars add ~1.7 ms. Sources: FH1R (`FH1-ReImagined/ForzaHorizon1-ReImagined`,
`docs/perf.md`, GPL-3: ideas only), PGR4-ReGPU, upstream ReGPU, the FM2/FM4 ports. Read only; nothing measured on FM3.

**What we already know (OPEN-ISSUES P):** FM3's frame rate near cars follows the draw count: ~1,900 draws alone,
3,200–3,600 with AI cars close (session 13); the game's render thread waits on ReGPU's command processor; at 1440p
4x MSAA the GPU was ~90% busy after the draw thread (session 14). 1.7 ms over ~1,500 extra draws is ~1.1 µs a draw.

**What the other ports found:**
- **FH1R: cars cost draws and nothing else** ("Steam Deck frame collapses", `cbb26d4`). Free roam 2,865–3,144
  draws; 8-car race pack 5,802 draws (+70–80%); each draw costs the same 1.7–1.8 µs whatever the scene; no
  per-car textures, pipelines, render targets or evictions. "There is no per-car overhead of its own to remove."
- **FH1R: the EDRAM tiles are the biggest cost.** FH1 draws its 4x MSAA scene in 3 tiles and the command
  processor replays the scene once per tile: tile passes were 56–60% of its busy time. Their one-pass scene
  (`scene_msaa=off`, a game hook) cut command-processor time 21%, GPU 13%, benchmark 119.5 → 137.4 fps (+15%).
- **PGR4: ReGPU's tile merge** (`d0204cd`): 3,270 of 8,100 draws a frame were the second tile's copies; dropping
  them took races ~63 → ~75 fps (+19%).
- Other cars also caused hitches in FH1R (new pipelines waited for at the frame end, `664d33a`; first readbacks of
  each car's 64x64 render targets, `bbddfee`); FH1R's AI/traffic cost on the CPU side is "the command processor
  (more draws) and the audio mixer (more cars)".

**The FM3 lead: our scene draws are recorded twice, AI cars included.** FM3 draws its 720p scene in two EDRAM
tiles (rows 0–511, 512–719). ReGPU has the tile merge (`renderer.cpp` `TileMerge`, on by default,
`REGPU_NO_TILE_MERGE=1` off), **but not with the draw thread** (`gpu.cpp` ~983: "Not with the draw thread yet:
merged there, the second tile's area came out unrendered"), and the draw thread is FM3's default since session 14.
PGR4's vendored ReGPU has the same restriction. So every scene draw of every AI car goes through the command
processor and draw thread twice. Never measured on FM3.

**Steps (ranked):**
1. **Find the bound** in a paused race with AI cars: 1440p 4x vs 1280x720 1x (`out/user/settings.ini`, back up
   first), `Fm3 "status"` fps and draws. If 720p is much faster, the GPU is the limit at 1440p, not draws.
2. **Does the tile merge engage without the draw thread?** `set FM3_NO_DRAW_THREAD=1` (temporary `play.cmd`
   line), grep the log for `tile merge: surface` (logged when a surface's tiles are learnt), compare race fps and
   draws with the default. Then live `Fm3 "switch REGPU_NO_TILE_MERGE 1"` for its share.
3. **Make the tile merge work with the draw thread** (a game-neutral ReGPU patch; PGR4 and upstream would
   gain too: report it). Likely the biggest single lever near AI cars (PGR4 +19%, FH1R's equivalent +15%).
4. **Per-draw cost cuts** from FH1R, as ReGPU patches (ideas, not code): reuse the previous draw's render-target
   setup when unchanged (−7.3–7.5% command-processor time per 1,000 draws, 158 → 165 fps); check an atomic flag
   before exchanging it (a locked `xchg` per draw was 3.6–3.9% of the command processor, `c1ad9cc`); descriptor
   and binding reuse (−7.4% per draw, 133.4 → 147.3 fps); skipping unchanged constant writes measured **worse**.
5. **Unmeasured switches already in our pin:** `REGPU_SUBMIT_DRAWS=512` (PGR4 FX 35.7 → 43.9 fps; FM2,
   GPU-bound, lost 4–17%; skipped on workers, unknown with the draw thread), `REGPU_CONSTANTS_IN_RING` /
   `Config::lowPerformance` (constants are FM3's biggest command-processor bucket; ~20% on an FX-8350, slower on
   fast CPUs), `REGPU_UPLOAD_STABLE_REUSE` (FH1 +1–5%; risk: a buffer one frame stale).
6. **Fewer AI-car draws** as a low-end option: FH1 gives only the two nearest other cars LOD0 (`f95b52c`). Find
   FM3's car LOD selection (OPEN-ISSUES L) and offer a lower-detail setting for AI cars. Costs detail, not accuracy.

Caveat: time trial differs from a race in more than AI cars (ghost car, field of cars at the start); compare the
same track and camera, paused, as in session 14.

## Performance on integrated GPUs and APUs (session 18, 2026-11-09)
Low-end machines are limited on both sides: a GPU with shared memory bandwidth, and a 4-core laptop CPU sharing
its power budget with that GPU. FH1R's per-draw command-processor cost on players' PCs: 1.5–1.6 µs (recent
desktops), 2.2–2.9 (Zen 3 / Comet Lake), 3.6–3.8 (4-core Zen 1/2), ~6 (Ryzen 7 7730U laptop).

**GPU side (ranked by expected gain):**
1. **Render scale + upscaler** (in ReGPU already: `Config::upscaler` FSR1/FSR3/DLSS, quality 1.5/1.7/2/3x per
   side, HUD at full resolution; FM3 wires it, launcher says "not yet tested on FM3"). FH1R's 540p scene: +44%
   GPU-bound (35 → 50 fps). Test FM3's menus (PGR4 dropped FSR1: menu panels drawn twice at two scales, `dd2f4dd`);
   FM4 forces MSAA off under FSR3/4 (`a09fc86`). Any upscaler turns the draw workers off (not the draw thread).
2. **MSAA 1x** (launcher). FH1R: no gain when CPU-bound, real gain when GPU-bound.
3. **iGPU defaults at first launch** (FM2 `0623b1f`: D3D12 UMA → 77% render scale + FSR1, sharpening 25; an
   Iris Xe report: 42 fps at 720p). Port the detection into our launcher.
4. **Texture budget:** PGR4's vendored ReGPU evicts unused textures past 1 GB (`REGPU_TEXTURE_BUDGET_MB`; without
   it PGR4 reached 280,000 textures and ran out of heap). Our pin has no limit; on shared-memory iGPUs this matters
   more. Unmeasured on FM3: log the texture count over a long session first.
5. **Small GPU-side items:** `REGPU_LEAN_FETCH` (FH1 GTX 970 20.2 → 21.7 fps, PGR4 +1 fps); 16-bit pixel shaders
   (section above, low priority).
6. **Submission size on UMA GPUs:** FH1R ends a submission every 1,000 draws on shared-memory GPUs (device lost
   6 of 46 starts without, 0 of 10 with: "a hint, not proof").

**CPU side:**
1. **Frame cap on iGPU machines:** an uncapped main loop takes the power budget the iGPU shares (FH1R #263:
   164 loops a second on 2.9 cores). Default the cap to 60 (or the display rate) when a UMA GPU is detected.
2. **Thread gating:** FM3 sets 3 draw workers and the draw thread with no core check (`src/gpu_host.cpp` ~165–186).
   PGR4 enables workers only with ≥6 hardware threads and measured the draw thread at −7 fps on an FX; FH1R's
   decoder/recorder split is on only with ≥6 cores (−11.4% on 4 cores in free roam). Measure on 4 cores; gate.
3. **Sleeping GPU waits:** the render thread spins in D3D's ring/fence wait (`sub_824B5048`). FM2 `480e94a`:
   render thread 100 → 36% of a core; FH1R: 86 → 45% and **+10% fps on a 4-core laptop** (no change on 8 cores).
   Needs ReGPU to `WakeByAddressAll` after its guest writes (never done in our pin) plus an FM3 hook.
4. **Present without waiting for the frame's replay** (FH1R `0414`): +15.3% uncapped on 4 cores, 0% when GPU-bound.
   Check whether ReGPU's present has an equivalent wait.
5. **Per-draw cuts** (previous section, step 4) help weak CPUs most.
6. **Shader/pipeline warm-up:** FM3 uses neither ReGPU's pipeline seed (`Host::pipelineSeed`) nor
   `REGPU_OPTIMIZE_SHADERS`; first-run hitches are worse on weak CPUs (PGR4 seeds 4,681 of 5,873 pipelines).
7. **Code generation:** x86-64-v3 for the recompiled code (FH1R: CPU −5%, fps unchanged); low priority.

**Memory (8 GB laptops):** FH1R found its XMA decoder pre-allocating 183 MB of codec contexts it mostly never used
(race RSS 1,204 → 1,037 MB after the fix); our decoder keeps a codec pool too (FM2 `c830cbc`: up to ~120 MB): check.

**Found in our code:** `src/settings.h` says its `Upscaler` numbers match ReGPU's, but our pinned ReGPU has no FSR 4
(`regpu.h`: Off, Fsr1, Fsr3, Dlss), so `upscaler=fsr4` in `settings.ini` passes an out-of-range value 4
(`gpu_host.cpp` ~55). The launcher doesn't offer FSR 4; only a hand edit hits it. Map it to Off or FSR3.

## Choosing the GPU in the launcher (session 18, 2026-11-09)
**Built in session 33:** launcher Graphics > Display "Graphics card" (settings.ini `gpu=`, ReGPU patch 47
`regpu-adapter-choice`, `REGPU_ADAPTER`); the user confirmed it. Notes below are the original study.
**Goal:** pick which GPU (dedicated card or integrated GPU/APU) the game renders on, from the launcher.

**Today:** ReGPU creates its device with `D3D12CreateDevice(nullptr, ...)` (`thirdparty/ReGPU/src/render/presenter.cpp`
~129): the default adapter, adapter 0 in DXGI's list. Neither FM3 nor ReGPU enumerates adapters or exports the
hybrid-laptop hints, and the launcher has no GPU code. On a laptop with Optimus or AMD switchable graphics the game
can end up on the integrated GPU. Windows' own per-app choice (Settings → Display → Graphics, stored under
`HKCU\Software\Microsoft\DirectX\UserGpuPreferences` as `GpuPreference=1;` power saving / `2;` high performance)
changes which adapter is the default.

**What the other ports did:**
- **FH1R** (`docs/rendering.md`, commit `3cf09e1`): a GTX 1050 + UHD 630 laptop rendered on the Intel GPU and lost
  the device at the intro. Their ReGPU plugin now takes the first adapter in DXGI's **high-performance order**,
  `REGPU_ADAPTER=<n>` picks another, and the log names the adapter in use. Their launcher lists the GPUs
  (`launcher/forza_launcher/gpu.py`: `Win32_VideoController` through PowerShell, `lspci`/sysfs on Linux) and passes
  the card chosen in Settings (`--gpu_vendor`: nvidia/amd/intel or a PCI id; fallback: most dedicated memory).
  They note a plugin DLL can't export `NvOptimusEnablement` for the exe; **we own `fm3.exe`, so we can.**
- **FM2** (`launcher/FM2Launcher/SystemCheck.cs`): the launcher calls `D3D12CreateDevice` itself through P/Invoke and
  asks `D3D12_FEATURE_ARCHITECTURE` whether the default GPU is UMA (integrated), to choose first-run iGPU defaults.
  The same approach lists every adapter (DXGI `EnumAdapters1` + `GetDesc1`) without a helper exe.

**Design (four parts):**
1. **ReGPU (game-neutral patch):** before `D3D12CreateDevice`, enumerate with `IDXGIFactory6::EnumAdapterByGpuPreference(
   DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE)` (falls back to `EnumAdapters1`), skip software adapters
   (`DXGI_ADAPTER_FLAG_SOFTWARE`, WARP), and choose by `REGPU_ADAPTER`: empty = first in high-performance order;
   `<n>` = index in that order; `vendor:device` (hex PCI ids) or a name substring = that card. Fall back to the first
   on no match, and log every adapter (name, vendor/device id, dedicated and shared memory, UMA) and the chosen one.
   Store the pipeline library per adapter (`pipelines-<vendor>-<device>.bin`): today one `pipelines.bin` is
   rejected by the other GPU's driver and rebuilt, so switching back and forth rebuilds every time. The DXBC shader
   cache (FXC output) is GPU-independent and can stay shared.
2. **fm3.exe:** export `NvOptimusEnablement = 1` and `AmdPowerXpressRequestHighPerformance = 1` (two
   `extern "C" __declspec(dllexport)` globals), so "Automatic" means the dedicated GPU on hybrid laptops even when
   the driver profile would pick the integrated one. An explicit `REGPU_ADAPTER` still overrides.
3. **Launcher:** a Graphics setting "GPU": *Automatic (fastest)* plus one entry per adapter, e.g.
   "AMD Radeon RX 7900 XTX (24 GB)", "AMD Radeon Graphics (integrated, shared memory)". Listed in C# with DXGI
   P/Invoke as FM2's `SystemCheck.cs` does (factory → `EnumAdapters1` → `GetDesc1`; UMA via
   `D3D12_FEATURE_ARCHITECTURE` on a device made on that adapter). Save it in `settings.ini` as
   `gpu=<vendor>:<device>` plus the name; **not the LUID, which changes at every boot**. Pass it as `REGPU_ADAPTER`
   (as `Install.cs` already passes `REGPU_NO_ANISO`). Grey out DLSS unless the chosen GPU is NVIDIA; choosing an
   integrated GPU can offer the iGPU defaults (RESEARCH "Performance on integrated GPUs and APUs").
4. **The log line** `gpu: ReGPU at WxH, msaa N` gains the adapter name, so A/B runs show which GPU ran.

**Caveats:**
- **Monitor on one GPU, game on the other:** on a desktop with the monitor on the card, rendering on the iGPU
  makes Windows copy each frame across to the display GPU (and the reverse). It works (flip-model swap chains are
  cross-adapter capable) but costs latency and bandwidth: show a note in the launcher. On hybrid laptops this is the
  normal path.
- **A GPU that disappears** (eGPU unplugged, driver reset) falls back to Automatic with a log line, not a crash.
- Windows' per-app setting stays as a fallback the user can also use; the launcher doesn't need to write that
  registry key.

**Effort:** small and contained: ~60 lines in ReGPU (adapter choice, log, per-adapter library name) as patch 19,
two exports in FM3, and a launcher setting with ~80 lines of DXGI P/Invoke. Testable on the user's PC
(7900 XTX + the Ryzen iGPU if the CPU has one enabled).

## Less RAM, VRAM and memory traffic for iGPUs/APUs (session 18, 2026-11-09)
**Why it matters:** an iGPU has no VRAM of its own. "VRAM" is a carve-out of system RAM (often 512 MB–2 GB) plus
shared system memory, and every texture read, render-target write and copy competes with the CPU for the same
dual-channel DDR4/DDR5 bandwidth (~50–100 GB/s, against ~960 GB/s on the user's 7900 XTX). So on an iGPU, **bytes
moved per frame** matter more than shader math. Read from ReGPU at our pin (`thirdparty/ReGPU/src/gpu/renderer.cpp`,
`texture.cpp`) plus the other ports; nothing measured on an iGPU.

### Where ReGPU spends memory and bandwidth today
- **Render targets at twice the console's size per pixel.** Every EDRAM colour surface is `R16G16B16A16_FLOAT`
  (`kColorFormat`, `renderer.cpp` ~319: 8 bytes a pixel, chosen so the 7e3 HDR format fits), and every depth surface
  `D32_FLOAT_S8X24_UINT` (8 bytes). The console's are 4 bytes each (8888 / 2_10_10_10 / 7e3 colour, D24S8 depth).
  Multiplied by host resolution² and host MSAA samples: at 1440p 4x MSAA one colour + depth pair is
  2560×1440×4×16 B ≈ 236 MB, and every write, blend and resolve moves those bytes. At 720p 1x it is ~15 MB.
- **Texture uploads go through four memory passes.** The CPU reads guest memory, untiles and writes the blocks into
  the frame's upload ring (`CopyTextureBlocks`), then the GPU reads the ring and writes a texture in a default heap
  (`CopyTextureRegion`, ~5240–5290). On a dedicated GPU the last write lands in VRAM; on an iGPU all four passes hit
  the same system RAM. DXT1/3/5, DXT5A and DXN stay block-compressed (BC1–BC5), which is good. **Small uncompressed
  formats are expanded to 4 bytes a texel on the CPU** (`DecodeTexel`: k_8, k_8_8, k_5_6_5, k_1_5_5_5, k_4_4_4_4 →
  RGBA8: 2–4x their size).
- **Upload rings: 3 × 128 MB** of upload heap (system memory), one per frame in flight (`kFrames = 3`), or
  **3 × 384 MB = 1.15 GB** when guest memory can't be mapped for the GPU (the copy path; ~2010). They grow on
  demand to 2 GB (`kRingMax`). `REGPU_RING_MB` / `Config::uploadRingMB` set the start size.
- **Guest memory mapped for the GPU** (zero-copy, `OpenExistingHeapFromFileMapping` / `...FromAddress`, ~1753–1791):
  vertex and index data are read in place. **On an iGPU this is the ideal path** (no copies). On a dedicated GPU the
  GPU reads them over PCIe each frame; FM2 still measured it faster than copying (211 vs 150 fps).
- **Change detection** samples guest textures with `ContentHash` (a 256-byte stride, not every byte), staggered over
  frames (`REGPU_TEXTURE_CHECK_STAGGER`, an FM3 default): already light.
- **No texture budget:** the texture cache (`textures`, `cubes`, `volumes`, `mipChains` maps) never evicts unused
  textures; PGR4's vendored ReGPU added a 1 GB budget after reaching 280,000 textures.
- **ReGPU never asks the OS for its memory budget** (`IDXGIAdapter3::QueryVideoMemoryInfo`), so nobody sees an iGPU
  running past its carve-out into shared memory (slower again, and the cause of FH1R's black textures and driver
  timeouts on small carve-outs, `bccb7fd`, `11496a5`).

### What the other ports did
- **FH1R** (`docs/perf.md` "Memory ... for 8 GB PCs", #640): XMA decoder pre-allocated 183 MB of codec contexts it
  mostly never used (race RSS 1,204 → 1,037 MB after the fix); no NVIDIA driver pipeline file (private bytes
  3.29 → 2.72 GB); render targets sized to the rows actually drawn (est. 250 MB) and a 192 MB texture cache
  (both unmeasured); on small carve-outs new textures go to system memory when the carve-out is nearly full
  (`bccb7fd`), and submissions end every 1,000 draws on UMA GPUs against driver timeouts (`11496a5`).
- **PGR4:** texture eviction past a budget (`REGPU_TEXTURE_BUDGET_MB`, default 1 GB, `REGPU_NO_TEXTURE_EVICT`).
- **FM2:** the vertex arena keeps large vertex buffers on the GPU when guest memory can't be mapped (GPU
  3.34–3.55 → 2.59–2.97 ms, `a6edeb7`), and detects changes by write-watching pages instead of hashing
  (`0c9a747`); the launcher's first-run iGPU defaults (77% scale + FSR1).

### Options, ranked (gain for iGPUs vs effort)
1. **Measure first (small, ReGPU):** log `QueryVideoMemoryInfo` (local and non-local: budget and usage) every
   ~10 s and at loads, the upload ring's peak (`g_ringPeak`) and the texture count. One run on an iGPU then shows
   whether FM3 overruns the carve-out and how big the ring really needs to be.
2. **Settings (no code, biggest effect):** render scale + FSR and MSAA 1x cut render-target bytes with the pixel
   and sample count (1440p 4x → 720p 1x is 16x fewer). These are the iGPU defaults to ship (section
   "Performance on integrated GPUs and APUs").
3. **Smaller upload rings on iGPUs (small):** the launcher sets `REGPU_RING_MB` (e.g. 32–64) when the GPU is UMA,
   once step 1 shows the real peak; the ring still grows if a frame needs more. Saves ~200–300 MB of RAM (more on
   the copy path).
4. **Texture budget with eviction (medium, port from PGR4):** keeps the carve-out from overflowing over long
   sessions. On UMA, set the budget from `QueryVideoMemoryInfo` instead of a fixed 1 GB.
5. **Native small formats (small–medium):** upload k_8 as `R8_UNORM`, k_8_8 as `R8G8_UNORM`, 565/1555/4444 as
   `B5G6R5`/`B5G5R5A1`/`B4G4R4A4_UNORM` with the component mapping done in the SRV (`Shader4ComponentMapping`)
   instead of expanding to RGBA8 on the CPU. 2–4x smaller and faster to upload for those textures. First count
   how many FM3 uses (a capture's texture list).
6. **Untile on the GPU (medium–large):** a compute shader reads the tiled texture straight from the mapped guest heap
   and writes the texture: two memory passes instead of four, and no CPU time per upload. Helps loads and streaming
   (hitches when new cars or track sections appear) more than steady fps. Xenia does it this way.
7. **Write textures in place on UMA (medium):** on `CacheCoherentUMA` GPUs (`D3D12_FEATURE_ARCHITECTURE`), place
   textures in a CPU-writable custom heap and write them directly (`WriteToSubresource`), skipping the ring copy.
   Driver support varies; keep the ring path as fallback.
8. **Half-size render targets where the console format allows (large, risky):** choose the host format per surface
   from the guest's (8888 → `R8G8B8A8_UNORM`, 2_10_10_10 → `R10G10B10A2_UNORM`; 7e3 → `R11G11B10_FLOAT` when
   alpha is unused, else 16F; D24S8 → `D24_UNORM_S8_UINT` on NVIDIA/Intel). Halves render-target bandwidth, but
   ReGPU uses one format everywhere because EDRAM is aliased (the same bytes read as another format by a later
   pass, depth read as 8888, resolves): every alias needs a conversion. Only after a GPU profile shows render
   targets as the bound.
9. **RAM (8 GB laptops):** check our XMA codec pool against FH1R's 183 MB finding (FM2's pool grew to ~120 MB,
   `c830cbc`); keep the pipeline library compacted (ReGPU does already); size render targets to the rows drawn
   (FH1R's idea).

**Status after session 43 (measured with `tools/analysis/memmap.py` and the `renderer memory:` line):** 1 done (the
memory line); 2 = the launcher's iGPU defaults; 3 superseded (the ring is 128 MB and grows; the duplicate "other place"
rings, 3 x 128 MB, are now made only when used); 4 done (`REGPU_TEXTURE_BUDGET_MB`, default 1 GB, launcher limit); 5 done
for k_8, FM3's only heavy small format (220 textures, 78 -> 20 MB); 6 checked, load time only (~0.5 GB of traffic per
track load); 7 built opt-in (`REGPU_UMA_TEXTURES`, slower on the AMD iGPU); 8 not worth it (FM2's 8-bit ceiling test:
no gain); 9 done (XMA spares capped on <= 12 GB PCs, ~8 MB a codec; pipeline library mapped from its file). iGPU 720p
Potato: ~0.85 GB less RAM in all. Patch `regpu-less-ram`.

Not worth it: replacing the zero-copy mapping (already ideal on UMA), finer change detection (already sampled
and staggered), 16-bit shader math for bandwidth (section above: it saves registers, not memory traffic).

## Ultrawide (21:9, 32:9) (session 18, 2026-11-09)
**Today:** the launcher already offers Aspect ratio *Auto / 16:9 / 21:9 (experimental) / 32:9 (experimental)*
(`Install.cs` `Aspects`), written as `aspect=` in `settings.ini`. `Settings::RenderSize` (`src/settings.cpp` ~140)
fits that aspect inside the resolution (bars for the rest) and never goes narrower than 16:9. **Never tested on
FM3** (no note in NOTES/OPEN-ISSUES).

**What ReGPU does at wide outputs (our pin, `renderer.cpp` ~60–90, ~286–302, ~9650):**
- Only passes at the game's full 1280-pixel pitch (`WidePass()`: the main view and its full-screen post) scale
  horizontally to the full output width; every other pass (reflection faces, shadow maps, reduced-size post)
  scales uniformly, so square targets stay square. FM3's scene tiles are 1280 wide, so the race view qualifies.
- **Hor+ in the vertex shader:** perspective geometry in a wide pass is narrowed (`vwide`) so the picture is not
  stretched; the view gains width at the sides. `REGPU_WIDE_FOV` (0–100, default 100) trades side view for a
  vertical zoom (0 = keep the 16:9 horizontal view and crop top/bottom).
- **2D is squeezed back into the middle 16:9** (`vwide[2]`; `REGPU_NO_HUD_SQUEEZE=1` stretches it with the view):
  the HUD and menus keep their shape.
- `regpu::SetGameWidescreen(true)`: a port that widens the game's own camera says so, and ReGPU then stops
  narrowing perspective geometry itself (only the `REGPU_WIDE_FOV` zoom remains).

**The missing piece in FM3: the game's frustum culling stays 16:9.** ReGPU widens the picture, but the game still
culls everything outside its 16:9 view, so objects at the sides are missing or pop in late. FM4's port lists this
as its ultrawide known issue (`TESTING.md`). **FM2 fixed it** (`6f2980b`, `src/hooks/camera_aspect.cpp`, ~50
lines): it found the camera's aspect setter (`stfs f1,268(r3)`, called every frame of a race with 16/9) with a
float scan (`FM2_SCAN_FLOAT`, the same tool FM3 already has as `FM3_SCAN_FLOAT` in `src/hooks/common/mem_scan.cpp`),
and the hook passes the wider aspect instead. Result: the game's projection and frustum culling cover the wider
view (3440x1440: 1,933 draws a frame with the hook against 1,852 without, same frame rate). Follow-ups:
- `555f54d`: the setter runs every frame in races and never in menus, so a recent call means "race on screen":
  menus stay 16:9 with black bars, races go wide.
- `f2e98ed`: also require last frame's depth-tested scenery, so loading/saving screens stay in menu mode.
- `f1f4b62`: the race's car diagram (a HUD element) kept whole inside the HUD's 16:9 area.
- Remaining in FM2: some side objects still pop in through other game-side visibility (not the main frustum).

**FH1R** (ReXGlue, ideas only): native ultrawide with proportional HUD placement (HUD anchored to the screen edges,
`67a9b7b`, `docs/graphics-menu.md`), off-screen reflection and bloom passes kept out of the wide scaling, a
correction for the cockpit instruments (`6b4c29e`), 1080-line ultrawide windows rendered at 1440 lines and
downsampled (`8432b90`), and a note that shadow cascades fitted to the 16:9 frustum cover less of a wider view
(`docs/graphics-detail.md`).

**Plan for FM3:**
1. **Test what works today, without an ultrawide monitor:** set Aspect 21:9 at 2560x1440 (the game draws
   2560x1097 with bars) and 32:9. Check a race (sides: missing objects, pop-in), the HUD, menus, the pre-race
   camera, cockpit view (instruments), rear-view mirror, sun flare position, shadows at the sides, photo mode and
   replays. Screenshots with the timer for each.
2. **Find FM3's camera aspect setter:** in a paused race, `set FM3_SCAN_FLOAT=3FE38E39,<frame>` (16/9 as a float)
   logs every guest address holding it; take the one inside the camera object, then find the function that
   stores it each frame (a breakpoint-free way: the scan at two frames, then the xex's `stfs` to that offset).
   Our `diagnostics.cpp` already reserves `g_cameraAspectWidened` for this hook.
3. **Hook it as FM2 did:** pass the wider aspect only in races (a recent setter call), call
   `regpu::SetGameWidescreen(true)` while widened, keep `REGPU_WIDE_FOV` as the side-view/zoom control, and an
   `FM3_NO_CAMERA_ASPECT=1` undo switch. Measure draws with and without (the sides now drawn).
4. **Menus:** pillarbox (FM2's choice) vs stretched backgrounds with a centred 16:9 layer; decide after step 1.
5. **Later:** HUD anchored to the edges (FH1R-style; needs per-element positions), shadow-cascade reach at the
   sides, cockpit instruments if step 1 shows them distorted, and a launcher FOV slider (`REGPU_WIDE_FOV`).

**Effort:** step 1 is a play test; steps 2–3 are about a session (one hook plus the scan); menus and HUD work after.

## Shaders: precompilation, decompilation, discovery tools and building (session 18, 2026-11-09)

### How ReGPU builds shaders today (our pin)
1. **Find the microcode:** from the command stream when a draw binds it; ahead of use by scanning guest memory for
   the shader objects a level load creates (`src/gpu/shader_scan.cpp`: the IM_LOAD_IMMEDIATE packets, header
   `0xC0nn2B00`, embedded in each object); and optionally from a list of every shader in the game's files
   (`Host::staticShaders`, compiled on first boot behind a boot screen).
2. **Translate** Xenos microcode to HLSL (`hlsl.cpp`; vertex shaders are keyed with their vertex-fetch fields
   masked, since the title patches fetch fields into copies at load).
3. **Compile** with FXC (`d3dcompiler_47`) to DXBC shader model 5.1, first with `D3DCOMPILE_SKIP_OPTIMIZATION`
   (fast; `renderer.cpp` ~3516) so the draw isn't held long, cached per shader in `Config::userDir`.
   `REGPU_OPTIMIZE_SHADERS` (+ `REGPU_OPTIMIZE_THREADS`) rebuilds them with `OPTIMIZATION_LEVEL1` in the
   background (~3311–3380). **FM3 has never measured it.** GPU drivers optimise DXBC again when they turn it into
   GPU code, so the gain is unknown (larger on weaker driver compilers, possibly Intel's).
4. **Pipelines** (shader pair + render state) through `CreateGraphicsPipelineState`, stored in the pipeline
   library (`pipelines.bin`, compacted, keyed by driver) and listed in `pipelines.manifest` (hashes and render
   state only, no game data). **Lookahead** (`gpu.cpp`, `REGPU_NO_LOOKAHEAD=1` off) walks the commands queued
   behind a draw that needs a new pipeline and builds the whole set together. FH1R adopted the idea and measured
   worst frames 518 → 134 ms on a cold cache (`docs/perf.md` "Pipelines built ahead of their draws").
5. Draws wait for their shaders by default (`REGPU_ASYNC_SHADERS`, `REGPU_ASYNC_PIPELINES` opt-in: skip instead).
   FM3-QUIRKS Q-shader notes hl360 needed `async_shader_compilation = false` for the same reason (skipped draws
   show as missing objects).
6. `Host::pipelineSeed`: a shipped pipeline list built once on first boot (those needing a run-time shader are
   built once it exists).

**FM3 uses neither `staticShaders` nor `pipelineSeed`** (`src/gpu_host.cpp`; session 7: "Not copied: boot screen,
static shader scan (`.fxobj`), pipeline seed"). So every shader and pipeline is first met in play: the
"first-time shader compile" stalls in the session-7 race load (up to 1.37 s) and spikes in the first race.

### What the other ports ship
- **FM4** (`src/static_shaders.cpp`, 247 lines): its shaders are in `.fxobj` effect files, loose under
  `Media/Shaders` and inside each track's `bin.zip` (LZX, zip method 21), 4-byte aligned without a packet header,
  plus a few dozen in the executable. A candidate counts as a shader when its control flow decodes cleanly (valid
  opcodes to an end flag, first exec address = control-flow length, exec ranges tiling the instruction slots).
  The list is saved so later boots skip the search. **FM3 already has the pieces it needs** (`src/zip.cpp`,
  `src/lzx.cpp`); FM3 is the same Turn 10 engine generation, so its data very likely uses `.fxobj` too (check).
- **PGR4** (`src/gpu/static_shaders.cpp`, `pipeline_seed.h`, `boot_screen.cpp`): static shaders plus a pipeline
  seed generated from **players' uploaded manifests** (`tools/pipeline_seed.py`: 6,529 pipelines from 658
  manifests, 220 vertex-shader variants); first-boot seed coverage 4,681 of 5,873 pipelines once vertex-shader
  variants were precompiled too (`58e81a2`).
- **FM2** (`da37c3c`): the 33 vertex shaders every player compiled during play come precompiled.
- **FH1R** (`docs/rendering.md`): first start compiles all 1,688 game shaders behind a boot screen, then the
  1,183 seed pipelines; later starts load them in ~20 s. On a 4-core i5-10300H: 488 s for shaders + 70 s for
  pipelines (~10 minutes), so show progress and make it a one-time cost.

**Don't ship compiled shaders.** DXBC/DXIL translated from the game's microcode is derived game data. The ports
compile on the player's machine and ship only manifests (hashes and render state).

### Discovery and decompilation tools
| Tool | What it does for us | Where |
|---|---|---|
| `tools/scanshaders.py` (ReGPU) | Finds shader objects in the game data offline (loose files and zips; IM_LOAD packets), writes JSON. Python's `zipfile` can't read LZX (method 21) zips: for those, FM4's C++ scanner. | `thirdparty/ReGPU/tools/` |
| `tools/xenos_dis.cpp` (ReGPU) | Xenos microcode disassembler | same |
| Debug server (`tools/fm3ctl.ps1`) | `capture` (each draw's vs/ps hashes, textures), `hlsl <hash> <file>` (the translated HLSL), live `ps`/`vs` edits | ours |
| `pipelines.manifest` | Every pipeline a session built (hashes + state): the raw material for a seed | `out/user` (ReGPU user dir) |
| **XenosRecomp** (hedge-dev, MIT) | Converts Xbox 360 shader binaries to HLSL offline, using the XDK shader container's **reflection data** (named constant registers), compiled with DXC to DXIL/SPIR-V. Built for Unleashed Recompiled's translation-layer renderer, "do not expect it to work out of the box". For us: **readable HLSL with named constants** to understand FM3's effects (if `.fxobj` holds those containers); not a runtime path for ReGPU (no EDRAM model, game-specific vertex fetch). | `github.com/hedge-dev/XenosRecomp` |
| Xenia (`--dump_shaders`, `xenia-gpu-shader-compiler`) | Dumps each shader's microcode, disassembly and its own translation; the standalone compiler turns a microcode file into disassembly/DXBC/SPIR-V. A second opinion when our translation looks wrong. | Xenia source (BSD) |
| RenderDoc 1.47 (installed) | D3D12 frame capture: pipeline state, DXBC disassembly, shader debugging of our translated shaders | local |
| PIX on Windows | Per-draw GPU timing and occupancy: which translated shaders cost the most | Microsoft |
| Radeon GPU Analyzer / Profiler | Compiles DXBC/HLSL offline to RDNA3 ISA with VGPR count and occupancy; RGP times a frame on the user's 7900 XTX | AMD GPUOpen |
| Intel GPA, NVIDIA Nsight Graphics | The same for Intel iGPUs and GeForce cards | vendors |
| `fxc /dumpbin`, `dxc -dumpbin` | Disassemble a cached DXBC/DXIL file | Windows SDK |

### Options for building shaders, ranked
1. **Port FM4's static shader scan** (`Host::staticShaders`) with a boot screen: first boot compiles every
   shader in the game files; no first-play compile stalls. First check FM3's data for `.fxobj` (or run
   `scanshaders.py` on the extracted game; LZX zips need the C++ path). Effort: about a session (FM4's 247 lines
   plus FM3 paths; the zip/LZX readers are already ported).
2. **Pipeline seed** (`Host::pipelineSeed`): collect `pipelines.manifest` from the user's play sessions (and any
   testers'), merge with a small script as PGR4's `tools/pipeline_seed.py` does, embed as a header. Precompile the
   vertex-shader variants the manifests name (PGR4 `58e81a2`). Effort: small once step 1 exists.
3. **Measure `REGPU_OPTIMIZE_SHADERS`** (GPU time on the 7900 XTX and, later, an iGPU): a free A/B.
4. **Profile translated shaders** with RGA/RGP: the heaviest pixel shaders by VGPRs and time point at translator
   improvements (and tell whether the 16-bit idea above would pay at all).
5. **DXC / shader model 6** instead of FXC (large): often faster compiles on big shaders, DXIL, 16-bit types and
   wave ops, but a new cache format and shipping `dxcompiler.dll` + `dxil.dll`. Not in any ReGPU branch yet
   (upstream `engine-optimisation` only adds `REGPU_OPTIMIZE_LEVEL` for FXC, untested).
6. **Emit DXBC/DXIL directly** from microcode, as Xenia's D3D12 backend does (no compiler, near-instant
   shaders): the fastest possible first boot, but a rewrite of the translator. Not recommended for this project.

## Midnight Club LA recomp (mcla-recomp): performance leads (session 25, 2026-11-11)
`RenanQueiroz/mcla-recomp` (GPL-3.0: **ideas only, no code taken**): Midnight Club: Los Angeles on the ReXGlue SDK
(Xenia-derived, D3D12 + Vulkan). Read through `gh api` (docs, `launcher/dev/*.md` engineering notes,
`patches/README.md`, `KNOWN-ISSUES.md`, dropped patches); nothing cloned or run. Their numbers: RTX 5080 + Ryzen 7
9800X3D unless noted, "3x" = 4K. Their Xenia-only wins (EDRAM buffer transfers between MSAA modes, shared-memory
uploads, direct resolve, Vulkan) don't apply to ReGPU and are left out.

### New for us, ranked for FM3
1. **One guest tile (an alternative to L10's tile merge).** RAGE drew the 720p 2x scene as two predicated tiles
   (1280x512 + 1280x208), like FM3. They hook the game's `BeginTiledRendering` after it computes the tile count and
   force one full-height tile, plus the surface check that rejects surfaces past EDRAM tile 0x800; their SDK needed a
   4,096-tile EDRAM (720p 2x colour 1,472 + depth 1,472 tiles > 2,048). Kept, default on: frames -9 to -11% (city),
   -15 to -20% (race) at 4K; -14% at native where their CP was the limit; CP CPU -28 to -35%; GPU -1 to -2.2 ms at 4K.
   With the game's MSAA off the game picks one tile itself (draws -30 to -39%). Pitfalls: without the bigger EDRAM
   colour wrapped into depth (garbage rows); the game's 8-slot tile-surface cache hangs on a ninth key; 4x passes
   need two tiles. Sources: `launcher/dev/single-tile-2026-10-16.md`, `single-tile-edram-2026-10-16.md`,
   `config/render_perf.toml`. **FM3:** 18% of the draw thread's draws are second-tile copies (session 25) and L10 is
   blocked by the rectangle tile clears; one guest tile removes the copies at the source. ReGPU's EDRAM addressing
   (12-bit bases) may already allow it. Cheapest first test: the game's own MSAA off (ReGPU's host MSAA is set
   separately) and see whether FM3 then draws one tile. Medium effort; lossless in intent. -> PERF-PLAN L36.
2. **Rectangle clears turned into real clears.** A qualifying rect-list "clear" draw (screen-space rectangle,
   always-pass depth/stencil replace, one fully written colour target, no blend, a pixel shader with no fetch/kill/
   depth out) becomes ClearRenderTargetView/ClearDepthStencilView; the value comes from running the VS/PS on the CPU
   (twice with unrelated registers 0 and 1: outputs must match); fp16 targets of 2_10_10_10_FLOAT clears need the
   exponent bias applied, depth exact in 20e4. Their gain (-13 to -32% at 4K) was mostly Xenia transfers. **FM3:** (a)
   the missing piece of L10 (a recognised clear with a known value can be applied to the later tiles' rows), (b) on
   AMD a real clear is a fast metadata clear, a full-surface quad writes every sample at 1440p 4x. Measure first:
   full-surface plain-rect draws per frame and their GPU time. -> L37.
3. **Windows 11 ignores `timeBeginPeriod(1)` while no window of the process is visible** (minimized, covered,
   display asleep): sleeps fall back to 15.6 ms. Fix: `SetProcessInformation(ProcessPowerThrottling,
   PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION)` first, logged (`KNOWN-ISSUES.md` "Timer resolution kept while
   the window is hidden"). **FM3:** our automated boots run minimized (`FM3_MINIMIZED=1`); only `audio.cpp` and the
   wheel code call `timeBeginPeriod`, nothing calls `SetProcessInformation`, and `TimeStampThread` sleeps 1 ms. Check
   whether minimized grid runs see 15.6 ms sleeps (ring wait mode 2 sleeps ~100 us); also EcoQoS on hybrid CPUs.
   Small, lossless. -> L38.
4. **Guest atomics without the interrupt lock.** XDK Interlocked helpers wrap `lwarx`/`stwcx.` in `mfmsr`/`mtmsrd`;
   the recompiler makes `mtmsrd` a global lock. A static check proved only loads/adds/compares/branches between the
   pairs, so the lock is dropped there (`launcher/dev/check_atomic_regions.py` verifies). Render thread CPU -6 to
   -12%, frame -0.3 to -0.7%. **FM3:** `out/ppc` has 1,832 `PPC_MSR_CHANGED` sites (per-CPU `Lock` in
   `src/kernel/thread.cpp`); profile t7/t3 for `PPCMsrChanged` first; little fps while ReGPU's draw thread is the
   limit. Small-medium (XenonRecomp patch + verifier). -> L39.
5. **Defaults by processor count, and a 4-core test method** (for L14/L11/V4). Count logical processors from the
   affinity mask (`hardware_concurrency` ignores job limits); at <=5 turn on sleeping waits etc. At 4: uncapped
   +17-21%, p99 27-30 -> 10-12 ms; at 6+ the same sleeps cost +0.4-1.7% frame time (for -30% CPU). Test masks 0x55
   (4 cores) **and** 0xF (2 cores + SMT): they behave differently; add busy processes to imitate a slow CPU. Keep
   rule: median <= +1%, p99 <= +3%. (`KNOWN-ISSUES.md`, `launcher/dev/small-cpu-2026-10-28.md`,
   `affinity-log-2026-10-29.md`.)
6. **Spin waits become sleeps only while a frame cap is set** (30/60/120: -46 to -53% CPU per frame, cap held, p99
   unchanged; uncapped as before). FM3: check with `tools/perf/threads.ps1` at a 60 cap which host/ReGPU threads
   still spin (the CP idle loop's `Sleep(0)`, waits). Laptops/power. Small. -> L40.
7. **Per-frame wait budget for new pipelines** (refines L32): no wait at submit; a draw whose pipeline is building
   waits at most 4 ms per frame in total, then is left out; never left out inside an occlusion query; an incomplete
   frame isn't presented (<=100 ms). Cold cache worst frame 326 -> 159 ms. FM3: compare with our seed's slow-shader
   wait; stutter only.
8. **Game render-phase markers** in the command stream (PM4 NOPs written by hooks on the game's phase loop,
   replayed with each tile) -> GPU time per game phase. A better basis for L26/V8 than splitting at resolves.
9. **VRAM:** host render targets unused for 60 s freed; at 90% of the DXGI budget a shorter idle time and halved
   cache limits; a "ballast" of committed 512 MB buffers at top residency priority to imitate a 2.6-3.2 GB card on a
   big GPU (free roam 12 -> 171-196 fps at 3.2 GB). Extends L17; the ballast is a cheap low-VRAM test on the 7900 XTX.
10. **Resolve shader: all sample loads first, skip the second sample's conversion when its raw bits equal the
    first's** (exact): 2-CU Radeon iGPU resolves 8.4 -> 5.7 ms (frame -6 to -8.5%), noise on the 5080. iGPU only.
11. **Pipeline preload threads:** their SDK's preload never started its extra threads (a count compared with
    itself) and returned before the last ones finished (fixed: 1.07x). Check our seed build uses all cores and
    waits for all; re-prepare pipelines when the driver version changes.
12. **Per-draw atomics and out-of-module calls on the hot thread** (counters batched per frame -0.8% per draw; an
    out-of-DLL `bit_scan_forward` was 2.5% of their thread). FM3: our draw thread still has an `atomic++` per draw
    (1.3% in the session 25 profile).
13. **Hot pages** (a page faulting N times in T stops being write-protected): faults 12,000 -> 200/s, CP -20%. Our
    vertex arena's `changing` handling is the same idea; only if a counter shows many `VirtualProtect` calls.

### Negative results touching our list
- L8: keeping bindings for fetch constants rewritten unchanged -0.4% (dropped), like our -2.4% PS-constant reuse;
  also no gain: specialised system-constant updates, sampler prefetch, reused texture-request queues.
- L25 (MXCSR): 16.6% fewer mode switches, no gain; the upper bound (no `ldmxcsr` at all) left frame time unchanged.
- L14: sleeping waits cost 0.4-2.4% on 6+ logical processors and win big at 4; decide per core count and per cap.
- L13: their D3D12 split every 1,000 draws gained 7.1% of CP time, but never while an occlusion query is open or
  pipelines build (our pieces lost 10%: those exceptions may be why).
- V8: far shadows every 2nd frame flickered in motion (removed); env map every 4th frame kept (~1 ms on an iGPU).
- V4/iGPU: memory placement changes moved < 5%; copies and barriers were 37-46% of their iGPU frame.
- Test method: compare only adjacent off-on-on-off runs (their iGPU had "slow hours" up to 1.4x); figures of merit =
  CPU time per frame of the limiting thread and time per draw on it.

## Project Forza Plus 3 as an option (session 29, 2026-11-12)
Cloud session, no game files or mod zip available: from the repo's notes (FM3-QUIRKS Q9-Q14 and §9, written from
hl360), hl360's public README, and the community guides listed at the end. Nothing is built yet.

### What the mod is
- **Project Forza Plus 3** (by Gas-and-Games, distributed as zips on Google Drive via r/ProjectForzaPlus):
  `Project Forza Plus 3 v1.2.zip` (+ `v1.2 Update.zip`); hl360 already mentions a **v1.3** zip. Car stats/physics
  rebalance (`Media/Physics/PI.xml`, tyre physics, X class), career changes, all Disc 2 content and 14 more DLC packs
  (114 cars). It was made for Xenia.
- Layout of the zip: `Main Game Changes/` (`default.xex` + `Media/...` overriding the disc), `Disc 2 and DLCs/00000002/`
  (**18 pre-extracted content packages**, ~9.2 GB, which replace the UC's 8 because "using my versions of the DLC is
  necessary for the changes to be applied"), `Game Mode DBs/<Mode> Mode/gamedb.slt` (+ `DLC DBs/*`, files overlaid onto
  the DLC pack folders for the non-Normal modes), and a Xenia config `.toml`.
- **Career modes** = which `Media/DB/gamedb.slt` is used: **Normal** (all events/cars unlocked, no reward cars, AI braking
  and cornering stronger), **Hard** (start in F class, one class per 5 levels, events 50% longer, half earnings),
  **Sandbox** (everything costs 1 credit), **Vanilla** (stock career, car stats kept); hl360 also offers "harder AI"
  (more DB variants) and an FOV option (`Media/Camera/CameraSettings.ini`, `<Cam>\FOV\FOV0..2`).
- Known mod issues (its own list): the GameStop Evo X pre-order car has broken panels and an **endless load** (never
  pick it), wheel thumbnails missing, buy-menu stats off.

### Which xex: the mod's `default.xex` is not needed
- hl360 ships PFP3 support and **ignores the mod's xex** (its README: "the original 2009 edition, not used by the port").
  A Linux/Xenia guide instead says it is built on the **UC xex** (MD5 `f0873d4e3c1dfc36d77bc92e174f37dc`; non-UC retail
  `d3282839…`). These disagree. Either way, all the mod's content is in data, and a static recompilation can only run our
  xex anyway. **First local check:** MD5 of our `game/default.xex` vs `f0873d4e…`; if the mod's xex is UC-based, dump both
  with `build/tools/xexdump` and diff the images. Expect only the protected-file table (Q9) or a hash-check bypass; any
  **code** difference has to become a hook in `src/hooks/` (we can't load another xex).

### What our build already has
| Need | State |
|---|---|
| Overriding disc files | **Partly.** Loose-file mods `<user>/mods/<mod>/game/<path>` (`imports_io.cpp`) and zip-member mods `<mod>/game/<zip path>/<member>` (`zip_overlay.cpp`). **Gap 1:** a whole `.zip` in a mod is never used (a `.zip` path goes to `ZipOverlay`, which only takes members; the loose check is the `else` branch). PFP3's `Media` probably replaces whole zips, so either unpack its zips into member folders at install time (they become zip overlays; only changed members count) or check the loose replacement first for zips. **Gap 2:** mods cover `game:` only, not DLC files (`\Device\Dlc`), which the non-Normal modes' `DLC DBs` need. |
| DLC packages | Runtime mounts `<user>/dlc/<pkg>` folders that have a `<pkg>.license` (written last) and `<pkg>.title` (`imports_xam.cpp`). PFP3's packages are already extracted, so install = copy/hard-link plus those two files (title from the package's `Headers/…` file or the folder name). |
| Licence mask (Q12) | `FM3_DLC_LICENSE_MASK=<hex>` override exists, default = each package's `.license` (Disc 2: 0). **PFP3 needs all bits**: FM3 runs `Media/LicenseMasks/<bit>.sql` per granted bit to make the mod's DLC cars appear. Write `FFFFFFFF` into the PFP3 packages' `.license` files. This is the same DB-patch system as crash C1's lead, so expect C1 to behave differently with PFP3. |
| Header check (Q13), name cut (Q14) | Done (session 17). |
| Protected-file re-signing (Q9) | **Missing: the main blocker.** The table at `0x82CF0000` (block size 0x8000, count, {offset,size}, then name + SHA-1 per 0x8000 block) covers 27 files incl. `gamedb.slt`, `PhysicsSettings.ini`, `CameraSettings.ini`; any changed one = disc read error. Port hl360's `file_signatures.cpp` idea into `src/loader.cpp` after the sections are copied: for each entry resolve the file **through the VFS with the mod overlay**, re-hash, rewrite in guest memory. No-op for the stock game. Also unblocks our own `mods/` (e.g. FOV or physics edits). |
| Long paths (Q10) | hl360 needs a user root of ≤53 chars for v1.3's deepest file. Our host paths are plain (`StripPrefix` removes `\\?\`) and `fm3.exe` has no `longPathAware` manifest. Either add `longPathAware` to the exe manifest (+ the Windows LongPathsEnabled setting) or `\\?\`-prefix in `VfsResolve`, or have the launcher refuse long user folders like hl360. |
| Shader scan / pipeline seed | `static_shaders.cpp` scans `<user>/dlc/*` with `.license`, so PFP3's packs are scanned if installed there; a mod overlay's `.fxobj` aren't. PFP3's new cars will add pipelines: run `tools/tour.ps1` on a PFP3 install and merge the manifest. |

### Proposed design (each step can be tested alone)
1. **Q9 re-signing** in `loader.cpp` (with `FM3_NO_RESIGN=1` off): read the table, hash through `VfsResolve`, log `resign: N of 27 files changed`. Test: stock game = 0 changed; a loose-mod `CameraSettings.ini` FOV edit loads without the disc error.
2. **Mod overlay fixes:** whole-zip replacement (or unpack at install), and `\Device\Dlc\<pkg>\...` overrides from `<mod>/dlc/<pkg>/<path>`. Also: `ModFiles()` walks *every* mod folder recursively on each zip open, so keep PFP3's 9 GB of DLC **out of `mods/`**.
3. **Separate DLC root:** `DlcDir()` = `<user>/dlc` normally, `<user>/dlc-pfp3` with the mod on (setting `mod=pfp3` in `settings.ini`, env `FM3_DLC_DIR`). UC's 8 packages stay untouched; hl360 instead backs them up and swaps.
4. **Launcher "Project Forza Plus 3" tile** (like Disc 2): pick the player's own zip(s) (never bundled or downloaded by us: no licence known), check the layout, extract `Media` to `<user>/mods/pfp3/game/Media`, DLC to `<user>/dlc-pfp3` with `.license` = FFFFFFFF and `.title`; skip `default.xex` and the Xenia toml; apply the Update zip on top; on/off switch (folder `_pfp3` = off, DLC root swap) and remove. Options: career mode dropdown (copies `Game Mode DBs/<mode>/gamedb.slt` into a small `mods/pfp3-mode/` that sorts after `pfp3`, plus its `DLC DBs` under `mods/pfp3-mode/dlc/`), FOV, "harder AI".
5. **Saves:** a career made on one DB doesn't fit another (unlocks, credits, prices). Use a **separate profile** for PFP3 (or a separate user folder), back up `out/user` saves on the first PFP3 boot, and warn when the mode changes on a profile that has progress.

### Our own code that assumes the stock game
- `src/hooks/ai_drivers.cpp` (C1 workaround) queries `AIPlayers` (`DriverTypeID`, `isUsed`, `Name`): check the PFP3 DBs keep those columns.
- `grid_test.cpp` and `quick_race` press A along the stock career route to CrownJewel; PFP3's Normal/Hard careers change the menus, so the test grid route is stock-only (or needs a PFP3 route).
- Pipeline seed, static shader list, `tools/tour.ps1` stops: built from stock content.
- Perf results and frozen-grid A/Bs: keep on the stock game.

### First steps on the user's PC
1. Put the PFP3 zip(s) in the project root (gitignored like the ISOs) and list them: actual layout, whether `Media` holds whole zips, the DLC folder names, headers.
2. MD5 of `game/default.xex` vs the guide's `f0873d4e…`; xex image diff if they match.
3. Read hl360's PFP3 installer locally (`reference/.../hl360-forza3`, its launcher's "plus" tab and `file_signatures.cpp`); read only, don't run it.
4. Then build steps 1–5 in order; the user tests a PFP3 career race and the DLC car count.

Sources: hl360-forza3 README (github.com/0herculabs/hl360-forza3); akitaonrails/distrobox-gaming `docs/project-forza.md`
(PFP3 v1.2 layout, modes, xex MD5s, known issues); DustinEdenYT's Xenia setup gist (PFP2/PFP4 layout, no FM3);
r/ProjectForzaPlus threads (Xenia DLC count problems, PAL/NTSC DLC questions).

## Ray tracing and screen-space effects (session 29, 2026-11-12)
User question ("far fetched, but could we do real-time ray tracing?"). Cloud session, no code, nothing measured.

### Why not full ray tracing / path tracing
- ReGPU translates Xenos command streams into D3D12 draws. It has no scene: no object list, materials, lights or
  matrices, only vertex buffers, shader microcode and constants. FM3's shaders (custom, no fixed function) turn those
  into clip-space positions and colours.
- RTX Remix-style rebuilding works for DX8/9 fixed-function games because the API names lights, materials and
  transforms. For FM3 every draw's role would have to be guessed.
- Shading a ray hit needs the hit surface's colour, i.e. running the game's own pixel shader at the hit point with the
  right constants and textures. A research project, not a feature.

### What is realistic, easiest first (all opt-in, launcher switch, picture stays stock by default)
1. **Screen-space effects (no ray tracing):** ambient occlusion (GTAO/CACAO) and screen-space reflections on road and
   paint. Inputs: the scene's depth buffer, normals reconstructed from depth (FM3 is forward-rendered: no normal
   buffer), the projection. Most visible gain per cost; fits "lighter than FM4". **Check locally:** whether our
   FidelityFX SDK 2.1 (`thirdparty/fidelityfx`) still ships CACAO/SSSR (FidelityFX 1.x had them) or they need porting.
2. **Ray-traced shadows / AO (DXR 1.1 inline ray queries):** occlusion only, no hit shading. Geometry: capture each
   draw's vertex-shader output positions (a stream-out / compute pass over the translated vertex shader), map clip space
   back to view space with the inverse projection, build BLAS per draw per frame (or refit for static track draws;
   ~1,000-2,000 draws per frame) and a TLAS. One ray-query pass after the main scene, before the HUD. Needs the sun
   direction (shader constants of the shadow pass). FM3 draws 720p in two EDRAM tiles: capture once per frame, not per
   tile (one-tile mode, L36, simplifies this). Exclude alpha-tested foliage/fences or handle any-hit alpha.
3. **Ray-traced reflections:** the hit needs a colour; possible with a simplified per-draw colour (one texture sample
   or a captured average). Would likely look worse than FM3's own cube-map reflections: low priority.
4. **Path tracing / RT global illumination:** no.

### Prerequisites (shared with other studies)
- **FM3's camera view and projection matrices**: the same reverse-engineering as VR, telemetry and ultrawide (see those
  sections); find them in the scene pass's vertex-shader constants.
- **The scene/HUD boundary**: ReGPU already finds it for scene-only upscaling (Upscalers section); effects slot in there.
- **Draw classification** for exclusions (sky, glass, particles, HUD in the scene, mirror scene): capture-based lists of
  shader hashes, as in the alpha-test and car-material work.

### Cost
- The user's RX 7900 XTX (RDNA3) is weaker at ray tracing than NVIDIA cards; at 1440p 4x MSAA the game is already
  GPU-bound (~180-300 fps), so ray-traced shadows would take a clear share. Screen-space AO/SSR at half resolution is
  cheap. MSAA: run the effects on the resolved (or sample-0) depth.

### Suggested order
Screen-space AO + reflections as opt-in switches, getting the camera matrices on the way; if they look good, ray-traced
shadows on the same groundwork.

## Vendor-specific speed-ups: AMD, NVIDIA, Intel (session 29, 2026-11-12)
User question; cloud session, ReGPU's submodule not checked out here, so how ReGPU creates its resources and barriers
is **not verified**: every AMD point below is a measurement to make, not a known win. As far as we know none of this has
been tried in an Xbox 360 recomp (FM2, FM4, FH1R, MCLA, Unleashed): **write the results up so the sibling ports can
reuse them** (method, numbers, the ReGPU patch). PERF-PLAN rows L45-L50.

### Why AMD first
The user's RX 7900 XTX is GPU-bound at 1440p 4x MSAA (~96% busy on the grid), and FM3 moves a lot of render-target data
(EDRAM emulation, two tiles, many resolves and copies). RDNA keeps colour (DCC, and FMask for MSAA) and depth (HTILE)
compressed; some barriers, copies and resource flags force a **decompress** or disable compression, which costs bandwidth
every frame. That is the most likely vendor-specific loss in a translated renderer, and it is invisible in RGA (L6).

### AMD (testable on the user's PC)
1. **Radeon GPU Profiler (RGP) capture** of the frozen test grid (`FM3_GRID_TEST=1`, 1440p 4x, perf log off). Read:
   the barrier list (any "DCC decompress", "FMask decompress", "depth decompress", "fast clear eliminate"), wave
   occupancy per pass, cache hit rates, idle gaps between passes. Start the game with Radeon Developer Panel attached
   (RGP needs the developer-mode driver path; read the tool's docs first). One session, no code. Decides 2-4.
2. **Keep compression:** no `ALLOW_UNORDERED_ACCESS` on render targets/depth that never take a UAV; barrier states that
   don't need a decompress (e.g. copy source states, typeless aliasing); fast clears left as fast clears; **enhanced
   barriers** (Agility SDK) for finer layouts. Pixel-diff the grid after each change (a missing barrier = corruption).
3. **GPU upload heaps** (`D3D12_HEAP_TYPE_GPU_UPLOAD`, Agility SDK 1.614+, check `GPUUploadHeapSupported`): with
   resizable BAR / Smart Access Memory the CPU writes constants, the vertex arena (`regpu-vertex-arena`) and texture
   uploads straight into VRAM, skipping a copy. Vendor-neutral, but only with ReBAR on (check the user's BIOS setting).
   Write-only from the CPU (uncached reads are very slow). Helps CPU-bound and copy-queue time more than GPU-bound fps.
   **Session 29 follow-up (user: ReBAR gives 20-30% in the latest Forza):** that gain comes from a modern engine streaming
   large assets and per-frame data; FM3's uploads are smaller. But our own data says placement matters on the GPU side:
   S18's `REGPU_CONSTANTS_IN_RING` (shaders reading per-draw constants from the upload ring in system memory) cost
   **-21%**. Test plan: (a) log `D3D12_FEATURE_DATA_D3D12_OPTIONS16.GPUUploadHeapSupported` and whether ReBAR is on
   (GPU-Z or Adrenalin); (b) put that ring in a `GPU_UPLOAD` heap and A/B `REGPU_CONSTANTS_IN_RING` live again (it's a live
   switch); (c) if it wins, move the default path's upload buffers there too and measure the copies saved. Check that
   ReGPU builds with an Agility SDK new enough (1.614+) and that Windows has it (GPU upload heaps need a recent Windows 11).
4. **Wave size** of ReGPU's compute passes (untiling, resolves, format conversions): RDNA runs wave32 or wave64 and one
   can be clearly faster; `[WaveSize(N)]` needs SM 6.6, i.e. **DXC instead of FXC**. That move also gives wave
   intrinsics and real 16-bit types (PERF-PLAN I7), so it serves several items.
5. **Async compute:** those compute passes on a compute queue overlapping graphics; RDNA benefits most. Needs fences
   per pass to keep EDRAM/resolve order.
6. **AMD Fluid Motion Frames 2** (driver frame generation, no code): check it engages with our window/swapchain mode.
7. Already studied: FSR 4 upscaling (RESEARCH "Upscalers", the biggest fps lever if rendering below 1440p is
   acceptable), Anti-Lag 2 (RESEARCH "Input latency": latency, not fps). AGS (AMD GPU Services): useful to detect the
   GPU generation and driver for per-architecture defaults; its shader intrinsics add little for translated shaders.

### NVIDIA
Mostly features, not speed: DLSS/DLAA (code in ReGPU, needs the SDK and a build switch), Reflex (latency), the driver's
Smooth Motion frame generation. NVAPI shader extensions add little to translated shaders; Shader Execution Reordering
only helps ray tracing. Upload heaps and enhanced barriers help here too. Needs an NVIDIA tester.

### Intel Arc
XeSS (one file, RESEARCH "Upscalers"), XeLL (latency). Arc depends heavily on resizable BAR (upload heaps, item 3) and
is slower on some D3D12 patterns (e.g. ExecuteIndirect, many small barriers); weak driver compiler, so
`REGPU_OPTIMIZE_SHADERS` (L3) matters more there. Needs an Arc tester.

### Order
L45 RGP capture -> L46 (decompress barriers/flags) or L47 (upload heaps), by what it shows -> L50 AFMF 2 as a 5-minute
check -> FSR 4 if the user wants upscaling. DXC (L48 + I7) as one larger step later. Results go into PERF-RESULTS.md
with the method, for the other recomps.

## Linux, Proton and the Steam Deck (session 29, 2026-11-12)
User question; cloud session, nothing run. ReGPU isn't checked out here, so its Vulkan support is unknown (assume D3D12 only).

### How it would run
`fm3.exe` is Windows x64 + D3D12, so **Proton**: Wine for the system calls, **vkd3d-proton** for D3D12 -> Vulkan, Mesa
**RADV** as the driver on all three AMD machines. A native Linux build is large (the runtime is Win32 throughout: events,
`VirtualAlloc`/`VirtualProtect`, write watch, Win32 threads, file I/O; plus a Vulkan renderer). Unleashed Recompiled ships
natively on Linux, but its renderer has a Vulkan backend from the start.

### The user's test machines (all can dual boot)
| Machine | GPU / CPU | What it's good for |
|---|---|---|
| Main PC | RX 7900 XTX (RDNA3, 24 GB), Windows 11 + Linux | Proton correctness, Windows vs Proton on the reference machine, RGP on both (Linux: RADV's RGP captures, `MESA_VK_TRACE=rgp`) |
| Second PC | Ryzen 5 5600 (6C/12T) + RX 6650 XT (RDNA2, 8 GB, **PCIe 4.0 x8**) | Mid-range defaults, RDNA2 shader items (I7 fp16, V2 VRS) on a desktop, 8 GB VRAM items (L17-L22); the x8 link makes it the most sensitive to upload placement (L47 ReBAR) |
| **Steam Deck OLED** | Van Gogh APU: 4 Zen 2 cores/8 threads, RDNA2 8 CUs, 16 GB LPDDR5 shared; 1280x800 at up to 90 Hz; SteamOS + Windows 11 on an SD card | The Deck preset, power/battery, UMA items (L21), Windows vs SteamOS on the same APU. Windows runs from the SD card: compare fps and frame times, not load times |

### Under Proton (Linux desktop and Deck)
1. **Launcher:** WebView2 runs badly under Wine. Either run `fm3.exe` directly (non-Steam game, `settings.ini` written
   by hand or by a small script, Steam launch options for env vars), or build the launcher natively: Photino uses
   WebKitGTK on Linux and .NET 9 runs there; port its Windows-only parts (process start, paths, ISO/registry bits).
   `play.cmd` and the PowerShell tools need `.sh`/`pwsh` equivalents; the debug server (TCP 7341) works under Wine.
2. **Detect Wine** (ntdll exports `wine_get_version`) and use per-platform defaults (PERF-PLAN L51), each re-measured:
   - **Vertex arena** (`regpu-vertex-arena`, `src/memory.cpp` write watch + `VirtualProtect`): Wine emulates write watch
     with page faults (mprotect + signal handler), which may make it a loss there.
   - **Sleeps:** `FM3_RING_WAIT` (~100 us sleeps), L40 CP idle sleep, Present waits: Wine's timers and `NtDelayExecution`
     behave differently from Windows; spin vs sleep may flip.
   - **Threads:** draw workers and other counts tuned for many cores; the Deck has 4C/8T (L14 core gating).
   - Proton's fsync/ntsync covers the heavy guest sync-object use; check that the Proton version in use has it.
3. **Shaders:** vkd3d-proton converts our DXBC (FXC) to SPIR-V and RADV compiles that, so every shader compiles twice.
   Our first-boot compile + pipeline seed still help (vkd3d-proton keeps its own pipeline cache in the prefix). Steam's
   Fossilize pre-caching doesn't cover non-Steam games, so the first-boot warm-up matters more here.
4. **Frame pacing:** on the Deck, gamescope's limiter and refresh (40/45/60/90) instead of our cap; gamescope's FSR 1
   as a system-level upscaler. On desktop Linux, MangoHud for fps/frame times (and power on the Deck).
5. **Input/audio:** Steam Input presents the Deck's controls as XInput (our SDL3/XInput path); audio through Wine's
   stack: check for cut-outs (OPEN-ISSUES G) separately from Windows.

### Steam Deck preset (PERF-PLAN L52)
1x scale (720p is close to the panel), MSAA 2x like the console, cap 40/45/60 (90 on the OLED if it holds), worker
counts for 4C/8T. The panel is 16:10: letterbox the 16:9 picture or fill it with the aspect hook (RESEARCH "Ultrawide").
Existing items that suit the Deck: V4 iGPU defaults, L21 writing textures in place on shared memory, I7 16-bit shaders
(RDNA2 runs packed fp16 at double rate), V2 half-rate shading (RDNA2 has VRS tier 2; vkd3d-proton maps it to
`VK_KHR_fragment_shading_rate`), L40 and ring-wait sleeps for battery (measure watts, not only fps).

### Order
1. Run it under Proton as it is on the main PC's Linux (log first: `failed to compile`, missing features, crashes),
   then the Deck. Proton logs: `PROTON_LOG=1`; vkd3d-proton: `VKD3D_DEBUG=warn`.
2. L53 same-hardware Windows vs Proton fps on the frozen test grid (`grid_test=1`), all three machines.
3. L51 Wine detection + per-platform defaults from those A/Bs.
4. L52 Deck preset; then I7/V2/L21 on the Deck and the 6650 XT.
5. Native Linux launcher when the game side holds.
Claude sessions run on the Windows PC: Linux/Deck runs are the user's for now (or a Claude Code session on that Linux
install with the repo checked out).

## TAAU (TAA upscaling) (session 39, 2026-11-16)
The user asked whether TAAU can be added. Research only, no code. Read from our ReGPU (`renderer.cpp`: `TemporalInit`,
`BeginTemporalFrame`, `TemporalEvaluate`, `TaaScene`, `EvaluateTemporal`; `postaa.hlsl` `TaaMain`).

**What TAAU is:** the scene is drawn at a lower resolution with a different sub-pixel jitter each frame; one pass
reprojects last frame's *output-resolution* history with motion vectors, clips it against the new frame's
neighbourhood and blends the new samples in at their jittered positions. Over a few frames the history gathers more
detail than one low-res frame holds. FSR 2/3, DLSS and XeSS are the same idea with better heuristics (FSR 3) or a
network (DLSS, FSR 4, XeSS); UE4's "TAAU" is the plain hand-written kind.

**What we already have (all of it built for FSR 3/DLSS and reused by TAA in session 36):**
- jitter: Halton(2,3) per frame, applied in the vertex shaders to the main view (`vjitter`), sized to the render
  resolution (`g_upscale.jitterPx/jitterNdc`, `REGPU_NO_JITTER`);
- motion vectors: a second render target in the scene draws from this and last frame's vertex constants (flat motion
  tables, session 36), in an output-size RG16F target (the render-size part used);
- scene depth copied per tile (`CopySceneDepth`, R32);
- the scene phase: the scene drawn at `g_sceneScale`, upscaled where its full-screen resolve ends, post-processing and
  HUD at full size; history reset after menus (`g_upscale.reset`);
- negative texture mip bias `log2(scale)` when the scene is scaled (`REGPU_NO_LOD_BIAS`);
- our TAA resolve (`TaaMain`): 3x3 YCoCg neighbourhood, variance clip toward the mean, Catmull-Rom history, longest
  motion of the 3x3, blend 10% (`REGPU_TAA_BLEND`, `REGPU_TAA_CLIP` live).
TAA today runs only at scale 1 (`taa` turns the temporal path on without an upscaler); TAAU is that resolve with an
output larger than its input.

**What TAAU needs (estimate: one session, one ReGPU patch):**
1. `upscaler=taau` (Settings enum + launcher Upscaler entry "TAAU (built-in)"), treated as a temporal upscaler in the
   frame-start block (`temporalUpscaler`), routed in `TemporalEvaluate` to a new `TaauScene` instead of FSR/DLSS.
   The output-image hand-over (`dest.resource` / host size) copies what `EvaluateTemporal` does for FSR 3.
2. A `TaauMain` compute shader beside `TaaMain`, per output pixel:
   - its position in input pixels, minus this frame's jitter; the 3x3 input samples around it, each weighted by its
     distance to the output pixel (Gaussian or Blackman-Harris, radius ~1 input pixel); that weighted colour is the
     new sample, the 3x3 mean/variance the clip box (as now);
   - motion from the closest-depth sample of the 3x3 (depth dilation: better silhouettes than the longest vector);
   - history at output size (RGBA16F x2, already per-size in `g_postAA.history`), Catmull-Rom, clipped;
   - blend weight scaled by how close the nearest jittered sample lies (UE4's "sample confidence"): ~0.05-0.1 when far,
     up to ~0.3 when a sample lands on the pixel; lower it further where motion is large (less ghost smear).
3. Optional sharpen: our FSR 1 RCAS pipeline (`g_upscale.rcas`) after it, with the launcher's sharpening value.
4. Cost check: the pass reads 9 input + 16 history texels per output pixel: about TaaMain's cost at output size
   (TAA at 1440p was +0.65-0.85 ms GPU on the 7900 XTX *including* the ~0.6 ms of motion vectors, so the resolve itself
   ~0.1-0.25 ms).

**Where it would help, where not:**
- **7900 XTX at 1440p: no gain.** The frame is limited by the draw thread (session 36: even FSR 3 Performance 291.6 vs
  native 306 fps before the fixes; FSR 3 Quality now equals native). At 4K it would compete with FSR 3 (260 vs ~229 fps
  native): a little faster than FSR 3, a little softer and more ghosting.
- **iGPU (the 9800X3D's 2-CU part), Steam Deck, 6650 XT:** the real audience. Today they choose between
  FSR 1 (1.65 ms on the 2-CU iGPU, soft), bilinear (cheapest, softest) and FSR 3 (best, cost on the iGPU never measured,
  under Proton needs the AMD DLL to run in vkd3d-proton). TAAU would sit between: near-bilinear cost, close to FSR 3's
  detail on still or slow scenes, and it anti-aliases too, so `msaa=1` with TAAU could replace 2x/4x MSAA on weak GPUs.
- **The unknown is the motion vectors' price on a weak GPU**, not the resolve: the extra render target in every scene
  draw (+ the constants for last frame) cost ~0.6 ms of 2.1 ms on the 7900 XTX at 1440p. If that scales with the GPU,
  on the iGPU it could eat what the lower resolution saves. **First step: on the iGPU, grid GPU ms with FSR 1 vs FSR 3
  at the same scale** (`REGPU_ADAPTER=Radeon(TM) Graphics`, light log): FSR 3's extra = motion vectors + FSR 3's own
  pass, an upper bound for TAAU. If FSR 3 already wins there, TAAU's case is weaker (only Proton and cost); if motion
  vectors alone cost more than FSR 1 does, TAAU won't pay on the iGPU either.

**Risks (same as our TAA, larger when upscaling):**
- ghosting on things without proper motion: the HUD is not in the scene phase (fine), but FM3's particles, smoke, the
  sun flare (occlusion-query driven) and alpha-blended glass draw without a motion change of their own; the clip
  catches most. The rear-view mirror is a separate render pass (not in the main view, so not jittered: it just upscales
  as a still image).
- texture shimmer from the mip bias on high-frequency surfaces (fences, grandstands) before the history settles.
- not with VR stereo (the scene phase is off there).
- FM3 draws its scene in two EDRAM tiles: the jitter and motion already work across the seam (TAA and FSR 3 do).

**Licences:** our own shader (TaaMain is ours); UE4's TAAU is source-available but not open (read for ideas only).
Open references with permissive terms: AMD FSR 2 (MIT, the reprojection and lock heuristics), "A Survey of Temporal
Antialiasing Techniques" (Yang, Liu, Salvi 2020), Karis "High Quality Temporal Supersampling" (SIGGRAPH 2014).

**Suggested order if the user wants it:** (1) the iGPU measurement above; (2) build `upscaler=taau` behind the launcher
entry, off by default (picture trade: opt-in); (3) grid crops vs FSR 1 / bilinear / FSR 3 at the same scale + the
user's drive for ghosting; (4) tooltip "for weak GPUs; FSR 3 looks better where it runs fast enough".

## A launcher without a web view, for SteamOS game mode (cloud, 2026-11-16)
Cloud research, no code. Question (user): a launcher that doesn't use a web view and works in SteamOS game mode.

**Today:** `launcher/FM3Launcher` is Photino (WebView2 on Windows, WebKitGTK on Linux) with the UI in `wwwroot`
(~50 options, VR/Triple/Wheel/Profiles/Benchmark tabs, controller navigation in `gamepad.js`) and the logic in C#
(`Bridge.cs` commands, `Install.cs` settings.ini, `Disc1/Disc2/XIso/Stfs` installers, `Runner.cs` umu/Proton/Wine).
Under Proton it falls back to browser mode (a local web server + the Linux browser), which needs a second app window.

**What game mode imposes (gamescope session):**
- One app shown at a time, fullscreen; apps reach it through Xwayland (X11). A toolkit that opens popups/dialogs as
  separate windows (dropdowns, GTK menus, file dialogs) may show them wrong or not at all.
- **No xdg-desktop-portal in game mode:** portal file pickers don't open. Unleashed Recompiled documents exactly this
  for its installer (workaround: use desktop mode once); its native-dialog change didn't help in game mode either.
  So picking the Disc 1/2 `.iso` needs our own controller-driven file browser (list `~`, `/run/media/*` for SD cards).
- Steam tracks the process it launched: a launcher that hands off to a child and exits loses the game (spinner,
  no focus). umu-launcher's FAQ: in Steam mode it relies on Proton's `waitforexitandrun` + the shortcut's app id.
  Our launcher must stay alive until `fm3.exe` exits (or exec into it).
- Input: Steam Input presents the Deck's controls as an Xbox-style pad to the app (SDL/XInput see a normal pad);
  text entry via the Steam keyboard (STEAM+X), so avoid text fields where possible (profile names are the only one).
- Read-only root: no packages; everything ships self-contained in the install folder.

**Options, best first:**
1. **Options and installer inside `fm3.exe` (recommended for game mode).** Dear ImGui drawn by ReGPU on its D3D12
   device (vkd3d-proton under Proton), input from the XInput path we already have. This is how Unleashed Recompiled
   does it (installer, options and achievements menus in ImGui, full controller navigation, from the title screen or
   pause menu). Pros: the one process Steam starts is the whole thing (no hand-off, no second window, no focus
   problem), identical on Windows, Proton and the Deck, no new runtime (no .NET or GTK on Linux), and the boot screen
   (`src/boot_screen.cpp`, ReGPU `Host::bootScreen`) already draws a host UI before the game runs. Settings that need a
   restart (resolution, MSAA, VR/triple, upscaler) write `settings.ini` and restart the game process in place
   (Windows `CreateProcess` + exit is a hand-off: rather re-run the boot inside the same process or have a tiny
   `fm3.exe` stub that loops while the game asks for a restart, so Steam's tracked process never exits).
   Disc installs: run the existing headless `FM3Launcher.exe --install-disc1/--install-disc2` (needs a self-contained
   win-x64 publish to run under Proton), or port the ISO/STFS readers to C++ (~1.5k lines of C#). Cost: the UI
   rewritten in ImGui (gamepad nav via `ImGuiConfigFlags_NavEnableGamepad`, fed from XInput ourselves: other recomps
   note the SDL backend's pad path isn't always there), plus our own file browser. The C# launcher stays for desktop.
2. **Avalonia (keep all the C#).** Native Skia rendering, no web view; X11 backend by default (works under gamescope's
   Xwayland), native Wayland only from 12.1; self-contained linux-x64 publish. `Bridge.cs` logic, installers, profiles
   and `Runner.cs` carry over; only `wwwroot` is redone in XAML. No built-in gamepad support: read the pad with SDL3
   (C# bindings) and map it to focus moves; set popups to draw inside the main window (Avalonia's overlay-popups
   option; to verify on X11) so dropdowns don't become extra windows; own file browser still needed (portals). Two
   processes (launcher + Proton game): keep the launcher alive until the game exits. Windows can use the same build.
3. **Native SDL3 + Dear ImGui launcher (C++, linux-x64 + win-x64).** Small, no runtime, good pad support, but every
   piece of C# logic rewritten; same two-process caveat as 2. Only worth it over 1 if the UI must exist outside the game.
4. **Keep the HTML UI with a bundled browser engine** (Electron, or CEF via CefGlue): no system web view, reuses
   `wwwroot` and `gamepad.js` nearly unchanged; launchers like Heroic run in game mode this way. Cost: ~150-200 MB
   and a Chromium to keep updated; file picker and hand-off issues as above.
5. **Stopgap, no code:** the Steam shortcut runs `fm3-launcher.sh --play` (the launcher's existing windowless mode) or
   `fm3.exe` through Proton directly; settings chosen in desktop mode. Works today, no in-game-mode settings.

**Suggested path:** 5 now for the user's Deck; then 1 (an in-game "ReGPU options" page reachable from the boot screen
and the pause menu, ini-backed, restart in place), keeping the desktop launcher as is. First step: an ImGui overlay
on ReGPU's presenter with one page (resolution, MSAA, fps cap, preset) driven by the pad, tried in a Deck game-mode
session. Unknowns to check on the Deck: Win32 dialogs from Proton in game mode, overlay-popups in Avalonia/X11.

Sources: [Unleashed Recompiled Steam Deck notes](https://mintlify.wiki/hedge-dev/UnleashedRecomp/installation/steam-deck),
[its architecture (ImGui menus)](https://mintlify.wiki/hedge-dev/UnleashedRecomp/building/architecture),
[UnleashedRecomp PR 1437 (file dialog in game mode)](https://github.com/hedge-dev/UnleashedRecomp/pull/1437),
[no portal in game mode (Steam forum)](https://steamcommunity.com/app/1675200/discussions/2/3267932441830585132),
[umu-launcher FAQ (Steam mode)](https://github.com/Open-Wine-Components/umu-launcher/wiki/Frequently-asked-questions-(FAQ)),
[non-Steam focus in gamescope (steam-for-linux 8513)](https://github.com/ValveSoftware/steam-for-linux/issues/8513),
[Avalonia on Linux](https://docs.avaloniaui.net/docs/platform-specific-guides/linux),
[Avalonia Wayland (12.1)](https://avaloniaui.net/blog/bringing-wayland-support-to-avalonia),
[Trouble Makers recomp: ImGui pad bridge](https://newreleases.io/project/github/ThiagoLira/trouble-makers-pc-recomp/release/v0.7.0),
[Electron apps on the Deck](https://brainhub.eu/library/making-electron-apps-steam-deck-compatible).

## In-game options menu, quit tab and restart prompt (cloud, 2026-11-16)
Cloud research, no code (the ReGPU submodule and `out/ppc` aren't in the cloud checkout: the ReGPU hook point below
is from our patches and must be confirmed in `src/render/presenter.cpp` locally). User's question: an in-game options
menu (or menu tab), a quit tab, and a prompt to restart when a changed setting needs it. Follows "A launcher without a
web view" above (option 1 there).

### Where the menu lives
1. **A tab in FM3's own pause/options menu: not recommended.** Nothing is known about FM3's UI system (no Scaleform or
   XUI evidence found; its screens are data-driven from the disc files). Adding a tab means reversing the screen
   format and the action handlers, the game's fonts lack glyphs (OPEN-ISSUES: `.`, `'`, `-` show as boxes), and each
   option still has to reach our host code. Weeks of reversing for a look the overlay can imitate.
2. **A host overlay menu (recommended).** Drawn by us over the finished frame, like the timer and the fps panel
   already are (`regpu-timer-overlay`, `regpu-fps-panel`: GDI bitmaps uploaded and composited in
   `PresenterRecordCopy` at present, also under Wine). Two ways to draw it:
   - **Dear ImGui (recommended):** MIT, D3D12 backend, layout, scrolling, tabs, modal popups and gamepad/keyboard
     navigation built in (`ImGuiConfigFlags_NavEnableGamepad`); styled to look like a game menu (Unleashed Recompiled
     does its options and installer menus this way). Needs one small ReGPU patch: a host callback
     `Host::drawUi(list, rtv, w, h)` recorded into the presenter's command list after the overlays and before
     Present (with async present on, on the presenter's list, not the draw thread's), plus the device and queue for
     ImGui's font texture. Ship a free font (OFL, e.g. Noto Sans) next to the exe.
   - **GDI bitmap, no new library:** the whole menu painted with GDI+ (as `src/boot_screen.cpp`) into a 1280x720
     BGRA image only when it changes, composited as one more overlay. Smallest ReGPU change (another overlay slot),
     but widgets, focus and scrolling are ours to write (the launcher's `gamepad.js` rules can be ported).
   - VR: draw it on the HUD panel (`regpu-vr-hud`); triple screen: the centre screen only.

### Opening it, and keeping the game out of the way
- **Open/close:** keyboard F1 (Esc is the game's START); pad: hold BACK+START ~0.5 s (a chord no menu uses; LS+RS is
  already VR recentre). On the Steam Deck a back paddle can be bound to F1 in Steam Input. Optional hint "F1 / BACK+START:
  ReGPU options" while the game's own pause menu is up (needs the pause state found; skip at first).
- **Input:** every pad, wheel and keyboard read goes through `ReadPad` (`src/kernel/imports_xam.cpp`). While the menu is
  open: read user 0's state there for the menu (pad + wheel buttons + keyboard, so a wheel's D-pad works too) and hand
  the game a neutral `PadState` (no buttons, sticks centred) until every button is released after closing, so the A
  that closed the menu doesn't also press something in the game. Mouse: ImGui's Win32 handlers on ReGPU's window.
- **Pausing:** in a race the world should stop. Use the existing freeze hook (`FM3_FREEZE_TIME`, grid_test.cpp:
  stops race time anywhere, the game keeps drawing). To check: engine sound while frozen (may need a mute), and that
  unfreezing mid-race is clean (the tests so far unfroze on the grid). Alternative: inject one START to open the game's
  own pause menu, but that needs to know whether the game is in a race and already paused.

### Settings: one schema for the launcher and the menu
- Today the option lists live in the launcher (`Install.cs` `Options`, `wwwroot`), and the game reads `settings.ini`
  (`src/settings.cpp`, plus `extra` keys read in `gpu_host.cpp` and the hooks). Two copies would drift: generate both
  from one `settings-schema.json` (key, label, help text, type, values, section, **apply = live | restart**), embedded
  in fm3.exe and read by the launcher.
- `SaveSettings()` already writes the whole file and keeps unknown keys (`extra`). New rule: the game now writes
  `settings.ini` (until now only the launcher did); the launcher must reload it when it regains focus, or it will save
  stale values over the menu's.
- Environment overrides (`FM3_RESOLUTION`, `FM3_VR`, `FM3_TRIPLE` from the VR/Triple Play buttons, `play.cmd`'s
  `FM3_PROFILE`) win over the file: the menu should show such a setting as "set by the launcher for this run" and the
  restart should drop that one variable.
- **Apply classes (first pass, to verify per key):**
  - *Live now* (LiveSwitches or present-time state): fps panel, timer, half-rate mirror/shadows/reflections
    (`FM3_MIRROR_RATE`, `FM3_SHADOW_RATE`, `FM3_REFLECT_RATE`), far-car detail (`FM3_CAR_LOD_FAR`), sharpness, VR camera
    motion; likely vsync and the fps cap (present interval, frame limiter: `frame_time.cpp` reads the cap at start:
    make it live), fullscreen (window style; check with triple's monitor span).
  - *Restart:* resolution, aspect, MSAA, EQAA, AA filter and SSAA (surface sizes), upscaler + quality, graphics card,
    shader compiler, VR mode / triple layout, one tile, vertex arena, upload ring, async present, perf preset, language,
    profile, skip intro. (Making resolution/MSAA live means ReGPU recreating every EDRAM-backed surface: later, if ever.)

### The restart prompt
- At boot keep a copy of the values the process **started with** (after env overrides). When the menu closes (or on
  "Apply"), compare the restart-class keys with that copy, not with the last save: changing MSAA 4x to 2x and back
  gives no prompt.
- If any differ: a modal listing them ("MSAA 4x -> 2x, Resolution 2560x1440 -> 1920x1080. These take effect after a
  restart. Progress in the current race is lost.") with **Restart now / Later / Undo these**. "Later" keeps them saved
  for the next start and shows a small "restart pending" note on the menu.
- Mark restart-class rows in the menu itself (an icon and "needs restart" in the help line), as many PC games do, so
  the prompt is never a surprise.

### Quit and restart
- **Quit tab:** "Quit to desktop" with a confirm ("Unsaved progress in this race is lost"). Use the same path as the
  window's close button: `PostMessage(hwnd, WM_CLOSE)` (grid_test.cpp does this; the game saves its profile on that exit
  as normal), with `regpu::SaveCaches()` as the replay/tour exits do. Not `XamLoaderTerminateTitle`/`_Exit` (no saves).
  Also "Restart game" here (same as the prompt's Restart now).
- **Restarting without losing Steam:** fm3.exe spawning a new fm3.exe and exiting is a hand-off, which in game mode can
  lose the game (previous section). Instead make fm3.exe its own supervisor: `main()` first checks for `--child`; without
  it, before any guest memory or D3D set-up, it starts `fm3.exe --child <args>` with the same environment, waits, and if
  the child exits with code **3** ("restart requested") starts it again (minus the dropped overrides, plus
  `FM3_SKIP_INTRO=1` so a restart is quick); any other code ends the supervisor with it. The process Steam/the launcher
  started lives for the whole session, so play.cmd, the launcher, shortcuts and Proton all get restarts for free. The
  child's exit code 3 is set by the restart path after the normal save-and-close. Cost: one idle process (a few MB);
  the debug server, crash handler and logs belong to the child (log rotation: keep `fm3.prev.log` per restart).
- Simpler alternative if the supervisor is unwanted: the launcher (and `fm3-launcher.sh`) relaunch on exit code 3;
  restarts then don't work from `play.cmd` or a bare `fm3.exe` shortcut.

### Suggested build order
1. ReGPU host UI callback + ImGui with one page (fps cap, vsync, fps panel, timer) and the input capture/freeze. Check
   on Windows, then under Proton on the Deck in game mode.
2. Quit tab (close-button path). 3. Supervisor + exit code 3 + the restart prompt with the started-with copy.
4. The settings schema shared with the launcher, then the remaining pages (graphics, performance, VR, triple, wheel).
Open questions for the user: the open chord, whether the menu should also be reachable from the title screen
(automatically, via a hint), and the look (game-like vs plain).

Sources: [Unleashed Recompiled: options menu from the title screen or pause menu](https://cdn.jsdelivr.net/gh/hedge-dev/unleashedrecomp@main/README.md),
[its architecture (ImGui menus)](https://mintlify.wiki/hedge-dev/UnleashedRecomp/building/architecture),
[its config docs (menu applies changes at once; some keys only in the file)](https://mintlify.wiki/hedge-dev/UnleashedRecomp/configuration/overview),
[video settings](https://mintlify.wiki/hedge-dev/UnleashedRecomp/configuration/video),
[Forza forum: a restart prompt shown when not needed](https://forums.forza.net/t/graphics-settings-popup-message-about-required-restart-shows-unnecessarily-1568770/626503).

## ReXenon instead of XenonRecomp (cloud, 2026-11-16)
**Status: done in session 41** (commits `59232ce`, `8da9140`, `838af42`): ReXenon added as a second recompiler
(`thirdparty/ReXenon`, `out/ppc-rexenon`, CMake `FM3_RECOMPILER`), benchmarked (on 2 cores +4.8% fps, p99 5.23 -> 4.74
ms) and made the default; XenonRecomp stays selectable. The study below is kept for its reasoning.
Cloud research, no code (read from ReXenon's README, `docs/overnight/LOG.md`, `docs/night2/LOG.md`, its commit list
and `XenonRecomp/recompiler.cpp`; nothing built or run). User's question: swap our XenonRecomp for
[zer0ducksgiven/ReXenon](https://github.com/zer0ducksgiven/ReXenon).

**What ReXenon is:** a fork of hedge-dev's XenonRecomp (MIT) by ReGPU's author, made for the FM2 ReGPU port (PGR4 is
its second test case). Same tools, same TOML config format (`[main]`, paths relative to the config), same output
(`out/ppc`, `ppc_recomp.<n>.cpp`, `ppc_context.h`); all new options are off by default. Its work is very recent: the
ReXenon commits are 14-16 Nov 2026 (the relaxed-atomics commit is from 16 Nov), on top of upstream history to Aug 2025.
1 contributor, no forks. **Neither game has been played through on it by a person yet** (README); FM2 ran automated
all-AI races and soak tests on three tracks without a crash or trap.

**What it changes over XenonRecomp (from its docs):**
- **Fails loudly:** an instruction it can't translate becomes `PPC_UNIMPLEMENTED`, an unresolved branch
  `PPC_UNRESOLVED_BRANCH` (both trap by default), and the run lists them all and exits with an error unless
  `allow_unresolved = true`. XenonRecomp leaves a comment and carries on (our `tools/fm3_check.py` greps for those).
- **Accuracy:** runs Xenia's PowerPC tests (142,286 of 170,448 pass; the failures predate ReXenon); 47 vector
  instructions XenonRecomp lacked; `dcbz` clears 128 bytes (not 32); `fctid`/`fctidz` saturate; `mfocrf`/`mtfsf`
  masks; `vpkd3d128` fixed (FM2 had 8 sites packing wrong half floats because of register aliasing in
  `vpkd3d128 v0,v0,5,2,2`); a memset losing 1-3 bytes (PGR4); conditional calls and `blrl`.
- **Less hand setup:** skips exception data in `.pdata` itself, starts functions at stranded branch targets and code
  addresses stored in data (`data_function_starts`), finds and checks jump tables at load (`auto_switch_tables`; the
  switch-table file still wins), turns fall-through functions into tail calls. FM2 went from 328 analysis problems to
  none without its hand-written function list (it still ships with the list until playtested).
- **Port hooks as macros:** `PPC_MFTB()` (timebase), `PPC_SYNC/LWSYNC/EIEIO/ISYNC` (compiler barriers by default,
  `hardware_fences` for real ones), `PPC_TRAP`, `PPC_UNIMPLEMENTED`, `PPC_UNRESOLVED_BRANCH`, `PPC_SWITCH_MISS`,
  `PPC_INDIRECT_MISS`, `PPC_FUNC_TABLE_BASE`, `PPC_GUEST_LOAD/STORE`, `PPC_GUEST_VLOAD/VSTORE`.
- **Guest memory as relaxed atomics instead of `volatile`:** clang-cl gives `volatile` MSVC semantics (every access
  acquire/release), which stopped the compiler keeping context registers in host registers across guest accesses.
  FM2 on a Ryzen 7 5800X: main thread 99% -> ~90% busy while fps rose (208 -> 270, 250 -> 272; "-17% CPU per frame");
  on an FX-8350 +0.7..+2.3% (bound elsewhere). Checked by comparing the access order in the optimised IR of 50,973
  functions (no access moved across another access, a call or a fence); vector loads/stores and `lwarx` stay
  `volatile`. Its own caveat: the argument leans on x86's strong ordering (fine for us: Windows x64 and Proton on x64).
  `PPC_VOLATILE_GUEST_ACCESS` restores the old accessors.
- Opt-in speed options (`inline_register_thunks`, `elide_return_lr`, `elide_empty_functions`, `chunk_by_address`
  for faster rebuilds, `exact_estimates`, `fused_madd`): on the FX within noise; `elide_return_lr` makes `ctx.lr` in
  crash logs and our sampler stale. Code placement (ASLR/relinks) alone moved FM2's fps 3-10% on the FX: A/Bs need a
  fixed base or several layouts.
- `non_volatile_as_local` made safe (functions reading r14-r31 etc. before writing keep them in the context);
  `non_argument_as_local` hung FM2 at boot.

**Our 5 XenonRecomp patches against ReXenon** (checked in its `recompiler.cpp`):
| Ours | In ReXenon? |
|---|---|
| `xenonrecomp-fm2`: divides never trap; `mtmsrd` MSR[EE] -> `PPC_MSR_CHANGED` | Yes, both (divide by zero / `INT32_MIN/-1` give 0, `divwo` sets XER; MSR mask `0x8020`, same macro name) |
| `xenonrecomp-modules`: per-image name prefix, warning on unnamed import thunks | No; FM3 is one image (prefix unused). Lose the warning only |
| `xenonrecomp-fm4`: XenonAnalyse jump-table back-trace through registers; XEX image size from the security info | Its own jump-table finder at load instead; our `config/fm3_switch_tables.toml` (6,818 lines, made with the back-trace) still applies and wins. XEX: ReXenon allocates the full size for basic-compressed images (16 Nov): check FM3's xex loads the same |
| `xenonrecomp-fm4-instructions`: VMX128 / CR-bit fixes | Superset by intent (47 new vector ops, `vsldoi128`, `vpkd3d128`); any op still missing now stops the run, so we'd know |
| `xenonrecomp-switch-u32`: `switch` on the 32-bit index; `vcmpbfp(128)` | Yes, both |

**What our side has to change:**
- `src/ppc_hooks.h` (force-included into `out/ppc`): keep `PPC_MSR_CHANGED`, `PPC_MM_STORE_U32` (same names); drop our
  `ppc_half_to_float`/`ppc_float_to_half` if ReXenon's `ppc_context.h` now defines its own (it emits
  `ppc_half_to_float`, `ppc_float_to_xenos_half`, `ppc_pack_clamp`); map indirect calls (`PPC_CALL_INDIRECT_FUNC`)
  and `PPC_INDIRECT_MISS` onto our host-side table (`src/indirect.cpp`, outside the guest's 4 GB) rather than
  ReXenon's in-guest table (`function_table_address`); define `PPC_UNIMPLEMENTED`/`PPC_UNRESOLVED_BRANCH` to log the
  address and go to the crash handler.
- `PPC_MFTB()` -> `GuestTimebase()`; delete `tools/patch_mftb.py` and its CMake step (FM2 did the same).
- **ReGPU compiles against our `out/ppc/ppc_context.h`** (`REGPU_PPC_DIR` in CMakeLists.txt): relaxed accessors and any
  context layout change reach ReGPU too. Same author and FM2 already builds ReGPU this way, so likely fine; build it.
- `tools/setup.ps1` / `tools/hosttools`: a second submodule (`thirdparty/ReXenon`, pinned) built next to XenonRecomp;
  ReXenon deletes `ppc_recomp.<n>.cpp` files in the output folder that it didn't write (fine for a fresh folder).
- **Hooks keyed to function starts:** ReXenon's analysis splits off functions XenonRecomp folded into others (FM2
  gained a second `SwitchToFiber` copy that needed its own hook). Every `sub_XXXXXXXX` we hook or call (fibers,
  `setjmp`/`longjmp`, frame time, boot options, AI drivers, mirror/shadows/reflections, grid test, VR camera, triple
  screen, one tile, ring wait) must still start a function and still be the only copy: compare the two function lists
  (`emit_analysis_path` vs XenonRecomp's), and run the config's hand list (Q2/Q3 thunks, the jump-table leaves) both
  with and without, as FM2 did.
- The spin loops FM3 relies on (D3D ring/fence waits, our `ring_wait.cpp` hook) stay correct with relaxed atomics
  (each load still happens); FM2's review found its four spin-wait loops only broke with plain non-volatile accesses.

**What to expect for FM3:** correctness wins are certain in kind (unknown in number: the loud-failure list from the
first run tells us). Speed depends on the guest main/render threads being a limit: at 1440p on the 7900 XTX the race
is bound by ReGPU's draw thread (host code, untouched) and the GPU, so little; on CPU-bound setups (720p `msaa=1`, the
iGPU, the Steam Deck's 4 Zen 2 cores) the guest threads matter more, so there it may show (FM2's +9..30% was on a
CPU-bound Zen 3).

**Suggested trial (side by side, XenonRecomp kept as the fallback):**
1. Add ReXenon as `thirdparty/ReXenon`, build it with the host tools; `tools/recomp.ps1 -Recompiler rexenon` writes
   `out/ppc-rx` from the same `config/fm3.toml` (+ `allow_unresolved = false`, `emit_analysis_path`); CMake
   `-DFM3_PPC_DIR=out/ppc-rx` into `build/rx`.
2. Read the failure list and the function-list diff; fix config/hooks; first with `PPC_VOLATILE_GUEST_ACCESS` (only the
   translation changes), then without (the memory model on its own).
3. Tests: boot + menus; frozen grid pixel diff against the XenonRecomp build (`pngdiff_mask.py`); livery/vinyl screens
   (VINYLISSUES test profile: `vpkd3d128` changes can move geometry); CPU-bound grid fps at 1280x720 `msaa=1` with a
   fixed load address; `tools/bench_matrix.ps1` races on the 7900 XTX, the iGPU and the Deck; the user drives.
4. Only then swap the default and keep XenonRecomp's patches in the repo for one release.

Sources: [ReXenon](https://github.com/zer0ducksgiven/ReXenon),
[README](https://raw.githubusercontent.com/zer0ducksgiven/ReXenon/main/README.md),
[overnight log](https://raw.githubusercontent.com/zer0ducksgiven/ReXenon/main/docs/overnight/LOG.md),
[night 2 log](https://raw.githubusercontent.com/zer0ducksgiven/ReXenon/main/docs/night2/LOG.md),
[commits](https://github.com/zer0ducksgiven/ReXenon/commits/main).

## Intel iGPUs (Iris Xe, UHD): causes and fixes (cloud, 2026-11-17)
Cloud research, no code, **no Intel GPU here: nothing below is measured on Intel.** Trigger: a tester's laptop
(i5-1135G7, Iris Xe G7 80 EU, 32 GB DDR4) ran "way worse" than the user's Steam Deck OLED (1280x800, MSAA 2x,
anisotropy as the game asks, DXC, one tile: 70-90 fps on a full grid). The tester's settings and log are not known yet.
Sources: Intel's Xe-LP API developer and optimization guide (via search excerpts; intel.com itself is outside this
session's network), Intel/vendor support pages, Microsoft's D3D12 UMA docs, Mesa's Intel docs, Xenia reports, and our
own sections above (16-bit shaders, Vendor-specific speed-ups, the sibling-port findings).

### Why the laptop can lose to the Deck
| | i5-1135G7 / Iris Xe G7 | Steam Deck OLED |
|---|---|---|
| GPU FP32 | 80 EU x 16 flops x 1.3 GHz ≈ 1.66 TFLOPS (FP16 2x) | 8 CU x 128 x 1.6 GHz ≈ 1.64 TFLOPS |
| Memory | DDR4-3200 dual channel ≈ 51 GB/s (**single channel ≈ 25.6 GB/s**) | LPDDR5-6400 quad 32-bit ≈ 102 GB/s (OLED; LCD 88) |
| Power | 12-28 W for CPU + GPU (OEM setting; often 15 W) | 15 W APU |
| D3D12 path | Intel's Windows driver compiles our DXBC/DXIL | vkd3d-proton -> Mesa RADV, ACO compiler |
| Our tuning | never tested | the iGPU work of sessions 33-35 was on RDNA2, the same family |
The GPUs are equal on paper; everything else favours the Deck. Our renderer is bandwidth-heavy (RGBA16F + D32S8
EDRAM surfaces, MSAA, resolves, uploads) and per-draw heavy (~2,700 draws), the two places a 2020 Intel iGPU is weakest.

### Check first (no code; ask the tester)
1. **The same settings as the Deck** (1280x800 or 720p, MSAA 2x or off, anisotropy as the game asks, one tile), then
   the launcher's benchmark. A 1080p window at 4x MSAA is ~2x the pixels at twice the samples.
2. **Dual-channel memory.** Intel: Iris Xe needs dual channel; with one stick (common for 32 GB: 1x32) or a mismatched
   pair it **runs as "Intel UHD Graphics"** with half the bandwidth. Our log's `presenter: rendering on ...` line names
   it; Task Manager > Memory shows "Slots used".
3. **Power:** plugged in, Windows power mode "Best performance", the OEM's performance profile. The CPU threads (game,
   command processor, draw thread) take the shared budget from the GPU: a frame cap (60/45) keeps power for the GPU
   (our CP idle sleep and ring-wait sleep are on under caps <= 144).
4. **Driver:** Intel's current generic graphics driver, not the laptop maker's old one (D3D12 fixes and shader-compiler
   changes land there).
5. **First boot:** the first minutes after the shader compile run slowly while pipelines finish; judge a second run.
6. **What limits it:** launcher "Light performance log" on: `perf lite:` lines give GPU ms per frame against frame time
   (GPU-bound or CPU-bound); send `out\run\fm3.log`.

### Code leads (Intel-specific or Intel-heavier), cheapest first
| # | Lead | Why on Intel | Work |
|---|---|---|---|
| N1 | **Test the existing switches on the tester's machine:** DXC on/off (`shader_compiler`), `REGPU_NO_VERTEX_ARENA=1`, upload ring in VRAM off, MSAA off + FXAA/CMAA 2, upscaler bilinear/FSR 1 at 67-50%, `REGPU_OPTIMIZE_SHADERS=1` | Intel's driver compiles DXBC and DXIL differently from AMD's; L3 (FXC level 1) was -6% on AMD but untested where the driver compiler is weaker. A `.cmd` with env vars + the launcher benchmark per variant | none (a tester script) |
| N2 | **UMA paths:** on `D3D12_FEATURE_DATA_ARCHITECTURE.UMA`/`CacheCoherentUMA` (all Intel/AMD iGPUs): vertex arena off (its "VRAM" copy is the same RAM: a pure extra copy), the VRAM-ring toggle meaningless (same memory), and **textures written in place** (L21: CPU-accessible `UNKNOWN`/standard-swizzle textures or a custom write-back heap instead of ring -> copy: two of the four memory passes per upload saved). On cache-coherent UMA, upload heaps are write-back, not write-combined (Microsoft), so reads of them are not slow there | Bandwidth is the iGPU's scarcest resource; every copy competes with rendering. Also helps AMD iGPUs and the Deck | small (arena/ring gating) to medium (in-place textures) |
| N3 | **Specialise constant-driven branches** (bool and loop constants, predicates, `pinfo` paths) per draw, as fetch specialisation does for fetch constants | **Intel's guide: control flow that depends on constant-buffer data makes the compiler generate sub-optimal code; use specialised permutations.** Translated Xenos shaders branch on `vb`/`pb` bools and loop counts; `readsBools`/`readsLoops` (patch `unread-block-parts`) already tell which shaders read them | medium (the fetch-specialisation machinery: variant key = the bools/loop words read) |
| N4 | **Root-signature hints and binding:** Intel ranks root constants > root descriptors > descriptor tables for frequently changing constants, asks for `DATA_STATIC`(-while-set-at-execute) range flags so the driver can fold constants, and says **descriptor-heap changes stall the pipeline badly**. Dump ours (`REGPU_DUMP_ROOTSIG`), check the range flags, and count `SetDescriptorHeaps` per frame | Cheap driver-side wins on Intel; harmless elsewhere | small |
| N5 | **Register pressure / SIMD width:** Xe-LP has 128 registers of 32 bytes per hardware thread; big shaders compile at SIMD8 (half the throughput) or spill. The corner-array fix (patch `vs-corners`) and fetch specialisation already cut code size; measure on Intel with **Intel GPA's Graphics Frame Analyzer** (per-draw GPU time, shader SIMD width, spills: RGA can't target Intel) on the car paint and road shaders | Where Intel loses most to AMD on emulator ubershader-like code | tester capture first |
| N6 | **Resolve shader: all sample loads first, skip the second sample's conversion when its raw bits equal the first's** (a sibling port's result, see above: 2-CU Radeon iGPU resolves 8.4 -> 5.7 ms, exact) | Resolves are bandwidth + ALU on 8-byte samples; iGPUs feel it most | small, exact |
| N7 | **MSAA defaults for iGPUs:** 1x + a post AA (FXAA +0.05 ms / CMAA 2 +0.17 ms on the 7900 XTX) in the iGPU preset; V4 first-run iGPU defaults (scale, cap 60) | 4x samples of 8-byte RGBA16F on ~51 GB/s shared memory; Intel's MSAA compression on Gen12 is weaker than its single-sample compression | small (launcher/preset) |
| N8 | **XeSS** (RESEARCH "Upscalers": one new file, DP4a path on Iris Xe) | Better than FSR 1/bilinear at 50-67% scale on Intel; FSR 3 is heavy for an iGPU | medium |
| N9 | **16-bit math done carefully** (I7: DXC SM 6.2 native 16-bit, a dataflow pass keeping coordinates/depth/predicates 32-bit) | Xe-LP runs FP16 at 2x; our blanket min16 probe was slower on RDNA2 (conversions) and broke UVs, so only a careful version, measured on Intel | large |
| N10 | **Slow-GPU safety:** with seconds-long frames (cold caches on a weak iGPU) FH1R's main loop free-ran and wrapped a command ring (crash). Check FM3 with a deliberately slow first boot | Correctness on the weakest machines | small check |
Also seen in Xenia reports: Intel's D3D12 driver has had render-target/depth correctness bugs on Iris Xe (black
artifacts); if the tester sees corruption, note the driver version.

**User's follow-up: the tester's CPU showed 100%.** Our steady state can't fill 8 threads: at 2c/4t the whole game used
3.25 hardware threads, and on our GPU-bound AMD iGPU ~1.2 cores (session 37). So a full 4C/8T CPU most likely means
(a) the **first-boot shader compile** (static scan + pipeline seed compile on every core; it also runs on in the
background after the boot screen while the first race plays), (b) something else at the same time (antivirus scanning
the 6.8 GB just extracted, Windows Update, indexing), or (c) Task Manager's "utility" figure, which on Windows 11 counts
clocks above base frequency and reaches 100% before every core is busy. Spin-waiting adds a little when uncapped (the
command processor spins on one thread unless the cap is <= 144 or vsync is on). On a 15-28 W chip any of these takes
power from the GPU. Ask: when (boot screen / first race / later), fm3.exe's share in Task Manager's Details tab, and the
log (it shows compile progress and fps). Leads: compile threads at lower priority and fewer of them once the game is
playing; on iGPU/UMA or <= 4 physical cores, CP idle sleep regardless of the cap.

**The tester's screenshot (2026-11-17):** 1920x1080, race grid with the game's pause menu open (8 cars). Our fps panel:
33 fps, 29.9 ms average, **p99 127.6 ms** with tall spikes at the start of its 400-frame graph; the tester's overlay
(RTSS/Afterburner): 43 fps, 18.4 ms frame time, **GPU 96%**, **every listed CPU thread 100%**, 18.5 GB system RAM in
use, ~3.9 GB graphics memory. Reading: GPU-bound at 1080p (~2x the Deck's pixels), and **a fully busy CPU while the
game is paused**, when the game itself does least: almost certainly ReGPU's background shader/pipeline compiles of a
first run (seed pipelines after the boot screen, plus fetch-specialisation and alpha-test variants compiled on first
sight of each draw; cached afterwards), with the compile spikes in the graph. On a 15-28 W chip those compiles take
power from the GPU too. Next: the same spot after a few minutes or on a second start, at the Deck's settings (1280x800
or 720p, MSAA 2x, one tile, anisotropy as the game asks, cap 60), with the log. Code lead: on <= 4 physical cores or an
iGPU, run background compiles on fewer threads at below-normal priority once the game is playing (the worker count is
in ReGPU's compile code: check it locally), and say in the fps panel/boot screen that shaders are still being prepared.

**Order:** the tester's log and benchmark with the Deck's settings (and the memory-channel check) first; then N1 as a

**Status after session 43 (built, all switches in the launcher's iGPU tab; measured on the AMD iGPU only):** N1 = the
iGPU tab; N2 UMA detection + `REGPU_UMA_NO_ARENA` / `REGPU_UMA_TEXTURES` (both slower on the AMD iGPU: its driver keeps a
faster carve-out; worth an Intel run); N3 `REGPU_SPEC_CONSTANTS`; N4 `REGPU_ROOTSIG_11` (heaps were already set once a
frame); N5/N9 `REGPU_HALF_REGS` (DXC); N6 not applicable; N7 "Apply iGPU defaults"; N8 waits for the XeSS SDK (a
download); N10 checked. Also the Hyper presets from the FM2 port (Potato: their Intel set, +213% on an HD 630 there,
+20% on the AMD iGPU here) and background compiles throttled on weak CPUs. Patches `regpu-hyper`, `regpu-igpu-intel`.
variant script; then N2/N4/N6/N7 (small, help every iGPU); N3 and N5 with an Intel capture; N8/N9 last.

## Steam Deck optimisations (session 44, 2026-11-18)

Research by an agent (reading and web only, nothing run). [S] = from a source or our code, [I] = inference.
Starting point (PERF-PLAN L52b): the user's Deck OLED under Proton, 1280x800, MSAA 2x, DXC, one tile, runs
**70-90 fps on a full grid and 120 (the cap) without AI cars**. Nobody has measured whether it is CPU- or GPU-bound.

| # | Idea | Expected gain | Effort | Test where |
|---|---|---|---|---|
| 1 | **Diagnosis run on the Deck**: `perf_log_light=1` (GPU ms), MangoHud GPU busy, `top -H`, `FM3_TRACE_SLEEP=1` (`src/main.cpp:53`, real Sleep(1) lengths) | Decides 2-10 | Low | Deck |
| 2 | **Sleeps under Wine**: our frame limiter, vblank, ring waits and CP idle sleep use `CreateWaitableTimerExW(HIGH_RESOLUTION)` (`src/precise_sleep.h:14`, ReGPU's copy, `src/hooks/ring_wait.cpp:46`, ReGPU `gpu.cpp:1952`). [S] Wine timers are wineserver objects, and high resolution was reported unsupported (spice2x). Detect Wine once (`wine_get_version`, as `launcher/FM3Launcher/Shell.cs:306`) and use `NtDelayExecution` | Pacing, CPU, battery | Low | Linux desktop, then Deck |
| 3 | **Vertex arena off under Wine**: each first write to an armed 64 KB block = a guard fault (`src/memory.cpp:302-331`); [I] under Wine a SIGSEGV + exception dispatch + mprotect, tens of us each. Log `g_watchFaults`/s, A/B | Unknown, maybe large | Trivial | Linux desktop |
| 4 | **Pipeline library under vkd3d-proton**: [S] with vkd3d's internal cache on (the default), `ID3D12PipelineLibrary` is a dummy; its cache goes to the working directory. Either the launcher sets `VKD3D_CONFIG=pipeline_library_app_cache` (`Runner.cs:83-120`; our `pipelines-*.bin` becomes the real cache) or skip the library under vkd3d (ReGPU `InitPipelineLibrary`, `renderer.cpp:6201`). Steam's Fossilize pre-cache doesn't cover non-Steam shortcuts | Faster cached boots, less RAM/disk | Low | Linux desktop |
| 5 | **"Steam Deck" launcher preset** of existing opt-ins: one tile, DXC, MSAA 2x (or 1x + FXAA/CMAA2), `car_lod_far=1` (+4.1%), `shadow_rate=2` (+8.2%), `mirror_rate=2`, `reflect_rate=2`, cap 45 (divides 90 Hz) or 60, front-end limit = the cap. 1280x800 already letterboxes to 16:9 (`src/settings.cpp:204`) | The measured parts' gains | Low | Here (720p, affinity 0xFF) + Deck |
| 6 | **Proton and sync**: [S] ntsync in Linux 6.14 / SteamOS 3.7.20; GE-Proton since 10-9, Proton 11 with its Wine 11 rebase. Valve says fsync is as fast or faster. Unleashed Recompiled reports Linux CPU-bound gains from heavy thread sync. Launcher: pass user env vars through | Unknown | Low | Deck |
| 7 | **Thread pinning for 4C/8T** (FM2_PIN, FM2 +8.3% on an FX-8350): needs an FM3 split (ReGPU's draw thread is our heaviest host thread); under Wine use affinity masks (CPU sets likely stubs). Hooks: `src/kernel/thread.cpp:~172`, ReGPU `gpu.cpp:870`. Opt-in | Unknown on 4 cores | Medium | Partly here, then Deck |
| 8 | **Display/power docs**: 45/90 Hz with a matching cap; [S] Unleashed: max GPU clock in the quick menu "noticeably improves performance, even when mainly CPU-bound"; our upscaler over gamescope FSR (keeps the HUD sharp) | Smoothness, battery | Docs | Deck |
| 9 | **UMA on the Deck**: [S] vkd3d reports UMA when all memory types are HOST_VISIBLE (`device.c` `d3d12_device_is_uma`); [I] RADV on Van Gogh likely does, so `g_uma` and the compile throttle switch on. A/B `REGPU_UMA_TEXTURES`, `REGPU_UMA_NO_ARENA`; [S] vkd3d promotes UPLOAD heaps to ReBAR until a GPU_UPLOAD heap appears, so upload-ring A/Bs mean something else there. Check the 1 GB texture budget against the UMA carve-out | Unknown | Trivial A/B | Deck |
| 10 | TAAU / FSR1 at 0.67-0.75 (only if GPU-bound) | Scales with pixels | TAAU ~1 session | Here + Deck |
| 11 | Game mode: `--play` shortcut now; in-game options overlay later (RESEARCH cloud 2026-11-16) | Usability | Low / High | Deck |

Not re-proposed: 16-bit registers, VRS, smaller render-target formats, more boot pipeline workers (measured or parked).
Gaps: RADV's Van Gogh memory types (UMA inferred); current Wine support of the high-resolution timer flag
(`FM3_TRACE_SLEEP` on the Deck settles it). Under Wine `SetThreadPriority` mostly does nothing without nice/RT rights.
Sources: [vkd3d-proton README](https://github.com/HansKristian-Work/vkd3d-proton/blob/master/README.md) and
`libs/vkd3d/{device,memory,cache}.c`; [GE-Proton 10-9](https://www.gamingonlinux.com/2025/07/ge-proton-10-9-released-with-ntsync-and-fsr4-upgrade-support);
[ntsync in 6.14](https://www.gamingonlinux.com/2025/01/ntsync-for-proton-wine-now-in-linux-kernel-6-14-that-should-make-many-steamos-users-happy);
[UnleashedRecomp README](https://github.com/hedge-dev/UnleashedRecomp); FM2 pinning
[commit 4999ebcf](https://github.com/zer0ducksgiven/Forza-Motorsport-2-ReGPU/commit/4999ebcf).
**Suggested order:** 1 (the user's Deck run), then 2, 3, 4 (A/B on a Linux desktop first), then 5 and 7.

## Triple screen speed (session 44, 2026-11-18)

User's question: can triple screen be made faster, would a separate draw thread per screen work better? Code read
(`thirdparty/ReGPU/src/gpu/gpu.cpp` namespace `stereo`, `renderer.cpp` HyperCull), no new measurements (the AI tour
held the game).

**How it works now:** FM3's camera is widened to a 166-degree frustum (`src/hooks/vr_camera.cpp` `TripleHandOff`) so
its culling keeps everything any screen sees. The draw thread records every guest record from the frame's first
main-view draw to the swap; the game's own pass draws the centre screen, then at the swap `TripleAtSwap` replays the
records twice more, serially on the same thread, with the left and right screen's clip-space turn
(`RendererSetTripleView`). Shadow maps, reflections and the mirror (before the first main-view draw) are shared.
Session 39 grid: ~9,000 draws a frame, **~130 fps, draw-thread bound**; `REGPU_TRIPLE_CENTRE_ONLY=1` ~300.

**Where the time goes:** every screen draws every object in the 166-degree frustum. A side screen covers ~55 degrees,
so a good part of its replay (my estimate: half or more: roadside objects of the other side, most distant geometry
that only the centre shows) produces no pixel at all: the GPU clips it, but the draw thread still pays the full
per-draw cost (~1 us: pipeline lookup, constants, textures, the command itself). The centre pass likewise draws the
side screens' objects.

**Separate draw threads per screen: not recommended.**
- A replay is not independent work: it changes the renderer's per-frame state as it records: EDRAM surface
  bookkeeping, resolved images (the bloom/post chain resolves into the same images on each screen), resolve serials,
  the texture cache's per-frame checks, the upload ring and descriptor allocation, `work::g_file` (the register file
  the replay rewinds), and the globals `g_tripleView` / `g_stereoReplay`. Two screens recording at once would race on
  all of it; each screen would need its own copy of every main-view surface and resolved image, and those would need
  separate state machines: a large refactor of the renderer core.
- The GPU runs the three passes one after another anyway (one queue); only CPU recording would overlap.
- Session 37 measured parallel recording on this draw thread: draw workers -7.6% (pieces ~2 us a draw vs ~1 us
  serial: cold per-thread caches, register-file snapshots, wake-ups), and the spliced-pieces experiment was dropped as
  slower. Whole screens per thread avoid the per-piece snapshots but not the cold caches, and CPUs with 4-6 cores
  (Steam Deck) are already saturated.
- Best case on the 9800X3D: frame time = max(centre, side) instead of the sum, so maybe ~1.6-2x; at the cost above.

**What should work better (in order):**
1. **Per-screen cull from last frame's GPU answers** (small, ReGPU only): Hyper's draw cull (`renderer.cpp`
   `HyperCull`, patch 77) already counts each draw's samples with an occlusion query and skips a draw that produced
   none *before* its pipeline, constants and textures are looked up (a culled draw costs no CPU), retesting every 4th
   frame. Key it by screen (add the triple slot to the draw key) and make the main-view draws of all three passes
   eligible: each pass then drops what lies off its screen. Needed: `kPerFrame` (4,096 queries) raised for ~9,000
   draws; limited to depth-tested opaque draws (blended ones stay, as in Hyper). Visible risk: an object entering a
   screen while culled appears up to ~3 frames late (probe retests avoid blinking but not the delay); at 200 fps that
   is ~15 ms, mostly at the side screens' inner edges, where objects come from the centre screen. Opt-in launcher
   toggle (perf options rule). Estimate: 9,000 -> ~5,500-6,500 draws, ~130 -> ~170-200 fps (to measure).
2. **FM3's own object cull per screen** (lossless, game RE): find FM3's frustum test on its scene objects (the one
   `FM3_TRIPLE_NARROW` showed: narrowing the camera dropped buildings and cars), run it against the three screen
   frustums and pass a per-object screen mask to ReGPU (a tag in the command stream, as the VR pose tags do); the
   replays skip draws whose mask excludes their screen, no delay, no GPU queries. Same gain as 1 without the pop-in, plus
   the centre pass loses the side-only objects. The same hook point is where the open triple shadow shimmer fix belongs
   (fit FM3's shadow frustum to the centre screen while culling keeps the wide view), so the two could share the RE work.
3. **View instancing (SV_ViewID), long shot:** one draw call renders all three screens (one wide surface, three
   viewports), so the draw thread pays once per draw (~300 fps class) and the GPU runs vertices three times. It needs the
   main-view surfaces, resolves and every screen-space post pass made three-wide with per-view texture coordinates,
   plus a ViewID path in every translated shader: very large, and FM3's post passes that compute coordinates from the
   pixel position make it fragile.

**Also:** measure first on a triple grid boot (`FM3_TRIPLE=1 FM3_VR=off FM3_RESOLUTION=3840x720`, `tools/perf/threads.ps1`,
the light perf log): the draw-thread share and the fraction of each side pass's draws that produce no samples
(`REGPU_HYPER_CULL_PASSES=1`, `REGPU_TRACE_HYPER_CULL`) give the real ceiling for 1 and 2.

## More ways to optimise (session 45, 2026-11-19)

Written after the experimental branch (EXPERIMENTAL.md), at the user's request. Where FM3 stands:
- **Races on the user's PC are draw-thread bound** above ~2,400 draws (100% busy, ~1.1-1.3 us a draw).
- **4K, the iGPU and the Steam Deck are GPU-bound.**
- **4-core CPUs** are short of cores for the draw thread, the command processor and the game's own threads.

The experimental branch ruled out:
- the GPU-constants rework (correct, no faster);
- a previous-draw state cache (10-15% of draws);
- PGO of the game code (no gain);
- further ReXenon options (inside the 3-10% code-placement noise).

The ideas left, by what they help:

### Draw thread (races on most PCs)
1. **FM2's draw-path cuts of 15 Nov.** In FM2's own ReGPU copy, commits `bee437d9c` ("cut per-draw copies and locked
   ops", FX-8350 +12% fps) and `0b2a10831` ("round 3", FX +6.6%). Each has a switch back to the old way. Missing here:
   - texture slot bindings that survive resolves: ours clear at every `g_resolveEpoch++`, and FM3 resolves many times
     a frame;
   - small front caches before the shader, pipeline and fetch-variant map lookups (GetPipeline + MakePipelineKey +
     GetShader + the shader map ~4% of our draw thread);
   - shader loads comparing only the words that matter, with a code cache per context (our `FrameOnShaderLoad`
     memcmp 1.5%);
   - repeated small vertex buffers served from a sticky area above the upload ring instead of copied every frame;
   - bool constants only for shaders that read them (loops done in patch `regpu-exp-lazy-loops`);
   - plain adds instead of locked ops where only the serial draw thread runs (`RingAlloc`'s compare-exchange alone
     1.3%).

   FM2 measured on an old FX; a modern CPU gains less. **Estimate here +3-8% where the draw thread limits.** Low risk,
   each piece switchable and lossless.
2. **A frame-wide cache of translated draw state (new; ceiling measured).** `REGPU_EXP_TRACE_STATE` (patch
   `regpu-exp-repeat-trace`): **37.5-42.2% of race draws have the same whole state as an earlier draw in the frame**
   (render registers 0x2000-0x23FF, fetch/bool/loop constants, shaders), against 10-15% for the draw right before.
   That is the AI cars (same meshes and shaders, different transforms) and repeated scenery.
   - **Keyed by:** that state's hash plus the resolve and pass epochs.
   - **Reused:** the pipeline, texture bindings and descriptor indices, viewport, scissor, the non-float block parts
     and the index buffer view. Only the floats are written.
   - **The key must be cheap:** hashing 1,200 words a draw costs as much as it saves, so a Zobrist-style hash updated
     per changed register word as the draw thread applies the runs (the command processor already sends only the
     ~27% of words that change).
   - **Risk:** state derived from things outside the registers (texture contents, resolve images, native MSAA
     tables). Those must invalidate, or a draw shows stale textures.
   - **Estimate +10-20% of the draw thread if it works; medium-large.** Build it behind a switch with a check mode
     that translates both ways and compares.
3. **Thread pinning for 4-core CPUs** (FM2 `FM2_PIN=auto`, default since 16 Nov). Each guest thread is pinned to a
   core as it is created, and the host threads are kept on the spare ones. FM2: "about 10% on an FX, needs 4 cores".
   FH1R measured -1.3% on a modern CPU (session 22, dropped then). It could help the Steam Deck (4c/8t) and 4-core
   PCs. **Opt-in toggle; test at 2c/4t and 4c/8t affinity.**

### GPU (4K, iGPU, Steam Deck)
4. **4-entry sampler table** (PERF-PLAN L5, FM2 `ce5bf5a`): 2 sample instructions per fetch instead of ~8. FM2:
   213.8 -> 225.2 fps (+5.3%, RTX 4070 1440p). Root signature change, separate shader cache. Not built.
5. **X5 shader translator work** with RGA (`tools/rga_shaders.ps1`) on the hottest shaders (AI-car paint ~0.19 ms a
   car), and **L4 overdraw** (pixel-shader invocations per car draw: a depth pre-pass only pays if car pixels are
   shaded several times).
6. **Frame generation:** only where the frame rate is below the display's refresh.
   - **AMD Fluid Motion Frames 2 / NVIDIA Smooth Motion** need no code: a driver toggle (the HUD may wobble). Worth a
     line in the launcher's tooltips or docs for iGPU and Steam Deck players.
   - **FSR 3/4 frame generation** is large: a HUD-less image, mirror motion vectors, pacing; RESEARCH "Upscalers and
     frame generation".

### Larger
7. **A Vulkan renderer** (the FM2 port has one, from a contributor, since 11 Nov). On Linux and the Steam Deck it
   skips vkd3d-proton's D3D12-to-Vulkan translation. On Windows AMD it may cut driver cost per draw. A large port of
   FM2's backend into our ReGPU stack; read FM2's measurements first.

**Suggested order:** 1 (small, lossless, likely a few percent), then 2 behind a switch with a check mode (the
biggest measured ceiling), then 3 as a toggle; 4 for GPU-bound setups.

### Fable's review (session 45, a read-only consult with Claude Fable 5.2)
Fable read DrawImpl, RingAlloc, the upload and index paths, WorkerLoop, the CP loop, recorded_list.h, the HLSL
preamble and the generated ppc code, plus the docs. Nothing was edited or run, and the gains are its estimates. My
note on each follows in parentheses.

1. **Floats and ring writes on the replay thread.** The replay thread (recorded_list.h) keeps its own shadow register
   file from the same `kRegs` records, so the draw thread no longer gathers floats or writes the ring at all. Its
   per-draw record carries the log position, ring offsets, masks and the small non-float tail. Hooked, motion and
   stereo-replay draws stay on the old path. Estimate **10-18% of the draw thread on 6+ cores**; gate it by core
   count. Kill test: a picture-wrong switch that skips the float copies and ring writes; build only if us/draw falls
   by 0.15 or more. (Credible: the replay thread was ~23% busy at 2c/4t, so it has room on 8 cores. Unlike the
   GPU-constants tries, no PCIe crossing is added.)
2. **The pipeline may starve itself.**
   - `src/hooks/ring_wait.cpp` mode 2 (default) asks for 100 us waits on a high-resolution timer, which may give
     ~0.5 ms. It was judged neutral on a GPU-bound grid, never in a draw-thread-bound race.
   - `work::WaitHead` sleeps with no spin.
   - Test: a race A/B with `FM3_RING_WAIT=0`, and a histogram of the draw thread's waits.
   - Estimate 0-8%. (Free to test; do it first.)
3. **No pixel shader for depth-only draws whose pixel shader has no effect.** Mode 5, alpha test off, no
   alpha-to-mask, no depth export, no kill or memexport. A null-PS pipeline, with the PS block, texture slots, second
   ring allocation and second root CBV all skipped. ~35-40% of such a draw's cost; 5-7% of the draw thread if shadow
   and depth draws are ~20%. Lossless. Counter first. (Session 23 put the shadow map at ~16% of the draw thread, so
   plausible. Alpha-tested shadow casters such as foliage must stay excluded.)
4. **The frame-wide cache keyed per derived part**, not one whole-state key: surface/viewport/scissor,
   blend/depth/raster (pipeline key), fetch per used slot, bool/loop. The XOR deltas are computed in
   `work::LogRegs`, which already reads old and new values, and travel with the `kRegs` record. Hit rates per part
   should be far above 40%; estimate 8-15%. Test: per-group "changed / seen earlier in the frame" counters. (A better
   version of item 2 above.)
5. **A dense per-shader block layout:** the rank renumbering of patch 38 extended to vf/tinfo/tbias, the fixed tail
   first, VS+PS in one allocation. Each draw now reserves ~11.8 KB and writes 966 B over ~22-24 partial WC lines;
   dense would be ~16 full lines. Needs a preamble change (all shaders recompile). 2-5%. Test: write the same ~1 KB
   contiguously as an extra; if that adds under 1.5% while the scattered writes cost ~8%, build it.
6. **A "retail" DrawImpl** (`template <bool Debug>`): ~35 function-local `static LiveSwitch` guards and the
   debug/A-B blocks compiled out of the common copy, picked per frame. 2-4%, speculative.
7. **One fused recorded command per draw** (4-7 `Put` calls today), and look up the fetch-variant pipeline first
   instead of throwing away a GetPipeline result. 1-3%.
8. **iGPU:** `LoadGuest` in hlsl.cpp uses a ternary over two buffers (`gphys`/`gmem`), which may run both loads.
   Use an explicit `[branch]`, or pre-swap 8-in-32 data at copy time. Possibly 3-5% on the iGPU (vertex work was 5.3
   of 21.6 ms there). Check with RGA disassembly.
9. **CP cuts for 2-4 core CPUs:**
   - shader interning by address and verified content (shader loads copied twice, then memcmp'd);
   - no `ringMutex` and RPTR publish per packet;
   - a host-endian shadow register file (no bswap in `gpureg::Get` or the float copy).

   2-3% of the draw thread, 5-8% of the CP. Partly overlaps FM2's cuts.

Not pursued by Fable: hooking the guest's buffer locks (the write-watch trials set its ceiling), large pages (need a
privilege), `-march` (null), bundles/instancing for the AI cars (the cost is translation, not submission),
`non_argument_as_local` (noise). **Its order: 2 (free), counters for 3 and 4, kill tests for 1 and 5, then build 1
if its ceiling holds.**

## Cars from FM4, FH1 and FH2 (Xbox 360) as a mod (2026-12-04)
User: research adding the FM4, FH1 and Xbox 360 FH2 cars FM3 doesn't have, as a mod. No code yet.

**In short: it has been done, by the GPL-3.0 tool [ForzaStudio EVO](https://github.com/gandaina/ForzaStudio-EVO)**
(C#, WinForms, .NET Framework; after Mike Davis' Forza Studio 4.6; releases up to v0.0.8 beta, 2026-11-28, active).
Its "Import Car From Another Forza > For FM3" ports FM4, FH1, FH2 (and FM2) cars into FM3, and "Create DLC Package for
FM3" writes the result as an FM3 DLC package. Its author checked ported cars in game under Xenia (FH1 R8 GT, FH1 traffic
Durango and Yukon, six FM4 cars "as if made by T10"). Docs read (2026-12-04, copies in this session's scratchpad only):
`docs/PORT_FM4_TO_FM3.md`, `PORT_FH_TO_FM3.md`, `PORT_ALL_GAMES.md`, `CARBIN_ALL_GAMES.md`, `FH_vs_FM4_CARBIN.md`,
`SHADERS_OTHER_GAMES.md`, `DATABASE_RULES.md`, `DLC_INSTALL_WIZARD.md`. Byte-level notes also in
[ItsNotPaths/carbin-garage](https://github.com/ItsNotPaths/carbin-garage) (`docs/FM4_CARBIN_MASTER.md`,
`FORZA_LZX_FORMAT.md`). Our own readers: `Godot\frame-ir\FM3-FORMATS.md` + `tools/fm3_carbin.py`, `fm3unzip`.

**How many cars.** By zip name against FM3's 515 (Disc 1 + Disc 2 packs, `FM3-files`): FM4's Disc 1 alone has **91
cars FM3 lacks** (Autovista `_slod` copies left out; FM4 game files on this PC: `ReGPU-V\work\fm4vk\game`, Disc 1 only),
e.g. DMC-12, 599 GTO, F1 '93, Sesto Elemento, Z8, 190E, Starion, Firebird Trans Am, many 2011 hatchbacks. FM4's Disc 2 and
its DLC add more (not on this PC). FH1 has 179 car zips, FH2 (360) 219 (EVO's counts), part of them FM3 lacks. A few
"missing" names are in packs FM3 has under the same name (FM3's own 458 = `FER_F142_10` in Hot Holidays): EVO checks
that (`DlcCatalog.PackOf`).

**What a port has to change (all measured by EVO):**
- *Car zip:* same layout in FM3 and FM4 (livery masks, `maxdata.xml`, `carattribs.xml` copy as they are). Brakes
  lose the `_lod0` suffix; FM4's `versiondata.xml` / `buildnumber.txt` dropped. FH zips add `stripped_*` carbins (skip)
  and `physicsdefinition.bin`. FM3 has **no per-car tyres** (only `tireA/B/C`), so FM4/FH custom tyres have no form.
- *Model (`.carbin`):* the same object tree, other versions (ModelSettings 13 FM3 / 16 FM4 / 17 FH; body header 1 / 2 / 5;
  shader version 11 / 16 / 16). Vertices 40 bytes in FM3 (half positions, 11:11:10 normal, damage word inside the vertex)
  vs 32 in FM4 (s16 position, tangent quaternion) vs 28 in FH. FM4 → FM3 rewrite is within 1.5 mm (halves). FH goes
  through FM4's form (EVO `CarPortViaFm4`); FH damage words are offsets, not directions: rebuilt, not converted.
  FM4 aftermarket wheels' rim morph table must be baked into the geometry.
- *Materials = FM3 shader techniques* (`shaders_v11.fxobj`, 185). FM4 has 148 techniques FM3 lacks, FH 58 more (light
  kinds, number plates, `*_traffic`); an unknown name draws black, so each needs a rename to an FM3 material (EVO's
  review grid). The user's own note (`..\FM4-3 backport.txt`): with the wrong vertex-shader bytes the car's shadow blacks
  out the whole car: this header/material step.
- *Textures (`.xds`):* same sizes; FM4 re-encodes colour for the 360 gamma curve (header byte 31 `FE` vs FM3 `02`):
  undo it; DXN normal maps -> DXT1. FH adds `interior_emissive_lod0.xds`.
- *Database:* 27 car tables, ~99 rows a car (Data_Car, Data_CarBody, engine, drivetrain, upgrades, torque curves,
  CarPartPositions, aero, wheels, colours, strings). FM3 has 8 engine-upgrade levels to FM4's 4, plus CSC/DSC/manifold
  upgrades; one tyre and wing level fewer; PI and class remapped to FM3's scale; cockpit eye = part 4 + offset (FM4 part
  9). **New ids must sit above FM3's base + DLC maxima** (engine 772, drivetrain 716, wheel 10867) and be free in every
  installed pack: EVO's two 458s crashed when bought from ids inside FM3's pack range and dangling aero rows.
- *Also:* strings (`Data_Car.str`, 16 languages), thumbnail (512x256 in `UI\Textures.zip`, or a pack's Thumbnails zip),
  digital dash (FM3 `Media\DigitalGauges`, .fbf 0x3EE vs FH 0x3F0; a few dashes use properties FM3 lacks: left out),
  engine sound (FM4's DSP blocks dropped), new makes.

**Routes for us:**
1. **EVO as the converter, our launcher installs the result (recommended first).** The player runs EVO (their download,
   GPL, separate program), points it at their own FM4/FH discs and an FM3 game folder, builds an FM3 DLC package, and
   installs it with our Play tab's **Downloadable content** tile (it reads `CON `/`LIVE`/`PIRS` packages, unsigned is
   fine, every licence bit is granted). Nothing of EVO's or the other games' ships with us. Our work: test one package end
   to end, then fix what differs from Xenia. Known risks: (a) EVO checks ids against packages in a **Xenia content
   folder** (STFS files); ours are unpacked folders in `<user>\dlc`, so it may not see Disc 2 / the four extra packs:
   point it at the original package files, or teach it (upstream) our layout; (b) our pack merge runs as INSERT OR
   IGNORE (`part_records.cpp`): a clashing row is silently kept from the base, which hides exactly the id clashes that
   crashed EVO's 458s: log clashes from non-official packs loudly, maybe warn in the launcher; (c) EVO needs Forza Studio's
   `xds.dll` and the 360 SDK's `xcompress.dll` (not redistributable; the user has a copy in `..\forza studio`);
   (d) with PFP-3 on, ported cars carry stock-FM3 data, not PFP-3's (fine, but say so).
2. **Our own converter in the launcher (MIT, clean-room from the docs).** Everything above: carbin reader/writer for
   three versions, texture gamma + DXN -> DXT1 re-encode, LZX or stored zips (whether FM3 accepts method-0 car zips is
   untested: one mod-folder test), database mapping incl. PI/handling/upgrade levels, strings, thumbnails, dashes,
   sound, the material review. Many sessions (EVO took about a month of daily work, most of it data mapping). Only worth it
   if route 1 can't be made reliable or the player experience needs one-click installs.
3. Loose-file mod folder instead of a package: no. New car zips, string tables and thumbnails fit a DLC package's own
   mount points (`zipmount.xml`, a priority-65 content zip, `*_merge.slt`), which our runtime already serves.

**First step (needs the user):** download EVO v0.0.8 (ask first; check it before running), port one FM4 car the user
owns, build an FM3 package, install it through the launcher in the test folder (`out\user-issues`), check the log for
merge clashes, buy and drive it.
