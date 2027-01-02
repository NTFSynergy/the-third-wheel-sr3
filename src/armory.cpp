// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <algorithm>
#include <mutex>
#include <string.h>
#include "armory.h"
#include "cheats.h"
#include "tables.h"
#include "vehicles.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned TYPES_RVA      = 0x05CE227C - BASE; // pointer to the weapon types
static const unsigned TYPE_COUNT_RVA = 0x05CE2280 - BASE; // int, with empty ones
static const unsigned GIVE_RVA       = 0x006F69C0 - BASE; // what the weapon cheats do, does not mark the save
static const unsigned OWNS_DLC_RVA   = 0x004821F0 - BASE;
// A weapon the player gets also goes to the crib for good while this byte is set. Not for ours.
static const unsigned TO_CRIB_RVA    = 0x012F0B44 - BASE;
static const unsigned IN_SLOT_RVA    = 0x005FE0D0 - BASE; // weapon in a slot of an inventory
static const unsigned GRENADES_RVA   = 0x005FD4F0 - BASE; // the same for the four kinds of grenades
static const unsigned FITS_RVA       = 0x009BF4D0 - BASE; // how much ammo is missing
static const unsigned ADD_AMMO_RVA   = 0x009BF1E0 - BASE;

static const unsigned P_INVENTORY = 0x1B78; // in the player

// A weapon type, from weapons.xtbl.
static const unsigned TYPE_SIZE = 0x7EC;
static const unsigned T_NAME = 0x00, T_DLC = 0x0C, T_FLAGS = 0x10, T_FLAGS_2 = 0x14, T_USED = 0x18;
static const unsigned USED = 0x04, HAS_ALT_AMMO = 0x200000;
static const unsigned T_CLASS = 0x4C, T_CATEGORY = 0x50, T_SLOT = 0x54, T_ITEM = 0x5C;
static const int CLASS_CUTSCENE = 15, CLASS_VEHICLE = 22;
static const int SLOT_UNARMED = 0, SLOT_VEHICLE = 8, SLOT_COUNT = 11;
// The item it belongs to, from items_inventory.xtbl.
static const unsigned I_NAME = 0x00, I_SHOWN = 0x08; // char*, wchar_t* in the game's language

static const int MAX_TYPES = 4096;

// Without a cheat, but they work like any other.
static const char* const GOOD[] = {
    "DLC_super_fists", "Explosive-Genki", "Explosive-GrenadeLauncher", "Rifle-Killshot",
    "Shotgun-Bling", "Shotgun-Chum", "StagShield",
};
// Tried in the game: most have no model outside of their mission, the rest do nothing or
// are second versions of a weapon that is listed already.
static const char* const BAD[] = {
    "Avatar_sword", "DLC3_BeeGun", "DLC_fireball", "DLC_GrenadeLauncher", "DLC_LaserPistol", "DLC_LaserSMG",
    "WP_baseball_bat", "WP_blowup_doll", "WP_cricket_bat", "WP_Shark", "WP_TikiTorch", "WP_Urinal",
    "Special-CameraProp", "decker_sword_VR", "Killbane_gloves2", "RocketHammer_VR", "satchel_remote",
};

template <size_t N> static bool In(const char* const (&names)[N], const char* name)
{
    for (const char* other : names)
        if (_stricmp(other, name) == 0) return true;
    return false;
}

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

// Not visible to other files: two types with one name share their list code and corrupt memory.
namespace { struct ListedWeapon { ArmoryWeapon weapon; int type; int slot; }; }
static std::mutex         g_lock;    // guards g_entries
static std::vector<ListedWeapon> g_entries;

std::vector<ArmoryWeapon> ReadArmory()
{
    std::lock_guard<std::mutex> guard(g_lock);
    std::vector<ArmoryWeapon> list;
    for (const ListedWeapon& e : g_entries) list.push_back(e.weapon);
    return list;
}

static unsigned char* Type(unsigned char* exeBase, int index)
{
    unsigned char* types = At<unsigned char*>(exeBase, TYPES_RVA);
    if (!types || index < 0 || index >= At<int>(exeBase, TYPE_COUNT_RVA)) return nullptr;
    unsigned char* type = types + index * TYPE_SIZE;
    return (At<unsigned>(type, T_USED) & USED) && At<const char*>(type, T_NAME) ? type : nullptr;
}

static bool Owned(unsigned char* exeBase, unsigned char* type)
{
    return ((bool (__cdecl*)(int))(exeBase + OWNS_DLC_RVA))(At<signed char>(type, T_DLC));
}

static void Load(unsigned char* exeBase)
{
    const int count = At<int>(exeBase, TYPE_COUNT_RVA);
    if (count <= 0 || count > MAX_TYPES) return;
    std::vector<ListedWeapon> list;
    std::vector<void*> items; // of the ones in list
    int used = 0;
    for (int i = 0; i < count; ++i) {
        unsigned char* type = Type(exeBase, i);
        if (!type) continue;
        ++used;
        const char* name = At<const char*>(type, T_NAME);
        void* item = At<void*>(type, T_ITEM);
        const auto twin = std::find(items.begin(), items.end(), item);
        const int kind = At<int>(type, T_CLASS), slot = type[T_SLOT];
        const std::string shown = item ? PlainText(At<const wchar_t*>(item, I_SHOWN)) : "";
        const bool usual = HasWeaponCheat(exeBase, name) || In(GOOD, name);
        // The game makes the first weapon of an item, so the others would give the same.
        const char* why = !item ? "no item" : kind == CLASS_CUTSCENE ? "for cutscenes"
            : kind == CLASS_VEHICLE || slot == SLOT_VEHICLE ? "for vehicles"
            : slot == SLOT_UNARMED || slot >= SLOT_COUNT ? "no slot"
            : !Owned(exeBase, type) ? "DLC not installed" : In(BAD, name) ? "does not work well"
            : twin != items.end() ? "same item as another" : nullptr;
        if (!why && !usual) // from another mod
            Log("weapon %d %s \"%s\", item %s, slot %d, class %d, category %d, flags %08X %08X", i, name,
                shown.c_str(), At<const char*>(item, I_NAME), slot, kind, At<int>(type, T_CATEGORY),
                At<unsigned>(type, T_FLAGS), At<unsigned>(type, T_FLAGS_2));
        if (usual && twin != items.end()) list[twin - items.begin()].weapon.usual = true;
        if (why) continue;
        items.push_back(item);
        list.push_back({ { name, shown.empty() ? name : shown, usual }, i, slot });
        if (strcmp(name, "StagShield") == 0) list.back().weapon.label += " (STAG)";
    }
    if (list.empty()) return;
    const std::vector<ListedWeapon> before = list;
    for (ListedWeapon& e : list) {
        const auto same = [&](const ListedWeapon& other) { return other.weapon.label == e.weapon.label; };
        if (std::count_if(before.begin(), before.end(), same) > 1) e.weapon.label += " (" + e.weapon.name + ")";
    }
    // In the order of the weapon slots. What other mods add comes last.
    std::stable_sort(list.begin(), list.end(), [](const ListedWeapon& a, const ListedWeapon& b) {
        if (a.weapon.usual != b.weapon.usual) return a.weapon.usual;
        if (a.slot != b.slot) return a.slot < b.slot;
        return a.weapon.label < b.weapon.label;
    });
    Log("armory: %d of %d weapons listed, %d unknown", (int)list.size(), used,
        (int)std::count_if(list.begin(), list.end(), [](const ListedWeapon& e) { return !e.weapon.usual; }));
    std::lock_guard<std::mutex> guard(g_lock);
    g_entries.swap(list);
}

void UpdateArmory(unsigned char* exeBase)
{
    // The cheats come from their own table, which has to be there first.
    if (g_entries.empty() && GetCurrentPlayer() && HasWeaponCheat(exeBase, nullptr)) Load(exeBase);
}

void GiveWeapon(unsigned char* exeBase, int index)
{
    if (!GetCurrentPlayer() || index < 0 || index >= (int)g_entries.size()) return;
    const ListedWeapon& e = g_entries[index];
    unsigned char* type = Type(exeBase, e.type);
    const char* name = type ? At<const char*>(type, T_NAME) : nullptr;
    if (!name || e.weapon.name != name || !Owned(exeBase, type)) {
        Log("weapon %s: not there any more", e.weapon.name.c_str());
        return;
    }
    Log("weapon %s: given", name); // first, so a crash shows which one did it
    const unsigned char toCrib = exeBase[TO_CRIB_RVA];
    exeBase[TO_CRIB_RVA] = 0;
    ((void (__cdecl*)(const char**))(exeBase + GIVE_RVA))(&name);
    exeBase[TO_CRIB_RVA] = toCrib;
}

// As the game's weapon cheats do for a weapon the player has already.
static int Fill(unsigned char* exeBase, void* player, void* weapon)
{
    typedef int (__cdecl *FitsFn)(void* human, void* weapon, int alternate);
    typedef int (__cdecl *AddFn)(void* human, void* weapon, int amount, int alternate, int, int);
    void* type = weapon ? At<void*>(weapon, 0x19C) : nullptr;
    if (!type) return 0;
    int added = 0;
    for (int alternate = 0; alternate < ((At<unsigned>(type, T_FLAGS) & HAS_ALT_AMMO) ? 2 : 1); ++alternate) {
        const int missing = ((FitsFn)(exeBase + FITS_RVA))(player, weapon, alternate);
        if (missing <= 0) continue;
        ((AddFn)(exeBase + ADD_AMMO_RVA))(player, weapon, missing, alternate, 0, 0);
        added += missing;
    }
    return added;
}

void RefillAmmo(unsigned char* exeBase)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player) return;
    typedef void* (__thiscall *SlotFn)(void* inventory, int slot);
    int weapons = 0, rounds = 0;
    const auto fill = [&](void* weapon) {
        if (const int added = Fill(exeBase, player, weapon)) { ++weapons; rounds += added; }
    };
    for (int slot = 1; slot < SLOT_VEHICLE; ++slot) fill(((SlotFn)(exeBase + IN_SLOT_RVA))(player + P_INVENTORY, slot));
    for (int kind = 0; kind < 4; ++kind) fill(((SlotFn)(exeBase + GRENADES_RVA))(player + P_INVENTORY, kind));
    Log("ammo: %d rounds for %d weapons", rounds, weapons);
}

// ---- Dual wield ----

static const unsigned DUAL_RVA       = 0x00600260 - BASE; // as the last upgrade, does nothing where not allowed
static const unsigned EQUIP_SLOT_RVA = 0x005FF6E0 - BASE;
static const unsigned IN_HAND_RVA    = 0x005FD3A0 - BASE; // weapon in hand, thiscall(inventory, 0)
static const unsigned CAN_DUAL = 0x40000;                 // flag of a weapon type
static const unsigned W_TYPE = 0x19C, W_BITS = 0x1A1, BIT_DUAL = 0x04;

static const unsigned BOUGHT_RVA = 0x005FD0C0 - BASE; // whether the player has the upgrade for a weapon type

static int  g_dualMode = 0;       // 0 as bought, 1 always, 2 never
static bool g_dualRestore = false; // back to as bought

void SetDualWield(int mode)
{
    static const char* const NAMES[] = { "as bought", "always", "never" };
    if (mode < 0 || mode >= CountOf(NAMES)) return;
    g_dualMode = mode;
    g_dualRestore = mode == 0;
    Log("dual wield: %s", NAMES[mode]);
}

void DualWieldAgain() { g_dualRestore = g_dualMode == 0; }

void UpdateDualWield(unsigned char* exeBase, bool coop)
{
    static bool wasCoop = false;
    if (coop && !wasCoop) g_dualRestore = g_dualMode != 0;
    wasCoop = coop;
    const int mode = coop ? 0 : g_dualMode;
    unsigned char* player = GetCurrentPlayer();
    if (!player || (!mode && !g_dualRestore)) return;
    // Taking a weapon out again would disturb getting into a vehicle.
    unsigned vehicle[2];
    if (GetCurrentVehicle(vehicle)) return;
    typedef void* (__thiscall *SlotFn)(void* inventory, int slot);
    typedef bool (__thiscall *BoughtFn)(void* inventory, void* type);
    typedef int (__cdecl *DualFn)(void* human, void* weapon);
    typedef void (__thiscall *EquipFn)(void* inventory, int slot, int now, int, int);
    void* inventory = player + P_INVENTORY;
    for (int slot = 1; slot < SLOT_VEHICLE; ++slot) {
        void* weapon = ((SlotFn)(exeBase + IN_SLOT_RVA))(inventory, slot);
        void* type = weapon ? At<void*>(weapon, W_TYPE) : nullptr;
        if (!type || !(At<unsigned>(type, T_FLAGS) & CAN_DUAL)) continue;
        unsigned char& bits = At<unsigned char>(weapon, W_BITS);
        const bool want = mode ? mode == 1 : ((BoughtFn)(exeBase + BOUGHT_RVA))(inventory, type);
        if (want == ((bits & BIT_DUAL) != 0)) continue;
        Log("dual wield: %s %s", At<const char*>(type, T_NAME), want ? "in both hands" : "in one hand");
        if (want) {
            ((DualFn)(exeBase + DUAL_RVA))(player, weapon);
            continue;
        }
        bits &= (unsigned char)~BIT_DUAL;
        if (((SlotFn)(exeBase + IN_HAND_RVA))(inventory, 0) == weapon) {
            ((EquipFn)(exeBase + EQUIP_SLOT_RVA))(inventory, SLOT_UNARMED, 1, 0, 0);
            ((EquipFn)(exeBase + EQUIP_SLOT_RVA))(inventory, slot, 1, 0, 0);
        }
    }
    g_dualRestore = false;
}

// A save keeps how each weapon is held, so "Always" would stay without the upgrade.
static const unsigned SAVED_SIZE = 0x1C, SAVED_ITEM = 0x00, SAVED_DUAL = 0x18, I_HASH = 0x04;

void SaveDualAsBought(unsigned char* exeBase, unsigned char* weapons, int count)
{
    unsigned char* player = GetCurrentPlayer();
    if ((!g_dualMode && !g_dualRestore) || !player || count < 0 || count > 16) return;
    typedef bool (__thiscall *BoughtFn)(void* inventory, void* type);
    const int types = At<int>(exeBase, TYPE_COUNT_RVA);
    for (int i = 0; i < count; ++i) {
        unsigned char* saved = weapons + i * SAVED_SIZE;
        for (int t = 0; t < types && t < MAX_TYPES; ++t) {
            unsigned char* type = Type(exeBase, t);
            unsigned char* item = type ? At<unsigned char*>(type, T_ITEM) : nullptr;
            if (!item || At<unsigned>(item, I_HASH) != At<unsigned>(saved, SAVED_ITEM)) continue;
            if (At<unsigned>(type, T_FLAGS) & CAN_DUAL)
                saved[SAVED_DUAL] = ((BoughtFn)(exeBase + BOUGHT_RVA))(player + P_INVENTORY, type);
            break;
        }
    }
}
