// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "MinHook.h"
#include "cheats.h"
#include "city.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp
bool DetailedLog();             // settings.cpp

namespace {

const unsigned BASE = 0x00400000;
const unsigned SWAP_IN_RVA  = 0x00849920 - BASE; // cdecl(hash of the name), as Lua city_zone_swap(name)
const unsigned SWAP_OUT_RVA = 0x00849950 - BASE; // the same with false
const unsigned COUNT_RVA    = 0x05835208 - BASE; // number of zones that are swapped in
const unsigned ZONES_RVA    = 0x05835210 - BASE; // their hashes, at most 64
const unsigned COPY_RVA     = 0x00849790 - BASE; // cdecl(to, most), returns how many
const unsigned SAVE_RVA     = 0x00B95EFF - BASE; // where the save returns to after it
const unsigned MISSION_RVA  = 0x006CDB60 - BASE; // cdecl, is a mission running
const unsigned WORLD_RVA    = 0x05849CD0 - BASE; // all objects
const unsigned FIND_RVA     = 0x005E3AA0 - BASE; // this = the world, (name): one of the places that close roads
const unsigned CLOSE_RVA    = 0x00A6CF10 - BASE; // cdecl(place, closed, tell others)
const unsigned CLOSED_RVA   = 0x05B0D584 - BASE; // a bit for each, from 1. This is what the save keeps
const unsigned HASH_RVA     = 0x00DA2A90 - BASE; // this = result, (text, 0, -1)

// Names from the game's own script, sr3_city.lua.
enum Zone { TOWER_SAINTS, TOWER_DAMAGED, HQ_DAMAGED, THERMOPYLAE, THERMOPYLAE_INSIDE, THERMOPYLAE_WRECK, DAEDALUS,
            STAG, LOCKDOWN, CHEMICALS, ZOMBIES, RUBBLE, NAMED,
            CRIB_1 = NAMED, CRIB_2, CRIB_3, ZONES }; // of the chosen crib, known only in the game
const char* const ZONE_NAMES[ZONES] = {
    "tower_saints", "tower_dmg", "hq_dmg", "thermext1", "therm2", "therm3_dst", "daedext1",
    "stag", "lockdown", "chemcrash", "zombies", "rubble",
    "the crib's outside 1", "the crib's outside 2", "the crib's outside 3",
};
#define BIT(zone) (1u << (zone))

const char* const TOWER[]  = { "As in the story", "Untouched", "Saints", "Damaged" };
const char* const THERMO[] = { "As in the story", "Gone", "There", "Wreck" };
const char* const DAED[]   = { "As in the story", "Gone", "There" };
const char* const SWITCH[] = { "As in the story", "Off", "On" };
const char* const ISLAND[] = { "As in the story", "Normal", "Zombies" };
const char* const OUTSIDE[] = { "As bought", "Level 1", "Level 2", "Level 3" };
const char* const STATUE[] = { "As in the story", "Whole", "Destroyed" };

const char* const ENDS = sizeof(MOD_STAGE) > 1 ? "Test on a separate save. Ends with a mission or a load" : "Ends with a mission or a load";

// Swapping the bridges does not tell the traffic, so the story also closes the roads over them
// by number, "Spline_Disabler<007>" and so on.
#define ROAD(n) (1ull << (n))
const unsigned long long DOWNTOWN = ROAD(1) | ROAD(2) | (ROAD(26) - ROAD(7)) | (ROAD(34) - ROAD(27)); // 7 to 25, 27 to 33
const unsigned long long ISLAND_ROADS = (ROAD(7) - ROAD(3)) | ROAD(26), PARK = ROAD(34);
const int MOST_ROADS = 34;

// Cribs have up to three outsides, one for each level, and each is a part of the city as well.
// Test: for the closest one, and with the log about all of them, to find out which is which.
const unsigned OBJECTS_RVA = 0x065382B4 - BASE; // pointer
const unsigned O_LIST = 0x58, O_CRIBS = 0x1C0, O_CRIB_COUNT = 0x1C8; // all of them, numbers of the cribs, how many
const unsigned O_NAME = 0x18, O_POSITION = 0x40; // any object
const unsigned CRIB_BITS = 0x7A, BIT_NOT_OWNED = 0x02;
const unsigned CRIB_LEVEL = 0x140, CRIB_INSIDE_LEVEL = 0x144; // from 0, -1 none
const unsigned CRIB_OUTSIDE = 0x148, CRIB_INSIDE = 0x154;     // a hash for each of the three
const unsigned NO_HASH_RVA = 0x05ED21E4 - BASE;
const unsigned TEXT_RVA    = 0x00848FE0 - BASE; // cdecl(hash)

struct Part { CityPart shown; unsigned all; unsigned in[3]; unsigned long long roads; }; // in[i] = what choice i + 1 swaps in
const Part PARTS[] = {
    { { "Syndicate Tower", ENDS, TOWER, 4 },
      BIT(TOWER_SAINTS) | BIT(TOWER_DAMAGED), { 0, BIT(TOWER_SAINTS), BIT(TOWER_DAMAGED) } },
    { { "STAG downtown", "Their buildings and barriers", SWITCH, 3 }, BIT(STAG), { 0, BIT(STAG) }, PARK },
    { { "Lockdown", "Bridges up, and no traffic over them", SWITCH, 3 }, BIT(LOCKDOWN), { 0, BIT(LOCKDOWN) }, DOWNTOWN },
    { { "Thermopylae", "STAG's aircraft carrier, south of downtown", THERMO, 4 },
      BIT(THERMOPYLAE) | BIT(THERMOPYLAE_INSIDE) | BIT(THERMOPYLAE_WRECK),
      { 0, BIT(THERMOPYLAE) | BIT(THERMOPYLAE_INSIDE), BIT(THERMOPYLAE_WRECK) } },
    { { "Daedalus", "STAG's flying carrier", DAED, 3 }, BIT(DAEDALUS), { 0, BIT(DAEDALUS) } },
    { { "Arapice Island", "The place only, not who walks there", ISLAND, 3 },
      BIT(CHEMICALS) | BIT(ZOMBIES), { 0, BIT(CHEMICALS) | BIT(ZOMBIES) }, ISLAND_ROADS },
    { { "Magarac statue", ENDS, STATUE, 3 }, BIT(RUBBLE), { 0, BIT(RUBBLE) } },
    { { "Crib nearby", "Test: the outside of your crib closest to you", OUTSIDE, 4 },
      BIT(CRIB_1) | BIT(CRIB_2) | BIT(CRIB_3), { BIT(CRIB_1), BIT(CRIB_2), BIT(CRIB_3) } },
    { { "Saints HQ damage", "Test: together with the levels above", SWITCH, 3 }, BIT(HQ_DAMAGED), { 0, BIT(HQ_DAMAGED) } },
};
const int PART_COUNT = sizeof(PARTS) / sizeof(PARTS[0]);

typedef unsigned (__cdecl* SwapFn)(unsigned* zone);
typedef unsigned char (__cdecl* IsMissionFn)();

unsigned char* g_base = nullptr;
SwapFn g_originalIn = nullptr, g_originalOut = nullptr;
typedef int (__cdecl* CopyFn)(unsigned* to, int most);
CopyFn g_originalCopy = nullptr;
std::atomic<int>  g_wanted[PART_COUNT]; // what the menu shows
std::atomic<bool> g_ready(false);
int      g_now[PART_COUNT] = {};        // what is done
unsigned g_story[PART_COUNT] = {};      // what was in before the first change
unsigned g_hashes[ZONES] = {};
bool     g_ours = false;                // we are the one calling
std::vector<unsigned> g_known;          // for the log
bool     g_afterLoad = true;

template <class T> T& At(unsigned rva) { return *(T*)(g_base + rva); }

void FindHashes()
{
    for (int i = 0; i < NAMED && !g_hashes[i]; ++i)
        ((unsigned* (__thiscall*)(unsigned*, const char*, int, int))(g_base + HASH_RVA))(&g_hashes[i], ZONE_NAMES[i], 0, -1);
}

std::vector<unsigned> SwappedIn()
{
    const int count = At<int>(COUNT_RVA);
    const unsigned* zones = &At<unsigned>(ZONES_RVA);
    return count > 0 && count <= 64 ? std::vector<unsigned>(zones, zones + count) : std::vector<unsigned>();
}

unsigned NowIn()
{
    unsigned in = 0;
    for (unsigned hash : SwappedIn())
        for (int i = 0; i < ZONES; ++i) if (g_hashes[i] && g_hashes[i] == hash) in |= BIT(i);
    return in;
}

// Levels of a crib can look the same.
unsigned WithTheSame(unsigned zones)
{
    unsigned all = zones;
    for (int i = 0; i < ZONES; ++i)
        for (int j = 0; j < ZONES; ++j) if ((zones & BIT(i)) && g_hashes[i] && g_hashes[i] == g_hashes[j]) all |= BIT(j);
    return all;
}

template <class F> void EachCrib(F f)
{
    unsigned char* world = At<unsigned char*>(OBJECTS_RVA);
    if (!world) return;
    const int count = *(int*)(world + O_CRIB_COUNT);
    const unsigned short* cribs = *(unsigned short**)(world + O_CRIBS);
    unsigned char** objects = *(unsigned char***)(world + O_LIST);
    if (!cribs || !objects || count > 200) return;
    for (int i = 0; i < count; ++i) if (unsigned char* crib = objects[cribs[i]]) f(crib);
}

float DistanceTo(const unsigned char* object)
{
    const float* a = (const float*)(object + O_POSITION);
    const float* b = (const float*)(GetCurrentPlayer() + O_POSITION);
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

bool ChooseCrib()
{
    unsigned char* best = nullptr;
    EachCrib([&](unsigned char* crib) {
        const unsigned* out = (const unsigned*)(crib + CRIB_OUTSIDE);
        const unsigned none = At<unsigned>(NO_HASH_RVA);
        if (out[0] == none && out[1] == none && out[2] == none) return;
        if (!(crib[CRIB_BITS] & BIT_NOT_OWNED) && (!best || DistanceTo(crib) < DistanceTo(best))) best = crib;
    });
    if (!best) { Log("city: no crib of yours has levels outside"); return false; }
    memcpy(&g_hashes[CRIB_1], best + CRIB_OUTSIDE, 12);
    for (int i = CRIB_1; i < ZONES; ++i) if (g_hashes[i] == At<unsigned>(NO_HASH_RVA)) g_hashes[i] = 0;
    const char* name = *(const char**)(best + O_NAME);
    Log("city: closest crib %s, %.0f m, outsides %08X %08X %08X, has %d", name ? name : "?", DistanceTo(best),
        g_hashes[CRIB_1], g_hashes[CRIB_2], g_hashes[CRIB_3], *(int*)(best + CRIB_LEVEL) + 1);
    return true;
}

// Once, for the detailed log. The text that shows its name is not known yet, so every number is tried.
void LogCribs()
{
    typedef const wchar_t* (__cdecl* TextFn)(unsigned);
    const TextFn text = (TextFn)(g_base + TEXT_RVA);
    const wchar_t* none = text(0xDEADBEEF);
    const std::wstring missing = none ? none : L"";
    EachCrib([&](unsigned char* crib) {
        const char* name = *(const char**)(crib + O_NAME);
        const unsigned* out = (const unsigned*)(crib + CRIB_OUTSIDE);
        const unsigned* in = (const unsigned*)(crib + CRIB_INSIDE);
        std::string shown;
        for (unsigned at = 0x80; at < 0x164; at += 4) {
            const unsigned hash = *(const unsigned*)(crib + at);
            const wchar_t* t = hash > 0xFFFF ? text(hash) : nullptr;
            if (!t || !*t || missing == t) continue;
            char line[96];
            snprintf(line, sizeof(line), " +%X \"%.60ls\"", at, t);
            if (shown.size() < 300) shown += line;
        }
        Log("crib %s: %s, %.0f m, outside %d of %08X %08X %08X, inside %d of %08X %08X %08X%s", name ? name : "?",
            crib[CRIB_BITS] & BIT_NOT_OWNED ? "not owned" : "owned", DistanceTo(crib), *(int*)(crib + CRIB_LEVEL) + 1,
            out[0], out[1], out[2], *(int*)(crib + CRIB_INSIDE_LEVEL) + 1, in[0], in[1], in[2], shown.c_str());
    });
}

// The game itself swaps one that we changed: from now on the story decides there again.
void StorySwaps(const unsigned* zone, bool in)
{
    if (g_ours || !zone) return;
    for (int i = 0; i < ZONES; ++i) {
        if (!g_hashes[i] || g_hashes[i] != *zone) continue;
        for (int p = 0; p < PART_COUNT; ++p) {
            if (!(PARTS[p].all & BIT(i)) || !g_now[p]) continue;
            g_story[p] = in ? g_story[p] | BIT(i) : g_story[p] & ~BIT(i);
            g_wanted[p] = 0; // the next tick puts the rest back
            Log("city: the game swaps %s %s, back to the story there", ZONE_NAMES[i], in ? "in" : "out");
        }
    }
}

unsigned __cdecl InDetour(unsigned* zone)  { StorySwaps(zone, true);  return g_originalIn(zone); }
unsigned __cdecl OutDetour(unsigned* zone) { StorySwaps(zone, false); return g_originalOut(zone); }

// The save keeps the list. It gets the one of the story, so that a choice ends with a load.
int __cdecl CopyDetour(unsigned* to, int most)
{
    if ((unsigned)((unsigned char*)_ReturnAddress() - g_base) != SAVE_RVA) return g_originalCopy(to, most);
    std::vector<unsigned> zones;
    unsigned ours = 0, story = 0;
    for (int p = 0; p < PART_COUNT; ++p) if (g_now[p]) { ours |= PARTS[p].all; story |= g_story[p]; }
    for (unsigned hash : SwappedIn()) {
        bool keep = true;
        for (int i = 0; i < ZONES; ++i) if (g_hashes[i] == hash && (ours & BIT(i))) keep = false;
        if (keep) zones.push_back(hash);
    }
    for (int i = 0; i < ZONES; ++i) if (story & BIT(i)) zones.push_back(g_hashes[i]);
    int count = 0;
    for (unsigned hash : zones) if (count < most && std::find(to, to + count, hash) == to + count) to[count++] = hash;
    if (ours) Log("city: the save gets the story's %d zones, now there are %d", count, (int)SwappedIn().size());
    return count;
}

void Swap(int zone, bool in)
{
    g_ours = true;
    const unsigned done = (in ? g_originalIn : g_originalOut)(&g_hashes[zone]) & 0xFF;
    g_ours = false;
    Log("city: %s %s%s", ZONE_NAMES[zone], in ? "in" : "out", done ? "" : ", the game refused");
}

// Whether the story has a road closed. There are 34 but only 32 bits, so the game mixes the
// first two up with the last two. It closes 1, 2 and 33 together with the rest of downtown.
bool StoryClosed(int road)
{
    const int bit = road == 1 || road == 2 ? 6 : (road - 1) & 31;
    return (At<unsigned>(CLOSED_RVA) >> bit & 1) != 0;
}

// Goes around the game's list of closed roads, so the save keeps the story's.
void CloseRoads(unsigned long long roads, int choice, bool closed)
{
    int done = 0, missing = 0;
    for (int n = 1; n <= MOST_ROADS; ++n) {
        if (!(roads & ROAD(n))) continue;
        char name[32];
        snprintf(name, sizeof(name), "Spline_Disabler<%03d>", n);
        void* place = ((void* (__thiscall*)(void*, const char*))(g_base + FIND_RVA))(g_base + WORLD_RVA, name);
        if (!place) { ++missing; continue; }
        ((void (__cdecl*)(void*, int, int))(g_base + CLOSE_RVA))(place, choice ? closed : StoryClosed(n), 0);
        ++done;
    }
    Log("city: %d roads %s, %d not found", done, !choice ? "as in the story" : closed ? "closed" : "open", missing);
}

void Apply(int p, int choice)
{
    const Part& part = PARTS[p];
    const bool crib = (part.all & BIT(CRIB_1)) != 0;
    if (crib && choice) { // another crib may be closer by now
        if (!g_now[p] && !ChooseCrib()) { g_wanted[p] = 0; return; }
        if (!g_hashes[CRIB_1 + choice - 1]) {
            Log("city: this crib has no outside %d", choice);
            g_wanted[p] = g_now[p];
            return;
        }
    }
    const unsigned before = NowIn();
    if (!g_now[p]) g_story[p] = before & part.all;
    const unsigned want = crib ? WithTheSame(choice ? part.in[choice - 1] : g_story[p]) : choice ? part.in[choice - 1] : g_story[p];
    // Out first, so that two of the same place are never there together.
    for (int i = 0; i < ZONES; ++i) if ((part.all & BIT(i)) && (before & BIT(i)) && !(want & BIT(i))) Swap(i, false);
    for (int i = 0; i < ZONES; ++i) if ((part.all & BIT(i)) && !(before & BIT(i)) && (want & BIT(i))) Swap(i, true);
    if (part.roads) CloseRoads(part.roads, choice, (NowIn() & want) != 0);
    g_now[p] = choice;
    Log("city: %s: %s", part.shown.name, part.shown.choices[choice]);
}

// After a load these are what the save kept.
void LogZones()
{
    static ULONGLONG next = 0;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 1000;
    const std::vector<unsigned> now = SwappedIn();
    if (now == g_known && !g_afterLoad) return;
    std::string names;
    for (unsigned hash : now) {
        char text[16];
        snprintf(text, sizeof(text), "%08X", hash);
        const char* name = text;
        for (int i = 0; i < ZONES; ++i) if (g_hashes[i] == hash) name = ZONE_NAMES[i];
        names += std::string(" ") + name;
    }
    if (g_afterLoad && DetailedLog()) LogCribs();
    Log("city: %d zones swapped in%s:%s", (int)now.size(), g_afterLoad ? " after a load" : "", names.c_str());
    g_known = now;
    g_afterLoad = false;
}

MH_STATUS Hook(unsigned rva, void* detour, void** original)
{
    MH_STATUS s = MH_CreateHook(g_base + rva, detour, original);
    return s == MH_OK ? MH_EnableHook(g_base + rva) : s;
}

} // namespace

int CityPartCount() { return PART_COUNT; }
const CityPart& GetCityPart(int part) { return PARTS[part].shown; }
int ReadCityPart(int part) { return g_wanted[part]; }
bool CityReady() { return g_ready; }

void RequestCityPart(int part, int choice)
{
    if (part >= 0 && part < PART_COUNT && choice >= 0 && choice < PARTS[part].shown.count) g_wanted[part] = choice;
}

void StartCity(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::City)) return;
    MH_STATUS s = Hook(SWAP_IN_RVA, (void*)&InDetour, (void**)&g_originalIn);
    if (s == MH_OK) s = Hook(SWAP_OUT_RVA, (void*)&OutDetour, (void**)&g_originalOut);
    if (s == MH_OK) s = Hook(COPY_RVA, (void*)&CopyDetour, (void**)&g_originalCopy);
    Log("city hooks: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::City, "A hook failed");
}

// The game sets its list up again, so there is nothing to put back.
void CityAfterLoad()
{
    for (int p = 0; p < PART_COUNT; ++p) { g_wanted[p] = 0; g_now[p] = 0; g_story[p] = 0; }
    g_afterLoad = true;
}

void UpdateCity(bool coop)
{
    if (!g_base || !GetCurrentPlayer()) { g_ready = false; return; }
    FindHashes();
    // Missions count on the places they know, so the city is put back when one starts.
    const bool mission = ((IsMissionFn)(g_base + MISSION_RVA))() != 0;
    g_ready = !mission && !coop;
    for (int p = 0; p < PART_COUNT; ++p) {
        if (mission || coop) g_wanted[p] = 0;
        const int want = g_wanted[p];
        if (want != g_now[p]) Apply(p, want);
    }
    LogZones();
}
