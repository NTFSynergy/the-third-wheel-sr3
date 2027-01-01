// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "MinHook.h"
#include "cheats.h"
#include "version_check.h"
#include "voice.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// What the script function character_set_persona does.
static const unsigned VOICE_ID_RVA  = 0x007090D0 - BASE; // cdecl(name)
static const unsigned SET_VOICE_RVA = 0x0094D530 - BASE; // thiscall(human, id, 0, 1)
static const unsigned OWN_VOICE_RVA = 0x00831170 - BASE; // cdecl(number of the voice chosen for the character)
static const unsigned IN_USE_RVA    = 0x007090A0 - BASE; // cdecl(number at P_VOICE), id of that voice

static const unsigned HAS_LINE_RVA  = 0x00491EA0 - BASE; // cdecl(voice, line)
static const unsigned PLAY_LINE_RVA = 0x00490990 - BASE; // cdecl(emitter, voice, line, out, delay, at any cost)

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
static std::atomic<unsigned> g_given(0); // what the game made of it

int VoiceCount() { return COUNT; }
int CurrentVoice() { return g_wanted; }
const char* VoiceName(int index) { return index >= 0 && index < COUNT ? VOICES[index].shown : ""; }

// ---- Lines ----

// The game asks for the player's lines by names of their own, "voc_pain_pc" instead of
// "voc_pain". Only the player's own voices have those, so another voice stayed silent.
static const char* const LINES[] = {
    "voc_pain", "voc_death", "voc_fall", "voc_fire", "voc_grunt", "voc_cheer", "voc_laugh", "voc_panic", "voc_thrown",
    "voc_startled", "voc_scream", "voc_effort", "voc_cry", "voc_choke", "voc_drown", "voc_stun", "voc_taunt",
    "voc_compliment", "voc_insult", "skydive_pain", "skydive_death", "skydive_fall",
    "taunt", "taunt_positive", "taunt_negative", "taunt_male", "taunt_female", "taunt_gang", "taunt_enemy", "taunt_cop",
    "taunt_ped", "taunt_generic", "taunt_combat", "taunt_group", "taunt_solo", "gang_taunt", "player_taunt", "ped_taunt",
    "combat_taunt", "deadly_taunt", "threat_taunt", "misc_taunt", "talk_taunt",
    "compliment", "compliment_male", "compliment_female", "compliment_ped", "compliment_generic", "player_compliment",
    "ped_compliment", "misc_compliment", "talk_compliment", "insult", "insult_male", "insult_female", "player_insult",
    "greet", "greet_male", "greet_female", "greet_player", "greeting", "threat", "flirt", "praise", "brag", "cheer", "laugh",
    "observe_male", "observe_female", "observe_player", "observe_vehicle", "observe_weapon",
    "threat_alert_solo_attack", "threat_alert_group_attack", "threat_damage_received", "combat_attack", "combat_reload",
    "threat_reload", "combat_kill", "kill_enemy", "follow_recruit", "follow_dismiss", "recruit", "dismiss", "hostage_take",
};

static unsigned Hash(const char* name, const char* end = "") // FNV-1 of the small letters, as in the game
{
    unsigned h = 0x811C9DC5;
    for (const char* part : { name, end })
        for (; *part; ++part) h = (h * 0x01000193) ^ (unsigned char)*part;
    return h;
}

typedef unsigned (__cdecl* HasLineFn)(unsigned voice, unsigned line);
typedef unsigned (__cdecl* PlayLineFn)(void* emitter, unsigned voice, unsigned line, void* out, int delay, int force);
static HasLineFn  g_originalHas = nullptr;
static PlayLineFn g_originalPlay = nullptr;
static std::mutex g_missingLock;
static std::set<unsigned> g_missing; // asked for, of the current voice

static bool Has(unsigned voice, unsigned line) { return (g_originalHas(voice, line) & 0xFF) != 0; }

// The same line by its usual name, 0 if the voice does not have that either.
static unsigned Instead(unsigned voice, unsigned line)
{
    for (const char* name : LINES)
        if (Hash(name, "_pc") == line) return Has(voice, Hash(name)) ? Hash(name) : 0;
    return 0;
}

static bool Chosen(unsigned voice) { return g_wanted && voice && voice == g_given; }

static unsigned __cdecl HasLineDetour(unsigned voice, unsigned line)
{
    const unsigned has = g_originalHas(voice, line);
    if ((has & 0xFF) || !Chosen(voice)) return has;
    if (Instead(voice, line)) return 1;
    std::lock_guard<std::mutex> guard(g_missingLock);
    if (g_missing.size() < 80 && g_missing.insert(line).second)
        Log("voice: %s has no line %08X", VOICES[g_wanted].shown, line);
    return has;
}

static unsigned __cdecl PlayLineDetour(void* emitter, unsigned voice, unsigned line, void* out, int delay, int force)
{
    if (Chosen(voice) && !Has(voice, line))
        if (const unsigned other = Instead(voice, line)) line = other;
    return g_originalPlay(emitter, voice, line, out, delay, force);
}

static void LogLines(const char* who, unsigned voice)
{
    if (!g_originalHas || !voice) return;
    std::string text;
    int count = 0;
    for (const char* name : LINES)
        for (const char* end : { "", "_pc" }) {
            if (!Has(voice, Hash(name, end))) continue;
            text += std::string(" ") + name + end;
            ++count;
            if (text.size() > 150) { Log("voice lines of %s:%s", who, text.c_str()); text.clear(); }
        }
    if (!text.empty() || !count) Log("voice lines of %s:%s", who, count ? text.c_str() : " none of the known ones");
}

void StartVoice(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Voice)) return;
    MH_STATUS s = MH_CreateHook(exeBase + HAS_LINE_RVA, (void*)&HasLineDetour, (void**)&g_originalHas);
    if (s == MH_OK) s = MH_CreateHook(exeBase + PLAY_LINE_RVA, (void*)&PlayLineDetour, (void**)&g_originalPlay);
    if (s == MH_OK) s = MH_EnableHook(exeBase + PLAY_LINE_RVA);
    if (s == MH_OK) s = MH_EnableHook(exeBase + HAS_LINE_RVA);
    Log("voice hooks: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::Voice, "A hook failed");
}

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
    Log("voice: %s (%s), id %08X, in use %08X -> %08X%s", VOICES[g_wanted].shown, why, id, before,
        (unsigned)g_given, g_given ? "" : ", the game does not have it");
}

void SetVoice(int index)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player || index < 0 || index >= COUNT) { Log("voice: no player"); return; }
    { std::lock_guard<std::mutex> guard(g_missingLock); g_missing.clear(); }
    static bool ownLogged = false;
    if (!ownLogged) { ownLogged = true; LogLines("the player", InUse(player)); }
    g_wanted = index;
    Apply(player, "chosen");
    if (index) LogLines(VOICES[index].shown, g_given);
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
