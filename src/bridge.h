// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The only link between the menu (render thread) and the game (tick thread).
// The menu posts commands and reads status; only the tick thread touches the game.
enum class Command {
    HaltNotorietyOn, HaltNotorietyOff,
    FreezeTimersOn, FreezeTimersOff,
    ProtectAlliesOn, ProtectAlliesOff,
    SuperPowered,   // i = 0 or 1
    World,          // i = WorldSetting, f = factor
    Vehicle,        // i = VehicleSetting, f = value
    FlipVehicle,
    Weapon,         // i = WeaponSetting, f = value
    SetNotoriety,   // i = slot 0-3, f = level 0-5
    CheatFlagOn, CheatFlagOff,   // i = CheatFlag
    PlayerBitOn, PlayerBitOff,   // i = PLAYER_* mask
    PedType,        // i = 0-3
    DamageTaken, DamageDealt,    // f = multiplier
    RefillHealth,
    RefillAmmo,
    GiveWeapon,     // i = index in ReadArmory()
    DualWield,      // i = Bought
    Nitrous, NoRagdoll,            // i = Bought
    CollectibleFinder,             // i = 0 or 1
    NoRegeneration,                // i = 0 or 1
    IgnoreResistance,              // i = 0 or 1
    NeverHated,                    // i = 0 or 1
    GoToCollectible,               // i = kind, 0 = any
    RespectGain,                   // f = factor
    RespectLevel,                  // i = level from 1
    GetAllUpgrades, ResetAllUpgrades,
    TakeOverDistrict, TakeOverCity,
    GiveVehicle,    // i = index in ReadShowroom(), f = as for GameCheatOn
    CallHomie,      // i = index in ReadHomies(). Sends him home if he is here
    SpawnGuard,     // i = index in ReadPeople()
    SendHome,       // i = Follower::id
    SendAllHome,
    FollowerLimit,  // i = number, 0 = as in the game
    Voice,          // i = index for VoiceName()
    Suit,           // i = index in ReadSuits()
    CountAsNaked,   // i = Naked
    Body,           // i = index for BodyName()
    Avatar,         // i = 0 or 1
    AvatarAttack,   // i = number in AvatarAttackNames()
    AddCash,        // i = dollars
    StepTimeStage,  // i = 1 or -1
    GameCheatOn, GameCheatOff    // i = index in ReadGameCheats(), f = vehicle
                                 // spawn distance in metres, 0 = garage
};

// Any thread.
void PostCommand(Command c, int i = 0, float f = 0.0f);
int  ReadNotorietyLevel(int slot); // slot 0-3, -1 until the first tick

// True while the game is in co-op: every cheat is off and commands wait.
bool IsCoop();

// Crime hook (game thread). True = drop this crime report. entry is the game's
// crime table row: points at +0, minimum level at +8, maximum level at +0xC.
bool ShouldBlockCrime(const unsigned char* slot, float points, const int* entry);

// Level hooks (game thread). True = the halt is on and newLevel is above the
// slot's current level (slot 0-3), so the change should be dropped.
bool ShouldBlockRaise(unsigned slot, int newLevel, const unsigned char* exeBase);

// Tick thread only. exeBase is the loaded base of the game exe.
extern const char* g_tickStep; // what RunTickBridge() is doing, for the log after a crash
void RunTickBridge(unsigned char* exeBase);
