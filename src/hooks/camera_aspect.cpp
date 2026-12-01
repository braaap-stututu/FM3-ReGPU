// Ultrawide (GitHub #4: "clipping at the edges while driving at 21:9"): the game's own camera aspect.
//
// FM3 hands each view to the renderer in sub_821E9B50 (the camera director's matrix, field of view, near/far: see
// vr_camera.cpp), and takes the view's aspect from sub_8221FD20 (viewport width / height as floats: 1280/720 = 16/9),
// called from there at 0x821E9BF4 and 0x821E9E0C. With a wider-than-16:9 output, ReGPU widened the picture itself
// (Hor+), but the game's projection and its frustum culling still covered 16:9, so objects at the sides were culled
// and popped in and out at the screen edges. Now those two calls answer the wider aspect (regpu::WideGameAspect:
// 16:9 times REGPU_WIDE_FOV's extent), so the game projects and culls for the whole screen, and ReGPU is told
// (regpu::SetGameWidescreen) so it stops narrowing perspective geometry itself. The FM2 port fixed the same report this
// way (its camera aspect setter).
//
// Only a 16:9 answer is widened (other viewports, e.g. a mirror, keep theirs); not with triple screen (its own views)
// or VR. FM3_NO_CAMERA_ASPECT=1 (live) = as before: ReGPU alone widens the view.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>

#include "hooks/triple_screen.h"
#include "kernel/imports.h"
#include "live_switch.h"
#include "log.h"
#include "regpu/regpu.h"

namespace
{
std::atomic<int64_t> g_widenedAt{ 0 }; // steady clock, ms: when a view was last given the wide aspect

int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool VrOn()
{
    static const bool on = [] {
        const char* v = getenv("REGPU_VR");
        return v && *v && strcmp(v, "0") != 0 && strcmp(v, "off") != 0;
    }();
    return on;
}
} // namespace

PPC_FUNC_IMPL(__imp__sub_8221FD20);
PPC_FUNC(sub_8221FD20)
{
    __imp__sub_8221FD20(ctx, base);
    const uint32_t lr = uint32_t(ctx.lr);
    if (lr != 0x821E9BF4 && lr != 0x821E9E0C)
        return;
    static LiveSwitch off("FM3_NO_CAMERA_ASPECT");
    const bool widen = !off && !TripleOn() && !VrOn() && std::fabs(ctx.f1.f64 - 16.0 / 9.0) < 1e-3;
    const float wide = widen ? regpu::WideGameAspect() : 0.0f;
    if (widen && wide > 16.0f / 9.0f + 1e-3f)
    {
        ctx.f1.f64 = double(wide);
        g_widenedAt.store(NowMs(), std::memory_order_relaxed);
        regpu::SetGameWidescreen(true);
        static bool logged = false;
        if (!logged)
        {
            logged = true;
            Log("camera aspect: the game's views get %.4f (%.2f:9), so it projects and culls for the whole screen", wide,
                wide * 9.0f);
        }
    }
}

// Called once per main frame (frame_time.cpp): with no widened view for 250 ms (menus, a switch turned off), ReGPU
// widens the picture itself again.
// The race HUD at the screen edges (hud_edges=1, REGPU_HUD_EDGES): only in races (renderer scenario 1) with the
// wide camera on, so the menus keep their centred 16:9 layout.
void CameraAspectFrame()
{
    const bool widened = NowMs() - g_widenedAt.load(std::memory_order_relaxed) <= 250;
    if (!widened)
        regpu::SetGameWidescreen(false);
    uint32_t FrontEndScenario(); // hooks/frontend_rate.cpp: 0 front end (and photo mode), 1 race
    regpu::SetHudEdges(widened && FrontEndScenario() == 1);
}
