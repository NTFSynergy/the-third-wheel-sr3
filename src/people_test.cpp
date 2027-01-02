// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "homies.h"
#include "people_test.h"
#include "cheats.h"
#include "settings.h"

void Log(const char* fmt, ...); // main.cpp

namespace {

const float AWAY = 12.0f;        // so far from the player they appear
const float COMES = 3.0f;        // who follows gets at least so much closer
const float MOVED = 3.0f;        // the player has to stay where he is
const ULONGLONG ARMED = 4000;    // by then the game has given them their weapons
const ULONGLONG LONGEST = 15000;
const ULONGLONG APART = 400;     // between two of them
const int TRIES = 2;             // somebody may just have been in the way
const float PI = 3.14159265f;

struct Place { unsigned handle[2]; int who; ULONGLONG since; float start, closest; };
Place g_places[MOST_FOLLOWERS];  // who = -1: free

struct Entry { std::string name; int open, tries; bool done; }; // open: begun and never finished, by the file
std::vector<Entry> g_all;        // index as in ReadPeople(); an empty name cannot be created

bool g_on = false;
float g_at[3];                   // where the player stands
ULONGLONG g_still = 0, g_next = 0, g_last = 0;
PeopleTest g_shown = {};         // behind g_lock
std::mutex g_lock;
std::string g_stay, g_unarmed;

FILE* Open(const char* mode)
{
    char path[MAX_PATH];
    return SettingsPath(path, ".people2.tsv") ? fopen(path, mode) : NULL;
}

// At once, so that it is there after a crash.
void Write(const std::string& line)
{
    FILE* f = Open("ab");
    if (!f) return;
    fputs((line + "\r\n").c_str(), f);
    fclose(f);
}

void Show()
{
    std::lock_guard<std::mutex> guard(g_lock);
    g_shown.running = g_on;
    g_shown.done = g_shown.total = 0;
    for (const Entry& e : g_all) if (!e.name.empty()) { ++g_shown.total; g_shown.done += e.done; }
}

void Count(const std::string& name, bool stays, bool unarmed)
{
    if (stays) g_stay += " " + name;
    if (unarmed) g_unarmed += " " + name;
    std::lock_guard<std::mutex> guard(g_lock);
    g_shown.stay += stays;
    g_shown.unarmed += unarmed;
}

std::vector<std::string> Columns(const std::string& line)
{
    std::vector<std::string> all(1);
    for (const char c : line) if (c == '\t') all.emplace_back(); else if (c != '\r' && c != '\n') all.back() += c;
    return all;
}

void Load()
{
    g_all.clear();
    g_stay.clear();
    g_unarmed.clear();
    { std::lock_guard<std::mutex> guard(g_lock); g_shown = {}; }
    std::map<std::string, int> known;
    for (const std::string& name : ReadPeople()) {
        if (!name.empty() && known.count(name)) { g_all.push_back({}); continue; } // twice in the table
        if (!name.empty()) known[name] = (int)g_all.size();
        g_all.push_back({ name, 0, 0, false });
    }
    FILE* f = Open("rb");
    if (!f) {
        Write("name\tresult\tkind\tbuild\tsex\tteam\trank\tstart\tclosest\tin hand\tcarries\tstate");
        return;
    }
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        const std::vector<std::string> c = Columns(line);
        const auto at = known.find(c[0]);
        if (at == known.end() || c.size() < 2) continue;
        Entry& e = g_all[at->second];
        if (c[1] == "begun") ++e.open;
        else if (c[1] == "again") --e.open;
        else if (!e.done) { e.done = true; Count(e.name, c[1] != "follows", c.size() > 10 && c[10] == "nothing"); }
    }
    fclose(f);
}

void Finish(int who, const std::string& result, const PersonFacts& p, float start, float closest)
{
    Entry& e = g_all[who];
    char text[512];
    snprintf(text, sizeof(text), "%s\t%s\t%s\t%s\t%s\t%d\t%d\t%.1f\t%.1f\t%s\t%s\t%02X %02X %02X %02X", e.name.c_str(), result.c_str(),
             p.brute ? "brute" : "human", p.build.c_str(), p.woman ? "F" : "M", p.team, p.rank, start, closest,
             p.inHand.c_str(), p.carries.c_str(), p.state[0], p.state[1], p.state[2], p.body);
    Write(text);
    Log("people test: %s", text);
    e.done = true;
    Count(e.name, result != "follows", p.carries == "nothing");
}

void Again(int who)
{
    Write(g_all[who].name + "\tagain");
}

void Clear(Place& place, bool counts)
{
    if (place.who < 0) return;
    RemovePerson(place.handle);
    Again(place.who);
    if (!counts) --g_all[place.who].tries;
    place.who = -1;
}

int Busy()
{
    int n = 0;
    for (const Place& p : g_places) n += p.who >= 0;
    return n;
}

float DistanceTo(const float* a, const float* b)
{
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}

void Look(Place& place, const float* here)
{
    const PersonFacts p = FactsOf(place.handle, place.who);
    const ULONGLONG age = GetTickCount64() - place.since;
    std::string result;
    if (!p.alive) result = "gone";
    else {
        const float now = DistanceTo(p.at, here);
        if (now < place.closest) place.closest = now;
        const bool comes = place.closest < place.start - COMES;
        if (comes && p.follows && age >= ARMED) result = "follows";
        else if (age >= LONGEST) result = p.follows ? "stays" : "left the party";
    }
    if (result.empty()) return;
    if (result != "follows" && g_all[place.who].tries < TRIES) { Clear(place, true); return; }
    Finish(place.who, result, p, place.start, place.closest);
    RemovePerson(place.handle);
    place.who = -1;
}

// After a crash those who were there come one by one. Then those who did not follow without a weapon.
int Next()
{
    for (const int turn : { 0, 1, 2 })
        for (int i = 0; i < (int)g_all.size(); ++i) {
            const Entry& e = g_all[i];
            if (e.name.empty() || e.done || (e.open > 0 ? 0 : DidNotFollow(e.name.c_str()) ? 1 : 2) != turn) continue;
            bool here = false;
            for (const Place& p : g_places) here = here || p.who == i;
            if (!here) return i;
        }
    return -1;
}

void Begin(const unsigned char* player, int who)
{
    int free = 0;
    while (free < MOST_FOLLOWERS && g_places[free].who >= 0) ++free;
    if (free == MOST_FOLLOWERS) return;
    Entry& e = g_all[who];
    if (e.open >= 2) { Finish(who, "game ended twice", FactsOf({ 0, 0 }, who), 0.0f, 0.0f); return; }
    Write(e.name + "\tbegun");
    ++e.tries;
    // In an arc in front of the player. The second time somewhere else.
    const int step = (free + e.tries - 1) % MOST_FOLLOWERS;
    const float angle = (step - (MOST_FOLLOWERS - 1) / 2.0f) * 25.0f * PI / 180.0f;
    const float* m = (const float*)(player + 0x4C); // right, up, forward
    float to[3];
    for (int i = 0; i < 3; ++i) to[i] = g_at[i] + (m[i] * sinf(angle) + m[6 + i] * cosf(angle)) * AWAY;
    to[1] = g_at[1] + 0.3f;
    Place place = { { 0, 0 }, who, GetTickCount64(), AWAY, AWAY };
    const char* failed = TestPerson(who, to, place.handle);
    if (!failed) { g_places[free] = place; return; }
    const bool room = strcmp(failed, "no room") != 0;
    if (!room) --e.tries;
    if (!room || e.tries < TRIES) { Again(who); return; }
    Finish(who, failed, FactsOf({ 0, 0 }, who), 0.0f, 0.0f);
}

void Tell(const char* what, const std::string& names)
{
    for (size_t at = 0; at < names.size(); at += 400) Log("people test: %s:%s", what, names.substr(at, 400).c_str());
}

} // namespace

PeopleTest ReadPeopleTest() { std::lock_guard<std::mutex> guard(g_lock); return g_shown; }

void RunPeopleTest(bool on)
{
    if (on == g_on || (on && (!DetailedLog() || ReadPeople().empty()))) return;
    if (on) {
        SendAllHome();
        for (Place& p : g_places) p.who = -1;
        Load();
        g_still = 0;
        g_at[0] = g_at[1] = g_at[2] = 1e9f;
    } else {
        for (Place& p : g_places) Clear(p, false);
    }
    g_on = on;
    Show();
    const PeopleTest now = ReadPeopleTest();
    Log("people test: %s, %d of %d done", on ? "on" : "off", now.done, now.total);
    if (!on) { Tell("does not follow", g_stay); Tell("carries nothing", g_unarmed); }
}

void UpdatePeopleTest(bool coop)
{
    const unsigned char* player = GetCurrentPlayer();
    if (!g_on || !player) return;
    if (coop) { RunPeopleTest(false); return; }
    const ULONGLONG now = GetTickCount64();
    const float* here = (const float*)(player + 0x40);
    const bool gap = now - g_last > 1000; // the game was paused
    g_last = now;
    if (gap || DistanceTo(here, g_at) > MOVED) { // also after a load
        for (Place& p : g_places) Clear(p, false);
        memcpy(g_at, here, sizeof(g_at));
        g_still = now;
        return;
    }
    if (now - g_still < 2000 || !CanTestPeople()) return;
    bool alone = false;
    for (Place& p : g_places) {
        if (p.who >= 0) Look(p, here);
        alone = alone || (p.who >= 0 && g_all[p.who].open > 0);
    }
    if (now < g_next) return;
    g_next = now + APART;
    const int who = Next();
    if (who < 0) {
        if (!Busy()) { Log("people test: everybody done"); RunPeopleTest(false); }
    } else if (Busy() == 0 || (!alone && g_all[who].open <= 0)) {
        Begin(player, who);
    }
    Show();
}
