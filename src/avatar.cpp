// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <atomic>
#include <string.h>
#include <vector>
#include "MinHook.h"
#include "avatar.h"
#include "body.h"
#include "cheats.h"
#include "protect.h"
#include "save_guard.h"
#include "settings.h"
#include "suits.h"
#include "tables.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned TURN_RVA       = 0x005E4B20 - BASE; // cdecl(on): the whole change, for the local player
static const unsigned DEFINITION_RVA = 0x00BE2D00 - BASE; // cdecl(name, or a placeholder if there is none)
static const unsigned REQUEST_RVA    = 0x00BBA400 - BASE; // cdecl(out request, name, definition, priority)
static const unsigned RELEASE_RVA    = 0x00BBA530 - BASE; // cdecl(request)
static const unsigned IS_LOADED_RVA  = 0x00BB75D0 - BASE; // cdecl(definition)
static const unsigned MESH_RVA       = 0x00753330 - BASE; // cdecl(name of the mesh, model)
static const unsigned BONES_RVA      = 0x004A81B0 - BASE; // cdecl(name, model or -1)
static const unsigned SET_RVA        = 0x0049D040 - BASE; // cdecl(name): a set of animations, null if there is none
static const unsigned EQUIP_RVA      = 0x005FF6E0 - BASE; // this = what he carries, (slot, 1, 0, 0)
static const unsigned STANCE_RVA     = 0x009414D0 - BASE; // cdecl(human, stance, 0, -1.0)
static const unsigned IN_VEHICLE_RVA = 0x009B85A0 - BASE; // cdecl(human)
static const unsigned IS_DEAD_RVA    = 0x0096E960 - BASE; // cdecl(human)
static const unsigned BALL_RVA       = 0x048A7040 - BASE; // weapon of one of its attacks
static const unsigned HURT_RVA       = 0x048A6FC4 - BASE; // how much of the damage it takes
// On the way back the game frees a set of bones it never made, which counts one too few.
static const unsigned NEVER_MADE_RVA = 0x012F07E0 - BASE, BONE_SETS_RVA = 0x062EB7DC - BASE;
static const unsigned FIND_RVA       = 0x00DB7770 - BASE; // cdecl(name): an archive the game loads as a whole, or null
static const unsigned STATE_RVA      = 0x00DB3DA0 - BASE; // cdecl(archive), 3 = in memory
static const unsigned LOAD_RVA       = 0x00DB40E0 - BASE; // cdecl(archive): one user more, its first field is how many
static const int      IN_MEMORY = 3, BROKEN = 5; // the second after it was loaded, given up and asked for again
static const unsigned ANIMATION_RVA  = 0x004AAFB0 - BASE; // cdecl(number), null if there is none
static const unsigned P_BODY = 0xD24, B_SKELETON = 0x10;
static const unsigned S_SET = 0x30, S_GROUP = 0x44, S_COUNT = 0x48, S_PLAYS = 0x4C; // what it plays, each:
static const unsigned PLAYS_SIZE = 0x84, PLAYS_ACTION = 0x08, PLAYS_BITS = 0x80;     // its number first
// His attacks: fists are the player's ordinary punches with other animations, which go over people's heads.
static const unsigned MOVE_RVA = 0x00981D60 - BASE; // cdecl(name): number of a melee move, -1 if there is none
static const char* const FIST = "Avatar-P_Attack_A", * const STOMP = "Avatar_Attack_Stomp", * const FLAME = "Avatar-P_Attack_Flame", * const DASH = "Avatar-P_Dash";
static const unsigned HIT_RVA        = 0x0096B6A0 - BASE; // cdecl(what, who, place, direction out of it, weapon, -1, 0): a move hits something
static const unsigned IGNITE_RVA     = 0x0097C3F0 - BASE; // cdecl(human, who, 0, 0, 0, 0, 0)
static const unsigned SAME_SIDE_RVA  = 0x0094F960 - BASE; // cdecl(human, human)
static const unsigned SET_SPEED_RVA  = 0x00AB8430 - BASE; // cdecl(vehicle, metres a second)
static const unsigned EFFECT_FIND_RVA = 0x005C3BF0 - BASE; // cdecl(name), -1 if there is none
static const unsigned EFFECT_INIT_RVA = 0x00529510 - BASE; // this = effect, (number, place, matrix)
static const unsigned EFFECT_PLAY_RVA = 0x005CDBC0 - BASE; // cdecl(effect), returns its handle
static const unsigned EFFECT_STOP_RVA = 0x005CE830 - BASE; // cdecl(handle, 0, 1)
static const unsigned HEAD_RVA       = 0x0094B070 - BASE; // this = human, (out place, 0)
static const unsigned WORLD_RVA = 0x065382B4 - BASE, W_OBJECTS = 0x58, W_KINDS = 0x64; // kinds: 12 each, numbers and how many
static const int      VEHICLE = 0x07, PERSON = 0x22;
static const unsigned O_HANDLE = 0x08, O_PLACE = 0x40, O_MATRIX = 0x4C, O_AHEAD = 0x64;
static const unsigned P_MOVE = 0x1358, P_FIST = 0x14B0, P_MELEE = 0x1B70, P_BITS = 0x1C98, VERY_STRONG = 0x80000000;
static const unsigned WAVE_RVA = 0x012F0790 - BASE; // first byte: the game's own shockwave of a stomp is on its way
static const unsigned WAVE_START_RVA = 0x005E4580 - BASE; // this = that, (place, direction, small)
static const unsigned V_KIND = 0xBF4, K_MASS = 0x498;
// The game's own numbers are meant for other giants: 20 for a hit, 15 for the shockwave.
static const unsigned MOVE_DAMAGE_RVA = 0x00983670 - BASE; // cdecl(human), float: of the move he is in
static const unsigned HURT_PERSON_RVA = 0x0096EE90 - BASE; // cdecl(human, who, damage, 0, 0, 0, 0), float
static const unsigned P_MAX_HEALTH = 0x1CAC, V_MAX_HEALTH = 0x155C; // int
static const int      ORDINARY = 500;                     // most health of somebody who dies of any hit
static const float    PERSON_DAMAGE = 1000, WAVE_DAMAGE = 300;
static const float    PUNCH_SHARE = 0.4f, STOMP_SHARE = 1.5f; // of a vehicle's whole health
static const unsigned WAVE_DAMAGE_RVA = 0x048A7008 - BASE;
// His sword. In the mission a script gives it to him. It takes the slot of a weapon of his own.
static const unsigned TYPE_BY_NAME_RVA = 0x00B800B0 - BASE; // cdecl(name)
static const unsigned ADD_RVA      = 0x006018C0 - BASE; // this = what he carries, (weapon type, ammo, take it in the hand, 0)
static const unsigned REMOVE_RVA   = 0x00600FE0 - BASE; // this = what he carries, (pointer to the weapon, 0, 0)
static const unsigned DELETE_RVA   = 0x00852DF0 - BASE; // cdecl(object, 0, 0)
static const unsigned TO_CRIB_RVA  = 0x012F0B44 - BASE; // weapons he gets also go to the crib
static const unsigned IN_HAND = 0x90; // of what he carries, handle
static const unsigned T_SLOT = 0x54, T_CLASS = 0x4C, T_MELEE = 0x28;
static const int      LAST_SLOT = 10, TEMPORARY = 10; // the last one is for miniguns and the like
static const unsigned TEMPORARY_AT = 0x60;            // where its weapon is
// The sounds of his mission.
static const unsigned MISSION_BANK_RVA = 0x006D1022 - BASE; // where a mission loads its own, with the object for it
static const unsigned BANK_LOAD_RVA   = 0x0048A830 - BASE; // this = that object, (number of the name), 1 if it did
static const unsigned BANK_UNLOAD_RVA = 0x0048AAD0 - BASE; // the same way
static const unsigned SOUND_NAME_RVA  = 0x004897D0 - BASE; // cdecl(name): its number
static const unsigned MISSION_SOUNDS_RVA = 0x006D0F90 - BASE; // cdecl(), a mission loads them
static const unsigned MISSION_NAME = 0x18;                   // in the mission, its sounds have the same name
static const unsigned BANK_COUNT = 0x08, BANK_PLACES = 0xA0; // in that object
static const unsigned BANK_SIZE = 0x40, BANK_NUMBER = 0x0C, BANK_STATE = 0x10;
enum { BANK_LOADS = 1, BANK_LOADED = 2 }; // 3: on its way out. Stays loaded as long as something plays
// A load throws out every archive and waits for its last user, which would be us.
static const unsigned PUMP_RVA   = 0x00DB3BE0 - BASE; // cdecl(one only, ?): moves archives on, also called in such a wait
static const unsigned THROW_RVA  = 0x00DB7A00 - BASE; // cdecl(archive): waits until nobody uses it, then removes it
static const unsigned UNLOAD_RVA = 0x00DB3D10 - BASE; // cdecl(archive): one user less
static const unsigned PLAYER_RVA = 0x05A3637C - BASE; // pointer
static const unsigned MAIN_THREAD_RVA = 0x04732114 - BASE;
// The sword, its flames and what it fires take their models from the archive of the mission that runs.
static const unsigned MISSION_ARCHIVE_RVA = 0x006CDF70 - BASE; // cdecl(), null without a mission
static const unsigned MISSION_RVA = 0x048CFA00 - BASE;         // the mission that runs, pointer
static const unsigned UNLOAD_MODEL_RVA = 0x00853760 - BASE;    // cdecl(object): at once, and one user of its archive less
static const unsigned T_INFO = 0x58, INFO_MESH = 0x08, INFO_ARCHIVE = 0x18, INFO_FLAGS = 0x24; // of a weapon type: how the thing looks
static const unsigned O_ARCHIVE = 0x7C, O_MODEL = 0xE4;
static const int      EFFECT_ARCHIVE = 4; // in an effect to be played
static const unsigned D_MESH = 0x08, D_MODEL = 0xD8; // definition
static const unsigned P_DEFINITION = 0xF4, P_STANCE = 0xCC8, P_MOVE_BITS = 0x15C5, P_CARRIES = 0x1B78;
static const int      AVATAR_STANCE = 0x10, MOVE_STANCE = 0x0C; // the second while it attacks, with bit 4
static const int      BARE_HANDS = 0;
static const unsigned NONE = 0xFFFFFFFF;
static const char     NAME[] = "npc_bahamut", ITEM[] = "Bahamut Suit", BONES[] = "avatar.rig", ANIMATIONS[] = "Avatar";
static const char     MISSION[] = "m16"; // his animations and effects are in no other archive

static unsigned char* g_base = nullptr;
static std::atomic<bool> g_wanted(false), g_on(false);
static void*     g_definition = nullptr;
static void*     g_ownDefinition = nullptr;
static unsigned  g_request = NONE, g_old = NONE; // the second is given up a little later
static ULONGLONG g_since = 0, g_oldSince = 0, g_turned = 0;
static void*     g_archive = nullptr; // of the mission, while we are one of its users
static bool      g_hooked = false; // without the hooks a load would hang

template <class T> static T& At(const void* p, unsigned offset) { return *(T*)((char*)p + offset); }
template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

bool AvatarWanted() { return g_wanted; }
bool AvatarOn() { return g_on; }

// What was drawn last may still use the model.
static void ReleaseOld(bool now)
{
    if (g_old == NONE || (!now && GetTickCount64() - g_oldSince < 3000)) return;
    Call<void>(RELEASE_RVA, &g_old);
    g_old = NONE;
}

static int Move(const char* name) { return (short)Call<int>(MOVE_RVA, name); }

// ---- The sounds of the mission ----

static unsigned  g_bank = 0;    // ours, a mission has not taken it over
static ULONGLONG g_bankDue = 0; // when to free it
static void*     g_banks = nullptr;
static void (__cdecl* g_originalMissionSounds)() = nullptr;

static bool Bank(unsigned rva, unsigned number)
{
    return (((unsigned (__thiscall*)(void*, unsigned))(g_base + rva))(g_banks, number) & 0xFF) != 0;
}

static int BankState(unsigned number)
{
    const unsigned count = At<unsigned>(g_banks, BANK_COUNT);
    const char* places = At<const char*>(g_banks, BANK_PLACES);
    for (unsigned i = 0; places && i < count && i < 16; ++i)
        if (At<unsigned>(places + i * BANK_SIZE, BANK_NUMBER) == number) return At<int>(places + i * BANK_SIZE, BANK_STATE);
    return -1;
}

static void LoadSounds()
{
    g_bankDue = 0;
    if (g_bank || !g_originalMissionSounds) return;
    if (!g_banks) {
        const unsigned char* call = g_base + MISSION_BANK_RVA; // mov ecx, object, just before it
        for (int back : { 5, 6 }) if (!g_banks && call[-back] == 0xB9) g_banks = At<void*>(call - back, 1);
        if (!g_banks) { Log("bahamut: no sounds, the code before the call is %02X %02X %02X %02X %02X %02X", call[-6], call[-5], call[-4], call[-3], call[-2], call[-1]); return; }
    }
    const unsigned number = Call<unsigned>(SOUND_NAME_RVA, (const char*)MISSION);
    const bool loaded = Bank(BANK_LOAD_RVA, number);
    const int state = BankState(number);
    // Still there from the last time: ours again, unless a mission has it.
    if (loaded || ((state == BANK_LOADS || state == BANK_LOADED) && !At<void*>(g_base, MISSION_RVA))) g_bank = number;
    Log("bahamut: sounds %s, state %d", loaded ? "loaded" : g_bank ? "still there" : "not loaded", state);
}

// Not at once: a mission that starts right now may be his, and needs them.
static void UnloadSounds() { if (g_bank) g_bankDue = GetTickCount64() + 5000; }

static void FreeSounds(bool wait)
{
    Bank(BANK_UNLOAD_RVA, g_bank);
    for (int i = 0; wait && i < 50 && BankState(g_bank) == BANK_LOADED; ++i) { Sleep(2); Bank(BANK_UNLOAD_RVA, g_bank); }
    Log("bahamut: sounds freed, state %d", BankState(g_bank));
    g_bank = 0;
    g_bankDue = 0;
}

// A mission loads its sounds, which fails while we have the same ones, or the place for them.
static void __cdecl MissionSoundsDetour()
{
    void* mission = At<void*>(g_base, MISSION_RVA);
    if (g_bank && mission) {
        const char* name = At<const char*>(mission, MISSION_NAME);
        if (name && Call<unsigned>(SOUND_NAME_RVA, name) == g_bank) { // it frees them at its end
            Log("bahamut: sounds left to the mission, state %d", BankState(g_bank));
            g_bank = 0;
            g_bankDue = 0;
        }
        else FreeSounds(true);
    }
    g_originalMissionSounds();
}

static unsigned long long g_flames = 0; // the effect

static void StopFlames()
{
    if (g_flames) Call<void>(EFFECT_STOP_RVA, g_flames, 0, 1);
    g_flames = 0;
}

// ---- His sword ----

static unsigned long long g_sword = 0, g_kept = 0, g_owner = 0; // handles: the sword, his own weapon of that slot, the player
static int g_slot = 0;

static unsigned long long& SlotOf(unsigned char* player) { return At<unsigned long long>(player, P_CARRIES + (g_slot == TEMPORARY ? TEMPORARY_AT : g_slot * 8)); }
static void Equip(unsigned char* player, int slot)
{
    ((int (__thiscall*)(void*, int, int, int, int))(g_base + EQUIP_RVA))(player + P_CARRIES, slot, 1, 0, 0);
}

static void GiveSword(unsigned char* player)
{
    if (g_sword) return;
    if (!SaveGuarded()) { Log("bahamut: no sword, it could get into the save"); return; }
    void* type = Call<void*>(TYPE_BY_NAME_RVA, "Avatar_Sword");
    g_slot = type ? At<unsigned char>(type, T_SLOT) : 0;
    if (g_slot < 1 || g_slot > LAST_SLOT) { Log("bahamut: no sword, type %p, slot %d", type, g_slot); return; }
    unsigned long long& slot = SlotOf(player);
    g_kept = slot;
    slot = 0; // otherwise the game deletes what is in it
    // In the mission it would be that archive anyway. The sword keeps it, its type does not.
    void* info = At<void*>(type, T_INFO);
    void* const usual = info ? At<void*>(info, INFO_ARCHIVE) : nullptr;
    if (info && !usual) At<void*>(info, INFO_ARCHIVE) = g_archive;
    const unsigned char toCrib = g_base[TO_CRIB_RVA];
    g_base[TO_CRIB_RVA] = 0;
    ((void (__thiscall*)(void*, void*, int, int, int))(g_base + ADD_RVA))(player + P_CARRIES, type, 1, 1, 0);
    g_base[TO_CRIB_RVA] = toCrib;
    if (info && !usual) At<void*>(info, INFO_ARCHIVE) = nullptr;
    if (!slot) { slot = g_kept; g_kept = 0; Log("bahamut: the game did not give the sword"); return; }
    g_sword = slot;
    g_owner = At<unsigned long long>(player, O_HANDLE);
    Log("bahamut: sword in slot %d, class %d, melee damage %.0f, his own weapon there: %s", g_slot, At<int>(type, T_CLASS), At<float>(type, T_MELEE), g_kept ? "kept" : "none");
    const void* weapon = ObjectFromHandle((const unsigned*)&g_sword);
    Log("bahamut: sword looks like \"%s\", flags %08X, its archive %p, now %p, ours %p", info && At<const char*>(info, INFO_MESH) ? At<const char*>(info, INFO_MESH) : "?",
        info ? At<unsigned>(info, INFO_FLAGS) : 0, usual, weapon ? At<void*>(weapon, O_ARCHIVE) : nullptr, g_archive);
}

static void TakeSword()
{
    if (!g_sword) return;
    const unsigned long long sword = g_sword, kept = g_kept;
    g_sword = g_kept = 0;
    unsigned char* player = At<unsigned char*>(g_base, 0x05A3637C - BASE);
    if (!player || At<unsigned long long>(player, O_HANDLE) != g_owner) { Log("bahamut: sword gone with the player"); return; }
    void* own = kept ? ObjectFromHandle((const unsigned*)&kept) : nullptr;
    unsigned long long& slot = SlotOf(player);
    if (slot != sword && slot) { // he got another one meanwhile, which replaces his own as always
        Log("bahamut: the sword was replaced");
        if (own) Call<void>(DELETE_RVA, own, 0, 0);
        return;
    }
    if (void* weapon = slot ? ObjectFromHandle((const unsigned*)&sword) : nullptr) {
        Equip(player, BARE_HANDS);
        ((void (__thiscall*)(void*, void**, int, int))(g_base + REMOVE_RVA))(player + P_CARRIES, &weapon, 0, 0);
    }
    else if (void* dropped = ObjectFromHandle((const unsigned*)&sword)) Call<void>(DELETE_RVA, dropped, 0, 0);
    slot = own ? kept : 0;
    Log("bahamut: sword taken, his own weapon of that slot: %s", own ? "back" : kept ? "LOST" : "none");
}

// The change of his stance may put it away again.
static void KeepSword(unsigned char* player)
{
    static unsigned long long checked = 0;
    if (!g_sword || checked == g_sword || GetTickCount64() - g_turned < 1000) return;
    checked = g_sword;
    const bool inHand = At<unsigned long long>(player, P_CARRIES + IN_HAND) == g_sword, inSlot = SlotOf(player) == g_sword;
    const void* weapon = ObjectFromHandle((const unsigned*)&g_sword);
    if (inSlot && !inHand) Equip(player, g_slot);
    Log("bahamut: sword has %s model; in the slot: %s, in his hand: %s%s", weapon && At<void*>(weapon, O_MODEL) ? "a" : "NO", inSlot ? "yes" : "no", inHand ? "yes" : "no",
        inHand || !inSlot ? "" : At<unsigned long long>(player, P_CARRIES + IN_HAND) == g_sword ? ", now it is" : ", and he does not take it");
}

// While the game fills in a save his own weapon is in its slot.
void SwordOutOfSave(bool out)
{
    static bool swapped = false;
    unsigned char* player = g_sword ? At<unsigned char*>(g_base, 0x05A3637C - BASE) : nullptr;
    if (!player || At<unsigned long long>(player, O_HANDLE) != g_owner || swapped == out) return;
    unsigned long long& slot = SlotOf(player);
    if (slot != (out ? g_sword : g_kept)) return;
    slot = out ? g_kept : g_sword;
    swapped = out;
    if (out) Log("bahamut: saved without the sword");
}

static float g_waveDamage = 0; // the game's, while ours is in its place

static void StrongWave(bool on)
{
    float& damage = At<float>(g_base, WAVE_DAMAGE_RVA);
    if (on && !g_waveDamage) { g_waveDamage = damage; damage = WAVE_DAMAGE; }
    if (!on && g_waveDamage) { damage = g_waveDamage; g_waveDamage = 0; }
}

static void Stop(const char* why)
{
    TakeSword();
    StrongWave(false);
    Log("bahamut: %s", why);
    g_wanted = g_on = false;
    UnloadSounds();
    StopFlames();
    if (g_request == NONE) return;
    ReleaseOld(true);
    g_old = g_request;
    g_oldSince = GetTickCount64();
    g_request = NONE;
}

void WantAvatar(bool on)
{
    if (on && (CurrentBody() || ChosenBody())) { Log("bahamut: not with the body of somebody else"); return; }
    if (on == g_wanted) return;
    g_wanted = on;
    g_since = GetTickCount64();
}

// Straight from the game's archives. Its own way, swapping in a part of the city, only
// works while the mission runs. Nothing of it gets into the save. Stays in memory until the
// next load: given up before that, it does not load a second time.
static bool LoadMission()
{
    if (!g_hooked) { Log("bahamut: not without the hooks for a load"); return false; }
    if (g_archive) {
        const int state = Call<int>(STATE_RVA, g_archive), users = At<short>(g_archive, 0);
        if (state != IN_MEMORY) Log("bahamut: archive %s is no longer there: state %d, %d users", MISSION, state, users);
        if (users > 0 && state != BROKEN) return true;
        g_archive = nullptr;
        if (state == BROKEN) return false;
    }
    void* archive = Call<void*>(FIND_RVA, (const char*)MISSION);
    if (!archive) { Log("bahamut: the game has no archive %s", MISSION); return false; }
    const int state = Call<int>(STATE_RVA, archive), users = At<short>(archive, 0);
    const bool taken = (Call<unsigned>(LOAD_RVA, archive) & 0xFF) != 0;
    Log("bahamut: archive %s: state %d, %d users, asked for it: state %d, %d users%s", MISSION, state, users,
        Call<int>(STATE_RVA, archive), At<short>(archive, 0), taken ? "" : ", refused");
    if (At<short>(archive, 0) > users) g_archive = archive;
    return g_archive != nullptr;
}

// Inside the game's load, which would otherwise wait for us for ever (test 37).
static void GiveUpMission(const char* why)
{
    if (g_sword) // its model is in there, and it is one more user
        if (void* weapon = ObjectFromHandle((const unsigned*)&g_sword)) Call<void>(UNLOAD_MODEL_RVA, weapon);
    TakeSword();
    void* archive = g_archive;
    g_archive = nullptr;
    Log("bahamut: archive %s given back, %s: state %d, %d users", MISSION, why, Call<int>(STATE_RVA, archive), At<short>(archive, 0));
    if (At<short>(archive, 0) > 0) Call<void>(UNLOAD_RVA, archive);
}

static int (__cdecl* g_originalThrow)(void*) = nullptr;
static int __cdecl ThrowDetour(void* archive)
{
    if (archive && archive == g_archive) GiveUpMission("the game removes it");
    return g_originalThrow(archive);
}

static std::atomic<ULONGLONG> g_lastTick(0);
static unsigned (__cdecl* g_originalPump)(int, int) = nullptr;
static unsigned __cdecl PumpDetour(int one, int other)
{
    if (g_archive && !At<void*>(g_base, PLAYER_RVA) && GetCurrentThreadId() == At<DWORD>(g_base, MAIN_THREAD_RVA)
        && GetTickCount64() - g_lastTick > 2000) GiveUpMission("no player for 2 s");
    return g_originalPump(one, other);
}

// Without a mission, what belongs to his is in the archive we loaded.
static void* (__cdecl* g_originalMissionArchive)() = nullptr;
static void* __cdecl MissionArchiveDetour()
{
    void* archive = g_originalMissionArchive();
    return archive || !g_on ? archive : g_archive;
}

static MH_STATUS Hook(unsigned rva, void* detour, void** original)
{
    const MH_STATUS s = MH_CreateHook(g_base + rva, detour, original);
    return s == MH_OK ? MH_EnableHook(g_base + rva) : s;
}

void StartAvatar(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Body)) return;
    MH_STATUS s = Hook(THROW_RVA, (void*)&ThrowDetour, (void**)&g_originalThrow);
    if (s == MH_OK) s = Hook(PUMP_RVA, (void*)&PumpDetour, (void**)&g_originalPump);
    Log("bahamut: hooks for a load: %s", MH_StatusToString(s));
    g_hooked = s == MH_OK;
    s = Hook(MISSION_ARCHIVE_RVA, (void*)&MissionArchiveDetour, (void**)&g_originalMissionArchive);
    Log("bahamut: archive hook: %s", MH_StatusToString(s));
    s = Hook(MISSION_SOUNDS_RVA, (void*)&MissionSoundsDetour, (void**)&g_originalMissionSounds);
    if (s != MH_OK) g_originalMissionSounds = nullptr;
    Log("bahamut: sounds hook: %s", MH_StatusToString(s));
}

static bool MissionLoaded() { return g_archive && Call<int>(STATE_RVA, g_archive) == IN_MEMORY; }

// For the detailed log: what moves him, a few times after the change.
static void TellAnimations(unsigned char* player)
{
    static ULONGLONG turned = 0, next = 0;
    static int told = 0;
    const ULONGLONG now = GetTickCount64();
    if (turned != g_turned) { turned = g_turned; told = 0; next = now + 500; }
    if (!DetailedLog() || told >= 20 || now < next) return;
    ++told;
    next = now + (told < 5 ? 500 : 3000);
    const void* body = At<void*>(player, P_BODY);
    const void* skeleton = body ? At<void*>(body, B_SKELETON) : nullptr;
    if (!skeleton) { Log("bahamut: no skeleton"); return; }
    const int count = At<int>(skeleton, S_COUNT);
    const unsigned char* plays = At<unsigned char*>(skeleton, S_PLAYS);
    Log("bahamut: stance %d, set %p, group %d, plays %d", At<int>(player, P_STANCE), At<void*>(skeleton, S_SET),
        At<int>(skeleton, S_GROUP), count);
    for (int i = 0; plays && i < count && i < 6; ++i, plays += PLAYS_SIZE) {
        if (!(At<unsigned>(plays, PLAYS_BITS) & 1)) break;
        const int number = At<int>(plays, 0);
        Log("bahamut:   animation %d%s for action %d, bits %X", number, number >= 0 && Call<void*>(ANIMATION_RVA, number) ? "" : " (none)",
            At<int>(plays, PLAYS_ACTION), At<unsigned>(plays, PLAYS_BITS));
    }
}

// ---- His attacks ----

namespace {
struct Attack {
    int       move = -1;
    ULONGLONG since = 0;
    float     low = 0, high = 0; // of the fist, above his feet
    float     ahead = 0;          // the farthest it was in front of him
    bool      landed = false, flames = false, struck = false;
    ULONGLONG land = 0;
    int       hits = 0;
    std::vector<unsigned long long> done; // who was hit by this move
};
}
static Attack g_attack;

// As if the game had found out that the move hits it: damage, sound, pain, crime. Cars and people fly.
static void Strike(unsigned char* player, unsigned char* what, bool vehicle, bool stomp, const float* at, const float* away)
{
    alignas(16) float place[4] = { at[0], At<float>(what, O_PLACE + 4) + (vehicle ? 0.5f : 1.0f), at[1], 0 };
    alignas(16) float back[4] = { -away[0], 0, -away[1], 0 };
    const short    move = At<short>(player, P_MOVE);
    const float    melee = At<float>(player, P_MELEE);
    const unsigned strong = At<unsigned>(player, P_BITS) & VERY_STRONG;
    At<short>(player, P_MOVE) = (short)Move(FIST);
    At<float>(player, P_MELEE) = 1;
    const float usual = Call<float>(MOVE_DAMAGE_RVA, (void*)player); // also depends on the weapon in his hand
    const int   health = vehicle ? At<int>(what, V_MAX_HEALTH) : At<int>(what, P_MAX_HEALTH);
    const float wanted = !vehicle ? PERSON_DAMAGE : (health > 0 ? health : 1000) * (stomp ? STOMP_SHARE : PUNCH_SHARE);
    At<float>(player, P_MELEE) = wanted / (usual > 1 ? usual : 1);
    static int told = 0;
    if (DetailedLog() && told++ < 40) Log("bahamut: hits a %s with %d health for %.0f, usual %.0f", vehicle ? "vehicle" : "person", health, wanted, usual);
    At<unsigned>(player, P_BITS) |= VERY_STRONG; // otherwise vehicles do not mind
    Call<void>(HIT_RVA, (void*)what, (void*)player, (float*)place, (float*)back, nullptr, -1, 0);
    At<short>(player, P_MOVE) = move;
    At<float>(player, P_MELEE) = melee;
    if (!strong) At<unsigned>(player, P_BITS) &= ~VERY_STRONG;
    const unsigned long long handle = At<unsigned long long>(what, O_HANDLE);
    if (!ObjectFromHandle((const unsigned*)&handle)) return;
    // Some only get knocked down by it.
    if (!vehicle && health <= ORDINARY && !(Call<unsigned>(IS_DEAD_RVA, (void*)what) & 0xFF))
        Call<float>(HURT_PERSON_RVA, (void*)what, (void*)player, PERSON_DAMAGE, 0, 0, 0, 0);
    if (vehicle) {
        const void* kind = At<void*>(what, V_KIND);
        const float mass = kind ? At<float>(kind, K_MASS) : 0;
        float share = mass > 1 ? sqrtf(1800 / mass) : 1; // a car, more for a motorcycle, less for a truck
        if (!(share > 0.3f)) share = 0.3f;
        if (share > 1.3f) share = 1.3f;
        alignas(16) float speed[4] = { away[0] * 11 * share, 4 * share, away[1] * 11 * share, 0 };
        Call<void>(SET_SPEED_RVA, (void*)what, (float*)speed);
    }
}

// The place of a vehicle is its middle, so the nearest of five places along it counts.
static void Nearest(unsigned char* o, bool vehicle, const float* to, float* at)
{
    at[0] = At<float>(o, O_PLACE);
    at[1] = At<float>(o, O_PLACE + 8);
    if (!vehicle) return;
    const float x = at[0], z = at[1];
    float best = 1e30f;
    for (int i = -2; i <= 2; ++i) {
        const float px = x + At<float>(o, O_AHEAD) * i * 1.2f, pz = z + At<float>(o, O_AHEAD + 8) * i * 1.2f;
        const float d = (px - to[0]) * (px - to[0]) + (pz - to[1]) * (pz - to[1]);
        if (d < best) { best = d; at[0] = px; at[1] = pz; }
    }
}

// inside(ahead, aside, distance, more room for vehicles) decides, each one once for a move.
template <class F> static void Reach(unsigned char* player, bool fire, F inside)
{
    const void* world = At<void*>(g_base, WORLD_RVA);
    unsigned char** objects = world ? At<unsigned char**>(world, W_OBJECTS) : nullptr;
    if (!objects) return;
    float ax = At<float>(player, O_AHEAD), az = At<float>(player, O_AHEAD + 8);
    const float length = sqrtf(ax * ax + az * az);
    if (length < 0.01f) return;
    ax /= length;
    az /= length;
    std::vector<unsigned long long> found; // hitting one may remove others
    for (int kind : { PERSON, VEHICLE }) {
        if (fire && kind == VEHICLE) continue;
        const unsigned short* numbers = At<unsigned short*>(world, W_KINDS + kind * 12);
        const int count = At<int>(world, W_KINDS + kind * 12 + 8);
        for (int i = 0; numbers && i < count && i < 2000; ++i) {
            unsigned char* o = objects[numbers[i]];
            if (!o || o == player) continue;
            const float own[2] = { At<float>(player, O_PLACE), At<float>(player, O_PLACE + 8) };
            float at[2];
            Nearest(o, kind == VEHICLE, own, at);
            const float x = at[0] - own[0], y = At<float>(o, O_PLACE + 4) - At<float>(player, O_PLACE + 4), z = at[1] - own[1];
            if (fabsf(y) > 4 || !inside(x * ax + z * az, fabsf(x * az - z * ax), sqrtf(x * x + z * z), kind == VEHICLE ? 1.0f : 0.0f)) continue;
            found.push_back(At<unsigned long long>(o, O_HANDLE));
        }
    }
    for (unsigned long long handle : found) {
        bool done = false;
        for (unsigned long long d : g_attack.done) done = done || d == handle;
        unsigned char* o = done ? nullptr : (unsigned char*)ObjectFromHandle((const unsigned*)&handle);
        if (!o) continue;
        g_attack.done.push_back(handle);
        const bool vehicle = At<unsigned char>(o, 0x34) == VEHICLE;
        if (!vehicle && ((Call<unsigned>(IS_DEAD_RVA, (void*)o) & 0xFF) || (Call<unsigned>(IN_VEHICLE_RVA, (void*)o) & 0xFF)
            || (Call<unsigned>(SAME_SIDE_RVA, (void*)player, (void*)o) & 0xFF))) continue;
        ++g_attack.hits;
        if (fire) { Call<void>(IGNITE_RVA, (void*)o, (void*)player, 0, 0, 0, 0, 0); continue; }
        float away[2] = { At<float>(o, O_PLACE) - At<float>(player, O_PLACE), At<float>(o, O_PLACE + 8) - At<float>(player, O_PLACE + 8) };
        const float far_ = sqrtf(away[0] * away[0] + away[1] * away[1]);
        if (far_ > 0.1f) { away[0] /= far_; away[1] /= far_; } else { away[0] = ax; away[1] = az; }
        const float own[2] = { At<float>(player, O_PLACE), At<float>(player, O_PLACE + 8) };
        float at[2];
        Nearest(o, vehicle, own, at);
        Strike(player, o, vehicle, g_attack.move == Move(STOMP), at, away);
    }
}

// The effect belongs to the sword. Without it, or in a mission that is not his, it is played here.
static void StartFlames(unsigned char* player)
{
    alignas(16) float place[4] = {};
    ((float* (__thiscall*)(void*, float*, int))(g_base + HEAD_RVA))(player, place, 0);
    for (int i = 0; i < 3; ++i) place[i] += At<float>(player, O_AHEAD + i * 4);
    const int number = Call<int>(EFFECT_FIND_RVA, "VFX_Avatar_FlameBreath");
    Log("bahamut: flames are effect %d, %.1f m above his feet", number, place[1] - At<float>(player, O_PLACE + 4));
    if (number == -1 || (g_sword && !At<void*>(g_base, MISSION_RVA))) return; // the game plays it with the sword in his hand
    alignas(16) static unsigned char effect[0x200];
    memset(effect, 0, sizeof(effect));
    ((void* (__thiscall*)(void*, int, const float*, const void*))(g_base + EFFECT_INIT_RVA))(effect, number, place, player + O_MATRIX);
    At<void*>(effect, EFFECT_ARCHIVE) = g_archive;
    StopFlames();
    g_flames = Call<unsigned long long>(EFFECT_PLAY_RVA, (void*)effect);
}

// The wave and the sound of a stomp, when the game does not start it by itself.
static void StartWave(unsigned char* player)
{
    const float* p = &At<float>(player, O_PLACE);
    const float* d = &At<float>(player, O_AHEAD);
    ((void (__thiscall*)(void*, float, float, float, float, float, float, int))(g_base + WAVE_START_RVA))(g_base + WAVE_RVA, p[0], p[1], p[2], d[0], d[1], d[2], 1);
}

static bool InFront(float ahead, float aside, float, float more) { return ahead > -0.5f && ahead < 5.5f + more && aside < 2.5f + more; }

static void UpdateAttack(unsigned char* player)
{
    static int told = 0;
    Attack& a = g_attack;
    const ULONGLONG now = GetTickCount64();
    const int move = At<short>(player, P_MOVE);
    const auto stomp = [](float, float, float distance, float more) { return distance < 9 + more; };
    if (move != a.move) {
        if (a.move != -1) {
            if (a.move == Move(STOMP) && a.high > 8 && !a.landed) Reach(player, false, stomp);
            if (!a.struck && a.move != Move(STOMP) && a.move != Move(FLAME) && a.move != Move(DASH) && now - a.since >= 250) Reach(player, false, InFront);
            StopFlames();
            if (DetailedLog() && told++ < 80) Log("bahamut: move %d over after %d ms, fist %.2f to %.2f m above his feet, up to %.1f m ahead, %d hit",
                                                  a.move, (int)(now - a.since), a.low, a.high, a.ahead, a.hits);
        }
        a = Attack();
        a.move = move;
        a.since = now;
        a.low = 1000;
        a.high = -1000;
    }
    if (move == -1) return;
    const float up = At<float>(player, P_FIST + 4) - At<float>(player, O_PLACE + 4);
    if (up < a.low) a.low = up;
    if (up > a.high) a.high = up;
    const int after = (int)(now - a.since);
    if (move == Move(STOMP)) { // he jumps
        if (a.land && now - a.land >= 150) { // the game would have started it by now
            a.land = 0;
            const bool game = At<unsigned char>(g_base, WAVE_RVA) != 0;
            if (!game) StartWave(player);
            if (DetailedLog()) Log("bahamut: shockwave started by %s", game ? "the game" : "us");
        }
        if (a.landed || a.high < 8 || up > 3.5f) return;
        a.landed = true;
        a.land = now;
        if (DetailedLog()) Log("bahamut: landed after %d ms", after);
        Reach(player, false, stomp);
    } else if (move == Move(FLAME)) {
        if (after < 350) return;
        if (!a.flames) { a.flames = true; StartFlames(player); }
        Reach(player, true, [](float ahead, float aside, float, float) { return ahead > 0 && ahead < 14 && aside < 1.5f + ahead * 0.3f; });
    } else if (move == Move(DASH)) {
        Reach(player, false, [](float, float, float distance, float more) { return distance < 2.5f + more; });
    } else if (!a.struck) { // when the fist comes back, or after 600 ms
        const float ahead = (At<float>(player, P_FIST) - At<float>(player, O_PLACE)) * At<float>(player, O_AHEAD)
                          + (At<float>(player, P_FIST + 8) - At<float>(player, O_PLACE + 8)) * At<float>(player, O_AHEAD + 8);
        if (ahead > a.ahead) a.ahead = ahead;
        if (after < 600 && (after < 150 || a.ahead < 1.2f || ahead > a.ahead - 0.15f)) return;
        a.struck = true;
        if (DetailedLog() && told < 80) Log("bahamut: strikes after %d ms, fist %.1f m ahead", after, a.ahead);
        Reach(player, false, InFront);
    }
}

static bool IsAvatar(unsigned char* player)
{
    const int stance = At<int>(player, P_STANCE);
    return stance == AVATAR_STANCE || (stance == MOVE_STANCE && (At<unsigned char>(player, P_MOVE_BITS) & 4));
}

static void TurnBack(unsigned char* player, const char* why)
{
    Log("bahamut: turning back, %s", why); // first, in case it crashes
    TakeSword();
    const int sets = At<int>(g_base, BONE_SETS_RVA);
    const bool neverMade = At<int>(g_base, NEVER_MADE_RVA) == -1;
    Call<unsigned>(TURN_RVA, 0);
    if (neverMade) At<int>(g_base, BONE_SETS_RVA) = sets;
    if (At<void*>(player, P_DEFINITION) != g_ownDefinition) {
        Log("bahamut: the game gave him another definition, the own one back");
        At<void*>(player, P_DEFINITION) = g_ownDefinition;
    }
    GiveClothesBack();
    Stop("off");
}

// Everything the game's function takes for granted, because in the mission it is there.
static const char* Missing()
{
    const void* model = At<void*>(g_definition, D_MODEL);
    if (!Call<void*>(MESH_RVA, At<const char*>(g_definition, D_MESH), model)) return "its mesh";
    if (!Call<void*>(BONES_RVA, (const char*)BONES, model) && !Call<void*>(BONES_RVA, (const char*)BONES, (void*)NONE)) return "its bones";
    if (!Call<void*>(SET_RVA, (const char*)ANIMATIONS)) return "its animations";
    if (!At<void*>(g_base, BALL_RVA)) return "the weapon of an attack";
    return nullptr;
}

static void Turn(unsigned char* player)
{
    if (const char* what = Missing()) { Log("bahamut: %s not found", what); Stop("not possible here"); return; }
    if (!KeepClothes(ITEM)) { Stop("his own clothes are not loaded yet, or the suit is missing"); return; }
    g_ownDefinition = At<void*>(player, P_DEFINITION);
    Log("bahamut: turning, own definition %p, takes %.2f of the damage", g_ownDefinition, At<float>(g_base, HURT_RVA));
    ((int (__thiscall*)(void*, int, int, int, int))(g_base + EQUIP_RVA))(player + P_CARRIES, BARE_HANDS, 1, 0, 0);
    Call<unsigned>(TURN_RVA, 1);
    g_on = true;
    g_turned = GetTickCount64();
    if (At<void*>(player, P_DEFINITION) != g_definition) { TurnBack(player, "the game did not do all of it"); return; }
    Log("bahamut: on, stance %d", At<int>(player, P_STANCE));
    g_attack = Attack();
    LoadSounds();
    GiveSword(player);
    StrongWave(true);
}

void AvatarOffNow(const char* why)
{
    unsigned char* player = GetCurrentPlayer();
    if (g_on && player && At<void*>(player, P_DEFINITION) == g_definition) TurnBack(player, why);
    else if (g_wanted) Stop(why);
    ReleaseOld(true);
}

// Something else can change the stance. Without it he moves like himself, with its bones.
static void KeepStance(unsigned char* player)
{
    static ULONGLONG lost = 0;
    const ULONGLONG now = GetTickCount64();
    if (IsAvatar(player)) { lost = 0; return; }
    if (!lost) { lost = now; return; }
    if (now - lost < 1500) return;
    lost = 0;
    static int told = 0;
    if (told++ < 20) Log("bahamut: stance was %d, set again", At<int>(player, P_STANCE));
    Call<void>(STANCE_RVA, (void*)player, AVATAR_STANCE, 0, -1.0f);
}

void UpdateAvatar(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player) return;
    g_lastTick = GetTickCount64();
    ReleaseOld(false);
    if (g_bank && g_bankDue && GetTickCount64() >= g_bankDue) FreeSounds(false);
    if (g_on && At<void*>(player, P_DEFINITION) != g_definition) { // a load, or a mission gave him his own body
        GiveClothesBack();
        Stop("off, the game gave him his own body");
        return;
    }
    if (!g_wanted && !g_on) {
        if (g_request != NONE) Stop("no longer wanted");
        // His own mission has it too, and throws it away at its end. Nothing of ours may be left then.
        if (MissionLoaded() && At<void*>(g_base, MISSION_RVA) && At<short>(g_archive, 0) > 1) GiveUpMission("the mission uses it itself");
        return;
    }
    const bool vehicle = Call<char>(IN_VEHICLE_RVA, (void*)player) != 0, dead = Call<char>(IS_DEAD_RVA, (void*)player) != 0;
    if (g_on) {
        if (vehicle || dead) return;
        if (coop || !g_wanted) { TurnBack(player, coop ? "co-op" : "chosen"); return; }
        if (ShopOrScene()) { TurnBack(player, "a shop is open or a scene begins"); return; }
        if (!ClothesKept() && GetTickCount64() - g_turned > 1000) { TurnBack(player, "other clothes were put on"); return; }
        if (!MissionLoaded()) { TurnBack(player, "his animations are gone"); return; }
        KeepStance(player);
        KeepSword(player);
        TellAnimations(player);
        UpdateAttack(player);
        return;
    }
    if (coop) { Stop("not in co-op"); return; }
    if (vehicle || dead || ShopOrScene()) { g_since = GetTickCount64(); return; }
    if (g_request == NONE) {
        g_definition = Call<void*>(DEFINITION_RVA, (const char*)NAME, 0);
        if (!g_definition) { Stop("not in the game's list"); return; }
        Log("bahamut: loading, mesh \"%s\"", At<const char*>(g_definition, D_MESH) ? At<const char*>(g_definition, D_MESH) : "?");
        Call<void>(REQUEST_RVA, &g_request, "player1", g_definition, 5); // as for the body of somebody else
        if (g_request == NONE) { Stop("the game did not take the request"); return; }
        if (!LoadMission()) { Stop("not without the animations of his mission"); return; }
        return;
    }
    const ULONGLONG waited = GetTickCount64() - g_since;
    if ((Call<unsigned>(IS_LOADED_RVA, g_definition) & 0xFF) && MissionLoaded() && !ClothesLoading(player)) {
        Log("bahamut: loaded after %d ms", (int)waited);
        Turn(player);
        return;
    }
    if (waited > 20000) {
        Log("bahamut: archive %s: state %d", MISSION, g_archive ? Call<int>(STATE_RVA, g_archive) : -1);
        Stop(MissionLoaded() ? "the model does not load" : "his animations do not load");
    }
}
