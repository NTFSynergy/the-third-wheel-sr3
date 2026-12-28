// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <intrin.h>
#include <atomic>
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
static const unsigned SIMULATE_RVA    = 0x00A857D0 - BASE; // one step of one vehicle, holds it to its top speed
static const unsigned REPAIR_RVA      = 0x00A9E9F0 - BASE; // as the cheat Fixer Up
static const unsigned DAMAGE_PART_RVA = 0x00A8EF20 - BASE; // damages one part of a vehicle
static const unsigned SHATTER_RVA     = 0x00A8BF00 - BASE; // breaks one window at once, bullets go straight here
// Returns into the code that takes a part off, such as a door. Its window has to go too.
static const unsigned PART_OFF_RVA = 0x00A87BA4 - BASE, PART_OFF_2_RVA = 0x00A8DE7E - BASE;
static const unsigned SET_POWER_RVA   = 0x00ABAC20 - BASE; // as Lua vehicle_set_torque_multiplier

// Cheat state: +0 stage (0 idle, 1 requested, 2 loading), +4 vehicle type,
// +8 vehicle handle, +0x10 asset request.
static const unsigned D_STAGE = 0x00, D_TYPE = 0x04, D_HANDLE = 0x08, D_REQUEST = 0x10;

// Any game object: position at +0x40, then right, up and forward vectors.
static const unsigned O_POSITION = 0x40, O_MATRIX = 0x4C, O_FORWARD = 0x64;

static const unsigned P_VEHICLE = 0x16C0, P_VEHICLE_2 = 0x16D8; // handles in the player; second first

// Vehicle fields, from the Lua functions vehicle_set_bulletproof_glass and so on.
static const unsigned CAR_BITS_GLASS = 0x1D7A, BIT_GLASS = 0x10; // on its own only less damage
static const unsigned PART_BITS = 0xF0, PART_IS_GLASS = 0x40;
static const unsigned CAR_BITS_FLIP  = 0x1D7D, BIT_NO_FLIP = 0x08;
static const unsigned CAR_BITS_TYRES = 0x1D7B, BIT_NEVER_FLAT = 0x01;
// Wheels: pointer to a list with the count at +0x20 and the wheels from +0x24.
static const unsigned CAR_WHEELS = 0x7FC, WHEELS_COUNT = 0x20, WHEELS_FIRST = 0x24;
static const unsigned WHEEL_BITS = 0xF0, BIT_FLAT = 0x01000000;
static const unsigned CAR_LOADED = 0xBD0; // 1 = complete
static const unsigned CAR_MAX_HEALTH = 0x155C, CAR_HEALTH = 0x1564; // int
static const unsigned CAR_BITS_CHEAT = 0x1D7E, BIT_NO_DAMAGE = 0x08; // the game's Vehicle No Damage

// The vehicle's type, shared by all of the same kind, with its top speeds.
static const unsigned CAR_TYPE = 0xBF4, TYPE_TOP_SPEED = 0x878, TYPE_TOP_SPEED_NITRO = 0x87C;

static const unsigned V_ENABLE_PHYSICS = 0x78; // vehicle vtable: (enable, activate)

typedef unsigned char* (__cdecl *FindFn)(unsigned lo, unsigned hi, int);
typedef void (__cdecl *TeleportFn)(void* vehicle, float x, float y, float z,
                                   const float* matrix, int, int);
typedef void (__cdecl *SetPowerFn)(void* vehicle, float multiplier);
typedef void (__cdecl *RepairFn)(void* vehicle, float share, int, int, int);
typedef void (__cdecl *SetHiddenFn)(unsigned lo, unsigned hi, int hidden, int);
typedef void (__cdecl *SetMarkFn)(void* object, int on);
typedef void (__cdecl *ReleaseFn)(void* request);
typedef void (__thiscall *EnablePhysicsFn)(void* vehicle, int enable, int activate);

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static float g_distance = 0.0f; // for the vehicle being built; 0 = garage

static unsigned char* Find(const unsigned* handle)
{
    if (!handle[0] && !handle[1]) return nullptr;
    return ((FindFn)(g_base + FIND_RVA))(handle[0], handle[1], 0);
}

static bool MoveInFront(unsigned char* vehicle, float distance)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player || !vehicle) return false;
    const float fx = At<float>(player, O_FORWARD), fz = At<float>(player, O_FORWARD + 8);
    const float length = sqrtf(fx * fx + fz * fz);
    if (!(length > 0.1f)) return false;
    const float x = At<float>(player, O_POSITION) + fx / length * distance;
    const float y = At<float>(player, O_POSITION + 4) + 1.0f; // let it drop onto the ground
    const float z = At<float>(player, O_POSITION + 8) + fz / length * distance;
    float matrix[9];
    memcpy(matrix, player + O_MATRIX, sizeof(matrix));
    Log("vehicle: placing %p at %.1f %.1f %.1f", vehicle, x, y, z);
    ((TeleportFn)(g_base + TELEPORT_RVA))(vehicle, x, y, z, matrix, 1, 0);
    return true;
}

static bool PlaceInFront(unsigned char* drop)
{
    const unsigned lo = At<unsigned>(drop, D_HANDLE), hi = At<unsigned>(drop, D_HANDLE + 4);
    unsigned char* vehicle = Find(&At<unsigned>(drop, D_HANDLE));
    if (!MoveInFront(vehicle, g_distance)) return false;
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

bool GetCurrentVehicle(unsigned (&handle)[2])
{
    unsigned char* player = GetCurrentPlayer();
    if (!player) return false;
    memcpy(handle, player + P_VEHICLE_2, 8);
    if (!handle[0] && !handle[1]) memcpy(handle, player + P_VEHICLE, 8);
    return handle[0] || handle[1];
}

bool MoveVehicleHere(const unsigned (&handle)[2], float distance)
{
    return MoveInFront(Find(handle), distance);
}

// ---- The vehicle the player is in ----

static float    g_want[(int)VehicleSetting::Count] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f };
static unsigned g_car[2] = {};      // the one that was changed
static std::atomic<void*> g_carObject(nullptr);
static bool     g_glassSet, g_flipSet, g_tyresSet; // by us, so undone by us
static bool     g_powerChanged = false;

static void HoldBit(unsigned char& bits, unsigned bit, bool on, bool& ours)
{
    if (on && !(bits & bit)) { bits |= (unsigned char)bit; ours = true; }
    if (!on && ours) { bits &= (unsigned char)~bit; ours = false; }
}

static bool HasFlatTyre(unsigned char* car)
{
    unsigned char* wheels = At<unsigned char*>(car, CAR_WHEELS);
    if (car[CAR_LOADED] != 1 || !wheels) return false;
    const unsigned count = At<unsigned>(wheels, WHEELS_COUNT);
    for (unsigned i = 0; i < count && i < 40; ++i) {
        unsigned char* wheel = At<unsigned char*>(wheels, WHEELS_FIRST + i * 4);
        if (wheel && (At<unsigned>(wheel, WHEEL_BITS) & BIT_FLAT)) return true;
    }
    return false;
}

static void ApplyToCar(unsigned char* car, bool on)
{
    const auto wants = [on](VehicleSetting s) { return on && g_want[(int)s] != 0.0f; };
    HoldBit(car[CAR_BITS_GLASS], BIT_GLASS, wants(VehicleSetting::BulletproofGlass), g_glassSet);
    HoldBit(car[CAR_BITS_FLIP], BIT_NO_FLIP, wants(VehicleSetting::NoFlipping), g_flipSet);
    HoldBit(car[CAR_BITS_TYRES], BIT_NEVER_FLAT, wants(VehicleSetting::StrongTyres), g_tyresSet);
    // Those that were flat already. The game only repairs whole vehicles.
    static ULONGLONG nextRepair = 0;
    if (wants(VehicleSetting::StrongTyres) && GetTickCount64() >= nextRepair && HasFlatTyre(car)) {
        Log("vehicle: flat tyre, repairing");
        ((RepairFn)(g_base + REPAIR_RVA))(car, 1.0f, -1, 1, 1);
        nextRepair = GetTickCount64() + 3000;
    }
    // Not every tick. The game skips it while the vehicle is still loading.
    static ULONGLONG next = 0;
    const float power = on ? g_want[(int)VehicleSetting::EnginePower] : 1.0f;
    if ((power != 1.0f && GetTickCount64() >= next) || (power == 1.0f && g_powerChanged)) {
        ((SetPowerFn)(g_base + SET_POWER_RVA))(car, power);
        g_powerChanged = power != 1.0f;
        next = GetTickCount64() + 500;
    }
}

void SetVehicle(VehicleSetting which, float value)
{
    static const char* const NAMES[] = { "bulletproof glass", "no flipping", "strong tyres", "engine power", "top speed" };
    if (which >= VehicleSetting::Count || !(value >= 0.0f && value <= 10.0f)) return;
    g_want[(int)which] = value;
    Log("vehicle, %s: %.1f", NAMES[(int)which], value);
}

void UpdateVehicle(bool coop)
{
    if (!g_base) return;
    unsigned now[2] = {};
    if (coop || !GetCurrentVehicle(now)) now[0] = now[1] = 0;
    if (memcmp(now, g_car, sizeof(now)) != 0) {
        if (unsigned char* old = Find(g_car)) ApplyToCar(old, false);
        g_car[0] = g_car[1] = 0;
        g_carObject = nullptr;
        g_powerChanged = g_glassSet = g_flipSet = g_tyresSet = false;
        unsigned char* car = Find(now);
        if (!car) return;
        memcpy(g_car, now, sizeof(now));
    }
    unsigned char* car = Find(g_car);
    g_carObject = car;
    if (car) ApplyToCar(car, true);
}

typedef void (__cdecl *SimulateFn)(unsigned char* car, float step);
static SimulateFn g_originalSimulate = nullptr;

// Raises the limits only while the player's own vehicle is being moved, because other
// vehicles of the same kind share them.
static void __cdecl SimulateDetour(unsigned char* car, float step)
{
    const float factor = g_want[(int)VehicleSetting::TopSpeed];
    unsigned char* type = car && car == g_carObject && factor != 1.0f
        ? At<unsigned char*>(car, CAR_TYPE) : nullptr;
    if (!type) { g_originalSimulate(car, step); return; }
    float& top = At<float>(type, TYPE_TOP_SPEED);
    float& nitro = At<float>(type, TYPE_TOP_SPEED_NITRO);
    const float topWas = top, nitroWas = nitro;
    static void* logged = nullptr;
    if (logged != type) Log("top speed: %.1f, with nitro %.1f, x%.2f", topWas, nitroWas, factor);
    logged = type;
    top = topWas * factor;
    nitro = nitroWas * factor;
    g_originalSimulate(car, step);
    top = topWas;
    nitro = nitroWas;
}

// thiscall with eight arguments on the stack, so fastcall with an unused second one matches.
// Returns whether the part was damaged.
typedef unsigned (__fastcall *DamagePartFn)(void* part, void*, void* car, void*, void*, int, int, void*, void*, void*);
static DamagePartFn g_originalDamagePart = nullptr;

// Bullets break glass without damaging it first, and nothing gets damaged at all while
// Vehicle No Damage is on, so both ways have to be closed.
static bool KeepsGlass(void* car)
{
    return car && car == g_carObject && g_want[(int)VehicleSetting::BulletproofGlass] != 0.0f;
}

typedef void (__cdecl *ShatterFn)(void* part, void* car, void* position, void* direction, int quiet);
static ShatterFn g_originalShatter = nullptr;

static void __cdecl ShatterDetour(void* part, void* car, void* position, void* direction, int quiet)
{
    const unsigned from = (unsigned)((unsigned char*)_ReturnAddress() - g_base);
    if (KeepsGlass(car) && from != PART_OFF_RVA && from != PART_OFF_2_RVA) {
        static bool logged = false;
        if (!logged) Log("vehicle: window not broken");
        logged = true;
        return;
    }
    g_originalShatter(part, car, position, direction, quiet);
}

static unsigned __fastcall DamagePartDetour(void* part, void* edx, void* car, void* by, void* with, int damage,
                                            int kind, void* a, void* b, void* c)
{
    if (KeepsGlass(car) && (At<unsigned>(part, PART_BITS) & PART_IS_GLASS)) {
        static bool logged = false;
        if (!logged) Log("vehicle: glass kept whole, kind %d, damage %d", kind, damage);
        logged = true;
        return 0;
    }
    return g_originalDamagePart(part, edx, car, by, with, damage, kind, a, b, c);
}

static RepairFn g_originalRepair = nullptr;

// A repair sets the health to 0 and then heals. Vehicle No Damage blocks healing as well,
// which left the vehicle at 0: escorts repair it at the start and saw it as destroyed.
static void __cdecl RepairDetour(void* car, float share, int maxHealth, int b, int c)
{
    if (!car || !(At<unsigned char>(car, CAR_BITS_CHEAT) & BIT_NO_DAMAGE)) {
        g_originalRepair(car, share, maxHealth, b, c);
        return;
    }
    const int before = At<int>(car, CAR_HEALTH);
    At<unsigned char>(car, CAR_BITS_CHEAT) &= (unsigned char)~BIT_NO_DAMAGE;
    g_originalRepair(car, share, maxHealth, b, c);
    At<unsigned char>(car, CAR_BITS_CHEAT) |= BIT_NO_DAMAGE;
    Log("vehicle: repaired with no damage on, health %d to %d of %d", before,
        At<int>(car, CAR_HEALTH), At<int>(car, CAR_MAX_HEALTH));
}

void StartVehicleHook(unsigned char* exeBase)
{
    g_base = exeBase;
    void* target = exeBase + FINISH_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&FinishDetour, (void**)&g_originalFinish);
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s != MH_OK) g_originalFinish = nullptr;
    Log("vehicle hook: %s", MH_StatusToString(s));
    target = exeBase + SIMULATE_RVA;
    s = MH_CreateHook(target, (void*)&SimulateDetour, (void**)&g_originalSimulate);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("top speed hook: %s", MH_StatusToString(s));
    target = exeBase + DAMAGE_PART_RVA;
    s = MH_CreateHook(target, (void*)&DamagePartDetour, (void**)&g_originalDamagePart);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("glass hook: %s", MH_StatusToString(s));
    target = exeBase + SHATTER_RVA;
    s = MH_CreateHook(target, (void*)&ShatterDetour, (void**)&g_originalShatter);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("window hook: %s", MH_StatusToString(s));
    target = exeBase + REPAIR_RVA;
    s = MH_CreateHook(target, (void*)&RepairDetour, (void**)&g_originalRepair);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("repair hook: %s", MH_StatusToString(s));
}
