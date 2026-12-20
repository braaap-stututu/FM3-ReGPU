// Live camera stream (2026-11-23, renderer replacement stage A, the "live mirror": Godot\frame-ir\LIVE.md).
//
// FM3 hands each player view's camera to its presentation camera in sub_821E9B50 (r3 = the view; view + 4 = its
// camera director, see src/hooks/vr_camera.cpp for the director's fields). With FM3_LIVE set, every hand-off sends the
// director's camera as one UDP datagram, so an outside renderer (frame-ir's Godot viewer, world_view.gd --live) can draw
// the same view while ReGPU keeps drawing the game as usual. Nothing in the game changes.
//
//   FM3_LIVE=1 | <port> | <host>:<port>    (1 = 127.0.0.1:7342; empty or 0 = off; read twice a second, so
//                                            Fm3 "env FM3_LIVE 1" switches it on in a running game)
//
// Datagram (96 bytes, little-endian, version 1):
//   0  char[4]  "FM3C"
//   4  u32      version (1)
//   8  u32      sequence number (per hand-off, from 1)
//  12  u32      director (guest address: tells the player view from the rear-view mirror and other views)
//  16  f32[16]  view matrix as the game keeps it (+0xD0): world to camera, row vectors (p_cam = p_world * V),
//               left-handed, x right, y up, z forward
//  80  f32      vertical field of view, radians, whole angle (+0x110)
//  84  u32      the active camera's vtable (director +0x0C; e.g. 0x8200206C = the in-car view CCamDriver)
//  88  f64      host time, seconds (QueryPerformanceCounter)
//
// Cars (2026-11-23): one datagram per car the main view draws, per drawn frame (src/hooks/mirror.cpp's sub_828329C8
// hook calls LiveCarDrawn), 96 bytes, little-endian, version 1:
//   0  char[4]  "FM3K"
//   4  u32      version (1)
//   8  u32      sequence number
//  12  u32      car object (guest address; one per car for the race)
//  16  f32[16]  the car body's world matrix (car object +0x10): rows = the car's axes in the world, row 3 = position
//  80  u32[2]   (0)
//  88  f64      host time, seconds
// Right after each car datagram, its wheels ("FM3W", 280 bytes): magic, version 1, seq (the car datagram's), car,
// f32[4][16] the four wheels' world matrices as drawn (car object +0x190 + 0x40 k: spin and steering included), f64 time.
//
// The player's engine and controls ("FM3E", 40 bytes, from the car loop at most every 4 ms): magic, version 3, u32 the
// player's car-physics object, f32 engine speed (rpm), f32 redline (rpm), f32 player 1's steering input (-1..1), u32
// the racing wheel's lock in degrees (0 = no wheel), f32 player 1's brake input (0..1), f64 time (2026-11-24: the
// cockpit tach and steering wheel, the player's brake lights).
//
// The drawn camera ("FM3V", the camera datagram's layout; director = the render object): the view matrix the frame
// with those cars is drawn with (render object +0x0), sent from the car loop whenever it changes. A viewer should take
// its camera from these when they come: "FM3C" (the hand-off) runs ahead of the drawn frame and so of the cars.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "hooks/data_out.h"
#include "hooks/live_camera.h"
#include "kernel/imports.h"
#include <regpu/regpu.h>

#include "log.h"
#include "settings.h"

namespace
{
constexpr uint32_t kDirectorView = 0xD0, kDirectorFov = 0x110, kDirectorActive = 0x0C;

uint32_t Load32(const uint8_t* base, uint32_t a)
{
    uint32_t v;
    memcpy(&v, base + a, 4);
    return _byteswap_ulong(v);
}

#pragma pack(push, 1)
struct Packet
{
    char magic[4];
    uint32_t version;
    uint32_t seq;
    uint32_t director;
    float view[16];
    float fov;
    uint32_t cameraVtable;
    double time;
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 96, "live camera packet layout");

// The car object (sub_828329C8's r4 from the main view's car loop, call site 0x82837F0C) keeps its body's world
// matrix at +0x10 (found 2026-11-23 with FM3_LIVE_CAR_SCAN on the frozen grid): 4x4 floats, rows = the car's axes in
// the world, row 3 = its position (p_world = p_car * M, row vectors). +0x50 holds the same (the previous step's), and
// +0x90.. the four wheels (placed, then spun/steered copies).
constexpr uint32_t kCarBody = 0x10;
// The four wheels as drawn, spin and steering included (same scan): +0x190, +0x1D0, +0x210, +0x250 (+0x90.. hold them
// placed without the spin, +0x290.. again without it).
constexpr uint32_t kCarWheels = 0x190;
#pragma pack(push, 1)
struct WheelPacket
{
    char magic[4]; // "FM3W"
    uint32_t version; // 1
    uint32_t seq;
    uint32_t car;
    float wheel[4][16];
    double time;
};
#pragma pack(pop)
static_assert(sizeof(WheelPacket) == 280, "live wheel packet layout");
#pragma pack(push, 1)
struct CarPacket
{
    char magic[4]; // "FM3K"
    uint32_t version; // 1
    uint32_t seq;
    uint32_t car; // the car object's guest address (stable for the race)
    float body[16];
    float rotAge; // (version 2, the tick stream with FM3_LIVE_PHYSPOS: the rows' moment minus the position's, s; <= 0)
    uint32_t reserved;
    double time;
};
#pragma pack(pop)
static_assert(sizeof(CarPacket) == 96, "live car packet layout");

struct Target
{
    bool on = false;
    sockaddr_in addr = {};
};

// FM3_LIVE, re-read every 500 ms (a live switch).
const Target& CurrentTarget()
{
    static Target target;
    static char last[128] = "\x01";
    static ULONGLONG lastRead = 0;
    const ULONGLONG now = GetTickCount64();
    if (lastRead && now - lastRead < 500)
        return target;
    lastRead = now;
    char buf[128] = {};
    if (!GetEnvironmentVariableA("FM3_LIVE", buf, sizeof(buf)))
    {
        // (no FM3_LIVE in the environment: settings.ini live=<1 | host:port>, or stage_b=1, which needs the stream:
        // stage_b.cpp, 2026-11-27)
        static const std::string fromSettings = [] {
            const std::string l = GetSettings().Extra("live");
            return !l.empty() && l != "0" ? l : GetSettings().Extra("stage_b") == "1" ? std::string("1") : std::string();
        }();
        strncpy_s(buf, fromSettings.c_str(), sizeof(buf) - 1);
    }
    if (strcmp(buf, last) == 0)
        return target;
    strcpy_s(last, buf);
    target = {};
    if (!buf[0] || strcmp(buf, "0") == 0)
    {
        Log("live: camera stream off");
        return target;
    }
    char host[96] = "127.0.0.1";
    int port = 7342;
    if (const char* colon = strchr(buf, ':'))
    {
        const size_t n = size_t(colon - buf);
        if (n > 0 && n < sizeof(host))
        {
            memcpy(host, buf, n);
            host[n] = 0;
        }
        port = atoi(colon + 1);
    }
    else if (strcmp(buf, "1") != 0)
        port = atoi(buf);
    target.addr.sin_family = AF_INET;
    target.addr.sin_port = htons(uint16_t(port));
    if (port <= 0 || port > 65535 || inet_pton(AF_INET, host, &target.addr.sin_addr) != 1)
    {
        Log("live: FM3_LIVE=%s not understood (1, <port> or <ipv4>:<port>): camera stream off", buf);
        return target = {};
    }
    target.on = true;
    Log("live: camera stream to %s:%d (frame-ir world_view.gd --live %d)", host, port, port);
    return target;
}

SOCKET Socket()
{
    static SOCKET s = [] {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            return INVALID_SOCKET;
        SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (u != INVALID_SOCKET)
        {
            u_long nonBlocking = 1;
            ioctlsocket(u, FIONBIO, &nonBlocking);
            int sndbuf = 1 << 20; // (1 MB: the damage tables are 8 KB packets; with the default buffer bursts were dropped)
            setsockopt(u, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&sndbuf), int(sizeof(sndbuf)));
        }
        return u;
    }();
    return s;
}

double Seconds()
{
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / double(freq.QuadPart);
}
} // namespace

// Diagnostic (FM3_LIVE_CAR_SCAN=1): candidate world matrices in a car object and one level of the objects it points to:
// three orthonormal rows of 4 floats (16-byte stride) followed by a translation row within the track's range.
static void ScanForMatrices(const uint8_t* base, uint32_t obj, uint32_t span, const char* what, uint32_t car, int depth)
{
    auto f = [&](uint32_t a) {
        const uint32_t b = Load32(base, a);
        float v;
        memcpy(&v, &b, 4);
        return v;
    };
    for (uint32_t o = 0; o + 64 <= span; o += 4)
    {
        const uint32_t a = obj + o;
        float r[3][3], t[3];
        bool ok = true;
        for (int i = 0; i < 3 && ok; i++)
        {
            for (int j = 0; j < 3; j++)
                r[i][j] = f(a + i * 16 + j * 4);
            const float n = r[i][0] * r[i][0] + r[i][1] * r[i][1] + r[i][2] * r[i][2];
            ok = std::isfinite(n) && fabsf(n - 1.0f) < 0.01f;
        }
        if (!ok)
            continue;
        const float d01 = r[0][0] * r[1][0] + r[0][1] * r[1][1] + r[0][2] * r[1][2];
        const float d02 = r[0][0] * r[2][0] + r[0][1] * r[2][1] + r[0][2] * r[2][2];
        const float d12 = r[1][0] * r[2][0] + r[1][1] * r[2][1] + r[1][2] * r[2][2];
        if (fabsf(d01) > 0.01f || fabsf(d02) > 0.01f || fabsf(d12) > 0.01f)
            continue;
        for (int j = 0; j < 3; j++)
            t[j] = f(a + 48 + j * 4);
        if (!(std::isfinite(t[0]) && std::isfinite(t[1]) && std::isfinite(t[2])) || fabsf(t[0]) + fabsf(t[2]) < 1.0f ||
            fabsf(t[0]) > 5000 || fabsf(t[1]) > 5000 || fabsf(t[2]) > 5000)
            continue;
        Log("live: car %08X %s+0x%X: rows (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f) translation (%.3f %.3f %.3f)", car,
            what, o, r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2], r[2][0], r[2][1], r[2][2], t[0], t[1], t[2]);
    }
    if (depth == 0)
        return;
    // One level down: pointers into guest heap memory.
    for (uint32_t o = 0; o + 4 <= span; o += 4)
    {
        const uint32_t p = Load32(base, obj + o);
        if (p >= 0x40000000 && p < 0x50000000 && p != obj)
        {
            char name[48];
            snprintf(name, sizeof(name), "[+0x%X]", o);
            ScanForMatrices(base, p, 0x400, name, car, 0);
        }
    }
}

static std::atomic<uint32_t> g_lastDirector{ 0 };
static std::atomic<uint32_t> g_tickDirector{ 0 }; // (FM3_LIVE_TICK: the main view's director, the first handed off in a race)
static uint32_t g_tickPhysMoves = 0; // (FM3_LIVE_TICK's diagnostic: logic steps on which the player's physics position moved)

// The player's engine (2026-11-24, for the cockpit tach): the car-physics object's engine speed at +324 and redline at
// +452, both rad/s (FH1R's ICarDynamics has the same two offsets). Found through the getters that turn them into rpm
// (x 60/2pi, the constant at 0x82000BEC): sub_821ED218 = redline (+452), called virtually; the call returning to
// 0x821F2044 is made for the player's car (the HUD), so its r3 is the player's physics object. Checked on the CR-X:
// idle 848 rpm, ~5,665 at half throttle with the clutch in (HUD tach ~5,700), redline 9,500. Sent as "FM3E".
static std::atomic<uint32_t> g_playerPhysics{ 0 };
// Player 1's steering input as the game reads it (-1..1, src/kernel/imports_xam.cpp ReadPad) and, on a wheel, the
// configured lock (wheel_lock, degrees of wheel travel for full steering; 0 = no wheel): the viewer's steering wheel.
static std::atomic<float> g_steer{ 0.0f };
static std::atomic<uint32_t> g_steerLock{ 0 };
static std::atomic<float> g_brake{ 0.0f };

void LiveSteerInput(float steer, uint32_t lockDegrees, float brake)
{
    g_steer.store(steer, std::memory_order_relaxed);
    g_steerLock.store(lockDegrees, std::memory_order_relaxed);
    g_brake.store(brake, std::memory_order_relaxed);
}
constexpr uint32_t kEngineSpeed = 324, kEngineRedline = 452;

void LivePlayerPhysics(uint32_t physics)
{
    if (physics && g_playerPhysics.exchange(physics) != physics)
        Log("live: player car physics %08X", physics);
}

#pragma pack(push, 1)
struct EnginePacket
{
    char magic[4]; // "FM3E"
    uint32_t version; // 2
    uint32_t physics; // the player's car-physics object (guest address)
    float rpm; // engine speed, rpm
    float redline; // rpm
    float steer; // player 1's steering input, -1 (full left) .. 1
    uint32_t lock; // degrees of wheel travel for full steering on a racing wheel (wheel_lock); 0 = no wheel
    float brake; // player 1's brake input, 0..1 (v3; the player's brake lights)
    double time;
    // v4 (2026-11-25): the car's own controls and gear from its physics object, found by dumping it while the race AI
    // drove the player's car (frame-ir tools/research/camrec.ps1): +3408 throttle 0..1, +3412 brake 0..1 (the same block
    // repeats at +2744 / +2780: this one changes first), +3416 steering, byte +1937 the gear (1 = first), +2672 clutch.
    // (FH1's ICarDynamics keeps the controls at +3904; FM3's engine speed +324 and redline +452 match FH1's.)
    float throttle;
    float carBrake;
    uint32_t gear;
    float clutch;
    // v5 (2026-11-25): the car's speed, m/s (+2792: matches the speed from its positions within 3%), and the four
    // wheels' speeds, m/s (+4164 + 1040 * i: four blocks of 1040 bytes that track the car's speed. In each block, 284 bytes
    // after the speed: the wheel's position in the car (x, y, z): on the CR-X wheels 0, 1 at z +0.874 (front: the
    // front-heavy car's centre of mass is nearer them), 2, 3 at -1.426 (wheelbase 2.30 m = the CR-X's), x -0.731 /
    // +0.731 / +0.725 / -0.725 (0 and 3 on one side); +108 radius 0.295).
    float speed;
    float wheelSpeed[4];
    // v6 (2026-11-25): the tyres' temperatures, deg C, FL FR RR RL (the wheels' order: wheel 0 at x -0.731 z +0.874 =
    // front left). Each wheel has three zones in deg F at +3492 + 1040 * i (4164 + 1040 * i - 672); their mean is what
    // the game's own telemetry page ("TIRES, MISC.") shows: 53.99 / 52.94 / 49.08 / 49.48 against 54.0 / 52.9 / 49.1 /
    // 49.5 on the same frame.
    float tyreTemp[4];
    // v7 (2026-11-25): the suspension's position, m, FL FR RR RL (+3440 + 1040 * i; around -0.15 at rest): the game's
    // telemetry page ("SUSPENSION") shows its travel from rest in cm, (value - rest) x 100 (8 samples per wheel: slope
    // 0.0095-0.0103 m per cm, correlation 0.85-0.99 with the shot ~0.2 s from the read).
    float suspension[4];
    // v8 (2026-11-25): the car's acceleration in its own frame, m/s2: x right, y up, z forward (the physics object's world
    // acceleration +2512 turned into the car body's axes; src/hooks/data_out.cpp). 0 until the player's car is drawn.
    float accel[3];
    // v9 (2026-11-27, for the Godot viewer's HUD; found with the debug server's findf / findhex against the game's own
    // HUD on frozen frames, frame-ir tools/research/raceclock.ps1): the race clock, s (physics object +2772: equals the
    // HUD's race time to the millisecond); the race position, 1-based (+280 from where the player's race participant
    // object holds its pointer to the physics object: 8 -> 7 -> 6 -> 5 -> 4 with the HUD); the participant's track
    // segment (+92 from the same place: rises along the lap and drops back at the start / finish line: the viewer counts
    // laps from it). 0 / 0 when the participant has not been found (it is found by a scan of the guest heap once per
    // physics object: the pointer to it whose word 500 bytes before is the participant class's 0x8286B06C).
    float raceClock;
    uint32_t place;
    uint32_t segment;
    // v10 (2026-12-05, frame-ir tools/research/racestart.ps1): the HUD's race time, s (physics object +2776: 4.2167 /
    // 11.9843 against the HUD's 00:04.217 / 00:11.984 on two frozen frames). On the full route (the pre-race menu,
    // then the race) +2772 runs on from the race's load (there it was 81.419 s ahead), so the viewer's HUD takes this.
    float raceTime;
    // v11 (2026-12-13): what the cockpit's gauges run over (the call at 821F93D8, virtual 136: value, min, max per gauge; a
    // gauge without TickMarks is (value - min) / (max - min), 8258EAC0): the top speed, m/s (821EE0A0), the fuel and its
    // capacity (+376 / +1912), the boost and its highest, psi over the air's (821EC288, 827448B0; 0 = no turbo or blower).
    // The tacho's maximum is the redline.
    float topSpeed;
    float fuel, fuelMax;
    float boost, boostMax;
};
#pragma pack(pop)
static_assert(sizeof(EnginePacket) == 156, "live engine packet layout");

// The player's race participant: the guest address holding its pointer to the physics object (see EnginePacket v9).
static uint32_t FindParticipant(const uint8_t* base, uint32_t phys)
{
    const uint32_t want = __builtin_bswap32(phys);
    for (uint64_t a = 0x40000000; a < 0x50000000ull;)
    {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(base + a, &mi, sizeof(mi)))
            break;
        const uint64_t start = uint64_t(static_cast<const uint8_t*>(mi.BaseAddress) - base), end = start + mi.RegionSize;
        if (mi.State == MEM_COMMIT && (mi.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_EXECUTE_READWRITE)) &&
            !(mi.Protect & PAGE_GUARD))
        {
            const uint32_t* p = reinterpret_cast<const uint32_t*>(base + start);
            for (uint64_t i = 125; i < (end - start) / 4; i++)
                if (p[i] == want && p[i - 125] == __builtin_bswap32(0x8286B06Cu))
                    return uint32_t(start + i * 4);
        }
        a = end;
    }
    return 0;
}
constexpr uint32_t kThrottle = 3408, kCarBrake = 3412, kSteering = 3416, kGear = 1937, kClutch = 2672;

// Every race participant's physics object (2026-11-27, for each car's brake lights: the viewer guessed the AI cars'
// from their deceleration, which lit them when a car only lifted off): the participants are found as FindParticipant
// finds the player's (the word 500 bytes before the pointer is the class's 0x8286B06C), keeping the pointers to objects
// with the player's physics vtable.
static int FindAllPhysics(const uint8_t* base, uint32_t vtable, uint32_t out[16])
{
    int n = 0;
    for (uint64_t a = 0x40000000; a < 0x50000000ull && n < 16;)
    {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(base + a, &mi, sizeof(mi)))
            break;
        const uint64_t start = uint64_t(static_cast<const uint8_t*>(mi.BaseAddress) - base), end = start + mi.RegionSize;
        if (mi.State == MEM_COMMIT && (mi.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_EXECUTE_READWRITE)) &&
            !(mi.Protect & PAGE_GUARD))
        {
            const uint32_t* p = reinterpret_cast<const uint32_t*>(base + start);
            for (uint64_t i = 125; i < (end - start) / 4 && n < 16; i++)
                if (p[i - 125] == __builtin_bswap32(0x8286B06Cu))
                {
                    const uint32_t phys = __builtin_bswap32(p[i]);
                    if (phys < 0x40000000 || phys >= 0x7FFFF000 || Load32(const_cast<uint8_t*>(base), phys) != vtable)
                        continue;
                    bool dup = false;
                    for (int k = 0; k < n; k++)
                        dup = dup || out[k] == phys;
                    if (!dup)
                        out[n++] = phys;
                }
        }
        a = end;
    }
    return n;
}
constexpr uint32_t kSpeed = 2792, kWheelSpeed = 4164, kWheelStride = 1040, kTyreTemp = 3492, kSuspension = 3440;

// The car object's shader settings list (a pointer to "Game:\Media\Cars\ShaderSettings\Normal.xml;...;
// Game:\Media\Cars\<CAR>\ColorShaderSettings<n>.xml"; found 2026-11-24 by searching the car objects for pointers to
// the cars' names): the car's identity and colour for "FM3N".
constexpr uint32_t kCarSettingsList = 0xC44;
#pragma pack(push, 1)
struct NamePacket
{
    char magic[4]; // "FM3N"
    uint32_t version; // 1
    uint32_t car; // the car object
    uint32_t color; // Combo_Colors Sequence (1-based) of the car's colour
    uint32_t metallic; // 1: Metallic.xml paint settings
    char name[44]; // media name, e.g. HON_CRXsi_91
    double time;
    char driver[32]; // v2: the driver's name as the HUD's name tags show it (e.g. K.Kato; the player's profile name)
};
#pragma pack(pop)
static_assert(sizeof(NamePacket) == 104, "live name packet layout");

// The car's driver name (2026-11-30, found by searching memory for AIPlayers last names on the frozen grid): a
// wide string object at car +0x1350, UTF-16BE: the text inline when its capacity (+0x1364) is 7 or less, else a
// pointer to it at +0x1350; the length at +0x1360. Copied as ASCII ('?' for anything else).
constexpr uint32_t kDriverName = 0x1350;
static void DriverName(const uint8_t* base, uint32_t car, char* out, size_t size)
{
    out[0] = 0;
    const uint32_t len = Load32(base, car + kDriverName + 0x10), cap = Load32(base, car + kDriverName + 0x14);
    if (len == 0 || len >= size || cap < len || cap > 4096)
        return;
    uint32_t text = car + kDriverName;
    if (cap > 7)
    {
        text = Load32(base, car + kDriverName);
        if (text < 0x40000000 || text >= 0x80000000)
            return;
    }
    for (uint32_t i = 0; i < len; i++)
    {
        const uint16_t c = uint16_t((base[text + 2 * i] << 8) | base[text + 2 * i + 1]);
        out[i] = c >= 0x20 && c < 0x7F ? char(c) : '?';
    }
    out[len] = 0;
}

// Diagnostic (FM3_LIVE_CAM_SCAN=1): where the car loop's arguments hold a copy of the camera: any 3x3 (16-byte stride)
// within 0.02 of the director's current view rotation, plus the translation row next to it, every 2 s.
static void ScanForCamera(const uint8_t* base, const uint32_t args[7])
{
    static ULONGLONG next = 0;
    if (GetTickCount64() < next)
        return;
    next = GetTickCount64() + 2000;
    const uint32_t director = g_lastDirector.load();
    if (!director)
        return;
    auto f = [&](uint32_t a) {
        const uint32_t b = Load32(base, a);
        float v;
        memcpy(&v, &b, 4);
        return v;
    };
    float dv[16];
    for (int i = 0; i < 16; i++)
        dv[i] = f(director + kDirectorView + i * 4);
    Log("live: camscan director view row 3 (%.3f %.3f %.3f) rot (%.3f %.3f %.3f)", dv[12], dv[13], dv[14], dv[0], dv[1], dv[2]);
    static const char* names[7] = { "r3", "r5", "r6", "r7", "r8", "r9", "r10" };
    for (int k = 0; k < 7; k++)
    {
        const uint32_t obj = args[k];
        if (obj < 0x40000000 || obj >= 0x80000000)
            continue;
        for (uint32_t o = 0; o + 64 <= 0x1000; o += 4)
        {
            float m[12];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    m[i * 3 + j] = f(obj + o + i * 16 + j * 4);
            float err = 0;
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    err = std::fmax(err, fabsf(m[i * 3 + j] - dv[i * 4 + j]));
            if (!(err < 0.02f))
                continue;
            Log("live: camscan %s(%08X)+0x%X: rot err %.4f, row 3 (%.3f %.3f %.3f)", names[k], obj, o, err, f(obj + o + 48),
                f(obj + o + 52), f(obj + o + 56));
        }
    }
}

// FM3_LIVE_TICK=1 (2026-12-06, the viewer's motion decoupled from the game's frame rate): the frame's camera ("FM3V")
// and every known car ("FM3K" / "FM3W") come from the logic thread, at the main view's camera hand-off (360 a second),
// instead of the drawn frame; the drawn frame then sends neither. So the game's own drawing can run at a low cap (stage
// B's race cap) while the viewer still gets every logic step. Read four times a second (the viewer flips it in-process
// for a same-boot A/B).
static bool LiveTick()
{
    static std::atomic<ULONGLONG> next{ 0 };
    static std::atomic<bool> on{ true };
    const ULONGLONG now = GetTickCount64();
    if (now >= next.load(std::memory_order_relaxed))
    {
        next.store(now + 250, std::memory_order_relaxed);
        char v[8] = {};
        // (2026-12-16: on by default, with the cars' physics positions (FM3_LIVE_PHYSPOS): FM3_LIVE_TICK=0 the drawn frames as before)
        on.store(!(GetEnvironmentVariableA("FM3_LIVE_TICK", v, sizeof(v)) && v[0] == '0'), std::memory_order_relaxed);
    }
    return on.load(std::memory_order_relaxed);
}

// (2026-12-16) The tick stream only while the player's physics clock (+2704, 1 s a second in a race) moves: paused, before the
// start, in the menus and replays the drawn frames as before. Paused, the logic thread's camera went on moving (the viewer showed
// another place behind the pause menu than the 60 Hz path's in-car view).
static std::atomic<ULONGLONG> g_physMovedMs{ 0 };
static void NotePhysClock(uint8_t* base)
{
    static uint32_t last = 0;
    const uint32_t ph = g_playerPhysics.load();
    if (ph < 0x40000000 || ph >= 0x80000000)
        return;
    const uint32_t c = Load32(base, ph + 2704);
    if (c != last)
    {
        last = c;
        g_physMovedMs.store(GetTickCount64(), std::memory_order_relaxed);
    }
}
static bool LiveTickActive()
{
    return LiveTick() && GetTickCount64() - g_physMovedMs.load(std::memory_order_relaxed) < 100;
}

// The frame's drawn camera ("FM3V") from a main-view render object, when it changed (2026-11-27: shared by the car
// draws and the main view's set-up, LiveMainViewSetUp).
bool SendDrawnView(uint8_t* base, SOCKET s, const Target& target, uint32_t view, double time)
{
        static float last[16] = {};
        Packet v = {};
        memcpy(v.magic, "FM3V", 4);
        v.version = 1;
        for (int i = 0; i < 16; i++)
        {
            const uint32_t bits = Load32(base, view + i * 4);
            memcpy(&v.view[i], &bits, 4);
        }
        if (memcmp(v.view, last, sizeof(last)) == 0)
            return false; // (the same frame)
        {
            memcpy(last, v.view, sizeof(last));
            static uint32_t vseq = 0;
            v.seq = ++vseq;
            v.director = view;
            if (const uint32_t director = g_lastDirector.load())
            {
                const uint32_t fovBits = Load32(base, director + kDirectorFov);
                memcpy(&v.fov, &fovBits, 4);
                const uint32_t camera = Load32(base, director + kDirectorActive);
                v.cameraVtable = camera ? Load32(base, camera) : 0;
            }
            v.time = time;
            sendto(s, reinterpret_cast<const char*>(&v), int(sizeof(v)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
                   int(sizeof(target.addr)));
        }
    return true;
}

// The player's telemetry ("FM3E", at most every 4 ms).
void SendEngine(uint8_t* base, SOCKET s, const Target& target, double time)
{
    if (const uint32_t phys = g_playerPhysics.load(); phys >= 0x40000000 && phys < 0x80000000)
    {
        static double lastSent = 0;
        if (time - lastSent >= 0.004)
        {
            lastSent = time;
            EnginePacket e = {};
            memcpy(e.magic, "FM3E", 4);
            e.version = 8;
            e.physics = phys;
            e.steer = g_steer.load(std::memory_order_relaxed);
            e.lock = g_steerLock.load(std::memory_order_relaxed);
            e.brake = g_brake.load(std::memory_order_relaxed);
            auto f = [&](uint32_t a) {
                const uint32_t b = Load32(base, a);
                float v;
                memcpy(&v, &b, 4);
                return v;
            };
            constexpr float kRpm = 9.5492966f; // 60 / 2pi
            e.rpm = f(phys + kEngineSpeed) * kRpm;
            e.redline = f(phys + kEngineRedline) * kRpm;
            e.throttle = f(phys + kThrottle);
            e.carBrake = f(phys + kCarBrake);
            e.gear = base[phys + kGear];
            e.clutch = f(phys + kClutch);
            e.speed = f(phys + kSpeed);
            for (int i = 0; i < 4; i++)
            {
                e.wheelSpeed[i] = f(phys + kWheelSpeed + kWheelStride * i);
                const uint32_t t = phys + kTyreTemp + kWheelStride * i;
                e.tyreTemp[i] = ((f(t) + f(t + 4) + f(t + 8)) / 3.0f - 32.0f) / 1.8f;
                e.suspension[i] = f(phys + kSuspension + kWheelStride * i);
            }
            DataOutPlayerAccel(e.accel);
            // v9: race clock, place and track segment (the participant re-found when the physics object changes, or
            // when its pointer no longer reads back, at most every 2 s)
            e.version = 10;
            e.raceClock = f(phys + 2772);
            e.raceTime = f(phys + 2776);
            static uint32_t part = 0, partPhys = 0;
            static double lastScan = -10.0;
            if ((partPhys != phys || part == 0 || Load32(base, part) != phys) && time - lastScan >= 2.0)
            {
                lastScan = time;
                partPhys = phys;
                part = FindParticipant(base, phys);
                Log("live: player race participant %08X (physics %08X)", part, phys);
            }
            if (part && Load32(base, part) == phys)
            {
                e.place = Load32(base, part + 280);
                e.segment = Load32(base, part + 92);
            }
            // v11: the gauges' ranges
            e.version = 11;
            {
                const float drag = f(phys + 3232) + f(phys + 3184) + f(phys + 3136);
                const float power = drag > 0.0f ? std::cbrt(f(phys + 2332) * f(phys + 1716) / drag) : 0.0f;
                const uint32_t tyre = Load32(base, phys + 2212), gears = Load32(base, phys + 1964);
                e.topSpeed = power;
                if (base[phys + 1960] == 0 && gears < 16 && tyre >= 0x40000000)
                {
                    const float ratio = f(phys + (gears + 163) * 12) * f(phys + 2168);
                    if (ratio > 0.0f)
                        e.topSpeed = std::min(power, f(phys + 1688) / ratio * f(tyre + 832));
                }
                e.fuel = f(phys + 376);
                e.fuelMax = f(phys + 1912);
                // (the pressure at an engine speed: between two speeds' shares of the turbo's or the blower's pressure)
                constexpr float kAir = 14.7f;
                auto psi = [&](uint32_t pressure, uint32_t block, float speed) {
                    const float p = f(pressure);
                    if (p <= kAir)
                        return p;
                    const float a = f(block + 4), c = f(block), lo = std::min(a, c), hi = std::max(a, c);
                    const float y0 = f(block + 8) * (p - kAir) + kAir, y1 = f(block + 12) * (p - kAir) + kAir;
                    return speed <= lo ? y0 : speed >= hi ? y1 : y0 + (y1 - y0) * (speed - lo) / (hi - lo);
                };
                const bool turbo = Load32(base, phys + 1808) != 0, blower = Load32(base, phys + 1856) != 0;
                if (turbo || blower)
                {
                    const uint32_t block = phys + (turbo ? 1840 : 1884);
                    e.boost = psi(phys + (turbo ? 364 : 372), block, f(phys + 324)) - kAir;
                    e.boostMax = psi(phys + (turbo ? 1836 : 1880), block, f(phys + 1688)) - kAir;
                }
            }
            e.time = time;
            sendto(s, reinterpret_cast<const char*>(&e), int(sizeof(e)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
                   int(sizeof(target.addr)));
        }
    }
}

// A car's body ("FM3K", built by the caller) and wheels ("FM3W").
void SendCar(uint8_t* base, SOCKET s, const Target& target, const CarPacket& p)
{
    const uint32_t car = p.car;
    sendto(s, reinterpret_cast<const char*>(&p), int(sizeof(p)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
           int(sizeof(target.addr)));
    {
        WheelPacket w = {};
        memcpy(w.magic, "FM3W", 4);
        w.version = 1;
        w.seq = p.seq;
        w.car = car;
        for (int k = 0; k < 4; k++)
            for (int i = 0; i < 16; i++)
            {
                const uint32_t bits = Load32(base, car + kCarWheels + k * 0x40 + i * 4);
                memcpy(&w.wheel[k][i], &bits, 4);
            }
        w.time = p.time;
        sendto(s, reinterpret_cast<const char*>(&w), int(sizeof(w)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
               int(sizeof(target.addr)));
    }
}

// Every car the main view has drawn in this race (2026-11-27). The game streams a car only when its main view draws it,
// so in the cockpit view the player's own car (drawn there by another path) dropped out of the stream: the viewer kept it
// where it was last seen and took the car ahead, now the nearest to the camera, for the player's (its body hidden: "the
// back half cut away"). LiveMainViewSetUp now sends every known car each frame, drawn or not; a car whose body matrix
// stops being a rotation and a position is forgotten, and the list is cleared when the renderer's scenario changes.
namespace
{
uint32_t g_known[16] = {};
uint32_t g_carTable[16] = {}; // (per known car: its damage table's physical address, 0 = not mapped: DamageFrame)
uint32_t g_knownPhys[16] = {}; // (each known car's physics object, 0 = not matched: MapPhysics)
uint32_t g_mainViews[4] = {}; // render objects the main view's car draws use (args[6] at 82837F0C)
bool CarMatrixOk(uint8_t* base, uint32_t car)
{
    float m[16];
    for (int i = 0; i < 16; i++)
    {
        const uint32_t b = Load32(base, car + kCarBody + i * 4);
        memcpy(&m[i], &b, 4);
    }
    for (int r = 0; r < 3; r++)
    {
        const float l = m[r * 4] * m[r * 4] + m[r * 4 + 1] * m[r * 4 + 1] + m[r * 4 + 2] * m[r * 4 + 2];
        if (!(l > 0.8f && l < 1.2f))
            return false;
    }
    return std::isfinite(m[12]) && std::isfinite(m[13]) && std::isfinite(m[14]) && fabsf(m[12]) < 1e5f && fabsf(m[13]) < 1e5f && fabsf(m[14]) < 1e5f;
}
}

void LiveKnowCar(uint8_t* base, uint32_t car)
{
    for (uint32_t& c : g_known)
        if (c == car)
            return;
    for (uint32_t& c : g_known)
        if (!c)
        {
            c = car;
            return;
        }
}

void LiveResetCars()
{
    for (uint32_t& c : g_known)
        c = 0;
    for (uint32_t& c : g_carTable)
        c = 0;
    for (uint32_t& c : g_knownPhys)
        c = 0;
    for (uint32_t& v : g_mainViews)
        v = 0;
    g_tickDirector.store(0); // (FM3_LIVE_TICK: the next hand-off's director is the race's main view)
}

static void SendBrakes(uint8_t* base, SOCKET s, const Target& target, double time); // (below)
static void DamageFrame(uint8_t* base, SOCKET s, const Target& target, double time); // (below)
// Every known car's body and wheels (but `except`, which the caller sends itself).
// FM3_LIVE_PHYSPOS (2026-12-16, on by default in the tick stream; "0" off): each car's position from its physics object at every
// logic step (+2544, 360 a second) instead of its drawn body (car +0x10, rewritten ~125 times a second, irregularly). The
// drawn body is an exact copy of the physics state of an earlier step (2 steps, recorded 2026-12-16), at a fixed offset in
// the car's frame ((0, -0.30, 0.28) m on the CR-X); the physics object holds no orientation of its own at that rate. So: the
// position from this step, the rows from the drawn body, and the step those rows belong to (found by matching the drawn
// position against the last steps' physics positions) as rotAge, for the viewer to blend the rows between their moments.
struct PhysTrack
{
    uint32_t car = 0, phys = 0;
    float pos[24][3] = {};
    double time[24] = {};
    int n = 0, head = 0;
    float off[32][3] = {};
    int offN = 0;
    float lastRow[3] = {};
    double rotTime = 0.0;
    float c[3] = {}; // (the learnt offset, drawn body minus physics position in the car's frame: PhysOnly)
    bool cOk = false;
    int still = 0; // (steps the car has stood)
    bool cStill = false; // (c learnt standing: kept)
    bool compared = false;
};
static PhysTrack g_physTrack[16];

static bool PhysPosOn()
{
    static std::atomic<ULONGLONG> next{ 0 };
    static std::atomic<bool> on{ true };
    const ULONGLONG now = GetTickCount64();
    if (now >= next.load(std::memory_order_relaxed))
    {
        next.store(now + 250, std::memory_order_relaxed);
        char v[8] = {};
        on.store(!(GetEnvironmentVariableA("FM3_LIVE_PHYSPOS", v, sizeof(v)) && v[0] == '0'), std::memory_order_relaxed);
    }
    return on.load(std::memory_order_relaxed);
}

static float LoadF(uint8_t* base, uint32_t a)
{
    const uint32_t b = Load32(base, a);
    float v;
    memcpy(&v, &b, 4);
    return v;
}

static float Median(float* v, int n)
{
    float t[32];
    memcpy(t, v, n * sizeof(float));
    std::sort(t, t + n);
    return t[n / 2];
}

// (the tick stream: the car's packet body rewritten as above; false: leave it as drawn)
static bool PhysPose(uint8_t* base, int k, double time, CarPacket& p)
{
    const uint32_t car = g_known[k], phys = g_knownPhys[k];
    if (!car || phys < 0x40000000 || phys >= 0x80000000)
        return false;
    PhysTrack& tr = g_physTrack[k];
    if (tr.car != car || tr.phys != phys)
    {
        tr = PhysTrack();
        tr.car = car;
        tr.phys = phys;
    }
    const float pp[3] = { LoadF(base, phys + 2544), LoadF(base, phys + 2548), LoadF(base, phys + 2552) };
    if (!std::isfinite(pp[0]) || !std::isfinite(pp[1]) || !std::isfinite(pp[2]))
        return false;
    tr.head = (tr.head + 1) % 24;
    memcpy(tr.pos[tr.head], pp, sizeof(pp));
    tr.time[tr.head] = time;
    tr.n = std::min(tr.n + 1, 24);
    const float* b = p.body; // rows x, y, z (0-2, 4-6, 8-10), position 12-14
    auto local = [&](const float* q, float* o) { // the drawn position minus q, in the car's frame
        const float d[3] = { b[12] - q[0], b[13] - q[1], b[14] - q[2] };
        for (int r = 0; r < 3; r++)
            o[r] = b[r * 4] * d[0] + b[r * 4 + 1] * d[1] + b[r * 4 + 2] * d[2];
    };
    const bool fresh = memcmp(tr.lastRow, b + 12, sizeof(tr.lastRow)) != 0;
    if (fresh && tr.n >= 4)
    {
        memcpy(tr.lastRow, b + 12, sizeof(tr.lastRow));
        // the offset from the usual case, 2 steps back (the median keeps the other cases out, mostly: until it is learnt standing)
        float o[3];
        local(tr.pos[(tr.head + 22) % 24], o);
        memcpy(tr.off[tr.offN % 32], o, sizeof(o));
        tr.offN++;
    }
    // (2026-12-20) The offset learnt while the car stands (the grid: how many steps the drawn body runs behind does not matter
    // then), and kept. From the moving car alone the median over 32 flipped by a half or a whole step whenever the drawn body's
    // lag changed for a while: the car sent jumped by up to 129 mm (48 m/s) and back, 106 times in 45 s.
    {
        const float* was = tr.pos[(tr.head + 23) % 24];
        bool stands = tr.n >= 24;
        for (int i = 0; i < 3; i++)
            stands = stands && std::fabs(pp[i] - was[i]) < 1e-4f && std::fabs(pp[i] - tr.pos[(tr.head + 1) % 24][i]) < 5e-4f;
        for (int r = 0; r < 3 && stands; r++)
            for (int i = 0; i < 3; i++)
                stands = stands && std::fabs((r == 2 ? -1.0f : 1.0f) * LoadF(base, phys + 5728 + r * 16 + i * 4) - b[r * 4 + i]) < 1e-3f;
        tr.still = stands ? tr.still + 1 : 0;
        float o[3];
        local(pp, o);
        if (tr.still >= 36 && o[0] * o[0] + o[1] * o[1] + o[2] * o[2] < 4.0f)
        {
            for (int i = 0; i < 3; i++)
                tr.c[i] = tr.cStill ? tr.c[i] + 0.05f * (o[i] - tr.c[i]) : o[i];
            if (!tr.cStill)
                Log("live: car %08X offset learnt standing (%.4f %.4f %.4f)", car, o[0], o[1], o[2]);
            tr.cStill = tr.cOk = true;
        }
    }
    if (tr.offN < 8 && !tr.cStill)
        return false;
    const int m = std::min(tr.offN, 32);
    float c[3] = { tr.c[0], tr.c[1], tr.c[2] };
    if (!tr.cStill || (!tr.compared && tr.offN >= 400))
    {
        float md[3];
        for (int r = 0; r < 3; r++)
        {
            float v[32];
            for (int i = 0; i < m; i++)
                v[i] = tr.off[i][r];
            md[r] = Median(v, m);
        }
        if (!tr.cStill)
        {
            memcpy(c, md, sizeof(c));
            memcpy(tr.c, c, sizeof(c));
            tr.cOk = true;
        }
        else
        {
            tr.compared = true;
            Log("live: car %08X offset kept (%.4f %.4f %.4f), the moving median now (%.4f %.4f %.4f)", car, c[0], c[1], c[2], md[0], md[1], md[2]);
        }
    }
    if (fresh)
    {
        // the step the drawn rows belong to: the one whose position, offset, lands on the drawn position
        float best = 1e9f;
        for (int i = 0; i < tr.n; i++)
        {
            const int j = (tr.head + 24 - i) % 24;
            float o[3];
            local(tr.pos[j], o);
            const float e = (o[0] - c[0]) * (o[0] - c[0]) + (o[1] - c[1]) * (o[1] - c[1]) + (o[2] - c[2]) * (o[2] - c[2]);
            if (e < best)
            {
                best = e;
                tr.rotTime = tr.time[j];
            }
        }
        if (best > 0.05f * 0.05f)
            tr.rotTime = time - 2.0 / 360.0;
    }
    // (2026-12-17) the body's orientation at this step: the physics object's rotation at +5728 (3 rows of 4 floats, 16
    // bytes apart; a copy at +6768), changing on every step; the drawn rows are exactly it 2 steps later with the third
    // row negated (FM3_PHYS_REC recording, 1,800 steps of a race: error 0). FM3_LIVE_PHYSROT=0: the drawn rows as before.
    static std::atomic<ULONGLONG> rotNext{ 0 };
    static std::atomic<bool> rotOn{ true };
    if (const ULONGLONG now = GetTickCount64(); now >= rotNext.load(std::memory_order_relaxed))
    {
        rotNext.store(now + 250, std::memory_order_relaxed);
        char v[8] = {};
        rotOn.store(!(GetEnvironmentVariableA("FM3_LIVE_PHYSROT", v, sizeof(v)) && v[0] == '0'), std::memory_order_relaxed);
    }
    float rows[12];
    bool rotOk = rotOn.load(std::memory_order_relaxed);
    if (rotOk)
    {
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 3; i++)
                rows[r * 4 + i] = (r == 2 ? -1.0f : 1.0f) * LoadF(base, phys + 5728 + r * 16 + i * 4);
        for (int r = 0; r < 3 && rotOk; r++)
        {
            const float* a = rows + r * 4;
            const float len = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
            rotOk = std::isfinite(len) && std::fabs(len - 1.0f) < 1e-3f;
        }
        rotOk = rotOk && std::fabs(rows[0] * rows[4] + rows[1] * rows[5] + rows[2] * rows[6]) < 1e-3f;
    }
    const float* rb = rotOk ? rows : b;
    for (int i = 0; i < 3; i++)
        p.body[12 + i] = pp[i] + rb[i] * c[0] + rb[4 + i] * c[1] + rb[8 + i] * c[2];
    if (rotOk)
    {
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 3; i++)
                p.body[r * 4 + i] = rows[r * 4 + i];
        p.rotAge = 0.0f;
    }
    else
        p.rotAge = float(tr.rotTime - time);
    p.version = 2;
    return true;
}

// (2026-12-17) A known car the game no longer draws (its drawn body matrix stops being one: culled, e.g. beyond the
// visibility cell the camera is in) is sent from its physics object alone: the rotation at +5728 (third row negated)
// and the position +2544 plus the offset learnt while it was drawn. It was forgotten instead: on PGR3's London, imported,
// six of eight AI cars dropped out of the stream at one spot of the lap while they raced on (the game's HUD: all eight).
static bool PhysOnly(uint8_t* base, int k, double time, CarPacket& p)
{
    const uint32_t car = g_known[k], phys = g_knownPhys[k];
    if (!car || phys < 0x40000000 || phys >= 0x80000000)
        return false;
    const PhysTrack& tr = g_physTrack[k];
    if (tr.car != car || tr.phys != phys || !tr.cOk)
        return false;
    const float pp[3] = { LoadF(base, phys + 2544), LoadF(base, phys + 2548), LoadF(base, phys + 2552) };
    float rows[12] = {};
    for (int r = 0; r < 3; r++)
        for (int i = 0; i < 3; i++)
            rows[r * 4 + i] = (r == 2 ? -1.0f : 1.0f) * LoadF(base, phys + 5728 + r * 16 + i * 4);
    for (int r = 0; r < 3; r++)
    {
        const float* a = rows + r * 4;
        const float len = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
        if (!std::isfinite(len) || std::fabs(len - 1.0f) > 1e-3f)
            return false;
    }
    for (int i = 0; i < 3; i++)
        if (!std::isfinite(pp[i]) || std::fabs(pp[i]) > 1e5f)
            return false;
    for (int i = 0; i < 16; i++)
        p.body[i] = 0.0f;
    for (int r = 0; r < 3; r++)
        for (int i = 0; i < 3; i++)
            p.body[r * 4 + i] = rows[r * 4 + i];
    for (int i = 0; i < 3; i++)
        p.body[12 + i] = pp[i] + rows[i] * tr.c[0] + rows[4 + i] * tr.c[1] + rows[8 + i] * tr.c[2];
    p.body[15] = 1.0f;
    p.rotAge = 0.0f;
    p.version = 2;
    p.time = time;
    return true;
}

void SendKnownCars(uint8_t* base, SOCKET s, const Target& target, double time, uint32_t except, bool tick = false)
{
    static uint32_t seq = 0x80000000u;
    const bool phys = tick && PhysPosOn();
    int k = -1;
    for (uint32_t& car : g_known)
    {
        k++;
        if (!car || car == except)
            continue;
        if (!CarMatrixOk(base, car))
        {
            if (phys)
            {
                CarPacket q = {};
                memcpy(q.magic, "FM3K", 4);
                q.seq = ++seq;
                q.car = car;
                if (PhysOnly(base, k, time, q))
                {
                    SendCar(base, s, target, q);
                    continue;
                }
            }
            Log("live: car %08X forgotten (its body matrix is no longer one)", car);
            {
                // (2026-12-17: what the game leaves in a car it takes out of a race, once per car: imported tracks with
                // generated AI lines lose AI cars mid-race, IMPORT-INGAME.md "AI stops")
                static uint32_t dumped[16] = {};
                bool seen = false;
                for (uint32_t d : dumped)
                    seen = seen || d == car;
                if (!seen)
                {
                    for (uint32_t& d : dumped)
                        if (!d)
                        {
                            d = car;
                            break;
                        }
                    float m[16];
                    for (int i = 0; i < 16; i++)
                        m[i] = LoadF(base, car + kCarBody + i * 4);
                    const uint32_t ph = g_knownPhys[k];
                    Log("live: car %08X out: body rows (%g %g %g %g) (%g %g %g %g) (%g %g %g %g) (%g %g %g %g)", car, m[0], m[1], m[2],
                        m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
                    if (ph >= 0x40000000 && ph < 0x80000000)
                        Log("live: car %08X out: physics %08X position (%g %g %g) row0 (%g %g %g) clock %g", car, ph, LoadF(base, ph + 2544),
                            LoadF(base, ph + 2548), LoadF(base, ph + 2552), LoadF(base, ph + 5728), LoadF(base, ph + 5732),
                            LoadF(base, ph + 5736), LoadF(base, ph + 2704));
                }
            }
            car = 0;
            continue;
        }
        CarPacket p = {};
        memcpy(p.magic, "FM3K", 4);
        p.version = 1;
        p.seq = ++seq;
        p.car = car;
        for (int i = 0; i < 16; i++)
        {
            const uint32_t bits = Load32(base, car + kCarBody + i * 4);
            memcpy(&p.body[i], &bits, 4);
        }
        p.time = time;
        if (phys)
            PhysPose(base, k, time, p);
        SendCar(base, s, target, p);
    }
    SendBrakes(base, s, target, time);
}

// Each known car's brake and throttle ("FM3B", once a frame with the known cars): from its physics object, matched to
// the car by position (physics +2544 against the car body's).
#pragma pack(push, 1)
struct BrakePacket
{
    char magic[4]; // "FM3B"
    uint32_t version; // 4 (2026-11-27: + steering, + the wheels' surface; 2026-12-20: + the player's car)
    uint32_t count;
    struct
    {
        uint32_t car;
        float brake; // 0..1 (physics +3412)
        float throttle; // 0..1 (physics +3408)
        float steer; // the car's own steering (physics +3416: the AI's too; the viewer turns its steering wheel by it)
        float loose[4]; // per wheel (FL FR RR RL), its block (+4164 + 1040 k) +352: 0 on asphalt, 1 on the gravel trap
        uint8_t surface[4]; // per wheel, the block's byte +621: 0 on asphalt, 0x2D on CrownJewel's gravel (a surface id)
    } cars[16];
    double time;
    uint32_t player; // the car whose physics object is the player's (0: not matched): the nearest to the camera can be a rival
};
#pragma pack(pop)
static_assert(sizeof(BrakePacket) == 600, "live brake packet layout");
static void MapPhysics(uint8_t* base)
{
    const uint32_t player = g_playerPhysics.load();
    if (player < 0x40000000 || player >= 0x80000000)
        return;
    bool missing = false;
    for (int k = 0; k < 16; k++)
        missing = missing || (g_known[k] && !g_knownPhys[k]);
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (!missing || (last && now - last < 5000))
        return;
    last = now;
    uint32_t phys[16] = {};
    const int n = FindAllPhysics(base, Load32(base, player), phys);
    auto f = [&](uint32_t a) {
        const uint32_t b = Load32(base, a);
        float v;
        memcpy(&v, &b, 4);
        return v;
    };
    int matched = 0;
    for (int k = 0; k < 16; k++)
    {
        if (!g_known[k])
            continue;
        const uint32_t car = g_known[k];
        const float cx = f(car + kCarBody + 48), cy = f(car + kCarBody + 52), cz = f(car + kCarBody + 56);
        float best = 9.0f; // (within 3 m)
        g_knownPhys[k] = 0;
        for (int j = 0; j < n; j++)
        {
            const float dx = f(phys[j] + 2544) - cx, dy = f(phys[j] + 2548) - cy, dz = f(phys[j] + 2552) - cz;
            const float d = dx * dx + dy * dy + dz * dz;
            if (d < best)
                best = d, g_knownPhys[k] = phys[j];
        }
        matched += g_knownPhys[k] != 0;
    }
    Log("live: %d physics objects found, %d of the known cars matched to theirs (brake lights, FM3B)", n, matched);
}

static void SendBrakes(uint8_t* base, SOCKET s, const Target& target, double time)
{
    MapPhysics(base);
    BrakePacket b = {};
    memcpy(b.magic, "FM3B", 4);
    b.version = 4;
    auto f = [&](uint32_t a) {
        const uint32_t v = Load32(base, a);
        float x;
        memcpy(&x, &v, 4);
        return x;
    };
    for (int k = 0; k < 16; k++)
        if (g_known[k] && g_knownPhys[k] && Load32(base, g_knownPhys[k]) == Load32(base, g_playerPhysics.load()))
        {
            b.cars[b.count].car = g_known[k];
            if (g_knownPhys[k] == g_playerPhysics.load())
                b.player = g_known[k];
            b.cars[b.count].brake = f(g_knownPhys[k] + kCarBrake);
            b.cars[b.count].throttle = f(g_knownPhys[k] + kThrottle);
            b.cars[b.count].steer = f(g_knownPhys[k] + kSteering);
            for (int w = 0; w < 4; w++)
            {
                b.cars[b.count].loose[w] = f(g_knownPhys[k] + 4164 + 1040 * w + 352);
                b.cars[b.count].surface[w] = base[g_knownPhys[k] + 4164 + 1040 * w + 621];
            }
            b.count++;
        }
    if (!b.count)
        return;
    b.time = time;
    sendto(s, reinterpret_cast<const char*>(&b), int(sizeof(b)), 0, reinterpret_cast<const sockaddr*>(&target.addr), int(sizeof(target.addr)));
}

// Crash damage ("FM3D", 2026-11-27). Each car's paint and parts deform by a 10 x 10 x 10 lattice around the car (vertex
// fetch 94: 1,000 cells of 32 bytes, each cell's 8 corner amounts; the lattice's origin / inverse extent / the model's
// offset / the clamps in vertex constants 41 / 42 / 190 / 58; frame-ir LIVE.md "Crash damage"). Which table is which car's
// is not found in memory; it is taken from the draws: when cars have no table yet, stage B pauses for 0.5 s (the game
// draws normally) while ReGPU's fetch watch records each draw reading a 32,000-byte fetch 94 with those constants and
// the draw's world translation (vc11); each table goes to the known car whose body is nearest that position. Then each
// mapped car's table is hashed 4 times a second and sent when it changes (and every 2 s), in 4 packets of 8,000 bytes.
#pragma pack(push, 1)
struct DamagePacket
{
    char magic[4]; // "FM3D"
    uint32_t version; // 1
    uint32_t car;
    uint32_t chunk; // 0..3: bytes chunk * 8000 .. +8000 of the 32,000-byte table (big-endian floats, as in memory)
    float constants[4][4]; // vc41 (origin), vc42 (inverse extent), vc190 (model offset), vc58 (clamps)
    uint8_t data[8000];
};
#pragma pack(pop)
static_assert(sizeof(DamagePacket) == 8080, "live damage packet layout");
namespace
{
float g_carLattice[16][4][4] = {};
uint64_t g_carTableHash[16] = {};
int g_probe = 0; // 0 idle, 1 collecting damage tables, 2 collecting the cars' part buffers (stage B held)
ULONGLONG g_probeAt = 0, g_probeTry = 0;
bool g_partsWanted = false; // a parts probe is due (after a damage change, and once when all tables are mapped)
ULONGLONG g_partsAt = 0, g_partsLast = 0;
}

bool LiveProbeFrame()
{
    return false;
}

bool LiveCarProbe(uint32_t)
{
    return false;
}

// The cars' parts ("FM3P", 2026-11-27): a crash knocks parts off (the game's CR-X left its rear bumper on the ground),
// which the lattice does not show. After a damage change (and once as a baseline) stage B pauses for 0.5 s while ReGPU's
// fetch watch records every vertex buffer read as fetch 95 (a car part's vertices: 40 bytes each) with the draw's world
// translation (vc11) and its damage table (fetch 94: which car's), in one frame (the one with the most). A car's attached
// parts all share its translation exactly; loose ones have their own. Per known car the sizes of the buffers drawn at its
// translation (its largest group) are sent, and each loose part's size with its world matrix (c8-c11, v3); the viewer hides
// library parts no longer on the car and draws the loose ones where the game does.
#pragma pack(push, 1)
struct PartsPacket
{
    char magic[4]; // "FM3P"
    uint32_t version; // 3
    uint32_t car;
    uint32_t count; // sizes of the buffers drawn at the car's own translation
    uint32_t loose; // the car's buffers drawn at another translation: parts off, hanging or lying
    uint32_t bytes[200]; // (count)
    uint32_t looseBytes[24]; // (loose)
    float looseMatrix[24][12]; // each loose part's world matrix as drawn: rows c8, c9, c10 (x, y, z), then c11 (x, y, z)
};
static_assert(sizeof(PartsPacket) == 2068, "live parts packet layout");
#pragma pack(pop)

static void PartsProbeDone(uint8_t* base, SOCKET s, const Target& target)
{
    void StageBHold(bool);
    static regpu::FetchWatchHit hits[65536];
    const size_t n = regpu::TakeFetchWatch(hits, 65536);
    regpu::SetFetchWatch(false, 0, 0, nullptr);
    regpu::SetFetchWatchAux(0xFFFFFFFFu);
    StageBHold(false);
    g_probe = 0;
    (void)base;
    // one frame: the one with the most hits (each frame's hits are the buffers it drew)
    uint32_t frame = 0;
    {
        uint32_t frames[64] = {}, counts[64] = {};
        int nf = 0;
        for (size_t i = 0; i < n; i++)
        {
            int q = 0;
            while (q < nf && frames[q] != hits[i].frame)
                q++;
            if (q == nf)
            {
                if (nf == 64)
                    continue;
                frames[nf++] = hits[i].frame;
            }
            counts[q]++;
        }
        uint32_t most = 0;
        for (int q = 0; q < nf; q++)
            if (counts[q] > most)
                most = counts[q], frame = frames[q];
    }
    for (int k = 0; k < 16; k++)
    {
        if (!g_known[k] || !g_carTable[k])
            continue;
        // the car's draws (those reading its damage table), grouped by their exact translation
        struct Group { float x, y, z; int count; };
        Group groups[32];
        int ng = 0, mine = 0;
        for (size_t i = 0; i < n; i++)
        {
            if (hits[i].frame != frame || hits[i].aux != g_carTable[k])
                continue;
            mine++;
            const float* w = hits[i].constants[0];
            int g = 0;
            while (g < ng && !(groups[g].x == w[0] && groups[g].y == w[1] && groups[g].z == w[2]))
                g++;
            if (g == ng)
            {
                if (ng == 32)
                    continue;
                groups[ng++] = { w[0], w[1], w[2], 0 };
            }
            groups[g].count++;
        }
        int best = -1;
        for (int g = 0; g < ng; g++)
            if (best < 0 || groups[g].count > groups[best].count)
                best = g;
        PartsPacket p = {};
        memcpy(p.magic, "FM3P", 4);
        p.version = 3;
        p.car = g_known[k];
        if (best >= 0)
        {
            for (size_t i = 0; i < n && p.count < 200; i++)
            {
                const float* w = hits[i].constants[0];
                if (hits[i].frame == frame && hits[i].aux == g_carTable[k] && w[0] == groups[best].x && w[1] == groups[best].y && w[2] == groups[best].z)
                    p.bytes[p.count++] = hits[i].bytes;
            }
            for (size_t i = 0; i < n && p.loose < 24; i++)
            {
                const float* w = hits[i].constants[0];
                if (hits[i].frame == frame && hits[i].aux == g_carTable[k] && !(w[0] == groups[best].x && w[1] == groups[best].y && w[2] == groups[best].z))
                {
                    p.looseBytes[p.loose] = hits[i].bytes;
                    for (int rr = 0; rr < 3; rr++)
                        for (int c = 0; c < 3; c++)
                            p.looseMatrix[p.loose][rr * 3 + c] = hits[i].constants[1 + rr][c];
                    for (int c = 0; c < 3; c++)
                        p.looseMatrix[p.loose][9 + c] = w[c];
                    p.loose++;
                }
            }
        }
        Log("live: car %08X parts: %u buffers on the car, %d drawn elsewhere (%d groups; frame %u of %zu hits)", g_known[k], p.count,
            mine - int(p.count), ng, frame, n);
        if (!p.count)
            continue; // (not drawn in that frame: nothing to say)
        for (int r = 0; r < 3; r++) // (three times: a lost packet would leave the parts as they were)
            sendto(s, reinterpret_cast<const char*>(&p), int(sizeof(p)), 0, reinterpret_cast<const sockaddr*>(&target.addr), int(sizeof(target.addr)));
    }
}

static void DamageFrame(uint8_t* base, SOCKET s, const Target& target, double time)
{
    bool StageB();
    bool StageBEnabled();
    void StageBHold(bool);
    const ULONGLONG now = GetTickCount64();
    if (g_probe == 1 && now - g_probeAt >= 500)
    {
        static regpu::FetchWatchHit hits[4096];
        const size_t n = regpu::TakeFetchWatch(hits, 4096);
        regpu::SetFetchWatch(false, 0, 0, nullptr);
        StageBHold(false);
        g_probe = 0;
        auto f = [&](uint32_t a) {
            const uint32_t b = Load32(base, a);
            float v;
            memcpy(&v, &b, 4);
            return v;
        };
        int mapped = 0;
        for (size_t i = 0; i < n; i++)
        {
            const float* w = hits[i].constants[4]; // vc11: the draw's world translation
            int best = -1;
            float bd = 4.0f; // (within 2 m)
            for (int k = 0; k < 16; k++)
            {
                if (!g_known[k])
                    continue;
                const float dx = f(g_known[k] + kCarBody + 48) - w[0], dy = f(g_known[k] + kCarBody + 52) - w[1], dz = f(g_known[k] + kCarBody + 56) - w[2];
                const float d = dx * dx + dy * dy + dz * dz;
                if (d < bd)
                    bd = d, best = k;
            }
            if (best >= 0 && g_carTable[best] != hits[i].address)
            {
                if (!g_carTable[best])
                    mapped++;
                g_carTable[best] = hits[i].address;
                Log("live: car %08X damage table %08X (draw at %.2f %.2f %.2f)", g_known[best], hits[i].address, w[0], w[1], w[2]);
                memcpy(g_carLattice[best], hits[i].constants, sizeof(g_carLattice[best]));
                g_carTableHash[best] = 0;
            }
        }
        int have = 0, known = 0;
        for (int k = 0; k < 16; k++)
            known += g_known[k] != 0, have += g_known[k] && g_carTable[k];
        Log("live: damage tables: %zu draws seen, %d cars newly matched, %d of %d known cars have theirs", n, mapped, have, known);
        if (have == known && known)
            g_partsWanted = true, g_partsAt = now;
    }
    if (g_probe == 2 && now - g_probeAt >= 500)
        PartsProbeDone(base, s, target);
    // (without stage B too, 2026-12-13: side-by-side tests show the cars' damage; the game then draws everything anyway)
    const bool draws = StageB() || !StageBEnabled();
    bool unmapped = false;
    for (int k = 0; k < 16; k++)
        unmapped = unmapped || (g_known[k] && !g_carTable[k]);
    if (g_probe == 0 && unmapped && draws && now - g_probeTry > 2000)
    {
        static const uint32_t consts[6] = { 41, 42, 190, 58, 11, 0 };
        regpu::SetFetchWatch(true, 94, 32000, consts);
        StageBHold(true);
        g_probe = 1;
        g_probeAt = g_probeTry = now;
    }
    else if (g_probe == 0 && g_partsWanted && !unmapped && draws && now >= g_partsAt && now - g_partsLast >= 5000)
    {
        // (at most every 5 s: a car scraping along a wall changes its table all the time, and each probe is a 0.5 s
        // pause of stage B, the game drawing everything)
        g_partsLast = now;
        // (the cars' part buffers: vertex fetch 95, any size, with the draw's world translation vc11)
        static const uint32_t consts[6] = { 11, 8, 9, 10, 0, 0 }; // (c8-c11: the part's world matrix as drawn)
        regpu::SetFetchWatchAux(94); // (each hit's damage table: which car's)
        regpu::SetFetchWatch(true, 95, 0, consts);
        StageBHold(true);
        g_probe = 2;
        g_probeAt = now;
        g_partsWanted = false;
    }
    // the tables: checked 4 times a second, marked to send when they change and every 2 s; sent one car (4 packets) a
    // call (a frame): 32 packets of 8 KB at once were mostly dropped by the socket (one car's arrived in 15 s)
    static ULONGLONG lastCheck = 0, lastAll = 0;
    static bool pending[16] = {};
    if (now - lastCheck >= 250)
    {
        lastCheck = now;
        const bool all = now - lastAll >= 2000;
        if (all)
            lastAll = now;
        for (int k = 0; k < 16; k++)
        {
            if (!g_known[k] || !g_carTable[k])
                continue;
            const uint8_t* t = base + 0xA0000000u + g_carTable[k];
            uint64_t h = 0xCBF29CE484222325ull;
            for (int i = 0; i < 32000; i += 8)
                h = (h ^ *reinterpret_cast<const uint64_t*>(t + i)) * 0x100000001B3ull;
            if (h != g_carTableHash[k] && g_carTableHash[k])
            {
                Log("live: car %08X damage table changed", g_known[k]);
                g_partsWanted = true, g_partsAt = now + 1500; // (parts may have come off: look again once it settles)
            }
            if (h != g_carTableHash[k] || all)
                pending[k] = true;
            g_carTableHash[k] = h;
        }
    }
    static int next = 0;
    for (int n = 0; n < 16; n++)
    {
        const int k = (next + n) % 16;
        if (!pending[k] || !g_known[k] || !g_carTable[k])
        {
            pending[k] = false;
            continue;
        }
        pending[k] = false;
        next = (k + 1) % 16;
        const uint8_t* t = base + 0xA0000000u + g_carTable[k];
        DamagePacket d = {};
        memcpy(d.magic, "FM3D", 4);
        d.version = 1;
        d.car = g_known[k];
        memcpy(d.constants, g_carLattice[k], sizeof(d.constants));
        for (uint32_t c = 0; c < 4; c++)
        {
            d.chunk = c;
            memcpy(d.data, t + c * 8000, 8000);
            sendto(s, reinterpret_cast<const char*>(&d), int(sizeof(d)), 0, reinterpret_cast<const sockaddr*>(&target.addr), int(sizeof(target.addr)));
        }
        break;
    }
    (void)time;
}

// The main view's set-up (mirror.cpp's hook of sub_828374C8, which fills the frame's render object): its registers at
// the call; the one that is a known main-view render object gives the frame. Sends the frame's camera, every known car
// and the player's telemetry, so all three keep coming whatever the main view draws (the cockpit, an empty road ahead).
// The track's loose objects ("FM3O", 2026-12-13): cones, brake markers, barriers, poles, every type of
// Physics/CollObjects.xml. The game keeps them in CWorldCollObjMan (vtable 82013BCC; made by sub_822D4938, taken down by
// sub_822D47F0): a vector of CWorldCollObj* at +0x24 / +0x28 (vtable 82001260), in the order of the layout's CollObjs.xml.
// An object's rigid body is 2400 bytes before the interface at its +4 (vtables 820012E8 / 82002734): position, then the three
// axes, 16 bytes each, from +0x10. Each drawn frame the poses are compared with the ones they started with; the moved ones are sent: at once
// while they move, all of them twice a second (a viewer started later, a lost datagram, a race started again).
//   0 char[4] "FM3O"   4 u32 version (1)   8 u32 sequence   12 u32 objects in all   16 u32 entries here
//  20 u32 flags (1: a full list starts here, 2: it ends here)   24 f64 time   32 entries of 104 bytes: u32 index, u32 type,
//  f32[12] the starting pose (position, X, Y, Z axes), f32[12] the pose now
#pragma pack(push, 1)
struct PropEntry
{
    uint32_t index, type;
    float start[12], now[12];
};
struct PropPacket
{
    char magic[4];
    uint32_t version, seq, total, count, flags;
    double time;
    PropEntry e[64];
};
#pragma pack(pop)
static_assert(sizeof(PropEntry) == 104 && offsetof(PropPacket, e) == 32, "live prop packet layout");
namespace
{
std::atomic<uint32_t> g_propMan{ 0 };
bool PropPose(uint8_t* base, uint32_t body, float out[12])
{
    for (int r = 0; r < 4; r++)
        for (int i = 0; i < 3; i++)
        {
            const uint32_t b = Load32(base, body + 0x10 + r * 16 + i * 4);
            memcpy(&out[r * 3 + i], &b, 4);
        }
    for (int i = 0; i < 3; i++)
        if (!std::isfinite(out[i]) || fabsf(out[i]) > 1e5f)
            return false;
    for (int r = 1; r < 4; r++)
    {
        const float l = out[r * 3] * out[r * 3] + out[r * 3 + 1] * out[r * 3 + 1] + out[r * 3 + 2] * out[r * 3 + 2];
        if (!(l > 0.9f && l < 1.1f)) // (being written on the logic thread just now: the next frame has it)
            return false;
    }
    return true;
}
uint32_t PropBody(uint8_t* base, uint32_t obj)
{
    // (the object's +4 is the body's physics interface, vtable 82002734, at the end of the body: its getters read the
    // position at -2384 and the axes at -2368 from there, so the body starts 2400 bytes before it)
    const uint32_t b = Load32(base, obj + 4);
    if (b >= 0x40001000 && b < 0x7FFF0000 && (b & 3) == 0 && Load32(base, b) == 0x82002734)
        return b - 2400;
    return 0;
}
}

static void SendProps(uint8_t* base, SOCKET s, const Target& target, double time)
{
    struct Known
    {
        uint32_t obj, body;
        float start[12], sent[12];
        bool moved;
    };
    static std::vector<Known> known;
    static uint32_t knownMan = 0, knownBegin = 0, seq = 0;
    static double lastFull = 0.0;
    static double lastCall = 0.0; // (the car loop calls once per car: once a frame is enough)
    if (time - lastCall < 0.0015)
        return;
    lastCall = time;
    const uint32_t man = g_propMan.load();
    uint32_t begin = 0, n = 0;
    if (man && Load32(base, man) == 0x82013BCC)
    {
        begin = Load32(base, man + 0x24);
        const uint32_t end = Load32(base, man + 0x28);
        n = begin >= 0x40000000 && end >= begin && end - begin <= 4096 * 4 ? (end - begin) / 4 : 0;
    }
    if (man != knownMan || begin != knownBegin || n != known.size())
    {
        // (a new race, or its objects still being made: the poses they stand in now are where they start)
        knownMan = man, knownBegin = begin;
        known.clear();
        known.reserve(n);
        int bodies = 0;
        for (uint32_t i = 0; i < n; i++)
        {
            Known k = {};
            k.obj = Load32(base, begin + i * 4);
            k.body = k.obj >= 0x40000000 && k.obj < 0x7FFF0000 ? PropBody(base, k.obj) : 0;
            if (k.body && !PropPose(base, k.body, k.start))
                k.body = 0;
            bodies += k.body != 0;
            memcpy(k.sent, k.start, sizeof(k.start));
            known.push_back(k);
        }
        lastFull = 0.0;
        if (n)
            Log("live: %u loose track objects (manager %08X), %d with a body; the first at %.3f %.3f %.3f", n, man, bodies,
                known[0].start[0], known[0].start[1], known[0].start[2]);
        if (const char* v = getenv("FM3_PROP_LOG"); v && *v == '1')
            for (uint32_t i = 0; i < n; i++)
                Log("live: object %u type %d at %.3f %.3f %.3f", i, int(Load32(base, known[i].obj + 0xF0)), known[i].start[0], known[i].start[1],
                    known[i].start[2]);
    }
    if (known.empty())
        return;
    const bool full = time - lastFull >= 0.5;
    static PropPacket p;
    auto flush = [&](uint32_t flags) {
        memcpy(p.magic, "FM3O", 4);
        p.version = 1;
        p.seq = ++seq;
        p.total = uint32_t(known.size());
        p.flags = flags;
        p.time = time;
        sendto(s, reinterpret_cast<const char*>(&p), int(32 + p.count * sizeof(PropEntry)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
               int(sizeof(target.addr)));
        p.count = 0;
    };
    p.count = 0;
    uint32_t flags = full ? 1 : 0;
    int moved = 0, fresh = 0;
    for (uint32_t i = 0; i < known.size(); i++)
    {
        Known& k = known[i];
        float now[12];
        if (!k.body || !PropPose(base, k.body, now))
            continue;
        auto off = [&](const float* a, float eps) {
            for (int j = 0; j < 12; j++)
                if (fabsf(a[j] - now[j]) > eps)
                    return true;
            return false;
        };
        const bool away = off(k.start, 0.005f), moving = off(k.sent, 0.0005f);
        if (!away && !k.moved)
            continue;
        fresh += away && !k.moved;
        const bool back = k.moved && !away; // (put back: sent once more, at its start)
        k.moved = away;
        moved += away;
        if (!full && !moving && !back)
            continue;
        memcpy(k.sent, now, sizeof(now));
        PropEntry& e = p.e[p.count++];
        e.index = i;
        e.type = Load32(base, k.obj + 0xF0);
        memcpy(e.start, k.start, sizeof(now));
        memcpy(e.now, now, sizeof(now));
        if (p.count == 64)
            flush(flags), flags = 0;
    }
    if (full)
    {
        flush(flags | 2);
        lastFull = time;
    }
    else if (p.count)
        flush(0);
    if (fresh)
        Log("live: %d loose track objects moved by now (%d new)", moved, fresh);
}

PPC_FUNC_IMPL(__imp__sub_822D4938); // (CWorldCollObjMan's constructor: r3 = the manager)
PPC_FUNC(sub_822D4938)
{
    const uint32_t man = ctx.r3.u32;
    __imp__sub_822D4938(ctx, base);
    g_propMan.store(man);
}
PPC_FUNC_IMPL(__imp__sub_822D47F0); // (its destructor)
PPC_FUNC(sub_822D47F0)
{
    uint32_t man = ctx.r3.u32;
    g_propMan.compare_exchange_strong(man, 0);
    __imp__sub_822D47F0(ctx, base);
}

void LiveMainViewSetUp(uint8_t* base, const uint32_t regs[8])
{
    const Target& target = CurrentTarget();
    if (!target.on)
        return;
    uint32_t view = 0;
    static int foundReg = -1, foundOff = -1; // (where it was found last: tried first)
    auto at = [&](int r, int off) -> uint32_t {
        if (off < 0)
            return regs[r];
        if (regs[r] < 0x40000000 || regs[r] >= 0x7FFFF000)
            return 0;
        return Load32(base, regs[r] + uint32_t(off));
    };
    auto known = [&](uint32_t x) {
        for (uint32_t v : g_mainViews)
            if (v && x == v)
                return true;
        return false;
    };
    if (foundReg >= 0 && known(at(foundReg, foundOff)))
        view = at(foundReg, foundOff);
    for (int r = 0; r < 8 && !view; r++)
        for (int off = -1; off < 0x400 && !view; off += off < 0 ? 1 : 4)
            if (const uint32_t x = at(r, off); known(x))
            {
                view = x;
                if (foundReg != r || foundOff != off)
                    Log("live: the main view's set-up reaches its render object %08X through r%d%s%X: camera and every car sent each frame",
                        x, r + 3, off < 0 ? " itself" : " + 0x", off < 0 ? 0 : off);
                foundReg = r, foundOff = off;
            }
    if (!view)
        return;
    const SOCKET s = Socket();
    if (s == INVALID_SOCKET)
        return;
    const double time = Seconds();
    if (!LiveTickActive())
    {
        SendDrawnView(base, s, target, view, time);
        SendKnownCars(base, s, target, time, 0);
    }
    SendEngine(base, s, target, time);
    SendProps(base, s, target, time);
    {
        // (diagnostic, 2026-12-06: how often each known car's body moves as the drawn frames see it; against the tick
        // stream's count from the logic thread)
        static uint32_t frames = 0, moves[16] = {};
        static float last[16][3] = {};
        static double since = 0.0;
        frames++;
        for (int k = 0; k < 16; k++)
            if (const uint32_t car = g_known[k])
            {
                float pos[3];
                for (int i = 0; i < 3; i++)
                {
                    const uint32_t b = Load32(base, car + kCarBody + (12 + i) * 4);
                    memcpy(&pos[i], &b, 4);
                }
                moves[k] += memcmp(last[k], pos, sizeof(pos)) != 0;
                memcpy(last[k], pos, sizeof(pos));
            }
        if (since == 0.0)
            since = time;
        if (time - since >= 2.0)
        {
            char m[160] = {};
            size_t at = 0;
            for (int k = 0; k < 16 && at + 8 < sizeof(m); k++)
                if (g_known[k])
                    at += size_t(snprintf(m + at, sizeof(m) - at, " %.0f", moves[k] / (time - since)));
            Log("live: drawn frames: %.0f a second, each known car moved on:%s (player physics %08X, tick %d)", frames / (time - since), m,
                g_playerPhysics.load(), int(LiveTick()));
            frames = 0;
            memset(moves, 0, sizeof(moves));
            since = time;
        }
    }
}

void LiveCarDrawn(uint8_t* base, uint32_t car, const uint32_t args[7])
{
    if (const uint32_t view = args[6]; view >= 0x40000000 && view < 0x80000000)
    {
        bool have = false;
        for (uint32_t v : g_mainViews)
            have = have || v == view;
        if (!have)
            for (uint32_t& v : g_mainViews)
                if (!v)
                {
                    v = view;
                    Log("live: main view render object %08X", view);
                    break;
                }
    }
    const Target& target = CurrentTarget();
    if (!target.on || !car)
        return;
    static const bool camScan = [] {
        const char* v = getenv("FM3_LIVE_CAM_SCAN");
        return v && *v && strcmp(v, "0") != 0;
    }();
    if (camScan)
        ScanForCamera(base, args);
    static const bool scan = [] {
        const char* v = getenv("FM3_LIVE_CAR_SCAN");
        return v && *v && strcmp(v, "0") != 0;
    }();
    if (scan)
    {
        static uint32_t scanned[16] = {};
        for (uint32_t& c : scanned)
        {
            if (c == car)
                break;
            if (c == 0)
            {
                c = car;
                Log("live: car %08X (vtable %08X): scanning for world matrices", car, Load32(base, car));
                ScanForMatrices(base, car, 0x1000, "", car, 1);
                break;
            }
        }
    }
    const SOCKET s = Socket();
    if (s == INVALID_SOCKET)
        return;
    static uint32_t seq = 0;
    CarPacket p = {};
    memcpy(p.magic, "FM3K", 4);
    p.version = 1;
    p.seq = ++seq;
    p.car = car;
    for (int i = 0; i < 16; i++)
    {
        const uint32_t bits = Load32(base, car + kCarBody + i * 4);
        memcpy(&p.body[i], &bits, 4);
    }
    p.time = Seconds();
    // The camera this frame is drawn with (FM3_LIVE_CAM_SCAN, 2026-11-23): the car loop's render object (r10) holds the
    // frame's view matrix at +0x0, the director's (+0xD0) as it was when this frame was built, one logic step or more
    // behind the director by the time the render thread draws. Sent as "FM3V" (the camera packet's layout) whenever it
    // changes, so a viewer gets cars and camera from the same frame; the camera hand-off's "FM3C" runs ahead of both (on
    // the logic thread at 360 Hz), which shook the cars against the camera.
    const bool tick = LiveTickActive(); // (FM3_LIVE_TICK: camera and cars from the logic thread instead)
    if (const uint32_t view = args[6]; !tick && view >= 0x40000000 && view < 0x80000000)
        if (SendDrawnView(base, s, target, view, p.time))
            SendKnownCars(base, s, target, p.time, car); // (a new frame: the cars it does not draw, e.g. the player's in the cockpit)
    // Which car this is ("FM3N", about once a second per car; 2026-11-24): the car object's +0xC44 points at its shader
    // settings list, "Game:\Media\Cars\ShaderSettings\<Normal|Metallic>.xml;Game:\Media\Cars\<CAR>\ShaderSettings.xml;
    // Game:\Media\Cars\<CAR>\ColorShaderSettings<n>.xml": the car's media name, its paint type and its colour, n = the
    // Sequence of its row in the database's Combo_Colors (WHERE Ordinal = Data_Car.Id; a player's custom paint is not
    // there). A viewer builds and dresses the car from these, without a capture.
    {
        static uint32_t named[16] = {};
        static double namedAt[16] = {};
        int slot = -1;
        for (int k = 0; k < 16; k++)
            if (named[k] == car || (named[k] == 0 && slot < 0))
            {
                slot = k;
                if (named[k] == car)
                    break;
            }
        if (slot < 0)
        {
            // (all 16 taken, by cars of earlier screens too: the menus' and Free Play's car selection fill the table
            // before the race; without this a race car could stay unnamed (Catalunya's FTO, Silverstone's B.Giese).
            // The slot named longest ago goes: a car still drawn is named again within a second.)
            slot = 0;
            for (int k = 1; k < 16; k++)
                if (namedAt[k] < namedAt[slot])
                    slot = k;
        }
        if (slot >= 0 && named[slot] != car)
        {
            // Diagnostic (FM3_LIVE_DUMP_CARS=1): the car object's first 16 KB to live_car_<addr>.bin in the working
            // folder, once per car, to find where the game keeps a car's paint colour (a player's custom paint is not
            // in the database).
            static const bool dump = [] {
                const char* v = getenv("FM3_LIVE_DUMP_CARS");
                return v && *v && *v != '0';
            }();
            if (dump)
            {
                char path[64];
                snprintf(path, sizeof(path), "live_car_%08X.bin", car);
                if (FILE* f = fopen(path, "wb"))
                {
                    fwrite(base + car, 1, 0x4000, f);
                    fclose(f);
                    Log("live: car %08X dumped to %s", car, path);
                }
            }
        }
        // The name of car nc (slot ns) to the viewer. Sent when a car first shows up, and every car in the table again once a
        // second, drawn this frame or not: a car the game stops drawing (culled, or another draw path while the world is
        // frozen) was named only before the viewer started (Catalunya's FTO, Silverstone's B.Giese: never loaded).
        auto sendName = [&](uint32_t nc, int ns) {
            const uint32_t list = Load32(base, nc + kCarSettingsList);
            if (list >= 0x40000000 && list < 0x80000000)
            {
                char text[256] = {};
                for (int i = 0; i < 255; i++)
                {
                    text[i] = char(base[list + i]);
                    if (!text[i])
                        break;
                }
                NamePacket n = {};
                memcpy(n.magic, "FM3N", 4);
                n.version = 2;
                n.car = nc;
                DriverName(base, nc, n.driver, sizeof(n.driver));
                n.metallic = strstr(text, "\\Metallic.xml") ? 1 : 0;
                if (const char* c = strstr(text, "\\ColorShaderSettings"))
                {
                    n.color = uint32_t(atoi(c + 20));
                    // the media name: the folder before \ColorShaderSettings
                    const char* end = c;
                    const char* start = end;
                    while (start > text && start[-1] != '\\')
                        start--;
                    const size_t len = std::min<size_t>(size_t(end - start), sizeof(n.name) - 1);
                    memcpy(n.name, start, len);
                }
                else if (const char* c2 = strstr(text, "\\ShaderSettings.xml"))
                {
                    // (no colour file in the list, 1 of 8 cars on AmalfiGP's Free Play grid: the car's own folder
                    // before \ShaderSettings.xml; colour 0, the viewer's default)
                    const char* start = c2;
                    while (start > text && start[-1] != '\\')
                        start--;
                    const size_t len = std::min<size_t>(size_t(c2 - start), sizeof(n.name) - 1);
                    memcpy(n.name, start, len);
                }
                static uint32_t logged[16] = {};
                if (logged[ns] != nc)
                {
                    logged[ns] = nc;
                    Log("live: car %08X settings \"%s\" -> FM3N \"%s\" colour %u driver \"%s\"", nc, text, n.name, n.color, n.driver);
                }
                n.time = p.time;
                sendto(s, reinterpret_cast<const char*>(&n), int(sizeof(n)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
                       int(sizeof(target.addr)));
            }
        };
        if (slot >= 0 && named[slot] != car)
        {
            named[slot] = car;
            namedAt[slot] = p.time;
            sendName(car, slot);
        }
        static double allAt = 0;
        if (p.time - allAt > 1.0)
        {
            allAt = p.time;
            for (int k = 0; k < 16; k++)
                if (named[k])
                {
                    namedAt[k] = p.time;
                    sendName(named[k], k);
                }
        }
    }
    // The player's engine ("FM3E"), at most every 4 ms (the car loop runs once per car per frame).
    SendEngine(base, s, target, p.time);
    SendProps(base, s, target, p.time);
    // (After the frame's camera: a viewer groups the car datagrams that follow an "FM3V" into that frame.)
    if (!tick)
        SendCar(base, s, target, p);
    LiveKnowCar(base, car);
    static uint32_t seen[16] = {};
    for (uint32_t& c : seen)
    {
        if (c == car)
            break;
        if (c == 0)
        {
            c = car;
            Log("live: car %08X at (%.3f %.3f %.3f); draw args r3 %08X r5 %08X r6 %08X r7 %08X r8 %08X r9 %08X r10 %08X", car, p.body[12], p.body[13],
                p.body[14], args[0], args[1], args[2], args[3], args[4], args[5], args[6]);
            break;
        }
    }
}

// The track the game loads ("FM3T", 2026-11-27, for stage B: the viewer loads the same track's scene): the last folder
// under Media\Tracks the game opened a file in (src/kernel/imports_io.cpp OpenFile), with its layout (Ribbon_NN) if
// the path had one; the menus' own scenes (UI*) are left out. Sent once a second with the camera.
#pragma pack(push, 1)
struct TrackPacket
{
    char magic[4]; // "FM3T"
    uint32_t version; // 1
    char track[32]; // the folder's name as the game wrote it, e.g. CrownJewel
    char ribbon[8]; // e.g. 04, or empty
    double time;
};
#pragma pack(pop)
static_assert(sizeof(TrackPacket) == 56, "live track packet layout");
namespace
{
SRWLOCK g_trackLock = SRWLOCK_INIT;
char g_track[32] = {}, g_ribbon[8] = {};
std::atomic<bool> g_lastUi{ true }; // (the last Media/Tracks folder opened was a menu's UI* scene; true until one opens)
}

void LiveTrackFileOpened(const char* guest)
{
    // (case-insensitive: "media/tracks/<track>/[ribbon_NN/]", with backslashes)
    const char* key = "\\media\\tracks\\";
    const size_t kn = strlen(key);
    const char* at = nullptr;
    for (const char* q = guest; *q; q++)
        if (_strnicmp(q, key, kn) == 0)
        {
            at = q + kn;
            break;
        }
    if (!at)
        return;
    const char* end = strchr(at, '\\');
    if (!end || end == at || size_t(end - at) >= sizeof(g_track))
        return;
    // (the kind of scene loaded last: a menu's own (UI*: the garage, the car showroom) or a real track (the pre-race
    // orbit and menu, then the race), for stage B: stage_b.cpp LiveRealTrackLoaded; the cars of the scene before are
    // forgotten when it changes)
    const bool ui = _strnicmp(at, "UI", 2) == 0;
    if (ui != g_lastUi.exchange(ui))
    {
        LiveResetCars();
        Log("live: %s scene loaded (%.*s)", ui ? "a menu's" : "a real track's", int(end - at), at);
    }
    if (ui)
        return;
    char track[32] = {}, ribbon[8] = {};
    memcpy(track, at, size_t(end - at));
    if (_strnicmp(end + 1, "Ribbon_", 7) == 0)
        for (int i = 0; i < 4 && isdigit(uint8_t(end[8 + i])); i++)
            ribbon[i] = end[8 + i];
    AcquireSRWLockExclusive(&g_trackLock);
    const bool newTrack = _stricmp(track, g_track) != 0;
    const bool changed = newTrack || (ribbon[0] && strcmp(ribbon, g_ribbon) != 0);
    if (newTrack)
        memcpy(g_track, track, sizeof(g_track));
    if (newTrack || ribbon[0])
        memcpy(g_ribbon, ribbon, sizeof(g_ribbon)); // (a new track's ribbon is known once a path names it)
    ReleaseSRWLockExclusive(&g_trackLock);
    if (changed)
        Log("live: track %s%s%s (FM3T)", track, ribbon[0] ? " ribbon " : "", ribbon);
    if (newTrack)
        LiveResetCars();
}

// A real track (not a menu's UI* scene) is what the game loaded last: the front end is then the pre-race orbit and
// menu, which stage B leaves to the viewer too (stage_b.cpp).
bool LiveRealTrackLoaded()
{
    AcquireSRWLockShared(&g_trackLock);
    const bool known = g_track[0] != 0;
    ReleaseSRWLockShared(&g_trackLock);
    return known && !g_lastUi.load();
}

// FM3_PHYS_REC=<file> (2026-12-16, research: where the logic step keeps the car's pose): from FM3_PHYS_REC_SKIP logic steps
// on (default 3600, ~10 s), FM3_PHYS_REC_N steps (default 1800) of the player's car, each: f64 time, u32 the physics object,
// u32 its known car, the car body's 64 bytes, the physics object's 8192 bytes and the car object's 16384 as guest memory (big-endian). With FM3_LIVE_TICK=1.
// FM3_NAN_REC=<file> (2026-12-17, research: imported tracks with generated AI lines lose AI cars, their physics turning
// NaN): the last 360 steps of every known car's physics object (8 KB each) kept in a ring; when a car's position first
// stops being finite, that car's ring (oldest first: per step f64 time, u32 physics object, then its 8192 bytes as guest
// memory) is written to the file, once per car (16 at most), and logged.
static void RecordNan(uint8_t* base, double time)
{
    static int state = 0;
    static FILE* f = nullptr;
    static std::vector<uint8_t> ring[16];
    static int head[16] = {}, filled[16] = {};
    static uint32_t ringPhys[16] = {};
    static bool done[16] = {};
    constexpr int kSteps = 360, kRec = 8 + 4 + 8192;
    if (state == 0)
    {
        char v[260] = {};
        state = GetEnvironmentVariableA("FM3_NAN_REC", v, sizeof(v)) && v[0] ? 2 : 1;
        if (state == 2)
        {
            f = fopen(v, "wb");
            state = f ? 2 : 1;
            Log("live: NaN record to %s: %s", v, f ? "open" : "FAILED");
        }
    }
    if (state != 2)
        return;
    for (int k = 0; k < 16; k++)
    {
        const uint32_t phys = g_knownPhys[k];
        if (!g_known[k] || phys < 0x40000000 || phys >= 0x80000000 || done[k])
            continue;
        if (ringPhys[k] != phys)
        {
            ring[k].assign(size_t(kSteps) * kRec, 0);
            head[k] = filled[k] = 0;
            ringPhys[k] = phys;
        }
        const float px = LoadF(base, phys + 2544), py = LoadF(base, phys + 2548), pz = LoadF(base, phys + 2552);
        uint8_t* r = ring[k].data() + size_t(head[k]) * kRec;
        memcpy(r, &time, 8);
        memcpy(r + 8, &phys, 4);
        memcpy(r + 12, base + phys, 8192);
        head[k] = (head[k] + 1) % kSteps;
        filled[k] = std::min(filled[k] + 1, kSteps);
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz))
        {
            done[k] = true;
            const uint32_t n = uint32_t(filled[k]);
            fwrite("FM3N", 4, 1, f);
            fwrite(&g_known[k], 4, 1, f);
            fwrite(&n, 4, 1, f);
            for (int i = 0; i < filled[k]; i++)
                fwrite(ring[k].data() + size_t((head[k] + kSteps - filled[k] + i) % kSteps) * kRec, kRec, 1, f);
            fflush(f);
            Log("live: NaN record: car %08X (physics %08X), its last %u steps written", g_known[k], phys, n);
        }
    }
}

static void RecordPhysics(uint8_t* base, double time, const float* view)
{
    static FILE* f = nullptr;
    static int state = 0; // 0 not read, 1 off, 2 on, 3 done
    static long skip = 3600, left = 1800;
    if (state == 0)
    {
        char v[260] = {}, n[32] = {};
        state = GetEnvironmentVariableA("FM3_PHYS_REC", v, sizeof(v)) && v[0] ? 2 : 1;
        if (state == 2)
        {
            if (GetEnvironmentVariableA("FM3_PHYS_REC_N", n, sizeof(n)) && n[0])
                left = atol(n);
            if (GetEnvironmentVariableA("FM3_PHYS_REC_SKIP", n, sizeof(n)) && n[0])
                skip = atol(n);
            f = fopen(v, "wb");
            state = f ? 2 : 1;
            Log("live: physics record to %s: %s", v, f ? "open" : "FAILED");
        }
    }
    if (state != 2)
        return;
    const uint32_t phys = g_playerPhysics.load();
    if (phys < 0x40000000 || phys >= 0x80000000)
        return;
    if (skip > 0)
    {
        skip--;
        return;
    }
    uint32_t car = 0;
    for (int k = 0; k < 16; k++)
        if (g_known[k] && g_knownPhys[k] == phys)
            car = g_known[k];
    static const uint8_t zero[64] = {};
    fwrite(&time, 8, 1, f);
    fwrite(view, 64, 1, f); // (the main view's camera matrix as sent, host floats)
    fwrite(&phys, 4, 1, f);
    fwrite(&car, 4, 1, f);
    fwrite(car ? base + car + kCarBody : zero, 64, 1, f);
    fwrite(base + phys, 8192, 1, f);
    static uint8_t none[16384] = {};
    fwrite(car ? base + car : none, 16384, 1, f); // (the car object itself)
    // (2026-12-17, the body's orientation at the logic rate: not in the 8 KB above) FM3_PHYS_REC_PTRS=<n>: also the
    // physics object's next 24 KB, and 2 KB at each of the first n distinct heap pointers found in the physics and car
    // objects at the first recorded step (the list fixed for the whole record, written once in front of each step's
    // blocks: u32 n, n x u32 address, then n x 2048 bytes)
    static int ptrN = -1;
    static uint32_t ptrs[256];
    if (ptrN < 0)
    {
        char n[32] = {};
        int want = GetEnvironmentVariableA("FM3_PHYS_REC_PTRS", n, sizeof(n)) && n[0] ? atoi(n) : 0;
        want = want < 0 ? 0 : want > 256 ? 256 : want;
        ptrN = 0;
        auto scan = [&](uint32_t obj, uint32_t bytes) {
            for (uint32_t o = 0; o + 4 <= bytes && ptrN < want; o += 4)
            {
                const uint32_t v = _byteswap_ulong(*reinterpret_cast<const uint32_t*>(base + obj + o));
                if (v < 0x40000000 || v >= 0x80000000 || (v & 3))
                    continue;
                if (v >= phys && v < phys + 32768)
                    continue; // (inside the physics object itself: recorded whole)
                if (car && v >= car && v < car + 16384)
                    continue;
                bool seen = false;
                for (int k = 0; k < ptrN && !seen; k++)
                    seen = ptrs[k] == v;
                if (!seen)
                    ptrs[ptrN++] = v;
            }
        };
        if (want > 0)
        {
            scan(phys, 32768);
            if (car)
                scan(car, 16384);
            Log("live: physics record: %d pointer targets of %d", ptrN, want);
        }
    }
    if (ptrN > 0)
    {
        fwrite(base + phys + 8192, 24576, 1, f);
        fwrite(&ptrN, 4, 1, f);
        fwrite(ptrs, 4, ptrN, f);
        for (int k = 0; k < ptrN; k++)
            fwrite(base + ptrs[k], 2048, 1, f);
    }
    if (--left <= 0)
    {
        fclose(f);
        f = nullptr;
        state = 3;
        Log("live: physics record done");
    }
}

void LiveCameraHandOff(uint8_t* base, uint32_t view)
{
    const Target& target = CurrentTarget();
    if (!target.on || !view)
        return;
    if (const SOCKET ds = Socket(); ds != INVALID_SOCKET)
        DamageFrame(base, ds, target, 0.0); // (every logic frame: its own clock; a still camera sends no new frames)
    {
        static ULONGLONG lastTrack = 0;
        const ULONGLONG now = GetTickCount64();
        if (now - lastTrack >= 1000)
        {
            lastTrack = now;
            TrackPacket t = {};
            memcpy(t.magic, "FM3T", 4);
            t.version = 1;
            AcquireSRWLockShared(&g_trackLock);
            memcpy(t.track, g_track, sizeof(t.track));
            memcpy(t.ribbon, g_ribbon, sizeof(t.ribbon));
            ReleaseSRWLockShared(&g_trackLock);
            t.time = double(now) / 1000.0;
            const SOCKET ts = Socket();
            if (t.track[0] && ts != INVALID_SOCKET)
                sendto(ts, reinterpret_cast<const char*>(&t), int(sizeof(t)), 0, reinterpret_cast<const sockaddr*>(&target.addr), int(sizeof(target.addr)));
        }
    }
    const uint32_t director = Load32(base, view + 4);
    if (!director)
        return;
    g_lastDirector.store(director);
    const SOCKET s = Socket();
    if (s == INVALID_SOCKET)
        return;
    static uint32_t seq = 0;
    Packet p = {};
    memcpy(p.magic, "FM3C", 4);
    p.version = 1;
    p.seq = ++seq;
    p.director = director;
    for (int i = 0; i < 16; i++)
    {
        const uint32_t bits = Load32(base, director + kDirectorView + i * 4);
        memcpy(&p.view[i], &bits, 4);
    }
    {
        const uint32_t bits = Load32(base, director + kDirectorFov);
        memcpy(&p.fov, &bits, 4);
    }
    const uint32_t camera = Load32(base, director + kDirectorActive);
    p.cameraVtable = camera ? Load32(base, camera) : 0;
    p.time = Seconds();
    // (Non-blocking and fire-and-forget: nobody listening, or a full buffer, costs nothing but the send call.)
    sendto(s, reinterpret_cast<const char*>(&p), int(sizeof(p)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
           int(sizeof(target.addr)));
    NotePhysClock(base);
    if (LiveTickActive())
    {
        // (FM3_LIVE_TICK) the frame from this logic step: the main view's camera as "FM3V", then every known car
        uint32_t main = g_tickDirector.load();
        if (!main)
        {
            g_tickDirector.store(director);
            main = director;
            Log("live: tick stream: camera and cars from the logic thread, director %08X", director);
        }
        if (director == main)
        {
            static uint32_t vseq = 0;
            Packet v = p;
            memcpy(v.magic, "FM3V", 4);
            v.seq = ++vseq;
            // (2026-12-17) the step's own moment, not the moment it was sent: the logic steps reach this point in bursts
            // (host times 2.5-3.06 ms apart for 5-95 %, only 5 % within 0.05 ms of 1/360 s), and the viewer interpolates and
            // extrapolates by these times. A step clock: +1/360 s a step, pulled 0.2 % a step towards the host clock (no
            // drift), started again after a pause or a gap over 50 ms. FM3_LIVE_STEPTIME=0: the host time as before.
            {
                static double stepT = 0.0;
                static std::atomic<ULONGLONG> stNext{ 0 };
                static std::atomic<bool> stOn{ true };
                if (const ULONGLONG nowMs = GetTickCount64(); nowMs >= stNext.load(std::memory_order_relaxed))
                {
                    stNext.store(nowMs + 250, std::memory_order_relaxed);
                    char ev[8] = {};
                    stOn.store(!(GetEnvironmentVariableA("FM3_LIVE_STEPTIME", ev, sizeof(ev)) && ev[0] == '0'), std::memory_order_relaxed);
                }
                if (stOn.load(std::memory_order_relaxed))
                {
                    stepT += 1.0 / 360.0;
                    if (std::fabs(stepT - p.time) > 0.05)
                        stepT = p.time;
                    stepT += 0.002 * (p.time - stepT);
                    v.time = stepT;
                }
            }
            sendto(s, reinterpret_cast<const char*>(&v), int(sizeof(v)), 0, reinterpret_cast<const sockaddr*>(&target.addr),
                   int(sizeof(target.addr)));
            SendKnownCars(base, s, target, v.time, 0, true);
            RecordPhysics(base, p.time, p.view);
            RecordNan(base, p.time);
            // (every 2 s: how many logic steps, and on how many of them the camera and the first known car moved)
            static uint32_t ticks = 0, camMoves = 0, carMoves[16] = {};
            static float lastView[16] = {}, lastCar[16][3] = {};
            static double since = 0.0;
            ticks++;
            camMoves += memcmp(lastView, v.view, sizeof(lastView)) != 0;
            memcpy(lastView, v.view, sizeof(lastView));
            if (const uint32_t ph = g_playerPhysics.load(); ph >= 0x40000000 && ph < 0x80000000)
            {
                static uint32_t lastPos[3] = {};
                uint32_t pos[3] = { Load32(base, ph + 2544), Load32(base, ph + 2548), Load32(base, ph + 2552) };
                g_tickPhysMoves += memcmp(lastPos, pos, sizeof(pos)) != 0;
                memcpy(lastPos, pos, sizeof(pos));
            }
            for (int k = 0; k < 16; k++)
                if (const uint32_t car = g_known[k])
                {
                    float pos[3];
                    for (int i = 0; i < 3; i++)
                    {
                        const uint32_t b = Load32(base, car + kCarBody + (12 + i) * 4);
                        memcpy(&pos[i], &b, 4);
                    }
                    carMoves[k] += memcmp(lastCar[k], pos, sizeof(pos)) != 0;
                    memcpy(lastCar[k], pos, sizeof(pos));
                }
            if (since == 0.0)
                since = p.time;
            if (p.time - since >= 2.0)
            {
                const double dt = p.time - since;
                char moves[160] = {};
                size_t at = 0;
                for (int k = 0; k < 16 && at + 8 < sizeof(moves); k++)
                    if (g_known[k])
                        at += size_t(snprintf(moves + at, sizeof(moves) - at, " %.0f", carMoves[k] / dt));
                Log("live: tick stream: %.0f steps a second, the camera moved on %.0f, each known car on:%s", ticks / dt, camMoves / dt, moves);
                // (diagnostic, 2026-12-06: the player's physics object, where the logic step keeps the car: does its
                // position (+2544) change every step, and where is its orientation? Rotation candidates logged once, with
                // the drawn body's rows to compare)
                Log("live: tick stream: the player's physics position moved on %.0f a second", g_tickPhysMoves / dt);
                g_tickPhysMoves = 0;
                static int scans = 0;
                if (const uint32_t phys = g_playerPhysics.load(); phys >= 0x40000000 && phys < 0x80000000 && scans < 2 && p.time > 0)
                {
                    static int logs = 0;
                    if (++logs >= 6)
                    {
                        scans++;
                        auto ff = [&](uint32_t a) {
                            const uint32_t b = Load32(base, a);
                            float x;
                            memcpy(&x, &b, 4);
                            return x;
                        };
                        Log("live: physics scan %08X: position (%.3f %.3f %.3f)", phys, ff(phys + 2544), ff(phys + 2548), ff(phys + 2552));
                        for (int k = 0; k < 16; k++)
                            if (g_known[k] && g_knownPhys[k] == phys)
                                Log("live: physics scan: the drawn body rows (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f) at (%.3f %.3f %.3f)",
                                    ff(g_known[k] + kCarBody), ff(g_known[k] + kCarBody + 4), ff(g_known[k] + kCarBody + 8),
                                    ff(g_known[k] + kCarBody + 16), ff(g_known[k] + kCarBody + 20), ff(g_known[k] + kCarBody + 24),
                                    ff(g_known[k] + kCarBody + 32), ff(g_known[k] + kCarBody + 36), ff(g_known[k] + kCarBody + 40),
                                    ff(g_known[k] + kCarBody + 48), ff(g_known[k] + kCarBody + 52), ff(g_known[k] + kCarBody + 56));
                        for (uint32_t stride : { 12u, 16u })
                            for (uint32_t o = 0; o + 3 * stride <= 0x1800; o += 4)
                            {
                                float r[3][3];
                                bool ok = true;
                                for (int i = 0; i < 3 && ok; i++)
                                {
                                    for (int j = 0; j < 3; j++)
                                        r[i][j] = ff(phys + o + i * stride + j * 4);
                                    const float n = r[i][0] * r[i][0] + r[i][1] * r[i][1] + r[i][2] * r[i][2];
                                    ok = std::isfinite(n) && fabsf(n - 1.0f) < 0.01f;
                                }
                                if (!ok)
                                    continue;
                                const float d01 = r[0][0] * r[1][0] + r[0][1] * r[1][1] + r[0][2] * r[1][2];
                                const float d12 = r[1][0] * r[2][0] + r[1][1] * r[2][1] + r[1][2] * r[2][2];
                                if (fabsf(d01) > 0.01f || fabsf(d12) > 0.01f || fabsf(r[0][0]) > 0.999f || fabsf(r[1][1]) > 0.999f)
                                    continue; // (not orthonormal, or an identity-like one)
                                Log("live: physics scan +%u stride %u: (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f)", o, stride,
                                    r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2], r[2][0], r[2][1], r[2][2]);
                            }
                    }
                }
                ticks = camMoves = 0;
                memset(carMoves, 0, sizeof(carMoves));
                since = p.time;
            }
        }
    }
    // Each director once in the log (the player view, the rear-view mirror, ...), with its first matrix.
    static uint32_t seen[8] = {};
    for (uint32_t& d : seen)
    {
        if (d == director)
            break;
        if (d == 0)
        {
            d = director;
            Log("live: director %08X camera vtable %08X fov %.2f deg, view row 3 (%.3f %.3f %.3f)", director, p.cameraVtable,
                p.fov * 57.29578f, p.view[12], p.view[13], p.view[14]);
            break;
        }
    }
}
