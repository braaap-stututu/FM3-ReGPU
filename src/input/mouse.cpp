// The mouse as player 1's input (2026-11-29, user request: "operating menus by clicking them and making it possible to
// rotate the camera with it and have it automatically rotate back after 2 seconds"). FM3 has no pointer of its own, so
// the mouse is turned into what the game does understand, the pad:
//
// While driving (the renderer is set up for a race and the player's car is being simulated): the camera. FM3 looks
// where the right stick points, so moving the mouse sideways rolls a virtual right stick round its rim, from forward
// towards that side (the window's height of movement = half a turn, the view behind); it stays where the mouse left it
// and goes back to the front 2 s after the mouse last moved. The direction follows the mouse the way a thumb rolls a
// real stick (a short ease). The arrow is hidden and kept in the middle of the window, so the mouse never runs out of
// room. (The first version pushed the stick sideways only: the game then cuts to the side view at once, the user's
// first test.)
//
// Everywhere else (menus, pop-ups, the pause menu): a pointer.
//   left click    A (select)        right click   B (back)       middle click   X
//   wheel         d-pad up / down   side buttons  LB / RB (tabs)
// and pointing at a row of a list moves the game's highlight there, so a click chooses what it points at. The game
// gives no way to ask which row is where, so that is done by sight: the picture the game shows is read back (ReGPU's
// frame feed, patches/regpu-frame-feed.patch, the same one stage B uses), the highlight bar (one solid colour, ED3114)
// is looked for in the column under the pointer, and the d-pad is pressed up or down as many times as the bar is rows
// away, quickly, one after the other; when the picture has settled it is looked at again and corrected. A click on
// another row waits for the bar to get there, then presses A. Where there is no such bar under the pointer (grids,
// sliders, the car pictures) pointing does nothing and the click is a plain A.
// The read-back costs frames (measured on the user's PC at 1440p 4x MSAA: about 1% of the frame rate, and the worst
// frame of each second 26-35 ms instead of 18-20), so it runs only while the pointer is being used in a menu: held
// (regpu::SetFrameFeedPaused, patches/regpu-frame-feed-pause.patch) 3 s after the pointer last moved and always while
// driving. Stage B needs every frame: with it on the feed is never held.
//
// settings.ini: mouse=0 turns all of it off (FM3_MOUSE); mouse_sensitivity=<x> (default 1: the window's height of
// movement turns the view half way round). Tests: FM3_MOUSE_FAKE="x y buttons" (live; x y in the 1280 x 720
// picture, buttons 1 left 2 right 4 middle) stands in for the real mouse whichever window is in front;
// FM3_MOUSE_TRACE=1 logs what the pointer does.
#include "input/mouse.h"


#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <string>

#include <windows.h>
#include <Xinput.h>

#include "log.h"
#include "memory.h"
#include "regpu/regpu.h"
#include "settings.h"
#include "kernel/imports.h"
#include "kernel/thread.h"

bool GodotWindowMode(); // godot_window.cpp
HWND GodotPointerWindow();

uint32_t FrontEndScenario();     // src/hooks/frontend_rate.cpp: 0 front end (and photo mode), 1 race
uint32_t DataOutPhysicsObject(); // src/hooks/data_out.cpp: the player's car-physics object (0: none seen)
bool StageBEnabled();            // src/hooks/stage_b.cpp: its viewer reads the frame feed all the time
bool VirtualPadOnlyInput();      // src/kernel/imports_xam.cpp: FM3_VIRTUAL_PAD_ONLY (automated boots)

namespace mouse
{
namespace
{
using Clock = std::chrono::steady_clock;

int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

bool Enabled()
{
    static const bool on = [] {
        if (VirtualPadOnlyInput())
            return false; // automated boots: never the player's mouse (no pointer, no cursor re-centring)
        std::string v = GetSettings().Extra("mouse");
        if (const char* e = getenv("FM3_MOUSE"))
            v = e;
        return v != "0";
    }();
    return on;
}

double Sensitivity()
{
    static const double s = [] {
        const std::string v = GetSettings().Extra("mouse_sensitivity");
        const double d = v.empty() ? 1.0 : atof(v.c_str());
        return std::clamp(d > 0 ? d : 1.0, 0.1, 10.0);
    }();
    return s;
}

bool Trace()
{
    static const bool on = [] { const char* v = getenv("FM3_MOUSE_TRACE"); return v && *v && strcmp(v, "0") != 0; }();
    return on;
}

// ---- the game's window: found once, then its messages pass through here for the wheel and the arrow -------

HWND g_window = nullptr;
WNDPROC g_oldProc = nullptr;
std::atomic<int> g_wheel{ 0 };          // notches not yet turned into presses (up positive)
std::atomic<int> g_wheelX{ 0 };         // sideways notches (right positive): a tilting wheel, or Shift + wheel
std::atomic<bool> g_hideArrow{ false };
std::atomic<int64_t> g_movedMs{ 0 };    // when the pointer last moved over the window

// ---- the arrow: FM3's own look (white, a silver edge, the menus' orange), drawn from shapes at the window's DPI ----

// The arrow's outline in 0..1 of the cursor's size, the tip at the top left.
constexpr double kArrow[][2] = { { 0.05, 0.05 }, { 0.88, 0.40 }, { 0.47, 0.47 }, { 0.40, 0.88 } };

double EdgeDistance(double x, double y, bool& inside)
{
    constexpr int n = int(std::size(kArrow));
    double best = 1e9;
    inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
    {
        const double ax = kArrow[j][0], ay = kArrow[j][1], bx = kArrow[i][0], by = kArrow[i][1];
        if ((by > y) != (ay > y) && x < (ax - bx) * (y - by) / (ay - by) + bx)
            inside = !inside;
        const double dx = bx - ax, dy = by - ay;
        const double t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        best = std::min(best, std::hypot(x - ax - t * dx, y - ay - t * dy));
    }
    return best;
}

HCURSOR MakeArrow(int size)
{
    // 4x4 samples a texel, each coloured by where it falls: a dark rim outside (to stand out on white menus), a silver
    // edge shaded top to bottom, an orange band inside the edge, the white face
    std::vector<uint32_t> px(size_t(size) * size);
    const double texel = 1.0 / size, rim = 1.3 * texel, edge = std::max(1.6 * texel, 0.045), stripe = edge + 0.05;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            double r = 0, g = 0, b = 0, a = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++)
                {
                    const double u = (x + (sx + 0.5) / 4) * texel, v = (y + (sy + 0.5) / 4) * texel;
                    bool in;
                    const double d = EdgeDistance(u, v, in);
                    double cr, cg, cb, ca = 1;
                    if (!in)
                    {
                        if (d > rim)
                            continue;
                        cr = 0x14, cg = 0x15, cb = 0x18, ca = 0.85;
                    }
                    else if (d < edge)
                    {
                        const double t = std::clamp(v, 0.0, 1.0); // silver: light at the top, darker below
                        cr = 0xE6 - t * 0x58, cg = 0xE8 - t * 0x56, cb = 0xEC - t * 0x50;
                    }
                    else if (d < stripe)
                        cr = 0xF2, cg = 0x6A + v * 0x22, cb = 0x0C; // orange, a touch warmer at the bottom
                    else
                    {
                        // brushed silver: bright along the arrow's spine (tip to notch), darker out to the wings,
                        // lighter towards the tip
                        const double along = (u + v) / 0.94, across = std::fabs(u - v) / 0.83;
                        const double l = std::clamp(0.92 - 0.22 * along - 0.30 * across, 0.45, 1.0);
                        cr = 0xFF * l, cg = 0xFF * (l + 0.005), cb = 0xFF * std::min(1.0, l + 0.025);
                    }
                    r += cr * ca, g += cg * ca, b += cb * ca, a += ca;
                }
            if (a <= 0)
                continue;
            const double alpha = a / 16; // premultiplied, as a 32-bit icon wants
            px[size_t(y) * size + x] = uint32_t(std::lround(alpha * 255)) << 24 | uint32_t(std::lround(r / 16)) << 16 |
                                       uint32_t(std::lround(g / 16)) << 8 | uint32_t(std::lround(b / 16));
        }
    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000, bi.bV5GreenMask = 0x0000FF00, bi.bV5BlueMask = 0x000000FF, bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    const HDC dc = GetDC(nullptr);
    const HBITMAP colour = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!colour)
        return nullptr;
    memcpy(bits, px.data(), px.size() * 4);
    const HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii = { FALSE, DWORD(std::lround(kArrow[0][0] * size)), DWORD(std::lround(kArrow[0][1] * size)), mask, colour };
    const HCURSOR c = HCURSOR(CreateIconIndirect(&ii));
    DeleteObject(colour);
    DeleteObject(mask);
    return c;
}

// The arrow for the window's DPI (32 texels at 100%), made once a size.
HCURSOR Arrow(HWND h)
{
    static HCURSOR made = nullptr;
    static int madeSize = 0;
    const UINT dpi = GetDpiForWindow(h);
    const int size = std::clamp(int(std::lround(32.0 * (dpi ? dpi : 96) / 96)), 32, 128);
    if (size != madeSize)
    {
        if (const HCURSOR c = MakeArrow(size))
        {
            if (made)
                DestroyCursor(made);
            made = c, madeSize = size;
        }
    }
    return made;
}

LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(w) & MK_SHIFT)) // Shift + wheel: sideways (up = left)
        g_wheelX.fetch_sub(GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA, std::memory_order_relaxed);
    else if (msg == WM_MOUSEWHEEL)
        g_wheel.fetch_add(GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA, std::memory_order_relaxed);
    else if (msg == WM_MOUSEHWHEEL) // a tilting wheel
        g_wheelX.fetch_add(GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA, std::memory_order_relaxed);
    else if (msg == WM_SETCURSOR && LOWORD(l) == HTCLIENT && g_hideArrow.load(std::memory_order_relaxed))
    {
        SetCursor(nullptr);
        return TRUE;
    }
    else if (msg == WM_SETCURSOR && LOWORD(l) == HTCLIENT)
    {
        if (const HCURSOR c = Arrow(h))
        {
            SetCursor(c);
            return TRUE;
        }
    }
    return CallWindowProcW(g_oldProc, h, msg, w, l);
}

HWND Window()
{
    if (g_window && IsWindow(g_window))
        return g_window;
    g_window = nullptr;
    EnumWindows(
        [](HWND h, LPARAM) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            wchar_t cls[16] = {};
            if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || !GetClassNameW(h, cls, 16) || wcscmp(cls, L"regpu") != 0)
                return TRUE; // (ReGPU's presenter window, as src/gpu_host.cpp finds it)
            g_window = h;
            return FALSE;
        },
        0);
    if (g_window)
    {
        g_oldProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Proc)));
        Log("mouse: on (menus: point and click; driving: the camera, back to the middle after 2 s; mouse=0 turns it off)");
    }
    return g_window;
}

// ---- where the pointer is, in the game's picture ---------------------------------------------------------

struct Pointer
{
    bool inside = false; // over the picture
    double u = 0, v = 0; // 0-1 across and down the picture
    bool left = false, right = false, middle = false, x1 = false, x2 = false;
    bool fake = false;
};

// FM3_MOUSE_FAKE="x y buttons" (x y in a 1280 x 720 picture), read at most ten times a second.
bool FakePointer(Pointer& p)
{
    static int64_t nextRead = 0;
    static bool have = false;
    static double x = 0, y = 0;
    static int buttons = 0;
    const int64_t now = NowMs();
    if (now >= nextRead)
    {
        nextRead = now + 100;
        char buf[64] = {};
        const bool set = GetEnvironmentVariableA("FM3_MOUSE_FAKE", buf, sizeof(buf)) > 0;
        for (char& c : buf)
            if (c == ',')
                c = ' '; // ("x,y,buttons" too: the debug server's env command takes one word)
        buttons = 0;
        have = set && sscanf_s(buf, "%lf %lf %d", &x, &y, &buttons) >= 2;
    }
    if (!have)
        return false;
    p.fake = true;
    p.inside = true;
    p.u = x / 1280.0;
    p.v = y / 720.0;
    p.left = buttons & 1, p.right = buttons & 2, p.middle = buttons & 4;
    return true;
}

// The picture inside the window: the game's render size (settings.cpp RenderSize), as large as fits, in the middle.
bool PictureRect(HWND h, double& x, double& y, double& w, double& hgt)
{
    RECT rc;
    if (!GetClientRect(h, &rc) || rc.right <= 0 || rc.bottom <= 0)
        return false;
    uint32_t rw = 0, rh = 0;
    GetSettings().RenderSize(rw, rh);
    if (!rw || !rh)
        return false;
    const double s = std::min(double(rc.right) / rw, double(rc.bottom) / rh);
    w = rw * s, hgt = rh * s;
    x = (rc.right - w) / 2, y = (rc.bottom - hgt) / 2;
    return true;
}

bool RealPointer(HWND h, Pointer& p)
{
    if (GetForegroundWindow() != h)
        return false;
    POINT c;
    double x, y, w, hgt;
    if (!GetCursorPos(&c) || !ScreenToClient(h, &c) || !PictureRect(h, x, y, w, hgt))
        return false;
    p.u = (c.x - x) / w;
    p.v = (c.y - y) / hgt;
    p.inside = p.u >= 0 && p.u < 1 && p.v >= 0 && p.v < 1;
    auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0; // (GetAsyncKeyState answers for the physical buttons)
    p.left = p.inside && down(swapped ? VK_RBUTTON : VK_LBUTTON);
    p.right = p.inside && down(swapped ? VK_LBUTTON : VK_RBUTTON);
    p.middle = p.inside && down(VK_MBUTTON);
    p.x1 = p.inside && down(VK_XBUTTON1);
    p.x2 = p.inside && down(VK_XBUTTON2);
    return true;
}

// ---- driving or not ----------------------------------------------------------------------------------------

// The renderer is set up for a race and the player's car is being simulated: its engine speed, speed, position or race
// clock changed in the last 0.6 s. The pause menu, the menus before and after a race and replays' freezes stop all four.
bool Driving()
{
    static int64_t changedMs = 0;
    static uint32_t last[4] = {};
    if (FrontEndScenario() != 1)
        return false;
    const uint32_t phys = DataOutPhysicsObject();
    if (phys < 0x40000000 || phys >= 0x80000000)
        return false;
    const uint32_t now[4] = { LoadBE32(phys + 324), LoadBE32(phys + 2792), LoadBE32(phys + 2544), LoadBE32(phys + 2772) };
    const int64_t t = NowMs();
    if (memcmp(now, last, sizeof(now)) != 0)
    {
        memcpy(last, now, sizeof(now));
        changedMs = t;
    }
    return t - changedMs < 600;
}

// ---- the picture, by sight (ReGPU's frame feed) --------------------------------------------------------------

struct Feed
{
    bool asked = false;
    const uint8_t* view = nullptr;
    int64_t nextTry = 0;
};
Feed g_feed;

// The feed's file, mapped (it appears a moment after it is asked for). 64-byte header: 'FM3F', version, sequence (odd
// while a frame is being written), width, height, ...; then RGBA rows.
const uint8_t* FeedView()
{
    if (g_feed.view)
        return g_feed.view;
    const int64_t now = NowMs();
    if (now < g_feed.nextTry)
        return nullptr;
    g_feed.nextTry = now + 500;
    char path[MAX_PATH] = {};
    if (!GetEnvironmentVariableA("REGPU_FRAME_FEED", path, sizeof(path)) || !path[0] || !strcmp(path, "0"))
    {
        if (!g_feed.asked)
        {
            g_feed.asked = true;
            char hz[8] = {};
            if (!GetEnvironmentVariableA("REGPU_FRAME_FEED_HZ", hz, sizeof(hz)))
                _putenv_s("REGPU_FRAME_FEED_HZ", "60"); // (the sooner a moved bar is seen, the sooner the next look)
            _putenv_s("REGPU_FRAME_FEED", "frame_feed.bin");
            Log("mouse: reading the picture back while the pointer is used in a menu (ReGPU's frame feed, frame_feed.bin)");
        }
        return nullptr;
    }
    const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return nullptr;
    const HANDLE mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    g_feed.view = mapping ? static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (mapping)
        CloseHandle(mapping);
    CloseHandle(file);
    return g_feed.view;
}

struct Bar
{
    bool found = false;
    double top = 0, bottom = 0; // 0-1 down the picture
    double left = 0, right = 1; // 0-1 across: the bar's ends
    uint32_t frame = 0;         // the feed's sequence number
};

// The highlight bar in the column under the pointer: a band of rows in the highlight colour, 22-48 rows high at 720p,
// solid on its first and last rows (the label inside it is not; the Forza logo and red text are no such band). Looked
// for in the 64 texels left and the 64 right of the pointer, whichever has more of the colour, so the ends of a bar
// count too. False when there is no picture to look at.
bool FindBar(double u, Bar& bar)
{
    static Bar cached;
    static int cachedColumn = -1;
    bar = {};
    const uint8_t* view = FeedView();
    if (!view)
        return false;
    for (int attempt = 0; attempt < 3; attempt++)
    {
        uint32_t hdr[8];
        memcpy(hdr, view, sizeof(hdr));
        const uint32_t seq = hdr[2], w = hdr[3], h = hdr[4];
        if (hdr[0] != 0x46334D46u || (seq & 1) || w < 320 || h < 180 || w > 1280 || h > 1440)
            return false;
        const int cx = std::clamp(int(u * w), 0, int(w) - 1);
        if (seq == cached.frame && cx == cachedColumn)
        {
            bar = cached;
            return true;
        }
        const int half = std::max(24, int(w) / 20);
        const double scale = h / 720.0;
        auto share = [&](int y) { // how much of the row beside the pointer is the highlight colour
            const uint8_t* row = view + 64 + size_t(y) * w * 4;
            auto side = [&](int from, int to) {
                int red = 0, n = 0;
                for (int x = std::max(0, from); x <= std::min(int(w) - 1, to); x += 2, n++)
                {
                    const uint8_t* p = row + x * 4;
                    red += abs(p[0] - 0xED) < 22 && abs(p[1] - 0x31) < 26 && abs(p[2] - 0x14) < 26;
                }
                return n ? double(red) / n : 0.0;
            };
            return std::max(side(cx - half, cx), side(cx, cx + half));
        };
        // (inside the bar a row through the label's letters is mostly white: any row with some of the colour belongs)
        constexpr double some = 0.08;
        int top = -1, bottom = -1;
        for (int y = 0; y < int(h) && top < 0;)
        {
            if (share(y) < some)
            {
                y++;
                continue;
            }
            int end = y;
            while (end + 1 < int(h) && share(end + 1) >= some)
                end++;
            const int rows = end - y + 1;
            if (rows >= int(22 * scale) && rows <= int(48 * scale) && share(y + 1) > 0.9 && share(end - 1) > 0.9)
                top = y, bottom = end; // (a list shows one highlight: the first such band is it)
            y = end + 1;
        }
        uint32_t after;
        memcpy(&after, view + 8, 4);
        if (after != seq) // a frame was written meanwhile: look again
            continue;
        bar.frame = seq;
        if (top >= 0)
        {
            bar.found = true;
            bar.top = double(top) / h;
            bar.bottom = double(bottom + 1) / h;
            // its ends: the solid row under its top edge followed out from the pointer's column, over gaps of a few texels
            const uint8_t* row = view + 64 + size_t(top + 1) * w * 4;
            auto red = [&](int x) {
                const uint8_t* q = row + x * 4;
                return abs(q[0] - 0xED) < 22 && abs(q[1] - 0x31) < 26 && abs(q[2] - 0x14) < 26;
            };
            int start = -1;
            for (int d = 0; d <= half && start < 0; d++)
                for (int x : { cx - d, cx + d })
                    if (start < 0 && x >= 0 && x < int(w) && red(x))
                        start = x;
            if (start >= 0)
            {
                const int gap = std::max(4, int(6 * scale));
                int l = start, r = start;
                for (int x = start, miss = 0; x >= 0 && miss <= gap; x--)
                    red(x) ? (l = x, miss = 0) : miss++;
                for (int x = start, miss = 0; x < int(w) && miss <= gap; x++)
                    red(x) ? (r = x, miss = 0) : miss++;
                bar.left = double(l) / w;
                bar.right = double(r + 1) / w;
            }
        }
        cached = bar;
        cachedColumn = cx;
        return true;
    }
    return false;
}

// The selection frame of FM3's side-by-side choices (the class tiles of Quick Upgrade, car and track tiles): a hollow
// rectangle, 3 texels thick at 720p, in one colour (ECAD04). Found as two rows with the same long run of that colour,
// one above the other, joined by columns of it at both ends. Looked for over the whole picture, on a click only.
struct Frame
{
    double left = 0, top = 0, right = 0, bottom = 0; // 0-1 across and down the picture
};

bool FindFrame(Frame& frame)
{
    const uint8_t* view = FeedView();
    if (!view)
        return false;
    uint32_t hdr[8];
    memcpy(hdr, view, sizeof(hdr));
    const uint32_t seq = hdr[2], w = hdr[3], h = hdr[4];
    if (hdr[0] != 0x46334D46u || (seq & 1) || w < 320 || h < 180 || w > 1280 || h > 1440)
        return false;
    auto is = [&](int x, int y) {
        const uint8_t* p = view + 64 + (size_t(y) * w + x) * 4;
        return abs(p[0] - 0xEC) < 20 && abs(p[1] - 0xAD) < 24 && abs(p[2] - 0x04) < 40;
    };
    struct Run
    {
        int y, x0, x1;
    };
    Run edges[64];
    int count = 0;
    const int least = int(w) / 26; // (about 48 texels of 1280)
    for (int y = 0; y < int(h) && count < 64; y++)
    {
        int start = -1;
        for (int x = 0; x <= int(w); x++)
        {
            const bool on = x < int(w) && is(x, y);
            if (on && start < 0)
                start = x;
            else if (!on && start >= 0)
            {
                // (the first row of an edge only: the frame is a few rows thick)
                if (x - start >= least && count < 64 && !(count && edges[count - 1].y == y - 1 && abs(edges[count - 1].x0 - start) <= 2))
                    edges[count++] = { y, start, x - 1 };
                else if (x - start >= least && count && edges[count - 1].y == y - 1 && abs(edges[count - 1].x0 - start) <= 2)
                    edges[count - 1].y = y; // (keep the edge's last row)
                start = -1;
            }
        }
    }
    for (int a = 0; a < count; a++)
        for (int b = a + 1; b < count; b++)
        {
            const Run &t = edges[a], &u = edges[b];
            if (abs(t.x0 - u.x0) > 3 || abs(t.x1 - u.x1) > 3 || u.y - t.y < int(h) / 36)
                continue;
            int on = 0, n = 0;
            for (int y = t.y; y <= u.y; y += 2, n++)
                on += is(t.x0 + 1, y) && is(t.x1 - 1, y);
            if (on * 10 < n * 8)
                continue;
            frame.left = double(t.x0) / w, frame.right = double(t.x1 + 1) / w;
            frame.top = double(t.y) / h, frame.bottom = double(u.y + 1) / h;
            return true;
        }
    return false;
}

// ---- presses ---------------------------------------------------------------------------------------------------

// A press is held, then released, for its time and for at least two of the game's reads of the pad each: at any frame
// rate the game sees the button down and sees it up again before the next press.
struct Press
{
    uint16_t button;
    int holdMs, gapMs;
};
std::deque<Press> g_queue;
// jumping: the game's menu lists (class at vtable 8202F4AC) set their highlight with sub_82421D90(list, row, 0), which
// d-pad presses and new screens call. The list it last moved is the one on screen; a jump is that call with the row the
// pointer is on, made on the game's thread (Jump, from XamInputGetState). The bar then goes straight there, as a
// mouse-driven menu's highlight does. When the bar does not follow (another screen's list), d-pad presses are the fallback.
std::atomic<uint32_t> g_list{ 0 };    // the list the game last moved
std::atomic<int> g_jumpRows{ 0 };     // rows to move it by on the game's next pad read (0: none)
bool g_jumped = false;                // the run being followed was a jump
bool g_jumpFailed = false;            // the last jump left the bar where it was: d-pad presses until the pointer moves
std::atomic<bool> g_jumpEnd{ false };   // the jump was already at the end of the list (the call kept the row)
// Hovering: once the bar has been seen still on a list, where the list's rows are on screen is known (Cal). From then
// on the row under the pointer is worked out from the pointer alone and set on the game's next pad read, as a PC
// game's menu does: no waiting for the picture, no steps. (Menus and Jump both run on the game's pad-reading thread.)
struct Cal
{
    uint32_t list = 0;
    double y0 = 0, pitch = 0; // screen height of the first shown row's centre, and the rows' spacing (0..1)
    double height = 0;        // a row's own height (the bar's): the gap between rows is no row's
    double left = 0, right = 1;
    // seen to hold: the bar found where they say at least 300 ms after they were measured. Until then the pointer never
    // unlights a row nor holds the list's row (a measure taken while a screen slid in would otherwise lock it dark).
    bool confirmed = false;
};
Cal g_cal;
// Every list's places as last calibrated: going back to a screen finds its list again by them, since the game does not
// move that list's row on the way back (so it is not the last one moved).
std::unordered_map<uint32_t, Cal> g_cals;
// The list was moved by the game since the screen last turned out not to be its: only such a list is calibrated, so a
// list left behind (a screen closed) never gets the shown list's places.
std::atomic<bool> g_trusted{ true };
std::atomic<int64_t> g_listMovedMs{ 0 }; // the game (not the mouse) last set a list's row
int64_t g_calMs = 0;                     // the places last measured
int64_t g_calSeenMs = 0;    // the bar last seen on the calibrated list
double g_calBar = -1;       // the bar's centre while waiting for it to keep still
int64_t g_calBarMs = 0;
std::atomic<int64_t> g_selMs{ 0 }; // a list's highlight last changed
std::atomic<int> g_jumpTo{ -1 };   // the row to set on the game's next pad read (-1: none)
// Unhovered: the pointer off the list's rows leaves none of them highlighted, as a PC menu does. The game keeps its
// row (the pad and keys go on from it); only the row's look is switched off, by its own unselect call, and back on when
// the pointer comes back to it or the pad is used. g_wantLit is Menus' wish, g_lit what the game shows.
std::atomic<bool> g_wantLit{ true };
std::atomic<bool> g_lit{ true };
int g_pressRow = -1;             // the row the left button went down on (-1: none): a click is a release on that row
int64_t g_padMs = 0;             // the pad or the keys last used
int g_hoverRow = -1;             // the row under the pointer on the calibrated list (-1: off its rows)
bool g_ours = false;             // a list call of the mouse's own running (Jump, SetLit)
uint64_t g_reads = 0;      // the game's reads of the pad so far
int64_t g_pressStart = 0;  // of the queue's first press (0: not started)
int64_t g_pressEnd = 0;    // when it was released (0: still held)
uint64_t g_pressStartRead = 0, g_pressEndRead = 0;

void Queue(uint16_t button, int holdMs = 34, int gapMs = 34)
{
    if (g_queue.size() < 24)
        g_queue.push_back({ button, holdMs, gapMs });
}

void ClearQueue()
{
    g_queue.clear();
    g_jumpRows.store(0, std::memory_order_relaxed);
    g_pressStart = g_pressEnd = 0;
}

uint16_t QueuedButtons(int64_t now)
{
    while (!g_queue.empty())
    {
        const Press& p = g_queue.front();
        if (!g_pressStart)
            g_pressStart = now, g_pressStartRead = g_reads, g_pressEnd = 0;
        if (!g_pressEnd)
        {
            if (now - g_pressStart < p.holdMs || g_reads - g_pressStartRead < 2)
                return p.button;
            g_pressEnd = now, g_pressEndRead = g_reads;
        }
        if (now - g_pressEnd < p.gapMs || g_reads - g_pressEndRead < 2)
            return 0;
        g_queue.pop_front();
        g_pressStart = g_pressEnd = 0;
    }
    return 0;
}

// ---- state -----------------------------------------------------------------------------------------------------

std::mutex g_mutex;
bool g_wasDriving = false;
// camera
double g_lookX = 0, g_lookY = 0; // -1..1, where the mouse has pushed the stick
double g_stickX = 0, g_stickY = 0; // where the stick is: it follows g_look as a thumb would move it
int64_t g_lookMovedMs = 0, g_warpMs = 0;
double g_fakeLastU = -1;
// pointer
double g_lastU = -1, g_lastV = -1;
int64_t g_pointerMovedMs = 0;
bool g_leftWasDown = false, g_clickWaiting = false, g_plainClick = false;
int64_t g_clickMs = 0;
// following the highlight
bool g_following = false;   // d-pad presses are out, or the picture has not settled after them
int g_bursts = 0;           // runs of presses made for this pointer position
int g_askedRows = 0;        // how many rows the last run was for
double g_barBefore = -1;    // where the bar was before it
double g_barSeen = -1;      // where it was last seen
int64_t g_barSeenMs = 0;    // since when it has been there
int64_t g_runDoneMs = 0;    // when the run's last press went out (0: still going)
bool g_stuck = false;       // the bar did not follow: wait for the pointer to move

void Camera(HWND h, const Pointer& p, int64_t now, int16_t& rx, int16_t& ry)
{
    static int64_t last = 0; // (the last time this ran)
    const double dt = std::clamp(double(now - last), 0.0, 50.0) / 1000.0;
    last = now;
    double dx = 0, dy = 0;
    if (p.fake)
    {
        if (g_fakeLastU >= 0)
            dx = (p.u - g_fakeLastU) * 1280.0 / 720.0; // (as a share of the picture's height)
        g_fakeLastU = p.u;
    }
    else if (now - g_warpMs >= 6)
    {
        // the arrow sits in the middle of the window: how far it was moved from there, then back it goes (at most
        // every 6 ms: each move of the arrow is a message for the window)
        RECT rc;
        POINT centre, at;
        if (!GetClientRect(h, &rc))
            return;
        centre.x = rc.right / 2, centre.y = rc.bottom / 2;
        if (!GetCursorPos(&at) || !ClientToScreen(h, &centre))
            return;
        dx = double(at.x - centre.x) / std::max<LONG>(rc.bottom, 1);
        dy = double(at.y - centre.y) / std::max<LONG>(rc.bottom, 1);
        if (at.x != centre.x || at.y != centre.y)
        {
            SetCursorPos(centre.x, centre.y);
            g_warpMs = now;
        }
    }
    // FM3 looks where the right stick points, not how far it is pushed: pushed sideways alone the view cuts to 90
    // degrees the moment the stick passes half way (measured: 0.50 nothing, 0.55 the full side view, in one frame, in
    // the chase and the in-car views alike). The gradual turn a pad gives comes from rolling the stick round its rim
    // from forward (the user, 2026-11-29). So the mouse turns an angle: g_lookX is that angle as a share of half a
    // turn (-1 = behind over the left, 1 = behind over the right; the mouse moved the window's height = half a turn),
    // and the stick is held at the rim in that direction.
    (void)dy;
    if (dx != 0)
    {
        if (Trace() && g_lookX == 0)
            Log("mouse: the camera turns with the mouse");
        g_lookX = std::clamp(g_lookX + dx * Sensitivity(), -1.0, 1.0);
        g_lookMovedMs = now;
    }
    else if (now - g_lookMovedMs > 2000 && g_lookX != 0)
    {
        // 2 s without the mouse: back to the front, half a turn in 0.6 s
        const double step = dt / 0.6;
        g_lookX = std::fabs(g_lookX) <= step ? 0.0 : g_lookX - std::copysign(step, g_lookX);
        if (Trace() && g_lookX == 0)
            Log("mouse: the camera goes back to the front (2 s without the mouse)");
    }
    // The stick's direction follows as a thumb rolls a real one: an ease towards the angle (time constant 90 ms), half
    // a turn in 0.35 s at the fastest.
    {
        double d = (g_lookX - g_stickX) * (1.0 - std::exp(-dt / 0.09));
        const double most = dt / 0.35;
        d = std::clamp(d, -most, most);
        g_stickX = std::fabs(g_lookX - g_stickX - d) < 0.001 ? g_lookX : g_stickX + d;
    }
    // (the pad's own stick wins while it is pushed; with nothing to look at the stick is let go)
    if (abs(rx) < 8000 && abs(ry) < 8000 && (g_stickX != 0 || g_lookX != 0))
    {
        const double angle = g_stickX * 3.14159265358979;
        rx = int16_t(std::lround(std::sin(angle) * 32767));
        ry = int16_t(std::lround(std::cos(angle) * 32767));
    }
}

// The row shown first, less one when the list has a title row on top ("MAIN MENU", "FREE PLAY": +305), which takes
// the first place: so the row in place n is ListTop + n.
int ListTop(uint32_t l)
{
    return int(LoadBE32(l + 316)) - (*GuestPtr<uint8_t>(l + 305) ? 1 : 0);
}

// The bar is where the list's row is, by the list's places.
bool BarIsList(uint32_t l, const Cal& c, const Bar& bar)
{
    const int sel = int(LoadBE32(l + 320)), top = ListTop(l);
    return sel >= 0 && std::fabs(c.y0 + (sel - top) * c.pitch - (bar.top + bar.bottom) / 2) < c.pitch * 0.4 &&
           (bar.left + bar.right) / 2 > c.left && (bar.left + bar.right) / 2 < c.right; // (the ends vary a little row to row)
}

// A known list (still a menu list) whose row is where the bar is: the screen gone back to. 0: none.
uint32_t KnownList(const Bar& bar, uint32_t except)
{
    for (const auto& [l, c] : g_cals)
        if (l != except && LoadBE32(l) == 0x8202F4AC && BarIsList(l, c, bar))
            return l;
    return 0;
}

void Menus(const Pointer& p, int64_t now, uint16_t& buttons)
{
    if (!p.inside)
    {
        g_leftWasDown = false;
        return;
    }
    if (std::fabs(p.u - g_lastU) > 0.002 || std::fabs(p.v - g_lastV) > 0.002)
    {
        g_lastU = p.u, g_lastV = p.v;
        g_pointerMovedMs = now;
        g_movedMs.store(now, std::memory_order_relaxed);
        g_bursts = 0;
        g_stuck = false;
        g_jumpFailed = false;
    }
    // (the buttons are the game's own moves, as the pad's are: after them the game sets its lists' rows itself)
    if (p.right || p.middle || p.x1 || p.x2)
        g_padMs = now;
    if (p.right)
        buttons |= XINPUT_GAMEPAD_B;
    if (p.middle)
        buttons |= XINPUT_GAMEPAD_X;
    if (p.x1)
        buttons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (p.x2)
        buttons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    const int wheel = g_wheel.exchange(0, std::memory_order_relaxed);
    for (int n = g_wheelX.exchange(0, std::memory_order_relaxed); n != 0; n += n > 0 ? -1 : 1)
        Queue(n > 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT);

    // Where the highlight is, and which way the pointer is from it (in rows).
    const bool active = now - g_pointerMovedMs < 3000 || p.left || g_clickWaiting || g_following;
    Bar bar;
    int rows = 0;
    bool onBar = false;
    double centre = 0;
    if (active && FindBar(p.u, bar) && bar.found)
    {
        const double height = bar.bottom - bar.top, pitch = height * 34.0 / 31.0;
        centre = (bar.top + bar.bottom) / 2;
        onBar = p.v >= bar.top - height * 0.06 && p.v < bar.bottom + height * 0.06;
        rows = onBar ? 0 : int(std::lround((p.v - centre) / pitch));
    }

    // Calibrating: the bar still for 100 ms and the list's row unchanged for 150 ms (the picture is a few frames
    // behind the game), then the rows' places follow from the bar's.
    uint32_t list = g_list.load(std::memory_order_relaxed);
    // Is the bar where the list's places say its row is? If not, the screen is another list's (one gone back to): a
    // known list whose row is where the bar is, else none until the game moves the shown one (the d-pad fallback does).
    if (bar.found && list && g_cal.list == list && g_lit.load(std::memory_order_relaxed) && g_wantLit.load(std::memory_order_relaxed) &&
        std::fabs(centre - g_calBar) <= 0.002 && now - g_calBarMs >= 100 && now - g_selMs.load(std::memory_order_relaxed) >= 150 &&
        g_listMovedMs.load(std::memory_order_relaxed) <= g_calMs) // (a list the game moved since is measured again instead)
    {
        if (!BarIsList(list, g_cal, bar))
        {
            const uint32_t other = KnownList(bar, list);
            if (other)
            {
                g_cal = g_cals[other];
                g_list.store(other, std::memory_order_relaxed);
                g_trusted.store(true, std::memory_order_relaxed);
            }
            else
            {
                g_cal = {};
                g_list.store(0, std::memory_order_relaxed);
                g_trusted.store(false, std::memory_order_relaxed);
            }
            if (Trace())
                Log("mouse: the bar is not list %08X's: %s %08X", list, other ? "back to list" : "none known", other);
            list = other;
        }
    }
    // (only while the row is lit: unlit, any other red on screen could pass for the bar; and on a list already known,
    // only a bar of the same size, so another red band never moves its rows)
    if (bar.found && list && g_trusted.load(std::memory_order_relaxed) && g_lit.load(std::memory_order_relaxed) && g_wantLit.load(std::memory_order_relaxed) &&
        (g_cal.list != list || std::fabs((bar.bottom - bar.top) - g_cal.height) < g_cal.height * 0.12))
    {
        if (std::fabs(centre - g_calBar) > 0.002)
            g_calBar = centre, g_calBarMs = now;
        const int sel = int(LoadBE32(list + 320)), top = ListTop(list);
        if (now - g_calBarMs >= 100 && now - g_selMs.load(std::memory_order_relaxed) >= 150 && sel >= 0 && top >= -1 && sel >= top)
        {
            const double pitch = (bar.bottom - bar.top) * 34.0 / 31.0, y0 = centre - (sel - top) * pitch;
            // (the rows' ends: the widest seen on this list, as the bar's vary a little row to row)
            const bool same = g_cal.list == list && std::fabs(g_cal.y0 - y0) <= 0.004 && std::fabs(g_cal.pitch - pitch) <= 0.004;
            const double left = same ? std::min(g_cal.left, bar.left) : bar.left, right = same ? std::max(g_cal.right, bar.right) : bar.right;
            // (a list's places moved: only when the new ones hold for 400 ms, so one look at a bar still sliding or
            // fading between rows never shifts them a row)
            static double pendingY0 = -1;
            static int64_t pendingMs = 0;
            bool moved = g_cal.list != list;
            if (!same && !moved)
            {
                if (std::fabs(pendingY0 - y0) > 0.004)
                    pendingY0 = y0, pendingMs = now;
                moved = now - pendingMs >= 400;
            }
            if (moved || (same && (left < g_cal.left - 0.002 || right > g_cal.right + 0.002)))
            {
                const bool wasConfirmed = same && g_cal.confirmed; // (only the ends widened: still confirmed)
                g_cal = { list, y0, pitch, bar.bottom - bar.top, left, right, wasConfirmed };
                g_cals[list] = g_cal;
                g_calMs = now;
                if (Trace())
                    Log("mouse: list %08X: rows from %.3f, %.3f apart, across %.3f-%.3f", list, y0, pitch, bar.left, bar.right);
            }
        }
        if (g_cal.list == list)
            g_calSeenMs = now;
    }
    // (the list keeps its places while it is the one the game moves last; a new screen's list calibrates afresh)
    // (and while the list is the one on screen: its bar seen where its places say in the last 3 s, or its row unlit by
    // the pointer; a screen without it, a carousel say, leaves the pointer to the rest below)
    if (list && g_cal.list == list && bar.found && BarIsList(list, g_cal, bar))
    {
        g_calSeenMs = now;
        if (!g_cal.confirmed && now - g_calMs >= 300)
        {
            g_cal.confirmed = g_cals[list].confirmed = true;
            if (Trace())
                Log("mouse: list %08X: places confirmed", list);
        }
    }
    if (list && g_cal.list == list && g_cal.pitch > 0 && LoadBE32(list) == 0x8202F4AC &&
        (now - g_calSeenMs < 3000 || !g_lit.load(std::memory_order_relaxed)))
    {
        // the row under the pointer, among the ones shown (hovering never scrolls the list): inside a row's own band
        // and between the bar's ends, so the gaps between rows and the space beside the list are no row
        const int top = ListTop(list), shown = int(LoadBE32(list + 312)), sel = int(LoadBE32(list + 320));
        const int count = int(LoadBE32(list + 288) - LoadBE32(list + 284)) / 4;
        const int slot = int(std::floor((p.v - g_cal.y0) / g_cal.pitch + 0.5));
        const double off = p.v - (g_cal.y0 + slot * g_cal.pitch);
        const bool over = top + slot >= 0 && slot >= 0 && (shown <= 0 || slot < shown + 1) && top + slot < count && std::fabs(off) <= g_cal.height / 2 &&
                          p.u >= g_cal.left && p.u < g_cal.right;
        g_hoverRow = over ? top + slot : -1;
        if (g_pointerMovedMs == now)
        {
            if (over && top + slot != sel)
                g_jumpTo.store(top + slot, std::memory_order_relaxed);
            g_wantLit.store(over || !g_cal.confirmed, std::memory_order_relaxed);
        }
        // the wheel: a row a notch, straight there (the list scrolls when the row is off its end), lit
        if (wheel && count > 0 && sel >= 0)
        {
            g_jumpTo.store(std::clamp(sel - wheel, 0, count - 1), std::memory_order_relaxed);
            g_wantLit.store(true, std::memory_order_relaxed);
        }
        // a click as a PC button's: down on a row, up on the same row (moving off before letting go cancels it)
        const bool pressed = p.left && !g_leftWasDown, released = !p.left && g_leftWasDown;
        g_leftWasDown = p.left;
        g_plainClick = false, g_clickWaiting = false;
        if (pressed)
            g_pressRow = over ? top + slot : -1;
        else if (released)
        {
            if (over && top + slot == g_pressRow)
            {
                if (top + slot != sel)
                    g_jumpTo.store(top + slot, std::memory_order_relaxed);
                Queue(XINPUT_GAMEPAD_A, 50, 40);
                g_padMs = now + 150; // (until the A is let go)
                if (Trace())
                    Log("mouse: click on row %d", top + slot);
            }
            g_pressRow = -1;
        }
        g_following = false;
        return;
    }

    // The wheel: up and down a list; on a screen of side-by-side choices (no list bar: the manufacturer and car
    // carousels, the tiles), left and right, as those screens' d-pad goes (up = left).
    {
        Bar seen;
        Frame f;
        const bool sideways = wheel && (!FindBar(p.u, seen) || !seen.found) && FindFrame(f);
        for (int n = wheel; n != 0; n += n > 0 ? -1 : 1)
            Queue(sideways ? (n > 0 ? XINPUT_GAMEPAD_DPAD_LEFT : XINPUT_GAMEPAD_DPAD_RIGHT)
                           : (n > 0 ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_DOWN));
    }
    const bool pressed = p.left && !g_leftWasDown;
    g_leftWasDown = p.left;
    if (pressed)
    {
        // on another row of a list: A once the bar is there. Else a plain click on what is highlighted.
        g_clickWaiting = bar.found && rows != 0;
        g_plainClick = !g_clickWaiting;
        if (g_clickWaiting)
            g_clickMs = now, g_bursts = 0, g_stuck = false;
        else if (Frame f; !bar.found && FindFrame(f) && !(p.u >= f.left && p.u < f.right && p.v >= f.top && p.v < f.bottom))
        {
            // side-by-side choices: a click beside the framed one moves the choice a step that way (sideways first);
            // a click on the framed one is the plain A
            const uint16_t way = p.u < f.left ? XINPUT_GAMEPAD_DPAD_LEFT : p.u >= f.right ? XINPUT_GAMEPAD_DPAD_RIGHT
                               : p.v < f.top ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_DOWN;
            g_plainClick = false;
            Queue(way, 50, 40);
            if (Trace())
                Log("mouse: click beside the framed choice (frame %.3f-%.3f x %.3f-%.3f, pointer %.3f %.3f): d-pad %s", f.left, f.right, f.top,
                    f.bottom, p.u, p.v, way == XINPUT_GAMEPAD_DPAD_LEFT ? "left" : way == XINPUT_GAMEPAD_DPAD_RIGHT ? "right"
                    : way == XINPUT_GAMEPAD_DPAD_UP ? "up" : "down");
        }
    }
    if (p.left && g_plainClick)
        buttons |= XINPUT_GAMEPAD_A; // (held as long as the button: a held A repeats where the game repeats it)
    if (g_clickWaiting && (now - g_clickMs > 2500 || g_stuck))
        g_clickWaiting = false; // it never got there: no blind A (the bar may hide for a moment while the menu slides)

    if (!bar.found || g_stuck)
    {
        if (g_following && g_runDoneMs && now - g_runDoneMs > 600)
            g_following = false; // (the bar is gone: another screen)
        return;
    }
    // Following: all the presses for the rows the bar is away go out in one run; then the picture must settle (the
    // bar in the same place for 70 ms of new pictures, half a second at most) before it is looked at again.
    if (g_following)
    {
        if (!g_queue.empty() || g_jumpRows.load(std::memory_order_relaxed) != 0)
            return;
        if (!g_runDoneMs)
            g_runDoneMs = now;
        if (std::fabs(centre - g_barSeen) > 0.002)
            g_barSeen = centre, g_barSeenMs = now;
        const bool settled = now - g_runDoneMs >= 70 && now - g_barSeenMs >= 70;
        if (!settled && now - g_runDoneMs < 500)
            return;
        // (a jumped bar is drawn in its new place a few frames later: give it 350 ms to leave)
        if (g_jumped && std::fabs(centre - g_barBefore) < 0.004 && now - g_runDoneMs < 350)
            return;
        g_following = false;
        if (g_jumped && g_jumpEnd.load(std::memory_order_relaxed))
        {
            g_stuck = true; // pointed past the end of the list: nothing to move to
            return;
        }
        if (g_jumped && std::fabs(centre - g_barBefore) < 0.004)
        {
            // the list jumped was not the one on screen: d-pad presses instead (a press also tells Jump the right list)
            g_jumpFailed = true;
            g_list.store(0, std::memory_order_relaxed);
            if (Trace())
                Log("mouse: the jump did not move the highlight: d-pad presses instead");
        }
        else if (std::fabs(centre - g_barBefore) < 0.004 || (rows != 0 && abs(rows) >= abs(g_askedRows)))
        {
            g_stuck = true; // the end of the list, a list that wraps round, or not a list at all
            if (Trace())
                Log("mouse: the highlight did not follow (still %d row%s away): waiting for the pointer to move", abs(rows), abs(rows) == 1 ? "" : "s");
            return;
        }
        if (Trace() && rows == 0)
            Log("mouse: the highlight is under the pointer");
    }
    if (rows == 0)
    {
        if (g_clickWaiting && onBar)
        {
            g_clickWaiting = false;
            Queue(XINPUT_GAMEPAD_A, 70, 60);
            if (Trace())
                Log("mouse: click: A on the row under the pointer");
        }
        return;
    }
    // (the pointer has to rest a moment: sweeping across a list should not drag the bar along)
    // (not for a jump: one call, nothing dragged along)
    if (!g_clickWaiting && now - g_pointerMovedMs < 40 && (g_jumpFailed || !g_list.load(std::memory_order_relaxed)))
        return;
    if (g_bursts >= 4)
    {
        g_stuck = true;
        return;
    }
    // (a screen gone back to whose list is known: its places, no presses)
    if (const uint32_t known = KnownList(bar, 0); known)
    {
        g_cal = g_cals[known];
        g_list.store(known, std::memory_order_relaxed);
        g_trusted.store(true, std::memory_order_relaxed);
        g_jumpFailed = false;
        if (Trace())
            Log("mouse: the bar is list %08X's (known): its places", known);
        return;
    }
    g_bursts++;
    g_following = true;
    g_askedRows = rows;
    g_barBefore = g_barSeen = centre;
    g_barSeenMs = now;
    g_runDoneMs = 0;
    g_jumped = !g_jumpFailed && g_list.load(std::memory_order_relaxed) != 0;
    if (g_jumped)
    {
        g_jumpRows.store(rows, std::memory_order_relaxed);
        if (Trace())
            Log("mouse: pointer %d row%s %s the highlight: jump", abs(rows), abs(rows) == 1 ? "" : "s", rows > 0 ? "below" : "above");
        return;
    }
    for (int i = 0; i < std::min(abs(rows), 12); i++)
        Queue(rows > 0 ? XINPUT_GAMEPAD_DPAD_DOWN : XINPUT_GAMEPAD_DPAD_UP);
    if (Trace())
        Log("mouse: pointer %d row%s %s the highlight (bar %.3f-%.3f, pointer %.3f): d-pad %s x%d", abs(rows), abs(rows) == 1 ? "" : "s",
            rows > 0 ? "below" : "above", bar.top, bar.bottom, p.v, rows > 0 ? "down" : "up", std::min(abs(rows), 12));
}

// The picture read-back runs only while the pointer needs it (see the top of the file).
void Feed(bool wanted)
{
    static int state = -1;
    if (StageBEnabled())
        wanted = true;
    if (state == int(wanted))
        return;
    state = int(wanted);
    regpu::SetFrameFeedPaused(!wanted);
    if (Trace())
        Log("mouse: picture read-back %s", wanted ? "running" : "held");
}
} // namespace

void Apply(uint16_t& buttons, int16_t& rx, int16_t& ry)
{
    if (!Enabled())
        return;
    std::lock_guard lock(g_mutex);
    const int64_t now = NowMs();
    g_reads++;
    // (FM3_GODOT_WINDOW: the game's window is hidden; the pointer is read in the Godot viewer's, which shows the game's
    // picture. Its wheel does not reach the game: the wheel's d-pad works in the game's own window only)
    const HWND h = GodotWindowMode() ? GodotPointerWindow() : Window();
    Pointer p;
    if (!FakePointer(p) && (!h || !RealPointer(h, p)))
    {
        g_hideArrow.store(false, std::memory_order_relaxed);
        Feed(false);
        return;
    }
    const bool driving = Driving();
    if (driving != g_wasDriving)
    {
        g_wasDriving = driving;
        ClearQueue();
        g_clickWaiting = g_following = false;
        g_fakeLastU = -1;
        g_lookX = g_lookY = g_stickX = g_stickY = 0;
        if (driving && h && !p.fake)
        {
            // the arrow to the middle, so the first reading is no jump
            RECT rc;
            POINT centre;
            if (GetClientRect(h, &rc) && (centre.x = rc.right / 2, centre.y = rc.bottom / 2, ClientToScreen(h, &centre)))
                SetCursorPos(centre.x, centre.y);
            g_warpMs = now;
        }
        if (Trace())
            Log("mouse: %s", driving ? "driving: the camera" : "menus: the pointer");
    }
    if (driving)
    {
        g_wheel.store(0, std::memory_order_relaxed); // (the wheel does nothing while driving: no backlog for the next menu)
        g_wheelX.store(0, std::memory_order_relaxed);
        Camera(h, p, now, rx, ry);
    }
    else
    {
        // the pad or the keys: their row lit again (the pointer's hover gives way to them)
        if (buttons || abs(rx) > 8000 || abs(ry) > 8000)
        {
            g_padMs = now;
            g_wantLit.store(true, std::memory_order_relaxed);
        }
        Menus(p, now, buttons);
    }
    buttons |= QueuedButtons(now);
    Feed(!driving && (now - g_pointerMovedMs < 3000 || g_clickWaiting || g_following));
    // The arrow: hidden while driving, and once the pad or the keys are used after it, until the mouse moves again.
    g_hideArrow.store(driving || g_padMs > g_movedMs.load(std::memory_order_relaxed), std::memory_order_relaxed);
}
}

namespace
{
// A guest address that can be read (the game's heap and image).
bool Mapped(uint32_t a) { return a >= 0x40000000u && a < 0xA0000000u && (a & 3) == 0; }

// The list is still a live menu list, and every row it would redraw has its select / unselect calls (vtable +88, +92):
// a list being torn down (its screen closing) keeps its address for a moment with rows already gone.
bool ListAlive(uint32_t list)
{
    if (!Mapped(list) || LoadBE32(list) != 0x8202F4AC)
        return false;
    const uint32_t first = LoadBE32(list + 284), last = LoadBE32(list + 288);
    if (last < first || last - first > 4 * 512 || !Mapped(first))
        return false;
    for (uint32_t a = first; a < last; a += 4)
    {
        const uint32_t item = LoadBE32(a);
        if (!Mapped(item))
            return false;
        const uint32_t vt = LoadBE32(item);
        if (!Mapped(vt) || !LoadBE32(vt + 88) || !LoadBE32(vt + 92))
            return false;
    }
    const uint32_t cb = LoadBE32(list + 60);
    return Mapped(cb) && LoadBE32(cb + 40) != 0;
}
} // namespace

namespace
{
// The highlighted row's look on (its select call, vtable +88) or off (unselect, +92), at once (argument 1, as the list
// itself does when it redraws every row). Its row stays the list's.
void SetLit(PPCContext& ctx, uint32_t list, bool lit)
{
    mouse::g_lit.store(lit, std::memory_order_relaxed);
    const int sel = int(LoadBE32(list + 320)), top = int(LoadBE32(list + 316));
    const int index = sel - top + (*GuestPtr<uint8_t>(list + 305) ? 1 : 0);
    const uint32_t first = LoadBE32(list + 284), count = (LoadBE32(list + 288) - first) / 4;
    if (sel < 0 || index < 0 || uint32_t(index) >= count)
        return;
    const uint32_t item = LoadBE32(first + 4 * index);
    // Off: the row's own unselect. On: the list redrawn on its row (every row at once), as the list itself lights a
    // row. (Unselecting makes the list fall back to its previous row: the row and the previous are put back after.)
    const uint32_t prev = LoadBE32(list + 324);
    const uint64_t r3 = ctx.r3.u64, r4 = ctx.r4.u64, r5 = ctx.r5.u64;
    mouse::g_ours = true;
    if (lit)
    {
        *GuestPtr<uint8_t>(list + 345) = 1;
        ctx.r3.u64 = list;
        ctx.r4.u64 = uint32_t(sel);
        ctx.r5.u64 = 0;
        GuestCall(ctx, 0x82421D90);
    }
    else
    {
        ctx.r3.u64 = item;
        ctx.r4.u64 = 1;
        GuestCall(ctx, LoadBE32(LoadBE32(item) + 92));
    }
    mouse::g_ours = false;
    ctx.r3.u64 = r3, ctx.r4.u64 = r4, ctx.r5.u64 = r5;
    StoreBE32(list + 320, uint32_t(sel));
    StoreBE32(list + 324, prev);
    mouse::g_lit.store(lit, std::memory_order_relaxed);
    if (mouse::Trace())
        Log("mouse: row %d %s", sel, lit ? "lit" : "unlit (the pointer is off the rows)");
}
} // namespace

void mouse::Jump(PPCContext& ctx)
{
    const int to = g_jumpTo.exchange(-1, std::memory_order_relaxed);
    int rows = g_jumpRows.exchange(0, std::memory_order_relaxed);
    const uint32_t list = g_list.load(std::memory_order_relaxed);
    const bool want = g_wantLit.load(std::memory_order_relaxed);
    if (!list || (!rows && to < 0 && want == g_lit.load(std::memory_order_relaxed)))
        return;
    if (!ListAlive(list))
    {
        g_list.store(0, std::memory_order_relaxed);
        return;
    }
    if (!rows && to < 0)
    {
        SetLit(ctx, list, want);
        return;
    }
    const int from = int(LoadBE32(list + 320)); // its highlighted row (+324: the one before)
    if (from < 0)
        return;
    if (to >= 0)
        rows = to - from;
    if (!rows)
        return;
    // (the call clamps the row to the list's length)
    const uint64_t r3 = ctx.r3.u64, r4 = ctx.r4.u64, r5 = ctx.r5.u64;
    ctx.r3.u64 = list;
    ctx.r4.u64 = uint32_t(std::max(0, from + rows));
    ctx.r5.u64 = 0;
    // +345: the list's "set every row at once" flag (the call clears it): rows switch with no slide, so the bar
    // snaps to the pointer instead of animating across like a d-pad press
    *GuestPtr<uint8_t>(list + 345) = 1;
    g_ours = true;
    GuestCall(ctx, 0x82421D90);
    g_ours = false;
    ctx.r3.u64 = r3, ctx.r4.u64 = r4, ctx.r5.u64 = r5;
    g_jumpEnd.store(int(LoadBE32(list + 320)) == from, std::memory_order_relaxed);
    if (Trace())
        Log("mouse: list %08X row %d -> %d", list, from, int(LoadBE32(list + 320)));
}

// A menu list's highlight set (list, row, 0): d-pad presses, new screens and Jump. The list moved last is the one shown.
PPC_FUNC_IMPL(__imp__sub_82421D90);
PPC_FUNC(sub_82421D90)
{
    const uint32_t list = ctx.r3.u32, before = LoadBE32(list + 320);
    // The pointer owns the row of a list whose rows it knows while the mouse is the last thing used: the game's own
    // moves of that list's row (it puts an unhovered list back on its previous row, and lights it) are let through only
    // to the row under the pointer. The pad and the keys, the mouse's own calls and another list (a new screen) go through.
    if (!mouse::g_ours && list == mouse::g_list.load(std::memory_order_relaxed) && mouse::g_cal.list == list && mouse::g_cal.confirmed &&
        mouse::g_movedMs.load(std::memory_order_relaxed) > mouse::g_padMs && mouse::NowMs() - mouse::g_padMs > 200 &&
        int(ctx.r4.u32) != mouse::g_hoverRow)
        return;
    // (another list: a new screen, lit as the game draws it until the pointer has its rows' places)
    if (mouse::g_list.exchange(list, std::memory_order_relaxed) != list)
    {
        mouse::g_wantLit.store(true, std::memory_order_relaxed);
        // (a list met again: its known places, checked against the bar as any are)
        if (const auto known = mouse::g_cals.find(list); known != mouse::g_cals.end())
            {
                mouse::g_cal = known->second;
                mouse::g_cal.confirmed = false; // (seen to hold again before the pointer unlights anything)
            }
    }
    mouse::g_trusted.store(true, std::memory_order_relaxed);
    if (!mouse::g_ours)
        mouse::g_listMovedMs.store(mouse::NowMs(), std::memory_order_relaxed);
    const bool redraw = *GuestPtr<uint8_t>(list + 345) != 0;
    __imp__sub_82421D90(ctx, base);
    // (the call draws its row lit when the row changes or every row is redrawn; the same row again draws nothing)
    if (LoadBE32(list + 320) != before || redraw)
        mouse::g_lit.store(true, std::memory_order_relaxed);
    if (LoadBE32(list + 320) != before)
        mouse::g_selMs.store(mouse::NowMs(), std::memory_order_relaxed);
}
