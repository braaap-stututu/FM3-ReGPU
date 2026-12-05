// One window with the Godot viewer (2026-12-05, user request: "one window, Godot GUI / HUD"): FM3_GODOT_WINDOW=1
// (frame-ir's play-godot.cmd sets it with stage B). The game's own window is made without taking the focus and is
// hidden once ReGPU opened it: the player sees only the Godot viewer, which shows the game's menus through ReGPU's
// frame feed and draws the races itself. The game keeps rendering (the feed, its HUD / menus) and its input:
//   - keyboard: counted while the game's or a Godot process's window is in front (imports_xam.cpp
//     GameWindowHasFocus; FM3_INPUT_BACKGROUND still means any window);
//   - pads and wheels: read as before (they never needed the focus).
// Closing the Godot window closes the game: once a Godot process was seen, the game posts WM_CLOSE to its own window
// when none has run for 3 s (the normal close: it saves on exit).
#include <windows.h>
#include <tlhelp32.h>

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <thread>

#include "log.h"

namespace
{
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
        return v && *v && strcmp(v, "0") != 0;
    }();
    return on;
}

// The window in front belongs to a Godot process (the viewer): keyboard input counts then, in FM3_GODOT_WINDOW mode.
bool GodotWindowInFront()
{
    if (!GodotWindowMode())
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid && ProcessIsGodot(pid);
}

// The window the mouse points into (input/mouse.cpp, FM3_GODOT_WINDOW): the Godot viewer's, while in front (it shows
// the game's picture at the same aspect, centred, as the game's window does); none otherwise.
HWND GodotPointerWindow()
{
    const HWND f = GetForegroundWindow();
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
        Log("godot window: the game's window hidden (FM3_GODOT_WINDOW): the Godot viewer is the window to use");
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
