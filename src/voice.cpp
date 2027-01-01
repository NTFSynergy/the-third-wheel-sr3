// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include "cheats.h"
#include "voice.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// What the script function character_set_persona does.
static const unsigned VOICE_ID_RVA  = 0x007090D0 - BASE; // cdecl(name)
static const unsigned SET_VOICE_RVA = 0x0094D530 - BASE; // thiscall(human, id, 0, 1)
static const unsigned OWN_VOICE_RVA = 0x00831170 - BASE; // cdecl(number of the voice chosen for the character)
static const unsigned IN_USE_RVA    = 0x007090A0 - BASE; // cdecl(number at P_VOICE), id of that voice

static const unsigned P_VOICE = 0x1C70, P_CUSTOMIZATION = 0x2088, C_VOICE = 0x10; // player, his customization
static const unsigned O_HANDLE = 0x08;

// Names from the game's audio_banks.xtbl.
static const struct { const char* shown; const char* name; } VOICES[] = {
    { "Your own", nullptr },
    { "Shaundi", "Shaundi" }, { "Pierce", "Pierce" }, { "Gat", "Gat" }, { "Kinzie", "Kinzie" },
    { "Oleg", "Oleg" }, { "Zimos", "Zimos" }, { "Angel", "Angel" }, { "Killbane", "Killbane" },
    { "Matt Miller", "Matt" }, { "Phillipe", "Phillipe" }, { "Cyrus", "Cyrus" }, { "Kia", "Kia" },
    { "Josh Birk", "Josh" }, { "Nyte Blayde", "Nyte_Blayde" }, { "Burt", "Burt" }, { "CheapyD", "CheapyD" },
    { "Zach", "Zach" }, { "Bobby", "Bobby" }, { "Brute", "Brute" },
    { "Professor Genki", "Mascot_Genki" }, { "Hot dog mascot", "Mascot_Hotdog" }, { "Beer mascot", "Mascot_Beer" },
    { "Player: WM", "Player_WM" }, { "Player: BM", "Player_BM" }, { "Player: WMA", "Player_WMA" },
    { "Player: WF", "Player_WF" }, { "Player: BF", "Player_BF" }, { "Player: HF", "Player_HF" },
    { "Player: zombie", "Player_Z" },
};
static const int COUNT = sizeof(VOICES) / sizeof(VOICES[0]);

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static std::atomic<int> g_wanted(0);
static unsigned g_player[2] = {}; // who got the voice
static unsigned g_given = 0;      // what the game made of it

int VoiceCount() { return COUNT; }
int CurrentVoice() { return g_wanted; }
const char* VoiceName(int index) { return index >= 0 && index < COUNT ? VOICES[index].shown : ""; }

void StartVoice(unsigned char* exeBase) { g_base = exeBase; }

static unsigned InUse(unsigned char* player)
{
    return ((unsigned (__cdecl*)(int))(g_base + IN_USE_RVA))(At<int>(player, P_VOICE));
}

static void Apply(unsigned char* player, const char* why)
{
    void* customization = At<void*>(player, P_CUSTOMIZATION);
    if (!customization) { Log("voice: the player's character is not loaded"); return; }
    const unsigned id = g_wanted ? ((unsigned (__cdecl*)(const char*))(g_base + VOICE_ID_RVA))(VOICES[g_wanted].name)
                                 : ((unsigned (__cdecl*)(int))(g_base + OWN_VOICE_RVA))(At<int>(customization, C_VOICE));
    const unsigned before = InUse(player);
    if (id) ((void (__thiscall*)(void*, unsigned, int, int))(g_base + SET_VOICE_RVA))(player, id, 0, 1);
    g_given = InUse(player);
    g_player[0] = At<unsigned>(player, O_HANDLE);
    g_player[1] = At<unsigned>(player, O_HANDLE + 4);
    Log("voice: %s (%s), id %08X, in use %08X -> %08X%s", VOICES[g_wanted].shown, why, id, before, g_given,
        g_given ? "" : ", the game does not have it");
}

void SetVoice(int index)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player || index < 0 || index >= COUNT) { Log("voice: no player"); return; }
    g_wanted = index;
    Apply(player, "chosen");
    if (g_given || !index) return;
    g_wanted = 0;
    Apply(player, "back to the own one");
}

void UpdateVoice(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player || coop || !g_wanted) return;
    // The game gives the player his own voice on every load and when it dresses him. The
    // number at P_VOICE stays the same then, so ask which voice it stands for.
    static ULONGLONG last = 0;
    if (GetTickCount64() - last < 1000) return;
    last = GetTickCount64();
    if (At<unsigned>(player, O_HANDLE) != g_player[0] || At<unsigned>(player, O_HANDLE + 4) != g_player[1])
        Apply(player, "new player");
    else if (InUse(player) != g_given)
        Apply(player, "changed by the game");
}
