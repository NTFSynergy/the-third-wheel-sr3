// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <vector>
#include "avatar.h"
#include "body.h"
#include "cheats.h"
#include "city.h"
#include "settings.h"
#include "suits.h"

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
// The animations by file. An entry belongs to a set and names an animation, which names a file.
static const unsigned SETS_RVA = 0x0627EE08 - BASE, SET_SIZE = 0x18;
static const unsigned ENTRY_SET_RVA = 0x064C3868 - BASE, ENTRY_ANIMATION_RVA = 0x064F4D80 - BASE; // an int each
static const int      ENTRIES = (ENTRY_ANIMATION_RVA - ENTRY_SET_RVA) / 4;
static const unsigned ANIMATIONS_RVA = 0x0627F948 - BASE, ANIMATION_COUNT_RVA = 0x06538358 - BASE, ANIMATION_SIZE = 0x44;
static const unsigned A_FILE = 0x08, A_BITS = 0x2C, MIXED = 0xC0000000; // made from others, has no file
static const unsigned FILES_RVA = 0x0647E440 - BASE, FILE_COUNT_RVA = 0x06315C78 - BASE, FILE_SIZE = 0x24, F_DATA = 0x20;
static const unsigned D_MESH = 0x08, D_MODEL = 0xD8; // definition
static const unsigned P_DEFINITION = 0xF4, P_STANCE = 0xCC8, P_MOVE_BITS = 0x15C5, P_CARRIES = 0x1B78;
static const int      AVATAR_STANCE = 0x10, MOVE_STANCE = 0x0C; // the second while it attacks, with bit 4
static const int      BARE_HANDS = 0;
static const unsigned NONE = 0xFFFFFFFF;
static const char     NAME[] = "npc_bahamut", ITEM[] = "Bahamut Suit", BONES[] = "avatar.rig", ANIMATIONS[] = "Avatar";
static const char     ZONE[] = "m16"; // his mission. Its animations and effects are in no other archive

static unsigned char* g_base = nullptr;
static std::atomic<bool> g_wanted(false), g_on(false);
static void*     g_definition = nullptr;
static void*     g_ownDefinition = nullptr;
static unsigned  g_request = NONE, g_old = NONE; // the second is given up a little later
static ULONGLONG g_since = 0, g_oldSince = 0, g_turned = 0;
static ULONGLONG g_returnZone = 0; // since when the zone is no longer needed
static std::vector<int> g_files;   // of his animations

template <class T> static T& At(const void* p, unsigned offset) { return *(T*)((char*)p + offset); }
template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

bool AvatarWanted() { return g_wanted; }
bool AvatarOn() { return g_on; }
void StartAvatar(unsigned char* exeBase) { g_base = exeBase; }

// What was drawn last may still use the model.
static void ReleaseOld(bool now)
{
    if (g_old == NONE || (!now && GetTickCount64() - g_oldSince < 3000)) return;
    Call<void>(RELEASE_RVA, &g_old);
    g_old = NONE;
}

static void Stop(const char* why)
{
    Log("bahamut: %s", why);
    g_wanted = g_on = false;
    g_returnZone = GetTickCount64();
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

// How many of his animations are in memory.
static int AnimationsThere()
{
    if (g_files.empty()) {
        const char* set = (const char*)Call<void*>(SET_RVA, (const char*)ANIMATIONS);
        if (!set) return 0;
        const int number = (int)(set - (char*)(g_base + SETS_RVA)) / (int)SET_SIZE;
        const int* sets = &At<int>(g_base, ENTRY_SET_RVA);
        const int* animations = &At<int>(g_base, ENTRY_ANIMATION_RVA);
        for (int i = 0; i < ENTRIES; ++i) {
            if (sets[i] != number || animations[i] < 0 || animations[i] >= At<int>(g_base, ANIMATION_COUNT_RVA)) continue;
            const unsigned char* animation = g_base + ANIMATIONS_RVA + animations[i] * ANIMATION_SIZE;
            const int file = At<int>(animation, A_FILE);
            if ((At<unsigned>(animation, A_BITS) & MIXED) || file < 0 || file >= At<int>(g_base, FILE_COUNT_RVA)) continue;
            if (std::find(g_files.begin(), g_files.end(), file) == g_files.end()) g_files.push_back(file);
        }
    }
    int there = 0;
    for (int file : g_files) if (At<void*>(g_base, FILES_RVA + file * FILE_SIZE + F_DATA)) ++there;
    return there;
}

static bool IsAvatar(unsigned char* player)
{
    const int stance = At<int>(player, P_STANCE);
    return stance == AVATAR_STANCE || (stance == MOVE_STANCE && (At<unsigned char>(player, P_MOVE_BITS) & 4));
}

static void TurnBack(unsigned char* player, const char* why)
{
    Log("bahamut: turning back, %s", why); // first, in case it crashes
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
    Log("bahamut: on, stance %d, %d of %d animations in memory", At<int>(player, P_STANCE), AnimationsThere(), (int)g_files.size());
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
    ReleaseOld(false);
    // What moved last may still use the animations.
    if (g_returnZone && GetTickCount64() - g_returnZone > 3000 && !ShopOrScene()) {
        ReturnZone();
        g_returnZone = 0;
    }
    if (g_on && At<void*>(player, P_DEFINITION) != g_definition) { // a load, or a mission gave him his own body
        GiveClothesBack();
        Stop("off, the game gave him his own body");
        return;
    }
    if (!g_wanted && !g_on) {
        if (g_request != NONE) Stop("no longer wanted");
        return;
    }
    const bool vehicle = Call<char>(IN_VEHICLE_RVA, (void*)player) != 0, dead = Call<char>(IS_DEAD_RVA, (void*)player) != 0;
    if (g_on) {
        if (vehicle || dead) return;
        if (coop || !g_wanted) { TurnBack(player, coop ? "co-op" : "chosen"); return; }
        if (ShopOrScene()) { TurnBack(player, "a shop is open or a scene begins"); return; }
        if (!ClothesKept() && GetTickCount64() - g_turned > 1000) { TurnBack(player, "other clothes were put on"); return; }
        static ULONGLONG looked = 0;
        if (GetTickCount64() - looked > 500) {
            looked = GetTickCount64();
            static int before = 0;
            const int there = AnimationsThere();
            if (!there && before) { before = 0; TurnBack(player, "his animations are gone"); return; }
            before = there;
        }
        KeepStance(player);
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
        Log("bahamut: %d of %d animations in memory before", AnimationsThere(), (int)g_files.size());
        if (!BorrowZone(ZONE)) { Stop("no animations without the zone of his mission"); return; }
        g_returnZone = 0;
        return;
    }
    const ULONGLONG waited = GetTickCount64() - g_since;
    if ((Call<unsigned>(IS_LOADED_RVA, g_definition) & 0xFF) && AnimationsThere() && !ClothesLoading(player)) {
        Log("bahamut: loaded after %d ms", (int)waited);
        Turn(player);
        return;
    }
    if (waited > 20000) Stop(AnimationsThere() ? "the model does not load" : "his animations do not load");
}
