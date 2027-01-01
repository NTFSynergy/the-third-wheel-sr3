// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <map>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "MinHook.h"
#include "body.h"
#include "cheats.h"
#include "homies.h"
#include "protect.h"
#include "settings.h"
#include "stall.h"
#include "suits.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// A cutscene needs the memory: cdecl(why), unloads every person and vehicle at once. The flag
// is set until they are allowed again; with a count of 0 nothing happens.
static const unsigned UNLOAD_RVA = 0x00BBB090 - BASE;
static const unsigned UNLOADED_RVA = 0x05D29CA9 - BASE, UNLOAD_COUNT_RVA = 0x05D29CA0 - BASE;
static const unsigned MAIN_THREAD_RVA = 0x04732114 - BASE; // the only one that may do it
// A model in memory counts its users (a short, its first field) and goes with the last one.
static const unsigned USE_RVA = 0x00DB40E0 - BASE, LEAVE_RVA = 0x00DB3D10 - BASE, STATE_RVA = 0x00DB3DA0 - BASE; // cdecl(it)
static const unsigned D_CONTAINER = 0xD8;
static const int IN_MEMORY = 3;
static const unsigned NEW_PLAYER_RVA = 0x009DDB90 - BASE; // this = what he is made from, (person or null, local)
static const unsigned CHANGE_RVA     = 0x009E2AD0 - BASE; // cdecl(player, hash of the person, hash of the animations, tell co-op)
static const unsigned GIVE_BACK_RVA  = 0x009E2E00 - BASE; // cdecl(player, 1)
static const unsigned REQUEST_RVA    = 0x00BBA400 - BASE; // cdecl(out request, name, definition, priority)
static const unsigned RELEASE_RVA    = 0x00BBA530 - BASE; // cdecl(request)
static const unsigned IS_LOADED_RVA  = 0x00BB75D0 - BASE; // cdecl(definition)
static const unsigned HASH_RVA       = 0x00DA2A90 - BASE; // this = result, (text, 0, -1)
static const unsigned IN_VEHICLE_RVA = 0x009B85A0 - BASE; // cdecl(human)
static const unsigned IS_DEAD_RVA    = 0x0096E960 - BASE; // cdecl(human)
static const unsigned NO_HASH_RVA    = 0x05ED21E4 - BASE; // hash of nothing = the person's usual animations
static const unsigned AIM_SETUP_RVA  = 0x009B2220 - BASE; // cdecl(human, 1): finds the bones for aiming
static const unsigned NEW_RIG_RVA    = 0x004A8340 - BASE; // cdecl(rig of the head, of its mesh), number or -1
static const unsigned FREE_RIG_RVA   = 0x004A83E0 - BASE; // cdecl(number)
static const unsigned ATTACH_RIG_RVA = 0x004A8510 - BASE; // cdecl(number, number of the one it follows)
static const unsigned FREE_MATERIAL_RVA = 0x00752720 - BASE; // cdecl(material)
static const unsigned FIND_BONE_RVA  = 0x004A8260 - BASE; // cdecl(bones, name), number or -1
static const unsigned BONE_PLACE_RVA = 0x004A8280 - BASE; // cdecl(bones, name)
static const unsigned TWIST_RVA      = 0x004A8CE0 - BASE; // cdecl(rig, bone, other bone, its place, share)
static const unsigned TWIST_BACK_RVA = 0x004A8C00 - BASE; // cdecl(rig, bone, place of the other, share)
static const unsigned JOINT_RVA      = 0x004A8DB0 - BASE; // cdecl(rig, bone, place, place of the target)
static const unsigned NEW_CLOTH_RVA  = 0x007412C0 - BASE; // cdecl(name, rig): hair and cloth that swing, null if none
static const unsigned FREE_CLOTH_RVA = 0x0073FB20 - BASE; // cdecl(it)
static const unsigned ITEM_SET_RVA   = 0x008FE860 - BASE; // this = properties, (item, position, orientation, flags)
static const unsigned ITEM_PLACE_RVA = 0x008FAC60 - BASE; // this = properties, (player's +0x7C)
static const unsigned CREATE_RVA     = 0x0047DA60 - BASE; // this = object table, (type, properties)
static const unsigned END_SET_RVA    = 0x0047D030 - BASE; // this = properties
static const unsigned HOLD_RVA       = 0x009207C0 - BASE; // this = who wears it, (object, bone, -1, 0, 1)
static const unsigned DELETE_RVA     = 0x00852DF0 - BASE; // cdecl(object, 0, 0)
static const unsigned OBJECTS_RVA    = 0x05849CD0 - BASE;
static const unsigned DRAW_CLOTHES_RVA = 0x009ED110 - BASE; // cdecl(human, position, orientation, customization, visible)
static const unsigned MOVE_CLOTHES_RVA = 0x009EE610 - BASE; // cdecl(human, slot or -1)
static const unsigned SET_RVA = 0x0049D040 - BASE; // cdecl(name): a set of animations, null if there is none
static const unsigned P_WOMAN = 0xA41;  // he himself
static const unsigned P_HEELS = 0x1B4C; // he wears shoes with heels; +1 never; from +4 height, angle and two more
static const unsigned HEELS_RVA = 0x00999C10 - BASE; // cdecl(human): notes them, before every picture
static const unsigned SOUND_RVA  = 0x00552B90 - BASE; // cdecl(): sound of the player's shoes and clothes
static const unsigned SWITCH_RVA = 0x004863C0 - BASE; // cdecl(group, value, emitter)
static const unsigned P_EMITTER = 0xCE0;
// The table of all clothes, as in suits.cpp.
static const unsigned ITEMS_IN_CODE_RVA = 0x00827278 - BASE, ITEM_COUNT_RVA = 0x056E2F08 - BASE;
static const unsigned I_SIZE = 0x7C, I_NAME = 0x08, I_SLOT = 0x20, I_HEEL_ANGLE = 0x64, I_SOUND = 0x6C;
static const int SHOE_SLOT = 0x0E;
static const float HIGH_HEEL = 15.0f; // degrees
static const unsigned B_LOOK = 0x04, B_READY = 0x0C, B_LIFT = 0x1C, LOOK_ANGLE = 0x1C, LOOK_HEIGHT = 0x20;
static const unsigned B_SKELETON = 0x10, S_SET = 0x30;
// The three screens for changing him: surgeon and a new character, clothes, and one more the
// game treats the same way. Bit 1: open, 2: closing, 4: ready.
static const unsigned SHOPS_RVA[] = { 0x056D41FE - BASE, 0x056D431E - BASE, 0x056D5276 - BASE };
static const unsigned RIGS_RVA = 0x066E9F04 - BASE, RIG_COUNT_RVA = 0x066E9EFA - BASE, RIG_SIZE = 0x3A0, RIG_BONES = 0x14, RIG_FOLLOWS = 0x30;
static const unsigned P_CUSTOMIZATION = 0x2088, C_LOADED = 0x08, C_NEXT = 0x10, L_RIG = 0x64; // pieces of clothing, in a ring
static const unsigned P_AIM = 0xED0, P_STANCE = 0x1CC4;
static const unsigned P_FLAGS = 0x1D97, P_OWN_BODY = 0x1DA8; // own body: only while he has another one
static const unsigned char F_CHANGED = 0x40;
static const unsigned D_NAME = 0x08, D_HEADS = 0x60, D_HEAD_LIST = 0x64; // definition
// The head is a model of its own. The game draws number P_HEAD of his definition, moved by
// the rig P_HEAD_RIG, with the picture P_HEAD_PICTURE if there are several.
static const unsigned P_DEFINITION = 0xF4, P_HEAD_RIG = 0x124, P_HEAD = 0x128, P_HEAD_PICTURE = 0x12C;
static const unsigned HEAD_RIG = 0x1C, HEAD_MESH = 0x20, HEAD_PICTURES = 0x30, MESH_RIG = 0x4C;
// Made by the game while it draws the head: the drawn head itself, and its materials.
static const unsigned P_DRAWN_HEAD = 0x120, P_MATERIALS[2] = { 0x164, 0x194 };
static const unsigned P_BODY = 0xD24, B_MESH = 0x00, B_RIG = 0x14, BODY_MESH_BONES = 0x58;
static const unsigned P_PERSON = 0xF0; // entry in the list of people
static const unsigned P_AIM_BONES = 0x1004, AIM_BONE_SIZE = 0x60; // nine, from the spine to the eyes
// Arms and legs for holding weapons and handlebars: three bones each, then their number and
// how much of it is applied. Read from the definition when a model is loaded.
static const unsigned P_GRIPS = 0xE40, GRIP_SIZE = 0x14, G_SHARE = 0x0C;
static const unsigned P_CLOTH = 0xD34, D_CLOTH = 0x10;
// Parts besides the head, such as hair, hats and the head of a mascot: either an object of its
// own or a part of the body's model. With P_PARTS above 0 only the listed ones are drawn.
static const unsigned D_EXTRAS = 0x68, D_EXTRA_LIST = 0x6C;
static const unsigned P_PARTS = 0x1600, P_EXTRA_SHOWN = 0x1604, P_EXTRAS = 0x1610, P_EXTRA_LIST = 0x1614;
static const int MOST_EXTRAS = 12;
static const unsigned EXTRAS_SIZE = P_EXTRA_LIST + MOST_EXTRAS * 4 - P_PARTS;
struct Extra { const char** item; int part, c8, cC; float from; int flag, c18, bone; float chance; int count; Extra* more; };
struct ExtraPlace { int c0; float chance; int count; Extra* list; };
static_assert(sizeof(Extra) == 0x2C && sizeof(ExtraPlace) == 0x10, "as in the game");
static const unsigned NONE = 0xFFFFFFFF;

// heels: sounds like it. Their models have no heels the game knows of.
static const struct { const char* shown; const char* name; bool woman; bool heels; } BODIES[] = {
    { "Your own", nullptr },
    { "Shaundi", "npc_Shaundi", true, true }, { "Pierce", "npc_Pierce" }, { "Kinzie", "npc_Kinzie", true, true }, { "Gat", "npc_Gat" },
    { "Zimos", "npc_Zimos" }, { "Angel", "npc_Angel" }, { "Viola", "npc_Viola_saints", true, true },
    { "Josh Birk", "npc_Josh" }, { "Killbane", "npc_Killbane" }, { "Matt Miller", "npc_Matt_Miller" },
    { "Phillipe", "npc_Phillipe_Loren" }, { "Cyrus", "npc_Cyrus_Temple" }, { "Kia", "npc_Kia", true },
    { "Mayor Reynolds", "npc_Mayor_Reynolds" }, { "Jane", "npc_jane_valderrama", true }, { "Professor Genki", "npc_ped_genki" },
    { "CheapyD", "npc_CheapyD" }, { "Tammy", "npc_tami", true, true }, { "Zombie Gat", "npc_Gat_zombie" },
};
// Not in the list: Oleg, as a brute he has other animations and cannot shoot.
static const int COUNT = sizeof(BODIES) / sizeof(BODIES[0]);

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;

template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

typedef void* (__fastcall* NewPlayerFn)(void* self, void* unused, void* person, int local);
static NewPlayerFn g_original = nullptr;
static int g_aimLines = 0;
static std::atomic<int>  g_chosen(0), g_current(0);
static std::atomic<int>  g_afterShop(0); // who he was before he went into a shop
static std::atomic<bool> g_newPlayer(false);

// The game keeps a model while somebody has a request for it.
static unsigned  g_request = NONE;  // for the body he has
static unsigned  g_next = NONE;     // for the chosen one
static int       g_nextBody = 0;
static ULONGLONG g_since = 0;

int BodyCount() { return COUNT; }
const char* BodyName(int index) { return index >= 0 && index < COUNT ? BODIES[index].shown : ""; }
int ChosenBody() { return g_afterShop ? g_afterShop : g_chosen; }
bool BodyWaitsForShop() { return g_afterShop != 0; }
int CurrentBody() { return g_current; }

static void Release(unsigned& request)
{
    if (request != NONE) Call<void>(RELEASE_RVA, &request);
    request = NONE;
}

// Not at once: what was drawn last may still use the model.
struct Old { unsigned request; void* model; ULONGLONG since; };
static std::vector<Old> g_old;

static void* g_model = nullptr; // of the body he has, with us as one more user; null if not

static void ReleaseLater(unsigned& request)
{
    if (request != NONE || g_model) g_old.push_back({ request, g_model, GetTickCount64() });
    request = NONE;
    g_model = nullptr;
}

static bool OnMainThread() { return GetCurrentThreadId() == At<DWORD>(g_base, MAIN_THREAD_RVA); }

// So it stays when the game unloads everybody, as the game does for his own body (0x9DBCA7).
static void KeepModel(void* definition)
{
    void* model = At<void*>(definition, D_CONTAINER);
    if (!model || !OnMainThread() || Call<int>(STATE_RVA, model) != IN_MEMORY) { Log("body: the model cannot be kept"); return; }
    const int users = At<short>(model, 0);
    Call<void>(USE_RVA, model);
    if (At<short>(model, 0) == users + 1) g_model = model;
    else Log("body: the model is not kept, %d users", At<short>(model, 0));
}

static void ReleaseOld()
{
    for (size_t i = 0; i < g_old.size();) {
        if (GetTickCount64() - g_old[i].since < 1000) { ++i; continue; }
        Release(g_old[i].request);
        if (g_old[i].model) Call<void>(LEAVE_RVA, g_old[i].model);
        g_old.erase(g_old.begin() + i);
    }
}

struct Head { unsigned rig, number, picture; void* drawn; void* materials[2]; };
static Head     g_ownHead;
static void*    g_ownDefinition = nullptr; // null while he is himself
static unsigned g_headRig = NONE;
static void*    g_ownCloth = nullptr;
static unsigned char g_ownExtras[EXTRAS_SIZE];
struct Handle { unsigned v[2]; };
static std::vector<Handle> g_items; // objects he wears with the other body

// The order is the game's. The drawn head uses the rig, so neither may be left behind.
static void TakeOffHead(unsigned char* player)
{
    At<unsigned>(player, P_HEAD) = NONE;
    At<unsigned>(player, P_HEAD_RIG) = NONE;
    At<unsigned>(player, P_HEAD_PICTURE) = NONE;
    if (g_headRig != NONE) Call<void>(FREE_RIG_RVA, g_headRig);
    g_headRig = NONE;
    void*& drawn = At<void*>(player, P_DRAWN_HEAD);
    if (drawn) ((void (__thiscall*)(void*))(*(void***)drawn)[2])(drawn);
    drawn = nullptr;
    for (unsigned where : P_MATERIALS) {
        void*& material = At<void*>(player, where);
        if (material) Call<void>(FREE_MATERIAL_RVA, material);
        material = nullptr;
    }
}

static void TakeOffExtras(unsigned char* player)
{
    void*& cloth = At<void*>(player, P_CLOTH);
    if (cloth) Call<void>(FREE_CLOTH_RVA, cloth); // before its rig goes
    cloth = nullptr;
    memset(player + P_PARTS, 0, EXTRAS_SIZE);
    for (const Handle& h : g_items)
        if (void* object = ObjectFromHandle(h.v)) Call<void>(DELETE_RVA, object, 0, 0);
    g_items.clear();
}

// Bones with which he holds things. With those of another body the left hand drifts off.
static void SetGrips(unsigned char* player, const unsigned char* definition)
{
    const auto byteAt = [&](unsigned at) { return (short)*(const signed char*)(definition + at); };
    const auto shortAt = [&](unsigned at) { return *(const short*)(definition + at); };
    const short bones[4][3] = {
        { byteAt(0xA9), byteAt(0xAA), shortAt(0xB4) }, { byteAt(0xAB), byteAt(0xAC), shortAt(0xB6) },
        { byteAt(0xA1), byteAt(0xA2), byteAt(0xA5) }, { byteAt(0xA3), byteAt(0xA4), byteAt(0xA7) },
    };
    std::string now, before;
    for (int i = 0; i < 4; ++i) {
        unsigned char* grip = player + P_GRIPS + i * GRIP_SIZE;
        for (int k = 0; k < 3; ++k) {
            short& bone = At<short>(grip, k * 2);
            before += " " + std::to_string(bone);
            now += " " + std::to_string(bones[i][k]);
            bone = bones[i][k];
        }
        At<float>(grip, G_SHARE) = 0.0f;
    }
    if (DetailedLog()) Log("body: bones for holding%s, before%s", now.c_str(), before.c_str());
}

static void Wear(unsigned char* player, const Extra& extra)
{
    // As in the game's own function; it calls the same four for everybody it makes.
    alignas(16) unsigned char set[0x80] = {};
    unsigned char flags[4] = { 0, (unsigned char)(extra.flag ? 0x30 : 0x10), 0, 0 };
    ((void* (__thiscall*)(void*, const void*, void*, void*, void*))(g_base + ITEM_SET_RVA))(
        set, extra.item, player + 0x40, player + 0x4C, flags);
    At<unsigned>(set, 0x08) = At<unsigned>(player, 0x08);
    At<unsigned>(set, 0x0C) = At<unsigned>(player, 0x0C);
    ((void (__thiscall*)(void*, unsigned))(g_base + ITEM_PLACE_RVA))(set, At<unsigned>(player, 0x7C));
    void* object = ((void* (__thiscall*)(void*, int, void*))(g_base + CREATE_RVA))(g_base + OBJECTS_RVA, 0x1E, set);
    if (object) {
        At<unsigned>(object, 0x180) = At<unsigned>(player, 0x08);
        At<unsigned>(object, 0x184) = At<unsigned>(player, 0x0C);
        ((void (__thiscall*)(void*, void*, int, int, int, int))(g_base + HOLD_RVA))(player, object, extra.bone, -1, 0, 1);
        g_items.push_back({ { At<unsigned>(object, 0x08), At<unsigned>(object, 0x0C) } });
    }
    ((void (__thiscall*)(void*))(g_base + END_SET_RVA))(set);
    Log("body: wears %s on bone %d%s", *extra.item ? *extra.item : "?", extra.bone, object ? "" : ", not made");
}

static float Chance() { return (float)rand() / (float)RAND_MAX; }

static const Extra* Pick(const Extra* list, int count)
{
    float left = Chance();
    for (int i = 0; list && i < count; ++i) {
        left -= list[i].chance;
        if (list[i].chance > 0.0f && left <= 0.0f) return &list[i];
    }
    return nullptr;
}

static void PutOnExtras(unsigned char* player, unsigned char* definition)
{
    const unsigned rig = At<unsigned>(At<void*>(player, P_BODY), B_RIG);
    const char* cloth = At<const char*>(definition, D_CLOTH);
    void* made = cloth && *cloth ? Call<void*>(NEW_CLOTH_RVA, cloth, rig) : nullptr;
    if (made) At<unsigned>(made, 0x38) |= 8;
    At<void*>(player, P_CLOTH) = made;

    const auto add = [&](const Extra* extra) {
        int& count = At<int>(player, P_EXTRAS);
        if (!extra || count >= MOST_EXTRAS) return;
        At<const Extra*>(player, P_EXTRA_LIST + count * 4) = extra;
        At<unsigned char>(player, P_EXTRA_SHOWN + count) = 1;
        ++count;
        if (extra->item) Wear(player, *extra);
        else if (extra->part >= 0) { ++At<int>(player, P_PARTS); Log("body: part %d of the model", extra->part); }
    };
    const ExtraPlace* places = At<const ExtraPlace*>(definition, D_EXTRA_LIST);
    const int count = places ? At<int>(definition, D_EXTRAS) : 0;
    for (int i = 0; i < count; ++i) {
        if (places[i].chance <= 0.0f || Chance() > places[i].chance) continue;
        const Extra* extra = Pick(places[i].list, places[i].count);
        add(extra);
        if (extra) add(Pick(extra->more, extra->count));
    }
    Log("body: swinging parts \"%s\"%s, %d places for extras, %d used", cloth ? cloth : "", made ? "" : " none", count,
        At<int>(player, P_EXTRAS));
}

// Everything that belongs to the body he has now, before that body goes.
static void TakeOffAll(unsigned char* player)
{
    TakeOffExtras(player);
    TakeOffHead(player);
}

static void OwnParts(unsigned char* player)
{
    if (!g_ownDefinition) return;
    TakeOffAll(player);
    At<void*>(player, P_CLOTH) = g_ownCloth;
    memcpy(player + P_PARTS, g_ownExtras, EXTRAS_SIZE);
    SetGrips(player, (unsigned char*)g_ownDefinition);
    At<void*>(player, P_DEFINITION) = g_ownDefinition;
    At<void*>(player, P_DRAWN_HEAD) = g_ownHead.drawn;
    for (int i = 0; i < 2; ++i) At<void*>(player, P_MATERIALS[i]) = g_ownHead.materials[i];
    At<unsigned>(player, P_HEAD_RIG) = g_ownHead.rig;
    At<unsigned>(player, P_HEAD_PICTURE) = g_ownHead.picture;
    At<unsigned>(player, P_HEAD) = g_ownHead.number;
    g_ownDefinition = nullptr;
}

// As the game does it when somebody's model has been loaded.
static void PutOnHead(unsigned char* player, unsigned char* definition)
{
    if (!g_ownDefinition) {
        g_ownDefinition = At<void*>(player, P_DEFINITION);
        g_ownHead = { At<unsigned>(player, P_HEAD_RIG), At<unsigned>(player, P_HEAD), At<unsigned>(player, P_HEAD_PICTURE),
                      At<void*>(player, P_DRAWN_HEAD), { At<void*>(player, P_MATERIALS[0]), At<void*>(player, P_MATERIALS[1]) } };
        At<void*>(player, P_DRAWN_HEAD) = nullptr;
        for (unsigned where : P_MATERIALS) At<void*>(player, where) = nullptr;
        g_ownCloth = At<void*>(player, P_CLOTH);
        At<void*>(player, P_CLOTH) = nullptr;
        memcpy(g_ownExtras, player + P_PARTS, EXTRAS_SIZE);
        memset(player + P_PARTS, 0, EXTRAS_SIZE);
        if (DetailedLog()) Log("body: own swinging parts %p, %d extras", g_ownCloth, At<int>(g_ownExtras, P_EXTRAS - P_PARTS));
        if (DetailedLog()) Log("body: own head %d, rig %X, picture %d, %d in the list, drawn %p", (int)g_ownHead.number, g_ownHead.rig,
            (int)g_ownHead.picture, At<int>(g_ownDefinition, D_HEADS), g_ownHead.drawn);
    }
    TakeOffHead(player);
    At<void*>(player, P_DEFINITION) = definition;
    unsigned char* head = At<int>(definition, D_HEADS) > 0 ? At<unsigned char*>(definition, D_HEAD_LIST) : nullptr;
    void* rig = head ? At<void*>(head, HEAD_RIG) : nullptr;
    void* mesh = head ? At<void*>(head, HEAD_MESH) : nullptr;
    void* body = At<void*>(player, P_BODY);
    if (!rig || !mesh || !body) { Log("body: no head, rig %p, mesh %p", rig, mesh); return; }
    g_headRig = Call<unsigned>(NEW_RIG_RVA, rig, At<void*>(mesh, MESH_RIG));
    if (g_headRig == NONE) { Log("body: the game has no room for the head"); return; }
    Call<void>(ATTACH_RIG_RVA, g_headRig, At<unsigned>(body, B_RIG));
    const int pictures = At<int>(head, HEAD_PICTURES);
    At<unsigned>(player, P_HEAD_RIG) = g_headRig;
    At<unsigned>(player, P_HEAD_PICTURE) = pictures > 0 ? 0 : NONE;
    At<unsigned>(player, P_HEAD) = 0;
    Log("body: head on, rig %X, %d pictures", g_headRig, pictures);
}

// Helper bones of arms and legs that follow others, for example the forearm the hand. The
// game sets them up when a person's model has been loaded, but not when it changes a body.
static void SetUpLimbs(unsigned char* player)
{
    void* person = At<void*>(player, P_PERSON);
    void* body = At<void*>(player, P_BODY);
    void* mesh = body ? At<void*>(body, B_MESH) : nullptr;
    void* bones = mesh ? At<void*>(mesh, BODY_MESH_BONES) : nullptr;
    if (!person || !bones) { Log("body: no bones for the limbs"); return; }
    const unsigned kind = At<unsigned short>(person, 0x48), more = At<unsigned short>(person, 0x4A);
    if (kind & 0x401) { Log("body: limbs are left alone, kind %X %X", kind, more); return; }
    const unsigned rig = At<unsigned>(body, B_RIG);
    std::string missing;
    const auto find = [&](const char* name) {
        const int bone = Call<int>(FIND_BONE_RVA, bones, name);
        if (bone == -1) missing += std::string(" ") + name;
        return bone;
    };
    const auto place = [&](const char* name) { return Call<int>(BONE_PLACE_RVA, bones, name); };
    const auto twist = [&](const char* bone, const char* other) {
        Call<void>(TWIST_RVA, rig, find(bone), find(other), place(other), 0.5f);
    };
    const auto back = [&](const char* bone, const char* other, float share) {
        Call<void>(TWIST_BACK_RVA, rig, find(bone), place(other), share);
    };
    const auto joint = [&](const char* bone, const char* other, const char* target) {
        Call<void>(JOINT_RVA, rig, find(bone), place(other), place(target));
    };
    twist("l-foretwist1", "l-hand");
    twist("r-foretwist1", "r-hand");
    back("l-upperarmtwist2", "l-upperarmtwist1", -0.6f);
    back("r-upperarmtwist2", "r-upperarmtwist1", -0.6f);
    back("l-upperarmtwist3", "l-upperarmtwist1", -0.3f);
    back("r-upperarmtwist3", "r-upperarmtwist1", -0.3f);
    if (more & 0x800) {
        twist("l-calftwist1", "l-foot");
        twist("r-calftwist1", "r-foot");
        back("l-thightwist1", "l-thigh", -1.0f);
        back("r-thightwist1", "r-thigh", -1.0f);
    }
    if (more & 0x400) {
        joint("l-elbow", "l-foretwist", "l_elbow_targeta");
        joint("r-elbow", "r-foretwist", "r_elbow_targeta");
        joint("l-knee", "l-calf", "l_knee_targeta");
        joint("r-knee", "r-calf", "r_knee_targeta");
    }
    Log("body: limbs set up, kind %X %X, missing:%s", kind, more, missing.empty() ? " none" : missing.c_str());
}

// Bones of a rig in the order of their numbers, for the log.
static std::vector<std::string> BonesOf(void* body)
{
    std::vector<std::string> names;
    const unsigned rig = body ? At<unsigned>(body, B_RIG) : NONE;
    if (rig >= At<unsigned short>(g_base, RIG_COUNT_RVA)) return names;
    void* bones = At<void*>(At<char*>(g_base, RIGS_RVA) + rig * RIG_SIZE, RIG_BONES);
    const int count = bones ? At<int>(bones, 0x24) : 0;
    for (int i = 0; i < count && i < 300; ++i) {
        const char* name = At<const char*>(At<char*>(bones, 0x40) + i * 0x28, 0);
        names.push_back(name ? name : "?");
    }
    return names;
}

static void CompareBones(unsigned char* player)
{
    const std::vector<std::string> own = BonesOf(At<void*>(player, P_OWN_BODY)), now = BonesOf(At<void*>(player, P_BODY));
    std::string text;
    int lines = 0;
    const size_t most = own.size() > now.size() ? own.size() : now.size();
    for (size_t i = 0; i < most && lines < 12; ++i) {
        const std::string a = i < own.size() ? own[i] : "-", b = i < now.size() ? now[i] : "-";
        if (_stricmp(a.c_str(), b.c_str()) == 0) continue;
        text += " " + std::to_string(i) + ":" + a + "/" + b;
        if (text.size() > 150) { Log("body: other bones (own/now)%s", text.c_str()); text.clear(); ++lines; }
    }
    if (!text.empty()) Log("body: other bones (own/now)%s", text.c_str());
    Log("body: %d own bones, %d now", (int)own.size(), (int)now.size());
}

// Starts aiming afresh. Without it nothing can be fired after aiming once.
static void FindAimBones(unsigned char* player)
{
    const auto text = [&] {
        std::string s;
        for (int i = 0; i < 9; ++i) s += " " + std::to_string(At<int>(player, P_AIM_BONES + i * AIM_BONE_SIZE));
        return s;
    };
    const std::string before = text();
    Call<void>(AIM_SETUP_RVA, (void*)player, 1);
    if (DetailedLog()) Log("body: bones for aiming%s, before%s", text().c_str(), before.c_str());
}

// What happens to aiming, for the log.
static void WatchAim(unsigned char* player)
{
    static unsigned last[2];
    const unsigned now[2] = { At<unsigned>(player, P_AIM), At<unsigned>(player, P_STANCE) };
    if (!g_current || g_aimLines <= 0 || (now[0] == last[0] && now[1] == last[1])) return;
    last[0] = now[0];
    last[1] = now[1];
    --g_aimLines;
    Log("body: aiming %X, stance %X", now[0], now[1]);
}

// For the detailed log: which people and vehicles go within a few seconds after a change, and
// the calls that led there. Found out this way that taking clothes off and on again made the
// game unload the whole street, to have memory for painting the player's skin and clothes.
typedef void (__cdecl* DeleteFn)(void* object, char, unsigned);
static DeleteFn g_originalDelete = nullptr;
static std::atomic<ULONGLONG> g_watchUntil(0);
static std::atomic<int> g_gone(0);
static const unsigned TYPES_RVA = 0x061EE7E0 - BASE;

static void __cdecl DeleteDetour(void* object, char a, unsigned b)
{
    if (object && GetTickCount64() < g_watchUntil) {
        const unsigned char* type = At<const unsigned char*>(g_base, TYPES_RVA + At<unsigned char>(object, 0x34) * 4);
        const bool human = type && (type[10] & 1), vehicle = type && (type[6] & 0x80);
        if ((human || vehicle) && ++g_gone <= 12) {
            unsigned char* player = GetCurrentPlayer();
            const float* to = &At<float>(object, 0x40);
            const float* from = player ? &At<float>(player, 0x40) : to;
            const float x = to[0] - from[0], z = to[2] - from[2];
            Log("gone: %s, %.0f m away, called from%s", human ? "person" : "vehicle", sqrtf(x * x + z * z),
                CallsOnStack((void**)&object - 1, (void**)&object + 400).c_str());
        }
    }
    g_originalDelete(object, a, b);
}

void WatchDeleted(const char* why)
{
    if (!DetailedLog()) return;
    g_gone = 0;
    Log("gone: watching for 5 s, %s", why);
    g_watchUntil = GetTickCount64() + 5000;
}

static void ReportDeleted()
{
    if (!g_watchUntil || GetTickCount64() < g_watchUntil) return;
    g_watchUntil = 0;
    Log("gone: %d people and vehicles in 5 s", g_gone.exchange(0));
}

// ---- His own clothes ----

// They stay on, the game only does not draw and move them. It does the same itself while
// they load.
typedef void (__cdecl* DrawClothesFn)(void* human, void* position, void* orientation, void* customization, int visible);
typedef void (__cdecl* MoveClothesFn)(void* human, int slot);
static DrawClothesFn g_originalDraw = nullptr;
static MoveClothesFn g_originalMove = nullptr;

static bool Hidden(void* human) { return g_current && human == GetCurrentPlayer(); }

static void __cdecl DrawClothesDetour(void* human, void* position, void* orientation, void* customization, int visible)
{
    g_originalDraw(human, position, orientation, customization, Hidden(human) ? 0 : visible);
}

static void __cdecl MoveClothesDetour(void* human, int slot)
{
    if (!Hidden(human)) g_originalMove(human, slot);
}

// ---- Feet ----

// Before every picture the game notes how much somebody's shoes lift him and turn his feet:
// for other people from their model, for the player from the shoes he has on. With another
// body it has to be the model for him too. The numbers of his own shoes are put back for the
// game's function, because it compares them with what he wears.
struct Heels { unsigned char on; float numbers[4]; }; // height, angle, height now and wanted
typedef void (__cdecl* HeelsFn)(void* human);
static HeelsFn g_originalHeels = nullptr;
static Heels   g_ownHeels;
static std::atomic<void*> g_heelsOf(nullptr); // whose numbers are in g_ownHeels
static std::atomic<bool>  g_heelsReport(false);

static Heels ReadHeels(void* human)
{
    Heels h = { At<unsigned char>(human, P_HEELS), {} };
    memcpy(h.numbers, (char*)human + P_HEELS + 4, sizeof(h.numbers));
    return h;
}

static void WriteHeels(void* human, const Heels& h)
{
    At<unsigned char>(human, P_HEELS) = h.on;
    memcpy((char*)human + P_HEELS + 4, h.numbers, sizeof(h.numbers));
}

static void HeelsOfModel(void* body, float& height, float& degrees)
{
    height = degrees = 0.0f;
    void* look = At<unsigned char>(body, B_READY) == 1 ? At<void*>(body, B_LOOK) : nullptr;
    if (!look) return;
    const float h = At<float>(look, LOOK_HEIGHT), a = At<float>(look, LOOK_ANGLE);
    if (h >= 0.0f && h < 0.5f && a >= 0.0f && a < 90.0f) { height = h; degrees = a; }
}

static void __cdecl HeelsDetour(void* human)
{
    const bool kept = human && human == g_heelsOf;
    if (kept) {
        // Switched off by a scene that is over: as the game does then, have them noted anew.
        if (!g_ownHeels.on && !At<unsigned char>(human, P_HEELS + 1)) g_ownHeels.numbers[0] = 0.0f;
        WriteHeels(human, g_ownHeels);
    }
    g_originalHeels(human);
    void* body = human && Hidden(human) ? At<void*>(human, P_BODY) : nullptr;
    if (!body) {
        if (kept) g_heelsOf = nullptr;
        return;
    }
    g_ownHeels = ReadHeels(human);
    g_heelsOf = human;
    float height, degrees;
    HeelsOfModel(body, height, degrees);
    const bool on = (height > 0.0f || degrees > 0.0f) && !At<unsigned char>(human, P_HEELS + 1); // some scenes want none
    if (!on) height = degrees = 0.0f;
    WriteHeels(human, { on, { height, degrees * 0.0174533f, height, height } });
    At<float>(body, B_LIFT) = height;
}

// For the log, from the tick.
static void ReportHeels(void* player)
{
    if (!g_heelsReport || g_heelsOf != player) return;
    g_heelsReport = false;
    float height, degrees;
    HeelsOfModel(At<void*>(player, P_BODY), height, degrees);
    Log("body: heels of the model %.3f high, %.0f degrees; of the own shoes %.3f, %.0f", height, degrees,
        g_ownHeels.numbers[0], g_ownHeels.numbers[1] * 57.29578f);
}

// ---- Sound of the steps ----

// The game tells the sound engine what shoes and clothes the player has on. Names are FNV-1
// hashes; nobody else gets any.
static const unsigned SHOE_TYPE = 0xDCD7654B, CLOTHING = 0x4F85A235, SNEAKER = 0x0D3EB20E; // "shoe_type", "clothing", "sneaker"
typedef void (__cdecl* SoundFn)();
static SoundFn  g_originalSound = nullptr;
static unsigned g_heelSound = 0;

// What shoes with high heels sound like, from the game's table of clothes: the one most have.
static void FindHeelSound()
{
    if (g_heelSound) return;
    g_heelSound = SNEAKER;
    const int count = At<int>(g_base, ITEM_COUNT_RVA);
    if (g_base[ITEMS_IN_CODE_RVA] != 0x05 || count <= 0 || count > 10000) return;
    const unsigned char* item = At<const unsigned char*>(g_base, ITEMS_IN_CODE_RVA + 1);
    struct Kind { int all, high; std::string name; };
    std::map<unsigned, Kind> kinds;
    for (int i = 0; i < count; ++i, item += I_SIZE) {
        const unsigned sound = *(const unsigned*)(item + I_SOUND);
        if (*(const int*)(item + I_SLOT) != SHOE_SLOT || !sound) continue;
        Kind& kind = kinds[sound];
        ++kind.all;
        if (*(const float*)(item + I_HEEL_ANGLE) >= HIGH_HEEL) ++kind.high;
        const char* name = *(const char* const*)(item + I_NAME);
        if (name && kind.name.size() < 120) kind.name += std::string(" ") + name;
    }
    int most = 0;
    for (const auto& k : kinds) {
        if (k.second.high > most) { most = k.second.high; g_heelSound = k.first; }
        if (DetailedLog()) Log("body: shoe sound %08X, %d shoes, %d with high heels:%s", k.first, k.second.all, k.second.high, k.second.name.c_str());
    }
    Log("body: high heels sound like %08X", g_heelSound);
}

static void __cdecl SoundDetour()
{
    g_originalSound();
    unsigned char* player = GetCurrentPlayer();
    void* body = player && Hidden(player) ? At<void*>(player, P_BODY) : nullptr;
    const unsigned emitter = body ? At<unsigned>(player, P_EMITTER) : 0;
    if (!emitter) return;
    FindHeelSound();
    float height, degrees;
    HeelsOfModel(body, height, degrees);
    Call<void>(SWITCH_RVA, SHOE_TYPE, BODIES[g_current].heels || degrees >= HIGH_HEEL ? g_heelSound : SNEAKER, emitter);
    Call<void>(SWITCH_RVA, CLOTHING, 0u, emitter);
}

// ---- Animations ----

// The game keeps the player's own set for another body. He has one for men and one for women,
// each with everything a player can do.
static void* g_set = nullptr; // the one we gave him

static void GiveAnimations(unsigned char* player, bool woman)
{
    void* body = At<void*>(player, P_BODY);
    void* skeleton = body ? At<void*>(body, B_SKELETON) : nullptr;
    void* set = Call<void*>(SET_RVA, woman ? "PLYF" : "PLYM");
    g_set = skeleton ? set : nullptr;
    Log("body: animations for %s%s", woman ? "women" : "men", g_set ? "" : ", not found");
    if (!g_set) return;
    if (DetailedLog()) Log("body: set of animations %p, before %p", set, At<void*>(skeleton, S_SET));
    At<void*>(skeleton, S_SET) = set;
}

// The game takes the set over from the other body when it gives the own one back.
static void OwnAnimations(unsigned char* player)
{
    void* now = At<void*>(player, P_BODY);
    void* own = At<void*>(player, P_OWN_BODY);
    void* from = own ? At<void*>(own, B_SKELETON) : nullptr;
    void* to = now ? At<void*>(now, B_SKELETON) : nullptr;
    if (g_set && from && to && At<void*>(to, S_SET) == g_set) At<void*>(to, S_SET) = At<void*>(from, S_SET);
    g_set = nullptr;
}

// What he puts on while he has another body, in a shop for example, hangs on that body's
// bones. Before they go: to his own ones.
static void ClothesToOwnBones(unsigned char* player)
{
    void* own = At<void*>(player, P_OWN_BODY);
    void* now = At<void*>(player, P_BODY);
    void** ring = At<void**>(player, P_CUSTOMIZATION);
    if (!own || !now || !ring || !*ring) return;
    const unsigned count = At<unsigned short>(g_base, RIG_COUNT_RVA);
    int moved = 0, steps = 0;
    void* piece = *ring;
    do {
        void* loaded = At<void*>(piece, C_LOADED);
        const unsigned rig = loaded ? At<unsigned>(loaded, L_RIG) : NONE;
        if (rig < count && At<unsigned>(At<char*>(g_base, RIGS_RVA) + rig * RIG_SIZE, RIG_FOLLOWS) == At<unsigned>(now, B_RIG)) {
            Call<void>(ATTACH_RIG_RVA, rig, At<unsigned>(own, B_RIG));
            ++moved;
        }
        piece = At<void*>(piece, C_NEXT);
    } while (piece && piece != *ring && ++steps < 100);
    if (moved) Log("body: %d pieces of clothing moved to the own bones", moved);
}

static void* __fastcall NewPlayerDetour(void* self, void* unused, void* person, int local)
{
    g_newPlayer = true;
    return g_original(self, unused, person, local);
}

typedef void (__cdecl *ModelsFn)(const char* why);
static void GiveBack(unsigned char* player);
static ModelsFn g_originalUnload = nullptr;
static bool Unloaded() { return At<unsigned char>(g_base, UNLOADED_RVA) != 0; }

static void __cdecl UnloadDetour(const char* why)
{
    // The model of somebody else would go too, and the next picture of him would crash. It
    // stays if we could keep it, else he gets his own body back.
    unsigned char* player = GetCurrentPlayer();
    const bool will = !Unloaded() && At<int>(g_base, UNLOAD_COUNT_RVA) > 0 && OnMainThread();
    if (will && g_current && player && At<void*>(player, P_OWN_BODY) && !g_newPlayer) {
        Log("body: the game unloads all people (%s), %s", why ? why : "?", g_model ? "this one stays" : "own body until they are back");
        if (!g_model) {
            const int again = g_chosen;
            GiveBack(player);
            g_afterShop = again;
        }
    }
    g_originalUnload(why);
    if (will && g_model) Log("body: after it: state %d, %d users", Call<int>(STATE_RVA, g_model), At<short>(g_model, 0));
}

void StartBody(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Body)) return;
    void* target = exeBase + NEW_PLAYER_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&NewPlayerDetour, (void**)&g_original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("new player hook: %s", MH_StatusToString(s));
    if (s == MH_OK) {
        void* draw = exeBase + DRAW_CLOTHES_RVA;
        void* move = exeBase + MOVE_CLOTHES_RVA;
        s = MH_CreateHook(draw, (void*)&DrawClothesDetour, (void**)&g_originalDraw);
        if (s == MH_OK) s = MH_CreateHook(move, (void*)&MoveClothesDetour, (void**)&g_originalMove);
        if (s == MH_OK) s = MH_EnableHook(draw);
        if (s == MH_OK) s = MH_EnableHook(move);
        Log("hide clothes hooks: %s", MH_StatusToString(s));
    }
    if (s == MH_OK) {
        target = exeBase + HEELS_RVA;
        s = MH_CreateHook(target, (void*)&HeelsDetour, (void**)&g_originalHeels);
        if (s == MH_OK) s = MH_EnableHook(target);
        Log("heels hook: %s", MH_StatusToString(s));
    }
    if (s == MH_OK) {
        target = exeBase + SOUND_RVA;
        s = MH_CreateHook(target, (void*)&SoundDetour, (void**)&g_originalSound);
        if (s == MH_OK) s = MH_EnableHook(target);
        Log("steps hook: %s", MH_StatusToString(s));
    }
    if (s == MH_OK) {
        s = MH_CreateHook(exeBase + UNLOAD_RVA, (void*)&UnloadDetour, (void**)&g_originalUnload);
        if (s == MH_OK) s = MH_EnableHook(exeBase + UNLOAD_RVA);
        Log("unload hook: %s", MH_StatusToString(s));
    }
    target = exeBase + DELETE_RVA; // only for the log
    if (DetailedLog() && MH_CreateHook(target, (void*)&DeleteDetour, (void**)&g_originalDelete) == MH_OK) MH_EnableHook(target);
    if (s != MH_OK) TurnOff(Feature::Body, "A hook failed");
}

void ChooseBody(int index)
{
    if (index < 0 || index >= COUNT) return;
    g_afterShop = 0;
    g_chosen = index;
    g_since = GetTickCount64();
}

// He has his own body again, or keeps the one he has.
static void Stop(const char* why)
{
    Log("body: %s", why);
    Release(g_next);
    g_nextBody = 0;
    g_chosen = g_current.load();
    if (!g_current) ReleaseLater(g_request);
}

static void GiveBack(unsigned char* player)
{
    Log("body: giving the own one back"); // first, in case it crashes
    WatchDeleted("the own body");
    WatchStalls("the own body");
    ClothesToOwnBones(player);
    OwnAnimations(player);
    OwnParts(player);
    Log("body: head off");
    Call<void>(GIVE_BACK_RVA, (void*)player, 1);
    At<unsigned char>(player, P_FLAGS) &= ~F_CHANGED; // as the game does after it
    FindAimBones(player);
    g_current = g_chosen = 0;
    Call<void>(SOUND_RVA);
    Stop("own one");
}

static void Change(unsigned char* player, void* definition)
{
    const char* name = BODIES[g_chosen].name;
    unsigned hash = 0;
    ((unsigned* (__thiscall*)(unsigned*, const char*, int, int))(g_base + HASH_RVA))(&hash, name, 0, -1);
    Log("body: %s, mesh \"%s\", %d heads, changing", name, At<const char*>(definition, D_NAME), At<int>(definition, D_HEADS));
    WatchDeleted("another body");
    WatchStalls("another body");
    if (g_current) ClothesToOwnBones(player);
    if (g_ownDefinition) TakeOffAll(player); // of the person before; the change frees that body
    if (!(Call<unsigned>(CHANGE_RVA, (void*)player, hash, At<unsigned>(g_base, NO_HASH_RVA), 0) & 0xFF)) {
        Log("body: the game did not change it");
        if (g_current) GiveBack(player); // his head is off already
        else Stop("own one");
        return;
    }
    GiveAnimations(player, BODIES[g_chosen].woman);
    g_heelsReport = DetailedLog();
    PutOnHead(player, (unsigned char*)definition);
    SetGrips(player, (unsigned char*)definition);
    PutOnExtras(player, (unsigned char*)definition);
    SetUpLimbs(player);
    if (DetailedLog()) CompareBones(player);
    g_aimLines = DetailedLog() ? 40 : 0;
    FindAimBones(player);
    ReleaseLater(g_request); // of the body before, now gone
    KeepModel(definition);
    g_request = g_next;
    g_next = NONE;
    g_nextBody = 0;
    g_current = g_chosen.load();
    Call<void>(SOUND_RVA); // goes through SoundDetour()
    Log("body: %s, own one kept at %p", name, At<void*>(player, P_OWN_BODY));
}

static bool InShop()
{
    static unsigned last = 0;
    unsigned now = 0;
    for (unsigned shop : SHOPS_RVA) now = now << 8 | At<unsigned char>(g_base, shop);
    if (now != last && DetailedLog()) Log("body: shop screens %06X", now);
    last = now;
    return (now & 0x010101) != 0;
}

// The shops show him with his clothes and light him, which only works with his own body. He
// gets it back while one is open.
static void UpdateShop(unsigned char* player)
{
    static ULONGLONG left = 0; // when the last one was open
    if (InShop()) {
        left = GetTickCount64();
        if (Call<char>(IN_VEHICLE_RVA, (void*)player)) return;
        if (g_chosen && g_chosen != g_current) { g_afterShop = g_chosen.load(); Stop("waits until the shop is closed"); }
        if (!g_current) return;
        if (!g_afterShop && g_chosen) g_afterShop = g_current.load();
        Log("body: a shop is open");
        GiveBack(player);
    } else if (Unloaded()) {
        left = GetTickCount64(); // nobody can be loaded now
    } else if (g_afterShop && GetTickCount64() - left > 1500) {
        Log("body: the shop is closed, or people are back");
        ChooseBody(g_afterShop);
    }
}

void UpdateBody(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player) return;
    ReleaseOld();
    ReportDeleted();
    if (g_newPlayer.exchange(false) && (g_current || g_chosen || g_afterShop)) { // he was made again, with his own body
        g_ownDefinition = nullptr; // gone with the player before, the rig of the head too
        g_headRig = NONE;
        g_items.clear(); // went with him
        g_set = nullptr;
        g_afterShop = 0;
        g_current = g_chosen = 0;
        Stop("own one after a load");
        return;
    }
    if (g_current && !At<void*>(player, P_OWN_BODY)) {
        if (g_set && At<void*>(At<void*>(player, P_BODY), B_SKELETON))
            At<void*>(At<void*>(At<void*>(player, P_BODY), B_SKELETON), S_SET) =
                Call<void*>(SET_RVA, At<unsigned char>(player, P_WOMAN) ? "PLYF" : "PLYM"); // it took ours over
        g_set = nullptr;
        OwnParts(player);
        FindAimBones(player);
        g_current = g_chosen = 0;
        Call<void>(SOUND_RVA);
        Stop("the game gave the own one back");
        return;
    }
    ReportHeels(player);
    WatchAim(player);
    if (coop) g_chosen = g_afterShop = 0;
    UpdateShop(player);
    const int chosen = g_chosen;
    if (chosen == g_current) {
        if (g_nextBody) Stop("as before");
        return;
    }
    if (!coop && Unloaded()) { g_since = GetTickCount64(); return; } // in a cutscene, after it
    const ULONGLONG waited = GetTickCount64() - g_since;
    if (!coop && waited < 600) return; // until the choice stands still
    if (Call<char>(IN_VEHICLE_RVA, (void*)player) || Call<char>(IS_DEAD_RVA, (void*)player)) { g_since = GetTickCount64(); return; }
    if (!chosen) { GiveBack(player); return; }
    if (!g_current && At<void*>(player, P_OWN_BODY)) { Stop("not now, the game has changed him itself"); return; }

    void* definition = DefinitionOf(BODIES[chosen].name);
    if (!definition) { Stop("not in the game's list"); return; }
    if (g_nextBody != chosen) {
        Release(g_next);
        g_nextBody = chosen;
        Log("body: loading %s", BODIES[chosen].name);
        Call<void>(REQUEST_RVA, &g_next, "player1", definition, 5); // as the game's own command "character"
        return;
    }
    if (g_next == NONE) { Stop("the game did not take the request"); return; }
    const bool loaded = (Call<unsigned>(IS_LOADED_RVA, definition) & 0xFF) != 0;
    if (loaded && (!ClothesLoading(player) || waited > 10000)) { Change(player, definition); return; }
    if (waited > 20000) Stop("the model does not load");
}
