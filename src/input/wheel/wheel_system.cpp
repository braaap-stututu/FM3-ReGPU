// Racing wheels through DirectInput (see wheel_system.h). The device and control logic is FH1's
// wheel driver (wheel_logic.h); this file is its DirectInput side and its state computation, ported
// from FH1's wheel_input_driver.cpp (ComputeStateLocked, RescanLocked).
//
// Axes are numbered in HID usage order among those the device has: X, Y, Z, Rx, Ry, Rz, slider 1,
// slider 2 (as SDL numbers them, so FH1's device tables apply), each read as -32768..32767; buttons
// from 0; up to four hats. Devices are opened background and non-exclusive: the wheel's own driver
// keeps its settings (rotation, autocentre), and no force feedback is played.
#include "input/wheel/wheel_system.h"
#include "input/wheel/wheel_ff.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "user32.lib")

namespace wheel
{

namespace
{
LogFn g_log = nullptr;

void Log(const char* fmt, ...)
{
    if (!g_log)
        return;
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    g_log(line);
}

double NowMs()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string Utf8(const wchar_t* w)
{
    char buf[512];
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, sizeof(buf), nullptr, nullptr);
    return n > 0 ? std::string(buf, size_t(n - 1)) : std::string();
}

std::string GuidString(const GUID& g)
{
    char b[40];
    snprintf(b, sizeof(b), "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0],
             g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return b;
}

const DWORD kAxisOffsets[8] = { DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY, DIJOFS_RZ, DIJOFS_SLIDER(0), DIJOFS_SLIDER(1) };
constexpr const char* kAxisNames[8] = { "X", "Y", "Z", "Rx", "Ry", "Rz", "Slider 1", "Slider 2" };

uint8_t PovBits(DWORD pov)
{
    if (LOWORD(pov) == 0xFFFF)
        return 0;
    const DWORD a = pov % 36000;
    uint8_t b = 0;
    if (a > 27000 || a < 9000) b |= kHatUp;
    if (a > 0 && a < 18000) b |= kHatRight;
    if (a > 9000 && a < 27000) b |= kHatDown;
    if (a > 18000) b |= kHatLeft;
    return b;
}

const char* RoleName(AuxRole r)
{
    return r == AuxRole::Pedals ? "pedals" : r == AuxRole::Shifter ? "shifter" : r == AuxRole::Handbrake ? "handbrake" : "";
}
} // namespace

void SetLog(LogFn fn) { g_log = fn; }

// A wheel's force feedback: a second DirectInput device on it, exclusive (DirectInput plays effects
// only for an exclusive owner; the input stays on the non-exclusive one), and the game's effect blocks
// on it. Opened when the game first sends force feedback, so the wheel keeps its own autocentre until
// then. Effects use one axis with a cartesian direction of 0, as SDL's DirectInput backend does, which
// FH1's sign was tested with: the steering axis if the device lists it as a force feedback actuator,
// else X, else its first actuator. A Logitech G29 under G HUB lists Y before X as an actuator and
// rejects every effect on Y with E_INVALIDARG (2026-12-05 player log: no force feedback at all), so an
// effect the device calls invalid moves every effect to the next actuator (`axes`).
struct Haptic
{
    IDirectInputDevice8W* dev = nullptr;
    DWORD axis = DIJOFS_X;
    std::vector<DWORD> axes; // the axes to try, in order (axes[axisPick] = axis)
    size_t axisPick = 0;
    bool axisWorks = false; // an effect was created on `axis`: a later rejection is that effect's, not the axis's
    bool rejectLogged[kFfMaxBlocks] = {}; // a rejected block is logged once, not every frame
    // For the force feedback trace (wheel_ffb_trace): each block's last value sent (constant: the magnitude;
    // conditions: the positive coefficient; -10000..10000, 0 while it doesn't play) and the last result.
    LONG traceSent[kFfMaxBlocks] = {};
    HRESULT traceHr[kFfMaxBlocks] = {};
    IDirectInputEffect* fx[kFfMaxBlocks] = {};
    GUID fxGuid[kFfMaxBlocks] = {};
    bool running[kFfMaxBlocks] = {};
    std::string sent[kFfMaxBlocks]; // the parameters last sent, to skip repeats (the game updates every frame)
    LONG sentMagnitude[kFfMaxBlocks] = {}; // a constant force's last magnitude (the FM2 playback)
    // The rumble: fine (road, engine) or classic (one sine).
    IDirectInputEffect* sine[3] = {};
    DWORD sineMagnitude[3] = { DWORD(-1), DWORD(-1), DWORD(-1) };
    bool sineRunning[3] = {};
    bool sineFailed = false;
    bool failed = false; // could not be opened: don't try every frame

    ~Haptic()
    {
        for (auto*& f : fx)
            if (f) { f->Stop(); f->Unload(); f->Release(); f = nullptr; }
        for (auto*& f : sine)
            if (f) { f->Stop(); f->Unload(); f->Release(); f = nullptr; }
        if (dev)
        {
            // OpenHaptic turned the driver's centring spring off; give it back (G HUB's and other drivers'
            // spring stayed off after the launcher's wheel view had held the wheel, 0.46.4).
            DIPROPDWORD ac{};
            ac.diph.dwSize = sizeof(ac);
            ac.diph.dwHeaderSize = sizeof(DIPROPHEADER);
            ac.diph.dwHow = DIPH_DEVICE;
            ac.dwData = DIPROPAUTOCENTER_ON;
            dev->SendForceFeedbackCommand(DISFFC_STOPALL);
            dev->SendForceFeedbackCommand(DISFFC_RESET);
            dev->SetProperty(DIPROP_AUTOCENTER, &ac.diph);
            dev->Unacquire();
            dev->SetProperty(DIPROP_AUTOCENTER, &ac.diph);
            dev->Release();
        }
    }
};

struct Dev
{
    GUID instance{};
    IDirectInputDevice8W* di = nullptr;
    JoyInfo info;
    bool gamepadType = false;
    bool ffb = false;
    int field[8] = {};    // DIJOYSTATE2 axis (0..7) of each of the device's axes
    int numAxes = 0, numButtons = 0, numHats = 0;
    std::vector<std::string> axisNames;
    std::vector<int16_t> rest;   // where each axis sat when the device was opened
    std::vector<uint8_t> armed;  // pedal axes seen at rest since then
    bool restPending = false;    // every axis read 0 when opened: rest taken from the first report
    RawView raw;
    bool lost = false;
    uint64_t serial = 0;
    std::unique_ptr<Haptic> haptic; // force feedback, once the game drives it
};

struct WheelState
{
    int gear = kGearNeutral;
    GearRequest request;
    bool titleCaps = false;
};

struct System::Impl
{
    std::mutex mutex;
    Config cfg;
    std::vector<std::unique_ptr<Dev>> devs;
    std::vector<int> order; // the wheels, by index into devs
    AuxPick pick;
    std::unordered_map<uint64_t, WheelState> states;
    uint64_t nextSerial = 1;
    std::atomic<uint32_t> listSerial{ 1 };
    double lastPump = 0;
    IDirectInput8W* di = nullptr;
    HWND hwnd = nullptr;
    bool started = false;
    std::mutex startMutex;
    std::condition_variable startCv;
    bool firstScan = false;
    std::string loggedPrimary, loggedMissing[4];

    // ---- devices (the scan thread)

    struct Found
    {
        GUID instance, product;
        DWORD type;
        std::string name;
    };

    void Thread()
    {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"fm3-wheel-input";
        RegisterClassW(&wc);
        hwnd = CreateWindowExW(0, wc.lpszClassName, L"fm3 wheel input", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        if (FAILED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&di, nullptr)))
        {
            Log("Wheel: DirectInput is not available: no wheel support");
            di = nullptr;
        }
        for (;;)
        {
            if (di)
                Scan();
            {
                std::lock_guard l(startMutex);
                firstScan = true;
            }
            startCv.notify_all();
            const ULONGLONG until = GetTickCount64() + 1000;
            for (ULONGLONG now = GetTickCount64(); now < until; now = GetTickCount64())
            {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(until - now), QS_ALLINPUT);
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
        }
    }

    static BOOL CALLBACK EnumCb(const DIDEVICEINSTANCEW* d, void* ctx)
    {
        static_cast<std::vector<Found>*>(ctx)->push_back({ d->guidInstance, d->guidProduct, d->dwDevType, Utf8(d->tszProductName) });
        return DIENUM_CONTINUE;
    }

    void Scan()
    {
        std::vector<Found> found;
        if (FAILED(di->EnumDevices(DI8DEVCLASS_GAMECTRL, EnumCb, &found, DIEDFL_ATTACHEDONLY)))
            return;
        // Open the new ones outside the lock (it can take a while), then swap them in.
        std::vector<std::unique_ptr<Dev>> opened;
        {
            std::lock_guard l(mutex);
            for (const Found& f : found)
            {
                bool have = false;
                for (auto& d : devs)
                    have = have || (IsEqualGUID(d->instance, f.instance) && !d->lost);
                if (have)
                    continue;
                // XInput pads (Microsoft's) stay with the gamepad path.
                const bool pidvid = memcmp(&f.product.Data4[2], "PIDVID", 6) == 0;
                if (pidvid && LOWORD(f.product.Data1) == 0x045E)
                    continue;
                auto d = std::make_unique<Dev>();
                d->instance = f.instance;
                d->info.name = f.name.empty() ? "Joystick" : f.name;
                d->info.guid = GuidString(f.instance);
                d->info.vid = pidvid ? LOWORD(f.product.Data1) : 0;
                d->info.pid = pidvid ? HIWORD(f.product.Data1) : 0;
                d->info.driving = GET_DIDEVICE_TYPE(f.type) == DI8DEVTYPE_DRIVING;
                d->gamepadType = GET_DIDEVICE_TYPE(f.type) == DI8DEVTYPE_GAMEPAD;
                opened.push_back(std::move(d));
            }
        }
        for (auto it = opened.begin(); it != opened.end();)
            it = Open(**it) ? it + 1 : opened.erase(it);

        std::lock_guard l(mutex);
        bool changed = false;
        for (size_t i = 0; i < devs.size();)
        {
            bool present = false;
            for (const Found& f : found)
                present = present || IsEqualGUID(f.instance, devs[i]->instance);
            if (!present || devs[i]->lost)
            {
                Log("Wheel: \"%s\" removed", devs[i]->info.name.c_str());
                states.erase(devs[i]->serial);
                if (devs[i]->di)
                {
                    devs[i]->di->Unacquire();
                    devs[i]->di->Release();
                }
                devs.erase(devs.begin() + i);
                changed = true;
            }
            else
                i++;
        }
        for (auto& d : opened)
        {
            d->serial = nextSerial++;
            devs.push_back(std::move(d));
            changed = true;
        }
        if (changed)
        {
            listSerial++;
            Recompute();
        }
    }

    bool Open(Dev& d)
    {
        IDirectInputDevice8W* dev = nullptr;
        if (FAILED(di->CreateDevice(d.instance, &dev, nullptr)))
        {
            Log("Wheel: could not open \"%s\"", d.info.name.c_str());
            return false;
        }
        if (FAILED(dev->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(dev->SetCooperativeLevel(hwnd, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE)))
        {
            Log("Wheel: could not set up \"%s\"", d.info.name.c_str());
            dev->Release();
            return false;
        }
        DIDEVCAPS caps{};
        caps.dwSize = sizeof(caps);
        dev->GetCapabilities(&caps);
        d.ffb = (caps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
        d.numButtons = int(std::min<DWORD>(caps.dwButtons, 128));
        d.numHats = int(std::min<DWORD>(caps.dwPOVs, 4));
        for (int f = 0; f < 8; f++)
        {
            DIDEVICEOBJECTINSTANCEW obj{};
            obj.dwSize = sizeof(obj);
            if (FAILED(dev->GetObjectInfo(&obj, kAxisOffsets[f], DIPH_BYOFFSET)))
                continue;
            DIPROPRANGE range{};
            range.diph.dwSize = sizeof(range);
            range.diph.dwHeaderSize = sizeof(DIPROPHEADER);
            range.diph.dwObj = kAxisOffsets[f];
            range.diph.dwHow = DIPH_BYOFFSET;
            range.lMin = -32768;
            range.lMax = 32767;
            dev->SetProperty(DIPROP_RANGE, &range.diph);
            DIPROPDWORD dz{};
            dz.diph.dwSize = sizeof(dz);
            dz.diph.dwHeaderSize = sizeof(DIPROPHEADER);
            dz.diph.dwObj = kAxisOffsets[f];
            dz.diph.dwHow = DIPH_BYOFFSET;
            dz.dwData = 0;
            dev->SetProperty(DIPROP_DEADZONE, &dz.diph);
            d.field[d.numAxes++] = f;
            d.axisNames.push_back(kAxisNames[f]);
        }
        d.di = dev;
        dev->Acquire();
        d.raw.axes.assign(size_t(d.numAxes), 0);
        d.raw.buttons.assign(size_t(d.numButtons), 0);
        d.raw.hats.assign(size_t(d.numHats), 0);
        Sleep(20); // let the first report in
        PollOne(d);
        d.rest = d.raw.axes;
        d.armed.assign(d.rest.size(), 0);
        d.restPending = !FindProfile(d.info.vid, d.info.pid) && RestPending(d.rest);
        const AuxModel* aux = FindAuxModel(d.info.vid, d.info.pid);
        const ThrustmasterModel* tm = FindThrustmaster(d.info.vid, d.info.pid);
        const Profile* prof = FindProfile(d.info.vid, d.info.pid);
        Log("Wheel: \"%s\" GUID(%s) VID(0x%04X) PID(0x%04X) type(%s) axes(%d) buttons(%d) hats(%d) force feedback(%s)%s%s",
            d.info.name.c_str(), d.info.guid.c_str(), d.info.vid, d.info.pid,
            d.info.driving ? "wheel" : d.gamepadType ? "gamepad" : "joystick", d.numAxes, d.numButtons, d.numHats,
            d.ffb ? "yes" : "no", (aux || tm || prof) ? ", known: " : "", aux ? aux->name : tm ? tm->name : prof ? prof->name : "");
        for (int a = 0; a < d.numAxes; a++)
            Log("Wheel:   axis %d (%s) rests at %d", a, d.axisNames[a].c_str(), d.rest[a]);
        if (d.restPending)
            Log("Wheel: every axis of \"%s\" reads 0 (no report yet): where they rest is read from the first report", d.info.name.c_str());
        return true;
    }

    void PollOne(Dev& d)
    {
        if (!d.di)
            return;
        HRESULT hr = d.di->Poll();
        DIJOYSTATE2 js{};
        if (SUCCEEDED(hr) || hr == DI_NOEFFECT)
            hr = d.di->GetDeviceState(sizeof(js), &js);
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED)
        {
            const HRESULT a = d.di->Acquire();
            if (a == DIERR_UNPLUGGED)
                d.lost = true;
            return;
        }
        if (FAILED(hr))
            return;
        const LONG fields[8] = { js.lX, js.lY, js.lZ, js.lRx, js.lRy, js.lRz, js.rglSlider[0], js.rglSlider[1] };
        for (int a = 0; a < d.numAxes; a++)
            d.raw.axes[a] = int16_t(std::clamp<LONG>(fields[d.field[a]], -32768, 32767));
        for (int b = 0; b < d.numButtons; b++)
            d.raw.buttons[b] = (js.rgbButtons[b] & 0x80) ? 1 : 0;
        for (int h = 0; h < d.numHats; h++)
            d.raw.hats[h] = PovBits(js.rgdwPOV[h]);
    }

    // ---- which device is what (under the lock)

    bool WheelLike(const Dev& d) const
    {
        if (cfg.mode == "off" || d.info.vid == 0x045E)
            return false;
        return d.info.driving || NameLooksLikeWheel(d.info.name) || FindThrustmaster(d.info.vid, d.info.pid) ||
               (cfg.mode == "on" && !d.gamepadType);
    }

    void Recompute()
    {
        std::vector<JoyInfo> joys;
        for (auto& d : devs)
            joys.push_back(d->info);
        order.clear();
        pick = AuxPick{};
        if (cfg.mode == "off")
            return;
        pick = PickAuxDevices(joys, cfg.pedalDevice, cfg.shifterDevice, cfg.handbrakeDevice);
        std::vector<bool> like(devs.size()), ffb(devs.size()), aux(devs.size());
        for (size_t i = 0; i < devs.size(); i++)
        {
            like[i] = WheelLike(*devs[i]);
            ffb[i] = devs[i]->ffb;
            aux[i] = pick.IsAux(int(i));
        }
        order = WheelOrder(joys, like, ffb, aux, cfg.device);
        // A device can't be the wheel and its own pedals or shifter at once (wheel_device naming one).
        if (!order.empty())
        {
            if (pick.pedals == order[0]) pick.pedals = -1;
            if (pick.shifter == order[0]) pick.shifter = -1;
            if (pick.handbrake == order[0]) pick.handbrake = -1;
        }
        if (!order.empty() && devs[order[0]]->info.name != loggedPrimary)
        {
            loggedPrimary = devs[order[0]]->info.name;
            const bool named = WheelDeviceMatch(cfg.device, devs[order[0]]->info) > 0;
            Log("Wheel: \"%s\" is the wheel (the first player's; %s)%s", loggedPrimary.c_str(),
                named ? "wheel_device" : devs[order[0]]->ffb ? "it has force feedback" : "the first of them",
                order.size() > 1 ? "; the others are more controllers" : "");
        }
        auto note = [&](int k, const char* key, const std::string& setting, int idx, const char* what) {
            if (idx >= 0)
            {
                if (loggedMissing[k] != devs[idx]->info.name)
                {
                    loggedMissing[k] = devs[idx]->info.name;
                    Log("Wheel: %s \"%s\" is read with the wheel", what, loggedMissing[k].c_str());
                }
            }
            else if (ParseDeviceChoice(setting) == DeviceChoice::Named && loggedMissing[k] != "?" + setting)
            {
                loggedMissing[k] = "?" + setting;
                Log("Wheel: %s \"%s\" is not connected", key, setting.c_str());
            }
            else if (ParseDeviceChoice(setting) != DeviceChoice::Named)
                loggedMissing[k].clear();
        };
        note(0, "wheel_pedal_device", cfg.pedalDevice, pick.pedals, "pedal device");
        note(1, "wheel_shifter_device", cfg.shifterDevice, pick.shifter, "shifter device");
        note(2, "wheel_handbrake_device", cfg.handbrakeDevice, pick.handbrake, "handbrake device");
        if (ParseDeviceChoice(cfg.device) == DeviceChoice::Named &&
            std::none_of(joys.begin(), joys.end(), [&](const JoyInfo& j) { return WheelDeviceMatch(cfg.device, j) > 0; }) &&
            loggedMissing[3] != cfg.device)
        {
            loggedMissing[3] = cfg.device;
            Log("Wheel: wheel_device \"%s\" is not connected", cfg.device.c_str());
        }
    }

    void Pump()
    {
        const double now = NowMs();
        if (now - lastPump < 2.0)
            return;
        lastPump = now;
        for (auto& d : devs)
            PollOne(*d);
    }

    // ---- what each control reads (under the lock)

    struct Ax
    {
        Dev* dev = nullptr;
        int axis = -1;
        bool known = false; // a known wheel's pedal: rests at the maximum
    };
    struct Plan
    {
        Dev* wheel = nullptr;
        Dev *pedals = nullptr, *shifterDev = nullptr, *hbDev = nullptr;
        Ax steer, pedal[3], handbrake;
        Ax steerLeft, steerRight; // wheel_steer_mode split: the two steering axes (on the wheel)
        bool combined = false, split = false;
        std::map<std::string, int> buttons, overrides;
        ShifterMap shifter;
        Dev* shifterOn = nullptr;
    };

    Dev* At(int i) { return i >= 0 && i < int(devs.size()) ? devs[i].get() : nullptr; }

    Plan MakePlan(Dev& w, bool primary)
    {
        Plan p;
        p.wheel = &w;
        if (primary)
        {
            p.pedals = At(pick.pedals);
            p.shifterDev = At(pick.shifter);
            p.hbDev = At(pick.handbrake);
        }
        if (w.restPending && RestArrived(w.raw.axes))
        {
            w.rest = w.raw.axes;
            w.armed.assign(w.armed.size(), 0);
            w.restPending = false;
            for (int a = 0; a < w.numAxes; a++)
                Log("Wheel:   axis %d of \"%s\" rests at %d (first report)", a, w.info.name.c_str(), w.rest[a]);
        }
        const Profile* prof = FindProfile(w.info.vid, w.info.pid);
        if (prof && w.numAxes <= std::max({ kProfSteer, kProfThrottle, kProfBrake }))
            prof = nullptr; // fewer axes than the profile expects: detect instead
        const ThrustmasterModel* tm = FindThrustmaster(w.info.vid, w.info.pid);
        const PedalSources src = PlanPedals(cfg.axes, cfg.pedalAxes, p.pedals != nullptr);
        const bool fromWheel[3] = { !src.fromAux[0], !src.fromAux[1], !src.fromAux[2] };
        auto over = [&](const char* k) {
            auto it = cfg.axes.find(k);
            return it == cfg.axes.end() ? -1 : it->second;
        };
        int steer = over("steer");
        int pedal[3] = { fromWheel[0] ? over("throttle") : -1, fromWheel[1] ? over("brake") : -1, fromWheel[2] ? over("clutch") : -1 };
        if (prof)
        {
            if (steer < 0) steer = kProfSteer;
            if (pedal[0] < 0 && fromWheel[0]) pedal[0] = kProfThrottle;
            if (pedal[1] < 0 && fromWheel[1]) pedal[1] = kProfBrake;
            if (pedal[2] < 0 && fromWheel[2] && kProfClutch < w.numAxes) pedal[2] = kProfClutch;
        }
        else if (const ThrustmasterModel* t = ThrustmasterAxes(tm, w.numAxes))
        {
            if (steer < 0) steer = t->steer;
            if (pedal[0] < 0 && fromWheel[0]) pedal[0] = t->throttle;
            if (pedal[1] < 0 && fromWheel[1]) pedal[1] = t->brake;
            if (pedal[2] < 0 && fromWheel[2]) pedal[2] = t->clutch;
        }
        if (steer < 0)
        {
            for (int a = 0; a < w.numAxes; a++)
                if (std::abs(w.rest[a]) < 12000 && a != pedal[0] && a != pedal[1] && a != pedal[2])
                {
                    steer = a;
                    break;
                }
            if (steer < 0 && w.numAxes > 0)
                steer = 0;
        }
        p.combined = cfg.pedals == "combined";
        const HandbrakePlan hb = PlanHandbrake(cfg.axes, p.hbDev != nullptr, cfg.handbrakeAxis);
        const bool hbOnPedals = hb.source == HandbrakeSource::Device && p.pedals && p.hbDev == p.pedals;
        if (!prof)
        {
            // (Split steering's two axes rest at an end like pedals: not taken for pedals.)
            std::vector<int16_t> rest = hb.source == HandbrakeSource::Wheel ? RestWithout(w.rest, hb.axis) : w.rest;
            if (cfg.steerMode == "split")
                for (const char* k : { "steer_left", "steer_right" })
                    if (auto it = cfg.axes.find(k); it != cfg.axes.end())
                        rest = RestWithout(rest, it->second);
            DetectPedalAxes(pedal, fromWheel, steer, rest, p.combined);
        }
        int auxPedal[3] = { -1, -1, -1 };
        if (src.Any() && p.pedals)
            PedalDeviceAxes(auxPedal, src.fromAux, cfg.pedalAxes, FindAuxModel(p.pedals->info.vid, p.pedals->info.pid),
                            hbOnPedals ? RestWithout(p.pedals->rest, hb.axis) : p.pedals->rest, p.combined);
        p.steer = { &w, steer, false };
        p.split = cfg.steerMode == "split";
        if (p.split)
        {
            // Two steering axes (wheel_axes steer_left / steer_right, on the wheel); the combined axis isn't read.
            p.steerLeft = { &w, over("steer_left"), false };
            p.steerRight = { &w, over("steer_right"), false };
        }
        for (int k = 0; k < 3; k++)
            p.pedal[k] = src.fromAux[k] ? Ax{ p.pedals, auxPedal[k], false } : Ax{ &w, pedal[k], prof != nullptr };
        if (hb.source == HandbrakeSource::Wheel)
            p.handbrake = { &w, hb.axis, false };
        else if (hb.source == HandbrakeSource::Device)
            p.handbrake = { p.hbDev, hb.axis, false };

        const std::string& mode = cfg.shifter;
        const bool auxShifter = mode != "off" && p.shifterDev;
        if (mode != "off")
            p.shifter = auxShifter ? AuxShifterMap(FindAuxModel(p.shifterDev->info.vid, p.shifterDev->info.pid), cfg.shifterDeviceButtons)
                                   : ApplyShifterOverrides(DefaultShifter(w.info.vid, w.info.pid), cfg.shifterButtons);
        p.shifterOn = auxShifter ? p.shifterDev : &w;
        p.overrides = ThrustmasterButtons(tm, cfg.buttons);
        p.buttons = WheelButtons(ButtonLayoutOf(w.info.vid, w.info.pid), p.overrides,
                                 auxShifter ? std::set<int>{} : ShifterButtons(p.shifter, mode));
        return p;
    }

    // A pedal (or handbrake) axis, 0 released .. 1 pressed. Nothing until it has been seen at rest. With a calibration
    // (wheel_cal_<name>: released, pressed) the values decide, not the rest or the invert switch.
    float Pressed(const Ax& x, bool invert, const char* name)
    {
        Dev* d = x.dev;
        const int a = x.axis;
        if (!d || a < 0 || a >= d->numAxes)
            return 0.0f;
        if (auto c = cfg.cal.find(name); c != cfg.cal.end())
            return CalPressed(d->raw.axes[a], c->second[0], c->second[1]);
        const float v = Norm(d->raw.axes[a]);
        const float r = x.known ? 1.0f : Norm(d->rest[a]);
        bool highRest = r > 0.0f;
        if (invert)
            highRest = !highRest;
        const float rest = (invert || x.known) ? (highRest ? 1.0f : -1.0f) : r;
        if (!d->armed[a])
        {
            if (std::fabs(v - rest) < 0.2f)
                d->armed[a] = 1;
            else
                return 0.0f;
        }
        const float p = highRest ? (rest - v) / (rest + 1.0f) : (v - rest) / (1.0f - rest);
        const float d0 = 0.02f;
        return std::clamp((p - d0) / (1.0f - d0), 0.0f, 1.0f);
    }

    Pad Compute(Dev& w, WheelState& st, bool primary, bool gameRead, bool extras, Readout* ro)
    {
        const Plan p = MakePlan(w, primary);
        float thr, brk;
        if (p.combined)
        {
            // One axis for both: the throttle on its negative side, the brake on its positive (wheel_invert_throttle
            // swaps them); calibrated (wheel_cal_combined: throttle end, rest, brake end) when its rest isn't the centre.
            const Ax& t = p.pedal[0];
            const bool ok = t.dev && t.axis >= 0 && t.axis < t.dev->numAxes;
            float v = 0.0f;
            if (ok)
            {
                if (auto c = cfg.cal.find("combined"); c != cfg.cal.end())
                    v = CalCentred(t.dev->raw.axes[t.axis], c->second[0], c->second[1], c->second[2]);
                else
                    v = Norm(t.dev->raw.axes[t.axis]) * (cfg.invertThrottle ? -1.0f : 1.0f);
            }
            thr = std::clamp(-v, 0.0f, 1.0f);
            brk = std::clamp(v, 0.0f, 1.0f);
        }
        else
        {
            thr = Pressed(p.pedal[0], cfg.invertThrottle, "throttle");
            brk = Pressed(p.pedal[1], cfg.invertBrake, "brake");
        }
        thr = std::pow(thr, float(cfg.throttleCurve));
        brk = std::pow(brk, float(cfg.brakeCurve));
        const float clutch = cfg.clutch ? Pressed(p.pedal[2], cfg.invertClutch, "clutch") : 0.0f;
        const float handbrake = Pressed(p.handbrake, cfg.invertHandbrake, "handbrake");

        // Steering: one axis (calibrated: wheel_cal_steer left, centre, right; else centred at 0), or two (split: the
        // right axis's travel minus the left's, each like a pedal).
        float s = 0.0f;
        if (p.split)
            s = Pressed(p.steerRight, cfg.invertSteerRight, "steer_right") - Pressed(p.steerLeft, cfg.invertSteerLeft, "steer_left");
        else if (p.steer.axis >= 0 && p.steer.axis < w.numAxes)
        {
            if (auto c = cfg.cal.find("steer"); c != cfg.cal.end())
                s = CalCentred(w.raw.axes[p.steer.axis], c->second[0], c->second[1], c->second[2]);
            else
                s = Norm(w.raw.axes[p.steer.axis]) * (cfg.invertSteering ? -1.0f : 1.0f);
        }
        s *= float(cfg.rotation) / float(std::max(1, cfg.lock));
        const float dz = float(cfg.deadzone), as = std::fabs(s);
        s = as <= dz ? 0.0f : std::copysign(std::min(1.0f, (as - dz) / (1.0f - dz)), s);
        // In the 270 degree mode the game filters the steering and has an inner deadzone: any movement
        // beyond a hair already gives `off` of the full steering. Full-range steering needs none.
        const float off = cfg.steering900 ? 0.0f : float(cfg.steerOffset);
        if (off > 0.0f && std::fabs(s) > 0.001f)
            s = std::copysign(off + (1.0f - off) * std::fabs(s), s);

        uint16_t buttons = 0;
        for (auto& [key, bit] : kPadBits)
        {
            auto it = p.buttons.find(key);
            const int n = it == p.buttons.end() ? -1 : it->second;
            if (n >= 0 && n < w.numButtons && w.raw.buttons[n])
                buttons |= bit;
        }
        if (w.numHats > 0)
            buttons |= HatDpad(w.raw.hats[0], p.overrides);

        int gear = kGearNeutral, lever = kGearNeutral;
        if (cfg.shifter != "off" && p.shifterOn)
        {
            Dev* sj = p.shifterOn;
            auto held = [&](int n) { return n >= 0 && n < sj->numButtons && sj->raw.buttons[n] != 0; };
            if (cfg.shifter == "h")
            {
                lever = LeverGear(p.shifter, held);
                st.gear = EngageGear(lever, st.gear, cfg.shifterClutch, clutch, float(cfg.clutchThreshold));
                const int before = st.request.request;
                gear = GearToReport(st.request, st.gear, NowMs(), gameRead, cfg.followSlot);
                if (gameRead && st.request.request != before && st.request.request != kGearNoRequest)
                    Log("Wheel: the lever moved: gear %d asked of the game", st.gear);
            }
            else
            {
                if (held(p.shifter.up)) buttons |= 0x0200;
                if (held(p.shifter.down)) buttons |= 0x0100;
            }
        }

        Pad out;
        out.buttons = buttons;
        out.lt = uint8_t(std::lround(brk * 255.0f));
        out.rt = uint8_t(std::lround(thr * 255.0f));
        out.lx = int16_t(std::lround(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        // Only for a game that took this for a wheel: on a gamepad the right stick looks around.
        if (extras)
        {
            out.rx = int16_t(gear);
            out.ry = int16_t(std::lround(clutch * 32767.0f));
            out.ly = HandbrakeThumb(handbrake);
        }
        if (ro)
            *ro = { s, thr, brk, clutch, handbrake, lever, gear };
        return out;
    }

    // ---- force feedback (under the lock)

    FfState ff;
    bool ffLogged = false;
    RumbleAverage rumble;
    double rumbleLast = 0;
    bool focusCheck = false; // the game: forces fade out while its window isn't in front (FM2 playback)
    uint16_t rumbleRawLeft = 0, rumbleRawRight = 0; // the game's last two motor speeds (also with the rumble off)
    bool traceStarted = false;

    // The force feedback trace (wheel_ffb_trace = 1 or FM3_FFB_TRACE=1): ffb-trace.csv beside fm3.log, a row every
    // 10 ms while the game drives force feedback: per block 1-5 the game's effect (type, playing, its value: the
    // constant's magnitude or the condition's positive coefficient, -127..127, gain 0..255), what was sent to the
    // wheel (-10000..10000) and its state (ok, rej = the wheel rejected it (code in the hr column), off = not playing);
    // then the game's two rumble motors (0..65535, left = road / kerbs / impacts, right = engine) and the vibration
    // sent (road, engine, classic: 0..10000). tools/analysis/ffbgraph.py draws it.
    void StartTrace()
    {
        if (traceStarted)
            return;
        traceStarted = true;
        // Beside fm3.log, as src/log.cpp places it (REGPU_LOG_DIR, else the working folder).
        const char* dir = getenv("REGPU_LOG_DIR");
        const std::string path = dir && *dir ? std::string(dir) + "/ffb-trace.csv" : std::string("ffb-trace.csv");
        FILE* f = fopen(path.c_str(), "w");
        if (!f)
        {
            Log("Wheel: force feedback trace: ffb-trace.csv could not be written");
            return;
        }
        Log("Wheel: force feedback trace on: ffb-trace.csv beside fm3.log (100 rows a second)");
        fprintf(f, "t,axis,device_gain,mode,strength,rumble_setting");
        for (int b = 1; b <= 5; b++)
            fprintf(f, ",b%d_type,b%d_on,b%d_game,b%d_gain,b%d_sent,b%d_state,b%d_hr", b, b, b, b, b, b, b);
        fprintf(f, ",rumble_left,rumble_right,sine_road,sine_engine,sine_classic,sine_state\n");
        std::thread([this, f] {
            timeBeginPeriod(1);
            const double start = NowMs();
            int rows = 0;
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                char line[1024];
                int n = 0;
                {
                    std::lock_guard l(mutex);
                    if (!ffInUse)
                        continue;
                    const auto wheels = FfWheels();
                    const Haptic* h = !wheels.empty() && wheels[0]->haptic && wheels[0]->haptic->dev ? wheels[0]->haptic.get() : nullptr;
                    n += snprintf(line + n, sizeof(line) - n, "%.3f,%s,%u,%s,%d,%d", (NowMs() - start) / 1000.0, h ? AxisName(h->axis) : "-",
                                  ff.DeviceGain(), Fm2() ? "fm2" : "port", Fm2() ? cfg.fm2Strength : cfg.ffbStrength, cfg.rumble ? 1 : 0);
                    for (uint32_t b = 1; b <= 5; b++)
                    {
                        const size_t i = b - 1;
                        const bool defined = ff.Defined(b);
                        const FfEffect e = defined ? ff.Effect(b) : FfEffect{};
                        const bool on = ff.Active(b);
                        const char* state = !h ? "-" : h->traceHr[i] != S_OK && FAILED(h->traceHr[i]) && !h->running[i] ? "rej"
                                              : h->running[i] ? "ok" : "off";
                        n += snprintf(line + n, sizeof(line) - n, ",%u,%d,%d,%u,%ld,%s,%08lX", e.type, on ? 1 : 0,
                                      e.type == kFfConstant ? e.magnitude : e.posCoeff, e.gain, h ? long(h->traceSent[i]) : 0L, state,
                                      h ? (unsigned long)h->traceHr[i] : 0UL);
                    }
                    auto sine = [&](int k) { return h && h->sineRunning[k] && h->sineMagnitude[k] != DWORD(-1) ? h->sineMagnitude[k] : DWORD(0); };
                    n += snprintf(line + n, sizeof(line) - n, ",%u,%u,%lu,%lu,%lu,%s\n", rumbleRawLeft, rumbleRawRight, sine(0), sine(1), sine(2),
                                  !h ? "-" : h->sineFailed ? "rej" : "ok");
                }
                fwrite(line, 1, size_t(n), f);
                if (++rows % 100 == 0)
                    fflush(f);
            }
        }).detach();
    }

    // The FM2 playback (wheel_ffb_mode = fm2), as Forza Motorsport 2 ReGPU's input/wheel.cpp does it: a
    // thread plays every block every 2 ms; the steering force eases to each new value of the game's over
    // about 10 ms (for direct drive wheels, which show every step); forces fade in over 0.5 s and out over
    // 0.15 s while the window isn't in front or the game sends no steering force for 0.25 s; FM2's own
    // strengths. FM2 has no rumble and no minimum force; here both are their own settings (wheel_rumble,
    // wheel_ffb_min_strength) and apply to either playback. (FM2 also fades out when its game says the player isn't
    // driving, from a hook on FM2's code that has no FM3 counterpart traced yet.)
    static constexpr float kFm2SmoothSeconds = 0.010f, kFm2FadeIn = 0.5f, kFm2FadeOut = 0.15f;
    static constexpr double kFm2StaleMs = 250.0;
    bool fm2Thread = false, ffInUse = false;
    float fm2Fade = 0, fm2Steering = 0, fm2Dt = 0;
    double fm2Updated = 0; // the game's last steering force

    bool Fm2() const { return cfg.ffbMode == "fm2"; }

    void StartFm2Thread()
    {
        if (fm2Thread)
            return;
        fm2Thread = true;
        Log("Wheel: force feedback plays as FM2 ReGPU does (wheel_ffb_mode = fm2): eased steering force, %d%% strength, spring and damper %d%% of that, minimum force %d%%, rumble %s",
            cfg.fm2Strength, cfg.fm2Spring, cfg.ffbMinStrength, cfg.rumble ? cfg.rumbleStyle.c_str() : "off");
        std::thread([this] {
            timeBeginPeriod(1);
            auto last = std::chrono::steady_clock::now();
            for (;;)
            {
                const auto now = std::chrono::steady_clock::now();
                const float dt = std::chrono::duration<float>(now - last).count();
                last = now;
                {
                    std::lock_guard l(mutex);
                    if (Fm2() && ffInUse)
                    {
                        DWORD pid = 0;
                        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
                        const bool live = (!focusCheck || pid == GetCurrentProcessId()) && NowMs() - fm2Updated < kFm2StaleMs;
                        fm2Fade = live ? std::min(1.0f, fm2Fade + dt / kFm2FadeIn) : std::max(0.0f, fm2Fade - dt / kFm2FadeOut);
                        fm2Dt = dt;
                        for (Dev* d : FfWheels())
                            for (uint32_t b = 1; b <= kFfMaxBlocks; b++)
                                ApplyBlock(*d, b);
                    }
                }
                std::this_thread::sleep_until(now + std::chrono::milliseconds(2));
            }
        }).detach();
    }

    FfStrengths Strengths() const
    {
        // The rumble plays in either playback: under the strength of the one in use.
        FfStrengths s;
        s.overall = (Fm2() ? cfg.fm2Strength : cfg.ffbStrength) / 100.0f;
        s.spring = cfg.ffbSpringStrength / 100.0f;
        s.engine = cfg.rumbleEngineStrength / 100.0f;
        s.road = cfg.rumbleRoadStrength / 100.0f;
        return s;
    }

    // The wheels that play the game's force feedback: every wheel with force feedback.
    std::vector<Dev*> FfWheels()
    {
        std::vector<Dev*> out;
        if (!cfg.ffb)
            return out;
        for (int i : order)
            if (devs[i]->ffb)
                out.push_back(devs[i].get());
        return out;
    }

    static BOOL CALLBACK ActuatorCb(const DIDEVICEOBJECTINSTANCEW* o, void* ctx)
    {
        static_cast<std::vector<DWORD>*>(ctx)->push_back(o->dwOfs);
        return DIENUM_CONTINUE;
    }

    static const char* AxisName(DWORD ofs)
    {
        for (int f = 0; f < 8; f++)
            if (kAxisOffsets[f] == ofs)
                return kAxisNames[f];
        return "?";
    }

    // The axes force feedback is tried on, best first: the steering axis, X, then the device's other
    // actuators in its own order (see Haptic).
    std::vector<DWORD> ForceAxes(Dev& d, const std::vector<DWORD>& actuators)
    {
        const Plan p = MakePlan(d, true);
        const int a = p.steer.axis;
        const DWORD steer = a >= 0 && a < d.numAxes ? kAxisOffsets[d.field[a]] : DWORD(DIJOFS_X);
        std::vector<DWORD> out;
        auto add = [&](DWORD ofs) {
            if (std::find(out.begin(), out.end(), ofs) == out.end())
                out.push_back(ofs);
        };
        auto listed = [&](DWORD ofs) { return std::find(actuators.begin(), actuators.end(), ofs) != actuators.end(); };
        if (actuators.empty() || listed(steer))
            add(steer);
        if (listed(DIJOFS_X))
            add(DIJOFS_X);
        for (DWORD ofs : actuators)
            add(ofs);
        // Last resorts, not listed as actuators: the steering axis and X (a G29 under G HUB listed only Y and
        // rejected the steering force on it, 2026-12-16 player log).
        add(steer);
        add(DIJOFS_X);
        return out;
    }

    // An effect the device called invalid (E_INVALIDARG): every effect moves to the next axis and plays
    // again. False when no axis is left.
    bool NextForceAxis(Dev& d)
    {
        Haptic& h = *d.haptic;
        if (h.axisWorks || h.axisPick + 1 >= h.axes.size())
            return false;
        const DWORD old = h.axis;
        h.axis = h.axes[++h.axisPick];
        Log("Wheel: \"%s\" rejected force feedback on axis %s: trying axis %s", d.info.name.c_str(), AxisName(old), AxisName(h.axis));
        for (uint32_t i = 0; i < kFfMaxBlocks; i++)
        {
            if (h.fx[i])
            {
                h.fx[i]->Stop();
                h.fx[i]->Unload();
                h.fx[i]->Release();
                h.fx[i] = nullptr;
            }
            h.running[i] = false;
            h.sent[i].clear();
            h.rejectLogged[i] = false;
        }
        for (int k = 0; k < 3; k++)
        {
            if (h.sine[k])
            {
                h.sine[k]->Stop();
                h.sine[k]->Unload();
                h.sine[k]->Release();
                h.sine[k] = nullptr;
            }
            h.sineRunning[k] = false, h.sineMagnitude[k] = DWORD(-1);
        }
        h.sineFailed = false;
        for (uint32_t b = 1; b <= kFfMaxBlocks; b++)
            ApplyBlock(d, b, false);
        return true;
    }

    Haptic* OpenHaptic(Dev& d)
    {
        if (d.haptic)
            return d.haptic->failed ? nullptr : d.haptic.get();
        d.haptic = std::make_unique<Haptic>();
        Haptic& h = *d.haptic;
        IDirectInputDevice8W* dev = nullptr;
        HRESULT hr = di ? di->CreateDevice(d.instance, &dev, nullptr) : E_FAIL;
        if (SUCCEEDED(hr)) hr = dev->SetDataFormat(&c_dfDIJoystick2);
        if (SUCCEEDED(hr)) hr = dev->SetCooperativeLevel(hwnd, DISCL_EXCLUSIVE | DISCL_BACKGROUND);
        if (FAILED(hr))
        {
            Log("Wheel: no force feedback on \"%s\": it could not be opened for force feedback (0x%08lX)", d.info.name.c_str(), hr);
            if (dev) dev->Release();
            h.failed = true;
            return nullptr;
        }
        // The game's spring centres the wheel from now on.
        DIPROPDWORD ac{};
        ac.diph.dwSize = sizeof(ac);
        ac.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        ac.diph.dwHow = DIPH_DEVICE;
        ac.dwData = DIPROPAUTOCENTER_OFF;
        dev->SetProperty(DIPROP_AUTOCENTER, &ac.diph);
        std::vector<DWORD> actuators;
        dev->EnumObjects(ActuatorCb, &actuators, DIDFT_AXIS | DIDFT_FFACTUATOR);
        h.axes = ForceAxes(d, actuators);
        h.axis = h.axes.empty() ? DWORD(DIJOFS_X) : h.axes[0];
        {
            std::string listed;
            for (DWORD ofs : actuators)
                listed += std::string(listed.empty() ? "" : ", ") + AxisName(ofs);
            Log("Wheel: \"%s\" force feedback axes: %s; using %s", d.info.name.c_str(), listed.empty() ? "none listed" : listed.c_str(),
                AxisName(h.axis));
        }
        hr = dev->Acquire();
        if (FAILED(hr))
            Log("Wheel: \"%s\" would not be acquired for force feedback (0x%08lX): another program may hold it exclusively", d.info.name.c_str(), hr);
        dev->SendForceFeedbackCommand(DISFFC_RESET);
        dev->SendForceFeedbackCommand(DISFFC_SETACTUATORSON);
        h.dev = dev;
        if (Fm2())
            Log("Wheel: force feedback on \"%s\" (axis offset %lu, FM2 ReGPU playback: %d%% strength, spring and damper %d%% of that, %s rumble%s)",
                d.info.name.c_str(), h.axis, cfg.fm2Strength, cfg.fm2Spring, cfg.rumble ? cfg.rumbleStyle.c_str() : "no", cfg.ffbReverse ? ", reversed" : "");
        else
            Log("Wheel: force feedback on \"%s\" (axis offset %lu, %d%% strength, %s rumble%s%s)", d.info.name.c_str(), h.axis,
                cfg.ffbStrength, cfg.rumble ? cfg.rumbleStyle.c_str() : "no", cfg.ffbReverse ? ", reversed" : "",
                cfg.ffbMinStrength ? (", minimum force " + std::to_string(cfg.ffbMinStrength) + "%").c_str() : "");
        return &h;
    }

    // An effect on the force feedback axis: infinite, full gain, no envelope.
    struct EffectDesc
    {
        DWORD axes[1];
        LONG dir[1] = { 0 };
        DIEFFECT e{};
        EffectDesc(DWORD axis, void* params, DWORD size)
        {
            axes[0] = axis;
            e.dwSize = sizeof(e);
            e.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
            e.dwDuration = INFINITE;
            e.dwGain = DI_FFNOMINALMAX;
            e.dwTriggerButton = DIEB_NOTRIGGER;
            e.cAxes = 1;
            e.rgdwAxes = axes;
            e.rglDirection = dir;
            e.cbTypeSpecificParams = size;
            e.lpvTypeSpecificParams = params;
        }
    };

    // An HRESULT from an effect call: a device that lost its acquisition (DirectInput stops its effects
    // then) is acquired again and every effect is played again.
    bool Lost(Dev& d, HRESULT hr)
    {
        if (hr != DIERR_INPUTLOST && hr != DIERR_NOTACQUIRED && hr != DIERR_NOTEXCLUSIVEACQUIRED)
            return false;
        Haptic& h = *d.haptic;
        if (FAILED(h.dev->Acquire()))
            return true;
        Log("Wheel: force feedback on \"%s\" acquired again: its effects play again", d.info.name.c_str());
        for (uint32_t i = 0; i < kFfMaxBlocks; i++)
        {
            h.running[i] = false;
            h.sent[i].clear();
        }
        for (int k = 0; k < 3; k++)
            h.sineRunning[k] = false, h.sineMagnitude[k] = DWORD(-1);
        for (uint32_t b = 1; b <= kFfMaxBlocks; b++)
            ApplyBlock(d, b, false);
        return true;
    }

    // One of the game's effect blocks on one wheel: created, updated, started or stopped to match `ff`.
    void ApplyBlock(Dev& d, uint32_t block, bool retry = true)
    {
        Haptic* h = OpenHaptic(d);
        if (!h || !h->dev || block < 1 || block > kFfMaxBlocks)
            return;
        const size_t i = block - 1;
        DICONSTANTFORCE cf{};
        DICONDITION cond{};
        GUID guid = GUID_NULL;
        bool play = false;
        if (ff.Defined(block))
        {
            const FfEffect& e = ff.Effect(block);
            const bool centring = e.type == kFfSpring || e.type == kFfDamper;
            const float scale = Fm2() ? FfScale(e, ff.DeviceGain(), cfg.fm2Strength / 100.0f * (centring ? cfg.fm2Spring / 100.0f : 1.0f)) * fm2Fade
                                      : FfScale(e, ff.DeviceGain(), FfTypeStrength(e.type, Strengths()));
            if (e.type == kFfConstant)
            {
                // The game's force turns the wheel right when positive; on one DirectInput axis a
                // positive magnitude pulls left (SDL's steering axis, which FH1's sign was tested on).
                float level;
                if (Fm2())
                {
                    // FM2: eased towards the game's value (a step every frame is felt on a direct drive wheel),
                    // with the minimum force (wheel_ffb_min_strength) applied first, as in this port's playback.
                    const float target = ff.Active(block)
                                             ? FfMinForceLevel(e, ff.DeviceGain(), FfConstantLevel(e, scale), cfg.ffbMinStrength / 100.0f)
                                             : 0.0f;
                    fm2Steering += (target - fm2Steering) * std::min(1.0f, fm2Dt / kFm2SmoothSeconds);
                    level = fm2Steering;
                }
                else
                    level = FfMinForceLevel(e, ff.DeviceGain(), FfConstantLevel(e, scale), cfg.ffbMinStrength / 100.0f);
                cf.lMagnitude = LONG(std::lround((cfg.ffbReverse ? 1.0f : -1.0f) * level * 10000.0f));
                // FM2: not resent for the last few units of easing (32 of SDL's 32767).
                if (Fm2() && h->fx[i] && cf.lMagnitude && std::abs(cf.lMagnitude - h->sentMagnitude[i]) < 10)
                    cf.lMagnitude = h->sentMagnitude[i];
                h->sentMagnitude[i] = cf.lMagnitude;
                guid = GUID_ConstantForce;
                play = ff.Active(block);
            }
            else if (FfIsCondition(e.type))
            {
                const FfCondition c = FfConditionOf(e, scale);
                cond.lOffset = LONG(std::lround(c.center * 10000.0f));
                cond.lPositiveCoefficient = LONG(std::lround(c.rightCoeff * 10000.0f));
                cond.lNegativeCoefficient = LONG(std::lround(c.leftCoeff * 10000.0f));
                cond.dwPositiveSaturation = DWORD(std::lround(c.rightSat * 10000.0f));
                cond.dwNegativeSaturation = DWORD(std::lround(c.leftSat * 10000.0f));
                cond.lDeadBand = LONG(std::lround(c.deadband * 10000.0f));
                guid = e.type == kFfSpring ? GUID_Spring : e.type == kFfDamper ? GUID_Damper : e.type == kFfInertia ? GUID_Inertia : GUID_Friction;
                play = ff.Active(block) && FfConditionFelt(c);
            }
        }
        IDirectInputEffect*& fx = h->fx[i];
        h->traceSent[i] = !play ? 0 : IsEqualGUID(guid, GUID_ConstantForce) ? cf.lMagnitude : cond.lPositiveCoefficient;
        if (!play)
        {
            if (fx && h->running[i])
            {
                fx->Stop();
                h->running[i] = false;
            }
            return;
        }
        const bool constant = IsEqualGUID(guid, GUID_ConstantForce);
        EffectDesc desc(h->axis, constant ? (void*)&cf : (void*)&cond, constant ? sizeof(cf) : sizeof(cond));
        const std::string params(reinterpret_cast<const char*>(desc.e.lpvTypeSpecificParams), desc.e.cbTypeSpecificParams);
        if (fx && !IsEqualGUID(h->fxGuid[i], guid))
        {
            fx->Stop();
            fx->Unload();
            fx->Release();
            fx = nullptr;
            h->running[i] = false;
        }
        HRESULT hr = S_OK;
        if (!fx)
        {
            hr = h->dev->CreateEffect(guid, &desc.e, &fx, nullptr);
            h->traceHr[i] = hr;
            if (FAILED(hr))
            {
                fx = nullptr;
                if (retry && Lost(d, hr))
                    return;
                if (hr == DIERR_INVALIDPARAM && NextForceAxis(d))
                    return;
                if (!h->rejectLogged[i])
                    Log("Wheel: \"%s\" rejected the game's effect block %u (type %u) on axis %s: 0x%08lX (logged once)", d.info.name.c_str(),
                        block, ff.Effect(block).type, AxisName(h->axis), hr);
                h->rejectLogged[i] = true;
                return;
            }
            h->fxGuid[i] = guid;
            h->axisWorks = true;
            h->sent[i] = params;
        }
        else if (params != h->sent[i])
        {
            hr = fx->SetParameters(&desc.e, DIEP_TYPESPECIFICPARAMS | (h->running[i] ? DIEP_NORESTART : 0));
            h->traceHr[i] = hr;
            if (FAILED(hr))
            {
                if (retry && Lost(d, hr))
                    return;
            }
            else
                h->sent[i] = params;
        }
        if (!h->running[i])
        {
            hr = fx->Start(1, 0);
            if (FAILED(hr))
                h->traceHr[i] = hr;
            if (FAILED(hr) && retry && Lost(d, hr))
                return;
            h->running[i] = SUCCEEDED(hr);
        }
    }

    // The game's rumble as one or two sines (wheel_ff.h).
    void PlaySine(Dev& d, int k, uint32_t periodMs, float level)
    {
        Haptic& h = *d.haptic;
        DIPERIODIC p{};
        p.dwMagnitude = DWORD(std::lround(std::clamp(level, 0.0f, 1.0f) * 10000.0f));
        p.dwPeriod = periodMs * 1000;
        IDirectInputEffect*& fx = h.sine[k];
        if (!fx)
        {
            if (h.sineFailed || p.dwMagnitude == 0)
                return;
            EffectDesc desc(h.axis, &p, sizeof(p));
            const HRESULT hr = h.dev->CreateEffect(GUID_Sine, &desc.e, &fx, nullptr);
            if (FAILED(hr))
            {
                fx = nullptr;
                if (Lost(d, hr))
                    return;
                if (hr == DIERR_INVALIDPARAM && NextForceAxis(d))
                    return;
                h.sineFailed = true;
                Log("Wheel: \"%s\" has no room for a vibration (0x%08lX): the game's rumble is not played", d.info.name.c_str(), hr);
                return;
            }
            h.sineMagnitude[k] = p.dwMagnitude;
            h.axisWorks = true;
        }
        else if (p.dwMagnitude != h.sineMagnitude[k])
        {
            EffectDesc desc(h.axis, &p, sizeof(p));
            const HRESULT hr = fx->SetParameters(&desc.e, DIEP_TYPESPECIFICPARAMS | (h.sineRunning[k] ? DIEP_NORESTART : 0));
            if (FAILED(hr) && Lost(d, hr))
                return;
            h.sineMagnitude[k] = p.dwMagnitude;
        }
        if (p.dwMagnitude > 0 && !h.sineRunning[k])
            h.sineRunning[k] = SUCCEEDED(fx->Start(1, 0));
        else if (p.dwMagnitude == 0 && h.sineRunning[k])
        {
            fx->Stop();
            h.sineRunning[k] = false;
        }
    }

    void PlayRumble(Dev& d, float left, float right)
    {
        if (!OpenHaptic(d) || !d.haptic->dev)
            return;
        if (ParseRumbleStyle(cfg.rumbleStyle) == RumbleStyle::Fine)
        {
            const FineRumble f = FineRumbleOf(left, right, Strengths());
            PlaySine(d, 0, f.road.periodMs, f.road.level);
            PlaySine(d, 1, f.engine.periodMs, f.engine.level);
        }
        else
        {
            const RumbleWave w = ClassicRumble(left, right, Strengths());
            PlaySine(d, 2, w.periodMs, w.level);
        }
    }

    // ---- the launcher's effect test (System::FfEffectTest)

    std::atomic<bool> effectTestBusy{ false };

    static BOOL CALLBACK AllAxesCb(const DIDEVICEOBJECTINSTANCEW* o, void* ctx)
    {
        System::FfAxisView a;
        a.ofs = int(o->dwOfs);
        a.name = Utf8(o->tszName);
        a.actuator = (o->dwFlags & DIDOI_FFACTUATOR) != 0;
        static_cast<std::vector<System::FfAxisView>*>(ctx)->push_back(a);
        return DIENUM_CONTINUE;
    }
    static BOOL CALLBACK EffectsCb(const DIEFFECTINFOW* e, void* ctx)
    {
        static_cast<std::vector<std::string>*>(ctx)->push_back(Utf8(e->tszName));
        return DIENUM_CONTINUE;
    }

    // Under the lock: the wheel the test plays on (the first with force feedback, opened for it).
    Dev* TestWheel(std::string& error)
    {
        const auto wheels = FfWheels();
        if (wheels.empty())
        {
            error = "no wheel with force feedback (or force feedback is off in the settings)";
            return nullptr;
        }
        if (!OpenHaptic(*wheels[0]) || !wheels[0]->haptic->dev)
        {
            error = "the wheel could not be opened for force feedback (another program may hold it)";
            return nullptr;
        }
        return wheels[0];
    }

    System::FfTestView TestInfo()
    {
        System::FfTestView v;
        Dev* d = TestWheel(v.error);
        if (!d)
            return v;
        Haptic& h = *d->haptic;
        v.wheel = d->info.name;
        h.dev->EnumObjects(AllAxesCb, &v.axes, DIDFT_AXIS);
        h.dev->EnumEffects(EffectsCb, &v.effects, DIEFT_ALL);
        const Plan p = MakePlan(*d, true);
        const DWORD steer = p.steer.axis >= 0 && p.steer.axis < d->numAxes ? kAxisOffsets[d->field[p.steer.axis]] : DWORD(DIJOFS_X);
        for (auto& a : v.axes)
        {
            a.steer = DWORD(a.ofs) == steer;
            a.used = DWORD(a.ofs) == h.axis;
        }
        return v;
    }

    struct TestEffect
    {
        const char* name;
        const char* what;
        int kind; // 0 constant, 1 condition, 2 periodic (sine)
        const GUID* guid;
        LONG level;        // -10000..10000: constant: positive = to the right (as the game's force); else magnitude / coefficient
        DWORD periodMs;    // periodic only
        int ms;            // how long it plays
    };
    static const std::vector<TestEffect>& TestEffects()
    {
        static const std::vector<TestEffect> list = {
            { "steer-right", "steering force to the right, 50%", 0, &GUID_ConstantForce, 5000, 0, 700 },
            { "steer-left", "steering force to the left, 50%", 0, &GUID_ConstantForce, -5000, 0, 700 },
            { "spring", "centring spring, 60% (turn the wheel: it pulls back to the centre)", 1, &GUID_Spring, 6000, 0, 1500 },
            { "damper", "damper, 60% (turn the wheel: it feels heavy when moved fast)", 1, &GUID_Damper, 6000, 0, 1500 },
            { "friction", "friction, 60% (turn the wheel: it feels sticky)", 1, &GUID_Friction, 6000, 0, 1500 },
            { "inertia", "inertia, 60%", 1, &GUID_Inertia, 6000, 0, 1500 },
            { "rumble-road", "road / kerb vibration, 40 Hz, 40% (as the game's rumble, style fine)", 2, &GUID_Sine, 4000, 25, 1000 },
            { "rumble-engine", "engine vibration, 71 Hz, 40% (style fine)", 2, &GUID_Sine, 4000, 14, 1000 },
            { "rumble-classic", "impact vibration, 25 Hz, 60% (style classic)", 2, &GUID_Sine, 6000, 40, 1000 },
        };
        return list;
    }

    // Plays one effect on one axis; returns the result line. The game's own effects on that wheel are stopped first
    // and come back at their next update.
    std::string PlayTestEffect(const TestEffect& t, DWORD axis)
    {
        IDirectInputEffect* fx = nullptr;
        HRESULT hrCreate = E_FAIL, hrStart = E_FAIL;
        {
            std::lock_guard l(mutex);
            std::string error;
            Dev* d = TestWheel(error);
            if (!d)
                return error;
            Haptic& h = *d->haptic;
            for (uint32_t i = 0; i < kFfMaxBlocks; i++)
                if (h.fx[i] && h.running[i])
                    h.fx[i]->Stop(), h.running[i] = false;
            DICONSTANTFORCE cf{};
            DICONDITION cond{};
            DIPERIODIC per{};
            void* params = nullptr;
            DWORD size = 0;
            if (t.kind == 0)
            {
                // DirectInput's positive magnitude pulls left on one axis (ApplyBlock); the reverse setting flips it.
                cf.lMagnitude = (cfg.ffbReverse ? 1 : -1) * t.level;
                params = &cf, size = sizeof(cf);
            }
            else if (t.kind == 1)
            {
                cond.lPositiveCoefficient = cond.lNegativeCoefficient = t.level;
                cond.dwPositiveSaturation = cond.dwNegativeSaturation = DWORD(t.level);
                params = &cond, size = sizeof(cond);
            }
            else
            {
                per.dwMagnitude = DWORD(t.level);
                per.dwPeriod = t.periodMs * 1000;
                params = &per, size = sizeof(per);
            }
            EffectDesc desc(axis, params, size);
            hrCreate = h.dev->CreateEffect(*t.guid, &desc.e, &fx, nullptr);
            if (FAILED(hrCreate))
                fx = nullptr;
            else
                hrStart = fx->Start(1, 0);
        }
        char line[256];
        if (!fx)
        {
            snprintf(line, sizeof(line), "REJECTED: the wheel would not create it (0x%08lX%s)", hrCreate,
                     hrCreate == DIERR_INVALIDPARAM ? ", invalid parameters: not on this axis" : hrCreate == DIERR_DEVICEFULL ? ", device full" : "");
            return line;
        }
        Sleep(120);
        DWORD status = 0;
        HRESULT hrStatus;
        {
            std::lock_guard l(mutex);
            hrStatus = fx->GetEffectStatus(&status);
        }
        Sleep(DWORD(std::max(0, t.ms - 120)));
        {
            std::lock_guard l(mutex);
            fx->Stop();
            fx->Unload();
            fx->Release();
        }
        if (FAILED(hrStart))
            snprintf(line, sizeof(line), "created, but would not start (0x%08lX)", hrStart);
        else if (SUCCEEDED(hrStatus))
            snprintf(line, sizeof(line), "%s", (status & DIEGES_PLAYING) ? "ok: playing" : "created and started, but the wheel says it isn't playing");
        else
            snprintf(line, sizeof(line), "ok: started (the wheel didn't say whether it plays: 0x%08lX)", hrStatus);
        return line;
    }

    int SourceIndex(const Dev* d)
    {
        for (size_t i = 0; i < devs.size(); i++)
            if (devs[i].get() == d)
                return int(i);
        return -1;
    }
};

System& System::Get()
{
    static System s;
    return s;
}

System::System() : impl_(std::make_unique<Impl>()) {}

void System::Start(const Config& cfg)
{
    Impl& m = *impl_;
    {
        std::lock_guard l(m.mutex);
        m.cfg = cfg;
        if (m.started)
            return;
        m.started = true;
    }
    if (cfg.mode == "off")
        Log("Wheel: wheel_mode = off: racing wheels are not read");
    std::thread([&m] { m.Thread(); }).detach();
    std::unique_lock l(m.startMutex);
    m.startCv.wait_for(l, std::chrono::seconds(5), [&] { return m.firstScan; });
}

void System::SetConfig(const Config& cfg)
{
    std::lock_guard l(impl_->mutex);
    impl_->cfg = cfg;
    impl_->Recompute();
}

Config System::GetConfig()
{
    std::lock_guard l(impl_->mutex);
    return impl_->cfg;
}

int System::Wheels()
{
    std::lock_guard l(impl_->mutex);
    return int(impl_->order.size());
}

bool System::Read(int slot, Pad& out, bool gameRead, bool focused, Readout* readout)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    if (slot < 0 || slot >= int(m.order.size()))
        return false;
    Dev& w = *m.devs[m.order[slot]];
    WheelState& st = m.states[w.serial];
    out = Pad{};
    if (!focused)
    {
        // Out of focus: nothing pressed, and an H-pattern on lever moves asks for no gear (not neutral).
        if (st.titleCaps)
            out.rx = int16_t(m.cfg.shifter == "h" && !m.cfg.followSlot ? kGearNoRequest : kGearNeutral);
        return true;
    }
    m.Pump();
    out = m.Compute(w, st, slot == 0, gameRead, st.titleCaps || !gameRead, readout);
    return true;
}

bool System::Caps(int slot, int& topGear)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    if (slot < 0 || slot >= int(m.order.size()))
        return false;
    Dev& w = *m.devs[m.order[slot]];
    WheelState& st = m.states[w.serial];
    const Impl::Plan p = m.MakePlan(w, slot == 0);
    topGear = m.cfg.shifter == "h" ? TopGear(p.shifter) : 0;
    if (!st.titleCaps)
    {
        st.titleCaps = true;
        Log("Wheel: the game asked for the capabilities of \"%s\": an Xbox 360 wheel, %s steering%s", w.info.name.c_str(),
            m.cfg.steering900 ? "900 degree (full-range)" : "270 degree", topGear ? ", with an H-pattern shifter" : "");
        if (m.cfg.shifter == "h")
        {
            const ShifterMap& s = p.shifter;
            if (!topGear)
                Log("Wheel: wheel_shifter = h, but no gear buttons are known for the %s: bind them in the launcher",
                    p.shifterDev ? "shifter device" : "wheel");
            else
                Log("Wheel: H-pattern shifter on \"%s\", buttons r=%d 1=%d 2=%d 3=%d 4=%d 5=%d 6=%d 7=%d", p.shifterOn->info.name.c_str(),
                    s.gear[0], s.gear[1], s.gear[2], s.gear[3], s.gear[4], s.gear[5], s.gear[6], s.gear[7]);
        }
    }
    return true;
}

bool System::HasForceFeedback(int slot)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    return m.cfg.ffb && slot >= 0 && slot < int(m.order.size()) && m.devs[m.order[slot]]->ffb;
}

bool System::FfAvailable()
{
    std::lock_guard l(impl_->mutex);
    return !impl_->FfWheels().empty();
}

bool System::FfSetEffect(const FfEffect& effect)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    const auto wheels = m.FfWheels();
    if (wheels.empty() || !m.ff.Define(effect))
        return false;
    if (!m.ffLogged)
    {
        m.ffLogged = true;
        Log("Wheel: the game drives the force feedback (XInputdFF)");
    }
    m.ffInUse = true;
    if (m.cfg.ffbTrace || (getenv("FM3_FFB_TRACE") && *getenv("FM3_FFB_TRACE") && strcmp(getenv("FM3_FFB_TRACE"), "0")))
        m.StartTrace();
    if (effect.type == kFfConstant)
        m.fm2Updated = NowMs();
    if (m.Fm2())
        return m.StartFm2Thread(), true; // the FM2 playback plays every block every 2 ms
    for (Dev* d : wheels)
        m.ApplyBlock(*d, effect.block);
    return true;
}

void System::SetFocusCheck(bool on)
{
    std::lock_guard l(impl_->mutex);
    impl_->focusCheck = on;
}

bool System::FfOperate(uint32_t block, uint32_t op)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    const auto wheels = m.FfWheels();
    if (wheels.empty() || !m.ff.Operate(block, op))
        return false;
    if (m.Fm2())
        return true;
    for (Dev* d : wheels)
        m.ApplyBlock(*d, block);
    return true;
}

bool System::FfControl(uint32_t command)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    const auto wheels = m.FfWheels();
    if (wheels.empty())
        return false;
    m.ff.Control(command);
    if (m.Fm2())
        return true;
    for (Dev* d : wheels)
        for (uint32_t b = 1; b <= kFfMaxBlocks; b++)
            m.ApplyBlock(*d, b);
    return true;
}

bool System::FfSetGain(uint32_t gain)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    const auto wheels = m.FfWheels();
    if (wheels.empty())
        return false;
    m.ff.SetDeviceGain(gain);
    if (m.Fm2())
        return true;
    for (Dev* d : wheels)
        for (uint32_t b = 1; b <= kFfMaxBlocks; b++)
            m.ApplyBlock(*d, b);
    return true;
}

bool System::FfRumble(uint16_t leftMotor, uint16_t rightMotor)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    const auto wheels = m.FfWheels();
    if (wheels.empty())
        return false;
    m.rumbleRawLeft = leftMotor, m.rumbleRawRight = rightMotor;
    if (!m.cfg.rumble)
    {
        // The rumble is switched off (wheel_rumble = 0): whatever plays stops.
        for (Dev* d : wheels)
            if (d->haptic && d->haptic->dev)
                for (int k = 0; k < 3; k++)
                    m.PlaySine(*d, k, k == 1 ? kFineEnginePeriodMs : k == 0 ? kFineRoadPeriodMs : kClassicPeriodMs, 0.0f);
        return true;
    }
    m.rumble.Add(leftMotor / 65535.0f, rightMotor / 65535.0f);
    const double now = NowMs();
    // About 30 updates a second, each the average since the last; a stop goes out at once.
    if (now - m.rumbleLast < kRumbleUpdateMs && (leftMotor || rightMotor))
        return true;
    m.rumbleLast = now;
    float left, right;
    m.rumble.Take(left, right);
    if (!leftMotor && !rightMotor)
        left = right = 0.0f;
    for (Dev* d : wheels)
        m.PlayRumble(*d, left, right);
    return true;
}

void System::FfTest()
{
    // The steering force through the game's own path (block 16, a constant force at half the game's
    // range, with the player's strength and reverse setting): right for 0.7 s, then left.
    std::thread([this] {
        auto step = [&](int magnitude, bool play) {
            Impl& m = *impl_;
            std::lock_guard l(m.mutex);
            FfEffect e;
            e.block = kFfMaxBlocks;
            e.type = kFfConstant;
            e.gain = 255;
            e.magnitude = magnitude;
            m.ff.Define(e);
            m.ff.Operate(e.block, play ? 2 : kFfOpStop);
            m.ffInUse = true;
            m.fm2Updated = NowMs();
            const auto wheels = m.FfWheels();
            if (wheels.empty() && play)
                Log("Wheel: force feedback test: no wheel with force feedback (or wheel_ffb is off)");
            if (m.Fm2())
                return m.StartFm2Thread(); // plays it, with FM2's fade in
            for (Dev* d : wheels)
                m.ApplyBlock(*d, e.block);
        };
        Log("Wheel: force feedback test: right, then left (%s playback)", impl_->Fm2() ? "FM2 ReGPU" : "this port's");
        // Sent again every 50 ms, as the game does every frame (the FM2 playback fades a stale force out).
        for (int sign : { 1, -1 })
            for (int t = 0; t < 700; t += 50)
            {
                step(64 * sign, true);
                Sleep(50);
            }
        step(0, false);
        Log("Wheel: force feedback test done");
        // Only the launcher's probe runs this test: let the wheel go again (its own centring spring back).
        Sleep(300);
        {
            std::lock_guard l(impl_->mutex);
            impl_->ffInUse = false;
        }
        FfRelease();
    }).detach();
}

System::FfTestView System::FfTestInfo()
{
    std::lock_guard l(impl_->mutex);
    return impl_->TestInfo();
}

void System::FfRelease()
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    for (auto& d : m.devs)
        if (d->haptic)
        {
            d->haptic.reset();
            Log("Wheel: force feedback on \"%s\" released", d->info.name.c_str());
        }
}

const std::vector<std::string>& System::FfTestEffects()
{
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (const auto& t : Impl::TestEffects())
            v.push_back(t.name);
        return v;
    }();
    return names;
}

bool System::FfEffectTest(int axisOfs, const std::string& effect, const std::string& logPath)
{
    Impl& m = *impl_;
    if (m.effectTestBusy.exchange(true))
    {
        Log("Wheel: effect test: one is already running");
        return false;
    }
    std::thread([this, axisOfs, effect, logPath] {
        Impl& m = *impl_;
        FILE* f = logPath.empty() ? nullptr : fopen(logPath.c_str(), "a");
        auto out = [&](const std::string& s) {
            Log("Wheel: effect test: %s", s.c_str());
            if (f)
                fprintf(f, "%s\n", s.c_str()), fflush(f);
        };
        const FfTestView info = FfTestInfo();
        SYSTEMTIME st;
        GetLocalTime(&st);
        char head[160];
        snprintf(head, sizeof(head), "=== %04u-%02u-%02u %02u:%02u:%02u: %s on %s", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                 st.wSecond, effect.c_str(), axisOfs < 0 ? "every axis" : "one axis");
        out(head);
        if (!info.error.empty())
        {
            out(info.error);
            if (f)
                fclose(f);
            FfRelease();
            m.effectTestBusy = false;
            return;
        }
        {
            const Config c = GetConfig();
            out("wheel: " + info.wheel + (c.ffbReverse ? " (reverse steering force on)" : ""));
            std::string axes;
            for (const auto& a : info.axes)
                axes += (axes.empty() ? "" : "; ") + a.name + " (offset " + std::to_string(a.ofs) + (a.actuator ? ", force feedback actuator" : "") +
                        (a.steer ? ", steering" : "") + (a.used ? ", the game's force axis" : "") + ")";
            out("axes: " + (axes.empty() ? std::string("none listed") : axes));
            std::string fx;
            for (const auto& e : info.effects)
                fx += (fx.empty() ? "" : ", ") + e;
            out("effects the driver lists: " + (fx.empty() ? std::string("none") : fx));
            char set[200];
            snprintf(set, sizeof(set), "settings: %s playback, strength %d%%%s, rumble %s", c.ffbMode == "fm2" ? "FM2 ReGPU" : "this port's",
                     c.ffbMode == "fm2" ? c.fm2Strength : c.ffbStrength,
                     (c.ffbMode == "fm2" ? c.fm2Strength : c.ffbStrength) == 0 ? " (NO force in the game: raise Strength)" : "",
                     c.rumble ? "on" : "off (no kerbs, road or impacts in the game)");
            out(set);
            out("levels are fixed (not the strength settings); each effect plays about a second");
        }
        std::vector<FfAxisView> axes;
        for (const auto& a : info.axes)
            if (axisOfs < 0 ? (a.actuator || a.steer) : a.ofs == axisOfs)
                axes.push_back(a);
        if (axes.empty())
        {
            FfAxisView a;
            a.ofs = axisOfs < 0 ? int(DIJOFS_X) : axisOfs;
            a.name = "offset " + std::to_string(a.ofs);
            axes.push_back(a);
        }
        int ok = 0, total = 0;
        for (const auto& a : axes)
            for (const auto& t : Impl::TestEffects())
            {
                if (effect != "all" && effect != t.name)
                    continue;
                const std::string r = m.PlayTestEffect(t, DWORD(a.ofs));
                total++;
                ok += r.rfind("ok", 0) == 0;
                out(a.name + " | " + t.name + " (" + t.what + "): " + r);
                Sleep(250);
            }
        char done[96];
        snprintf(done, sizeof(done), "done: %d of %d played", ok, total);
        out(done);
        if (f)
            fclose(f);
        FfRelease(); // the probe lets the wheel go again between tests
        m.effectTestBusy = false;
    }).detach();
    return true;
}

void System::Snapshot(uint32_t& serial, std::vector<DeviceView>& devices, std::vector<RawView>& raw, PlanView& plan, Pad& pad,
                      Readout& readout)
{
    Impl& m = *impl_;
    std::lock_guard l(m.mutex);
    m.Pump();
    serial = m.listSerial;
    devices.clear();
    raw.clear();
    plan = PlanView{};
    pad = Pad{};
    readout = Readout{};
    for (size_t i = 0; i < m.devs.size(); i++)
    {
        const Dev& d = *m.devs[i];
        DeviceView v;
        v.name = d.info.name;
        v.guid = d.info.guid;
        v.vid = d.info.vid;
        v.pid = d.info.pid;
        v.buttons = d.numButtons;
        v.hats = d.numHats;
        v.axes = d.axisNames;
        v.ffb = d.ffb;
        v.driving = d.info.driving;
        v.wheelLike = m.WheelLike(d);
        v.profile = FindProfile(d.info.vid, d.info.pid) && d.numAxes > std::max({ kProfSteer, kProfThrottle, kProfBrake });
        v.rest = d.rest;
        v.role = RoleName(DetectAuxRole(d.info.vid, d.info.pid, d.info.name));
        if (const AuxModel* a = FindAuxModel(d.info.vid, d.info.pid)) v.model = a->name;
        else if (const ThrustmasterModel* t = FindThrustmaster(d.info.vid, d.info.pid)) v.model = t->name;
        else if (const Profile* p = FindProfile(d.info.vid, d.info.pid)) v.model = p->name;
        std::string use;
        auto add = [&](const std::string& u) { use += (use.empty() ? "" : "+") + u; };
        for (size_t k = 0; k < m.order.size(); k++)
            if (m.order[k] == int(i))
                add(k == 0 ? "wheel" : "wheel" + std::to_string(k + 1));
        if (!m.order.empty())
        {
            if (m.pick.pedals == int(i)) add("pedals");
            if (m.pick.shifter == int(i)) add("shifter");
            if (m.pick.handbrake == int(i)) add("handbrake");
        }
        v.use = use;
        devices.push_back(std::move(v));
        raw.push_back(d.raw);
    }
    if (m.order.empty())
        return;
    Dev& w = *m.devs[m.order[0]];
    WheelState& st = m.states[w.serial];
    const Impl::Plan p = m.MakePlan(w, true);
    auto src = [&](const Impl::Ax& x) { return Source{ x.dev && x.axis >= 0 && x.axis < x.dev->numAxes ? m.SourceIndex(x.dev) : -1, x.axis }; };
    plan.wheel = m.order[0];
    plan.pedals = m.SourceIndex(p.pedals);
    plan.shifter = m.SourceIndex(p.shifterDev);
    plan.handbrakeDev = m.SourceIndex(p.hbDev);
    plan.steer = src(p.steer);
    for (int k = 0; k < 3; k++)
        plan.pedal[k] = src(p.pedal[k]);
    plan.handbrake = src(p.handbrake);
    plan.combined = p.combined;
    plan.split = p.split;
    plan.steerLeft = src(p.steerLeft);
    plan.steerRight = src(p.steerRight);
    for (auto& [k, v] : p.buttons)
        plan.buttons.push_back({ k, Source{ v >= 0 && v < w.numButtons ? plan.wheel : -1, v } });
    const int shifterDev = m.SourceIndex(p.shifterOn);
    const char* names[] = { "r", "1", "2", "3", "4", "5", "6", "7" };
    for (int g = 0; g <= kMaxGear; g++)
        plan.gears.push_back({ names[g], Source{ p.shifter.gear[g] >= 0 ? shifterDev : -1, p.shifter.gear[g] } });
    plan.gears.push_back({ "up", Source{ p.shifter.up >= 0 ? shifterDev : -1, p.shifter.up } });
    plan.gears.push_back({ "down", Source{ p.shifter.down >= 0 ? shifterDev : -1, p.shifter.down } });
    // The probe is no game read: it shows what the game would get once it has read the capabilities.
    pad = m.Compute(w, st, true, false, true, &readout);
}

} // namespace wheel
