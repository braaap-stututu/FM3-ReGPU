// One window with the Godot viewer (2026-12-05, user request: "one window, Godot GUI / HUD"): FM3_GODOT_WINDOW=1
// (frame-ir's play-godot.cmd sets it with stage B). The game's own window is made without taking the focus and is
// hidden once ReGPU opened it: the player sees only the Godot viewer, which shows the game's menus through ReGPU's
// frame feed and draws the races itself. The game keeps rendering (the feed, its HUD / menus) and its input:
//   - keyboard: counted while the game's or a Godot process's window is in front (imports_xam.cpp
//     GameWindowHasFocus; FM3_INPUT_BACKGROUND still means any window);
//   - pads and wheels: read as before (they never needed the focus).
// Closing the Godot window closes the game: once a Godot process was seen, the game posts WM_CLOSE to its own window
// when none has run for 3 s (the normal close: it saves on exit).
//
// In one process (2026-12-05, user: "go on" after the LibGodot measurements; FM3_GODOT_INPROC=1, implies
// FM3_GODOT_WINDOW): the game loads Godot built as a library (FM3_LIBGODOT = its DLL, frame-ir tools\libhost) on a
// thread of its own, with the viewer's command line (FM3_GODOT_ARGS, Godot's arguments as for its exe), and drives its
// frames there (GodotInstance.start / iteration through the GDExtension interface, as tools\libhost\libhost.cpp). The
// data still goes over the loopback stream and the frame feed file as between two processes (a first step); input
// counts while the game's own Godot window is in front; closing it closes the game.
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib") // (CommandLineToArgvW)
#include <tlhelp32.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>

#include "log.h"

namespace
{
std::atomic<bool> g_inprocRunning{ false }; // the Godot instance in this process runs (FM3_GODOT_INPROC)
std::atomic<HWND> g_gameHwnd{ nullptr };    // the game's own (hidden) window

bool InProcMode()
{
    static const bool on = [] {
        const char* v = getenv("FM3_GODOT_INPROC");
        return v && *v && strcmp(v, "0") != 0;
    }();
    return on;
}

// A window of this process other than the game's: the Godot viewer's, in one process.
bool OwnGodotWindow(HWND h)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return InProcMode() && h && pid == GetCurrentProcessId() && h != g_gameHwnd.load();
}

// --- LibGodot (the few GDExtension types used: core/extension/gdextension_interface.gen.h, Godot 4.7.2) ---
typedef void (*GdFn)();
typedef GdFn (*GdGetProc)(const char*);
struct GdInit
{
    int minimum_initialization_level;
    void* userdata;
    void (*initialize)(void*, int);
    void (*deinitialize)(void*, int);
};
typedef uint8_t (*GdInitFn)(GdGetProc, void*, GdInit*);
typedef void* (*GdCreate)(int, char**, GdInitFn);
typedef void (*GdStringName)(void*, const char*, uint8_t);
typedef void* (*GdGetBind)(const void*, const void*, int64_t);
typedef void (*GdPtrcall)(void*, void*, const void* const*, void*);
GdGetProc g_gdGetProc = nullptr;
void GdNoLevel(void*, int) {}
uint8_t GdInitCb(GdGetProc getProc, void*, GdInit* init)
{
    g_gdGetProc = getProc;
    init->minimum_initialization_level = 0;
    init->userdata = nullptr;
    init->initialize = GdNoLevel;
    init->deinitialize = GdNoLevel;
    return 1;
}

std::string Utf8(const wchar_t* w)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1)
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

// The Godot thread: create the instance, start it, run its frames until it quits, then close the game.
void RunGodotInProc()
{
    wchar_t dll[MAX_PATH * 2] = {};
    if (!GetEnvironmentVariableW(L"FM3_LIBGODOT", dll, MAX_PATH * 2))
    {
        Log("godot in process: FM3_LIBGODOT (the Godot DLL) is not set");
        return;
    }
    std::vector<wchar_t> cmd(32768);
    const DWORD n = GetEnvironmentVariableW(L"FM3_GODOT_ARGS", cmd.data(), DWORD(cmd.size()));
    std::wstring line = std::wstring(L"\"") + dll + L"\" " + (n ? cmd.data() : L"");
    int argc = 0;
    LPWSTR* wargv = CommandLineToArgvW(line.c_str(), &argc);
    std::vector<std::string> args;
    for (int i = 0; i < argc; i++)
        args.push_back(Utf8(wargv[i]));
    LocalFree(wargv);
    std::vector<char*> argv;
    for (auto& a : args)
        argv.push_back(a.data());
    argv.push_back(nullptr);
    const auto t0 = GetTickCount64();
    HMODULE lib = LoadLibraryW(dll);
    auto create = lib ? reinterpret_cast<GdCreate>(GetProcAddress(lib, "libgodot_create_godot_instance")) : nullptr;
    if (!create)
    {
        Log("godot in process: cannot load %s (error %lu)", Utf8(dll).c_str(), GetLastError());
        return;
    }
    // (Godot's --path makes its project folder the process's working directory: in one process the game's relative paths
    // went there too (ReGPU's frame feed wrote frame-ir\godot\frame_feed.bin, the viewer never saw the menus,
    // 2026-12-05). The game's directory is put back after Godot's setup and start; Godot resolves res:// itself)
    wchar_t cwd[MAX_PATH * 2] = {};
    GetCurrentDirectoryW(MAX_PATH * 2, cwd);
    void* inst = create(int(args.size()), argv.data(), GdInitCb);
    SetCurrentDirectoryW(cwd);
    if (!inst || !g_gdGetProc)
    {
        Log("godot in process: the Godot instance was not created (its arguments: %s)", Utf8(line.c_str()).c_str());
        return;
    }
    auto snew = reinterpret_cast<GdStringName>(g_gdGetProc("string_name_new_with_latin1_chars"));
    auto getBind = reinterpret_cast<GdGetBind>(g_gdGetProc("classdb_get_method_bind"));
    auto ptrcall = reinterpret_cast<GdPtrcall>(g_gdGetProc("object_method_bind_ptrcall"));
    uint64_t cls = 0, mStart = 0, mIter = 0;
    snew(&cls, "GodotInstance", 1);
    snew(&mStart, "start", 1);
    snew(&mIter, "iteration", 1);
    void* start = getBind(&cls, &mStart, 2240911060); // (bool start(), bool iteration(): --dump-extension-api 4.7.2)
    void* iter = getBind(&cls, &mIter, 2240911060);
    uint8_t ok = 0;
    if (start)
        ptrcall(start, inst, nullptr, &ok);
    SetCurrentDirectoryW(cwd);
    if (!ok || !iter)
    {
        Log("godot in process: GodotInstance.start failed");
        return;
    }
    Log("godot in process: Godot started from %s in %llu ms", Utf8(dll).c_str(), GetTickCount64() - t0);
    g_inprocRunning = true;
    // (2026-12-07) Windows marked Godot's window "not responding" (IsHungAppWindow, its IME windows too) although this
    // thread runs Godot's loop and its pump every frame: Godot 4.7's pump only peeks message ranges (it leaves WM_INPUT,
    // WM_MOUSEMOVE and WM_NCMOUSEMOVE to their own reads). One unfiltered look a frame that removes nothing: the
    // queue counts as checked. FM3_GODOT_PEEK=0: without it (as before).
    char pk[4] = {};
    const bool peek = !(GetEnvironmentVariableA("FM3_GODOT_PEEK", pk, sizeof(pk)) && pk[0] == '0');
    for (;;)
    {
        if (peek)
        {
            MSG m;
            PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
        }
        uint8_t quit = 0;
        ptrcall(iter, inst, nullptr, &quit);
        if (quit)
            break;
    }
    g_inprocRunning = false;
    Log("godot in process: the viewer quit: closing the game");
    if (HWND h = g_gameHwnd.load())
        PostMessageW(h, WM_CLOSE, 0, 0);
    // (the instance is not destroyed: the game is closing, and Godot's cleanup on this thread raced its exit)
}

bool ProcessIsGodot(DWORD pid)
{
    static DWORD lastPid = 0;
    static bool lastResult = false;
    if (pid == lastPid)
        return lastResult;
    bool godot = false;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))
    {
        wchar_t path[MAX_PATH] = {};
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &n))
        {
            const wchar_t* name = wcsrchr(path, L'\\');
            name = name ? name + 1 : path;
            godot = _wcsnicmp(name, L"Godot", 5) == 0;
        }
        CloseHandle(h);
    }
    lastPid = pid;
    lastResult = godot;
    return godot;
}

bool AnyGodotRunning()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = _wcsnicmp(e.szExeFile, L"Godot", 5) == 0;
    CloseHandle(snap);
    return found;
}

HWND FindGameWindow()
{
    struct Find
    {
        HWND hwnd = nullptr;
    } find;
    EnumWindows(
        [](HWND h, LPARAM p) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            wchar_t cls[16] = {};
            if (pid == GetCurrentProcessId() && GetClassNameW(h, cls, 16) && !wcscmp(cls, L"regpu"))
            {
                reinterpret_cast<Find*>(p)->hwnd = h;
                return FALSE;
            }
            return TRUE;
        },
        LPARAM(&find));
    return find.hwnd;
}
}

bool GodotWindowMode()
{
    static const bool on = [] {
        const char* v = getenv("FM3_GODOT_WINDOW");
        return (v && *v && strcmp(v, "0") != 0) || InProcMode();
    }();
    return on;
}

// The window in front belongs to a Godot process (the viewer): keyboard input counts then, in FM3_GODOT_WINDOW mode.
bool GodotWindowInFront()
{
    if (!GodotWindowMode())
        return false;
    const HWND f = GetForegroundWindow();
    if (OwnGodotWindow(f))
        return true;
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    return pid && ProcessIsGodot(pid);
}

// The window the mouse points into (input/mouse.cpp, FM3_GODOT_WINDOW): the Godot viewer's, while in front (it shows
// the game's picture at the same aspect, centred, as the game's window does); none otherwise.
HWND GodotPointerWindow()
{
    const HWND f = GetForegroundWindow();
    if (OwnGodotWindow(f))
        return f;
    DWORD pid = 0;
    GetWindowThreadProcessId(f, &pid);
    return pid && ProcessIsGodot(pid) ? f : nullptr;
}

// After regpu::Start (gpu_host.cpp): hide the game's window, then close the game once the Godot viewer is gone.
void StartGodotWindow()
{
    if (!GodotWindowMode())
        return;
    std::thread([] {
        HWND hwnd = nullptr;
        for (int i = 0; i < 400 && !hwnd; i++)
        {
            hwnd = FindGameWindow();
            if (!hwnd || !IsWindowVisible(hwnd))
            {
                hwnd = nullptr;
                Sleep(50);
            }
        }
        if (!hwnd)
        {
            Log("godot window: the game's window was not found; left as it is");
            return;
        }
        ShowWindow(hwnd, SW_HIDE);
        g_gameHwnd = hwnd;
        Log("godot window: the game's window hidden (FM3_GODOT_WINDOW): the Godot viewer is the window to use");
        if (InProcMode())
        {
            // (one process: Godot runs on its own thread here; it closes the game when it quits, so no watch below)
            std::thread(RunGodotInProc).detach();
            for (;;)
            {
                Sleep(1000);
                if (IsWindowVisible(hwnd))
                    ShowWindow(hwnd, SW_HIDE);
            }
        }
        bool seen = false;
        int goneFor = 0;
        for (;;)
        {
            Sleep(1000);
            if (IsWindowVisible(hwnd))
                ShowWindow(hwnd, SW_HIDE); // (ReGPU may show it again, e.g. on a mode change)
            if (AnyGodotRunning())
            {
                if (!seen)
                    Log("godot window: the Godot viewer is running");
                seen = true;
                goneFor = 0;
            }
            else if (seen && ++goneFor >= 3)
            {
                Log("godot window: the Godot viewer closed: closing the game");
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return;
            }
        }
    }).detach();
}
