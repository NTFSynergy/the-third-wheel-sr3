// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <mutex>
#include <string>
#include "MinHook.h"
#include "cheats.h"
#include "teleport.h"
#include "upgrades.h"
#include "vehicles.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// Upgrades and everything else that can be unlocked, from unlockables.xtbl. Other mods move
// the table and the queue, so their addresses are read from the game's code.
static const unsigned TABLE_IN_CODE_RVA = 0x0071A4F2 - BASE;
static const unsigned COUNT_RVA         = 0x04929C9C - BASE;
static const unsigned QUEUE_IN_CODE_RVA = 0x0071BB59 - BASE; // what the game gives next, one at a time
static const unsigned QUEUED_RVA        = 0x04929690 - BASE;
static const unsigned QUEUE_SIZE = 0x180, MAX_ENTRIES = 4096;
static const unsigned ENTRY_SIZE = 0x100;
static const unsigned E_HASH = 0x00, E_TYPE = 0x04, E_SHOWN = 0xC0, E_CATEGORY = 0xD4;
static const unsigned E_OWNED = 0xE0, E_AVAILABLE = 0xE1, E_NEW = 0xE2, E_PRICE = 0xF0;
static const unsigned E_AUTO = 0xF4; // the game gives it by itself
static const unsigned E_IS_DLC = 0xF8, E_DLC = 0xFC;
static const unsigned OWNS_DLC_RVA = 0x004821F0 - BASE;
enum { DISTRICT = 0x30, CITY = 0x31, NO_RAGDOLL = 0x32, FINDER = 0x39 };
// Types that only make the player, his weapons, homies or income better. Not in here:
// takeovers, cash for respect, vehicles, clothes, cribs and what missions give.
static const unsigned char BETTER[] = {
    0x01, 0x04, 0x05, 0x08, 0x09, 0x0A, 0x0B, 0x0E, 0x10, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1D, 0x1E, 0x1F,
    0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x32, 0x33, 0x36, 0x37, 0x38, 0x39,
};

static const unsigned NITROUS_RVA      = 0x04929CD4 - BASE; // its entry
static const unsigned SET_NITROUS_RVA  = 0x00AB5DC0 - BASE; // cdecl(vehicle, on)
static const unsigned RAGDOLL_RVA      = 0x05A423BB - BASE; // 1 = explosions do not throw the player around
static const unsigned P_FINDER = 0x1D99, BIT_FINDER = 0x04; // in the player

static const unsigned ADD_RESPECT_RVA  = 0x009E1960 - BASE; // cdecl(player, points, why)
static const unsigned RESPECT_SUM_RVA  = 0x0060DC40 - BASE; // points for all levels below this one
static const unsigned LEVELS_RVA       = 0x0060DC30 - BASE; // number of levels
static const unsigned UNLOCKED_AT_RVA  = 0x0060DD30 - BASE; // level that offers this entry (hash), 0 = none
static const unsigned P_RESPECT = 0x1ED0, P_IN_LEVEL = 0x1ED4, P_LEVEL = 0x1ED8;

// Four kinds of collectibles with up to 20 each.
static const unsigned COLLECT_RVA = 0x048A7370 - BASE, KIND_SIZE = 0x148, KIND_COUNT = 0x140;
static const unsigned C_SIZE = 0x10, C_FOUND = 0x08, C_ICON = 0x0C; // at 0 the handle
static const unsigned ICONS_RVA = 0x056C7424 - BASE; // lists of map icons, by kind of icon
static const unsigned OBJECT_FROM_HANDLE_RVA = 0x0047EE60 - BASE, OBJECT_TABLE_RVA = 0x061EE7E0 - BASE;
static const unsigned OBJECT_FILTER_RVA = 0x06634924 - BASE, BEING_DELETED_RVA = 0x00852A40 - BASE;
static const unsigned O_POSITION = 0x40;

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static std::mutex     g_lock; // guards g_progress
static Progress       g_progress = {};

Progress ReadProgress()
{
    std::lock_guard<std::mutex> guard(g_lock);
    return g_progress;
}

// ---- Upgrades ----

static unsigned Count()
{
    const unsigned count = At<unsigned>(g_base, COUNT_RVA);
    return count <= MAX_ENTRIES ? count : 0;
}

static unsigned char* EntryAt(unsigned index)
{
    return At<unsigned char*>(g_base, TABLE_IN_CODE_RVA) + index * ENTRY_SIZE;
}

static bool InstalledDlc(unsigned char* e)
{
    return At<int>(e, E_IS_DLC) != 1
        || ((bool (__cdecl*)(int))(g_base + OWNS_DLC_RVA))(At<signed char>(e, E_DLC));
}

static bool IsUpgrade(unsigned char* e)
{
    if (At<int>(e, E_PRICE) <= 0) return false;
    for (const unsigned type : BETTER)
        if (At<unsigned>(e, E_TYPE) == type) return true;
    return false;
}

static bool OwnsType(unsigned type)
{
    for (unsigned i = 0; i < Count(); ++i)
        if (At<unsigned>(EntryAt(i), E_TYPE) == type && EntryAt(i)[E_OWNED]) return true;
    return false;
}

// The game applies what is in the queue as if it had just been bought.
static bool Queue(unsigned char* e)
{
    unsigned& queued = At<unsigned>(g_base, QUEUED_RVA);
    if (queued >= QUEUE_SIZE) return false;
    At<unsigned char**>(g_base, QUEUE_IN_CODE_RVA)[queued] = e;
    ++queued;
    return true;
}

void GetAllUpgrades()
{
    if (!GetCurrentPlayer()) return;
    int given = 0, left = 0;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (!IsUpgrade(e) || e[E_OWNED] || !InstalledDlc(e)) continue;
        if (!Queue(e)) { ++left; continue; }
        e[E_AVAILABLE] = 1;
        e[E_NEW] = 0;
        ++given;
    }
    Log("upgrades: %d given, %d did not fit", given, left);
}

void ResetAllUpgrades()
{
    if (!GetCurrentPlayer()) return;
    // While the game still gives some, they would come back.
    if (At<unsigned>(g_base, QUEUED_RVA) != 0) { Log("upgrades: not reset, the game is still giving some"); return; }
    int taken = 0;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (!IsUpgrade(e) || !e[E_OWNED] || At<int>(e, E_AUTO) != 0) continue;
        e[E_OWNED] = 0; // when a save is loaded, only the owned ones are applied
        ++taken;
    }
    Log("upgrades: %d taken away", taken);
}

static void TakeOver(unsigned type, const char* what)
{
    if (!GetCurrentPlayer()) return;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (At<unsigned>(e, E_TYPE) != type) continue;
        Log("takeover: %s, %s", what, Queue(e) ? "started" : "the game is busy");
        return;
    }
    Log("takeover: %s not found", what);
}
void TakeOverDistrict() { TakeOver(DISTRICT, "district"); }
void TakeOverCity()     { TakeOver(CITY, "city"); }

static Bought g_set[(int)UpgradeSetting::Count] = {};
static bool   g_restore[(int)UpgradeSetting::Count] = {}; // back to as bought
static bool   g_finder = false, g_finderOff = false;

void SetUpgrade(UpgradeSetting which, Bought value)
{
    static const char* const NAMES[] = { "nitrous", "no ragdoll" };
    static const char* const VALUES[] = { "as bought", "always", "never" };
    if (which >= UpgradeSetting::Count || value > Bought::Never) return;
    g_set[(int)which] = value;
    g_restore[(int)which] = value == Bought::AsBought;
    Log("%s: %s", NAMES[(int)which], VALUES[(int)value]);
}

void SetCollectibleFinder(bool on)
{
    g_finder = on;
    g_finderOff = !on;
    Log("collectible finder: %s", on ? "on" : "off");
}

static void* FromHandle(const unsigned* handle);

static void ApplySwitches(unsigned char* player, bool coop)
{
    static bool wasCoop = false;
    if (coop && !wasCoop) {
        for (int i = 0; i < (int)UpgradeSetting::Count; ++i) g_restore[i] = g_set[i] != Bought::AsBought;
        g_finderOff = g_finder;
    }
    wasCoop = coop;

    const auto wanted = [&](UpgradeSetting which, auto bought, auto apply) {
        const Bought value = g_set[(int)which];
        if (!coop && value != Bought::AsBought) apply(value == Bought::Always);
        else if (g_restore[(int)which]) {
            g_restore[(int)which] = false;
            apply(bought());
        }
    };
    wanted(UpgradeSetting::NoRagdoll, [] { return OwnsType(NO_RAGDOLL); },
           [](bool on) { g_base[RAGDOLL_RVA] = on; });
    wanted(UpgradeSetting::Nitrous, [] {
        unsigned char* e = At<unsigned char*>(g_base, NITROUS_RVA);
        return e && e[E_OWNED];
    }, [](bool on) {
        unsigned handle[2];
        void* vehicle = GetCurrentVehicle(handle) ? FromHandle(handle) : nullptr;
        if (vehicle) ((void (__cdecl*)(void*, int))(g_base + SET_NITROUS_RVA))(vehicle, on);
    });

    unsigned char& bits = player[P_FINDER];
    if (g_finder && !coop) bits |= BIT_FINDER;
    else if (g_finderOff) {
        g_finderOff = false;
        if (!OwnsType(FINDER)) bits &= (unsigned char)~BIT_FINDER;
    }
}

// Test builds: to see what there is.
static void LogTable()
{
    static bool done = false;
    if (done || !Count()) return;
    done = true;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (At<int>(e, E_PRICE) <= 0 && At<unsigned>(e, E_TYPE) != DISTRICT && At<unsigned>(e, E_TYPE) != CITY) continue;
        Log("upgrade %u type %02X category %d price %d auto %d, owned %d, offered %d, level %d%s: %s", i,
            At<unsigned>(e, E_TYPE), At<int>(e, E_CATEGORY), At<int>(e, E_PRICE), At<int>(e, E_AUTO), e[E_OWNED],
            e[E_AVAILABLE], ((int (__cdecl*)(unsigned))(g_base + UNLOCKED_AT_RVA))(At<unsigned>(e, E_HASH)),
            IsUpgrade(e) ? "" : ", left out", PlainText(At<const wchar_t*>(e, E_SHOWN)).c_str());
    }
}

// ---- Respect ----

typedef void (__cdecl *AddRespectFn)(void* player, int points, int why);
static AddRespectFn g_originalAdd = nullptr;
static float g_gain = 1.0f;
static bool  g_suspended = false;

static void __cdecl AddRespectDetour(void* player, int points, int why)
{
    if (points > 0 && g_gain != 1.0f && !g_suspended && player == GetCurrentPlayer()) {
        points = (int)(points * g_gain + 0.5f);
        if (points < 1) points = 1;
    }
    g_originalAdd(player, points, why);
}

void StartUpgradeHook(unsigned char* exeBase)
{
    g_base = exeBase;
    void* target = exeBase + ADD_RESPECT_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&AddRespectDetour, (void**)&g_originalAdd);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("respect hook: %s", MH_StatusToString(s));
}

void SetRespectGain(float factor)
{
    if (!(factor >= 0.1f && factor <= 10.0f)) return;
    g_gain = factor;
    Log("respect gain: x%.2f", factor);
}

static int Levels() { return ((int (__cdecl*)())(g_base + LEVELS_RVA))(); }
static int SumBelow(int level) { return ((int (__cdecl*)(int))(g_base + RESPECT_SUM_RVA))(level); }

void SetRespectLevel(int shown)
{
    unsigned char* player = GetCurrentPlayer();
    const int level = shown - 1;
    if (!player || !g_originalAdd || level < 0 || level >= Levels()) return;
    int& points = At<int>(player, P_RESPECT);
    int& inside = At<int>(player, P_IN_LEVEL);
    int& now = At<int>(player, P_LEVEL);
    Log("respect: level %d to %d, points %d, %d in the level", now + 1, shown, points, inside);
    if (level > now) {
        // As earned, so the game offers the upgrades of every level on the way.
        const int missing = SumBelow(level) - SumBelow(now) - inside;
        if (missing > 0) g_originalAdd(player, missing, 1);
    } else {
        now = level;
        inside = 0;
        points = SumBelow(level);
        // What a higher level offers is only for sale again up there. Bought ones stay.
        for (unsigned i = 0; i < Count(); ++i) {
            unsigned char* e = EntryAt(i);
            if (IsUpgrade(e) && !e[E_OWNED] && At<int>(e, E_AUTO) == 0
                && ((int (__cdecl*)(unsigned))(g_base + UNLOCKED_AT_RVA))(At<unsigned>(e, E_HASH)) > level)
                e[E_AVAILABLE] = e[E_NEW] = 0;
        }
    }
    Log("respect: now level %d, points %d, %d in the level", now + 1, points, inside);
}

// ---- Collectibles ----

static void* FromHandle(const unsigned* handle)
{
    typedef void* (__thiscall *FindFn)(void* table, const unsigned* handle, void* filter);
    typedef char (__cdecl *DeletedFn)(void*);
    if (!handle[0] && !handle[1]) return nullptr;
    void* o = ((FindFn)(g_base + OBJECT_FROM_HANDLE_RVA))(g_base + OBJECT_TABLE_RVA, handle, g_base + OBJECT_FILTER_RVA);
    if (!o || (At<unsigned char>(o, 0x33) & 0x10) || ((DeletedFn)(g_base + BEING_DELETED_RVA))(o)) return nullptr;
    return o;
}

template <class F> static void EachCollectible(F f)
{
    for (int kind = 0; kind < 4; ++kind) {
        unsigned char* list = g_base + COLLECT_RVA + kind * KIND_SIZE;
        const int count = At<int>(list, KIND_COUNT);
        for (int i = 0; i < count && i < 20; ++i) f(kind, i, list + i * C_SIZE);
    }
}

// Test builds: whether the game knows a place for each, and what its map icon has.
static void LogCollectibles()
{
    int loaded = 0;
    EachCollectible([&](int kind, int i, unsigned char* c) {
        void* object = FromHandle((unsigned*)c);
        if (object) ++loaded;
        const Position p = object ? At<Position>(object, O_POSITION) : Position();
        Log("collectible %d/%d: handle %08X %08X, found %d, icon %d, %s %.1f %.1f %.1f", kind, i, At<unsigned>(c, 0),
            At<unsigned>(c, 4), c[C_FOUND], At<int>(c, C_ICON), object ? "at" : "not loaded", p.x, p.y, p.z);
    });
    static bool icons = false;
    if (!icons) for (int list = 0; list < 11; ++list) {
        unsigned char* first = At<unsigned char*>(g_base, ICONS_RVA + list * 4);
        unsigned char* icon = first;
        for (int n = 0; icon && n < 300; ++n) {
            EachCollectible([&](int kind, int i, unsigned char* c) {
                if (i >= 3 || !At<int>(c, C_ICON) || At<int>(c, C_ICON) != At<int>(icon, 8)) return;
                icons = true;
                char text[200] = {};
                for (int k = 3; k < 17; ++k) sprintf_s(text + strlen(text), 200 - strlen(text), " %08X", At<unsigned>(icon, k * 4));
                Log("icon of %d/%d in list %d:%s", kind, i, list, text);
            });
            icon = At<unsigned char*>(icon, 4);
            if (icon == first) break;
        }
    }
    Log("collectibles: %d loaded", loaded);
}

static bool Closest(const Position& here, Position& to)
{
    float best = 1e30f;
    EachCollectible([&](int, int, unsigned char* c) {
        void* object = c[C_FOUND] ? nullptr : FromHandle((unsigned*)c);
        if (!object) return;
        const Position p = At<Position>(object, O_POSITION);
        const float x = p.x - here.x, y = p.y - here.y, z = p.z - here.z, far_ = x * x + y * y + z * z;
        if (!(far_ < best)) return;
        best = far_;
        to = p;
    });
    return best < 1e30f;
}

void GoToCollectible()
{
    unsigned char* player = GetCurrentPlayer();
    if (!player) return;
    LogCollectibles();
    Position to = {};
    if (!Closest(At<Position>(player, O_POSITION), to)) return;
    to.y += 1.0f;
    RequestTeleport(to);
}

void UpdateUpgrades(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    g_suspended = coop;
    if (!g_base || !player) return;
    LogTable();
    ApplySwitches(player, coop);
    static ULONGLONG last = 0;
    if (GetTickCount64() - last < 500) return;
    last = GetTickCount64();
    Progress p = {};
    p.levels = Levels();
    p.level = At<int>(player, P_LEVEL) + 1;
    EachCollectible([&](int, int, unsigned char* c) { ++p.collectibles; p.found += c[C_FOUND] != 0; });
    Position to;
    p.near_ = Closest(At<Position>(player, O_POSITION), to);
    std::lock_guard<std::mutex> guard(g_lock);
    g_progress = p;
}
