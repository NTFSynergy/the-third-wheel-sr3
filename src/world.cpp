// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include "world.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// One value of the game that is held at a multiple of what the game wants. Missions
// change these too, so the game's own value is picked up again whenever it writes one.
template <class T> struct Held {
    unsigned rva;
    float factor;
    bool  active;
    T     original, written;

    void Update(unsigned char* exeBase, bool allowed)
    {
        T& value = *(T*)(exeBase + rva);
        if (allowed && factor != 1.0f) {
            if (!active || value != written) original = value;
            active = true;
            value = written = (T)((float)original * factor);
        } else if (active) {
            if (value == written) value = original;
            active = false;
        }
    }
};

static Held<float> g_traffic = { 0x0130CAC0 - BASE, 1.0f, false, 0.0f, 0.0f };
static Held<float> g_peds    = { 0x0130CAC4 - BASE, 1.0f, false, 0.0f, 0.0f };
// Real time is divided by this. Menus have their own clock.
static Held<float> g_divisor = { 0x0473232C - BASE, 1.0f, false, 0.0f, 0.0f };
static Held<unsigned char> g_patrols[] = {
    { 0x0130CACA - BASE, 1.0f, false, 0, 0 }, // police
    { 0x0130CADC - BASE, 1.0f, false, 0, 0 }, // the gangs
    { 0x0130CADD - BASE, 1.0f, false, 0, 0 },
    { 0x0130CADE - BASE, 1.0f, false, 0, 0 },
    { 0x0130CADF - BASE, 1.0f, false, 0, 0 },
};
static bool g_suspended = false;

void SetWorld(WorldSetting which, float factor)
{
    static const char* const NAMES[] = { "traffic", "pedestrians", "police patrols", "gang patrols", "game speed" };
    if (which >= WorldSetting::Count || !(factor >= 0.0f && factor <= 4.0f)) return;
    switch (which) {
    case WorldSetting::Traffic:     g_traffic.factor = factor; break;
    case WorldSetting::Pedestrians: g_peds.factor = factor; break;
    case WorldSetting::Police:      g_patrols[0].factor = factor; break;
    case WorldSetting::Gangs:
        for (int i = 1; i < 5; ++i) g_patrols[i].factor = factor;
        break;
    case WorldSetting::GameSpeed:
        if (factor < 0.1f) return;
        g_divisor.factor = 1.0f / factor;
        break;
    default: return;
    }
    Log("%s: x%.2f", NAMES[(int)which], factor);
}

void SuspendWorld(bool suspend) { g_suspended = suspend; }

void UpdateWorld(unsigned char* exeBase)
{
    g_traffic.Update(exeBase, !g_suspended);
    g_peds.Update(exeBase, !g_suspended);
    g_divisor.Update(exeBase, !g_suspended);
    for (auto& p : g_patrols) p.Update(exeBase, !g_suspended);
}
