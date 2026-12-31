// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <string.h>
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// Five-byte instructions that name something this mod uses: one opcode byte, then
// the target. Addresses have the image base in them.
struct Probe { unsigned at; unsigned char opcode; unsigned target; };
static const unsigned char CALL = 0xE8; // relative
static const unsigned char PUSH = 0x68, LOAD_AL = 0xA0, LOAD_EAX = 0xA1, STORE_AL = 0xA2,
                           SET_EAX = 0xB8, FLOAT_1 = 0x0D, // xmm1
                           SET_ECX = 0xB9, SET_EDI = 0xBF;
static const Probe PROBES[] = {
    { 0x006F8812, PUSH,     0x048FE788 }, // cheat flags
    { 0x006FA93B, PUSH,     0x048FE778 }, // number of cheats
    { 0x006F7150, LOAD_AL,  0x048FE774 }, // cheated mark
    { 0x006FA475, STORE_AL, 0x048FE775 }, // co-op
    { 0x007EC356, SET_ECX,  0x05AF0AC8 }, // timer update: finished callbacks
    { 0x0086AE4F, CALL,     0x0087AA60 }, // game clock, time left
    { 0x0086AD91, LOAD_EAX, 0x05EFD634 }, // second game time
    { 0x0060620F, CALL,     0x00DA23C0 }, // stamp expired
    { 0x00606DFE, CALL,     0x00DA23F0 }, // stamp, time left
    { 0x00DA2310, LOAD_EAX, 0x04729004 }, // time for stamps
    { 0x00A4E83A, CALL,     0x00E02050 }, // hud_timer_set in scripts
    { 0x006CFD03, SET_ECX,  0x012F6648 }, // mission warning timer
    { 0x00642D96, CALL,     0x0086AEE0 }, // trail blazing: out of time?
    { 0x00663B53, CALL,     0x0086AEE0 }, // mayhem: out of time?
    { 0x0065F029, CALL,     0x0086AEE0 }, // snatch: out of time?
    { 0x0062BD62, CALL,     0x0047EE60 }, // guardian angel: object from handle
    { 0x0062BD5D, SET_ECX,  0x0584A928 }, // table of objects, for the same
    { 0x0062BD91, CALL,     0x00852A40 }, // object being deleted
    { 0x006385F7, CALL,     0x0096E960 }, // heli assault homies: dead?
    { 0x00634E44, CALL,     0x005F2980 }, // heli assault car
    { 0x0090F7E4, STORE_AL, 0x0130CACA }, // police patrols
    { 0x0090F7F4, STORE_AL, 0x0130CADC }, // gang patrols
    { 0x00DBDE29, FLOAT_1,  0x0473232C }, // game speed
    { 0x007D0FC5, SET_EAX,  0x01302000 }, // map waypoint
    { 0x00A6026A, CALL,     0x009E1740 }, // teleport the player
    { 0x007D3960, CALL,     0x00A1DD40 }, // closest point of a road
    { 0x00AC0B0D, CALL,     0x00A857D0 }, // one step of a vehicle
    { 0x00A62547, CALL,     0x00ABAC20 }, // engine power
    { 0x009CF9A0, CALL,     0x00941300 }, // current weapon, in the code that fires
    { 0x009D08B8, CALL,     0x009BC6C0 }, // heat after a shot, there too
    { 0x0090D9D3, CALL,     0x0090F900 }, // wanted cars
    { 0x0090BA86, CALL,     0x0090F680 }, // wanted pedestrians
    { 0x007ECAA8, CALL,     0x007EA000 }, // set timer
    { 0x006081E0, SET_EDI,  0x048AC510 }, // notoriety slots
    { 0x006FA3BE, LOAD_EAX, 0x012F8398 }, // vehicle cheat state
    { 0x006FA1C5, LOAD_EAX, 0x011414D8 }, // null handle
    { 0x00606785, CALL,     0x00605F40 }, // crime to notoriety
    { 0x00608445, CALL,     0x006069C0 }, // set notoriety level
    { 0x006F7CBF, CALL,     0x004821F0 }, // owns DLC
    { 0x00606613, CALL,     0x009D99C0 }, // get player
    { 0x005A0EC1, CALL,     0x005A0D00 }, // set lighting stage
    { 0x006F8A44, CALL,     0x008491C0 }, // game texts
    { 0x006FA3EC, CALL,     0x006FA150 }, // vehicle cheat, last step
    { 0x00608706, CALL,     0x004DBC90 }, // find vehicle
    { 0x0063F320, CALL,     0x00A866A0 }, // move vehicle
    { 0x00A9A8D9, CALL,     0x00A8EF20 }, // damage a part of a vehicle
    { 0x008AB5B9, CALL,     0x00A8BF00 }, // break a window
    { 0x009B925C, CALL,     0x004A0660 }, // playing an action, asked before a shot
    { 0x009BC62D, CALL,     0x009BC540 }, // last check before a shot
    { 0x009BC55B, CALL,     0x00986F70 }, // weapon out
    { 0x009BC57A, CALL,     0x009B9750 }, // weapon raised
    { 0x00A87B9F, CALL,     0x00A8BF00 }, // break the window of a part that comes off
    { 0x00A8DE79, CALL,     0x00A8BF00 }, // and of the parts on it
    { 0x0097D88A, CALL,     0x00507100 }, // party of a human
    { 0x0097D8D9, CALL,     0x00507040 }, // next follower
    { 0x00600633, CALL,     0x00600260 }, // dual wield
    { 0x00600624, CALL,     0x005FD0C0 }, // dual wield bought
    { 0x0071CA84, LOAD_EAX, 0x04929C9C }, // number of upgrades
    { 0x0071B324, LOAD_EAX, 0x04929690 }, // number of upgrades to give
    { 0x0071EABF, CALL,     0x0071E780 }, // give an upgrade
    { 0x0071C60E, CALL,     0x0060DD30 }, // level of an upgrade
    { 0x006F675D, CALL,     0x009E1960 }, // add respect
    { 0x009E1AC1, CALL,     0x0060DC30 }, // number of respect levels
    { 0x007CEF95, CALL,     0x0060DC40 }, // respect for the levels below
    { 0x0071E675, CALL,     0x00AB5DC0 }, // nitrous
    { 0x0071E56D, CALL,     0x009DAE90 }, // no ragdoll
    { 0x00600312, CALL,     0x005FF6E0 }, // equip slot
    { 0x0066A414, CALL,     0x00AC0970 }, // vehicle type
    { 0x006F780D, CALL,     0x006F74C0 }, // vehicle cheat
    { 0x006F69C8, CALL,     0x00B800B0 }, // weapon cheat: weapon from name
    { 0x006F6A1E, CALL,     0x005FE0D0 }, // weapon in a slot
    { 0x006F6A3B, CALL,     0x009BF4D0 }, // missing ammo
    { 0x006F6A46, CALL,     0x009BF1E0 }, // add ammo
    { 0x00625073, CALL,     0x005FD4F0 }, // grenades in a slot
    { 0x005ED314, STORE_AL, 0x012F0B44 }, // new weapons go to the crib
    { 0x00B823F0, LOAD_EAX, 0x05CE227C }, // weapon types
    { 0x00B823B4, LOAD_EAX, 0x05CE2280 }, // number of them
    { 0x006F9DB4, CALL,     0x00A9E9F0 }, // repair vehicle
    { 0x00A637F7, CALL,     0x00A86930 }, // hide vehicle
    { 0x006F977E, CALL,     0x00852800 }, // mark object
    { 0x005F7F0E, CALL,     0x00BBA530 }, // release assets
};
static const Probe CHEAT_TABLE = { 0x006FA940, PUSH, 0x048FE7C8 }; // may be moved, see CheatTable
static const unsigned LAST_ADDRESS = 0x05EFE000; // everything used lies below this

static bool Matches(const unsigned char* exeBase, const Probe& p)
{
    const unsigned char* code = exeBase + (p.at - BASE);
    unsigned operand;
    memcpy(&operand, code + 1, sizeof(operand));
    const unsigned expected = p.opcode == CALL ? p.target - (p.at + 5)
        : p.target - BASE + (unsigned)(size_t)exeBase;
    return code[0] == p.opcode && operand == expected;
}

// Other mods, such as the SRTT Limit Adjuster, move the cheat table to make room for
// more cheats and change the instructions that name it. Two of them have to agree.
static const unsigned TABLE_PUSH = 0x006FA940 - BASE;   // push table
static const unsigned OFF_SET_ESI = 0x006FA420 - BASE;  // mov esi, table + E_OFF
static const unsigned CHEAT_OFF = 0x74;

unsigned char* CheatTable(unsigned char* exeBase)
{
    unsigned table, off;
    memcpy(&table, exeBase + TABLE_PUSH + 1, sizeof(table));
    memcpy(&off, exeBase + OFF_SET_ESI + 1, sizeof(off));
    if (exeBase[TABLE_PUSH] != PUSH || exeBase[OFF_SET_ESI] != 0xBE
        || !table || off != table + CHEAT_OFF) return nullptr;
    return (unsigned char*)(size_t)table;
}

static const char* IsLoaded(const char* module)
{
    return GetModuleHandleA(module) ? "yes" : "no";
}

bool IsKnownGame(unsigned char* exeBase)
{
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)exeBase;
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(exeBase + dos->e_lfanew);
    const DWORD size = nt->OptionalHeader.SizeOfImage;
    if (size < LAST_ADDRESS - BASE) {
        Log("this is not the supported game exe, not starting (size 0x%X)", size);
        return false;
    }
    // Copy protection may still be unpacking the code, so give it some time.
    const Probe* wrong = nullptr;
    int failed = 0;
    for (int attempt = 0; attempt < 100; ++attempt) {
        failed = 0;
        for (const Probe& p : PROBES)
            if (!Matches(exeBase, p)) { if (!failed++) wrong = &p; }
        if (!CheatTable(exeBase) && !failed++) wrong = &CHEAT_TABLE;
        if (!failed) {
            Log("cheat table %s; Limit Adjuster: %s, Packfile Loader: %s",
                CheatTable(exeBase) == exeBase + (CHEAT_TABLE.target - BASE) ? "in its usual place"
                : "moved by another mod", IsLoaded("LimitAdjuster.asi"), IsLoaded("PackfileLoader.asi"));
            return true;
        }
        Sleep(100);
    }
    const unsigned char* c = exeBase + (wrong->at - BASE);
    Log("this game version is not supported, not starting: %d of %d checks failed, first at"
        " 0x%08X: %02X %02X %02X %02X %02X (exe built 0x%08X, size 0x%X)", failed,
        (int)(sizeof(PROBES) / sizeof(PROBES[0])) + 1, wrong->at, c[0], c[1], c[2], c[3], c[4],
        nt->FileHeader.TimeDateStamp, size);
    return false;
}
