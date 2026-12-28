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
                           SET_ECX = 0xB9, SET_ESI = 0xBE, SET_EDI = 0xBF;
static const Probe PROBES[] = {
    { 0x006F8812, PUSH,     0x048FE788 }, // cheat flags
    { 0x006FA93B, PUSH,     0x048FE778 }, // number of cheats
    { 0x006FA940, PUSH,     0x048FE7C8 }, // cheat table
    { 0x006F7150, LOAD_AL,  0x048FE774 }, // cheated mark
    { 0x006FA475, STORE_AL, 0x048FE775 }, // co-op
    { 0x006FA420, SET_ESI,  0x048FE83C }, // first cheat's off function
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
    { 0x00A637F7, CALL,     0x00A86930 }, // hide vehicle
    { 0x006F977E, CALL,     0x00852800 }, // mark object
    { 0x005F7F0E, CALL,     0x00BBA530 }, // release assets
};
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
        if (!failed) return true;
        Sleep(100);
    }
    const unsigned char* c = exeBase + (wrong->at - BASE);
    Log("this game version is not supported, not starting: %d of %d checks failed, first at"
        " 0x%08X: %02X %02X %02X %02X %02X (exe built 0x%08X, size 0x%X)", failed,
        (int)(sizeof(PROBES) / sizeof(PROBES[0])), wrong->at, c[0], c[1], c[2], c[3], c[4],
        nt->FileHeader.TimeDateStamp, size);
    return false;
}
