// umvc3_framestepper.cpp
// UMvC3 Frame Advance Mod
#include "utils/MemoryMgr.h"
#include <Windows.h>

// Addresses
uint64_t sMvc3MainPtr = 0x140E177E8; // umvc3.exe+E177E8

// Offsets
static constexpr uintptr_t mFps_offset = 0x50;

// Config
static int KEY_PAUSE = VK_F1;
static int KEY_ADVANCE = VK_F2;

static bool isPaused = false;

static float* GetMFps()
{
    uintptr_t sMvc3Main = *(uintptr_t*)sMvc3MainPtr;
    return (float*)(sMvc3Main + mFps_offset);
}

void LoadConfig()
{
    wchar_t iniPath[MAX_PATH];
    GetModuleFileNameW(nullptr, iniPath, MAX_PATH);
    wcsrchr(iniPath, L'\\')[1] = L'\0';
    wcscat(iniPath, L"FrameStepper.ini");

    KEY_PAUSE = GetPrivateProfileIntW(L"Keybinds", L"PauseKey", VK_F1, iniPath);
    KEY_ADVANCE = GetPrivateProfileIntW(L"Keybinds", L"AdvanceKey", VK_F2, iniPath);
}

DWORD WINAPI InputThread(LPVOID)
{
    while (true)
    {
        float* mFps = GetMFps();

        // Toggle pause
        if (GetAsyncKeyState(KEY_PAUSE) & 1)
        {
            isPaused = !isPaused;
            *mFps = isPaused ? 0.0f : 60.0f;
        }

        // Advance one frame while paused
        if (isPaused && (GetAsyncKeyState(KEY_ADVANCE) & 1))
        {
            *mFps = 60.0f;
            Sleep(16);
            *mFps = 0.0f;
        }

        Sleep(1);
    }
    return 0;
}

void OnInitializeHook()
{
    LoadConfig();
    CreateThread(nullptr, 0, InputThread, nullptr, 0, nullptr);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, (LPTHREAD_START_ROUTINE)OnInitializeHook, hModule, 0, nullptr);
        break;
    }
    return TRUE;
}