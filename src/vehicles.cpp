// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <math.h>
#include <string.h>
#include "MinHook.h"
#include "cheats.h"
#include "vehicles.h"

void Log(const char* fmt, ...); // main.cpp

// Names of game functions in comments are ours, not the developers'.
static const unsigned BASE = 0x00400000;
static const unsigned DROP_RVA        = 0x012F8398 - BASE; // state of the vehicle cheat
static const unsigned FINISH_RVA      = 0x006FA150 - BASE; // stores the vehicle, then deletes it
static const unsigned FIND_RVA        = 0x004DBC90 - BASE; // vehicle from handle, or null
static const unsigned TELEPORT_RVA    = 0x00A866A0 - BASE;
static const unsigned SET_HIDDEN_RVA  = 0x00A86930 - BASE; // as Lua vehicle_show / vehicle_hide
static const unsigned SET_MARK_RVA    = 0x00852800 - BASE; // object bit set while loading
static const unsigned RELEASE_RVA     = 0x00BBA530 - BASE; // drops the cheat's asset request
static const unsigned NULL_HANDLE_RVA = 0x011414D8 - BASE;

// Cheat state: +0 stage (0 idle, 1 requested, 2 loading), +4 vehicle type,
// +8 vehicle handle, +0x10 asset request.
static const unsigned D_STAGE = 0x00, D_TYPE = 0x04, D_HANDLE = 0x08, D_REQUEST = 0x10;

// Any game object: position at +0x40, then right, up and forward vectors.
static const unsigned O_POSITION = 0x40, O_MATRIX = 0x4C, O_FORWARD = 0x64;

static const unsigned V_ENABLE_PHYSICS = 0x78; // vehicle vtable: (enable, activate)

typedef unsigned char* (__cdecl *FindFn)(unsigned lo, unsigned hi, int);
typedef void (__cdecl *TeleportFn)(void* vehicle, float x, float y, float z,
                                   const float* matrix, int, int);
typedef void (__cdecl *SetHiddenFn)(unsigned lo, unsigned hi, int hidden, int);
typedef void (__cdecl *SetMarkFn)(void* object, int on);
typedef void (__cdecl *ReleaseFn)(void* request);
typedef void (__thiscall *EnablePhysicsFn)(void* vehicle, int enable, int activate);

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static float g_distance = 0.0f; // for the vehicle being built; 0 = garage

static bool PlaceInFront(unsigned char* drop)
{
    unsigned char* player = GetCurrentPlayer();
    const unsigned lo = At<unsigned>(drop, D_HANDLE), hi = At<unsigned>(drop, D_HANDLE + 4);
    unsigned char* vehicle = (lo || hi) ? ((FindFn)(g_base + FIND_RVA))(lo, hi, 0) : nullptr;
    if (!player || !vehicle) return false;

    const float fx = At<float>(player, O_FORWARD), fz = At<float>(player, O_FORWARD + 8);
    const float length = sqrtf(fx * fx + fz * fz);
    if (!(length > 0.1f)) return false;
    const float x = At<float>(player, O_POSITION) + fx / length * g_distance;
    const float y = At<float>(player, O_POSITION + 4) + 1.0f; // let it drop onto the ground
    const float z = At<float>(player, O_POSITION + 8) + fz / length * g_distance;
    float matrix[9];
    memcpy(matrix, player + O_MATRIX, sizeof(matrix));

    Log("vehicle: placing %p at %.1f %.1f %.1f", vehicle, x, y, z);
    ((TeleportFn)(g_base + TELEPORT_RVA))(vehicle, x, y, z, matrix, 1, 0);
    // Undo what cheat_vehicle_build did to keep it out of sight while loading.
    ((SetHiddenFn)(g_base + SET_HIDDEN_RVA))(lo, hi, 0, 0);
    ((SetMarkFn)(g_base + SET_MARK_RVA))(vehicle, 0);
    unsigned char* vtable = (unsigned char*)(size_t)At<unsigned>(vehicle, 0);
    ((EnablePhysicsFn)(size_t)At<unsigned>(vtable, V_ENABLE_PHYSICS))(vehicle, 1, 1);

    // The same clean-up the original does, without deleting the vehicle.
    At<int>(drop, D_STAGE) = 0;
    At<int>(drop, D_TYPE) = -1;
    memcpy(drop + D_HANDLE, g_base + NULL_HANDLE_RVA, 8);
    ((ReleaseFn)(g_base + RELEASE_RVA))(drop + D_REQUEST);
    Log("vehicle: placed");
    return true;
}

// cheat_vehicle_store: thiscall without stack arguments, so fastcall with one matches.
typedef void (__fastcall *FinishFn)(unsigned char* drop);
static FinishFn g_originalFinish = nullptr;

static void __fastcall FinishDetour(unsigned char* drop)
{
    const bool placed = g_distance > 0.0f && PlaceInFront(drop);
    if (g_distance > 0.0f && !placed) Log("vehicle: could not place it, using the garage");
    g_distance = 0.0f;
    if (!placed) g_originalFinish(drop);
}

bool PrepareVehicleCheat(float distance)
{
    if (!g_base || At<int>(g_base + DROP_RVA, D_STAGE) != 0) return false;
    // Without the hook the game's own garage route still works.
    g_distance = g_originalFinish && distance >= 3.0f && distance <= 50.0f ? distance : 0.0f;
    return true;
}

void UpdateVehicleCheat()
{
    // Idle again without reaching the hook: the game failed to build it.
    if (g_distance > 0.0f && At<int>(g_base + DROP_RVA, D_STAGE) == 0) {
        Log("vehicle: the game could not create it");
        g_distance = 0.0f;
    }
}

void StartVehicleHook(unsigned char* exeBase)
{
    g_base = exeBase;
    void* target = exeBase + FINISH_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&FinishDetour, (void**)&g_originalFinish);
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s != MH_OK) g_originalFinish = nullptr;
    Log("vehicle hook: %s", MH_StatusToString(s));
}
