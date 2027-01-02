// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>
#include "armory.h"
#include "avatar.h"
#include "bridge.h"
#include "cheats.h"
#include "collisions.h"
#include "city.h"
#include "crime_hook.h"
#include "protect.h"
#include "homies.h"
#include "people_test.h"
#include "body.h"
#include "suits.h"
#include "voice.h"
#include "showroom.h"
#include "stall.h"
#include "teleport.h"
#include "throttle.h"
#include "timers.h"
#include "upgrades.h"
#include "vehicles.h"
#include "version_check.h"
#include "weapons.h"
#include "world.h"

void Log(const char* fmt, ...); // main.cpp

// Offsets from the exe base (full address - 0x00400000).
static const unsigned HALT_BYTE_RVA = 0x048AC1AD - 0x00400000; // notoriety_halt_increase
// Set by the game's cheats_update, which switches some of its own cheats off by it.
static const unsigned COOP_RVA      = 0x048FE775 - 0x00400000;
static const unsigned HALT_FLAG_RVA = 0x048AC1AC - 0x00400000; // game's own halt is active

static std::mutex           g_queueLock;
struct Request { Command c; int i; float f; };
static std::vector<Request> g_queue;
static std::atomic<bool>    g_coop(false);
static std::atomic<bool>    g_haltOn(false);  // written by the tick thread

// Four notoriety slots: level (int) at +0.
static const unsigned SLOT_RVA = 0x048AC510 - 0x00400000;
static const unsigned SLOT_STRIDE = 0x4C;
static std::atomic<int> g_levels[4] = { {-1}, {-1}, {-1}, {-1} };

int ReadNotorietyLevel(int slot) { return slot >= 0 && slot < 4 ? g_levels[slot].load() : -1; }

bool IsCoop() { return g_coop; }

void PostCommand(Command c, int i, float f)
{
    std::lock_guard<std::mutex> guard(g_queueLock);
    g_queue.push_back({ c, i, f });
}

// What a command needs. The menu does not offer it when that is off, but the
// remembered settings still ask for it at the start.
static Feature Needs(Command c)
{
    switch (c) {
    case Command::HaltNotorietyOn: case Command::HaltNotorietyOff:
    case Command::SetNotoriety: return Feature::Notoriety;
    case Command::FreezeTimersOn: case Command::FreezeTimersOff: return Feature::Timers;
    case Command::ProtectAlliesOn: case Command::ProtectAlliesOff: return Feature::Allies;
    case Command::World: case Command::StepTimeStage: case Command::NeverHated: return Feature::World;
    case Command::Vehicle: case Command::FlipVehicle: return Feature::Driving;
    case Command::Weapon: return Feature::FireRate;
    case Command::RefillAmmo: case Command::GiveWeapon: return Feature::Armory;
    case Command::DualWield: return Feature::DualWield;
    case Command::Nitrous: case Command::NoRagdoll: case Command::CollectibleFinder: case Command::NoRegeneration: case Command::IgnoreResistance: case Command::GoToCollectible:
    case Command::RespectGain: case Command::RespectLevel: case Command::GetAllUpgrades:
    case Command::ResetAllUpgrades: case Command::TakeOverDistrict: case Command::TakeOverCity: return Feature::Upgrades;
    case Command::GiveVehicle: return Feature::ExtraVehicles;
    case Command::CallHomie: case Command::SpawnGuard: case Command::SendHome: case Command::SendAllHome: case Command::TestPeople:
    case Command::FollowerLimit: return Feature::Homies;
    case Command::Voice: return Feature::Voice;
    case Command::Suit: case Command::CountAsNaked: return Feature::Suits;
    case Command::Body: case Command::Avatar: return Feature::Body;
    default: return Feature::Core;
    }
}

static void Execute(const Request& r, unsigned char* base)
{
    if (!Works(Needs(r.c))) return;
    switch (r.c) {
    case Command::HaltNotorietyOn:
        g_haltOn = true;
        Log("halt notoriety: on");
        break;
    case Command::HaltNotorietyOff:
        if (g_haltOn) {
            // Put back the game's own state instead of forcing 0.
            base[HALT_BYTE_RVA] = base[HALT_FLAG_RVA];
            g_haltOn = false;
            Log("halt notoriety: off, byte restored to %d", base[HALT_BYTE_RVA]);
        }
        break;
    case Command::FreezeTimersOn:  FreezeTimers(true); break;
    case Command::FreezeTimersOff: FreezeTimers(false); break;
    case Command::ProtectAlliesOn:  ProtectAllies(true); break;
    case Command::ProtectAlliesOff: ProtectAllies(false); break;
    case Command::SuperPowered: SetSuperPowered(r.i != 0); break;
    case Command::World:        SetWorld((WorldSetting)r.i, r.f); break;
    case Command::Vehicle:      SetVehicle((VehicleSetting)r.i, r.f); break;
    case Command::FlipVehicle:  FlipVehicle(); break;
    case Command::Weapon:       SetWeapon((WeaponSetting)r.i, r.f); break;
    case Command::SetNotoriety: SetNotorietyLevel((unsigned)r.i, r.f); break;
    case Command::CheatFlagOn:  SetCheatFlag(base, (unsigned)r.i, true); break;
    case Command::CheatFlagOff: SetCheatFlag(base, (unsigned)r.i, false); break;
    case Command::PlayerBitOn:  SetPlayerBit((unsigned)r.i, true); break;
    case Command::PlayerBitOff: SetPlayerBit((unsigned)r.i, false); break;
    case Command::PedType:      SetPedType(base, r.i); break;
    case Command::DamageTaken:  SetDamageTaken(r.f); break;
    case Command::DamageDealt:  SetDamageDealt(r.f); break;
    case Command::RefillHealth: RefillHealth(); break;
    case Command::RefillAmmo:   RefillAmmo(base); break;
    case Command::GiveWeapon:   GiveWeapon(base, r.i); break;
    case Command::DualWield:    SetDualWield(r.i); break;
    case Command::Nitrous:      SetUpgrade(UpgradeSetting::Nitrous, (Bought)r.i); break;
    case Command::NoRagdoll:    SetUpgrade(UpgradeSetting::NoRagdoll, (Bought)r.i); break;
    case Command::IgnoreResistance: IgnoreResistance(r.i != 0); break;
    case Command::NoRegeneration: SetNoRegeneration(r.i != 0); break;
    case Command::CollectibleFinder: SetCollectibleFinder(r.i != 0); break;
    case Command::NeverHated: NeverHated(r.i != 0); break;
    case Command::GoToCollectible:   GoToCollectible(r.i); break;
    case Command::RespectGain:  SetRespectGain(r.f); break;
    case Command::RespectLevel: SetRespectLevel(r.i); break;
    case Command::GetAllUpgrades:    GetAllUpgrades(); break;
    case Command::ResetAllUpgrades:  ResetAllUpgrades(); break;
    case Command::TakeOverDistrict:  TakeOverDistrict(); break;
    case Command::TakeOverCity:      TakeOverCity(); break;
    case Command::GiveVehicle:  GiveVehicle(base, r.i, r.f); break;
    case Command::CallHomie:     CallHomie(r.i); break;
    case Command::SpawnGuard:    SpawnGuard(r.i); break;
    case Command::SendHome:      SendHome((unsigned)r.i); break;
    case Command::SendAllHome:   SendAllHome(); break;
    case Command::TestPeople:    RunPeopleTest(r.i != 0); break;
    case Command::FollowerLimit: SetFollowerLimit(r.i); break;
    case Command::Voice:         SetVoice(r.i); break;
    case Command::Suit:          WearSuit(r.i); break;
    case Command::CountAsNaked:  CountAsNaked((Naked)r.i); break;
    case Command::Body:          ChooseBody(r.i); break;
    case Command::Avatar:        WantAvatar(r.i != 0); break;
    case Command::AddCash:      AddCash(r.i); break;
    case Command::StepTimeStage: StepTimeStage(base, r.i); break;
    case Command::GameCheatOn:  SetGameCheat(base, r.i, true, r.f); break;
    case Command::GameCheatOff: SetGameCheat(base, r.i, false); break;
    }
}

bool ShouldBlockCrime(const unsigned char* slot, float points, const int* entry)
{
    // Negative points lower notoriety, so those still go through.
    if (!g_haltOn || g_coop || points < 0.0f) return false;

    int level;
    memcpy(&level, slot, sizeof(level));
    // Only log the crimes the halt byte would have missed, to keep the log short.
    static LogThrottle throttle;
    if (entry && entry[2] > level)
        if (unsigned n = throttle.Hit())
            Log("blocked crime: points %.1f, level %d, min %d, max %d (%u since last line)",
                points, level, entry[2], entry[3], n);
    return true;
}

bool ShouldBlockRaise(unsigned slot, int newLevel, const unsigned char* exeBase)
{
    if (!g_haltOn || g_coop || slot >= 4) return false;
    int level;
    memcpy(&level, exeBase + SLOT_RVA + slot * SLOT_STRIDE, sizeof(level));
    return newLevel > level;
}

const char* g_tickStep = "";

void RunTickBridge(unsigned char* exeBase)
{
    StallTick();
    const bool coop = exeBase[COOP_RVA] != 0;
    std::vector<Request> pending;
    if (!coop) {
        std::lock_guard<std::mutex> guard(g_queueLock);
        pending.swap(g_queue);
    }
    g_tickStep = "player";
    RefreshPlayer(exeBase);
    static bool checked = false;
    if (!checked && GetCurrentPlayer()) {
        checked = true;
        CheckForLateClashes(exeBase);
    }
    SuspendCheats(exeBase, coop);
    if (coop && !g_coop && g_haltOn && Works(Feature::Notoriety)) exeBase[HALT_BYTE_RVA] = exeBase[HALT_FLAG_RVA];
    SuspendTimers(coop);
    SuspendProtection(coop);
    SuspendWorld(coop);
    g_tickStep = "protection";
    if (Works(Feature::Allies)) UpdateProtection();
    g_coop = coop;
    if (Works(Feature::Spawning)) UpdateVehicleCheat(); // before new requests
    g_tickStep = "menu command";
    for (const Request& r : pending) Execute(r, exeBase);
    g_tickStep = "cheats";
    ApplyCheats(exeBase);
    g_tickStep = "weapon list";
    if (Works(Feature::Armory)) UpdateArmory(exeBase);
    g_tickStep = "dual wield";
    if (Works(Feature::DualWield)) UpdateDualWield(exeBase, coop);
    g_tickStep = "vehicle list";
    if (Works(Feature::ExtraVehicles)) UpdateShowroom(exeBase);
    g_tickStep = "world";
    if (Works(Feature::World)) UpdateWorld(exeBase);
    g_tickStep = "collisions";
    if (Works(Feature::World)) UpdateCollisions(coop);
    g_tickStep = "city";
    if (Works(Feature::City)) UpdateCity(coop);
    g_tickStep = "vehicle";
    if (Works(Feature::Driving)) UpdateVehicle(coop);
    g_tickStep = "weapon";
    if (Works(Feature::FireRate)) UpdateWeapon(coop);
    g_tickStep = "upgrades";
    if (Works(Feature::Upgrades)) UpdateUpgrades(coop);
    g_tickStep = "homies";
    if (Works(Feature::Homies)) { UpdateHomies(coop); UpdatePeopleTest(coop); }
    g_tickStep = "voice";
    if (Works(Feature::Voice)) UpdateVoice(coop);
    g_tickStep = "body";
    if (Works(Feature::Body) && Works(Feature::Suits)) UpdateBody(coop);
    g_tickStep = "bahamut";
    if (Works(Feature::Body) && Works(Feature::Suits)) UpdateAvatar(coop);
    g_tickStep = "suit";
    if (Works(Feature::Suits)) UpdateSuits(coop);
    g_tickStep = "teleport";
    if (Works(Feature::Teleport)) UpdateTeleport(exeBase, coop);

    if (!Works(Feature::Notoriety)) return;
    // The game writes the byte when its own halt ends, so reapply every tick.
    if (g_haltOn && !coop) exeBase[HALT_BYTE_RVA] = 1;

    for (int i = 0; i < 4; ++i) {
        int level;
        memcpy(&level, exeBase + SLOT_RVA + i * SLOT_STRIDE, sizeof(level));
        g_levels[i] = level;
    }
}
