// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "MinHook.h"
#include "bridge.h"
#include "cheats.h"
#include "crime_hook.h"
#include "game_art.h"
#include "input.h"
#include "pad.h"
#include "protect.h"
#include "timers.h"
#include "homies.h"
#include "body.h"
#include "city.h"
#include "avatar.h"
#include "collisions.h"
#include "suits.h"
#include "voice.h"
#include "upgrades.h"
#include "vehicles.h"
#include "version_check.h"
#include "weapons.h"
#include "world.h"
#include "save_guard.h"
#include "settings.h"
#include "stall.h"

// Runs once per game tick. Addresses have the image base 0x00400000 in them.
static const uintptr_t VA_TICK = 0x00608DC0;

static HMODULE   g_self = NULL;
static uintptr_t g_base = 0;
extern "C" void* g_originalTick = NULL;
static char      g_logPath[MAX_PATH];

static uintptr_t Rebase(uintptr_t va) { return g_base + (va - 0x00400000); }

void Log(const char* fmt, ...)
{
    FILE* f = NULL;
    static bool started = false;                 // a new file for every start
    if (fopen_s(&f, g_logPath, started ? "a" : "w") != 0 || !f) return;
    started = true;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

// Only writes down where it happened. The game still crashes as it would without this.
static int LogCrash(const EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD& e = *info->ExceptionRecord;
    const uintptr_t at = (uintptr_t)e.ExceptionAddress;
    HMODULE module = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)at, &module))
        GetModuleFileNameA(module, name, MAX_PATH);
    const char* file = strrchr(name, '\\');
    // In the game's exe as an address with the image base 0x00400000, like everywhere else.
    Log("CRASH in our part of the tick, at: %s. Code %08X, %s %08X, data %08X", g_tickStep, (unsigned)e.ExceptionCode,
        file ? file + 1 : name, (unsigned)(at - (uintptr_t)module + ((uintptr_t)module == g_base ? 0x00400000 : 0)),
        e.NumberParameters > 1 ? (unsigned)e.ExceptionInformation[1] : 0);
    return EXCEPTION_CONTINUE_SEARCH;
}

extern "C" void __cdecl OnTick()
{
    LARGE_INTEGER from, to, second;
    QueryPerformanceCounter(&from);
    __try {
        RunTickBridge((unsigned char*)g_base);
    } __except (LogCrash(GetExceptionInformation())) {
    }
    QueryPerformanceCounter(&to);
    QueryPerformanceFrequency(&second);
    TickTook((unsigned)((to.QuadPart - from.QuadPart) * 1000000 / second.QuadPart));
}

// Preserves all registers and flags, in case the target takes register
// arguments that the decompiler did not show.
__declspec(naked) static void TickDetour()
{
    __asm {
        pushad
        pushfd
        call OnTick
        popfd
        popad
        jmp dword ptr [g_originalTick]
    }
}

void StartOverlay();
static DWORD WINAPI Init(LPVOID)
{
    g_base = (uintptr_t)GetModuleHandleA(NULL);
    Log("The Third Wheel " MOD_VERSION);
    LoadSettings(); // how much to log
    if (!IsKnownGame((unsigned char*)g_base)) return 0;

    StartCrashLog((unsigned char*)g_base);
    void* target = (void*)Rebase(VA_TICK);
    MH_STATUS s = MH_Initialize();
    if (s == MH_OK) s = MH_CreateHook(target, (LPVOID)&TickDetour, &g_originalTick);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("hook: %s", MH_StatusToString(s));
    if (s == MH_OK) {
        StartCrimeHook((unsigned char*)g_base);
        StartCheatHook((unsigned char*)g_base);
        StartVehicleHook((unsigned char*)g_base);
        StartTimerHooks((unsigned char*)g_base);
        StartProtectHooks((unsigned char*)g_base);
        StartWorldHooks((unsigned char*)g_base);
        StartCollisions((unsigned char*)g_base);
        StartWeaponHook((unsigned char*)g_base);
        StartUpgradeHook((unsigned char*)g_base);
        StartHomies((unsigned char*)g_base);
        StartVoice((unsigned char*)g_base);
        StartSuits((unsigned char*)g_base);
        StartCity((unsigned char*)g_base);
        StartSaveGuard((unsigned char*)g_base);
        StartAvatar((unsigned char*)g_base);
        StartBody((unsigned char*)g_base); // after StartHomies()
        StartStall((unsigned char*)g_base);
        ReadGameArt();
        StartOverlay();
        StartInputBlock();
        StartPad();
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = module;
        DisableThreadLibraryCalls(module);

        DWORD len = GetModuleFileNameA(g_self, g_logPath, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) return FALSE;
        char* dot = strrchr(g_logPath, '.');
        if (!dot) return FALSE;
        strcpy_s(dot, MAX_PATH - (dot - g_logPath), ".log");

        HANDLE thread = CreateThread(NULL, 0, Init, NULL, 0, NULL);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
