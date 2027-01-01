// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string.h>
#include "MinHook.h"
#include "body.h"
#include "bridge.h"
#include "cheats.h"
#include "suits.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned PUT_ON_RVA   = 0x00823FB0 - BASE; // cdecl(customization, item, wear option, variant, 0, 0)
static const unsigned WEARS_RVA    = 0x008206A0 - BASE; // cdecl(out worn, customization, slot)
static const unsigned REMEMBER_RVA = 0x00821A30 - BASE; // cdecl(list, out number, room, customization, out DLC bits)
static const unsigned RESTORE_RVA  = 0x008246B0 - BASE; // cdecl(customization, list, number, 0), takes the rest off
static const unsigned SOUND_RVA    = 0x00552B90 - BASE; // cdecl(), sound of the clothes
static const unsigned BUSY_RVA     = 0x009EFF90 - BASE; // cdecl(customization, -1), still loading clothes?
static const unsigned OWNS_DLC_RVA = 0x004821F0 - BASE; // cdecl(number)
static const unsigned TEXT_RVA     = 0x00848FE0 - BASE; // cdecl(hash)
// The table of all clothes, read from the code that finds one by its name (add eax, table).
static const unsigned ITEMS_IN_CODE_RVA = 0x00827278 - BASE;
static const unsigned ITEM_COUNT_RVA    = 0x056E2F08 - BASE;
static const unsigned I_SIZE = 0x7C, I_NAME = 0x08, I_TEXT = 0x14, I_SLOT = 0x20;
static const unsigned I_OPTIONS = 0x24, I_OPTION_COUNT = 0x28, I_VARIANTS = 0x2C, I_VARIANT_COUNT = 0x30, I_DLC = 0x78;
static const unsigned OPTION_SIZE = 0x28;
static const int SUIT_SLOT = 0x13;
static const unsigned P_CUSTOMIZATION = 0x2088, O_HANDLE = 0x08;

// What the save has for one piece of clothing. Names as hashes.
namespace { struct Piece { unsigned item, variant; int slot; unsigned rest[11]; }; }
static_assert(sizeof(Piece) == 0x38, "as in the game");
static const int ROOM = 32; // 24 in the game, 32 with the Limit Adjuster
static const int DLC_BYTES = 32;

typedef void (__cdecl* RememberFn)(Piece*, int*, int, void*, unsigned char*);
static RememberFn g_originalRemember = nullptr;

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }
template <class R, class... A> static R Call(unsigned rva, A... args);

static unsigned char* g_base = nullptr;
static std::mutex g_listLock;
static std::vector<Suit> g_suits;         // 0 = his own clothes
static std::vector<int>  g_items;         // index in the game's table, same order
static std::atomic<int>  g_shown(0);      // for the menu: worn, or about to be
static std::atomic<bool> g_loading(false);

static int       g_wanted = 0;
static bool      g_waiting = false;
static ULONGLONG g_since = 0;

static std::recursive_mutex g_ownLock; // guards these, the game saves on another thread perhaps
static int           g_worn = 0;       // 0 = his own clothes
static bool          g_bare = false, g_undress = false; // nothing on, or about to be
static bool          g_kept = false; // made again while bare: g_own is given back if he comes without clothes
static void*         g_customization = nullptr;
static Piece         g_own[ROOM];
static int           g_ownCount = 0;
static unsigned char g_ownDlc[DLC_BYTES];

static unsigned g_player[2];
static int      g_again = 0; // put on again after the game gave him his own clothes

template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

std::vector<Suit> ReadSuits() { std::lock_guard<std::mutex> guard(g_listLock); return g_suits; }
int CurrentSuit() { return g_shown; }
void SuitsAfterLoad() { g_loading = true; }

static unsigned char* ItemAt(int i) { return At<unsigned char*>(g_base, ITEMS_IN_CODE_RVA + 1) + i * I_SIZE; }

static void* InSuitSlot(void* customization) // the item, null without a suit
{
    void** worn = nullptr;
    return Call<bool>(WEARS_RVA, &worn, customization, SUIT_SLOT) && worn ? worn[0] : nullptr;
}

static bool StillOn(void* customization) { return g_worn && InSuitSlot(customization) == ItemAt(g_items[g_worn]); }

void Undress() { std::lock_guard<std::recursive_mutex> guard(g_ownLock); g_undress = true; }

bool IsBare() { std::lock_guard<std::recursive_mutex> guard(g_ownLock); return g_bare; }

void Dress()
{
    std::lock_guard<std::recursive_mutex> guard(g_ownLock);
    g_undress = false;
    if (!g_bare) return;
    g_bare = false;
    Log("clothes: %d pieces back on", g_ownCount);
    Call<void>(RESTORE_RVA, g_customization, (void*)g_own, g_ownCount, 0);
}

void SuitsNewPlayer()
{
    std::lock_guard<std::recursive_mutex> guard(g_ownLock);
    g_kept = g_ownCount > 0 && (g_bare || g_kept);
    g_bare = g_undress = false;
}

// ---- Naked ----

// Streaking, passers-by and his face ask this. Somebody else's body wears nothing of the
// player's own, and the game would take it for naked.
static const unsigned IS_NAKED_RVA = 0x006B7DE0 - BASE; // cdecl(human, bare chest is enough or not)
typedef unsigned (__cdecl* IsNakedFn)(void* human, int chest);
static IsNakedFn g_originalIsNaked = nullptr;
static std::atomic<int> g_naked((int)Naked::AsHeIs);

static unsigned __cdecl IsNakedDetour(void* human, int chest)
{
    if (!human || human != GetCurrentPlayer() || IsCoop()) return g_originalIsNaked(human, chest);
    const Naked n = (Naked)g_naked.load();
    if (n == Naked::Always) return 1;
    if (n == Naked::Never || IsBare()) return 0;
    return g_originalIsNaked(human, chest);
}

void CountAsNaked(Naked n)
{
    g_naked = (int)n;
    Log("counts as naked: %s", n == Naked::Always ? "always" : n == Naked::Never ? "never" : "as he is");
}

// ---- The save ----

// The game asks this for the save and for checkpoints. They get his own clothes, not the suit.
static void __cdecl RememberDetour(Piece* list, int* number, int room, void* customization, unsigned char* dlc)
{
    std::lock_guard<std::recursive_mutex> guard(g_ownLock);
    if (g_ownCount > room || !g_ownCount || !(g_kept || (customization == g_customization && (g_bare || StillOn(customization))))) {
        g_originalRemember(list, number, room, customization, dlc);
        return;
    }
    if (g_kept) {
        g_originalRemember(list, number, room, customization, dlc);
        if (*number) return;
    }
    memset(list, 0, room * sizeof(Piece));
    memcpy(list, g_own, g_ownCount * sizeof(Piece));
    *number = g_ownCount;
    for (int i = 0; dlc && i < DLC_BYTES; ++i)
        if (g_ownDlc[i]) dlc[i] |= g_ownDlc[i];
    static int logged = 0;
    if (logged++ < 20) Log("suit: the game saves the player's own clothes (%d pieces)", g_ownCount);
}

void StartSuits(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Suits)) return;
    // Other mods change numbers further on in these, so only the start is checked, and not
    // together with the other probes.
    static const unsigned char REMEMBER[] = { 0x83, 0xEC, 0x08, 0x8B, 0x44, 0x24, 0x14 };
    const unsigned char* restore = exeBase + RESTORE_RVA;
    if (memcmp(exeBase + REMEMBER_RVA, REMEMBER, sizeof(REMEMBER)) != 0 || restore[0] != 0x81 || restore[1] != 0xEC
        || exeBase[ITEMS_IN_CODE_RVA] != 0x05) {
        TurnOff(Feature::Suits, "Another mod changed the same part of the game");
        return;
    }
    void* target = exeBase + REMEMBER_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&RememberDetour, (void**)&g_originalRemember);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("clothes hook: %s", MH_StatusToString(s));
    if (s == MH_OK) {
        target = exeBase + IS_NAKED_RVA;
        s = MH_CreateHook(target, (void*)&IsNakedDetour, (void**)&g_originalIsNaked);
        if (s == MH_OK) s = MH_EnableHook(target);
        Log("naked hook: %s", MH_StatusToString(s));
    }
    if (s != MH_OK) TurnOff(Feature::Suits, "A hook failed");
}

// ---- List ----

static void Load()
{
    const int count = At<int>(g_base, ITEM_COUNT_RVA);
    if (count <= 0) return;
    std::vector<Suit> suits(1, Suit{ "Your own clothes", true });
    std::vector<std::string> names(1);
    std::vector<int> items(1, -1);
    for (int i = 0; i < count && i < 10000; ++i) {
        unsigned char* item = ItemAt(i);
        if (At<int>(item, I_SLOT) != SUIT_SLOT || !At<const char*>(item, I_NAME)) continue;
        const std::string name = At<const char*>(item, I_NAME);
        const int options = At<int>(item, I_OPTION_COUNT), variants = At<int>(item, I_VARIANT_COUNT);
        const unsigned dlc = At<unsigned char>(item, I_DLC);
        const bool owned = Call<bool>(OWNS_DLC_RVA, dlc);
        const wchar_t* shown = Call<const wchar_t*>(TEXT_RVA, At<unsigned>(item, I_TEXT));
        Suit one;
        one.label = shown ? PlainText(shown) : std::string();
        if (one.label.empty() || one.label[0] == '!') one.label = name;
        // Matt's fight also swaps the skeleton for the first one, the other has no head.
        one.usable = owned && options > 0 && variants > 0 && name != "Bahamut Suit" && name != "Cyrus Suit";
        Log("suit %d item %d %s \"%s\": %d wear options, %d variants, dlc %d%s", (int)suits.size(), i, name.c_str(),
            one.label.c_str(), options, variants, dlc, one.usable ? "" : ", left out");
        suits.push_back(one);
        names.push_back(name);
        items.push_back(i);
    }
    const std::vector<Suit> plain = suits;
    for (size_t i = 1; i < suits.size(); ++i) // the same name twice: add the internal one
        for (size_t k = 1; k < suits.size(); ++k)
            if (i != k && plain[k].label == plain[i].label && plain[i].label != names[i]) {
                suits[i].label += " (" + names[i] + ")";
                break;
            }
    Log("suits: %d of %d pieces of clothing", (int)suits.size() - 1, count);
    g_items = items;
    std::lock_guard<std::mutex> guard(g_listLock);
    g_suits = suits;
}

// ---- On and off ----

static int Remember(void* customization, Piece* list, unsigned char* dlc)
{
    int number = 0;
    g_originalRemember(list, &number, ROOM, customization, dlc);
    return number;
}

static bool Same(const Piece* a, int countA, const Piece* b, int countB)
{
    if (countA != countB) return false;
    for (int i = 0; i < countA; ++i) { // the order can differ
        bool found = false;
        for (int k = 0; k < countB && !found; ++k)
            found = a[i].item == b[k].item && a[i].variant == b[k].variant && a[i].slot == b[k].slot;
        if (!found) return false;
    }
    return true;
}

static bool PutOn(void* customization, int index)
{
    unsigned char* item = ItemAt(g_items[index]);
    for (int i = 0; i < At<int>(item, I_OPTION_COUNT); ++i) // the first one that fits, as the game does
        if (Call<bool>(PUT_ON_RVA, customization, (void*)item, (void*)(At<unsigned char*>(item, I_OPTIONS) + i * OPTION_SIZE),
                       At<void*>(item, I_VARIANTS), 0, 0)) {
            Call<void>(SOUND_RVA);
            return true;
        }
    return false;
}

static void Forget(const char* why)
{
    Log("suit: %s", why);
    g_worn = 0;
    g_ownCount = 0;
    if (!g_waiting) g_wanted = g_shown = 0;
}

static void TakeOff(void* customization)
{
    if (!g_worn) return;
    WatchDeleted("own clothes after a suit");
    Call<void>(RESTORE_RVA, customization, (void*)g_own, g_ownCount, 0);
    Call<void>(SOUND_RVA);
    Forget("off, own clothes back");
}

static void Change(unsigned char* player, void* customization)
{
    g_waiting = false;
    g_again = 0;
    if (!g_wanted) { TakeOff(customization); return; }
    const bool first = !g_worn;
    if (first) {
        memset(g_ownDlc, 0, sizeof(g_ownDlc));
        g_ownCount = Remember(customization, g_own, g_ownDlc);
        if (g_ownCount <= 0) { Forget("the player's clothes are not loaded yet"); return; }
    }
    const std::string name = g_suits[g_wanted].label; // only this thread changes the list
    Log("suit %d %s: putting on, own clothes %d pieces", g_wanted, name.c_str(), g_ownCount);
    if (!PutOn(customization, g_wanted)) {
        Log("suit %s: the game did not put it on", name.c_str());
        g_wanted = g_shown = g_worn;
        return;
    }
    g_worn = g_wanted;
    g_customization = customization;
    memcpy(g_player, &At<unsigned>(player, O_HANDLE), sizeof(g_player));
}

// The suit is gone though nobody chose that.
static void Gone(void* customization)
{
    if (g_loading) { Forget("off after a load"); return; }
    Piece now[ROOM + ROOM];
    int count = Remember(customization, now, nullptr);
    if (Same(now, count, g_own, g_ownCount)) { // a mission gave him his clothes back
        if (++g_again > 3) { Forget("off, the game keeps taking it off"); return; }
        Log("suit: the game gave the own clothes back, putting it on again");
        if (!PutOn(customization, g_worn)) Forget("the game did not put it on again");
        return;
    }
    // Something else was put on, in a shop for example. Without the rest of his clothes
    // he would stand there half naked.
    if (!InSuitSlot(customization)) {
        const int before = count;
        for (int i = 0; i < g_ownCount && count < ROOM; ++i) {
            bool taken = false;
            for (int k = 0; k < before; ++k) taken = taken || now[k].slot == g_own[i].slot;
            if (!taken) now[count++] = g_own[i];
        }
        Log("suit: other clothes were put on, %d own pieces back", count - before);
        if (count > before) Call<void>(RESTORE_RVA, customization, (void*)now, count, 0);
    }
    Forget("off, other clothes were put on");
}

// Nothing on, for the body of somebody else. True while that is so.
static bool Bare(void* customization, ULONGLONG now)
{
    static int count = -1, again = 0;
    static ULONGLONG same = 0, last = 0;
    Piece worn[ROOM];
    static ULONGLONG naked = 0;
    if (g_kept) {
        if (Remember(customization, worn, nullptr)) { g_kept = false; naked = 0; }
        else if (!naked) { naked = now; return true; }
        else if (now - naked < 5000) return true;
        else {
            Log("clothes: he came back without any, %d pieces given back", g_ownCount);
            Call<void>(RESTORE_RVA, customization, (void*)g_own, g_ownCount, 0);
            naked = now;
            return true;
        }
    }
    if (g_undress) { // his clothes come after him, so wait until nothing changes any more
        const int wearing = Remember(customization, worn, nullptr);
        if (wearing != count) { count = wearing; same = now; }
        if (!wearing || now - same < 2000 || Call<bool>(BUSY_RVA, customization, -1)) return true;
        memset(g_ownDlc, 0, sizeof(g_ownDlc));
        g_ownCount = Remember(customization, g_own, g_ownDlc);
        g_customization = customization;
        g_undress = false;
        g_bare = true;
        g_worn = g_wanted = g_shown = 0;
        g_waiting = false;
        again = 0;
        last = now;
        count = -1;
        Log("clothes: off for the other body, %d pieces remembered", g_ownCount);
        Call<void>(RESTORE_RVA, customization, (void*)g_own, 0, 0);
        return true;
    }
    if (!g_bare) return false;
    if (now - last < 500 || again >= 5) return true;
    last = now;
    const int wearing = Remember(customization, worn, nullptr);
    if (!wearing) return true;
    Log("clothes: the game put %d pieces on, off again", wearing);
    Call<void>(RESTORE_RVA, customization, (void*)g_own, 0, 0);
    ++again;
    return true;
}

void WearSuit(int index)
{
    if (g_bare || g_undress) { Log("suit: not with the body of somebody else"); return; }
    if (index < 0 || index >= (int)g_suits.size() || !g_suits[index].usable) return;
    g_wanted = g_shown = index;
    g_waiting = true;
    g_since = GetTickCount64();
}

void UpdateSuits(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player) return;
    if (g_suits.empty()) Load();
    void* customization = At<void*>(player, P_CUSTOMIZATION);
    if (!customization || g_suits.empty()) return;

    std::lock_guard<std::recursive_mutex> guard(g_ownLock);
    const ULONGLONG now = GetTickCount64();
    if (Bare(customization, now)) return;
    static ULONGLONG last = 0;
    if (g_worn && now - last >= 500) {
        last = now;
        if (customization != g_customization) Forget("off, another player character");
        else if (!StillOn(customization)) Gone(customization);
        else if (memcmp(g_player, &At<unsigned>(player, O_HANDLE), sizeof(g_player)) != 0) {
            Log("suit: still on after the player was created again");
            memcpy(g_player, &At<unsigned>(player, O_HANDLE), sizeof(g_player));
        }
    }
    static int ticks = 0; // with a player, so not while the game loads
    if (!g_loading) ticks = 0;
    else if (++ticks > 600) g_loading = false;

    if (coop) {
        g_waiting = false;
        TakeOff(customization);
        return;
    }
    // Wait until the choice stands still and the last clothes are loaded.
    if (!g_waiting || now - g_since < 600) return;
    if (Call<bool>(BUSY_RVA, customization, -1) && now - g_since < 10000) return;
    Change(player, customization);
}
