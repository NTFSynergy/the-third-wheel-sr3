// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <mutex>
#include <stdlib.h>
#include <string.h>
#include "cheats.h"
#include "homies.h"
#include "people_names.h"
#include "protect.h"
#include "vehicles.h"
#include "settings.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// The game still has its developers' command "homie_create" (0x007E7D90). This does the same.
static const unsigned CREATE_RVA    = 0x007E7BC0 - BASE; // cdecl(homie, member, position, matrix), human or null
static const unsigned JOIN_RVA      = 0x0097DF40 - BASE; // cdecl(leader, human, 0, 0, past the limit)
static const unsigned LIMIT_RVA     = 0x0097DBF0 - BASE; // cdecl(leader)
static const unsigned FOLLOWERS_RVA = 0x0097D6D0 - BASE; // cdecl(leader)
static const unsigned PARTY_OF_RVA  = 0x00507100 - BASE; // cdecl(human), null without one
static const unsigned NEXT_RVA      = 0x00507040 - BASE; // this = party; not the player
static const unsigned LEAVE_RVA     = 0x009D8A50 - BASE; // cdecl(human, delete)
static const unsigned CAN_CALL_RVA  = 0x007E64F0 - BASE; // cdecl(homie), by phone
static const unsigned BLOCKED_RVA   = 0x007E5240 - BASE; // cdecl(homie), by the mission
static const unsigned MISSION_RVA   = 0x006CDB60 - BASE; // cdecl(), is one running
static const unsigned SET_TEAM_RVA  = 0x0094A140 - BASE; // thiscall(human, team*)
static const unsigned DELETE_RVA    = 0x00852DF0 - BASE; // cdecl(object, 0, 0)
static const unsigned TEXT_RVA      = 0x00848FE0 - BASE; // cdecl(hash)
static const unsigned OWNS_DLC_RVA  = 0x004821F0 - BASE;
static const unsigned IS_DEAD_RVA   = 0x0096E960 - BASE; // cdecl(human)

// Weapons for people we make: the table of ranks has sets of them for each team. The game hands them out
// itself with 0x9D2A90, but that one does not clean up the stack as it looks like (crash of 0.14.0 test 49).
static const unsigned FIND_RANK_RVA = 0x00BE89B0 - BASE; // cdecl(name), the first rank (Killbane) if there is none
static const unsigned WEAPONS_RVA   = 0x05CE227C - BASE; // pointer to the weapon types
static const unsigned TYPE_COUNT_RVA = 0x05CE2280 - BASE;
static const unsigned TYPE_SIZE = 0x7EC, WT_NAME = 0x00, WT_USED = 0x18, WT_ITEM = 0x5C;
static const unsigned R_NAME = 0x00, R_SETS = 0x18, R_TEAM_SIZE = 0xD0, R_SET_SIZE = 0x10; // in a rank
static const unsigned S_CHANCE = 0x00, S_MELEE = 0x04, S_FIREARM = 0x08;                   // in a set
static const int      SETS = 12, TEAMS = 8;
static const unsigned WEAPON_RVA    = 0x00B800B0 - BASE; // cdecl(name), weapon type or null
static const unsigned ADD_RVA       = 0x006018C0 - BASE; // thiscall(what he carries, weapon type, ammo, take it in the hand, 0)

// Two lists of homies. Other mods move the first one, so its place comes from the code.
static const unsigned HOMIES_IN_CODE_RVA = 0x007E7F77 - BASE;
static const unsigned HOMIES_TOTAL_RVA   = 0x056B4CD4 - BASE, HOMIES_FIRST_RVA = 0x056B4CD8 - BASE;
static const unsigned HOMIES_SECOND_RVA  = 0x056B7700 - BASE;
static const unsigned H_SIZE = 0x180, H_NAME = 0x00, H_NAME_SIZE = 0x1F, H_DLC = 0x24, H_SHOWN = 0x28;
static const unsigned H_PEOPLE = 0x34, H_COUNT = 0x54, H_BODY = 0x78, H_STATE = 0xBC, H_FLAGS = 0xF1;
static const int STATE_NONE = 0;

// Everybody the game can create, from character.xtbl. Moved by other mods too.
static const unsigned PEOPLE_IN_CODE_RVA = 0x00BE75F4 - BASE, PEOPLE_COUNT_RVA = 0x05EA4108 - BASE;
static const unsigned C_SIZE = 0x54, C_NAME = 0x00, C_DEFINITION = 0x08, C_RANK = 0x28;

static const unsigned O_HANDLE = 0x08, O_POSITION = 0x40, O_MATRIX = 0x4C; // any game object
static const unsigned P_PERSON = 0xF0;   // human: his entry in the list of people
static const unsigned P_BITS = 0x1DA5, IS_HOMIE = 0x10, P_SPAWNER = 0x1DA8; // human
static const unsigned V_RELEASE = 0x5C; // method of a spawner
static const unsigned IN_HAND_RVA = 0x005FD3A0 - BASE; // thiscall(what he carries, 0), the weapon or null
static const unsigned P_CARRIES = 0x1B78, W_TYPE = 0x19C;
static const unsigned LAST_CARRIED = 0x60; // handles of weapons from +0x00 to there
static const unsigned TYPES_RVA = 0x061EE7E0 - BASE, O_TYPE = 0x34, T_FLAGS = 0x09, IS_WEAPON = 0x80; // object types
static const unsigned C_WOMAN = 0x18, C_TEAM = 0x24, C_FLAGS = 0x48, IS_BRUTE = 0x01, R_LEVEL = 0x08; // person
static const unsigned D_BUILD = 0x1C;  // definition
static const unsigned P_AI = 0x500, P_AI_FLAG = 0x504, P_BODY_KIND = 0x1C8; // human
// Tried in the game, every one twice, also with a weapon: they appear but do not follow. The game picks the behaviour of its
// people by weapon, team and rank, and that of Killbane for example has no following in it.
static const char* const STAY[] = {
    "npc_Brute", "npc_Brute_flamethrower", "npc_Brute_minigun", "npc_Brute_space", "npc_hos_Brutella", "npc_target_4A",
    "npc_zombie_brute", "npc_zombie_Civ_brute", "npc_Killbane_scifi", "npc_Matt_Miller_Avatar", "npc_Saints_Avatar",
};
// Leftovers of the developers: no body, or a broken one.
static const char* const BROKEN[] = { "StyleTest_PC", "StyleTest_PC_MP2", "npc_distant_human" };

// Ordinary gang members: whoever one asks for, the game makes one it has in memory, for the Saints one of
// the gang as customized. So one row for each gang is enough.
struct Gang { const char* start; const char* kept; };
static const Gang GANGS[] = {
    { "npc_s_", "npc_saint_male_soldier" }, { "npc_saint_", "npc_saint_male_soldier" }, { "gang_female_", "npc_saint_male_soldier" },
    { "GenkiGood", "npc_saint_male_soldier" }, { "npc_alien_eliteS", "npc_saint_male_soldier" }, { "npc_alien_saintssoldier", "npc_saint_male_soldier" },
    { "npc_deckers_male_", "npc_deckers_male_soldier" }, { "npc_luchador_grunt", "npc_luchador_grunt" }, { "npc_mstar_", "npc_mstar_male_soldier" },
};

static bool IsZombie(const char* name)
{
    for (; *name; ++name) if (_strnicmp(name, "zombie", 6) == 0) return true;
    return false;
}

static bool LeftOut(const char* name)
{
    for (const char* one : STAY) if (_stricmp(one, name) == 0) return true;
    for (const char* one : BROKEN) if (_stricmp(one, name) == 0) return true;
    for (const Gang& g : GANGS)
        if (!IsZombie(name) && _strnicmp(name, g.start, strlen(g.start)) == 0) return _stricmp(name, g.kept) != 0;
    return false;
}

static const unsigned char SAINTS = 0;  // team, as the game gives homies

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static std::mutex g_lock; // guards these
static std::vector<Homie>       g_homies;
static std::vector<std::string> g_people;
static std::vector<std::string> g_labels; // also of those left out
static std::vector<Person>      g_list;
static Party                    g_party = {};

static std::vector<bool> g_locked;  // called by us though not unlocked; index as in g_homies
static int  g_wantedLimit = 0;      // 0 = the game's
static bool g_loaded = false;

namespace { struct Guard { unsigned handle[2]; ULONGLONG since; bool told; void* held; }; }
static std::vector<Guard> g_guards; // people created here who are not homies

std::vector<Homie> ReadHomies() { std::lock_guard<std::mutex> guard(g_lock); return g_homies; }
std::vector<std::string> ReadPeople() { std::lock_guard<std::mutex> guard(g_lock); return g_people; }
std::vector<Person> ReadPeopleList() { std::lock_guard<std::mutex> guard(g_lock); return g_list; }
Party ReadParty() { std::lock_guard<std::mutex> guard(g_lock); return g_party; }

template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

static unsigned char* HomieAt(int i)
{
    const int total = At<int>(g_base, HOMIES_TOTAL_RVA), first = At<int>(g_base, HOMIES_FIRST_RVA);
    if (i < 0 || i >= total) return nullptr;
    return i < first ? At<unsigned char*>(g_base, HOMIES_IN_CODE_RVA) + i * H_SIZE
                     : g_base + HOMIES_SECOND_RVA + (i - first) * H_SIZE;
}

static unsigned char* PersonAt(int i)
{
    if (i < 0 || i >= At<int>(g_base, PEOPLE_COUNT_RVA)) return nullptr;
    return At<unsigned char*>(g_base, PEOPLE_IN_CODE_RVA) + i * C_SIZE;
}

void* DefinitionOf(const char* name)
{
    for (int i = 0; g_base && PersonAt(i); ++i) {
        const char* known = At<const char*>(PersonAt(i), C_NAME);
        if (known && _stricmp(known, name) == 0) return At<void*>(PersonAt(i), C_DEFINITION);
    }
    return nullptr;
}

// The game reads both without checking.
static bool Complete(unsigned char* person)
{
    return person && At<void*>(person, C_DEFINITION) && At<void*>(person, C_RANK);
}

static bool Alive(void* human) { return human && !Call<char>(IS_DEAD_RVA, human); }
static void* BodyOf(unsigned char* homie) { return ObjectFromHandle(&At<unsigned>(homie, H_BODY)); }

static bool Follows(void* player, void* human)
{
    static const unsigned P_PARTY = 0x994, NO_PARTY = 0xFF;
    const unsigned char mine = At<unsigned char>(player, P_PARTY);
    return human && mine != NO_PARTY && At<unsigned char>(human, P_PARTY) == mine && Call<void*>(PARTY_OF_RVA, player);
}

// ---- Lists ----

static void Load()
{
    const int count = At<int>(g_base, HOMIES_TOTAL_RVA), people = At<int>(g_base, PEOPLE_COUNT_RVA);
    if (count <= 0 || people <= 0) return;
    g_loaded = true;
    std::vector<Homie> homies;
    for (int i = 0; i < count && i < 200; ++i) {
        unsigned char* h = HomieAt(i);
        Homie one = {};
        one.name = std::string((char*)h + H_NAME, strnlen((char*)h + H_NAME, H_NAME_SIZE));
        const int members = At<int>(h, H_COUNT);
        const bool owned = Call<bool>(OWNS_DLC_RVA, (int)At<signed char>(h, H_DLC));
        const wchar_t* shown = Call<const wchar_t*>(TEXT_RVA, At<unsigned>(h, H_SHOWN));
        one.label = shown ? PlainText(shown) : std::string();
        if (one.label.empty() || one.label[0] == '!') one.label = one.name;
        one.usable = owned && members > 0 && Complete(At<unsigned char*>(h, H_PEOPLE));
        if (DetailedLog()) Log("homie %d %s \"%s\": %d people, state %d, flags %02X %02X%s%s", i, one.name.c_str(), one.label.c_str(),
            members, At<int>(h, H_STATE), h[H_FLAGS], h[H_FLAGS + 1],
            Call<char>(CAN_CALL_RVA, (void*)h) ? "" : ", not by phone now", one.usable ? "" : ", left out");
        homies.push_back(one);
    }
    std::vector<std::string> names, labels;
    std::vector<PersonRow> rows;
    std::vector<Person> list;
    std::string line;
    int incomplete = 0, left = 0;
    for (int i = 0; i < people; ++i) {
        unsigned char* p = PersonAt(i);
        const char* name = At<const char*>(p, C_NAME);
        const bool good = name && Complete(p);
        incomplete += !good;
        const bool stays = good && LeftOut(name);
        left += stays;
        names.push_back(good && !stays ? std::string(name, strnlen(name, 64)) : std::string());
        rows.push_back({ good ? std::string(name, strnlen(name, 64)) : std::string(), good && At<unsigned char>(p, C_WOMAN) != 0, good && !stays, "" });
    }
    for (const int i : LabelPeople(rows)) list.push_back({ i, rows[i].label });
    for (int i = 0; i < people; ++i) {
        labels.push_back(rows[i].label);
        line += (line.empty() ? " " : ", ") + (rows[i].name.empty() ? std::to_string(i) + "?" : rows[i].name + " = " + (rows[i].listed ? rows[i].label : "left out"));
        if (line.size() > 150 || i == people - 1) { if (DetailedLog()) Log("people:%s", line.c_str()); line.clear(); }
    }
    Log("homies: %d, people: %d, %d of them not complete, %d left out", (int)homies.size(), people, incomplete, left);
    g_locked.assign(homies.size(), false);
    std::lock_guard<std::mutex> guard(g_lock);
    g_homies.swap(homies);
    g_people.swap(names);
    g_labels.swap(labels);
    g_list.swap(list);
}

// ---- Creating and leaving ----

// In front of the player and looking at him, as homie_create does. Next to his vehicle if he is in one.
static void* Create(unsigned char* player, unsigned char* homie, const float* place = nullptr)
{
    unsigned handle[2];
    const float* m = &At<float>(player, O_MATRIX); // right, up, forward
    const float* p = &At<float>(player, O_POSITION);
    const bool inside = GetCurrentVehicle(handle);
    const float* way = inside ? m : m + 6;
    const float far_ = inside ? 4.0f : 2.0f;
    alignas(16) float at[4] = { p[0] + way[0] * far_, p[1] + way[1] * far_ + 0.3f, p[2] + way[2] * far_, 0.0f };
    alignas(16) float matrix[12] = { -m[0], -m[1], -m[2], m[3], m[4], m[5], -m[6], -m[7], -m[8] };
    if (place) memcpy(at, place, 3 * sizeof(float));
    return Call<void*>(CREATE_RVA, (void*)homie, 0, (float*)at, (float*)matrix);
}

static int Limit(void* player)
{
    const int game = Call<int>(LIMIT_RVA, player), limit = g_wantedLimit > game ? g_wantedLimit : game;
    return limit < MOST_FOLLOWERS ? limit : MOST_FOLLOWERS;
}

static std::vector<void*> Followers(void* player)
{
    std::vector<void*> all;
    void* party = Call<void*>(PARTY_OF_RVA, player);
    if (!party) return all;
    int at = -1;
    while (void* one = ((void* (__thiscall*)(void*, int*))(g_base + NEXT_RVA))(party, &at)) {
        if (one != player) all.push_back(one);
        if (all.size() >= 40) break;
    }
    return all;
}

static std::string NameOf(void* human)
{
    for (int i = 0; i < (int)g_homies.size(); ++i)
        if (HomieAt(i) && BodyOf(HomieAt(i)) == human) return g_homies[i].label;
    unsigned char* person = At<unsigned char*>(human, P_PERSON);
    unsigned char* first = PersonAt(0);
    const size_t at = person - first;
    if (first && person >= first && at % C_SIZE == 0 && at / C_SIZE < g_labels.size() && !g_labels[at / C_SIZE].empty())
        return g_labels[at / C_SIZE];
    return "Somebody";
}

// For the log.
static std::string TableName(void* human)
{
    unsigned char* person = At<unsigned char*>(human, P_PERSON);
    const char* name = person ? At<const char*>(person, C_NAME) : nullptr;
    return name ? std::string(name, strnlen(name, 64)) : "?";
}

static bool HasRoom(void* player, const char* who)
{
    const int now = Call<int>(FOLLOWERS_RVA, player), limit = Limit(player);
    if (now < limit) return true;
    Log("%s: no room, %d of %d follow already", who, now, limit);
    return false;
}

static bool Join(void* player, void* human, bool always = false)
{
    const int past = always || g_wantedLimit > Call<int>(LIMIT_RVA, player);
    return Call<char>(JOIN_RVA, player, human, 0, 0, past) != 0;
}

static void SetTeam(void* human)
{
    unsigned char team = SAINTS;
    ((void (__thiscall*)(void*, unsigned char*))(g_base + SET_TEAM_RVA))(human, &team);
}

// Without this he would stay in the world for good, as somebody a mission needs.
static void Release(void* human)
{
    void* spawner = At<void*>(human, P_SPAWNER);
    if (!spawner) return;
    typedef void (__thiscall *ReleaseFn)(void*);
    At<ReleaseFn>(At<void*>(spawner, 0), V_RELEASE)(spawner);
    Call<void>(DELETE_RVA, spawner, 0, 0);
}

void SetFollowerLimit(int limit)
{
    g_wantedLimit = limit;
    Log("follower limit: %d (0 = as in the game)", limit);
}

static void Arm(void* human, const char* name);
static void FixRank(unsigned char* person, const char* name);

void CallHomie(int index)
{
    unsigned char* player = GetCurrentPlayer();
    unsigned char* homie = HomieAt(index);
    if (!player || !homie || index >= (int)g_homies.size() || !g_homies[index].usable) return;
    const char* name = g_homies[index].name.c_str();
    void* body = BodyOf(homie);
    if (body && Follows(player, body)) {
        Call<void>(LEAVE_RVA, body, 0);
        Log("homie %s: sent home, state now %d", name, At<int>(homie, H_STATE));
        return;
    }
    // The game keeps some away until a mission is done, Shaundi for example while she is a hostage.
    if (Call<char>(BLOCKED_RVA, (void*)homie)) {
        if (Call<char>(MISSION_RVA)) { Log("homie %s: not in this mission", name); return; }
        Log("homie %s: the story keeps them away, called anyway", name);
    }
    if (!HasRoom(player, name)) return;
    const int before = At<int>(homie, H_STATE);
    const bool locked = before == STATE_NONE && !Call<char>(CAN_CALL_RVA, (void*)homie);
    const bool again = Alive(body); // still walking away
    if (!again) {
        Log("homie %s: creating, state %d%s", name, before, locked ? ", not unlocked" : ""); // first, in case it crashes
        const int count = At<int>(homie, H_COUNT);
        void** people = &At<void*>(homie, H_PEOPLE);
        if (count > 0 && people[0]) FixRank((unsigned char*)people[0], name);
        body = Create(player, homie);
    }
    // The states are saved. With this one the phone does not offer him afterwards.
    if (locked) {
        g_locked[index] = true;
        At<int>(homie, H_STATE) = STATE_NONE;
    }
    if (!body) { Log("homie %s: the game did not create him", name); return; }
    if (!again) Arm(body, name);
    SetTeam(body);
    Log("homie %s: %s, state %d", name, Join(player, body) ? "follows" : "does NOT follow", At<int>(homie, H_STATE));
}

static std::string Carries(void* human);
static bool IsBrute(unsigned char* person);

static const char* RankName(unsigned char* person)
{
    void* rank = At<void*>(person, C_RANK);
    const char* name = rank ? At<const char*>(rank, R_NAME) : nullptr;
    return name ? name : "?";
}

// Somebody whose rank is missing in the tables has the first one, that of Killbane, and behaves like him:
// does not follow. Jenny is such a case. Before they are made, the game takes their health from it too.
static void FixRank(unsigned char* person, const char* name)
{
    if (_stricmp(RankName(person), "Killbane") != 0 || _strnicmp(name, "npc_Killbane", 12) == 0) return;
    void* rank = Call<void*>(FIND_RANK_RVA, "Homie - Shaundi");
    if (!rank || !At<const char*>(rank, R_NAME) || _stricmp(At<const char*>(rank, R_NAME), "Homie - Shaundi") != 0) return;
    At<void*>(person, C_RANK) = rank;
    Log("%s: had the rank of Killbane, now %s", name, RankName(person));
}

static void* TypeByNumber(int number)
{
    unsigned char* types = At<unsigned char*>(g_base, WEAPONS_RVA);
    if (!types || number < 0 || number >= 0xFF || number >= At<int>(g_base, TYPE_COUNT_RVA)) return nullptr;
    unsigned char* type = types + number * TYPE_SIZE;
    return (type[WT_USED] & 4) && At<void*>(type, WT_ITEM) && At<void*>(type, WT_NAME) ? type : nullptr;
}

// One of the sets of a team, by chance. Null: none there, or one without a weapon.
static void* PickWeapon(void* rank, int team)
{
    if (!rank || team < 0 || team >= TEAMS) return nullptr;
    unsigned char* sets = (unsigned char*)rank + R_SETS + team * R_TEAM_SIZE;
    int total = 0;
    for (int i = 0; i < SETS; ++i) total += sets[i * R_SET_SIZE + S_CHANCE];
    if (total == 0) return nullptr;
    int roll = rand() % total;
    for (int i = 0; i < SETS; ++i) {
        unsigned char* set = sets + i * R_SET_SIZE;
        roll -= set[S_CHANCE];
        if (roll >= 0) continue;
        void* gun = TypeByNumber(At<int>(set, S_FIREARM));
        return gun ? gun : TypeByNumber(At<int>(set, S_MELEE));
    }
    return nullptr;
}

static void Arm(void* human, const char* name)
{
    unsigned char* person = At<unsigned char*>(human, P_PERSON);
    if (!person || Carries(human) != "nothing") return;
    // A weapon breaks the animations of zombies.
    if (IsZombie(TableName(human).c_str()) || IsZombie(RankName(person))) { Log("%s: a zombie, gets nothing", name); return; }
    void* rank = At<void*>(person, C_RANK);
    void* type = PickWeapon(rank, person[C_TEAM]);
    if (!type) type = PickWeapon(rank, SAINTS);
    // The grenade launcher of the specialists: with it they do not follow.
    if (type && _strnicmp(At<const char*>(type, WT_NAME), "TempPickup", 10) == 0) type = nullptr;
    const bool ours = !type;
    // Most passers-by get nothing, and without a weapon they cannot fight. Brutes do not need one.
    if (!type && !IsBrute(person)) type = Call<void*>(WEAPON_RVA, "Pistol-Gang");
    if (type) ((void (__thiscall*)(void*, void*, int, int, int))(g_base + ADD_RVA))((char*)human + P_CARRIES, type, 5000, 0, 0);
    Log("%s: rank %s, team %d, gets %s%s", name, RankName(person), person[C_TEAM], Carries(human).c_str(), type && ours ? " (from us)" : "");
}

// Somebody who is no homie.
static void* CreatePerson(unsigned char* player, int index, const float* place = nullptr)
{
    unsigned char* person = PersonAt(index);
    // The game's function only looks at the record it gets, so it takes one that is in no list.
    alignas(16) static unsigned char record[H_SIZE];
    memset(record, 0, sizeof(record));
    At<void*>(record, H_PEOPLE) = person;
    At<int>(record, H_COUNT) = 1;
    Log("person %s: creating", At<const char*>(person, C_NAME)); // first, in case it crashes
    FixRank(person, At<const char*>(person, C_NAME));
    void* body = Create(player, record, place);
    if (!body) return nullptr;
    At<unsigned char>(body, P_BITS) &= (unsigned char)~IS_HOMIE;
    if (DetailedLog() && At<unsigned char*>(body, P_PERSON) != person) Log("person %s: became %s", At<const char*>(person, C_NAME), TableName(body).c_str());
    Arm(body, At<const char*>(person, C_NAME));
    SetTeam(body);
    return body;
}

void SpawnGuard(int index)
{
    unsigned char* player = GetCurrentPlayer();
    unsigned char* person = PersonAt(index);
    if (!player || !Complete(person)) return;
    const char* name = At<const char*>(person, C_NAME);
    if (!HasRoom(player, name)) return;
    void* body = CreatePerson(player, index);
    if (!body) { Log("person %s: the game did not create them", name); return; }
    if (!Join(player, body)) { // would only stand around
        Log("person %s: does NOT follow, sent away", name);
        Release(body);
        return;
    }
    g_guards.push_back({ { At<unsigned>(body, O_HANDLE), At<unsigned>(body, O_HANDLE + 4) }, GetTickCount64(), false, nullptr });
    Log("person %s: follows", name);
}

void SendHome(unsigned id)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player || !id) return;
    for (void* body : Followers(player)) {
        if (At<unsigned>(body, O_HANDLE) != id) continue;
        Log("follower %s: sent home", NameOf(body).c_str());
        Call<void>(LEAVE_RVA, body, 0);
        for (size_t i = 0; i < g_guards.size(); ++i)
            if (g_guards[i].handle[0] == id) {
                Release(body);
                g_guards.erase(g_guards.begin() + i);
                break;
            }
        return;
    }
}

void SendAllHome()
{
    unsigned char* player = GetCurrentPlayer();
    if (!player) return;
    int homies = 0, guards = 0;
    for (int i = 0; HomieAt(i); ++i) {
        void* body = BodyOf(HomieAt(i));
        if (body && Follows(player, body)) { Call<void>(LEAVE_RVA, body, 0); ++homies; }
    }
    for (const Guard& g : g_guards) {
        void* body = ObjectFromHandle(g.handle);
        if (!body) continue;
        if (Follows(player, body)) Call<void>(LEAVE_RVA, body, 0);
        Release(body);
        ++guards;
    }
    g_guards.clear();
    Log("sent home: %d homies, %d others", homies, guards);
}

static const char* WeaponName(void* weapon)
{
    void* type = weapon ? At<void*>(weapon, W_TYPE) : nullptr;
    const char* name = type ? At<const char*>(type, 0) : nullptr;
    return name ? name : "nothing";
}

static void* Held(void* human)
{
    return ((void* (__thiscall*)(void*, int))(g_base + IN_HAND_RVA))((char*)human + P_CARRIES, 0);
}

static const char* InHand(void* human) { return WeaponName(Held(human)); }

static std::string Carries(void* human)
{
    std::string all;
    for (unsigned at = 0; at <= LAST_CARRIED; at += 8) {
        void* object = ObjectFromHandle(&At<unsigned>(human, P_CARRIES + at));
        void* type = object ? At<void*>(g_base, TYPES_RVA + At<unsigned char>(object, O_TYPE) * 4) : nullptr;
        if (type && (At<unsigned char>(type, T_FLAGS) & IS_WEAPON)) all += (all.empty() ? "" : ", ") + std::string(WeaponName(object));
    }
    return all.empty() ? "nothing" : all;
}

static bool IsBrute(unsigned char* person) { return (At<unsigned char>(person, C_FLAGS) & IS_BRUTE) != 0; }

static void TellWeapon(void* human) // to shorten the list of people
{
    unsigned char* person = At<unsigned char*>(human, P_PERSON);
    Log("person %s: in hand %s, carries %s%s", TableName(human).c_str(), InHand(human), Carries(human).c_str(),
        person && IsBrute(person) ? ", a brute" : "");
}

// ---- For people_test.cpp ----

bool CanTestPeople()
{
    unsigned char* player = GetCurrentPlayer();
    unsigned vehicle[2];
    return player && Alive(player) && !GetCurrentVehicle(vehicle) && !Call<char>(MISSION_RVA);
}

const char* TestPerson(int index, const float (&at)[3], unsigned (&handle)[2])
{
    unsigned char* player = GetCurrentPlayer();
    if (!player || !Complete(PersonAt(index))) return "not complete";
    if (Call<int>(FOLLOWERS_RVA, (void*)player) >= MOST_FOLLOWERS) return "no room";
    void* body = CreatePerson(player, index, at);
    if (!body) return "not created";
    handle[0] = At<unsigned>(body, O_HANDLE);
    handle[1] = At<unsigned>(body, O_HANDLE + 4);
    if (!Join(player, body, true)) {
        RemovePerson(handle);
        return "cannot join";
    }
    g_guards.push_back({ { handle[0], handle[1] }, GetTickCount64(), true, nullptr }); // "Send everybody home" finds them
    return nullptr;
}

PersonFacts FactsOf(const unsigned (&handle)[2], int index)
{
    PersonFacts f = {};
    f.inHand = f.carries = "-";
    if (unsigned char* person = PersonAt(index)) {
        f.brute = IsBrute(person);
        f.woman = At<unsigned char>(person, C_WOMAN) != 0;
        f.team = At<unsigned char>(person, C_TEAM);
        void* rank = At<void*>(person, C_RANK);
        f.rank = rank ? At<unsigned char>(rank, R_LEVEL) : -1;
        void* definition = At<void*>(person, C_DEFINITION);
        const char* build = definition ? At<const char*>(definition, D_BUILD) : nullptr;
        f.build = build ? std::string(build, strnlen(build, 40)) : "-";
    }
    unsigned char* player = GetCurrentPlayer();
    void* body = ObjectFromHandle(handle);
    f.alive = Alive(body);
    if (!f.alive || !player) return f;
    f.follows = Follows(player, body);
    memcpy(f.at, &At<float>(body, O_POSITION), sizeof(f.at));
    f.inHand = InHand(body);
    f.carries = Carries(body);
    f.state[0] = At<unsigned char>(body, P_AI);
    f.state[1] = At<unsigned char>(body, P_AI + 1);
    f.state[2] = At<unsigned char>(body, P_AI_FLAG);
    f.body = At<unsigned char>(body, P_BODY_KIND);
    return f;
}

void RemovePerson(const unsigned (&handle)[2])
{
    for (size_t i = 0; i < g_guards.size(); ++i)
        if (g_guards[i].handle[0] == handle[0]) { g_guards.erase(g_guards.begin() + i); break; }
    unsigned char* player = GetCurrentPlayer();
    void* body = ObjectFromHandle(handle);
    if (!body) return;
    if (player && Follows(player, body)) Call<void>(LEAVE_RVA, body, 0);
    Release(body);
    body = ObjectFromHandle(handle);
    if (body) Call<void>(DELETE_RVA, body, 0, 0); // hundreds of them would stay around
}

void StartHomies(unsigned char* exeBase) { g_base = exeBase; }

void UpdateHomies(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player || coop) return;
    if (!g_loaded) Load();
    if (!g_loaded) return;
    for (int i = 0; i < (int)g_locked.size(); ++i)
        if (g_locked[i] && HomieAt(i)) At<int>(HomieAt(i), H_STATE) = STATE_NONE;
    // Another save, or gone for another reason.
    for (size_t i = 0; i < g_guards.size();)
        if (Alive(ObjectFromHandle(g_guards[i].handle))) ++i;
        else g_guards.erase(g_guards.begin() + i);
    for (Guard& g : g_guards)
        if (!g.told && GetTickCount64() - g.since > 3000) {
            g.told = true;
            TellWeapon(ObjectFromHandle(g.handle));
            g.held = Held(ObjectFromHandle(g.handle));
        } else if (g.told && DetailedLog() && Held(ObjectFromHandle(g.handle)) != g.held) { // does the game arm them in a fight?
            g.held = Held(ObjectFromHandle(g.handle));
            TellWeapon(ObjectFromHandle(g.handle));
        }
    static ULONGLONG last = 0;
    if (GetTickCount64() - last < 250) return;
    last = GetTickCount64();
    Party party = { Call<int>(FOLLOWERS_RVA, (void*)player), Limit(player), {} };
    for (void* body : Followers(player)) party.followers.push_back({ NameOf(body), At<unsigned>(body, O_HANDLE) });
    std::vector<bool> here;
    for (int i = 0; i < (int)g_homies.size(); ++i) here.push_back(HomieAt(i) && Follows(player, BodyOf(HomieAt(i))));
    std::lock_guard<std::mutex> guard(g_lock);
    g_party = party;
    for (int i = 0; i < (int)g_homies.size(); ++i) g_homies[i].here = here[i];
}
