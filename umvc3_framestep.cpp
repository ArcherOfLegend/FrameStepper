// umvc3_framestepper.cpp
// UMvC3 Frame Advance Mod
// Massive thanks to Gneiss and EternalYoshi for making it possible
#include "utils/addr.h"
#include "utils/MemoryMgr.h"
#include "utils/Trampoline.h"
#include "utils/Patterns.h"
#include <Windows.h>

using namespace Memory::VP;

// Addresses
uint64_t sMvc3MainPtr = 0x140E177E8; // umvc3.exe+E177E8
uint64_t sMvc3ManagerPtr = 0x140D510A0; // umvc3.exe+D510A0
uint64_t sCharacterPtr = 0x140D44A70; // umvc3.exe+D44A70
uint64_t sGameConfigPtr = 0x140D50F88; // umvc3.exe+D50F88
uint64_t ShowLoadingAddr = 0x140253380; // spawns uUiPreMenu popup
uint64_t SetTextFunc = 0x1402CE750; // sets popup text via MSD message ID

// vtable entry for sMvc3Main::move
static constexpr uintptr_t MOVE_VTABLE_ENTRY = 0x140B091F0;

// Hook site: CALL at umvc3.exe+31CD59 calls sub_1402CE750
static constexpr uintptr_t HOOK_CALL_SITE = 0x14031CD59;

// Offsets from sMvc3Manager
static constexpr uintptr_t BattleSetting_offset = 0x40;
static constexpr uintptr_t GameMode_offset = 0x34C;

// Offsets from sCharacter
static constexpr uintptr_t P1ChrNode_offset = 0x58;

// Message IDs (0-indexed from ColorExpand msg_sys_menu_en.msd)
static constexpr int32_t MSG_NOW_LOADING = 0x762; // "NOW LOADING"
static constexpr int32_t MSG_PAUSED = 0xC59; // "PAUSED"

// Config
static int KEY_PAUSE = VK_F1;
static int KEY_ADVANCE = VK_F2;

static bool isPaused = false;
static bool advanceFrame = false;

typedef void(__fastcall* Move_t)(void*);
Move_t oMove = nullptr;

void __fastcall HookedMove(void* sMvc3Main)
{
    if (isPaused)
    {
        if (advanceFrame)
        {
            advanceFrame = false;
            oMove(sMvc3Main);
        }
        return;
    }
    oMove(sMvc3Main);
}

bool IsTrainingMode()
{
    uint64_t sMvc3Manager = *(uint64_t*)sMvc3ManagerPtr;
    if (!sMvc3Manager) return false;
    uint64_t sBattleSetting = *(uint64_t*)(sMvc3Manager + BattleSetting_offset);
    if (!sBattleSetting) return false;
    int GameMode = *(int*)(sBattleSetting + GameMode_offset);
    if (GameMode != 5) return false;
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
    wcscat(iniPath, L"umvc3_framestep.ini");

    KEY_PAUSE = GetPrivateProfileIntW(L"Keybinds", L"PauseKey", VK_F1, iniPath);
    KEY_ADVANCE = GetPrivateProfileIntW(L"Keybinds", L"AdvanceKey", VK_F2, iniPath);
}

int64_t __fastcall HookedSetText(uint64_t fontWidget, int32_t msgID)
{
    if (msgID == MSG_NOW_LOADING && isPaused)
        msgID = MSG_PAUSED;

    typedef int64_t(__fastcall* SetText_t)(uint64_t, int32_t);
    return ((SetText_t)SetTextFunc)(fontWidget, msgID);
}

void ShowPopup()
{
    uint64_t sGameConfig = *(uint64_t*)sGameConfigPtr;
    if (!sGameConfig) return;
    typedef void(__fastcall* ShowLoading_t)(uint64_t);
    ((ShowLoading_t)ShowLoadingAddr)(sGameConfig);
}

DWORD WINAPI InputThread(LPVOID)
{
    while (true)
    {
        if (!IsTrainingMode())
        {
            if (isPaused)
                isPaused = false;
            Sleep(1);
            continue;
        }

        // Toggle pause
        if (GetAsyncKeyState(KEY_PAUSE) & 1)
        {
            isPaused = !isPaused;
            if (isPaused)
                ShowPopup();
        }

        // Advance one frame while paused
        if (isPaused && (GetAsyncKeyState(KEY_ADVANCE) & 1))
            advanceFrame = true;

        Sleep(1);
    }
    return 0;
}

void OnInitializeHook()
{
    LoadConfig();

    // Hook sMvc3Main::move via vtable patch
    oMove = (Move_t)(*(uintptr_t*)MOVE_VTABLE_ENTRY);
    Patch((void*)MOVE_VTABLE_ENTRY, (uintptr_t)HookedMove);

    // Hook SetText call site for PAUSED indicator
    Trampoline* tramp = Trampoline::MakeTrampoline(GetModuleHandle(nullptr));
    InjectHook(HOOK_CALL_SITE, tramp->Jump(HookedSetText), HookType::Call);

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