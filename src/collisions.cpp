// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <string>
#include <vector>
#include "MinHook.h"
#include "collisions.h"
#include "protect.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// Both work out one pair (Havok's agents), the second while something fast is followed.
static const unsigned PAIR_RVA = 0x00D5F2F0 - BASE, FAST_PAIR_RVA = 0x00D5F910 - BASE;
static const unsigned P_FIRST = 0x10, P_SECOND = 0x14; // of the pair: the two collidables
static const unsigned C_SHAPE = 0x00, C_TRANSFORM = 0x08, S_TYPE = 0x0C, S_BOX = 0x1C; // the last: its virtual function
// Every rigid body of the physics, null where there is none.
static const unsigned BODIES_RVA = 0x04A195E0 - BASE;
static const int      MOST_BODIES = 5500;
static const unsigned B_WORLD = 0x08, B_COLLIDABLE = 0x10, B_QUALITY = 0x2A, B_LAYERS = 0x2C, B_PROPERTIES = 0x7C, B_PROPERTY_COUNT = 0x80,
                      B_MOTION = 0xE8, B_PLACE = 0x120, B_SPEED = 0x1B0;
static const int      DRIVEN = 4, NEVER_MOVES = 5; // motion; below 4 the physics moves it
static const int      OBJECT_HANDLE = 1;
static const unsigned O_KIND = 0x34;
static const int      SCENERY = 0x05, NOBODY = -1;
static const unsigned SET_MOTION_RVA = 0x00C23210 - BASE; // this = body, (motion, 1, 0)
static const unsigned SPAN = 1000;       // ms
// One piece of scenery is too much with this share of the time and this share of all pairs.
static const double   TOO_MUCH = 0.3, MOST = 0.5;
static const unsigned TELL_AGAIN = 30000; // ms

namespace {
struct Cost { long long time = 0, worst = 0; int calls = 0; };
typedef std::pair<void*, void*> Pair;      // collidables, may be gone by the time they are looked at
typedef std::map<Pair, Cost> Costs;
struct Thing { void* body; const void* owner; int kind; unsigned handle[2]; };
struct Fixed { int again = 0; ULONGLONG told = 0; };
}

static unsigned char* g_base = nullptr;
static std::atomic_flag g_lock = ATOMIC_FLAG_INIT; // the physics may use more than one thread
static Costs g_costs, g_last;              // now, and the last full second
static ULONGLONG g_lastSpan = 0;
static std::map<std::pair<unsigned, unsigned>, Fixed> g_fixed; // scenery by its handle
static void* g_originalPair = nullptr;
static void* g_originalFast = nullptr;

template <typename T> static T& At(const void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static long long Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double Ms(long long time)
{
    static LARGE_INTEGER second = {};
    if (!second.QuadPart) QueryPerformanceFrequency(&second);
    return time * 1000.0 / second.QuadPart;
}

typedef void (__cdecl* PairFn)(void*, void*, void*, void*, void*, void*);

static void Timed(PairFn original, void* pair, void* b, void* c, void* d, void* e, void* f)
{
    const Pair key(At<void*>(pair, P_FIRST), At<void*>(pair, P_SECOND)); // the pair may be gone afterwards
    const long long start = Now();
    original(pair, b, c, d, e, f);
    const long long took = Now() - start;
    while (g_lock.test_and_set(std::memory_order_acquire)) {}
    Cost& cost = g_costs[key];
    cost.time += took;
    if (took > cost.worst) cost.worst = took;
    ++cost.calls;
    g_lock.clear(std::memory_order_release);
}

// They take four and five arguments, the caller cleans up. What is too many is never looked at.
static void __cdecl PairDetour(void* a, void* b, void* c, void* d, void* e, void* f) { Timed((PairFn)g_originalPair, a, b, c, d, e, f); }
static void __cdecl FastDetour(void* a, void* b, void* c, void* d, void* e, void* f) { Timed((PairFn)g_originalFast, a, b, c, d, e, f); }

void StartCollisions(unsigned char* exeBase)
{
    g_base = exeBase;
    MH_STATUS s = MH_CreateHook(g_base + PAIR_RVA, (LPVOID)&PairDetour, &g_originalPair);
    if (s == MH_OK) s = MH_CreateHook(g_base + FAST_PAIR_RVA, (LPVOID)&FastDetour, &g_originalFast);
    if (s == MH_OK) s = MH_EnableHook(g_base + PAIR_RVA);
    if (s == MH_OK) s = MH_EnableHook(g_base + FAST_PAIR_RVA);
    Log("collision hooks: %s", MH_StatusToString(s));
}

// The bodies there are right now, by collidable.
static std::map<void*, Thing> Things()
{
    std::map<void*, Thing> things;
    for (int i = 0; i < MOST_BODIES; ++i) {
        void* body = At<void*>(g_base, BODIES_RVA + i * 4);
        if (!body || !At<void*>(body, B_WORLD)) continue;
        Thing thing = { body, nullptr, NOBODY, { 0, 0 } };
        const int* property = At<int*>(body, B_PROPERTIES);
        const int count = At<int>(body, B_PROPERTY_COUNT);
        for (int p = 0; property && p < count && p < 32; ++p, property += 4) {
            if (*property != OBJECT_HANDLE) continue;
            thing.handle[0] = (unsigned)property[2];
            thing.handle[1] = (unsigned)property[3];
            thing.owner = ObjectFromHandle(thing.handle);
            if (thing.owner) thing.kind = At<unsigned char>(thing.owner, O_KIND);
            break;
        }
        things[(char*)body + B_COLLIDABLE] = thing;
    }
    return things;
}

static bool IsLoose(const Thing& thing) { return thing.kind == SCENERY && At<unsigned char>(thing.body, B_MOTION) < DRIVEN; }

static void Fix(const Thing& thing)
{
    ((void (__thiscall*)(void*, int, int, int))(g_base + SET_MOTION_RVA))(thing.body, NEVER_MOVES, 1, 0);
}

// The one piece of scenery that takes most of the time, if there is one.
static void FindCulprit()
{
    std::map<void*, long long> each;
    long long all = 0;
    for (const auto& cost : g_last) { all += cost.second.time; each[cost.first.first] += cost.second.time; each[cost.first.second] += cost.second.time; }
    if (Ms(all) <= g_lastSpan * TOO_MUCH) return;
    for (const auto& thing : Things()) {
        const auto cost = each.find(thing.first);
        if (cost == each.end() || !IsLoose(thing.second) || Ms(cost->second) <= g_lastSpan * TOO_MUCH || cost->second <= all * MOST) continue;
        Fix(thing.second);
        const float* at = &At<float>(thing.second.body, B_PLACE);
        Log("scenery: %08X %08X at %.1f %.1f %.1f was loose and slowed the game down, fixed in its place. Its collisions took %.0f of %u ms, %.0f %% of all",
            thing.second.handle[0], thing.second.handle[1], at[0], at[1], at[2], Ms(cost->second), (unsigned)g_lastSpan, cost->second * 100.0 / all);
        g_fixed[{ thing.second.handle[0], thing.second.handle[1] }].told = GetTickCount64();
        return;
    }
}

// The game makes it loose again now and then. No need to measure it a second time.
static void KeepFixed()
{
    if (g_fixed.empty()) return;
    const ULONGLONG now = GetTickCount64();
    std::map<std::pair<unsigned, unsigned>, Fixed> still;
    for (const auto& thing : Things()) {
        const auto known = g_fixed.find({ thing.second.handle[0], thing.second.handle[1] });
        if (known == g_fixed.end() || thing.second.kind != SCENERY) continue;
        Fixed& fixed = known->second;
        if (IsLoose(thing.second)) { Fix(thing.second); ++fixed.again; }
        if (fixed.again && now - fixed.told > TELL_AGAIN) {
            Log("scenery: %08X %08X came loose again, fixed %d more times", known->first.first, known->first.second, fixed.again);
            fixed.again = 0;
            fixed.told = now;
        }
        still[known->first] = fixed;
    }
    for (const auto& fixed : g_fixed)
        if (!still.count(fixed.first)) Log("scenery: %08X %08X is gone, fixed %d more times", fixed.first.first, fixed.first.second, fixed.second.again);
    g_fixed.swap(still);
}

void UpdateCollisions(bool coop)
{
    static ULONGLONG start = 0;
    if (!g_base) return;
    if (!coop) KeepFixed();
    const ULONGLONG now = GetTickCount64();
    if (now - start < SPAN) return;
    g_lastSpan = now - start;
    start = now;
    g_last.clear();
    while (g_lock.test_and_set(std::memory_order_acquire)) {}
    g_last.swap(g_costs);
    g_lock.clear(std::memory_order_release);
    if (!coop) FindCulprit();
}

static std::string Describe(const std::map<void*, Thing>& things, void* collidable)
{
    const auto found = things.find(collidable);
    if (found == things.end()) return "gone or not a body";
    const Thing& thing = found->second;
    void* shape = At<void*>(collidable, C_SHAPE);
    void* transform = At<void*>(collidable, C_TRANSFORM);
    alignas(16) float box[8] = {};
    if (shape && transform) ((void (__thiscall*)(void*, void*, float, float*))At<void*>(At<void*>(shape, 0), S_BOX))(shape, transform, 0.0f, box);
    const float* at = &At<float>(thing.body, B_PLACE);
    const float* v = &At<float>(thing.body, B_SPEED);
    char text[260];
    snprintf(text, sizeof(text), "%02X %08X %08X motion %d quality %d layers %08X shape %d, %.1f x %.1f x %.1f m at %.1f %.1f %.1f, %.1f m/s",
             thing.kind & 0xFF, thing.handle[0], thing.handle[1], At<unsigned char>(thing.body, B_MOTION), At<signed char>(thing.body, B_QUALITY),
             At<unsigned>(thing.body, B_LAYERS), shape ? At<int>(shape, S_TYPE) : -1, box[4] - box[0], box[5] - box[1], box[6] - box[2],
             at[0], at[1], at[2], sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
    return text;
}

void TellCollisions()
{
    if (!g_base || g_last.empty()) return;
    long long all = 0;
    int calls = 0;
    std::vector<std::pair<Pair, Cost>> most(g_last.begin(), g_last.end());
    for (const auto& one : most) { all += one.second.time; calls += one.second.calls; }
    std::sort(most.begin(), most.end(), [](const std::pair<Pair, Cost>& a, const std::pair<Pair, Cost>& b) { return a.second.time > b.second.time; });
    Log("collisions: %d pairs, %d times, %.1f ms in %u ms", (int)most.size(), calls, Ms(all), (unsigned)g_lastSpan);
    const std::map<void*, Thing> things = Things();
    std::map<const void*, bool> told;
    for (size_t i = 0; i < most.size() && i < 8; ++i) {
        const Cost& cost = most[i].second;
        if (i >= 3 && cost.time * 50 < all) break;
        Log("collisions: %.1f ms, %d times, longest %.1f: %s | %s", Ms(cost.time), cost.calls, Ms(cost.worst),
            Describe(things, most[i].first.first).c_str(), Describe(things, most[i].first.second).c_str());
        for (void* side : { most[i].first.first, most[i].first.second }) { // who that is
            const auto found = things.find(side);
            if (found == things.end() || !found->second.owner || At<unsigned char>(found->second.body, B_MOTION) == NEVER_MOVES || told.size() >= 3) continue;
            if (told[found->second.owner]) continue;
            told[found->second.owner] = true;
            std::string text;
            char one[12];
            for (unsigned offset = 0; offset < 0xC0; offset += 4) {
                snprintf(one, sizeof(one), " %08X", At<unsigned>(found->second.owner, offset));
                text += one;
            }
            Log("collisions: object %02X %08X:%s", found->second.kind & 0xFF, found->second.handle[0], text.c_str());
        }
    }
}
