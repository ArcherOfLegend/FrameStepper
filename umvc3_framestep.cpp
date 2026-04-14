// umvc3_framestepper.cpp
// UMvC3 Frame Advance Mod
#include "utils/MemoryMgr.h"
#include <Windows.h>

// Addresses
uint64_t sMvc3MainPtr = 0x140E177E8; // umvc3.exe+E177E8
uint64_t sMvc3ManagerPtr = 0x140D510A0; // umvc3.exe+D510A0
uint64_t sCharacterPtr = 0x140D44A70; // umvc3.exe+D44A70

// Offsets
static constexpr uintptr_t mFps_offset = 0x50;
static constexpr uintptr_t BattleSetting_offset = 0x40;
static constexpr uintptr_t GameMode_offset = 0x34C;
static constexpr uintptr_t P1ChrNode_offset = 0x58;

// Config
static int KEY_PAUSE = VK_F1;
static int KEY_ADVANCE = VK_F2;

static bool isPaused = false;

static float* GetMFps()
{
    uintptr_t sMvc3Main = *(uintptr_t*)sMvc3MainPtr;
    return (float*)(sMvc3Main + mFps_offset);
}

bool IsTrainingMode()
{
    uint64_t sMvc3Manager = *(uint64_t*)sMvc3ManagerPtr;
    if (!sMvc3Manager) return false;
    uint64_t sBattleSetting = *(uint64_t*)(sMvc3Manager + BattleSetting_offset);
    if (!sBattleSetting) return false;
    int GameMode = *(int*)(sBattleSetting + GameMode_offset);
    if (GameMode != 5) return false;

    // Check if in match
    uint64_t sCharacter = *(uint64_t*)sCharacterPtr;
    if (!sCharacter) return false;
    uint64_t P1ChrNode = *(uint64_t*)(sCharacter + P1ChrNode_offset);
    return P1ChrNode != 0;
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
        if (!IsTrainingMode())
        {
            // If we were paused and left training mode, restore fps
            if (isPaused)
            {
                isPaused = false;
                *GetMFps() = 60.0f;
            }
            Sleep(1);
            continue;
        }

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