// XAM: users, profiles, system UI, content packages, input, notifications.
// The port runs headless: one signed-in local profile, every system dialog
// answered with its default.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <vector>

#include "hooks/grid_test.h"
#include "hooks/data_out.h"
#include "hooks/live_camera.h"
#include "input/mouse.h"
#include "input/pads.h"
#include "input/wheel/wheel_system.h"
#include "kernel/imports.h"
#include "kernel/runtime.h"
#include "kernel/thread.h"
#include "kernel/vfs.h"
#include "live_switch.h"
#include "loader.h"

bool GodotWindowInFront(); // godot_window.cpp (FM3_GODOT_WINDOW: the Godot viewer's window counts as the game's)
#include "regpu/regpu.h"
#include "settings.h"
#include "zip.h"

#include <windows.h>
#include <Xinput.h>
#pragma comment(lib, "xinput.lib")

namespace
{
// The profile's offline XUID (0xE000...). The saves are signed for their owner, so it is kept in
// the profile folder (profiles\<name>\xuid): a copied, renamed or imported profile stays valid.
// A profile without the file gets the one derived from its name (what every profile had before).
uint64_t Xuid()
{
    static const uint64_t xuid = [] {
        const auto file = ContentDir().parent_path() / "xuid";
        if (FILE* f = _wfopen(file.c_str(), L"r"))
        {
            unsigned long long v = 0;
            const bool ok = fscanf(f, "%llx", &v) == 1 && (v >> 60) == 0xE;
            fclose(f);
            if (ok)
                return uint64_t(v);
        }
        uint64_t h = 0xCBF29CE484222325ull;
        for (char c : GetSettings().profile)
            h = (h ^ uint8_t(c)) * 0x100000001B3ull;
        const uint64_t derived = 0xE000000000000000ull | (h & 0x0000FFFFFFFFFFFFull);
        if (FILE* f = _wfopen(file.c_str(), L"w"))
        {
            fprintf(f, "%016llX\n", (unsigned long long)derived);
            fclose(f);
        }
        return derived;
    }();
    return xuid;
}

// The profile is signed in on the controller that last pressed Start or A when the sign-in guide
// opens (user 0 until then).
std::atomic<uint32_t> g_signedInUser{ 0 }, g_lastActiveUser{ 0 };
bool IsSignedIn(uint32_t u) { return u == g_signedInUser.load(); }
uint32_t SignInMask() { return 1u << g_signedInUser.load(); }

constexpr uint32_t kContentDataSize = 0x134;

// XCONTENT_DATA: deviceId, contentType, displayName[128] (UTF-16 BE), fileName[42].
struct ContentItem
{
    uint32_t type = 0;
    std::u16string displayName;
    std::string fileName;
};

std::filesystem::path ContentTypeDir(uint32_t type)
{
    char t[16];
    snprintf(t, sizeof(t), "%08X", type);
    return ContentDir() / t;
}

// Display names live beside the packages (<fileName>.title, UTF-16 LE), outside what the game sees.
std::filesystem::path TitlePath(uint32_t type, const std::string& fileName) { return ContentTypeDir(type) / (fileName + ".title"); }

struct ListenerObject : KernelObject
{
    ListenerObject() : KernelObject(Kind::Other) {}
    uint64_t mask = 0;
    std::deque<std::pair<uint32_t, uint32_t>> queue; // id, param
};

struct EnumeratorObject : KernelObject
{
    EnumeratorObject() : KernelObject(Kind::Other) {}
    std::vector<ContentItem> items;
    size_t next = 0;
};

std::mutex g_listenerMutex;
}

// Users ------------------------------------------------------------------------

GUEST_EXPORT(XamUserGetSigninState)
{
    Return(ctx, IsSignedIn(ctx.r3.u32) ? 1 : 0); // signed in locally
}

GUEST_EXPORT(XamUserGetXUID)
{
    // (user, type, xuid*)
    if (!IsSignedIn(ctx.r3.u32))
    {
        Return(ctx, X_ERROR_NO_SUCH_USER);
        return;
    }
    StoreBE64(ctx.r5.u32, Xuid());
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamUserGetName)
{
    // (user, buffer, size)
    if (!IsSignedIn(ctx.r3.u32))
    {
        Return(ctx, X_ERROR_NO_SUCH_USER);
        return;
    }
    const char* name = GetSettings().profile.c_str();
    const uint32_t size = ctx.r5.u32;
    if (size)
    {
        strncpy(GuestPtr<char>(ctx.r4.u32), name, size);
        GuestPtr<char>(ctx.r4.u32)[size - 1] = 0;
    }
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamUserCheckPrivilege)
{
    // (user, mask, result*)
    if (!IsSignedIn(ctx.r3.u32))
    {
        StoreIfNonNull(ctx.r5.u32, 0);
        Return(ctx, X_ERROR_NO_SUCH_USER);
        return;
    }
    StoreIfNonNull(ctx.r5.u32, 1);
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamUserGetSigninInfo)
{
    // (user, flags, info*): XUSER_SIGNIN_INFO { u64 xuid, u32 flags, u32 state, u32 guest number,
    // u32 sponsor index, char name[16] }.
    const uint32_t info = ctx.r5.u32;
    if (info)
        memset(GuestPtr(info), 0, 0x20);
    if (!IsSignedIn(ctx.r3.u32))
    {
        Return(ctx, X_ERROR_NO_SUCH_USER);
        return;
    }
    if (info)
    {
        StoreBE64(info, Xuid());
        StoreBE32(info + 8, 0);
        StoreBE32(info + 12, 1); // signed in locally
        strncpy(GuestPtr<char>(info + 16), GetSettings().profile.c_str(), 15);
    }
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamUserAreUsersFriends)
{
    Return(ctx, X_ERROR_NO_SUCH_USER);
}

GUEST_EXPORT(XamUserReadProfileSettings)
{
    // (titleId, user, xuidCount, xuids, settingCount, settingIds*, bufferSize*, buffer, overlapped)
    // Every setting answers its default (the profile has never saved one).
    const uint32_t settingCount = ctx.r7.u32, settingIds = ctx.r8.u32, sizePtr = ctx.r9.u32, buffer = ctx.r10.u32;
    const uint32_t overlapped = StackArg(ctx, 8);
    // XUSER_READ_PROFILE_SETTING_RESULT { u32 count, u32 settings* } then
    // XUSER_PROFILE_SETTING of 0x28 bytes: { u32 source, (pad), u32 user at +8, u32 id at +0x10,
    // XUSER_DATA at +0x18: { u8 type, pad, 8-byte value } }.
    const uint32_t needed = 8 + settingCount * 0x28;
    if (!buffer || LoadBE32(sizePtr) < needed)
    {
        StoreBE32(sizePtr, needed);
        Return(ctx, 122); // ERROR_INSUFFICIENT_BUFFER
        return;
    }
    memset(GuestPtr(buffer), 0, needed);
    StoreBE32(buffer, settingCount);
    StoreBE32(buffer + 4, buffer + 8);
    for (uint32_t i = 0; i < settingCount; i++)
    {
        const uint32_t s = buffer + 8 + i * 0x28;
        const uint32_t id = LoadBE32(settingIds + i * 4);
        // A profile that has never saved a setting answers its default: source 1
        // (X_USER_PROFILE_SETTING_SOURCE_DEFAULT; 0 is "not found"),
        // the type the id's high nibble names (1 int32, 2 int64, 3 double, 4 wstring, 5 float,
        // 6 binary, 7 datetime) and a zero value.
        StoreBE32(s + 0x00, 1);
        StoreBE32(s + 0x08, ctx.r4.u32);
        StoreBE32(s + 0x10, id);
        *GuestPtr<uint8_t>(s + 0x18) = uint8_t((id >> 28) & 0xF);
    }
    if (overlapped)
    {
        CompleteOverlapped(overlapped, X_ERROR_SUCCESS);
        Return(ctx, X_ERROR_IO_PENDING);
        return;
    }
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamUserCreateStatsEnumerator)
{
    Return(ctx, X_ERROR_FUNCTION_FAILED);
}

// System ------------------------------------------------------------------------

GUEST_EXPORT(XGetAVPack) { Return(ctx, 6); }        // HDMI
GUEST_EXPORT(XGetGameRegion) { Return(ctx, 0xFFFF); }
GUEST_EXPORT(XGetLanguage) { Return(ctx, GetSettings().language); } // settings.ini language
GUEST_EXPORT(XamGetSystemVersion) { Return(ctx, 0x20004B07); }
GUEST_EXPORT(XNetLogonGetTitleID) { Return(ctx, g_title.titleId); }

GUEST_EXPORT(XamGetExecutionId)
{
    StoreIfNonNull(ctx.r3.u32, g_title.executionId);
    Return(ctx, X_STATUS_SUCCESS);
}

GUEST_EXPORT(XamAlloc)
{
    // (flags, size, out*)
    const uint32_t address = GuestAlloc(Heap::Virtual, ctx.r4.u32);
    StoreIfNonNull(ctx.r5.u32, address);
    Return(ctx, address ? X_ERROR_SUCCESS : 8);
}

GUEST_EXPORT(XamFree)
{
    GuestFree(ctx.r3.u32);
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamLoaderGetLaunchDataSize)
{
    StoreIfNonNull(ctx.r3.u32, 0);
    Return(ctx, X_ERROR_NOT_FOUND);
}

GUEST_EXPORT(XamLoaderGetLaunchData)
{
    Return(ctx, X_ERROR_NOT_FOUND);
}

GUEST_EXPORT(XamLoaderSetLaunchData)
{
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamLoaderLaunchTitle)
{
    Log("XamLoaderLaunchTitle(\"%s\"): exiting", GuestString(ctx.r3.u32).c_str());
    std::_Exit(0);
}

GUEST_EXPORT(XamLoaderTerminateTitle)
{
    Log("XamLoaderTerminateTitle: exiting");
    std::_Exit(0);
}

// Notifications -----------------------------------------------------------------

namespace
{
std::vector<std::weak_ptr<ListenerObject>> g_listeners;
}

GUEST_EXPORT(XamNotifyCreateListener)
{
    // (areas mask (u64), unknown)
    auto listener = std::make_shared<ListenerObject>();
    listener->mask = ctx.r3.u64;
    // Startup state as a fresh console reports it.
    listener->queue.push_back({ 0x0000000A, SignInMask() }); // XN_SYS_SIGNINCHANGED: the signed-in user
    listener->queue.push_back({ 0x00000009, 0 }); // XN_SYS_UI: hidden
    {
        std::lock_guard lock(g_listenerMutex);
        g_listeners.push_back(listener);
    }
    Return(ctx, CreateHandle(listener));
}

GUEST_EXPORT(XNotifyGetNext)
{
    // (handle, matchId, id*, param*)
    auto object = GetHandle(ctx.r3.u32);
    if (!object)
    {
        Return(ctx, 0);
        return;
    }
    auto& listener = static_cast<ListenerObject&>(*object);
    std::lock_guard lock(g_listenerMutex);
    const uint32_t match = ctx.r4.u32;
    for (auto it = listener.queue.begin(); it != listener.queue.end(); ++it)
    {
        if (match && it->first != match)
            continue;
        StoreIfNonNull(ctx.r5.u32, it->first);
        StoreIfNonNull(ctx.r6.u32, it->second);
        listener.queue.erase(it);
        Return(ctx, 1);
        return;
    }
    Return(ctx, 0);
}

// System UI: answered at once ------------------------------------------------------

namespace
{
void FinishUi(PPCContext& ctx, uint32_t overlapped, uint32_t result = X_ERROR_SUCCESS)
{
    if (overlapped)
    {
        CompleteOverlapped(overlapped, result);
        Return(ctx, X_ERROR_IO_PENDING);
    }
    else
        Return(ctx, result);
}
}

GUEST_EXPORT(XamShowSigninUI)
{
    // The sign-in guide opens and closes at once, with the profile signed in on the controller that
    // pressed Start or A last.
    g_signedInUser = g_lastActiveUser.load();
    Log("signin: profile signed in on user %u", g_signedInUser.load());
    std::lock_guard lock(g_listenerMutex);
    for (auto& weak : g_listeners)
        if (auto l = weak.lock())
        {
            l->queue.push_back({ 0x00000009, 1 }); // XN_SYS_UI: shown
            l->queue.push_back({ 0x0000000A, SignInMask() }); // XN_SYS_SIGNINCHANGED: the signed-in user
            l->queue.push_back({ 0x00000009, 0 }); // XN_SYS_UI: hidden
        }
    Return(ctx, X_ERROR_SUCCESS);
}
GUEST_EXPORT(XamShowFriendsUI) { Return(ctx, X_ERROR_SUCCESS); }
GUEST_EXPORT(XamShowGamerCardUIForXUID) { Return(ctx, X_ERROR_SUCCESS); }
GUEST_EXPORT(XamShowDirtyDiscErrorUI)
{
    Fatal("the title reported a disc read error (XamShowDirtyDiscErrorUI): check the game files");
}

GUEST_EXPORT(XamShowDeviceSelectorUI)
{
    // (user, contentType, flags, totalRequested (u64, one register), deviceId*, overlapped)
    StoreIfNonNull(ctx.r7.u32, 1); // the hard drive
    FinishUi(ctx, ctx.r8.u32);
}

GUEST_EXPORT(XamShowMessageBoxUI)
{
    // (user, title, text, buttonCount, buttons, focus, flags, result* (r10), overlapped (stack))
    auto wide = [](uint32_t p) {
        std::string out;
        for (uint32_t i = 0; p && i < 512; i++)
        {
            const uint16_t c = __builtin_bswap16(GuestPtr<uint16_t>(p)[i]);
            if (!c)
                break;
            out += c < 0x80 ? char(c) : '?';
        }
        return out;
    };
    std::string text = wide(ctx.r4.u32) + " | " + wide(ctx.r5.u32);
    for (uint32_t b = 0; b < ctx.r6.u32 && b < 4; b++)
        text += " [" + wide(LoadBE32(ctx.r7.u32 + b * 4)) + "]";
    Log("message box: %s", text.c_str());
    StoreIfNonNull(ctx.r10.u32, 0); // result: first button
    FinishUi(ctx, StackArg(ctx, 8));
}

GUEST_EXPORT(XamShowMessageBoxUIEx)
{
    StoreIfNonNull(StackArg(ctx, 8), 0);
    FinishUi(ctx, StackArg(ctx, 9));
}

GUEST_EXPORT(XamShowKeyboardUI)
{
    // (user, flags, default text, title, description, result buffer, max length, overlapped)
    const uint32_t def = ctx.r5.u32, out = ctx.r8.u32, max = ctx.r9.u32;
    if (out && max)
    {
        uint32_t i = 0;
        for (; def && i + 1 < max; i++)
        {
            const uint16_t c = GuestPtr<uint16_t>(def)[i];
            if (!c)
                break;
            GuestPtr<uint16_t>(out)[i] = c;
        }
        GuestPtr<uint16_t>(out)[i] = 0;
    }
    FinishUi(ctx, ctx.r10.u32);
}

// Input ----------------------------------------------------------------------------------

// Racing wheels come first: guest users 0..n-1 are the n wheels DirectInput finds (the wheel, the
// first player's, is user 0; src/input/wheel), each presented as an Xbox 360 Wireless Racing Wheel.
// The other guest users are host XInput pads 0-3 in order. User 0 also takes the keyboard
// (merged with pad 0 or the wheel if one is connected), so the game is playable without
// a controller:
//   W / S        throttle / brake (right / left trigger)
//   A / D        steer (left stick)
//   arrow keys   d-pad (menus)      I/J/K/L   right stick (camera)
//   Enter        A (select)         Backspace B (back)
//   Space        X (handbrake)      Y         Y
//   Q / E        left / right shoulder (gear down / up)
//   Tab          Back (view)        Escape    Start (pause)
// FM3_AUTOSTART taps START + A every 3 s for unattended test runs.
namespace
{
struct PadState
{
    uint16_t buttons = 0;
    uint8_t leftTrigger = 0, rightTrigger = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};

bool Key(int vk)
{
    return GetAsyncKeyState(vk) & 0x8000;
}

// FM3_INPUT_BACKGROUND=1 (2026-11-23, for the live mirror: the player watches the Godot viewer's window, not the
// game's): keyboard and wheel input count whichever window is in front. Off by default.
bool InputInBackground()
{
    static const bool on = [] {
        const char* v = getenv("FM3_INPUT_BACKGROUND");
        const bool b = v && *v && strcmp(v, "0") != 0;
        if (b)
            Log("input: keyboard and wheel read whichever window is in front (FM3_INPUT_BACKGROUND)");
        return b;
    }();
    return on;
}

// FM3_VIRTUAL_PAD_ONLY=1 (2026-12-01, user request: automated boots must not react to the player's keyboard, mouse,
// pads or wheel): player 1 gets only the debug server's virtual pad and the scripted routes (grid test, FM3_TOUR,
// FM3_INPUT_SCRIPT); no XInput / native pad / wheel is read (the wheel system isn't even started, so no force
// feedback either), no rumble, no keyboard, no mouse (no pointer, no cursor re-centring). On by default with
// FM3_MINIMIZED=1 (every boot Claude starts); FM3_VIRTUAL_PAD_ONLY=0 keeps the real devices then.
bool VirtualPadOnly()
{
    static const bool on = [] {
        auto set = [](const char* name) {
            const char* v = getenv(name);
            return v && *v ? (strcmp(v, "0") != 0 ? 1 : 0) : -1;
        };
        const int explicitly = set("FM3_VIRTUAL_PAD_ONLY");
        const bool b = explicitly >= 0 ? explicitly == 1 : set("FM3_MINIMIZED") == 1;
        if (b)
            Log("input: virtual pad only (FM3_VIRTUAL_PAD_ONLY): keyboard, mouse, pads and wheels are not read");
        return b;
    }();
    return on;
}

// Keyboard input only counts while one of this process's windows is in front (unless FM3_INPUT_BACKGROUND), or, with
// FM3_GODOT_WINDOW (godot_window.cpp: the game's window hidden), the Godot viewer's.
bool GameWindowHasFocus()
{
    if (VirtualPadOnly())
        return false;
    if (InputInBackground() || GodotWindowInFront())
        return true;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// The racing wheels, started on first use with the wheel_* settings (settings.ini).
wheel::System& WheelInput()
{
    static wheel::System& sys = [] () -> wheel::System& {
        wheel::SetLog([](const char* line) { Log("%s", line); });
        wheel::System& s = wheel::System::Get();
        if (VirtualPadOnly())
            return s; // never started: no wheels, no force feedback
        s.Start(wheel::Config::From([](const char* key) { return GetSettings().Extra(key); }));
        s.SetFocusCheck(!InputInBackground());
        return s;
    }();
    return sys;
}

// onWheel: user 0 is a racing wheel, whose right stick and left stick Y carry the gear, the clutch
// and the handbrake, so the keyboard's camera keys stay off it.
void AddKeyboard(PadState& s, bool onWheel)
{
    if (!GameWindowHasFocus())
        return;
    struct Map
    {
        int vk;
        uint16_t button;
    };
    static const Map buttons[] = {
        { VK_UP, XINPUT_GAMEPAD_DPAD_UP }, { VK_DOWN, XINPUT_GAMEPAD_DPAD_DOWN }, { VK_LEFT, XINPUT_GAMEPAD_DPAD_LEFT },
        { VK_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT }, { VK_ESCAPE, XINPUT_GAMEPAD_START }, { VK_TAB, XINPUT_GAMEPAD_BACK },
        { 'Q', XINPUT_GAMEPAD_LEFT_SHOULDER }, { 'E', XINPUT_GAMEPAD_RIGHT_SHOULDER }, { VK_RETURN, XINPUT_GAMEPAD_A },
        { VK_BACK, XINPUT_GAMEPAD_B }, { VK_SPACE, XINPUT_GAMEPAD_X }, { 'Y', XINPUT_GAMEPAD_Y },
    };
    for (const Map& m : buttons)
        if (Key(m.vk))
            s.buttons |= m.button;
    if (Key('W'))
        s.rightTrigger = 255;
    if (Key('S'))
        s.leftTrigger = 255;
    if (Key('A') != Key('D'))
        s.lx = Key('A') ? -32767 : 32767;
    if (onWheel)
        return;
    if (Key('J') != Key('L'))
        s.rx = Key('J') ? -32767 : 32767;
    if (Key('I') != Key('K'))
        s.ry = Key('K') ? -32767 : 32767;
}

// The host XInput pad of a guest user that is no wheel (-1: none).
int XInputIndex(uint32_t user)
{
    const int i = int(user) - WheelInput().Wheels();
    return i >= 0 && i < XUSER_MAX_COUNT ? i : -1;
}

// Native PlayStation / Nintendo pads (src/input/pads, 2026-11-29) fill the players that have no XInput pad, in order:
// with nothing on XInput the first native pad is player 1; with one Xbox pad it is player 2. For that, whether XInput
// pad i is connected: noted by every read of the pad itself, else asked at most twice a second (an empty slot is slow
// to ask).
struct XInputSeen
{
    std::atomic<bool> known{ false }, on{ false };
    std::atomic<int64_t> atMs{ 0 };
};
XInputSeen g_xinputSeen[XUSER_MAX_COUNT];

int64_t InputNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void NoteXInput(int i, bool on)
{
    g_xinputSeen[i].on = on;
    g_xinputSeen[i].atMs = InputNowMs();
    g_xinputSeen[i].known = true;
}

bool XInputConnected(int i)
{
    if (!g_xinputSeen[i].known || InputNowMs() - g_xinputSeen[i].atMs > 500)
    {
        XINPUT_STATE x{};
        NoteXInput(i, XInputGetState(DWORD(i), &x) == ERROR_SUCCESS);
    }
    return g_xinputSeen[i].on;
}

// The native pad slot of the player whose XInput pad `pad` is not connected.
int NativeSlot(int pad)
{
    int n = 0;
    for (int i = 0; i < pad; i++)
        if (!XInputConnected(i))
            n++;
    return n;
}

// Returns false if nothing is connected for this user. gameRead: the game reads the state (not its
// capabilities or vibration), which moves a wheel's H-pattern gear request on.
bool ReadPad(uint32_t user, PadState& s, bool gameRead = true)
{
    bool connected = false;
    const bool isWheel = user < XUSER_MAX_COUNT && int(user) < WheelInput().Wheels();
    XINPUT_STATE x{};
    if (wheel::Pad p; isWheel && WheelInput().Read(int(user), p, gameRead, GameWindowHasFocus()))
    {
        connected = true;
        s.buttons = p.buttons;
        s.leftTrigger = p.lt;
        s.rightTrigger = p.rt;
        s.lx = p.lx;
        s.ly = p.ly;
        s.rx = p.rx;
        s.ry = p.ry;
    }
    else if (const int pad = isWheel || VirtualPadOnly() ? -1 : XInputIndex(user); pad >= 0)
    {
        const bool xinput = XInputGetState(DWORD(pad), &x) == ERROR_SUCCESS;
        NoteXInput(pad, xinput);
        if (xinput)
        {
            connected = true;
            s.buttons = x.Gamepad.wButtons; // same bit layout as the 360
            s.leftTrigger = x.Gamepad.bLeftTrigger;
            s.rightTrigger = x.Gamepad.bRightTrigger;
            s.lx = x.Gamepad.sThumbLX;
            s.ly = x.Gamepad.sThumbLY;
            s.rx = x.Gamepad.sThumbRX;
            s.ry = x.Gamepad.sThumbRY;
        }
        else if (pads::State n; pads::Read(NativeSlot(pad), n)) // a PlayStation / Nintendo pad (src/input/pads)
        {
            connected = true;
            s.buttons = n.buttons;
            s.leftTrigger = n.leftTrigger;
            s.rightTrigger = n.rightTrigger;
            s.lx = n.lx;
            s.ly = n.ly;
            s.rx = n.rx;
            s.ry = n.ry;
        }
    }
    if (user == 0)
    {
        connected = true;
        AddKeyboard(s, isWheel); // (nothing with FM3_VIRTUAL_PAD_ONLY: GameWindowHasFocus is false then)
        // The mouse (src/input/mouse.cpp): a pointer in the menus, the camera (the right stick) while driving. Not on a
        // wheel's right stick, which carries its shifter.
        if (gameRead && !VirtualPadOnly())
        {
            int16_t rx = s.rx, ry = s.ry;
            mouse::Apply(s.buttons, rx, ry);
            if (!isWheel)
                s.rx = rx, s.ry = ry;
        }
        if (GridTestPressA()) // grid_test=1: A presses from boot to the race start (src/hooks/grid_test.cpp)
            s.buttons |= XINPUT_GAMEPAD_A;
        static LiveSwitch autoStart("FM3_AUTOSTART");
        static const auto start = Clock::now();
        // FM3_INPUT_SCRIPT="7:START,10:A,14:RIGHT,...": press each button for
        // 150 ms at that many seconds after boot (repro runs).
        static const std::vector<std::pair<double, uint16_t>> script = [] {
            std::vector<std::pair<double, uint16_t>> v;
            static const std::pair<const char*, uint16_t> names[] = { { "A", XINPUT_GAMEPAD_A }, { "B", XINPUT_GAMEPAD_B },
                { "X", XINPUT_GAMEPAD_X }, { "Y", XINPUT_GAMEPAD_Y }, { "START", XINPUT_GAMEPAD_START }, { "BACK", XINPUT_GAMEPAD_BACK },
                { "UP", XINPUT_GAMEPAD_DPAD_UP }, { "DOWN", XINPUT_GAMEPAD_DPAD_DOWN }, { "LEFT", XINPUT_GAMEPAD_DPAD_LEFT },
                { "RIGHT", XINPUT_GAMEPAD_DPAD_RIGHT }, { "LB", XINPUT_GAMEPAD_LEFT_SHOULDER }, { "RB", XINPUT_GAMEPAD_RIGHT_SHOULDER } };
            const char* s = getenv("FM3_INPUT_SCRIPT");
            while (s && *s)
            {
                char* end;
                const double t = strtod(s, &end);
                if (*end != ':')
                    break;
                const char* name = end + 1;
                size_t len = strcspn(name, ",");
                if (len == 2 && strncmp(name, "RT", 2) == 0) // "45:RT": right trigger held from 45 s on
                    v.emplace_back(t, 0xFFFF);
                for (auto& [n, b] : names)
                    if (strlen(n) == len && strncmp(n, name, len) == 0)
                        v.emplace_back(t, b);
                s = name + len + (name[len] == ',' ? 1 : 0);
            }
            return v;
        }();
        // FM3_TOUR=<steps>: hands-off route through the menus and races (shader tour).
        // Steps (comma separated): a button name (A, B, X, Y, START, BACK, UP, DOWN, LEFT,
        // RIGHT, LB, RB), "WAIT:<seconds>", "IDLE" (wait until the renderer has no compile
        // running; at least 2 s), "RT:<seconds>" (hold the right trigger), "QUIT" (save
        // caches and exit). Each button press lasts 150 ms followed by a 600 ms gap.
        {
            // quick_race=1 (settings.ini, launcher "Start in a quick race", FM3_QUICK_RACE=1) without FM3_TOUR: the route
            // title > Free Play > Quick Race > manufacturer, car, track, assists & difficulty > race (session 17: reached
            // the race ~55 s after launch with the intro skipped; generous gaps, as the presses are timed).
            static const char* tourEnv = getenv("FM3_TOUR") ? getenv("FM3_TOUR")
                : GetSettings().quickRace ? "WAIT:10,START,WAIT:8,DOWN,WAIT:1,A,WAIT:3,A,WAIT:4,A,WAIT:4,A,WAIT:4,A,WAIT:4,A,WAIT:4,A,WAIT:4,A"
                : nullptr;
            struct Tour
            {
                std::vector<std::string> steps;
                size_t index = 0;
                Clock::time_point stepStart{};
                bool started = false;
                std::string Step() const { return index < steps.size() ? steps[index] : std::string(); }
            };
            static Tour tour = [&] {
                Tour t;
                for (const char* p = tourEnv ? tourEnv : ""; p && *p;)
                {
                    const size_t len = strcspn(p, ",");
                    if (len)
                        t.steps.emplace_back(p, len);
                    p += len + (p[len] == ',' ? 1 : 0);
                }
                return t;
            }();
            static std::mutex tourMutex;
            if (!tour.steps.empty())
            {
                std::lock_guard lock(tourMutex);
                const auto now = Clock::now();
                if (!tour.started)
                {
                    tour.started = true;
                    tour.stepStart = now;
                }
                static const std::pair<const char*, uint16_t> names[] = { { "A", XINPUT_GAMEPAD_A }, { "B", XINPUT_GAMEPAD_B },
                    { "X", XINPUT_GAMEPAD_X }, { "Y", XINPUT_GAMEPAD_Y }, { "START", XINPUT_GAMEPAD_START }, { "BACK", XINPUT_GAMEPAD_BACK },
                    { "UP", XINPUT_GAMEPAD_DPAD_UP }, { "DOWN", XINPUT_GAMEPAD_DPAD_DOWN }, { "LEFT", XINPUT_GAMEPAD_DPAD_LEFT },
                    { "RIGHT", XINPUT_GAMEPAD_DPAD_RIGHT }, { "LB", XINPUT_GAMEPAD_LEFT_SHOULDER }, { "RB", XINPUT_GAMEPAD_RIGHT_SHOULDER } };
                const double elapsed = std::chrono::duration<double>(now - tour.stepStart).count();
                const std::string step = tour.Step();
                bool advance = false;
                if (step.empty() || step == "QUIT")
                {
                    if (step == "QUIT")
                    {
                        // (FM4's benchmark report needs its vendored ReGPU's Benchmark* API; upstream has none.)
                        regpu::SaveCaches();
                        Log("tour: finished, caches saved");
                        fflush(nullptr);
                        ExitProcess(0);
                    }
                }
                else if (step.rfind("WAIT:", 0) == 0)
                    advance = elapsed >= atof(step.c_str() + 5);
                else if (step == "IDLE")
                {
                    advance = elapsed >= 2.0; // (FM4: && regpu::CompileIdle(), not in upstream ReGPU)
                }
                else if (step.rfind("RT:", 0) == 0)
                {
                    s.rightTrigger = 255;
                    advance = elapsed >= atof(step.c_str() + 3);
                }
                else if (step.rfind("LS:", 0) == 0 || step.rfind("RS:", 0) == 0)
                {
                    // "LS:2" / "RS:2": left stick up / right stick right, held that long (moves Photo Mode's camera)
                    (step[0] == 'L' ? s.ly : s.rx) = 24000;
                    advance = elapsed >= atof(step.c_str() + 3);
                }
                else
                {
                    for (auto& [n, b] : names)
                        if (step == n && elapsed < 0.15)
                            s.buttons |= b;
                    advance = elapsed >= 0.75;
                }
                if (advance)
                {
                    tour.index++;
                    tour.stepStart = now;
                    Log("tour: step %zu/%zu %s", tour.index, tour.steps.size(), tour.Step().c_str());
                }
            }
        }
        if (!script.empty())
        {
            const double now = std::chrono::duration<double>(Clock::now() - start).count();
            for (auto& [t, b] : script)
                if (b == 0xFFFF)
                {
                    if (now >= t)
                        s.rightTrigger = 255;
                }
                else if (now >= t && now < t + 0.15)
                    s.buttons |= b;
        }
        if (autoStart)
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
            if (ms % 3000 > 2800)
                s.buttons |= XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_A;
        }
        // FM3_RECORD_INPUT=<file>: write player 1's input (pad and keyboard) as it changes, with
        // the time since boot. FM3_REPLAY_INPUT=<file> plays such a recording back instead of the
        // live input (then holds its last state; FM3_REPLAY_EXIT=<seconds> quits that long after
        // its end), so a route to a rendering bug can be repeated without a person.
        {
            const double now = std::chrono::duration<double>(Clock::now() - start).count();
            static FILE* record = getenv("FM3_RECORD_INPUT") ? fopen(getenv("FM3_RECORD_INPUT"), "w") : nullptr;
            struct Sample
            {
                double t;
                PadState p;
            };
            static const std::vector<Sample> replay = [] {
                std::vector<Sample> v;
                if (FILE* f = getenv("FM3_REPLAY_INPUT") ? fopen(getenv("FM3_REPLAY_INPUT"), "r") : nullptr)
                {
                    Sample x;
                    int b, lt, rt, lx, ly, rx, ry;
                    while (fscanf(f, "%lf %x %d %d %d %d %d %d", &x.t, &b, &lt, &rt, &lx, &ly, &rx, &ry) == 8)
                    {
                        x.p.buttons = uint16_t(b);
                        x.p.leftTrigger = uint8_t(lt);
                        x.p.rightTrigger = uint8_t(rt);
                        x.p.lx = int16_t(lx), x.p.ly = int16_t(ly), x.p.rx = int16_t(rx), x.p.ry = int16_t(ry);
                        v.push_back(x);
                    }
                    fclose(f);
                    Log("input: replaying %zu changes over %.1f s", v.size(), v.empty() ? 0.0 : v.back().t);
                }
                return v;
            }();
            if (!replay.empty())
            {
                size_t i = 0;
                while (i + 1 < replay.size() && replay[i + 1].t <= now)
                    i++;
                s = now >= replay[0].t ? replay[i].p : PadState{};
                static const double exitAfter = getenv("FM3_REPLAY_EXIT") ? atof(getenv("FM3_REPLAY_EXIT")) : -1;
                if (exitAfter >= 0 && now > replay.back().t + exitAfter)
                {
                    Log("input: replay finished");
                    regpu::SaveCaches();
                    fflush(nullptr);
                    ExitProcess(0);
                }
            }
            else if (record)
            {
                static PadState last{};
                static bool first = true;
                if (first || memcmp(&last, &s, sizeof(s)) != 0)
                {
                    fprintf(record, "%.3f %04X %u %u %d %d %d %d\n", now, s.buttons, s.leftTrigger, s.rightTrigger, s.lx, s.ly, s.rx, s.ry);
                    fflush(record);
                    last = s;
                    first = false;
                }
            }
        }
    }
    // The debug server's input (ReGPU, REGPU_DEBUG=1) on top of everything else.
    if (regpu::DebugPad d; user == 0 && regpu::DebugPadState(d))
    {
        connected = true;
        s.buttons |= d.buttons;
        if (d.triggers)
            s.leftTrigger = d.leftTrigger, s.rightTrigger = d.rightTrigger;
        if (d.sticks)
            s.lx = d.lx, s.ly = d.ly, s.rx = d.rx, s.ry = d.ry;
    }
    if (connected && (s.buttons & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_A)))
        g_lastActiveUser = user;
    // VR (session 38): both stick clicks held for a second recentre the headset (regpu::vr::Recentre; F8 does it too).
    if (connected && gameRead && user < 4 && getenv("REGPU_VR"))
    {
        static Clock::time_point heldSince[4]{};
        static bool done[4] = {};
        constexpr uint16_t both = XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;
        if ((s.buttons & both) == both)
        {
            if (heldSince[user] == Clock::time_point{})
                heldSince[user] = Clock::now();
            else if (!done[user] && Clock::now() - heldSince[user] > std::chrono::seconds(1))
            {
                done[user] = true;
                regpu::vr::Recentre();
                Log("vr: recentre (both stick clicks held)");
            }
        }
        else
            heldSince[user] = {}, done[user] = false;
    }
    // (FM3_LIVE: player 1's steering for the Godot viewer's cockpit wheel, src/hooks/live_camera.cpp)
    if (user == 0 && gameRead)
        DataOutSteerInput(float(s.lx) / 32767.0f);
    if (user == 0 && gameRead)
        LiveSteerInput(float(s.lx) / 32767.0f, isWheel ? uint32_t(WheelInput().GetConfig().lock) : 0, float(s.leftTrigger) / 255.0f);
    return connected;
}
}

// The racing wheels for the force feedback calls (src/kernel/imports_ff.cpp).
wheel::System& GameWheels() { return WheelInput(); }
bool VirtualPadOnlyInput() { return VirtualPadOnly(); } // (src/input/mouse.cpp)

// XINPUT_CAPABILITIES for a user: type, subtype, flags (BE16), the gamepad's ranges (XINPUT_GAMEPAD at
// +4), the motors (+16). XamInputGetCapabilities and XamInputGetCapabilitiesEx.
static uint32_t InputCapabilities(uint32_t user, uint32_t caps)
{
    // A racing wheel answers as the Xbox 360 Wireless Racing Wheel (src/input/wheel/wheel_logic.h):
    // SubType 2; force feedback when the wheel has it, so the game drives it through the XInputdFF
    // calls (imports_ff.cpp); thumb_lx 900 for the game's full-range steering (else the 270 degree
    // mode); thumb_rx the H-pattern shifter's forward gears in its high byte. wheel_report_ffb=0 hides
    // the force feedback.
    if (int topGear = 0; user < XUSER_MAX_COUNT && int(user) < WheelInput().Wheels() && WheelInput().Caps(int(user), topGear))
    {
        const bool ffb = WheelInput().HasForceFeedback(int(user)) && GetSettings().Extra("wheel_report_ffb") != "0";
        memset(GuestPtr(caps), 0, 0x14);
        *GuestPtr<uint8_t>(caps + 0) = 1; // XINPUT_DEVTYPE_GAMEPAD
        *GuestPtr<uint8_t>(caps + 1) = 2; // XINPUT_DEVSUBTYPE_WHEEL
        *GuestPtr<uint16_t>(caps + 2) = __builtin_bswap16(uint16_t(0x0002 | (ffb ? 0x0001 : 0))); // wireless (| FFB)
        *GuestPtr<uint16_t>(caps + 4) = __builtin_bswap16(0xF3FF);
        *GuestPtr<uint8_t>(caps + 6) = 0xFF;
        *GuestPtr<uint8_t>(caps + 7) = 0xFF;
        *GuestPtr<uint16_t>(caps + 8) = __builtin_bswap16(uint16_t(WheelInput().GetConfig().steering900 ? 900 : 0x7FFF));
        *GuestPtr<uint16_t>(caps + 12) = __builtin_bswap16(uint16_t(topGear << 8));
        *GuestPtr<uint16_t>(caps + 16) = 0xFFFF;
        *GuestPtr<uint16_t>(caps + 18) = 0xFFFF;
        return X_ERROR_SUCCESS;
    }
    PadState s;
    if (!ReadPad(user, s, false))
        return X_ERROR_DEVICE_NOT_CONNECTED;
    memset(GuestPtr(caps), 0, 0x14);
    *GuestPtr<uint8_t>(caps + 0) = 1; // XINPUT_DEVTYPE_GAMEPAD
    *GuestPtr<uint8_t>(caps + 1) = 1; // XINPUT_DEVSUBTYPE_GAMEPAD
    return X_ERROR_SUCCESS;
}

GUEST_EXPORT(XamInputGetCapabilities)
{
    // (user, flags, XINPUT_CAPABILITIES*)
    Return(ctx, InputCapabilities(ctx.r3.u32, ctx.r5.u32));
}

GUEST_EXPORT(XamInputGetCapabilitiesEx)
{
    // (version, user, flags, XINPUT_CAPABILITIES*): as XamInputGetCapabilities.
    Return(ctx, InputCapabilities(ctx.r4.u32, ctx.r6.u32));
}

GUEST_EXPORT(XamUserGetDeviceContext)
{
    // (user, unknown, context*): the handle the game passes to the XInputdFF calls (imports_ff.cpp),
    // which play on every wheel whatever it is. Zero, and success for user 0 (and 0xFF), as Xenia
    // answers and FH1 played its force feedback with.
    StoreIfNonNull(ctx.r5.u32, 0);
    const uint32_t user = ctx.r3.u32;
    Return(ctx, !user || (user & 0xFF) == 0xFF ? X_ERROR_SUCCESS : X_ERROR_DEVICE_NOT_CONNECTED);
}

GUEST_EXPORT(XamInputGetState)
{
    // (user, flags, XINPUT_STATE*): packet, buttons, triggers, sticks (big-endian).
    PadState s;
    if (!ReadPad(ctx.r3.u32, s))
    {
        Return(ctx, X_ERROR_DEVICE_NOT_CONNECTED);
        return;
    }
    if (ctx.r3.u32 == 0)
        mouse::Jump(ctx); // (keeps r3-r5: it saves and restores them)
    // FM3_LOOK_BACK_AT=<seconds>: from then on the right stick is held down (the chase camera
    // looks back at the car's front), over a replay too: for captures of the bonnet.
    if (static const double lookBack = getenv("FM3_LOOK_BACK_AT") ? atof(getenv("FM3_LOOK_BACK_AT")) : 0; lookBack > 0)
    {
        static const auto start = std::chrono::steady_clock::now();
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= lookBack)
            s.ry = -32767;
    }
    // FM3_LOOK_STICK=<rx>,<ry> (2026-12-04, -32767..32767; read every time, so the debug server's `env` can move it
    // while the game runs): the right stick held there (the chase camera looks any way around the car: frames that face
    // the sun). Empty or unset: off.
    if (const char* v = getenv("FM3_LOOK_STICK"); v && *v)
    {
        int x = 0, y = 0;
        if (sscanf(v, "%d,%d", &x, &y) == 2)
        {
            s.rx = int16_t(std::clamp(x, -32767, 32767));
            s.ry = int16_t(std::clamp(y, -32767, 32767));
        }
    }
    static std::atomic<uint32_t> packet{ 0 };
    const uint32_t state = ctx.r5.u32;
    StoreBE32(state, ++packet);
    *GuestPtr<uint16_t>(state + 4) = __builtin_bswap16(s.buttons);
    *GuestPtr<uint8_t>(state + 6) = s.leftTrigger;
    *GuestPtr<uint8_t>(state + 7) = s.rightTrigger;
    *GuestPtr<uint16_t>(state + 8) = __builtin_bswap16(uint16_t(s.lx));
    *GuestPtr<uint16_t>(state + 10) = __builtin_bswap16(uint16_t(s.ly));
    *GuestPtr<uint16_t>(state + 12) = __builtin_bswap16(uint16_t(s.rx));
    *GuestPtr<uint16_t>(state + 14) = __builtin_bswap16(uint16_t(s.ry));
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamInputSetState)
{
    // (user, flags, XINPUT_VIBRATION*): left and right motor speeds, big-endian.
    const uint32_t user = ctx.r3.u32;
    PadState s;
    if (!ReadPad(user, s, false))
    {
        Return(ctx, X_ERROR_DEVICE_NOT_CONNECTED);
        return;
    }
    // A racing wheel's rumble isn't played (no force feedback yet); a pad's goes to its XInput pad, or to the native
    // pad that is this player when there is none (src/input/pads).
    if (const int pad = XInputIndex(user); ctx.r5.u32 && pad >= 0 && int(user) >= WheelInput().Wheels() && !VirtualPadOnly())
    {
        XINPUT_VIBRATION v{};
        v.wLeftMotorSpeed = __builtin_bswap16(*GuestPtr<uint16_t>(ctx.r5.u32));
        v.wRightMotorSpeed = __builtin_bswap16(*GuestPtr<uint16_t>(ctx.r5.u32 + 2));
        if (XInputConnected(pad))
            XInputSetState(DWORD(pad), &v);
        else
            pads::Rumble(NativeSlot(pad), v.wLeftMotorSpeed, v.wRightMotorSpeed);
    }
    Return(ctx, X_ERROR_SUCCESS);
}

// Content packages (saves) --------------------------------------------------------------

// XCONTENT_DATA's fileName (at +264, 42 bytes), cut at the first unprintable byte too (FM3-QUIRKS Q14: a name may be
// followed by garbage).
static std::string ContentFileName(uint32_t data)
{
    std::string name(GuestPtr<char>(data + 8 + 256), strnlen(GuestPtr<char>(data + 8 + 256), 42));
    for (size_t i = 0; i < name.size(); i++)
        if (name[i] < 0x20 || name[i] > 0x7E)
        {
            name.resize(i);
            break;
        }
    return name;
}

GUEST_EXPORT(XamContentCreateEx)
{
    // (user, rootName, XCONTENT_DATA*, flags, disposition*, license*, cacheSize, contentSize (u64), overlapped)
    const std::string root = GuestString(ctx.r4.u32);
    const uint32_t data = ctx.r5.u32;
    // XCONTENT_DATA: deviceId, contentType, displayName[128] (wide), fileName[42].
    const std::string fileName = ContentFileName(data);
    const uint32_t contentType = LoadBE32(data + 4);
    std::filesystem::path dir = ContentTypeDir(contentType) / fileName;
    std::error_code ec;
    // A downloadable package installed in the shared folder: mounted read-only from there.
    const bool shared = contentType == 2 && std::filesystem::is_directory(DlcDir() / fileName, ec);
    if (shared)
        dir = DlcDir() / fileName;
    const bool existed = shared || std::filesystem::exists(dir, ec);
    const uint32_t flags = ctx.r6.u32;
    const uint32_t mode = flags & 0xF; // 1 create new, 2 create always, 3 open, 4 open always
    if (!existed && mode == 3)
    {
        FinishUi(ctx, StackArg(ctx, 8), X_ERROR_FILE_NOT_FOUND);
        return;
    }
    if (!shared)
        std::filesystem::create_directories(dir, ec);
    if (!existed)
    {
        std::u16string title;
        for (uint32_t i = 0; i < 128; i++)
        {
            const uint16_t c = __builtin_bswap16(*GuestPtr<uint16_t>(data + 8 + i * 2));
            if (!c)
                break;
            title += char16_t(c);
        }
        std::ofstream(TitlePath(contentType, fileName), std::ios::binary).write(reinterpret_cast<const char*>(title.data()), title.size() * 2);
    }
    const std::string device = shared ? "\\Device\\Dlc\\" + fileName
                                      : "\\Device\\Content\\" + dir.parent_path().filename().string() + "\\" + fileName;
    VfsAddLink(root + ":", device);
    Log("content: %s: -> %s", root.c_str(), dir.string().c_str());
    StoreIfNonNull(ctx.r7.u32, existed ? 2 : 1); // XCONTENT_OPENED_EXISTING : XCONTENT_CREATED_NEW
    // The license mask of a downloadable package (<package>.license, from its header; see
    // tools/stfs.py install): titles skip content that is not licensed.
    uint32_t licenseMask = 0;
    if (shared)
        if (std::ifstream in(DlcDir() / (fileName + ".license")); in)
            in >> std::hex >> licenseMask;
    // Every licence bit by default (2026-12-03, user's decision; hl360 and the FM2 port grant all bits too): a
    // downloaded pack's own mask is the offer it was bought with, and the game runs Media\LicenseMasks\<bit>.sql per
    // bit to unlock that bit's cars (the Pre-Order Car Pack's 0x20 = one retailer's car of six). Disc 2's packs have no
    // such scripts (their mask is 0). FM3_DLC_OWN_LICENSE=1 = the packages' own masks; FM3_DLC_LICENSE_MASK=<hex> = that.
    if (shared)
    {
        const char* own = getenv("FM3_DLC_OWN_LICENSE");
        if (!own || !*own || !strcmp(own, "0"))
            licenseMask = 0xFFFFFFFFu;
    }
    if (const char* v = getenv("FM3_DLC_LICENSE_MASK"); shared && v)
        licenseMask = uint32_t(strtoul(v, nullptr, 16));
    StoreIfNonNull(ctx.r8.u32, licenseMask);
    FinishUi(ctx, StackArg(ctx, 8));
}

GUEST_EXPORT(XamContentClose)
{
    VfsRemoveLink(GuestString(ctx.r3.u32) + ":");
    FinishUi(ctx, ctx.r4.u32);
}

GUEST_EXPORT(XamContentOpenFile)
{
    // (user, rootName, packagePath, flags, disposition*, license*, overlapped): mounts a content package
    // file (STFS) as a root. FM4 mounts its Kinect data this way (Database.xmplr as "stexemplar",
    // NuiIdentity.bin.be as "nuiidentity", HeadPosition.xmplr as "headposition"). Mounting STFS packages
    // isn't supported yet, so the call fails and FM4 turns Kinect identity off, as it does on a
    // console whose Kinect content is missing.
    LOG_ONCE("XamContentOpenFile: STFS package mounts aren't supported (%s as %s)", GuestString(ctx.r5.u32).c_str(),
        GuestString(ctx.r4.u32).c_str());
    FinishUi(ctx, ctx.r9.u32, X_ERROR_FILE_NOT_FOUND);
}

GUEST_EXPORT(XamContentFlush) { FinishUi(ctx, ctx.r4.u32); }
GUEST_EXPORT(XamContentDelete)
{
    // (user, XCONTENT_DATA*, overlapped)
    const uint32_t data = ctx.r4.u32;
    const std::string fileName = ContentFileName(data);
    std::error_code ec;
    if (!fileName.empty())
    {
        const uint32_t type = LoadBE32(data + 4);
        std::filesystem::remove_all(ContentTypeDir(type) / fileName, ec);
        std::filesystem::remove(TitlePath(type, fileName), ec);
        Log("content: deleted %08X/%s", type, fileName.c_str());
    }
    FinishUi(ctx, ctx.r5.u32);
}

GUEST_EXPORT(XamContentGetCreator)
{
    // (user, data*, isCreator*, xuid*, overlapped)
    StoreIfNonNull(ctx.r5.u32, 1);
    if (ctx.r6.u32)
        StoreBE64(ctx.r6.u32, Xuid());
    FinishUi(ctx, ctx.r7.u32);
}

GUEST_EXPORT(XamContentGetDeviceState)
{
    FinishUi(ctx, ctx.r4.u32);
}

GUEST_EXPORT(XamContentGetDeviceData)
{
    // (deviceId, XDEVICE_DATA*)
    const uint32_t data = ctx.r4.u32;
    memset(GuestPtr(data), 0, 0x50);
    StoreBE32(data + 0, ctx.r3.u32);
    StoreBE32(data + 4, 1);                 // device type: HDD
    StoreBE64(data + 8, 20ull << 30);        // total bytes
    StoreBE64(data + 16, 16ull << 30);       // free bytes
    Return(ctx, X_ERROR_SUCCESS);
}

namespace
{
// DLC database patches (session 18; OPEN-ISSUES C1). Each car pack's zip (Media\DLCZips\<name>.zip) holds
// media/db/patch/*.sql / *_merge.slt, the rows its cars need in the game database. The game looks for them as
// loose files in a folder named after the zip (DLCRoot<n>:\media\dlczips\<name>\media\db\patch\<file>, checked
// with FM3_TRACE_FILES: "attributes not found" for every one), which the packages don't have, so no DLC patch
// ever ran. The FM2 port found the same (its eda8833) and unpacks them; so do we, once per zip (a stamp file
// with the zip's size and time). FM3_NO_DLC_PATCHES=1 removes what we unpacked again (A/B for crash C1).
void UnpackDlcPatches(const std::filesystem::path& package)
{
    static const bool off = getenv("FM3_NO_DLC_PATCHES") != nullptr;
    std::error_code ec;
    for (const auto& z : std::filesystem::directory_iterator(package / "Media" / "DLCZips", ec))
    {
        if (!z.is_regular_file(ec) || _stricmp(z.path().extension().string().c_str(), ".zip") != 0)
            continue;
        const std::filesystem::path folder = z.path().parent_path() / z.path().stem();
        const std::filesystem::path stamp = folder / ".fm3-db-patches";
        if (off)
        {
            std::ifstream in(stamp);
            std::string line;
            std::getline(in, line); // (the zip's size and time)
            int removed = 0;
            while (std::getline(in, line))
                removed += std::filesystem::remove(folder / std::filesystem::path(line).make_preferred(), ec) ? 1 : 0;
            in.close();
            if (std::filesystem::remove(stamp, ec))
                Log("content: %s: %d database patch file(s) removed (FM3_NO_DLC_PATCHES)", z.path().filename().string().c_str(), removed);
            continue;
        }
        const std::string want =
            std::to_string(z.file_size(ec)) + " " + std::to_string(z.last_write_time(ec).time_since_epoch().count());
        {
            std::ifstream in(stamp);
            std::string have;
            std::getline(in, have);
            if (have == want)
                continue;
        }
        std::vector<std::string> written;
        ForEachZipMemberInFile(z.path(), "media/db/patch/", [&](const std::string& name, const std::vector<uint8_t>& data) {
            std::string lower = name;
            for (char& c : lower)
                c = char(tolower(uint8_t(c)));
            if (lower.rfind("media/db/patch/", 0) != 0 || lower.back() == '/' || lower.find("..") != std::string::npos)
                return;
            const std::filesystem::path out = folder / std::filesystem::path(name).make_preferred();
            std::filesystem::create_directories(out.parent_path(), ec);
            std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
            written.push_back(name);
            Log("content: %s: database patch %s (%zu bytes) unpacked", z.path().filename().string().c_str(), name.c_str(), data.size());
        });
        if (written.empty())
            continue;
        std::ofstream s(stamp);
        s << want << "\n";
        for (const std::string& name : written)
            s << name << "\n";
    }
}
}

GUEST_EXPORT(XamContentCreateEnumerator)
{
    // (user, deviceId, contentType, flags, itemCount, bufferSize*, handle*): lists the
    // profile's packages of that type (all types for 0).
    auto e = std::make_shared<EnumeratorObject>();
    const uint32_t wanted = ctx.r5.u32;
    std::error_code ec;
    for (const auto& typeDir : std::filesystem::directory_iterator(ContentDir(), ec))
    {
        uint32_t type = 0;
        if (!typeDir.is_directory() || sscanf(typeDir.path().filename().string().c_str(), "%x", &type) != 1 || (wanted && type != wanted))
            continue;
        for (const auto& package : std::filesystem::directory_iterator(typeDir.path(), ec))
        {
            const std::string fileName = package.path().filename().string();
            if (!package.is_directory() || fileName.size() > 42)
                continue;
            ContentItem item{ type, {}, fileName };
            std::ifstream in(TitlePath(type, fileName), std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(in)), {});
            item.displayName.assign(reinterpret_cast<const char16_t*>(bytes.data()), bytes.size() / 2);
            if (item.displayName.empty())
                item.displayName.assign(fileName.begin(), fileName.end());
            e->items.push_back(std::move(item));
        }
    }
    // Downloadable content is shared by all profiles: <user dir>\dlc\<package>.
    if (!wanted || wanted == 2)
        for (const auto& package : std::filesystem::directory_iterator(DlcDir(), ec))
        {
            const std::string fileName = package.path().filename().string();
            // Only finished installs: the installer (launcher Disc2.cs/Stfs.cs) writes <package>.license last.
            if (!package.is_directory() || fileName.size() > 42 || !std::filesystem::exists(DlcDir() / (fileName + ".license"), ec))
                continue;
            UnpackDlcPatches(package.path());
            ContentItem item{ 2, {}, fileName };
            std::ifstream in(DlcDir() / (fileName + ".title"), std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(in)), {});
            item.displayName.assign(reinterpret_cast<const char16_t*>(bytes.data()), bytes.size() / 2);
            if (item.displayName.empty())
                item.displayName.assign(fileName.begin(), fileName.end());
            e->items.push_back(std::move(item));
        }
    Log("content: enumerating %zu packages of type %08X", e->items.size(), wanted);
    StoreIfNonNull(ctx.r8.u32, std::max(ctx.r7.u32, 1u) * kContentDataSize);
    StoreIfNonNull(ctx.r9.u32, CreateHandle(e));
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamCreateEnumeratorHandle)
{
    StoreIfNonNull(StackArg(ctx, 8), CreateHandle(std::make_shared<EnumeratorObject>()));
    Return(ctx, X_ERROR_SUCCESS);
}

GUEST_EXPORT(XamEnumerate)
{
    // (handle, flags, buffer, size, itemsReturned*, overlapped)
    auto e = std::dynamic_pointer_cast<EnumeratorObject>(GetHandle(ctx.r3.u32));
    uint32_t count = 0;
    if (e)
    {
        const uint32_t buffer = ctx.r5.u32, capacity = ctx.r6.u32 / kContentDataSize;
        for (; count < capacity && e->next < e->items.size(); count++, e->next++)
        {
            const ContentItem& item = e->items[e->next];
            const uint32_t d = buffer + count * kContentDataSize;
            memset(GuestPtr(d), 0, kContentDataSize);
            StoreBE32(d + 0, 1); // the hard drive
            StoreBE32(d + 4, item.type);
            for (size_t i = 0; i < item.displayName.size() && i < 127; i++)
                *GuestPtr<uint16_t>(d + 8 + uint32_t(i) * 2) = __builtin_bswap16(uint16_t(item.displayName[i]));
            memcpy(GuestPtr(d + 8 + 256), item.fileName.data(), item.fileName.size());
        }
    }
    StoreIfNonNull(ctx.r7.u32, count);
    FinishUi(ctx, ctx.r8.u32, count ? X_ERROR_SUCCESS : X_ERROR_NO_MORE_FILES);
}

// Tasks ----------------------------------------------------------------------------

GUEST_EXPORT(XamTaskSchedule)
{
    // (callback, message, unknown, handle*)
    auto t = CreateGuestThread(ctx.r3.u32, ctx.r4.u32, 0, 0x10000, false, "xam task");
    StoreIfNonNull(ctx.r6.u32, t->handle);
    Return(ctx, X_STATUS_SUCCESS);
}

GUEST_EXPORT(XamTaskShouldExit) { Return(ctx, 0); }
GUEST_EXPORT(XamTaskCloseHandle) { CloseHandle(ctx.r3.u32); Return(ctx, X_STATUS_SUCCESS); }

// Live, sessions, voice: offline ------------------------------------------------------

// XMsg to system apps. 0xFA is XMP, the music player: report it idle
// (no custom soundtrack) at full volume. Arguments arrive as a struct of
// big-endian dwords at r5.
GUEST_EXPORT(XMsgInProcessCall)
{
    const uint32_t app = ctx.r3.u32, message = ctx.r4.u32, args = ctx.r5.u32;
    if (app == 0xFC)
    {
        // XLiveBase: the title's profile manager starts with a request here (00058004) and
        // gives up if it fails: no sign-in tracking, so "No Gamer Profiles" and no saves.
        LOG_ONCE("XLiveBase message %08X answered with success", message);
        Return(ctx, 0);
        return;
    }
    if (app != 0xFA)
    {
        LOG_ONCE("XMsgInProcessCall to app %X (message %08X) not supported", app, message);
        Return(ctx, 0x80004005); // E_FAIL
        return;
    }
    switch (message)
    {
    case 0x00070009: // get status (client, status*)
        StoreIfNonNull(LoadBE32(args + 4), 0);
        break;
    case 0x0007000B: // get volume (client, float*)
    {
        const float one = 1.0f;
        uint32_t bits;
        memcpy(&bits, &one, 4);
        StoreIfNonNull(LoadBE32(args + 4), bits);
        break;
    }
    case 0x0007001B: // XMPGetPlaybackController (client, controller*, locked*)
        // The title controls playback and the user hasn't taken it over. Leaving `locked` unwritten
        // handed the title stack garbage: read as the user's own soundtrack playing, the title faded
        // its music out (Top Spin 4's port found it; FM4's menu music cut in and out).
        StoreIfNonNull(LoadBE32(args + 4), 0);
        StoreIfNonNull(LoadBE32(args + 8), 0);
        break;
    default:
        LOG_ONCE("XMP message %08X answered with success", message);
        break;
    }
    Return(ctx, 0);
}
GUEST_EXPORT(XMsgStartIORequest) { FinishUi(ctx, ctx.r5.u32, X_ERROR_FUNCTION_FAILED); }
GUEST_EXPORT(XMsgStartIORequestEx) { FinishUi(ctx, ctx.r5.u32, X_ERROR_FUNCTION_FAILED); }
GUEST_EXPORT(XMsgCancelIORequest) { Return(ctx, X_ERROR_SUCCESS); }
GUEST_EXPORT(XamSessionCreateHandle) { StoreIfNonNull(ctx.r3.u32, CreateHandle(std::make_shared<EnumeratorObject>())); Return(ctx, X_ERROR_SUCCESS); }
GUEST_EXPORT(XamSessionRefObjByHandle) { StoreIfNonNull(ctx.r4.u32, 0); Return(ctx, X_ERROR_FUNCTION_FAILED); }
GUEST_EXPORT(XamVoiceCreate) { Return(ctx, X_ERROR_DEVICE_NOT_CONNECTED); }
GUEST_EXPORT(XamVoiceClose) { Return(ctx, 0); }
GUEST_EXPORT(XamVoiceHeadsetPresent) { Return(ctx, 0); }
GUEST_EXPORT(XamVoiceSubmitPacket) { Return(ctx, X_ERROR_DEVICE_NOT_CONNECTED); }

// Keys and signing: report every signature as valid ---------------------------------------

GUEST_EXPORT(XeKeysConsolePrivateKeySign)
{
    memset(GuestPtr(ctx.r4.u32), 0, 0x228);
    Return(ctx, 1);
}

GUEST_EXPORT(XeKeysConsoleSignatureVerification)
{
    StoreIfNonNull(ctx.r5.u32, 0);
    Return(ctx, 1);
}

// Network: no link. Every call fails cleanly ------------------------------------------

GUEST_EXPORT(NetDll_XNetStartup) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_XNetCleanup) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_WSAStartup) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_WSACleanup) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_WSAGetLastError) { Return(ctx, 10050); } // WSAENETDOWN
GUEST_EXPORT(NetDll_XNetGetEthernetLinkStatus) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_XNetGetTitleXnAddr) { Return(ctx, 1); } // XNET_GET_XNADDR_NONE
GUEST_EXPORT(NetDll_XNetGetConnectStatus) { Return(ctx, 3); } // lost
GUEST_EXPORT(NetDll_socket) { Return(ctx, 0xFFFFFFFF); }
GUEST_EXPORT(NetDll_closesocket) { Return(ctx, 0); }
GUEST_EXPORT(NetDll_XNetRandom)
{
    // (caller, buffer, length)
    for (uint32_t i = 0; i < ctx.r5.u32; i++)
        GuestPtr<uint8_t>(ctx.r4.u32)[i] = uint8_t(rand());
    Return(ctx, 0);
}
