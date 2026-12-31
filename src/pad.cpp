// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <xinput.h>
#include <atomic>
#include "MinHook.h"
#include "pad.h"

void Log(const char* fmt, ...); // main.cpp
bool MenuVisible();             // overlay.cpp

typedef DWORD (WINAPI *GetStateFn)(DWORD, XINPUT_STATE*);
static GetStateFn g_getState = NULL; // the real one, once hooked

static const SHORT STICK = 16000;    // about half way
static const DWORD OPEN = XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;

static std::atomic<bool> g_release(false); // closed, but buttons still held
static DWORD g_buttons = 0;                // render thread; the stick counts as D-pad

static DWORD WINAPI HookGetState(DWORD slot, XINPUT_STATE* state)
{
    const DWORD result = g_getState(slot, state);
    if (result != ERROR_SUCCESS || !state) return result;
    // After closing, wait until the buttons are up, so that B or a stick click
    // does not reach the game.
    if (g_release && !MenuVisible() && !state->Gamepad.wButtons) g_release = false;
    if (MenuVisible() || g_release) ZeroMemory(&state->Gamepad, sizeof(state->Gamepad));
    return result;
}

void StartPad()
{
    HMODULE module = GetModuleHandleA("xinput1_3.dll"); // the game links to it
    void* target = module ? (void*)GetProcAddress(module, "XInputGetState") : NULL;
    if (!target) {
        Log("controller: xinput1_3.dll not found, no controller support");
        return;
    }
    MH_STATUS s = MH_CreateHook(target, (void*)&HookGetState, (void**)&g_getState);
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s != MH_OK) g_getState = NULL;
    Log("XInputGetState hook: %s", MH_StatusToString(s));
}

static bool ReadPad(XINPUT_GAMEPAD* pad)
{
    static int slot = -1;
    static DWORD next = 0, nextTry = 0;
    XINPUT_STATE state = {};
    if (slot < 0) {
        // Asking for a missing controller is slow, so one slot every half second.
        if ((int)(GetTickCount() - nextTry) < 0) return false;
        nextTry = GetTickCount() + 500;
        const DWORD candidate = next;
        next = (next + 1) % XUSER_MAX_COUNT;
        if (g_getState(candidate, &state) != ERROR_SUCCESS) return false;
        slot = (int)candidate;
        Log("controller: found in slot %d", slot);
    } else if (g_getState((DWORD)slot, &state) != ERROR_SUCCESS) {
        Log("controller: lost");
        slot = -1;
        return false;
    }
    *pad = state.Gamepad;
    return true;
}

bool UpdatePad(bool focused, bool menuVisible)
{
    const DWORD before = g_buttons;
    g_buttons = 0;
    XINPUT_GAMEPAD pad = {};
    if (!g_getState || !focused || !ReadPad(&pad)) return false;
    g_buttons = pad.wButtons;
    if (pad.sThumbLY >  STICK) g_buttons |= XINPUT_GAMEPAD_DPAD_UP;
    if (pad.sThumbLY < -STICK) g_buttons |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (pad.sThumbLX < -STICK) g_buttons |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (pad.sThumbLX >  STICK) g_buttons |= XINPUT_GAMEPAD_DPAD_RIGHT;

    const bool combo = (g_buttons & OPEN) == OPEN && (before & OPEN) != OPEN;
    const bool back = menuVisible && (g_buttons & ~before & XINPUT_GAMEPAD_B);
    if (!combo && !back) return false;
    if (menuVisible) g_release = true; // set before the menu counts as closed
    return true;
}

void HoldPad() { g_release = true; }

bool PadHolds(int key)
{
    DWORD button = 0;
    switch (key) {
    case VK_UP:     button = XINPUT_GAMEPAD_DPAD_UP; break;
    case VK_DOWN:   button = XINPUT_GAMEPAD_DPAD_DOWN; break;
    case VK_LEFT:   button = XINPUT_GAMEPAD_DPAD_LEFT; break;
    case VK_RIGHT:  button = XINPUT_GAMEPAD_DPAD_RIGHT; break;
    case VK_RETURN: button = XINPUT_GAMEPAD_A; break;
    case VK_PRIOR:  button = XINPUT_GAMEPAD_LEFT_SHOULDER; break;
    case VK_NEXT:   button = XINPUT_GAMEPAD_RIGHT_SHOULDER; break;
    }
    return (g_buttons & button) != 0;
}

bool PadBusy() { return g_buttons != 0; }
