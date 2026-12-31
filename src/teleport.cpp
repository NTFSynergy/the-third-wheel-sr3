// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <math.h>
#include <mutex>
#include <string.h>
#include "cheats.h"
#include "teleport.h"
#include "vehicles.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// What missions use for the player: waits until the place is loaded, then puts the
// player there, in the vehicle if there is one.
static const unsigned TELEPORT_RVA = 0x009E1740 - BASE;
static const unsigned WAYPOINT_RVA = 0x01302000 - BASE; // state of the player's map waypoint
static const unsigned W_ROUTE = 0xA70, W_PLACED = 0xA91, W_POSITION = 0xA84;
// The route is a ring of pieces: next, previous, ?, road. So the last is before the first.
static const unsigned R_PREVIOUS = 0x04, R_ROAD = 0x0C;
static const unsigned CLOSEST_RVA = 0x00A1DD40 - BASE; // point of a road closest to a position
static const unsigned O_POSITION = 0x40, O_MATRIX = 0x4C; // any game object
static const unsigned P_HEALTH = 0x1CB8;

typedef void (__cdecl *TeleportFn)(void* player, const Position* to, const float* matrix,
                                   int, int, int leaveVehicle, int, int, int, int);
// Both positions are SSE vectors. The result comes back in the FPU, so it has to be declared.
typedef float (__cdecl *ClosestFn)(void* road, const float* from, float* result);

template <class T> static T& At(unsigned char* p, unsigned offset) { return *(T*)(p + offset); }

static std::mutex g_lock; // guards these
static Position g_here = {}, g_last = {}, g_target = {};
static bool g_hasHere = false, g_hasLast = false, g_requested = false;
static std::atomic<bool> g_waypoint(false), g_waypointRequested(false);

bool ReadPosition(Position& p)
{
    std::lock_guard<std::mutex> guard(g_lock);
    p = g_here;
    return g_hasHere;
}

bool ReadLastPosition(Position& p)
{
    std::lock_guard<std::mutex> guard(g_lock);
    p = g_last;
    return g_hasLast;
}

void RequestTeleport(const Position& to)
{
    std::lock_guard<std::mutex> guard(g_lock);
    g_target = to;
    g_requested = true;
}

bool HasWaypoint() { return g_waypoint; }
void RequestWaypointTeleport() { g_waypointRequested = true; }

static float Distance(const Position& a, const Position& b)
{
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

// The teleport on its way. Tick thread only.
static enum { IDLE, MOVING, ARRIVED } g_stage = IDLE;
static Position  g_to = {};
static unsigned  g_vehicle[2] = {};
static ULONGLONG g_at = 0; // since when in this stage
static std::atomic<ULONGLONG> g_newUntil(0);
static ULONGLONG g_begun = 0;
static std::atomic<bool> g_busy(false);

bool TeleportBusy() { return g_busy; }

bool JustTeleported() { return GetTickCount64() < g_newUntil; }

static void Begin(unsigned char* exeBase, unsigned char* player, const Position& from, const Position& to)
{
    if (At<float>(player, P_HEALTH) <= 0.0f) return;
    if (!GetCurrentVehicle(g_vehicle)) g_vehicle[0] = g_vehicle[1] = 0;
    Log("teleport: %.1f %.1f %.1f -> %.1f %.1f %.1f%s", from.x, from.y, from.z, to.x, to.y, to.z,
        g_vehicle[0] || g_vehicle[1] ? ", with vehicle" : "");
    float matrix[9];
    memcpy(matrix, player + O_MATRIX, sizeof(matrix));
    g_to = to;
    ((TeleportFn)(exeBase + TELEPORT_RVA))(player, &g_to, matrix, 1, 1, 0, 0, 1, 1, 0);
    g_stage = MOVING;
    g_at = g_begun = GetTickCount64();
    std::lock_guard<std::mutex> guard(g_lock);
    g_last = from;
    g_hasLast = true;
}

// The map does not keep the height of the waypoint, but roads have one.
static bool RouteEnd(unsigned char* exeBase, Position& to)
{
    unsigned char* w = exeBase + WAYPOINT_RVA;
    unsigned char* first = At<unsigned char*>(w, W_ROUTE);
    unsigned char* last = first ? At<unsigned char*>(first, R_PREVIOUS) : nullptr;
    void* road = last ? At<void*>(last, R_ROAD) : nullptr;
    if (!road) return false;
    const Position p = At<Position>(w, W_POSITION);
    alignas(16) float from[4] = { p.x, p.y, p.z, p.z }, result[4] = {};
    for (int i = 0; i < 2; ++i) { // the second time from about the right height
        ((ClosestFn)(exeBase + CLOSEST_RVA))(road, from, result);
        from[1] = result[1];
    }
    for (float n : { result[0], result[1], result[2] })
        if (!(n > -20000.0f && n < 20000.0f)) return false;
    Log("waypoint: %.1f %.1f %.1f, road at %.1f %.1f %.1f", p.x, p.y, p.z, result[0], result[1], result[2]);
    to.x = result[0];
    to.y = result[1] + 1.0f;
    to.z = result[2];
    return true;
}

static void LogWaypoint(unsigned char* exeBase, const Position& here)
{
    static Position known = {};
    unsigned char* w = exeBase + WAYPOINT_RVA;
    if (!At<unsigned>(w, W_ROUTE) && !w[W_PLACED]) return;
    const Position p = At<Position>(w, W_POSITION);
    if (memcmp(&p, &known, sizeof(p)) == 0) return;
    known = p;
    Log("waypoint: %.1f %.1f %.1f, player at %.1f %.1f %.1f", p.x, p.y, p.z, here.x, here.y, here.z);
}

void UpdateTeleport(unsigned char* exeBase, bool coop)
{
    static const ULONGLONG SETTLE = 1500, GIVE_UP = 30000, SHORTEST = 3000; // ms
    unsigned char* player = GetCurrentPlayer();
    const Position here = player ? At<Position>(player, O_POSITION) : Position();
    Position to;
    bool requested;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_hasHere = player != nullptr;
        g_here = here;
        requested = g_requested;
        g_requested = false;
        to = g_target;
        if (!player) g_hasLast = false; // another save, perhaps
    }
    const bool toWaypoint = g_waypointRequested.exchange(false);
    g_waypoint = player && !coop && At<unsigned>(exeBase + WAYPOINT_RVA, W_ROUTE) != 0;
    if (!player || coop) { g_stage = IDLE; g_newUntil = 0; g_busy = false; return; }
    LogWaypoint(exeBase, here);
    if (toWaypoint && g_stage == IDLE && RouteEnd(exeBase, to)) requested = true;

    const ULONGLONG now = GetTickCount64();
    if (g_stage == MOVING && Distance(here, g_to) < 15.0f) {
        g_stage = ARRIVED;
        g_at = now;
        g_newUntil = now + 15000;
    } else if (g_stage == MOVING && now - g_at > GIVE_UP) {
        Log("teleport: did not arrive");
        g_stage = IDLE;
    } else if (g_stage == ARRIVED && now - g_at > SETTLE) {
        Log("teleport: arrived at %.1f %.1f %.1f", here.x, here.y, here.z);
        unsigned now[2] = {};
        const bool inside = GetCurrentVehicle(now) && memcmp(now, g_vehicle, sizeof(now)) == 0;
        if ((g_vehicle[0] || g_vehicle[1]) && !inside && !MoveVehicleHere(g_vehicle, 6.0f))
            Log("teleport: the vehicle is gone");
        g_stage = IDLE;
    }
    if (requested && g_stage == IDLE) Begin(exeBase, player, here, to);
    // The menu says "Wait" at least this long.
    g_busy = g_stage != IDLE || (g_begun && GetTickCount64() - g_begun < SHORTEST);
}
