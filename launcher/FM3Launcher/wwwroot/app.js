"use strict"
// The launcher's page: state from the host (Bridge.cs) drawn; every change saved back to settings.ini.

const $ = (id) => document.getElementById(id)
let state = null
let customFps = false // "Custom…" picked in the Max FPS list
let nextId = 1
const pending = new Map()
const PAGES = ["play", "profiles", "mods", "graphics", "vr", "triple", "igpu", "wheel", "settings", "updates", "about"]
// The speed presets: ReGPU's Hyper presets (session 43; settings.ini perf_preset; src/gpu_host.cpp ApplyPerfPreset), sharpest first.
const DRAW_CUTS = " Also turns on the draw-cutting options: one tile, half-rate shadows, mirror and reflections, lower detail for distant cars."
const PRESETS = [
  { value: "off", name: "Off", note: "Everything drawn as the console does." },
  { value: "mild", name: "Mild", note: "The 3D scene drawn at half size (upscaled with FSR 1) and 4x texture filtering." + DRAW_CUTS },
  { value: "low", name: "Low", note: "The 3D scene at 35% with a plain one-pass upscale and 2x texture filtering." + DRAW_CUTS },
  { value: "extreme", name: "Extreme", note: "The 3D scene at its smallest (33%), plain upscale, 2x texture filtering. The softest." + DRAW_CUTS },
  { value: "potato", name: "Potato", note: "Full resolution: faster shaders (same picture), tiny far objects skipped, no texture filtering boost. Made for integrated GPUs: on the Ryzen 9800X3D's graphics +20%." + DRAW_CUTS },
  { value: "auto", name: "Auto", note: "Potato on an integrated GPU (built into the processor), Off on a graphics card." },
]
const CULL_CHOICES = [{ value: -1, name: "As the speed preset says" }, { value: 0, name: "Off" }, { value: 64, name: "64 pixels (subtle)" }, { value: 256, name: "256 pixels (Potato)" }]
const TEXTURE_BUDGETS = [{ value: "512", name: "512 MB (8 GB PCs)" }, { value: "1024", name: "1 GB (default)" }, { value: "2048", name: "2 GB" }, { value: "0", name: "No limit" }]
const COMPILE_CHOICES = [{ value: "auto", name: "Automatic" }, { value: "0", name: "No limit" }, { value: "1", name: "One at a time" }, { value: "2", name: "Two at a time" }]
// Mild and up turn these on by themselves (src/gpu_host.cpp ApplyPerfPreset): shown on and locked there; Off and
// Turbo leave them to their own switches.
const PRESET_OPTIONS = ["oneTile", "halfRateMirror", "halfRateShadows", "halfRateReflections", "carLodFar"]
const SWITCHES = ["pcText", "nativePads", "mouse", "vsync","vrCameraMotion", "vrPace", "anisotropy", "anisoFromGame", "carLodFar", "hudEdges", "hideShaderOverlay", "fpsPanel", "timer", "debugServer", "legacyDx12", "perfLog", "perfLogLight", "drawWorkers", "asyncPresent", "vramUploadRing", "dxcShaders", "eqaa", "oneTile", "halfRateMirror", "halfRateShadows", "halfRateReflections", "engineCrossfade", "telemetryOut", "stageB", "skipIntro", "updateCheck", "quickRace", "gridTest", "hyperShaderCuts", "igpuRootSig11", "igpuSpecConstants", "igpuHalfRegs", "igpuUmaNoArena", "igpuUmaTextures"]

// ---- host calls

if (host) host.addEventListener("message", (e) => {
  const m = e.data
  if (m.event === "wheel") return typeof wheelEvent === "function" && wheelEvent(m.data) // wheel.js
  if (m.event === "disc2") return disc2Progress(m.data)
  if (m.event === "dlc") return dlcProgress(m.data)
  if (m.event === "pfp3") { $("pfp3-status").className = "status"; $("pfp3-status").textContent = m.data.text; return }
  if (m.event === "disc1") return disc1Progress(m.data)
  if (m.event === "benchmark") return benchProgress(m.data)
  if (m.event === "update") return updateProgress(m.data)
  const p = pending.get(m.id)
  if (!p) return
  pending.delete(m.id)
  m.ok ? p.resolve(m.result) : p.reject(new Error(m.error))
})

function call(cmd, args) {
  if (!host) return Promise.reject(new Error("Not running inside the launcher."))
  const id = nextId++
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject })
    host.postMessage({ id, cmd, args })
  })
}

// ---- helpers

function el(tag, cls, text) {
  const e = document.createElement(tag)
  if (cls) e.className = cls
  if (text !== undefined) e.textContent = text
  return e
}
function size(bytes) {
  if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(2) + " GB"
  if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + " MB"
  return Math.max(1, Math.round(bytes / 1024)) + " KB"
}
function toast(text, good) {
  const t = $("toast")
  t.textContent = text
  t.className = "toast" + (good ? " good" : "")
  t.hidden = false
  clearTimeout(toast.timer)
  toast.timer = setTimeout(() => { t.hidden = true }, 5000)
}
function confirmBox(title, text, yes) {
  return askBox(title, text, yes).then((v) => v !== null)
}
// The same dialog with a text box (opts.input: its starting text): resolves to what was entered, or null when cancelled.
function askBox(title, text, yes, opts) {
  opts = opts || {}
  return new Promise((resolve) => {
    $("confirm-title").textContent = title
    $("confirm-text").textContent = text
    $("confirm-yes").textContent = yes || "OK"
    const input = $("confirm-input")
    input.hidden = opts.input === undefined
    if (!input.hidden) input.value = opts.input
    const box = $("confirm")
    box.hidden = false
    if (!input.hidden) { input.focus(); input.select() }
    const done = (ok) => {
      box.hidden = true
      input.onkeydown = null
      resolve(!ok ? null : !input.hidden ? input.value.trim() : true)
    }
    input.onkeydown = (e) => { if (e.key === "Enter") done(true); if (e.key === "Escape") done(false) }
    box.onclick = (e) => {
      const c = e.target.dataset && e.target.dataset.choice
      if (!c && e.target !== box) return
      done(c === "yes")
    }
  })
}
async function guarded(fn) {
  try { return await fn() } catch (e) { toast(e.message) }
}

// ---- tooltips: any element with data-tip, shown after a short hover

let tipTimer = 0
let tipFor = null
document.addEventListener("mouseover", (e) => {
  const t = e.target.closest && e.target.closest("[data-tip]")
  if (t === tipFor) return
  hideTip()
  if (!t) return
  tipFor = t
  tipTimer = setTimeout(() => showTip(t), 450)
})
document.addEventListener("mousedown", hideTip)
document.addEventListener("scroll", hideTip, true)
function showTip(t) {
  const tip = $("tooltip")
  tip.textContent = t.dataset.tip
  tip.hidden = false
  const r = t.getBoundingClientRect()
  const w = tip.offsetWidth, h = tip.offsetHeight
  let x = r.left + Math.min(r.width / 2, 120) - 20
  let y = r.bottom + 8
  if (y + h > innerHeight - 8) y = r.top - h - 8
  x = Math.max(8, Math.min(x, innerWidth - w - 8))
  tip.style.left = x + "px"
  tip.style.top = y + "px"
  requestAnimationFrame(() => tip.classList.add("on"))
}
function hideTip() {
  clearTimeout(tipTimer)
  tipFor = null
  const tip = $("tooltip")
  tip.classList.remove("on")
  tip.hidden = true
}

// ---- Video memory estimate (GitHub #11): the render surfaces grow with width x height x supersampling^2 x MSAA.
// Fitted to fm3.log memory lines: 1440p 4x ~5.8 GB, 3440x1440 4x with 2x supersampling ~12.4 GB, 1440p 1x ~3.7 GB.
// Same render size and scene scale as fm3.exe (src/settings.cpp RenderSize / SceneScale).
function vramEstimateMb(set) {
  let [w, h] = String(set.resolution || "1280x720").split("x").map(Number)
  if (!w || !h) return 0
  let [aw, ah] = /^\d+:\d+$/.test(set.aspect || "") ? set.aspect.split(":").map(Number) : [w, h]
  if (aw * 9 < ah * 16) { aw = 16; ah = 9 }
  if (w * ah > h * aw) w = Math.floor(h * aw / ah) & ~1
  else h = Math.floor(w * ah / aw) & ~1
  const fsrAa = set.upscaler === "fsr3" || set.upscaler === "fsr4" || set.upscaler === "xess"
  let msaa = Number(set.msaa) || 1
  if (fsrAa || set.aa === "taa") msaa = 1
  const scale = set.upscaler !== "off" ? [1, 1 / 1.5, 1 / 1.7, 0.5, 1 / 3][Math.min(4, Math.max(0, set.upscale | 0))] : (Number(set.ssaa) || 1)
  const samples = w * scale * h * scale * msaa
  return 3500 + samples * 120 / 1048576
}
function renderVram(set, gpus) {
  const e = $("vram-hint")
  if (!e) return
  const est = vramEstimateMb(set)
  const withMem = (gpus || []).filter((g) => g.memoryMb >= 1024)
  const card = set.gpu ? withMem.find((g) => g.value === set.gpu) : withMem.reduce((a, g) => (!a || g.memoryMb > a.memoryMb ? g : a), null)
  const gb = (mb) => (mb / 1024).toFixed(1)
  e.className = "hint vram-hint"
  if (!card) { e.textContent = `Video memory needed: about ${gb(est)} GB.`; return }
  const share = est / card.memoryMb
  e.textContent = `Video memory needed: about ${gb(est)} GB of ${gb(card.memoryMb)} GB.` +
    (share > 0.75 ? " Too much: Windows keeps part of the card for other programs, so the game will run out and drop to ~16 fps. Lower supersampling first, then MSAA." :
     share > 0.6 ? " Close to the card's limit: with other programs open the game can drop to ~16 fps. Lower supersampling or MSAA if it does." : "")
  if (share > 0.75) e.classList.add("bad")
  else if (share > 0.6) e.classList.add("warn")
}

// ---- tabs

function showPage(name) {
  for (const p of PAGES) $("page-" + p).hidden = p !== name
  $("tabs").dataset.shown = name
}
$("tabs").onclick = (e) => {
  const b = e.target.closest("button")
  if (!b) return
  for (const t of $("tabs").children) t.classList.toggle("on", t === b)
  showPage(b.dataset.tab)
  // The Wheel stuff tab's live view runs only while it is open (wheel.js).
  if (b.dataset.tab === "wheel") wheelShow()
  else wheelHide()
  if (b.dataset.tab === "profiles") loadProfiles()
  else if (b.dataset.tab === "settings" || b.dataset.tab === "mods") refresh()
}

// The title opens the About page (no tab of its own).
$("brand").onclick = () => {
  for (const t of $("tabs").children) t.classList.remove("on")
  wheelHide()
  showPage("about")
}
$("brand").onkeydown = (e) => { if (e.key === "Enter" || e.key === " ") $("brand").onclick() }

// The selected profile's actions, in a pop-up opened from under the list.
$("prof-manage").onclick = () => { $("prof-modal").hidden = false }
$("prof-modal-close").onclick = () => { $("prof-modal").hidden = true }
$("prof-modal").onclick = (e) => { if (e.target === $("prof-modal")) $("prof-modal").hidden = true }

// ---- drawing

function fill(select, items, value) {
  select.replaceChildren()
  for (const it of items) {
    const o = el("option", "", it.name)
    o.value = String(it.value)
    select.append(o)
  }
  select.value = String(value)
  if (select.selectedIndex < 0 && select.options.length) select.selectedIndex = select.options.length - 1
}

// Options the renderer of the next start doesn't have are greyed out with the reason (Vulkan is the default since
// 21 Nov 2026; the Legacy DX12 renderer is the toggle in Settings > Testing). The settings keep their values, so they
// come back when the other renderer is picked.
const VULKAN_LACKS = {
  eqaa: "Not on Vulkan: EQAA needs AMD's mixed-sample extension, which the Vulkan renderer doesn't use yet. Works with the Legacy DX12 renderer.",
  dxcShaders: "Vulkan always compiles with DXC (or ReGPU's own SPIR-V translator): this choice is for the Legacy DX12 renderer.",
  igpuRootSig11: "Direct3D 12 root signatures: only for the Legacy DX12 renderer.",
  igpuUmaTextures: "Not on Vulkan yet (its texture uploads differ): only for the Legacy DX12 renderer.",
}
function applyBuild(s) {
  const legacy = s.build.legacy
  for (const [id, why] of Object.entries(VULKAN_LACKS)) {
    const b = $(id)
    const row = b.closest(".toggle-row")
    if (row && !row.dataset.tip0) row.dataset.tip0 = row.dataset.tip || ""
    const lacks = !legacy
    b.disabled = lacks
    if (row) {
      row.classList.toggle("na", lacks)
      row.dataset.tip = lacks ? why : row.dataset.tip0
    }
  }
  if (!legacy) $("igpuHalfRegs").title = "On Vulkan only a precision hint to the driver: its effect hasn't been measured"
  // FSR 3/4 and XeSS need their DLLs beside the exe that will run.
  for (const opt of $("upscaler").options) {
    const missing = (opt.value === "fsr3" || opt.value === "fsr4") ? !s.build.fsr : opt.value === "xess" ? !s.build.xess : false
    opt.disabled = missing
    if (missing && !opt.text.endsWith(" (not in this build)")) opt.text += " (not in this build)"
  }
  const lb = $("legacyDx12"), lr = lb.closest(".toggle-row")
  if (lr && !lr.dataset.tip0) lr.dataset.tip0 = lr.dataset.tip || ""
  lb.disabled = !s.build.legacyAvailable && !s.settings.legacyDx12
  if (lr) {
    lr.classList.toggle("na", lb.disabled)
    lr.dataset.tip = lb.disabled ? "The Legacy DX12 build isn't installed (build\\legacy\\fm3.exe, or legacy-dx12\\fm3.exe in an install)." : lr.dataset.tip0
  }
}

function render() {
  const s = state, set = s.settings, o = s.options
  $("version").textContent = "Version " + s.version + " · native PC port"
  renderShare()

  const chips = $("chips")
  chips.replaceChildren()
  const chip = (cls, text, tip) => { const c = el("span", "chip " + cls); c.append(el("span", "dot"), text); if (tip) c.dataset.tip = tip; chips.append(c) }
  chip(s.checks.game ? "ok" : "bad", s.checks.game ? "Game files" : "Game files missing", "The files of Disc 1 in the game folder.")
  chip(s.checks.running ? "warn" : "ok", s.checks.running ? "Game running" : "Not running")

  // graphics page
  // A card the settings name but the system no longer has stays listed (the game falls back to the default one).
  const gpus = [{ value: "", name: "Automatic (Windows' choice)" }, ...o.gpus]
  if (set.gpu && !gpus.some((g) => g.value === set.gpu)) gpus.push({ value: set.gpu, name: set.gpu + " (not found)" })
  fill($("gpu"), gpus, set.gpu || "")
  fill($("resolution"), o.resolutions.map((r) => ({ value: r, name: r.replace("x", " × ") })), set.resolution)
  fill($("aspect"), o.aspects, set.aspect)
  const custom = customFps || !o.fps.includes(set.maxFps)
  fill($("maxFps"), [...o.fps.map((f) => ({ value: f, name: f + " fps" })), { value: "custom", name: "Custom…" }], custom ? "custom" : set.maxFps)
  $("customFpsField").hidden = !custom
  if (document.activeElement !== $("customFps")) $("customFps").value = set.maxFps
  fill($("msaa"), o.msaa, set.msaa)
  // Edge filter, supersampling, EQAA (session 36). TAA is off under FSR 3 (it does its own); SSAA not with an upscaler
  // (fm3.exe turns it off, src/settings.cpp); EQAA only means something with MSAA.
  fill($("aa"), o.aa, set.aa)
  if (o.vrModes) fill($("vrMode"), o.vrModes, set.vrMode)
  {
    // Resolutions of the VR and Triple screens tabs' own runs ("same" = the Graphics tab's).
    const same = [{ value: "same", name: `Same as Graphics (${set.resolution})` }]
    fill($("vrResolution"), same.concat(o.resolutions.map((r) => ({ value: r, name: r }))), set.vrResolution)
    fill($("tri-res-pick"), same.concat((o.tripleResolutions || []).map((r) => ({ value: r, name: r }))), set.tripleResolution)
    $("tri-full").classList.toggle("on", !!set.tripleFullscreen)
  }
  if (o.tripleFov) fill($("tripleFov"), o.tripleFov, set.tripleFov)
  if (o.vrEyeLimit) fill($("vrEyeLimit"), o.vrEyeLimit, set.vrEyeLimit)
  // Linux (Runner.cs): how the game runs; hidden on Windows.
  $("linux-panel").hidden = !state.linux
  if (state.linux) {
    fill($("linuxRunner"), state.linux.runners, set.linuxRunner)
    if (document.activeElement !== $("linuxProton")) $("linuxProton").value = set.linuxProton || ""
    if (document.activeElement !== $("linuxPrefix")) $("linuxPrefix").value = set.linuxPrefix || ""
    $("linuxProtons").innerHTML = state.linux.protons.map((p) => `<option value="${p.replace(/"/g, "&quot;")}">`).join("")
    $("linux-now").textContent = `Next start: ${state.linux.resolved} (${state.linux.detail}), prefix ${state.linux.prefix}`
  }
  fill($("ssaa"), o.ssaa, set.ssaa)
  const noSsaa = set.upscaler !== "off"
  $("ssaa").disabled = noSsaa
  $("ssaaField").classList.toggle("off", noSsaa)
  $("eqaaRow").classList.toggle("off", set.msaa <= 1)
  renderVram(set, gpus)
  fill($("upscaler"), o.upscalers, set.upscaler)
  // FSR 3 does its own anti-aliasing: fm3.exe turns MSAA off under it (src/settings.cpp), so it's greyed out here.
  const fsrAa = set.upscaler === "fsr3" || set.upscaler === "fsr4" || set.upscaler === "xess"
  const taaAa = !fsrAa && set.aa === "taa" // (TAA's temporal path is single-sampled: fm3.exe sets MSAA to 1x)
  const mf = $("msaaField")
  if (!mf.dataset.tip0) mf.dataset.tip0 = mf.dataset.tip
  $("msaa").disabled = fsrAa || taaAa
  mf.classList.toggle("off", fsrAa || taaAa)
  mf.dataset.tip = fsrAa ? "Off while FSR 3, FSR 4 or XeSS is on: it handles anti-aliasing itself."
    : taaAa ? "Off with the TAA edge filter: TAA works on a single-sampled picture." : mf.dataset.tip0
  fill($("upscale"), o.upscale, set.upscale)
  fill($("sharpening"), o.sharpening, set.sharpening)
  $("upscaleField").hidden = set.upscaler === "off"
  $("sharpeningField").hidden = set.upscaler === "off" || set.upscaler === "bilinear"
  for (const b of $("display").children) b.classList.toggle("on", (b.dataset.full === "1") === set.fullscreen)
  for (const k of SWITCHES) $(k).classList.toggle("on", !!set[k])
  const preset = Math.max(0, PRESETS.findIndex((p) => p.value === set.perfPreset))
  if (document.activeElement !== $("perfPreset")) $("perfPreset").value = preset
  $("perfPreset-v").textContent = PRESETS[preset].name
  $("perfPreset-note").textContent = PRESETS[preset].note
  // iGPU tab
  fill($("hyperCull"), CULL_CHOICES, set.hyperCull)
  fill($("igpuCompileThreads"), COMPILE_CHOICES, set.igpuCompileThreads)
  fill($("igpuTextureBudget"), TEXTURE_BUDGETS, set.igpuTextureBudget)
  $("igpuHalfRegs").title = set.dxcShaders ? "" : "Needs the DXC shader compiler (Settings) to have an effect"
  const presetOptions = preset >= 1 && PRESETS[preset].value !== "auto" // (Mild onwards; Auto decides at the start)
  for (const k of PRESET_OPTIONS) {
    const b = $(k)
    if (presetOptions) b.classList.add("on")
    b.disabled = presetOptions
    b.title = presetOptions ? `On in the ${PRESETS[preset].name} speed preset` : ""
  }
  applyBuild(s)

  // play page
  fill($("language"), o.languages.map((l) => ({ value: l.id, name: l.name })), set.language)
  if (o.buttonIcons) fill($("buttonIcons"), o.buttonIcons, set.buttonIcons)
  if (o.mouseSensitivity) fill($("mouseSensitivity"), o.mouseSensitivity, set.mouseSensitivity)
  if (o.deck) fill($("deck"), o.deck, set.deck)
  $("mouseSensitivity").disabled = !set.mouse
  $("lang-note").textContent = o.missingLanguages.length
    ? `Your disc also has ${o.missingLanguages.join(", ")} text. Those can't be picked yet.` : ""

  const named = (list, v) => (list.find((m) => m.value === v) || { name: "Off" }).name
  const lang = o.languages.find((l) => l.id === set.language)
  const aspect = o.aspects.find((a) => a.value === set.aspect)
  $("summary").replaceChildren()
  const line = (label, value) => { const d = el("div"); d.append(label + ": "); d.append(el("b", "", value)); $("summary").append(d) }
  line("Profile", set.profile || "Player")
  line("Renderer", s.build.legacy ? "Legacy DX12 (Direct3D 12)" : "Vulkan")
  line("Display", `${set.resolution.replace("x", " × ")}, ${set.fullscreen ? "fullscreen" : "windowed"}${aspect && set.aspect !== "auto" ? ", " + aspect.name : ""}`)
  if (set.gpu) line("Graphics card", set.gpu)
  line("Frame rate", `${set.maxFps} fps cap, VSync ${set.vsync ? "on" : "off"}`)
  const aaParts = [fsrAa ? (set.upscaler === "fsr4" ? "FSR 4" : "FSR 3") : `MSAA ${named(o.msaa, set.msaa)}`]
  if (set.aa !== "off" && !(fsrAa && set.aa === "taa")) aaParts.push(named(o.aa, set.aa).split(" (")[0])
  if (set.ssaa !== "1" && set.upscaler === "off") aaParts.push(`SSAA ${set.ssaa}x`)
  if (set.eqaa && set.msaa > 1) aaParts.push("EQAA")
  line("Anti-aliasing", aaParts.join(", "))
  if (set.upscaler !== "off") line("Upscaling", `${named(o.upscalers, set.upscaler)}, ${named(o.upscale, set.upscale)}`)
  if (preset) line("Speed preset", PRESETS[preset].name)
  const testing = [set.timer ? "timer" : "", set.debugServer ? "debug server" : "", set.perfLog ? "performance log" : "", set.perfLogLight ? "light performance log" : ""].filter(Boolean)
  if (testing.length) line("Testing", testing.join(", "))
  line("Language", lang ? lang.name : "English")
  if (o.buttonIcons && set.buttonIcons && set.buttonIcons !== "xbox") line("Button icons", named(o.buttonIcons, set.buttonIcons))

  const cl = $("checklist")
  cl.replaceChildren()
  const item = (ok, text) => { const d = el("div", "check-item " + (ok ? "ok" : "bad")); d.append(el("span", "dot"), text); cl.append(d) }
  item(s.checks.exe, s.checks.exe ? "fm3.exe found" : "fm3.exe is missing: build it first (README.md)")
  item(s.checks.game && s.checks.media, !s.checks.game ? "Game files missing: choose the game folder" : s.checks.media ? "Game files found" : "The game folder has no Media folder")
  item(s.shaders.exists, s.shaders.exists ? `Shaders compiled (${s.shaders.shaders.toLocaleString()})` : "The first start compiles shaders")
  if (s.mods && s.mods.profile.mismatch)
    for (const c of s.mods.profile.checks.filter((c) => c.chosen !== c.profileVariant))
      item(false, `${s.mods.profile.profile} was played with ${c.title} ${c.profileName}: now ${c.chosen === "off" ? "off" : "another mode"} (Mods tab)`)
  $("launch").disabled = !s.checks.exe || !s.checks.game || s.checks.running
  $("launch").textContent = s.checks.running ? "Running" : "Play"
  for (const [id, label] of [["vr-launch", "Play in VR"], ["tri-launch", "Play on triple screens"]]) {
    $(id).disabled = $("launch").disabled
    $(id).textContent = s.checks.running ? "Running" : label
  }

  // game tile
  $("gameFolder").value = s.paths.gameDir
  $("gameFolder").placeholder = s.paths.gameDefault
  for (const id of ["gameBrowse", "gameReset"]) {
    $(id).disabled = s.paths.gameFromEnv
    if (s.paths.gameFromEnv) $(id).dataset.tip = "FM3_GAME_DIR is set (launcher.cmd, play.cmd): it decides the game folder."
  }
  renderTile()
  renderDisc2()
  renderDlc()
  renderMods()
  if (window.tripleRender) tripleRender() // the Triple screens page (triple.js)

  // settings page
  const st = $("shader-stats")
  st.replaceChildren()
  const stat = (n, l) => { const d = el("div", "stat"); d.append(el("div", "n", n), el("div", "l", l)); st.append(d) }
  stat(s.shaders.exists ? s.shaders.shaders.toLocaleString() : "0", "compiled shaders")
  stat(s.shaders.exists ? size(s.shaders.bytes) : "-", "on disk")
  stat(s.shaders.built ? new Date(s.shaders.built).toLocaleDateString() : "-", "pipelines saved")
  stat(s.shaders.exists ? "Ready" : "Empty", "state")
  $("shaders-delete").disabled = !s.shaders.exists || s.checks.running
  $("shaders-rebuild").disabled = s.checks.running || !s.checks.exe || !s.checks.game

  const f = $("folders")
  f.replaceChildren()
  for (const [k, v] of [["Install", s.paths.root], ["Game", s.paths.exe], ["Game files", s.paths.gameDir], ["User data", s.paths.user], ["Log", s.paths.log]])
    f.append(el("div", "k", k), el("div", "v", v))
}

// ---- the Game tile: what it shows, and the busy / done / error states of a check

let tileBusy = null // null: showing the game folder's state; else "busy" | "done" | "err"
let tileTimer = 0
function tileSet(cls, text) {
  const t = $("tile-game")
  tileBusy = cls
  t.classList.remove("busy", "done", "err", "indet")
  t.classList.add(cls)
  if (cls === "busy") t.classList.add("indet")
  const s = $("tile-game-status")
  s.textContent = text
  s.className = "tile-status " + (cls === "done" ? "ok" : cls === "err" ? "err" : "")
}
function tileReset() {
  clearTimeout(tileTimer)
  tileBusy = null
  $("tile-game").classList.remove("busy", "done", "err", "indet")
  renderTile()
}
function tileDone(text, good) {
  tileSet(good ? "done" : "err", (good ? "✓ " : "✕ ") + text)
  clearTimeout(tileTimer)
  tileTimer = setTimeout(tileReset, good ? 7000 : 12000)
}
function renderTile() {
  if (tileBusy) return
  const c = state.checks, x = c.xex
  const e = $("tile-game-status")
  e.textContent = !c.game ? "No game files yet: choose the folder with Disc 1's files"
    : x === "ok" ? "✓ Forza Motorsport 3 Ultimate Collection (USA) ✓"
    : x === "mismatch" ? "⚠ default.xex doesn't match the one this port is built from"
    : "✓ Game files found (not checked yet)"
  e.className = "tile-status " + (!c.game ? "bad" : x === "mismatch" ? "err" : "ok")
}
async function runTile(fn) {
  if (tileBusy === "busy") return toast("Still working on the last one.")
  tileSet("busy", "Checking…")
  try { await fn() } catch (e) { tileDone(e.message, false) }
}

// ---- settings changes

let saveTimer = 0
function change(patch) {
  Object.assign(state.settings, patch)
  render()
  clearTimeout(saveTimer)
  saveTimer = setTimeout(() => guarded(async () => {
    try { state = await call("save", state.settings) } finally { saveTimer = 0 }
    render()
  }), 250)
}
$("resolution").onchange = (e) => change({ resolution: e.target.value })
$("aspect").onchange = (e) => change({ aspect: e.target.value })
$("maxFps").onchange = (e) => {
  customFps = e.target.value === "custom"
  if (customFps) { render(); $("customFps").focus() } else change({ maxFps: +e.target.value })
}
$("customFps").onchange = (e) => {
  const f = Math.min(360, Math.max(30, Math.round(+e.target.value) || 60))
  e.target.value = f
  change({ maxFps: f })
}
$("msaa").onchange = (e) => change({ msaa: +e.target.value })
$("aa").onchange = (e) => change({ aa: e.target.value })
$("vrMode").onchange = (e) => change({ vrMode: e.target.value })
$("vrResolution").onchange = (e) => change({ vrResolution: e.target.value })
$("tri-res-pick").onchange = (e) => change({ tripleResolution: e.target.value })
$("tri-full").onclick = () => change({ tripleFullscreen: !state.settings.tripleFullscreen })
$("tripleFov").onchange = (e) => change({ tripleFov: e.target.value })
$("vrEyeLimit").onchange = (e) => change({ vrEyeLimit: e.target.value })
$("linuxRunner").onchange = (e) => change({ linuxRunner: e.target.value })
$("linuxProton").onchange = (e) => change({ linuxProton: e.target.value.trim() })
$("linuxPrefix").onchange = (e) => change({ linuxPrefix: e.target.value.trim() })
$("ssaa").onchange = (e) => change({ ssaa: e.target.value })
$("gpu").onchange = (e) => change({ gpu: e.target.value })
$("perfPreset").oninput = (e) => { const p = PRESETS[+e.target.value]; $("perfPreset-v").textContent = p.name; $("perfPreset-note").textContent = p.note }
$("perfPreset").onchange = (e) => change({ perfPreset: PRESETS[+e.target.value].value })
$("hyperCull").onchange = (e) => change({ hyperCull: +e.target.value })
$("igpuCompileThreads").onchange = (e) => change({ igpuCompileThreads: e.target.value })
$("igpuTextureBudget").onchange = (e) => change({ igpuTextureBudget: e.target.value })
// N7 (session 43): a small GPU's starting point (RESEARCH "Intel iGPUs"): 720p, no MSAA + FXAA, 60 fps cap, Potato.
$("igpuDefaults").onclick = () => {
  change({ resolution: "1280x720", msaa: 1, aa: "fxaa", maxFps: 60, perfPreset: "potato" })
  $("igpuDefaults-note").textContent = "Set: 1280x720, MSAA off, FXAA, 60 fps cap, Potato (see the Graphics tab)."
}
$("upscaler").onchange = (e) => change({ upscaler: e.target.value })
$("upscale").onchange = (e) => change({ upscale: +e.target.value })
$("sharpening").onchange = (e) => change({ sharpening: +e.target.value })
$("language").onchange = (e) => change({ language: +e.target.value })
$("buttonIcons").onchange = (e) => change({ buttonIcons: e.target.value })
$("mouseSensitivity").onchange = (e) => change({ mouseSensitivity: e.target.value })
$("deck").onchange = (e) => change({ deck: e.target.value })
$("display").onclick = (e) => { const b = e.target.closest("button"); if (b) change({ fullscreen: b.dataset.full === "1" }) }
for (const k of SWITCHES) $(k).onclick = () => change({ [k]: !state.settings[k] })

$("gameBrowse").onclick = () => runTile(async () => {
  const before = state.paths.gameDir
  state = await call("game.browse")
  render()
  if (state.paths.gameDir === before) return tileReset()
  tileDone("Game folder set: default.xex matches.", true)
})
// Disc 1 from its image (Disc1.cs): the tile shows the extraction's progress.
function disc1Progress(d) {
  if (/^\d+%$/.test(d.text)) {
    $("game-bar").style.width = d.text
    $("tile-game").classList.remove("indet")
    $("tile-game-status").textContent = "Extracting Disc 1… " + d.text
  } else $("tile-game-status").textContent = d.text
}
$("gameIso").onclick = () => runTile(async () => {
  $("game-bar").style.width = "0%"
  const r = await call("game.iso")
  $("game-bar").style.width = ""
  if (r === null) return tileReset()
  state = r
  render()
  tileDone("Disc 1 extracted: default.xex matches.", true)
})
// ---- Disc 2 content (Disc2.cs): installed packages, and installing them from the image or a folder

let disc2Busy = false
function renderDisc2() {
  if (disc2Busy || !state.disc2) return
  const list = state.disc2
  const n = list.filter((p) => p.installed).length
  const e = $("tile-disc2-status")
  e.textContent = n === list.length ? `✓ All ${n} packages installed` : n ? `${n} of ${list.length} packages installed` : "Not installed: the extra cars and tracks of Disc 2"
  e.className = "tile-status " + (n === list.length ? "ok" : n ? "err" : "bad")
  $("disc2-list").textContent = n ? list.filter((p) => p.installed).map((p) => p.title || p.name).join(" · ") : ""
  $("tile-disc2").classList.remove("busy", "done", "err")
}
function disc2Progress(d) {
  const e = $("tile-disc2-status")
  if (/^\d+%$/.test(d.text)) $("disc2-bar").style.width = d.text
  else { e.textContent = d.text; e.className = "tile-status" }
}
async function disc2Install(cmd) {
  if (disc2Busy) return toast("Still installing.")
  disc2Busy = true
  const tile = $("tile-disc2")
  tile.classList.add("busy")
  $("disc2-bar").style.width = "0%"
  try {
    const r = await call(cmd)
    disc2Busy = false
    if (r === null) return renderDisc2()
    state = r
    render()
    toast("Disc 2 content installed.", true)
  } catch (err) {
    disc2Busy = false
    renderDisc2()
    tile.classList.add("err")
    toast(err.message)
  }
}
$("disc2Iso").onclick = () => disc2Install("disc2.iso")
$("disc2Folder").onclick = () => disc2Install("disc2.folder")

// ---- Downloadable content (Disc2.Extras): packs that weren't on Disc 2, installed from their package files

let dlcBusy = false
function renderDlc() {
  if (dlcBusy || !state.dlc) return
  const list = state.dlc
  const e = $("tile-dlc-status")
  e.textContent = list.length ? `✓ ${list.length} ${list.length === 1 ? "pack" : "packs"} installed` : "None installed: DLC packs not on Disc 2 (optional)"
  e.className = "tile-status " + (list.length ? "ok" : "")
  $("dlc-list").textContent = list.map((p) => p.title || p.name).join(" · ")
  $("tile-dlc").classList.remove("busy", "done", "err")
}
function dlcProgress(d) {
  const e = $("tile-dlc-status")
  if (/^\d+%$/.test(d.text)) $("dlc-bar").style.width = d.text
  else { e.textContent = d.text; e.className = "tile-status" }
}
async function dlcInstall(cmd) {
  if (dlcBusy || disc2Busy) return toast("Still installing.")
  dlcBusy = true
  const tile = $("tile-dlc")
  tile.classList.add("busy")
  $("dlc-bar").style.width = "0%"
  try {
    const r = await call(cmd)
    dlcBusy = false
    if (r === null) return renderDlc()
    state = r
    render()
    toast("Content installed.", true)
  } catch (err) {
    dlcBusy = false
    renderDlc()
    tile.classList.add("err")
    toast(err.message)
  }
}
$("dlcFolder").onclick = () => dlcInstall("dlc.folder")
// ---- Mods tab (Mods.cs): one choice per mod group (settings.ini mod_<group>=<variant>), the active profile's mod
// flags (<profile>\mods.ini, written by fm3.exe), plain mod folders on / off

function modChoiceName(g, value) {
  const v = g && g.variants.find((x) => x.value === value)
  return v ? v.name : value === "off" ? "Off" : value
}
function renderMods() {
  const m = state.mods || { groups: [], plain: [], profile: { checks: [] } }
  const running = state.checks && state.checks.running
  const list = $("mods-list")
  list.replaceChildren()
  $("mods-none").hidden = m.groups.length > 0
  for (const g of m.groups) {
    const label = document.createElement("label")
    label.className = "field"
    label.dataset.tip = g.description || g.title
    const select = document.createElement("select")
    select.add(new Option("Off", "off"))
    for (const v of g.variants) select.add(new Option(v.name, v.value))
    select.value = g.variants.some((v) => v.value === g.chosen) ? g.chosen : "off"
    select.disabled = running
    label.append(el("span", "", g.title), select)
    const hint = el("div", "hint", "")
    const describe = () => {
      const v = g.variants.find((x) => x.value === select.value)
      hint.textContent = v ? v.description : "Off: the plain game."
    }
    describe()
    select.onchange = () => guarded(async () => {
      describe()
      const flag = m.profile.checks.find((c) => c.group === g.id)
      if (flag && select.value !== flag.profileVariant &&
          !await confirmBox(`${m.profile.profile} was played with ${flag.profileName}`, `Its save holds ${g.title} ${flag.profileName}'s cars and career. Playing it with ${modChoiceName(g, select.value)} can leave it in a mixed state. Pick another profile for that, or keep ${flag.profileName}.`, "Change anyway")) {
        select.value = g.chosen
        describe()
        return
      }
      state = await call("mods.choose", { group: g.id, variant: select.value })
      render()
      toast(`${g.title}: ${modChoiceName(g, select.value)}`, true)
    })
    list.append(label, hint)
  }

  const p = m.profile
  $("mods-profile-name").textContent = p.profile || ""
  const pl = $("mods-profile")
  pl.replaceChildren()
  if (!p.checks.length) pl.append(el("div", "empty", "Not played with any mod mode yet."))
  for (const c of p.checks) {
    const ok = c.chosen === c.profileVariant
    const how = c.how === "started" ? "started with it" : c.how === "converted" ? "converted (an existing save played with it)" : c.how === "switched" ? "switched from another mode" : ""
    const row = el("div", "check-item " + (ok ? "ok" : "bad"))
    const g = m.groups.find((x) => x.id === c.group)
    row.append(el("span", "dot"), `${c.title}: ${c.profileName}${how ? ", " + how : ""}${c.since ? " (" + c.since + ")" : ""}` +
      (ok ? "" : `. Now set to ${modChoiceName(g, c.chosen)}.`))
    pl.append(row)
  }
  $("mods-match").disabled = running || !p.mismatch

  const plain = $("mods-plain")
  plain.replaceChildren()
  if (!m.plain.length) plain.append(el("div", "empty", "None."))
  for (const x of m.plain) {
    const row = el("div", "toggle-row")
    const text = el("div", "")
    text.append(el("div", "toggle-title", x.name))
    const sw = el("button", "switch" + (x.on ? " on" : ""))
    sw.setAttribute("role", "switch")
    sw.setAttribute("aria-checked", x.on ? "true" : "false")
    sw.disabled = running
    sw.onclick = () => guarded(async () => {
      state = await call("mods.toggle", { name: x.name, on: !x.on })
      render()
    })
    row.append(text, sw)
    plain.append(row)
  }
}
let pfpBusy = false
async function pfpInstall(cmd) {
  if (pfpBusy) return toast("Still installing.")
  pfpBusy = true
  const st = $("pfp3-status")
  try {
    const r = await call(cmd)
    if (r !== null) {
      state = r
      render()
      st.className = "status done"
      toast("Project Forza Plus 3 installed: pick a mode above.", true)
    }
  } catch (err) {
    st.className = "status error"
    st.textContent = err.message
    toast(err.message)
  } finally {
    pfpBusy = false
  }
}
$("pfp3Folder").onclick = () => pfpInstall("pfp3.folder")
$("pfp3Zip").onclick = () => pfpInstall("pfp3.zip")
$("mods-match").onclick = () => guarded(async () => {
  state = await call("mods.match")
  render()
  toast("Mods set as this profile was played.", true)
})

$("dlcFile").onclick = () => dlcInstall("dlc.file")

$("gameReset").onclick =() => guarded(async () => { state = await call("game.reset"); render() })
$("gameCheck").onclick = () => runTile(async () => {
  state = await call("xex.check")
  render()
  const x = state.checks.xex
  if (x === "ok") tileDone("default.xex matches Forza Motorsport 3 Ultimate Collection (USA).", true)
  else if (x === "missing") tileDone("There is no default.xex in the game folder.", false)
  else tileDone("default.xex doesn't match the one this port is built from.", false)
})

// ---- actions

// Play buttons: the Play tab's (no VR, no triple screen) and the VR / Triple screens tabs' own.
function launchFrom(button, statusId, mode) {
  return () => guarded(async () => {
    const status = $(statusId)
    $(button).disabled = true
    status.className = "status"
    status.textContent = state.shaders.exists ? "Starting…" : "Starting: the first start compiles shaders."
    try {
      await call("launch", { settings: { ...state.settings }, mode })
      status.className = "status done"
      status.textContent = "Game started."
      setTimeout(refresh, 2500)
    } catch (e) {
      status.className = "status error"
      status.textContent = e.message
      $(button).disabled = false
    }
  })
}
$("launch").onclick = launchFrom("launch", "status", "normal")
$("vr-launch").onclick = launchFrom("vr-launch", "vr-status", "vr")
$("tri-launch").onclick = launchFrom("tri-launch", "tri-status", "triple")

// ---- shader sharing (Sharing.cs): only once the shaders server is set up; asked once, then the Settings switch
function renderShare() {
  const s = state && state.share
  $("share-row").hidden = !(s && s.configured)
  if (s) $("shareShaders").classList.toggle("on", !!s.on)
}
$("shareShaders").onclick = () => guarded(async () => {
  state = await call("share.set", { on: !state.share.on })
  render()
})
let shareAsked = false
async function askShare() {
  const s = state && state.share
  if (shareAsked || !s || !s.configured || s.asked) return
  shareAsked = true
  const yes = await confirmBox("Share your shader list?",
    "After you play, the launcher can send the list of shader and render-state combinations the game built: hashes only, no game files, nothing about you or your PC. " +
    "The next release builds them all on the first start, so races don't stutter on them. You can change this on the Settings tab.", "Share")
  state = await call("share.set", { on: yes })
  render()
}

$("shaders-delete").onclick = () => guarded(async () => {
  if (!await confirmBox("Delete the shader cache?", "The next start compiles every shader again. Saves and settings are kept.", "Delete")) return
  state = await call("shaders.delete")
  render()
  toast("Shader cache deleted.", true)
})
$("shaders-rebuild").onclick = () => guarded(async () => {
  if (!await confirmBox("Rebuild the shader cache?", "The cache is deleted and the game starts to compile it again.", "Rebuild")) return
  state = await call("shaders.rebuild")
  render()
  toast("Game started: compiling shaders.", true)
})
// ---- benchmark race (Benchmark.cs): the AI drives, the game measures and closes by itself

let benchBusy = false
function benchProgress(d) { if (benchBusy) $("bench-status").textContent = d.text }
function renderBench(list, latest) {
  const t = $("bench-table")
  t.textContent = ""
  if (!list || !list.length) return
  const head = el("tr")
  for (const h of ["When", "Resolution", "Avg fps", "Lowest 1 s", "p99 ms", "Worst ms", "Long frames", "GPU ms", "Options"]) head.append(el("th", null, h))
  t.append(head)
  list.forEach((r, i) => {
    const row = el("tr", i === 0 && latest ? "latest" : null)
    const cells = [r.time.slice(5, 16), `${r.resolution} ${r.msaa}x`, r.fpsAvg.toFixed(1), r.fpsLowestSecond.toFixed(0), r.p99Ms.toFixed(2),
      r.worstMs.toFixed(1), String(r.longFrames), r.gpuMs.toFixed(2)]
    for (const c of cells) row.append(el("td", null, c))
    row.append(el("td", "opts", r.options || "—"))
    t.append(row)
  })
}
async function loadBench() { await guarded(async () => renderBench(await call("benchmark.list"), false)) }
$("bench-run").onclick = () => guarded(async () => {
  const status = $("bench-status")
  benchBusy = true
  $("bench-run").disabled = true
  $("launch").disabled = true
  status.className = "status"
  status.textContent = "Starting…"
  try {
    const r = await call("benchmark.run", { seconds: Number($("bench-seconds").value) })
    status.className = "status done"
    status.textContent = `${r.result.fpsAvg.toFixed(1)} fps on average (lowest second ${r.result.fpsLowestSecond.toFixed(0)}, ${r.result.longFrames} long frames).`
    renderBench(r.history, true)
  } catch (e) {
    status.className = "status error"
    status.textContent = e.message
  } finally {
    benchBusy = false
    $("bench-run").disabled = false
    $("launch").disabled = false
  }
})
loadBench()

$("discord").onclick = () => guarded(() => call("discord"))
for (const b of document.querySelectorAll("[data-open]")) b.onclick = () => guarded(() => call("open", b.dataset.open))
// Settings changed elsewhere (an edited settings.ini): picked up when coming back here. Not while a dropdown is open
// or a change is still being saved.
window.addEventListener("focus", () => {
  if (saveTimer || ["SELECT", "INPUT"].includes(document.activeElement.tagName)) return
  guarded(async () => { state = await call("state"); render() })
})

// ---- profiles: each one's saves and backups (Profiles.cs)

let profiles = null
let profileSel = null
async function loadProfiles() {
  await guarded(async () => { profiles = await call("profiles.list"); renderProfiles() })
}
function selectedProfile() { return profiles && profiles.profiles.find((p) => p.name === profileSel) }
function when(d) { return d ? new Date(d).toLocaleString() : "never" }
function renderProfiles() {
  const ps = profiles.profiles
  if (!ps.some((p) => p.name === profileSel)) profileSel = (ps.find((p) => p.active) || ps[0] || {}).name || null
  const list = $("prof-list")
  list.replaceChildren()
  if (!ps.length) list.append(el("div", "empty", "No profiles yet. Play once, or make one with New."))
  for (const p of ps) {
    const it = el("button", "item pick" + (p.name === profileSel ? " on" : ""))
    const main = el("div", "main")
    const title = el("div", "title", p.name)
    if (p.active) title.append(el("span", "badge-on", "Playing"))
    for (const f of p.mods || []) title.append(el("span", "badge-mod", `${f.title === "Project Forza Plus 3" ? "PFP-3" : f.title} ${f.name}`))
    main.append(title, el("div", "meta", `${size(p.bytes)} · ${p.lastPlayed ? "last saved " + new Date(p.lastPlayed).toLocaleDateString() : "never played"}`))
    it.append(main)
    it.onclick = () => {
      profileSel = p.name
      renderProfiles()
      if (!p.active) profileCall("profiles.use", { name: p.name }, `Playing as ${p.name}.`).then(refresh)
    }
    list.append(it)
  }

  const p = selectedProfile()
  const running = profiles.running
  $("prof-title").textContent = p ? p.name : "Profile"
  $("prof-active").hidden = !(p && p.active)
  const info = $("prof-info")
  info.replaceChildren()
  const modText = p && p.mods && p.mods.length ? p.mods.map((f) => `${f.title} ${f.name} (${f.how || "played"}${f.since ? ", " + f.since : ""})`).join("; ") : "None"
  if (p) for (const [k, v] of [["Last saved", when(p.lastPlayed)], ["Size", size(p.bytes)], ["XUID", p.xuid], ["Mods", modText]])
    info.append(el("div", "k", k), el("div", "v", v))
  for (const id of ["prof-backup", "prof-duplicate", "prof-rename", "prof-export", "prof-delete"]) $(id).disabled = !p
  for (const id of ["prof-duplicate", "prof-rename", "prof-delete", "prof-import"]) if (running) $(id).disabled = true
  $("prof-status").textContent = running ? "The game is running: close it to change profiles (it saves on exit)." : ""
  $("prof-edit-name").textContent = p ? p.name : ""
  $("prof-cr-apply").disabled = !p
  $("prof-edit-status").textContent = p && p.pendingEdit ? `Waiting for the game: ${p.pendingEdit}.` : ""
  $("prof-edit-cancel").hidden = !(p && p.pendingEdit)
  $("prof-rb-name").textContent = p ? p.name : ""
  $("prof-rb-apply").disabled = !p || !!(p && p.pendingRebuild)
  $("prof-rb-cancel").hidden = !(p && p.pendingRebuild)
  $("prof-rb-status").textContent = !p ? "" : p.pendingRebuild ? "Waiting for the game: the garage is rebuilt the next time this profile is played (start it, go past the title screen)." :
    p.lastRebuild ? `Last rebuild ${p.lastRebuild}` : ""

  const bl = $("prof-backups")
  bl.replaceChildren()
  if (!profiles.backups.length) bl.append(el("div", "empty", "No backups yet."))
  for (const b of profiles.backups) {
    const it = el("div", "item")
    const main = el("div", "main")
    main.append(el("div", "title", b.profile), el("div", "meta", `${when(b.made)} · ${size(b.bytes)}`))
    const restore = el("button", "ghost small", "Restore")
    restore.dataset.tip = "Puts this backup back. The profile's current save is backed up first."
    restore.disabled = running
    restore.onclick = () => guarded(async () => {
      if (!await confirmBox(`Restore ${b.profile}?`, `The ${b.profile} profile goes back to this backup from ${when(b.made)}. Its current save is backed up first.`, "Restore")) return
      const r = await call("profiles.restore", { file: b.file })
      profiles = r.state; profileSel = r.name; renderProfiles()
      toast(`${r.name} restored.`, true)
    })
    it.append(main, restore)
    bl.append(it)
  }
}
async function profileCall(cmd, args, done) {
  await guarded(async () => {
    const r = await call(cmd, args)
    if (r && r.profiles) profiles = r
    else if (r && r.state) profiles = r.state
    renderProfiles()
    if (done) toast(typeof done === "function" ? done(r) : done, true)
  })
}
$("prof-new").onclick = async () => {
  const name = await askBox("New profile", "A name of up to 15 characters.", "Create", { input: "" })
  if (name) { await profileCall("profiles.create", { name }, `${name} created. Pick it in the list to play it.`); profileSel = name; renderProfiles() }
}
$("prof-backup").onclick = () => profileCall("profiles.backup", { name: profileSel }, `${profileSel} backed up.`)
$("prof-duplicate").onclick = async () => {
  const newName = await askBox(`Duplicate ${profileSel}`, "The copy's name. It gets the whole career, garage and liveries.", "Duplicate", { input: profileSel.slice(0, 12) + " 2" })
  if (newName) { await profileCall("profiles.duplicate", { name: profileSel, newName }, `${newName} created.`); profileSel = newName; renderProfiles() }
}
$("prof-rename").onclick = async () => {
  const newName = await askBox(`Rename ${profileSel}`, "The new name. Its saves keep working.", "Rename", { input: profileSel })
  if (newName && newName !== profileSel) { const old = profileSel; profileSel = newName; await profileCall("profiles.rename", { name: old, newName }, `Renamed to ${newName}.`); refresh() }
}
$("prof-export").onclick = () => guarded(async () => { if (await call("profiles.export", { name: profileSel })) toast("Profile exported.", true) })
$("prof-import").onclick = () => guarded(async () => {
  const r = await call("profiles.import", {})
  if (!r) return
  profiles = r.state; profileSel = r.name; renderProfiles()
  toast(`${r.name} imported.`, true)
})
$("prof-delete").onclick = async () => {
  if (!await confirmBox(`Delete ${profileSel}?`, "Its career, garage and liveries are deleted. A backup is made first, so you can restore it from the Backups list.", "Delete")) return
  await profileCall("profiles.delete", { name: profileSel }, "Deleted (a backup was kept).")
  $("prof-modal").hidden = true
  refresh()
}
$("prof-cr-apply").onclick = () => {
  const amount = Math.floor(Number($("prof-cr-amount").value))
  if (!(amount >= 0 && amount <= 20000000)) { toast("Pick an amount from 0 to 20,000,000.", false); return }
  const mode = $("prof-cr-mode").value
  profileCall("profiles.credits", { name: profileSel, mode, amount },
    `${profileSel}: ${mode === "set" ? "credits set to" : "adds"} ${amount.toLocaleString()} CR the next time it's played.`)
}
$("prof-rb-apply").onclick = () => guarded(async () => {
  const name = profileSel
  if (!name) return
  if (!await confirmBox(`Rebuild ${name}'s garage?`, `Every car in ${name}'s garage comes back as a fresh stock copy: its upgrades, tuning, car groups and paint are gone. Completed events, results, level, XP, credits and stats stay. A backup is made first (Backups, on the left). The game does it the next time ${name} is played.`, "Rebuild")) return
  const r = await call("profiles.rebuild", { name })
  profiles = r.state
  renderProfiles()
  toast(`Backed up. Play ${name} to rebuild its garage.`, true)
})
$("prof-rb-cancel").onclick = () => profileCall("profiles.cancelRebuild", { name: profileSel }, "Request cancelled.")
$("prof-edit-cancel").onclick = () => profileCall("profiles.cancelEdit", { name: profileSel }, "Request cancelled.")
$("prof-backups-open").onclick = () => guarded(() => call("profiles.openBackups"))

async function refresh() {
  await guarded(async () => { state = await call("state"); render() })
}

// ---- updates from GitHub releases (Updater.cs), as FM2's and PGR4's launchers

let update = null
function renderUpdate() {
  const u = update
  $("v-installed").textContent = (u && u.installed) || (state && state.version) || "-"
  $("v-latest").textContent = (u && u.latest) || "-"
  $("update-badge").hidden = !(u && u.available)
  const us = $("update-state")
  if (u && u.managed) { us.textContent = "RecompLauncher keeps this game up to date."; us.className = "update-state ok" }
  else if (!u || !u.latest) { us.textContent = ""; us.className = "update-state" }
  else if (u.available) { us.textContent = `Version ${u.latest} is available.` + (u.hasPatch ? "" : " Get it from the release page."); us.className = "update-state new" }
  else { us.textContent = "You're on the latest version."; us.className = "update-state ok" }
  $("update-apply").disabled = !(u && u.available && u.hasPatch) || !!(state && state.checks.running)
  $("update-apply").textContent = u && u.available && u.patchBytes ? `Download & install (${size(u.patchBytes)})` : "Download & install"
  $("notes-title").textContent = u && u.name ? u.name : "Release notes"
  const n = $("update-notes")
  n.replaceChildren()
  if (u && u.notes) n.append(...markdown(u.notes))
  else if (u) n.append(el("div", "empty", "No notes for this release."))
}

// A small Markdown subset (what the release notes use): headings, bullet lists, **bold**, `code`, paragraphs.
function markdown(text) {
  const out = []
  let list = null
  const inline = (s, into) => {
    for (const part of s.split(/(\*\*[^*]+\*\*|`[^`]+`)/)) {
      if (part.startsWith("**") && part.endsWith("**")) into.append(el("b", "", part.slice(2, -2)))
      else if (part.startsWith("`") && part.endsWith("`")) into.append(el("code", "", part.slice(1, -1)))
      else if (part) into.append(part.replace(/\[([^\]]+)\]\([^)]+\)/g, "$1"))
    }
    return into
  }
  for (const raw of text.replace(/\r/g, "").split("\n")) {
    const line = raw.trim()
    if (/^[-*] /.test(line)) {
      if (!list) { list = el("ul"); out.push(list) }
      list.append(inline(line.slice(2), el("li")))
      continue
    }
    list = null
    if (!line || line.startsWith("🤖")) continue
    const h = line.match(/^#+\s*(.*)$/)
    out.push(h ? inline(h[1], el("h3")) : inline(line, el("p")))
  }
  return out
}
async function checkUpdates(quiet) {
  try {
    update = await call("update.check")
    renderUpdate()
  } catch (e) {
    if (!quiet) toast("Couldn't reach GitHub: " + e.message)
    $("update-notes").replaceChildren(el("div", "empty", "Couldn't reach GitHub. Check your connection and try again."))
  }
}
function updateProgress(d) {
  $("update-progress").querySelector(".bar").style.width = Math.round(d.p * 100) + "%"
  $("update-status").textContent = d.text
}
$("update-check").onclick = () => checkUpdates(false)
$("update-page").onclick = () => guarded(() => call("url", update && update.page || "https://github.com/braaap-stututu/FM3-ReGPU/releases"))
$("update-apply").onclick = () => guarded(async () => {
  if (!await confirmBox(`Install ${update.latest}?`, "The update is downloaded from GitHub and installed over this install. Saves and settings are kept. The first start afterwards may rebuild the shader cache.", "Install")) return
  $("update-apply").disabled = true
  $("update-check").disabled = true
  $("update-progress").classList.add("on")
  $("update-status").className = "status"
  try {
    const r = await call("update.apply")
    update = r.update
    renderUpdate()
    $("update-status").className = "status done"
    $("update-status").textContent = `Installed ${r.files} file${r.files === 1 ? "" : "s"}.`
    if (r.launcherChanged && await confirmBox("Restart the launcher?", "The update includes a new launcher. Restart it now to use the new version.", "Restart")) await call("restart")
  } catch (e) {
    $("update-status").className = "status error"
    $("update-status").textContent = e.message
    renderUpdate()
  } finally {
    $("update-check").disabled = false
    $("update-progress").classList.remove("on")
  }
})

refresh().then(() => guarded(askShare)).then(() => state && state.settings.updateCheck === false ? null : checkUpdates(true)).then(() => {
  if (update && update.available) toast(`FM3:ReGPU ${update.latest} is available: install it from the Updates tab.`, true)
})
setInterval(() => { if (!document.hidden && $("confirm").hidden && !["SELECT", "INPUT"].includes(document.activeElement.tagName)) refresh() }, 5000)
