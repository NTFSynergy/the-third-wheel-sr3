// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <algorithm>
#include <mutex>
#include <string.h>
#include "cheats.h"
#include "showroom.h"
#include "vehicles.h"
#include "settings.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned TYPE_RVA     = 0x00AC0970 - BASE; // vehicle type in a slot, or null. Knows a moved table
static const unsigned GIVE_RVA     = 0x006F77C0 - BASE; // what the vehicle cheats do, does not mark the save
static const unsigned OWNS_DLC_RVA = 0x004821F0 - BASE;
static const int MAX_SLOTS = 1024;

// A vehicle type, from vehicles.xtbl.
static const unsigned T_NAME = 0x00, NAME_SIZE = 24, T_DLC = 0x1C; // DLC: -1 = none
static const unsigned T_SHOWN = 0x432; // wchar_t[24]
static const unsigned T_VARIANTS = 0x20; // number of them. The game builds nothing without a real one

// Not visible to other files: two types with one name share their list code and corrupt memory.
namespace { struct ListedVehicle { ExtraVehicle vehicle; int slot; }; }
static std::mutex         g_lock; // guards g_entries
static std::vector<ListedVehicle> g_entries;
static bool               g_loaded = false;

std::vector<ExtraVehicle> ReadShowroom()
{
    std::lock_guard<std::mutex> guard(g_lock);
    std::vector<ExtraVehicle> list;
    for (const ListedVehicle& e : g_entries) list.push_back(e.vehicle);
    return list;
}

static unsigned char* Type(unsigned char* exeBase, int slot)
{
    return ((unsigned char* (__cdecl*)(unsigned))(exeBase + TYPE_RVA))((unsigned)slot);
}

static std::string NameOf(const unsigned char* type)
{
    const char* name = (const char*)type + T_NAME;
    return std::string(name, strnlen(name, NAME_SIZE));
}

static int Variants(const unsigned char* type)
{
    int count;
    memcpy(&count, type + T_VARIANTS, sizeof(count));
    return count;
}

// Tried in the game: a cutscene model without an interior, two with a broken camera, a cutscene
// one whose main weapon does not work, and three aircraft that do not fly, or not forward.
static bool LeftOut(const std::string& name)
{
    for (const char* bad : { "sp_ufo02_cs", "truck_2dr_pickup03_dlc", "heli_4dr_police_DLC", "sp_vtol01_cs",
                             "heli_fighter_03_mad", "heli_fighter_03_MS05", "plane_jet01_car_rig" })
        if (name == bad) return true;
    return false;
}

// The internal name goes behind the shown one only where it takes that to tell vehicles apart:
// not for the plain version of several (suv_4dr_07 next to suv_4dr_07_yrn).
static bool NeedsName(const std::vector<ListedVehicle>& list, const std::vector<GameCheat>& cheats, const ExtraVehicle& v)
{
    for (const GameCheat& c : cheats)
        if (c.kind == CheatKind::Vehicle && _stricmp(c.label.c_str(), v.label.c_str()) == 0) return true;
    for (const ListedVehicle& e : list)
        if (e.vehicle.name != v.name && _stricmp(e.vehicle.label.c_str(), v.label.c_str()) == 0
            && e.vehicle.name.compare(0, v.name.size(), v.name) != 0) return true;
    return false;
}

// They work, but not everything on them: the weapons, or the cannon cannot be driven.
static bool AtTheEnd(const std::string& name)
{
    for (const char* odd : { "truck_2dr_classic01", "car_4dr_genki", "sp_genki_cannon" })
        if (name == odd) return true;
    return false;
}

static bool Owned(unsigned char* exeBase, const unsigned char* type)
{
    return ((bool (__cdecl*)(int))(exeBase + OWNS_DLC_RVA))((signed char)type[T_DLC]);
}

void UpdateShowroom(unsigned char* exeBase)
{
    // The cheats come from their own table, which has to be there first.
    if (g_loaded || !GetCurrentPlayer() || !HasVehicleCheat(exeBase, -1)) return;
    g_loaded = true;
    std::vector<ListedVehicle> list;
    int used = 0;
    for (int slot = 0; slot < MAX_SLOTS; ++slot) {
        const unsigned char* type = Type(exeBase, slot);
        if (!type) continue;
        ++used;
        if (HasVehicleCheat(exeBase, slot)) continue;
        wchar_t text[NAME_SIZE + 1] = {};
        memcpy(text, type + T_SHOWN, NAME_SIZE * sizeof(wchar_t));
        const std::string name = NameOf(type), shown = PlainText(text);
        const bool owned = Owned(exeBase, type);
        const int variants = Variants(type);
        const bool bad = LeftOut(name);
        if (DetailedLog()) Log("vehicle %d %s \"%s\" has no cheat, %d variants%s", slot, name.c_str(), shown.c_str(), variants,
            !owned ? ", left out: DLC not installed" : variants < 1 || bad ? ", left out" : "");
        if (owned && variants > 0 && !bad && !name.empty()) list.push_back({ { name, shown.empty() ? name : shown }, slot });
    }
    std::stable_partition(list.begin(), list.end(),
        [](const ListedVehicle& e) { return !AtTheEnd(e.vehicle.name); });
    std::vector<std::string> labels;
    const std::vector<GameCheat> cheats = ReadGameCheats();
    for (const ListedVehicle& e : list) {
        const bool both = e.vehicle.label != e.vehicle.name && NeedsName(list, cheats, e.vehicle);
        labels.push_back(both ? e.vehicle.label + " (" + e.vehicle.name + ")" : e.vehicle.label);
        if (both && DetailedLog()) Log("vehicle %s: shares its name with another", e.vehicle.name.c_str());
    }
    for (size_t i = 0; i < list.size(); ++i) list[i].vehicle.label = labels[i];
    Log("showroom: %d of %d vehicles listed as having no cheat", (int)list.size(), used);
    std::lock_guard<std::mutex> guard(g_lock);
    g_entries.swap(list);
}

void GiveVehicle(unsigned char* exeBase, int index, float distance)
{
    if (!GetCurrentPlayer() || index < 0 || index >= (int)g_entries.size()) return;
    const ListedVehicle& e = g_entries[index];
    const unsigned char* type = Type(exeBase, e.slot);
    if (!type || NameOf(type) != e.vehicle.name || !Owned(exeBase, type) || Variants(type) < 1) {
        Log("vehicle %s: not there any more", e.vehicle.name.c_str());
        return;
    }
    if (!PrepareVehicleCheat(distance)) {
        Log("vehicle %s: still busy with the previous one", e.vehicle.name.c_str());
        return;
    }
    Log("vehicle %s: used", e.vehicle.name.c_str()); // first, so a crash shows which one did it
    const short data[2] = { (short)e.slot, 0 };      // slot, variant: the first. -1 means none
    ((void (__cdecl*)(const short*, int))(exeBase + GIVE_RVA))(data, 1);
}
