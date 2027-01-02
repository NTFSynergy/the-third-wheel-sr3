// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <string.h>
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// Five-byte instructions that name something this mod uses: one opcode byte, then
// the target. Addresses have the image base in them.
struct Probe { unsigned at; unsigned char opcode; unsigned target; unsigned features; };
enum : unsigned { // what stops working when the instruction is another one
    CORE = 1u << (int)Feature::Core, NOTORIETY = 1u << (int)Feature::Notoriety, TIMERS = 1u << (int)Feature::Timers,
    ALLIES = 1u << (int)Feature::Allies, WORLD = 1u << (int)Feature::World, SPAWNING = 1u << (int)Feature::Spawning,
    DRIVING = 1u << (int)Feature::Driving, FIRE_RATE = 1u << (int)Feature::FireRate, ARMORY = 1u << (int)Feature::Armory,
    DUAL_WIELD = 1u << (int)Feature::DualWield, EXTRA = 1u << (int)Feature::ExtraVehicles,
    UPGRADES = 1u << (int)Feature::Upgrades, TELEPORT = 1u << (int)Feature::Teleport,
    HOMIES = 1u << (int)Feature::Homies,
    VOICE = 1u << (int)Feature::Voice, SUITS = 1u << (int)Feature::Suits,
    BODY = 1u << (int)Feature::Body, CITY = 1u << (int)Feature::City,
};
static const unsigned char CALL = 0xE8; // relative
static const unsigned char PUSH = 0x68, LOAD_AL = 0xA0, LOAD_EAX = 0xA1, STORE_AL = 0xA2,
                           SET_EAX = 0xB8, FLOAT_1 = 0x0D, // xmm1
                           SET_ECX = 0xB9, SET_ESI = 0xBE, SET_EDI = 0xBF,
                           TEST_AL = 0x05; // second byte of it
static const Probe PROBES[] = {
    { 0x006F8812, PUSH, 0x048FE788, CORE }, // cheat flags
    { 0x006FA93B, PUSH, 0x048FE778, CORE }, // number of cheats
    { 0x006F7150, LOAD_AL, 0x048FE774, CORE }, // cheated mark
    { 0x006FA475, STORE_AL, 0x048FE775, CORE }, // co-op
    { 0x007EC356, SET_ECX, 0x05AF0AC8, TIMERS }, // timer update: finished callbacks
    { 0x0086AE4F, CALL, 0x0087AA60, TIMERS }, // game clock, time left
    { 0x0086AD91, LOAD_EAX, 0x05EFD634, TIMERS }, // second game time
    { 0x0060620F, CALL, 0x00DA23C0, TIMERS }, // stamp expired
    { 0x00606DFE, CALL, 0x00DA23F0, TIMERS }, // stamp, time left
    { 0x00DA2310, LOAD_EAX, 0x04729004, TIMERS | FIRE_RATE }, // time for stamps
    { 0x00A4E83A, CALL, 0x00E02050, TIMERS }, // hud_timer_set in scripts
    { 0x006CFD03, SET_ECX, 0x012F6648, TIMERS }, // mission warning timer
    { 0x00642D96, CALL, 0x0086AEE0, TIMERS }, // trail blazing: out of time?
    { 0x00663B53, CALL, 0x0086AEE0, TIMERS }, // mayhem: out of time?
    { 0x0065F029, CALL, 0x0086AEE0, TIMERS }, // snatch: out of time?
    { 0x0062BD62, CALL, 0x0047EE60, CORE }, // guardian angel: object from handle
    { 0x0062BD5D, SET_ECX, 0x0584A928, CORE }, // table of objects, for the same
    { 0x0062BD91, CALL, 0x00852A40, CORE }, // object being deleted
    { 0x006385F7, CALL, 0x0096E960, ALLIES | HOMIES }, // heli assault homies: dead?
    { 0x00634E44, CALL, 0x005F2980, ALLIES }, // heli assault car
    { 0x00B9264F, CALL, 0x00904E30, WORLD }, // distant cars allowed?
    { 0x00B8F7D7, CALL, 0x00904E00, WORLD }, // distant people allowed?
    { 0x00907F28, CALL, 0x00B92560, WORLD }, // remove the cars or bring them back
    { 0x00907F12, CALL, 0x00B8F280, WORLD }, // and the people
    { 0x0090F7E4, STORE_AL, 0x0130CACA, WORLD }, // police patrols
    { 0x0090F7F4, STORE_AL, 0x0130CADC, WORLD }, // gang patrols
    { 0x00DBDE29, FLOAT_1, 0x0473232C, WORLD }, // game speed
    { 0x007D0FC5, SET_EAX, 0x01302000, TELEPORT }, // map waypoint
    { 0x00A6026A, CALL, 0x009E1740, TELEPORT }, // teleport the player
    { 0x007D3960, CALL, 0x00A1DD40, TELEPORT }, // closest point of a road
    { 0x00AC0B0D, CALL, 0x00A857D0, DRIVING }, // one step of a vehicle
    { 0x00A62547, CALL, 0x00ABAC20, DRIVING }, // engine power
    { 0x009CF9A0, CALL, 0x00941300, FIRE_RATE }, // current weapon, in the code that fires
    { 0x009D08B8, CALL, 0x009BC6C0, FIRE_RATE }, // heat after a shot, there too
    { 0x00519CB3, CALL, 0x00701830, WORLD }, // is he hated
    { 0x00758AF1, CALL, 0x00C23210, WORLD }, // a body that never moves
    { 0x00C29CDB, CALL, 0x00D5F2F0, WORLD }, // a pair that may touch
    { 0x00C4F32C, CALL, 0x00D5F910, WORLD }, // the same for something fast
    { 0x00E8F522, CALL, 0x00E8D290, WORLD }, // clock of a screen of the interface
    { 0x0090D9D3, CALL, 0x0090F900, WORLD }, // wanted cars
    { 0x0090BA86, CALL, 0x0090F680, WORLD }, // wanted pedestrians
    { 0x007ECAA8, CALL, 0x007EA000, TIMERS }, // set timer
    { 0x006081E0, SET_EDI, 0x048AC510, NOTORIETY }, // notoriety slots
    { 0x006FA3BE, LOAD_EAX, 0x012F8398, SPAWNING }, // vehicle cheat state
    { 0x006FA1C5, LOAD_EAX, 0x011414D8, SPAWNING }, // null handle
    { 0x00606785, CALL, 0x00605F40, NOTORIETY }, // crime to notoriety
    { 0x00608445, CALL, 0x006069C0, NOTORIETY }, // set notoriety level
    { 0x006F7CBF, CALL, 0x004821F0, CORE }, // owns DLC
    { 0x00606613, CALL, 0x009D99C0, CORE }, // get player
    { 0x005A0EC1, CALL, 0x005A0D00, WORLD }, // set lighting stage
    { 0x006F8A44, CALL, 0x008491C0, CORE }, // game texts
    { 0x006FA3EC, CALL, 0x006FA150, SPAWNING }, // vehicle cheat, last step
    { 0x00608706, CALL, 0x004DBC90, SPAWNING | DRIVING | TELEPORT }, // find vehicle
    { 0x0063F320, CALL, 0x00A866A0, SPAWNING | TELEPORT | DRIVING }, // move vehicle
    { 0x00A9A8D9, CALL, 0x00A8EF20, DRIVING }, // damage a part of a vehicle
    { 0x008AB5B9, CALL, 0x00A8BF00, DRIVING }, // break a window
    { 0x009B925C, CALL, 0x004A0660, FIRE_RATE }, // playing an action, asked before a shot
    { 0x009BC62D, CALL, 0x009BC540, FIRE_RATE }, // last check before a shot
    { 0x009BC55B, CALL, 0x00986F70, FIRE_RATE }, // weapon out
    { 0x009BC57A, CALL, 0x009B9750, FIRE_RATE }, // weapon raised
    { 0x00A87B9F, CALL, 0x00A8BF00, DRIVING }, // break the window of a part that comes off
    { 0x00A8DE79, CALL, 0x00A8BF00, DRIVING }, // and of the parts on it
    { 0x0097D88A, CALL, 0x00507100, ALLIES | HOMIES }, // party of a human
    { 0x0097D8D9, CALL, 0x00507040, ALLIES }, // next follower
    { 0x00600633, CALL, 0x00600260, DUAL_WIELD }, // dual wield
    { 0x00600624, CALL, 0x005FD0C0, DUAL_WIELD }, // dual wield bought
    { 0x0071CA84, LOAD_EAX, 0x04929C9C, UPGRADES }, // number of upgrades
    { 0x0071B324, LOAD_EAX, 0x04929690, UPGRADES }, // number of upgrades to give
    { 0x0071EABF, CALL, 0x0071E780, UPGRADES }, // give an upgrade
    { 0x0071C60E, CALL, 0x0060DD30, UPGRADES }, // level of an upgrade
    { 0x006F675D, CALL, 0x009E1960, UPGRADES }, // add respect
    { 0x009E1AC1, CALL, 0x0060DC30, UPGRADES }, // number of respect levels
    { 0x007CEF95, CALL, 0x0060DC40, UPGRADES }, // respect for the levels below
    { 0x0071E675, CALL, 0x00AB5DC0, UPGRADES }, // nitrous
    { 0x0071E56D, CALL, 0x009DAE90, UPGRADES }, // no ragdoll
    { 0x00600312, CALL, 0x005FF6E0, DUAL_WIELD }, // equip slot
    { 0x0066A414, CALL, 0x00AC0970, EXTRA }, // vehicle type
    { 0x006F780D, CALL, 0x006F74C0, EXTRA }, // vehicle cheat
    { 0x006F69C8, CALL, 0x00B800B0, ARMORY | BODY | HOMIES }, // weapon cheat: weapon from name
    { 0x006F6A1E, CALL, 0x005FE0D0, ARMORY | DUAL_WIELD }, // weapon in a slot
    { 0x006F6A3B, CALL, 0x009BF4D0, ARMORY }, // missing ammo
    { 0x006F6A46, CALL, 0x009BF1E0, ARMORY }, // add ammo
    { 0x00625073, CALL, 0x005FD4F0, ARMORY }, // grenades in a slot
    { 0x005ED314, STORE_AL, 0x012F0B44, ARMORY }, // new weapons go to the crib
    { 0x00B823F0, LOAD_EAX, 0x05CE227C, ARMORY }, // weapon types
    { 0x00B823B4, LOAD_EAX, 0x05CE2280, ARMORY }, // number of them
    { 0x006F9DB4, CALL, 0x00A9E9F0, DRIVING }, // repair vehicle
    { 0x00A637F7, CALL, 0x00A86930, SPAWNING }, // hide vehicle
    { 0x006F977E, CALL, 0x00852800, SPAWNING }, // mark object
    { 0x005F7F0E, CALL, 0x00BBA530, SPAWNING }, // release assets
    { 0x007E7EFE, CALL, 0x007E7BC0, HOMIES }, // homie_create: create one
    { 0x007E7F12, CALL, 0x0097DF40, HOMIES }, // the same: join the player
    { 0x0097DF83, CALL, 0x0097DBF0, HOMIES }, // how many may follow
    { 0x0097DF8B, CALL, 0x0097D6D0, HOMIES }, // how many do
    { 0x00A5F122, CALL, 0x009D8A50, HOMIES }, // leave the party
    { 0x007E7140, CALL, 0x007E64F0, HOMIES }, // offered by the phone?
    { 0x007E6513, CALL, 0x007E5240, HOMIES }, // blocked by a mission?
    { 0x007E681C, CALL, 0x0094A140, HOMIES }, // set team
    { 0x00A41CB3, CALL, 0x00852DF0, HOMIES | BODY }, // delete an object
    { 0x007E72B5, CALL, 0x00848FE0, HOMIES | SUITS }, // text from its hash
    { 0x007E4AB0, LOAD_EAX, 0x056B4CD4, HOMIES }, // number of homies
    { 0x007E5430, LOAD_EAX, 0x056B4CD8, HOMIES }, // of those in the first list
    { 0x007E4F05, SET_EDI, 0x056B7700, HOMIES }, // second list
    { 0x00A41999, CALL, 0x007090D0, VOICE }, // id of a voice
    { 0x00496658, CALL, 0x00DA3820, VOICE }, // the lock of the lines
    { 0x004966AE, CALL, 0x00DA3830, VOICE },
    { 0x00A419AC, CALL, 0x0094D530, VOICE }, // give it
    { 0x00836359, CALL, 0x00831170, VOICE }, // the voice chosen for the character
    { 0x00641FB3, CALL, 0x007090A0, VOICE }, // id of the voice in use
    { 0x00641FC2, CALL, 0x00491EA0, VOICE }, // does a voice have a line
    { 0x0070D6B6, CALL, 0x00490990, VOICE }, // play a line
    { 0x00642011, CALL, 0x008F8730, ALLIES }, // icon over an object
    { 0x00A273BF, CALL, 0x00A272C0, ALLIES }, // human from the name in a mission
    { 0x00605BC0, LOAD_EAX, 0x065382B4, WORLD | CITY }, // everything in the world
    { 0x005198FC, CALL, 0x006B7DE0, SUITS }, // is he naked
    { 0x005E4BDF, CALL, 0x00823FB0, SUITS }, // put on a piece of clothing
    { 0x005E4BE4, CALL, 0x00552B90, SUITS | BODY }, // its sound
    { 0x008241F3, CALL, 0x008206A0, SUITS }, // what is worn in a slot
    { 0x00B97EE5, CALL, 0x00821A30, SUITS }, // the worn clothes for the save
    { 0x00822311, CALL, 0x009EFF90, SUITS }, // clothes still loading
    { 0x00820350, LOAD_EAX, 0x056E2F08, SUITS }, // number of pieces of clothing
    { 0x009E1537, CALL, 0x009DDB90, BODY }, // what a new player is made from
    { 0x009E2B4C, CALL, 0x00BB75D0, BODY }, // change the player's body: is the model loaded
    { 0x009E2C17, CALL, 0x00DA2A90, BODY | CITY }, // hash of a name
    { 0x009E2C41, CALL, 0x0073E450, BODY }, // the new body
    { 0x009E2E8F, CALL, 0x0073E380, BODY }, // give the own one back
    { 0x009507E7, CALL, 0x009B2220, BODY }, // bones for aiming
    { 0x0095179B, CALL, 0x00752720, BODY }, // drop a material
    { 0x009511B1, CALL, 0x004A8260, BODY }, // find a bone
    { 0x009511CB, CALL, 0x004A8280, BODY }, // its place
    { 0x009511E9, CALL, 0x004A8CE0, BODY }, // bones that follow others
    { 0x00951263, CALL, 0x004A8C00, BODY },
    { 0x0095145E, CALL, 0x004A8DB0, BODY },
    { 0x00950E18, CALL, 0x004A8340, BODY }, // rig of a head
    { 0x00950E2B, CALL, 0x004A8510, BODY }, // it follows the body
    { 0x00950800, CALL, 0x007412C0, BODY }, // hair and cloth that swing
    { 0x00951704, CALL, 0x0073FB20, BODY }, // drop them
    { 0x00950AEF, CALL, 0x008FE860, BODY }, // an item somebody wears
    { 0x00950B15, CALL, 0x008FAC60, BODY },
    { 0x00950B30, SET_ECX, 0x05849CD0, BODY },
    { 0x00950B35, CALL, 0x0047DA60, BODY }, // make it
    { 0x00950B6B, CALL, 0x009207C0, BODY }, // he wears it
    { 0x00950B7F, CALL, 0x0047D030, BODY },
    { 0x009DE5C7, CALL, 0x009ED110, BODY }, // draw the clothes
    { 0x0099F156, CALL, 0x009EE610, BODY }, // move them
    { 0x009E2A88, CALL, 0x0049D040, BODY }, // find a set of animations
    { 0x00726F1B, CALL, 0x00999C10, BODY }, // heels of somebody
    { 0x00782367, CALL, 0x004863C0, BODY }, // a switch of the sound engine
    { 0x0083091F, TEST_AL, 0x056D41FE, BODY }, // shops that change the player: open or not
    { 0x0082A120, LOAD_AL, 0x056D431E, BODY },
    { 0x009F9C2A, LOAD_AL, 0x056D5276, BODY },
    { 0x009E3272, CALL, 0x00BBA400, BODY }, // request a model
    { 0x009E324E, CALL, 0x00BBA530, BODY }, // release it
    { 0x005198DA, CALL, 0x009B85A0, BODY }, // is he in a vehicle
    { 0x008581F4, CALL, 0x00DB7770, BODY }, // find an archive
    { 0x009DBCA7, CALL, 0x00DB40E0, BODY }, // one more user of it
    { 0x008C076B, CALL, 0x00DB3DA0, BODY }, // its state
    { 0x009BE76D, CALL, 0x004AAFB0, BODY }, // an animation by number
    { 0x006EF00F, CALL, 0x00981D60, BODY }, // a melee move by name
    { 0x0096BED9, CALL, 0x0096B6A0, BODY }, // a move hits something
    { 0x005AD310, CALL, 0x0097C3F0, BODY }, // set somebody on fire
    { 0x0096893F, CALL, 0x0094F960, BODY }, // on the same side
    { 0x005E7129, CALL, 0x0094B070, BODY }, // place of the head
    { 0x005A1DBA, CALL, 0x00529510, BODY }, // effect: fill in
    { 0x0058EBDA, CALL, 0x005C3BF0, BODY }, // effect by name
    { 0x005A1DE9, CALL, 0x005CDBC0, BODY }, // effect: play
    { 0x005A1E9E, CALL, 0x005CE830, BODY }, // effect: stop
    { 0x006F6A64, CALL, 0x006018C0, BODY | HOMIES }, // gets a weapon
    { 0x009D6E7A, CALL, 0x009D2A90, HOMIES }, // gets the weapons of his rank and team
    { 0x009CF638, CALL, 0x00600FE0, BODY }, // loses a weapon
    { 0x005E743A, CALL, 0x005E4580, BODY }, // the avatar's shockwave
    { 0x005E6BB1, CALL, 0x0096EE90, BODY }, // hurts a person
    { 0x00AA0443, CALL, 0x00983670, BODY }, // damage of a move
    { 0x00900FB9, CALL, 0x006CDF70, BODY }, // archive of the mission that runs
    { 0x00A732F8, CALL, 0x00853760, BODY }, // unload the model of something
    { 0x006D1022, CALL, 0x0048A830, BODY }, // sounds of a mission
    { 0x006D7704, CALL, 0x006D0F90, BODY }, // it loads them
    { 0x006D1075, CALL, 0x0048AAD0, BODY }, // the same, off
    { 0x00560989, CALL, 0x004897D0, BODY }, // sound name to number
    { 0x00DB4230, CALL, 0x00DB3BE0, BODY }, // archives: move on
    { 0x00DB7B22, CALL, 0x00DB7A00, BODY }, // archives: remove one
    { 0x00DB3241, CALL, 0x00DB3D10, BODY }, // archives: one user less
    { 0x009F9CBE, CALL, 0x00BBB090, BODY }, // unload all people and vehicles
    { 0x00A3FAF6, CALL, 0x005E4B20, BODY }, // turn into the giant of Matt's fight and back
    { 0x005E4B91, CALL, 0x00BE2D00, BODY }, // find a person by name
    { 0x005E4BF4, CALL, 0x00753330, BODY }, // his mesh
    { 0x009E2A60, CALL, 0x004A81B0, BODY }, // bones by name
    { 0x009E2CEB, CALL, 0x005FF6E0, BODY }, // take a weapon in the hand
    { 0x005E4C44, CALL, 0x009414D0, BODY }, // stance
    { 0x00A42713, CALL, 0x00849920, CITY }, // swap a zone in
    { 0x00A4271F, CALL, 0x00849950, CITY }, // and out
    { 0x00849720, LOAD_EAX, 0x05835208, CITY }, // number of those that are in
    { 0x00B95EFA, CALL, 0x00849790, CITY }, // the save copies the list
    { 0x00A67FB4, SET_ECX, 0x05849CD0, CITY }, // all objects
    { 0x00A67FB9, CALL, 0x005E3AA0, CITY }, // find a place that closes roads
    { 0x00A6DDD7, CALL, 0x00A6CF10, CITY }, // close them
    { 0x0070163E, CALL, 0x006CDB60, CITY | HOMIES }, // is a mission running
    { 0x005FE1F4, CALL, 0x005FD3A0, DUAL_WIELD | HOMIES }, // weapon in hand
    { 0x0071A5F0, LOAD_EAX, 0x04929CD4, UPGRADES }, // the entry of nitrous
    { 0x00961ABA, CALL, 0x009DCDD0, UPGRADES }, // what the upgrades leave of a damage
    { 0x00A4055C, CALL, 0x0094C240, UPGRADES }, // no health regeneration
    { 0x0071D301, CALL, 0x0094C790, UPGRADES }, // more health
    { 0x0071E37C, CALL, 0x009DA840, UPGRADES }, // room for ammo
    { 0x0071E3B0, CALL, 0x009DAA90, UPGRADES }, // instant reload
    { 0x0071E396, CALL, 0x009DAB10, UPGRADES }, // endless ammo
    { 0x0071E25B, CALL, 0x009FEC10, UPGRADES }, // longer sprint
    { 0x0071E270, CALL, 0x009FEA10, UPGRADES }, // endless sprint
    { 0x00B97511, 0x05, 0x048ABB24, UPGRADES }, // how fast notoriety grows, last byte of the opcode
    { 0x006F73C8, 0x05, 0x048FE7A0, CORE }, // low gravity, the same
    { 0x00B93A6F, CALL, 0x00B97B10, DUAL_WIELD }, // fill in a save
    { 0x009DCF48, LOAD_AL, 0x05A423BB, UPGRADES }, // no ragdoll
    { 0x005E8A25, SET_ECX, 0x048A74B0, UPGRADES }, // number of collectibles of a kind
    { 0x007EA141, SET_ESI, 0x056BDBD8, TIMERS }, // timers on the screen
    { 0x0086AE26, LOAD_EAX, 0x05EFD630, TIMERS }, // game time
    { 0x006CDF30, LOAD_EAX, 0x048CF8FC, TIMERS }, // mission warning on the screen
    { 0x00814F97, CALL, 0x00E02240, TIMERS }, // type of a script value
    { 0x00814EA1, CALL, 0x00E02410, TIMERS }, // text of a script value
    { 0x004DBCA7, PUSH, 0x06634924, ALLIES | UPGRADES }, // filter for objects
};
static const Probe CHEAT_TABLE = { 0x006FA940, PUSH, 0x048FE7C8, CORE }; // may be moved, see CheatTable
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

// ---- Clashes with other mods ----

static const int PROBE_COUNT = sizeof(PROBES) / sizeof(PROBES[0]);
static const int MANY = PROBE_COUNT / 4; // more wrong than this: another version, not another mod
static std::atomic<unsigned> g_off(0);   // bits as in Probe::features

bool Works(Feature f) { return !(g_off & (1u << (int)f)); }

void TurnOff(Feature f, const char* why)
{
    static const char* const NAMES[] = { "the basics", "notoriety", "freeze timers", "protect allies", "world settings",
        "spawning vehicles", "driving", "fire rate and overheating", "weapon list and ammo", "dual wield",
        "vehicles without a cheat", "upgrades, respect and collectibles", "teleport", "homies", "voice", "full suits", "play as", "city" };
    static_assert(sizeof(NAMES) / sizeof(NAMES[0]) == (int)Feature::Count, "one name per feature");
    if (f >= Feature::Count) return;
    const unsigned bit = 1u << (int)f;
    if (!(g_off.fetch_or(bit) & bit)) Log("switched off: %s. %s", NAMES[(int)f], why);
}

static void LogClash(const unsigned char* exeBase, const Probe& p)
{
    const unsigned char* c = exeBase + (p.at - BASE);
    Log("changed by another mod: 0x%08X is %02X %02X %02X %02X %02X", p.at, c[0], c[1], c[2], c[3], c[4]);
    for (int f = 1; f < (int)Feature::Count; ++f)
        if (p.features & (1u << f)) TurnOff((Feature)f, "Another mod changed the same part of the game");
}

void CheckForLateClashes(unsigned char* exeBase)
{
    for (const Probe& p : PROBES) {
        if (Matches(exeBase, p)) continue;
        bool known = true;
        for (int f = 1; f < (int)Feature::Count; ++f)
            if (p.features & (1u << f)) known = known && !Works((Feature)f);
        // The basics worked at the start and stay on, as before.
        if (!known || (p.features & CORE)) LogClash(exeBase, p);
    }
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
    // Copy protection may still be unpacking the code, so give it some time. A clash with
    // another mod stays as it is, so do not wait for that one longer than needed.
    static const int SAME = 30;
    const Probe* wrong = nullptr;
    int failed = 0, before = -1, same = 0;
    for (int attempt = 0; attempt < 100; ++attempt) {
        bool core = CheatTable(exeBase) != nullptr;
        wrong = core ? nullptr : &CHEAT_TABLE;
        failed = core ? 0 : 1;
        for (const Probe& p : PROBES) {
            if (Matches(exeBase, p)) continue;
            if (!failed++) wrong = &p;
            if (p.features & CORE) core = false;
        }
        same = failed == before ? same + 1 : 0;
        before = failed;
        if (!failed || (core && failed <= MANY && same >= SAME)) {
            Log("cheat table %s; Limit Adjuster: %s, Packfile Loader: %s",
                CheatTable(exeBase) == exeBase + (CHEAT_TABLE.target - BASE) ? "in its usual place"
                : "moved by another mod", IsLoaded("LimitAdjuster.asi"), IsLoaded("PackfileLoader.asi"));
            for (const Probe& p : PROBES)
                if (!Matches(exeBase, p)) LogClash(exeBase, p);
            return true;
        }
        Sleep(100);
    }
    const unsigned char* c = exeBase + (wrong->at - BASE);
    Log("this game version is not supported, or another mod changed the basics, not starting: %d of %d checks failed, first at"
        " 0x%08X: %02X %02X %02X %02X %02X (exe built 0x%08X, size 0x%X)", failed,
        PROBE_COUNT + 1, wrong->at, c[0], c[1], c[2], c[3], c[4],
        nt->FileHeader.TimeDateStamp, size);
    return false;
}
