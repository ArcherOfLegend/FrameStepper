// umvc3_framestepper.cpp
// UMvC3 Frame Advance Mod
// Massive thanks to Gneiss and EternalYoshi for making it possible
#include "utils/addr.h"
#include "utils/MemoryMgr.h"
#include "utils/Trampoline.h"
#include "utils/Patterns.h"
#include <Windows.h>
#include <cwchar>
#include <cwctype>

using namespace Memory::VP;

// Globals
uint64_t sMvc3MainPtr = 0x140E177E8; // umvc3.exe+E177E8 (also g_sMain)
uint64_t sMvc3ManagerPtr = 0x140D510A0; // umvc3.exe+D510A0
uint64_t sCharacterPtr = 0x140D44A70; // umvc3.exe+D44A70
uint64_t sUnitPtr = 0x140E17698; // umvc3.exe+E17698
uint64_t sPadPtr = 0x140E174B8; // umvc3.exe+E174B8, what sPad::getInstance (0x140001B00) returns

// Game functions
uint64_t SetTextFunc = 0x1402CE750; // sets popup text via MSD message ID
uint64_t GetEffectivePauseAddr = 0x140006BA0; // sGameUI::getEffectivePause(sGameUi*)
uint64_t KeyTriggeredAddr = 0x1402B3DC0; // sPad::isKeyboardKeyTriggered(sPad*, vk, bypassGate)
uint64_t KeyHeldAddr = 0x1402B3D00; // sPad::isKeyboardKeyHeld(sPad*, vk, bypassGate)
uint64_t IsAliveAddr = 0x140001B80; // MtObject::isAliveState(MtObject*)
uint64_t AddBottomAddr = 0x14051A6B0; // sUnit::addBottom(sUnit*, line, cUnit*, mask)
uint64_t SchedGetFrameAddr = 0x1401F8A70; // uScheduler::getFrame
uint64_t SchedSetFrameAddr = 0x1401F8D00; // uScheduler::setFrame
uint64_t PopupNewAddr = 0x14031CC30; // uSaveDataAccess::operator new(size, align)
uint64_t PopupCtorAddr = 0x14031CBC0; // uSaveDataAccess::ctor(this, mode)
uint64_t PopupPhase3Addr = 0x14031D200; // uSaveDataAccess hold phase, loops while the save flag is set

// vtable entry for sMvc3Main::move
static constexpr uintptr_t MOVE_VTABLE_ENTRY = 0x140B091F0;

// CALL at umvc3.exe+31CD59 (uSaveDataAccess text update) calls sub_1402CE750
static constexpr uintptr_t SETTEXT_CALL_SITE = 0x14031CD59;
// CALL at umvc3.exe+31CF2F (uSaveDataAccess::update) calls the hold phase
static constexpr uintptr_t PHASE3_CALL_SITE = 0x14031CF2F;

// Offsets from sMvc3Manager
static constexpr uintptr_t BattleSetting_offset = 0x40;
static constexpr uintptr_t GameUi_offset = 0x80;
static constexpr uintptr_t GameMode_offset = 0x34C;

// Offsets from sCharacter
static constexpr uintptr_t P1ChrNode_offset = 0x58;

// sUnit MoveLine layout (sUnit + 0x38 + line * 0x30), flags dword at +0x10, bit 1 = paused.
// sUnit::moveLine and sUnit::moveAfterLine both skip a line with that bit set.
static constexpr uintptr_t MoveLine_flags_offset = 0x48;
static constexpr uintptr_t MoveLine_stride = 0x30;
static constexpr uint32_t MoveLine_pause_bit = 0x2;

// sPad slots: sPad + 0x58 + slot * 0x2E0. Hardware button masks per slot.
// 0x1402B3B80 reads the same trigger field (with a keyboard special case for P1).
static constexpr uintptr_t PadOn_offset = 0x1BC; // held this frame
static constexpr uintptr_t PadTrg_offset = 0x1C4; // newly pressed this frame
static constexpr uintptr_t PadSlot_stride = 0x2E0;
static constexpr int PadSlot_count = 4;
// P1 input source, set each tick by FUN_1402B42C0 (sMvc3Pad): 1 = P1 reads its pad, 0 = keyboard.
// Any keyboard key going down sets it to 0, and only a new pad press sets it back to 1.
// sPad::getPlayerInput_withSOCDClean returns keyboard-only input for P1 while it is 0.
static constexpr uintptr_t PadP1Source_offset = 0xC30;

// uSaveDataAccess layout
static constexpr uintptr_t Popup_size = 0xB0;
static constexpr uintptr_t Popup_align = 0x10;
static constexpr uintptr_t Popup_scheduler = 0x48;
static constexpr uintptr_t Popup_font = 0x68;
static constexpr int32_t Popup_mode_loading = 1; // makes the game request MSG_NOW_LOADING each update
static constexpr uint32_t Popup_line = 0x18; // UI line, stays live while gameplay lines are paused
// Scheduler frames, same values the game's hold phase uses
static constexpr uint32_t Popup_loop_start = 0x27;
static constexpr uint32_t Popup_loop_end = 0x62;
static constexpr uint32_t Popup_outro = 100;

// Message IDs (0-indexed from ColorExpand msg_sys_menu_*.msd)
static constexpr int32_t MSG_NOW_LOADING = 0x762; // "NOW LOADING"
static constexpr int32_t MSG_PAUSED = 0xC59; // "PAUSED!" (appended entry)

// XInput buttons as sPad stores them (from sPad::cnvX360Pad)
static constexpr uint32_t PAD_BACK = 0x1;
static constexpr uint32_t PAD_L3 = 0x2;
static constexpr uint32_t PAD_R3 = 0x4;
static constexpr uint32_t PAD_START = 0x8;
static constexpr uint32_t PAD_UP = 0x10;
static constexpr uint32_t PAD_RIGHT = 0x20;
static constexpr uint32_t PAD_DOWN = 0x40;
static constexpr uint32_t PAD_LEFT = 0x80;
static constexpr uint32_t PAD_LB = 0x100;
static constexpr uint32_t PAD_RB = 0x200;
static constexpr uint32_t PAD_LT = 0x400;
static constexpr uint32_t PAD_RT = 0x800;
static constexpr uint32_t PAD_Y = 0x1000;
static constexpr uint32_t PAD_B = 0x2000;
static constexpr uint32_t PAD_A = 0x4000;
static constexpr uint32_t PAD_X = 0x8000;

struct ButtonName { const wchar_t* name; uint32_t bit; };
static const ButtonName BUTTON_NAMES[] = {
    { L"A", PAD_A }, { L"B", PAD_B }, { L"X", PAD_X }, { L"Y", PAD_Y },
    { L"CROSS", PAD_A }, { L"CIRCLE", PAD_B }, { L"SQUARE", PAD_X }, { L"TRIANGLE", PAD_Y },
    { L"LB", PAD_LB }, { L"RB", PAD_RB }, { L"LT", PAD_LT }, { L"RT", PAD_RT },
    { L"L1", PAD_LB }, { L"R1", PAD_RB }, { L"L2", PAD_LT }, { L"R2", PAD_RT },
    { L"L3", PAD_L3 }, { L"R3", PAD_R3 }, { L"LS", PAD_L3 }, { L"RS", PAD_R3 },
    { L"START", PAD_START }, { L"BACK", PAD_BACK }, { L"SELECT", PAD_BACK },
    { L"UP", PAD_UP }, { L"DOWN", PAD_DOWN }, { L"LEFT", PAD_LEFT }, { L"RIGHT", PAD_RIGHT },
};

// Config
static int KEY_PAUSE = VK_F1;
static int KEY_ADVANCE = VK_F2;
static uint32_t PAD_PAUSE = PAD_L3;
static uint32_t PAD_ADVANCE = PAD_R3;
static int PAD_SLOT = -1; // -1 = any pad
static int HOLD_DELAY = 15; // frames advance must be held before it starts repeating
static int HOLD_INTERVAL = 1; // frames between steps while held (1 = every frame)

// Only touched from the game thread (inside HookedMove and the game's own unit updates)
static bool isPaused = false;
static bool stepPending = false;

static int advanceHeldFrames = 0;

// Popups we spawned. Active one holds while paused, the rest are playing their outro.
static uint64_t activePopup = 0;
static uint64_t ourPopups[8] = {};

typedef void(__fastcall* Move_t)(void*);
Move_t oMove = nullptr;

typedef bool(__fastcall* IsAlive_t)(uint64_t);
typedef bool(__fastcall* Phase3_t)(uint64_t);
typedef uint32_t(__fastcall* SchedGetFrame_t)(uint64_t);
typedef void(__fastcall* SchedSetFrame_t)(uint64_t, uint32_t);

// Same line set sGameUI::consumePauseRequest freezes for the native pause menu.
// Lines 0x17 to 0x1B stay live (UI, popups).
static bool IsGameplayLine(int line)
{
    return line <= 0x16 || (line >= 0x1C && line <= 0x1F);
}

static void SetGameplayLinesPaused(bool paused)
{
    uint64_t sUnit = *(uint64_t*)sUnitPtr;
    if (!sUnit) return;

    for (int line = 0; line < 0x20; line++)
    {
        if (!IsGameplayLine(line)) continue;
        uint32_t* flags = (uint32_t*)(sUnit + MoveLine_flags_offset + line * MoveLine_stride);
        if (paused)
            *flags |= MoveLine_pause_bit;
        else
            *flags &= ~MoveLine_pause_bit;
    }
}

// True while the game's own pause menu owns the line pause bits
static bool IsNativePauseActive()
{
    uint64_t sMvc3Manager = *(uint64_t*)sMvc3ManagerPtr;
    if (!sMvc3Manager) return false;
    uint64_t sGameUi = *(uint64_t*)(sMvc3Manager + GameUi_offset);
    if (!sGameUi) return false;

    typedef bool(__fastcall* GetEffectivePause_t)(uint64_t);
    return ((GetEffectivePause_t)GetEffectivePauseAddr)(sGameUi);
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

// ---------------- Input ----------------

static bool KeyTriggered(int vk)
{
    if (vk <= 0) return false;
    uint64_t sPad = *(uint64_t*)sPadPtr;
    if (!sPad) return false;

    typedef bool(__fastcall* KeyTriggered_t)(uint64_t, uint32_t, bool);
    return ((KeyTriggered_t)KeyTriggeredAddr)(sPad, (uint32_t)vk, true);
}

static bool KeyHeld(int vk)
{
    if (vk <= 0) return false;
    uint64_t sPad = *(uint64_t*)sPadPtr;
    if (!sPad) return false;

    typedef bool(__fastcall* KeyHeld_t)(uint64_t, uint32_t, bool);
    return ((KeyHeld_t)KeyHeldAddr)(sPad, (uint32_t)vk, true);
}

// Fires when every button in the combo is held and at least one of them went down this frame
static bool PadTriggered(uint32_t mask)
{
    if (!mask) return false;
    uint64_t sPad = *(uint64_t*)sPadPtr;
    if (!sPad) return false;

    for (int slot = 0; slot < PadSlot_count; slot++)
    {
        if (PAD_SLOT >= 0 && slot != PAD_SLOT) continue;
        uint32_t on = *(uint32_t*)(sPad + PadOn_offset + slot * PadSlot_stride);
        uint32_t trg = *(uint32_t*)(sPad + PadTrg_offset + slot * PadSlot_stride);
        if ((on & mask) == mask && (trg & mask) != 0)
            return true;
    }
    return false;
}

static bool PadHeld(uint32_t mask)
{
    if (!mask) return false;
    uint64_t sPad = *(uint64_t*)sPadPtr;
    if (!sPad) return false;

    for (int slot = 0; slot < PadSlot_count; slot++)
    {
        if (PAD_SLOT >= 0 && slot != PAD_SLOT) continue;
        uint32_t on = *(uint32_t*)(sPad + PadOn_offset + slot * PadSlot_stride);
        if ((on & mask) == mask)
            return true;
    }
    return false;
}

// ---------------- PAUSED popup ----------------
// A uSaveDataAccess spawned on its own (no uUiPreMenu, no save flag). Its hold phase normally loops
// while sGameConfig+0x4D350 is set. HookedPhase3 swaps that check for isPaused on our instances.

static bool IsAlive(uint64_t obj)
{
    return ((IsAlive_t)IsAliveAddr)(obj);
}

static bool IsOurPopup(uint64_t obj)
{
    for (uint64_t p : ourPopups)
        if (p && p == obj) return true;
    return false;
}

static void TrackPopup(uint64_t obj)
{
    for (uint64_t& p : ourPopups)
        if (!p) { p = obj; return; }
    // Table full: drop the oldest. It keeps working, it just shows NOW LOADING during its outro.
    for (int i = 0; i < 7; i++) ourPopups[i] = ourPopups[i + 1];
    ourPopups[7] = obj;
}

// Kills are deferred (state 3, then 4, then delete on later ticks), so checking once per tick
// after oMove sees a dying popup before its memory goes away.
static void PrunePopups()
{
    for (uint64_t& p : ourPopups)
        if (p && !IsAlive(p)) p = 0;
    if (activePopup && !IsOurPopup(activePopup))
        activePopup = 0;
}

static void SpawnPausePopup()
{
    if (activePopup) return;

    uint64_t sUnit = *(uint64_t*)sUnitPtr;
    if (!sUnit) return;

    typedef uint64_t(__fastcall* PopupNew_t)(uint64_t, uint64_t);
    typedef uint64_t(__fastcall* PopupCtor_t)(uint64_t, int32_t);
    typedef bool(__fastcall* AddBottom_t)(uint64_t, uint32_t, uint64_t, uint32_t);

    uint64_t obj = ((PopupNew_t)PopupNewAddr)(Popup_size, Popup_align);
    if (!obj) return;
    ((PopupCtor_t)PopupCtorAddr)(obj, Popup_mode_loading);
    ((AddBottom_t)AddBottomAddr)(sUnit, Popup_line, obj, 0);

    activePopup = obj;
    TrackPopup(obj);
}

bool __fastcall HookedPhase3(uint64_t popup)
{
    if (!popup || popup != activePopup)
        return ((Phase3_t)PopupPhase3Addr)(popup);

    uint64_t sched = *(uint64_t*)(popup + Popup_scheduler);

    if (!isPaused)
    {
        // Same exit the game takes when saving finishes: jump to the outro
        if (sched) ((SchedSetFrame_t)SchedSetFrameAddr)(sched, Popup_outro);
        activePopup = 0;
        return false;
    }

    if (sched && ((SchedGetFrame_t)SchedGetFrameAddr)(sched) > Popup_loop_end)
        ((SchedSetFrame_t)SchedSetFrameAddr)(sched, Popup_loop_start);
    return true;
}

int64_t __fastcall HookedSetText(uint64_t fontWidget, int32_t msgID)
{
    if (msgID == MSG_NOW_LOADING && fontWidget)
    {
        for (uint64_t p : ourPopups)
        {
            if (p && *(uint64_t*)(p + Popup_font) == fontWidget)
            {
                msgID = MSG_PAUSED;
                break;
            }
        }
    }

    typedef int64_t(__fastcall* SetText_t)(uint64_t, int32_t);
    return ((SetText_t)SetTextFunc)(fontWidget, msgID);
}

// ---------------- Main hook ----------------

static void SetPaused(bool paused, bool nativePause)
{
    isPaused = paused;
    stepPending = false;
    if (paused)
        SpawnPausePopup();
    else if (!nativePause)
        SetGameplayLinesPaused(false);
}

// Pressing F1/F2 counts as keyboard use and flips P1 over to keyboard input, so a pad player
// holding forward or heavy would read nothing on the advanced frame. Undo that flip when one of
// our keys was the cause.
static void KeepPadSource(uint8_t sourceBefore)
{
    uint64_t sPad = *(uint64_t*)sPadPtr;
    if (!sPad) return;
    uint8_t* source = (uint8_t*)(sPad + PadP1Source_offset);
    if (sourceBefore == 1 && *source == 0)
        *source = 1;
}

static void PollInput(bool nativePause, uint8_t sourceBefore)
{
    if (KeyTriggered(KEY_PAUSE) || KeyTriggered(KEY_ADVANCE))
        KeepPadSource(sourceBefore);

    if (KeyTriggered(KEY_PAUSE) || PadTriggered(PAD_PAUSE))
        SetPaused(!isPaused, nativePause);

    if (!isPaused)
    {
        advanceHeldFrames = 0;
        return;
    }

    if (KeyTriggered(KEY_ADVANCE) || PadTriggered(PAD_ADVANCE))
    {
        stepPending = true;
        advanceHeldFrames = 0;
    }
    else if (KeyHeld(KEY_ADVANCE) || PadHeld(PAD_ADVANCE))
    {
        // Holding advance keeps stepping after HOLD_DELAY frames
        advanceHeldFrames++;
        int interval = HOLD_INTERVAL < 1 ? 1 : HOLD_INTERVAL;
        if (HOLD_DELAY >= 0 && advanceHeldFrames >= HOLD_DELAY &&
            (advanceHeldFrames - HOLD_DELAY) % interval == 0)
            stepPending = true;
    }
    else
    {
        advanceHeldFrames = 0;
    }
}

// Held input needs nothing extra. The pad is polled every tick while frozen, and on the tick
// gameplay runs each character reads what is held right now (cChrInput::processFrameInput via
// sPad::getPlayerInput_withSOCDClean). Its previous reading is from the last tick it ran, so a
// direction or button pressed during the freeze counts as a fresh press on the advanced frame.
void __fastcall HookedMove(void* sMvc3Main)
{
    bool training = IsTrainingMode();

    if (!training)
    {
        if (isPaused)
            SetPaused(false, IsNativePauseActive());
        oMove(sMvc3Main);
        PrunePopups();
        return;
    }

    bool nativePause = IsNativePauseActive();

    // Gameplay lines frozen unless a step is queued. UI, input, sound and render keep ticking.
    if (isPaused && !nativePause)
    {
        SetGameplayLinesPaused(!stepPending);
        stepPending = false;
    }

    uint64_t sPad = *(uint64_t*)sPadPtr;
    uint8_t sourceBefore = sPad ? *(uint8_t*)(sPad + PadP1Source_offset) : 0;

    oMove(sMvc3Main);

    if (isPaused && !nativePause)
        SetGameplayLinesPaused(true);

    PrunePopups();

    // Keyboard and pad state are fresh after oMove polled them
    PollInput(nativePause, sourceBefore);
}

// ---------------- Config ----------------

static uint32_t ParseButtons(const wchar_t* text)
{
    // Accepts names joined with + (BACK+LB) or a raw mask (0x101)
    uint32_t mask = 0;
    const wchar_t* p = text;
    while (*p)
    {
        while (*p == L'+' || *p == L',' || *p == L' ' || *p == L'\t') p++;
        if (!*p) break;

        wchar_t tok[32];
        int len = 0;
        while (*p && *p != L'+' && *p != L',' && *p != L' ' && *p != L'\t')
        {
            if (len < 31) tok[len++] = *p;
            p++;
        }
        tok[len] = L'\0';

        if (iswdigit(tok[0]))
        {
            mask |= (uint32_t)wcstoul(tok, nullptr, 0);
            continue;
        }
        for (const ButtonName& b : BUTTON_NAMES)
        {
            if (_wcsicmp(tok, b.name) == 0)
            {
                mask |= b.bit;
                break;
            }
        }
    }
    return mask;
}

void LoadConfig()
{
    wchar_t iniPath[MAX_PATH];
    GetModuleFileNameW(nullptr, iniPath, MAX_PATH);
    wcsrchr(iniPath, L'\\')[1] = L'\0';
    wcscat(iniPath, L"umvc3_framestep.ini");

    KEY_PAUSE = GetPrivateProfileIntW(L"Keybinds", L"PauseKey", VK_F1, iniPath);
    KEY_ADVANCE = GetPrivateProfileIntW(L"Keybinds", L"AdvanceKey", VK_F2, iniPath);

    wchar_t value[128];
    GetPrivateProfileStringW(L"Controller", L"PauseButton", L"L3", value, 128, iniPath);
    PAD_PAUSE = ParseButtons(value);
    GetPrivateProfileStringW(L"Controller", L"AdvanceButton", L"R3", value, 128, iniPath);
    PAD_ADVANCE = ParseButtons(value);
    GetPrivateProfileStringW(L"Controller", L"PadSlot", L"-1", value, 128, iniPath);
    PAD_SLOT = (int)wcstol(value, nullptr, 10);

    GetPrivateProfileStringW(L"Advance", L"HoldDelay", L"15", value, 128, iniPath);
    HOLD_DELAY = (int)wcstol(value, nullptr, 10);
    GetPrivateProfileStringW(L"Advance", L"HoldInterval", L"1", value, 128, iniPath);
    HOLD_INTERVAL = (int)wcstol(value, nullptr, 10);
}

void OnInitializeHook()
{
    LoadConfig();

    // Hook sMvc3Main::move via vtable patch
    oMove = (Move_t)(*(uintptr_t*)MOVE_VTABLE_ENTRY);
    Patch((void*)MOVE_VTABLE_ENTRY, (uintptr_t)HookedMove);

    Trampoline* tramp = Trampoline::MakeTrampoline(GetModuleHandle(nullptr));
    // PAUSED! text, only for popups we spawned
    InjectHook(SETTEXT_CALL_SITE, tramp->Jump(HookedSetText), HookType::Call);
    // Hold the popup while paused instead of while saving
    InjectHook(PHASE3_CALL_SITE, tramp->Jump(HookedPhase3), HookType::Call);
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
