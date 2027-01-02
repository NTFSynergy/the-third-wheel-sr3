// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_internal.h" // ShadeVertsLinearColorGradientKeepAlpha
#include "armory.h"
#include "avatar.h"
#include "bridge.h"
#include "cheats.h"
#include "city.h"
#include "menu.h"
#include "menu_font.h"
#include "pad.h"
#include "settings.h"
#include "homies.h"
#include "people_test.h"
#include "body.h"
#include "suits.h"
#include "voice.h"
#include "showroom.h"
#include "tables.h"
#include "teleport.h"
#include "upgrades.h"
#include "vehicles.h"
#include "version_check.h"
#include "weapons.h"
#include "world.h"

// Sizes are for a 720 pixel high screen and multiplied by g_scale.
static float   g_scale = 1.0f;
static ImFont* g_heading = NULL;
static ImFont* g_body = NULL;
static ImFont* g_small = NULL;

static const ImU32 PANEL    = IM_COL32(11, 8, 16, 245);
static const ImU32 PURPLE   = IM_COL32(138, 31, 192, 255);
static const ImU32 GOLD     = IM_COL32(245, 190, 62, 255);
static const ImU32 GOLD_TOP = IM_COL32(255, 226, 145, 255);
static const ImU32 GOLD_LOW = IM_COL32(190, 124, 22, 255);
static const ImU32 INK      = IM_COL32(18, 8, 26, 255);
static const ImU32 LIGHT    = IM_COL32(230, 226, 236, 255);
static const ImU32 DIM      = IM_COL32(164, 154, 178, 255);
static const ImU32 SHADOW   = IM_COL32(0, 0, 0, 170);

static const float EDGE_TOP = 430.0f, EDGE_BOTTOM = 550.0f; // panel width there
static const float LIST_TOP = 172.0f, ROW = 44.0f, ROW_STEP = 47.0f;
static const int   VISIBLE = 10;
static const float RIGHT = 26.0f;   // margin on the right
static const float VALUE = 176.0f;  // width of the "< value >" area

void LoadMenuFonts(float screenHeight)
{
    g_scale = screenHeight / 720.0f;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->Clear();
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    const auto add = [&](float size) {
        return atlas->AddFontFromMemoryTTF((void*)MENU_FONT, sizeof(MENU_FONT),
                                           floorf(size * g_scale), &config);
    };
    g_body = add(23.0f);
    g_heading = add(58.0f);
    g_small = add(17.0f);
}

// ---- Keys. Polled, because the game may not get key messages at all. ----

static bool g_opened = false; // no frame since the menu was opened

// Edge on press; with repeat also while held.
struct KeyState { bool was; double next; };
static bool Edge(KeyState& key, bool down, bool repeat)
{
    const double now = ImGui::GetTime();
    bool hit = false;
    if (g_opened && down) { key.was = true; key.next = now + 0.35; } // held since before, a trigger for example
    if (down && !key.was) { hit = true; key.next = now + 0.35; }
    else if (down && repeat && now >= key.next) { hit = true; key.next = now + 0.07; }
    key.was = down;
    return hit;
}

// For the search.
static bool Typed(int key, bool focused, bool repeat = false)
{
    static KeyState keys[256] = {};
    return Edge(keys[key], focused && (GetAsyncKeyState(key) & 0x8000), repeat);
}

static bool Pressed(MenuKey key, bool focused, bool repeat = false)
{
    static KeyState keys[MENU_KEYS] = {};
    return Edge(keys[(int)key], focused && (KeyHeld(key) || PadHolds(key)), repeat);
}

// ---- List of rows. One section is drawn per frame. ----

enum Section { PLAYER, WEAPONS, VEHICLES, HOMIES, WORLD, CITY, TELEPORT, NOTORIETY, SECTIONS };
static const char* const SECTION_NAMES[] = {
    "Player", "Weapons", "Vehicles", "Homies", "World", "City", "Teleport", "Notoriety"
};
ONE_FOR_EACH(SECTION_NAMES, SECTIONS);

struct Action { int step; bool use; };

static struct {
    ImDrawList* draw;
    float right, bottom;          // screen size
    int   index;                  // row being added
    int   selected[SECTIONS], first[SECTIONS], count[SECTIONS];
    int   section;
    int   step;                   // left / right this frame
    bool  enter, click, mouseMoved;
    std::string search;
    const char* help;             // for the selected row
    bool  pad;                    // the controller was used last
} L;

static float EdgeAt(float y) // left edge of the panel
{
    return L.right - (EDGE_TOP + (EDGE_BOTTOM - EDGE_TOP) * y / L.bottom) * g_scale;
}

static std::string Upper(const char* s)
{
    std::string out(s);
    for (char& c : out) c = (char)toupper((unsigned char)c);
    return out;
}

static float Width(ImFont* font, float size, const char* s)
{
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, s).x;
}

// Vertically centred on y, made smaller if it would be wider than room.
static void Text(ImFont* font, float x, float y, ImU32 color, const char* s, float room,
                 float align = 0.0f, bool shadow = false)
{
    float size = font->FontSize;
    float width = Width(font, size, s);
    if (width > room) { size *= room / width; width = room; }
    const ImVec2 at(floorf(x + (room - width) * align), floorf(y - size * 0.5f));
    if (shadow)
        L.draw->AddText(font, size, ImVec2(at.x + 2 * g_scale, at.y + 2 * g_scale), SHADOW, s);
    L.draw->AddText(font, size, at, color, s);
}

static void Triangle(float x, float y, float size, ImU32 color) // negative size points left
{
    L.draw->AddTriangleFilled(ImVec2(x - size * 0.5f, y - fabsf(size) * 0.62f),
                              ImVec2(x + size * 0.5f, y),
                              ImVec2(x - size * 0.5f, y + fabsf(size) * 0.62f), color);
}

static bool Contains(const char* text, const std::string& upperPart)
{
    return Upper(text).find(upperPart) != std::string::npos;
}

enum class Kind { Toggle, Push, Step };

static Feature g_needed = Feature::Core; // by the rows drawn now
struct Need {
    explicit Need(Feature f) : before(g_needed) { g_needed = f; }
    ~Need() { g_needed = before; }
    Feature before;
};

static Action Row(const char* name, Kind kind, const char* value, bool on, const char* help)
{
    Action action = { 0, false };
    if (!L.search.empty() && !Contains(name, L.search) && !(help && Contains(help, L.search)))
        return action;
    const bool clash = !Works(g_needed);
    if (clash) {
        kind = Kind::Push;
        value = "Clash";
        on = false;
        help = "Another mod changed this part of the game. See the log";
    }
    const int i = L.index++;
    const int line = i - L.first[L.section];
    if (line < 0 || line >= VISIBLE) return action;

    const float S = g_scale;
    const float top = (LIST_TOP + line * ROW_STEP) * S, bottom = top + ROW * S;
    const float middle = (top + bottom) * 0.5f;
    const float end = L.right - RIGHT * S;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool over = mouse.y >= top && mouse.y < bottom && mouse.x >= EdgeAt(mouse.y);
    if (over && (L.mouseMoved || L.click)) L.selected[L.section] = i;
    const bool selected = L.selected[L.section] == i;

    if (selected) {
        L.help = help;
        const float out = 34 * S, cap = 12 * S;
        const float x0 = EdgeAt(top) - out, x1 = EdgeAt(bottom) - out;
        L.draw->AddQuadFilled(ImVec2(x0, top), ImVec2(L.right + 2, top),
                              ImVec2(L.right + 2, bottom), ImVec2(x1, bottom), PURPLE);
        L.draw->AddQuadFilled(ImVec2(x0, top), ImVec2(x0 + cap, top),
                              ImVec2(x1 + cap, bottom), ImVec2(x1, bottom), GOLD);
        action.step = L.step;
        action.use = L.enter || (kind == Kind::Toggle && L.step != 0);
    }

    const float x = EdgeAt(middle) + (selected ? 6 : 34) * S;
    const float side = kind == Kind::Step ? VALUE * S : 84 * S;
    Text(g_body, x, middle, selected ? IM_COL32_WHITE : LIGHT, Upper(name).c_str(),
         end - side - 12 * S - x, 0.0f, true);

    const std::string shown = Upper(value);
    if (kind == Kind::Step) {
        const float left = end - side;
        const ImU32 color = selected ? GOLD_TOP : GOLD;
        Triangle(left + 9 * S, middle, -13 * S, color);
        Triangle(end - 9 * S, middle, 13 * S, color);
        Text(g_body, left + 24 * S, middle, color, shown.c_str(), side - 48 * S, 0.5f);
        if (over && L.click && mouse.x >= left) action.step = mouse.x < left + side * 0.5f ? -1 : 1;
    } else {
        const ImVec2 a(end - side, middle - 15 * S), b(end, middle + 15 * S);
        if (on) L.draw->AddRectFilled(a, b, GOLD);
        else    L.draw->AddRect(a, b, selected ? GOLD_TOP : IM_COL32(120, 104, 140, 255), 0, 0, S);
        Text(g_small, a.x + 4 * S, middle, on ? INK : selected ? IM_COL32_WHITE : LIGHT,
             shown.c_str(), side - 8 * S, 0.5f);
        if (over && L.click) action.use = true;
    }
    if (clash) action = { 0, false };
    return action;
}

static bool Toggle(const char* name, bool on, const char* help = NULL)
{
    return Row(name, Kind::Toggle, on ? "On" : "Off", on, help).use;
}

static bool Push(const char* name, const char* verb, const char* help = NULL)
{
    static ImGuiID lastId = 0;
    static double  lastTime = -10.0;
    const ImGuiID id = ImHashStr(name);
    const bool done = id == lastId && ImGui::GetTime() - lastTime < 0.8;
    if (!Row(name, Kind::Push, done ? "Done" : verb, done, help).use) return false;
    lastId = id;
    lastTime = ImGui::GetTime();
    return true;
}

// Returns -1, 0 or 1.
static int Step(const char* name, const char* value, const char* help = NULL)
{
    return Row(name, Kind::Step, value, false, help).step;
}

// Steps through fixed choices. True when changed.
static bool Choice(const char* name, int& current, const char* const* names, int count,
                   const char* help = NULL)
{
    const int step = Step(name, names[current], help);
    current = (current + step + count) % count;
    return step != 0;
}

template <int N> static bool Choice(const char* name, int& current, const char* const (&names)[N], const char* help = NULL)
{
    return Choice(name, current, names, N, help);
}

// ---- What is switched on, and remembering it ----

static const float INTERFACE[] = { 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
static const float GAINS[] = { 1.0f, 1.5f, 2.0f, 3.0f, 0.25f, 0.5f };

static struct {
    unsigned flags = 0;           // CheatFlag
    unsigned bits = 0;            // PLAYER_*
    int  taken = 2, dealt = 2;    // damage, in halves
    bool halt = false;
    bool super = false;           // not remembered
    float world[(int)WorldSetting::Count] = { 1, 1, 1, 1, 1, 1 }; // only the last one is remembered
    bool cool = false; // weapons
    int  dual = 0, nitrous = 0, ragdoll = 0; // Bought
    bool finder = false;
    bool noRegen = false;
    int  noResist = 0;            // not remembered
    int  neverHated = 0;
    int  gain = 0;                // index in GAINS
    int  rate = 0;                // index in RATE; not remembered
    bool glass = false, noFlip = false, tyres = false;
    int  power = 0, speed = 0;    // index in POWER and TOP; not remembered
    std::vector<Settings::Place> places;
    bool protect = false;         // allies
    bool freeze = false;          // timers; not remembered
    bool coordinates = false;     // on screen
    std::string keys[MENU_KEYS];  // as the settings file has them
    int  where = 0;               // new vehicles: 0 in front, 1 garage
    int  away = 1;                // index in METRES
} M;

static const int METRES[] = { 5, 8, 12, 20, 30 };

struct RememberedFlag { unsigned mask; bool Settings::*value; };
static const RememberedFlag FLAGS[] = {
    { FLAG_SPRINT,         &Settings::sprint },
    { FLAG_AMMO,           &Settings::ammo },
    { FLAG_UNLIMITED_CLIP, &Settings::noReload },
    { FLAG_BLOODY_MESS,    &Settings::bloodyMess },
    { FLAG_VEHICLE_NO_DMG, &Settings::vehicleNoDamage },
};
static const RememberedFlag BITS[] = {
    { PLAYER_INVULNERABLE, &Settings::godMode },
    { PLAYER_NEVER_DIE,    &Settings::neverDie },
};

static std::string g_saved; // the settings file as last read or written

static Settings Current()
{
    Settings s;
    for (const RememberedFlag& f : FLAGS) s.*f.value = (M.flags & f.mask) != 0;
    for (const RememberedFlag& b : BITS)  s.*b.value = (M.bits & b.mask) != 0;
    s.haltNotoriety = M.halt;
    s.protectAllies = M.protect;
    s.noOverheating = M.cool;
    s.dualWield = M.dual;
    s.nitrous = M.nitrous;
    s.noRagdoll = M.ragdoll;
    s.finder = M.finder;
    s.noRegen = M.noRegen;
    s.neverHated = M.neverHated != 0;
    s.respectGain = GAINS[M.gain];
    s.interfaceSpeed = M.world[(int)WorldSetting::Interface];
    s.bulletproofGlass = M.glass;
    s.noFlipping = M.noFlip;
    s.strongTyres = M.tyres;
    s.places = M.places;
    s.toGarage = M.where == 1;
    s.coordinates = M.coordinates;
    for (int i = 0; i < MENU_KEYS; ++i) s.keys[i] = M.keys[i];
    s.distance = METRES[M.away];
    s.damageTaken = M.taken * 0.5f;
    s.damageDealt = M.dealt * 0.5f;
    s.cheats = ReadWantedCheats();
    s.detailedLog = DetailedLog();
    return s;
}

void StartMenu()
{
    const Settings s = LoadSettings();
    bool complete = true; // are all the keys in the file, for somebody who wants to change them?
    for (int i = 0; i < MENU_KEYS; ++i) {
        complete = complete && !s.keys[i].empty();
        M.keys[i] = s.keys[i].empty() ? KeyDefault(i) : s.keys[i];
    }
    SetKeys(M.keys);
    M.coordinates = s.coordinates;
    for (const RememberedFlag& f : FLAGS)
        if (s.*f.value) { M.flags |= f.mask; PostCommand(Command::CheatFlagOn, (int)f.mask); }
    for (const RememberedFlag& b : BITS)
        if (s.*b.value) { M.bits |= b.mask; PostCommand(Command::PlayerBitOn, (int)b.mask); }
    if (s.protectAllies) { M.protect = true; PostCommand(Command::ProtectAlliesOn); }
    const struct { bool on; bool& mine; VehicleSetting which; } car[] = {
        { s.bulletproofGlass, M.glass,  VehicleSetting::BulletproofGlass },
        { s.noFlipping,       M.noFlip, VehicleSetting::NoFlipping },
        { s.strongTyres,      M.tyres,  VehicleSetting::StrongTyres },
    };
    for (const auto& c : car)
        if (c.on) { c.mine = true; PostCommand(Command::Vehicle, (int)c.which, 1.0f); }
    M.places = s.places;
    if (s.dualWield) { M.dual = s.dualWield; PostCommand(Command::DualWield, M.dual); }
    if (s.nitrous) { M.nitrous = s.nitrous; PostCommand(Command::Nitrous, M.nitrous); }
    if (s.noRagdoll) { M.ragdoll = s.noRagdoll; PostCommand(Command::NoRagdoll, M.ragdoll); }
    if (s.neverHated) { M.neverHated = 1; PostCommand(Command::NeverHated, 1); }
    if (s.noRegen) { M.noRegen = true; PostCommand(Command::NoRegeneration, 1); }
    if (s.finder) { M.finder = true; PostCommand(Command::CollectibleFinder, 1); }
    for (int i = 1; i < CountOf(GAINS); ++i)
        if (s.respectGain == GAINS[i]) { M.gain = i; PostCommand(Command::RespectGain, 0, GAINS[i]); }
    for (const float speed : INTERFACE)
        if (speed != 1.0f && s.interfaceSpeed == speed) {
            M.world[(int)WorldSetting::Interface] = speed;
            PostCommand(Command::World, (int)WorldSetting::Interface, speed);
        }
    if (s.noOverheating) { M.cool = true; PostCommand(Command::Weapon, (int)WeaponSetting::NoOverheating, 1.0f); }
    if (s.haltNotoriety) { M.halt = true; PostCommand(Command::HaltNotorietyOn); }
    M.taken = (int)(s.damageTaken * 2.0f + 0.5f);
    M.dealt = (int)(s.damageDealt * 2.0f + 0.5f);
    if (M.taken != 2) PostCommand(Command::DamageTaken, 0, M.taken * 0.5f);
    if (M.dealt != 2) PostCommand(Command::DamageDealt, 0, M.dealt * 0.5f);
    M.where = s.toGarage ? 1 : 0;
    for (int i = 0; i < IM_ARRAYSIZE(METRES); ++i)
        if (METRES[i] == s.distance) M.away = i;
    SetWantedCheats(s.cheats);
    g_saved = complete ? FormatSettings(Current()) : "";
}

void SaveMenuIfChanged()
{
    const Settings now = Current();
    const std::string text = FormatSettings(now);
    if (text == g_saved) return;
    g_saved = text;
    SaveSettings(now);
}

// ---- Sections ----

static void FlagToggle(const char* name, unsigned mask, const char* help = NULL)
{
    unsigned& flags = M.flags;
    if (!Toggle(name, (flags & mask) != 0, help)) return;
    flags ^= mask;
    PostCommand((flags & mask) ? Command::CheatFlagOn : Command::CheatFlagOff, (int)mask);
}

static void BitToggle(const char* name, unsigned mask, const char* help = NULL)
{
    unsigned& bits = M.bits;
    if (!Toggle(name, (bits & mask) != 0, help)) return;
    bits ^= mask;
    PostCommand((bits & mask) ? Command::PlayerBitOn : Command::PlayerBitOff, (int)mask);
}

// For what cannot be undone: has to be pressed twice.
void CloseMenu(); // overlay.cpp

static bool Sure(const char* name, const char* verb, const char* help)
{
    static ImGuiID asked = 0;
    static double  since = -10.0;
    const ImGuiID id = ImHashStr(name);
    const bool sure = id == asked && ImGui::GetTime() - since < 3.0;
    if (!Row(name, Kind::Push, sure ? "Sure?" : verb, sure, help).use) return false;
    asked = sure ? 0 : id;
    since = ImGui::GetTime();
    return sure;
}

static void BoughtChoice(const char* name, int& value, Command command, const char* help)
{
    static const char* const NAMES[] = { "As bought", "Always", "Never" };
    if (Choice(name, value, NAMES, help)) PostCommand(command, value);
}

static void Multiplier(const char* name, Command command, int& halves, int maxHalves)
{
    char text[8];
    snprintf(text, sizeof(text), "x%.1f", halves * 0.5f);
    const int step = Step(name, text, "x1.0 is normal");
    if (!step) return;
    halves = (halves + step + maxHalves + 1) % (maxHalves + 1);
    PostCommand(command, 0, halves * 0.5f);
}

static int FindCheat(const std::vector<GameCheat>& cheats, const char* name)
{
    for (int i = 0; i < (int)cheats.size(); ++i)
        if (cheats[i].name == name && cheats[i].usable) return i;
    return -1;
}

// One of several cheats, or none of them.
static void CheatChoice(const char* name, const std::vector<GameCheat>& cheats,
                        const std::vector<int>& options, const char* none, const char* help)
{
    if (options.empty()) return;
    const int count = (int)options.size() + 1; // 0 = none
    int active = 0;
    for (int k = 1; k < count; ++k)
        if (cheats[options[k - 1]].on) active = k;
    const int step = Step(name, active ? cheats[options[active - 1]].name.c_str() : none, help);
    if (!step) return;
    if (active) PostCommand(Command::GameCheatOff, options[active - 1]);
    const int next = (active + step + count) % count;
    if (next) PostCommand(Command::GameCheatOn, options[next - 1]);
}

static void CheatList(const std::vector<GameCheat>& cheats, CheatKind kind, const char* verb,
                      float spawnDistance = 0.0f)
{
    for (int i = 0; i < (int)cheats.size(); ++i)
        if (cheats[i].kind == kind && cheats[i].usable && Push(cheats[i].label.c_str(), verb))
            PostCommand(Command::GameCheatOn, i, spawnDistance);
}

// The rest of the game's own cheats, each in the section it belongs to.
static const struct { const char* name; const char* label; Section section; const char* help; } PLACES[] = {
    { "R-E-S-P-E-C-T",      "Add respect",        PLAYER,   "100,000 points. Respect gain counts for it too" },
    { "All Weapons",        "Weapon set",         WEAPONS,  "What the game's All Weapons cheat gives, not all below" },
    { "Michael Bay Mode",   "Michael Bay mode",   WEAPONS,  "All explosions are bigger, not only yours" },
    { "Fixer Up",           "Repair",             VEHICLES, "Your current vehicle" },
    { "InfiniteMass",       "Infinite mass",      VEHICLES, "Pushes everything out of the way" },
    { "No Hud",             "Hide HUD",           WORLD,    NULL },
    { "Low Gravity",        "Low gravity",        WORLD,    NULL },
    { "Elevator to Heaven", "Elevator to heaven", WORLD,    "Dead bodies rise into the air" },
    { "Raining Peds",       "Raining peds",       WORLD,    "People fall from the sky" },
    { "Ped War",            "Ped war",            WORLD,    "Everybody attacks you on sight" },
    { "Drunk",              "Drunk peds",         WORLD,    NULL },
    { "Evil Cars",          "Evil cars",          WORLD,    "Civilian cars try to run you over" },
};

// Names not listed above, for example from other mods, go to World.
static void CheatRows(const std::vector<GameCheat>& cheats, Section section)
{
    for (int i = 0; i < (int)cheats.size(); ++i) {
        const GameCheat& c = cheats[i];
        if (c.kind != CheatKind::Other || !c.usable) continue;
        if (c.name == "Tiny Player" || c.name == "Giant Player") continue; // Player size
        const char* label = c.name.c_str();
        const char* help = NULL;
        Section place = WORLD;
        for (const auto& p : PLACES)
            if (c.name == p.name) { label = p.label; help = p.help; place = p.section; }
        if (place != section) continue;
        if (c.toggle) {
            if (Toggle(label, c.on, help))
                PostCommand(c.on ? Command::GameCheatOff : Command::GameCheatOn, i);
        } else if (Push(label, "Use", help)) {
            PostCommand(Command::GameCheatOn, i);
        }
    }
}

static void DrawSuits()
{
    const Need need(Feature::Suits);
    const std::vector<Suit> suits = ReadSuits();
    if (suits.size() < 2) return;
    if (CurrentBody() || AvatarWanted()) { // stays in the list, so the rows below do not move
        Row("Full suit", Kind::Push, "Hidden", false, AvatarWanted() ? "Not as Bahamut"
            : "Not while you play as somebody. A suit that is on stays on underneath");
        return;
    }
    static int suit = 0;
    static double chosen = -1.0;
    if (ImGui::GetTime() - chosen > 0.5) suit = CurrentSuit(); // the game can take it off
    static std::string help;
    help = suit ? suits[suit].label + ". Comes off when you load" : "Replaces all your clothes. The save keeps your own clothes";
    const int count = (int)suits.size(), step = Step("Full suit", suits[suit].label.c_str(), help.c_str());
    if (!step) return;
    do suit = (suit + step + count) % count; while (!suits[suit].usable);
    chosen = ImGui::GetTime();
    PostCommand(Command::Suit, suit);
}

static void DrawPlayer(const std::vector<GameCheat>& cheats)
{
    BitToggle("God mode", PLAYER_INVULNERABLE, UpgradesStopDamage() ? "Your upgrades stop damage too, see Damage upgrades"
        : "Only you. Vehicles have their own No damage");
    BitToggle("Never die", PLAYER_NEVER_DIE, "You take damage but survive it");
    FlagToggle("Infinite sprint", FLAG_SPRINT);
    if (Toggle("Super powered", M.super, "Runs faster, cars do not knock you over")) {
        M.super = !M.super;
        PostCommand(Command::SuperPowered, M.super);
    }
    FlagToggle("Pratfalls", FLAG_PRATFALLS, "Click with fists out to fall over");
    if (Push("Refill health", "Refill")) PostCommand(Command::RefillHealth);
    {
        const Need need(Feature::Upgrades);
        if (Toggle("No health regeneration", M.noRegen, "Your health does not come back by itself")) {
            M.noRegen = !M.noRegen;
            PostCommand(Command::NoRegeneration, M.noRegen);
        }
    }
    {
        const Need need(Feature::Upgrades);
        static const char* const DAMAGE[] = { "As bought", "Ignored" };
        if (Choice("Damage upgrades", M.noResist, DAMAGE, "The last of each kind stops all of its damage. Ignored: as without them"))
            PostCommand(Command::IgnoreResistance, M.noResist);
    }
    Multiplier("Damage taken", Command::DamageTaken, M.taken, 10);
    Multiplier("Damage dealt", Command::DamageDealt, M.dealt, 20);
    std::vector<int> sizes;
    for (const char* name : { "Tiny Player", "Giant Player" }) {
        const int i = FindCheat(cheats, name);
        if (i >= 0) sizes.push_back(i);
    }
    CheatChoice("Player size", cheats, sizes, "Normal", NULL);
    {
        const Need need(Feature::Voice);
        static int voice = 0;
        static double chosen = -1.0;
        if (ImGui::GetTime() - chosen > 0.5) voice = CurrentVoice(); // the game may not have had it
        std::vector<const char*> names;
        for (int i = 0; i < VoiceCount(); ++i) names.push_back(VoiceName(i));
        if (Choice("Voice", voice, names.data(), (int)names.size(), "What you shout while playing, not the talking in missions")) {
            chosen = ImGui::GetTime();
            PostCommand(Command::Voice, voice);
        }
    }
    DrawSuits();
    {
        const Need need(Feature::Body);
        if (AvatarWanted()) Row("Play as", Kind::Push, "Hidden", false, "Not as Bahamut");
        else {
            static int body = 0;
            static double chosen = -1.0;
            if (ImGui::GetTime() - chosen > 0.5) body = ChosenBody();
            std::vector<const char*> names;
            for (int i = 0; i < BodyCount(); ++i) names.push_back(BodyName(i));
            const bool waits = ChosenBody() != CurrentBody();
            if (Choice("Play as", body, names.data(), (int)names.size(),
                       BodyWaitsForShop() ? "You are yourself in the shop or scene, and change again after it"
                       : waits ? "Changing, get out of the vehicle if you are in one" : "Experimental, may crash: use a separate save. Yourself in clothes shops and some cutscenes, off after a load")) {
                chosen = ImGui::GetTime();
                PostCommand(Command::Body, body);
            }
        }
        if (ChosenBody()) Row("Bahamut", Kind::Push, "Hidden", false, "Not while you play as somebody");
        else if (Toggle("Bahamut", AvatarWanted(), AvatarWanted() && !AvatarOn() ? "Loading, get out of the vehicle if you are in one"
                        : "Test, may crash: the giant from the fight with Matt Miller. Sword or fists with attack, stomp, flames and dash with the buttons for grenades and vehicles. Off after a load, in clothes shops and some cutscenes"))
            PostCommand(Command::Avatar, !AvatarWanted());
    }
    {
        const Need need(Feature::Suits);
        static const char* const NAKED[] = { "As you are", "Never", "Always" }; // as in Naked
        static int naked = 0;
        if (Choice("Counts as naked", naked, NAKED, "For Streaking and how people react. As you are: not while you play as somebody"))
            PostCommand(Command::CountAsNaked, naked);
    }
    static const int CASH[] = { 10000, 100000, 1000000 };
    static const char* const CASH_NAMES[] = { "Cash $10,000", "Cash $100,000", "Cash $1,000,000" };
    ONE_FOR_EACH(CASH_NAMES, CountOf(CASH));
    for (int i = 0; i < CountOf(CASH); ++i)
        if (Push(CASH_NAMES[i], "Add", "The game stops at $20,000,000")) PostCommand(Command::AddCash, CASH[i]);
    { const Need need(Feature::Upgrades); BoughtChoice("Stay on your feet", M.ragdoll, Command::NoRagdoll, "No ragdoll: explosions do not throw you around"); }
    CheatRows(cheats, PLAYER);

    // From here on the save changes for good.
    const Need need(Feature::Upgrades);
    static const char* const GAIN_NAMES[] = { "Normal", "x1.5", "x2", "x3", "x0.25", "x0.5" };
    ONE_FOR_EACH(GAIN_NAMES, CountOf(GAINS));
    if (Choice("Respect gain", M.gain, GAIN_NAMES, "Changes how much respect you earn from now on"))
        PostCommand(Command::RespectGain, 0, GAINS[M.gain]);
    const Progress now = ReadProgress();
    if (now.levels > 0) {
        static int level = 0;
        if (level < 1 || level > now.levels) level = now.level;
        char text[8];
        static char help[80];
        snprintf(text, sizeof(text), "%d", level);
        snprintf(help, sizeof(help), "You are at %d of %d. Confirm with the row below", now.level, now.levels);
        if (const int step = Step("New respect level", text, help)) level = (level - 1 + step + now.levels) % now.levels + 1;
        if (Sure("Set new respect level", "Set", "Changes the save for good. Upgrades you bought stay"))
            PostCommand(Command::RespectLevel, level);
    }
    if (Sure("Get all upgrades", "Get", "Free. Changes the save for good. No cars, clothes, cribs"))
        PostCommand(Command::GetAllUpgrades);
    if (Sure("Reset all upgrades", "Reset", "For good. The last ones end with a save and a load"))
        PostCommand(Command::ResetAllUpgrades);
}

static void DrawWeapons(const std::vector<GameCheat>& cheats)
{
    FlagToggle("Infinite ammo", FLAG_AMMO, "Grenades too");
    { const Need need(Feature::Armory); if (Push("Refill ammo", "Refill", "Everything you carry")) PostCommand(Command::RefillAmmo); }
    FlagToggle("No reload", FLAG_UNLIMITED_CLIP, "Shoots on without reloading");
    {
        const Need need(Feature::FireRate);
        if (Toggle("No overheating", M.cool, "Guns of vehicles too")) {
            M.cool = !M.cool;
            PostCommand(Command::Weapon, (int)WeaponSetting::NoOverheating, M.cool ? 1.0f : 0.0f);
        }
    }
    {
        const Need need(Feature::DualWield);
        BoughtChoice("Dual wield", M.dual, Command::DualWield, "Pistols, SMGs and whatever else the game allows");
    }
    static const char* const RATE_NAMES[] = { "Normal", "x1.5", "x2", "x3", "x5" };
    static const float RATE[] = { 1.0f, 1.5f, 2.0f, 3.0f, 5.0f };
    ONE_FOR_EACH(RATE_NAMES, CountOf(RATE));
    {
        const Need need(Feature::FireRate);
        if (Choice("Fire rate", M.rate, RATE_NAMES, "How fast you shoot. Guns of vehicles too"))
            PostCommand(Command::Weapon, (int)WeaponSetting::FireRate, RATE[M.rate]);
    }
    FlagToggle("One-hit kills", FLAG_GOLDEN_GUN, "With weapons, not with your fists");
    FlagToggle("Bloody mess", FLAG_BLOODY_MESS, "Everyone who is killed bursts");
    CheatRows(cheats, WEAPONS);
    const std::vector<ArmoryWeapon> weapons = ReadArmory();
    for (int i = 0; i < (int)weapons.size(); ++i)
        if (Push(weapons[i].label.c_str(), "Give", weapons[i].usual ? NULL : "Not from the original game"))
            PostCommand(Command::GiveWeapon, i);
    if (weapons.empty()) CheatList(cheats, CheatKind::Weapon, "Give");
}

static void CarToggle(const char* name, bool& on, VehicleSetting which, const char* help)
{
    if (!Toggle(name, on, help)) return;
    on = !on;
    PostCommand(Command::Vehicle, (int)which, on ? 1.0f : 0.0f);
}

static void DrawVehicles(const std::vector<GameCheat>& cheats)
{
    static const char* const HELP = "Your current vehicle and every one you get into";
    FlagToggle("No damage", FLAG_VEHICLE_NO_DMG, HELP);
    FlagToggle("Smash other cars", FLAG_VEHICLE_SMASH, "Your vehicle crushes the ones it hits");
    {
        const Need need(Feature::Driving);
        CarToggle("Bulletproof glass", M.glass, VehicleSetting::BulletproofGlass, HELP);
        CarToggle("No flat tyres", M.tyres, VehicleSetting::StrongTyres, "One that is flat already gets the vehicle repaired");
        if (Push("Back on its wheels", "Flip", "The vehicle you are in, or were in last")) PostCommand(Command::FlipVehicle);
        CarToggle("Resist flipping", M.noFlip, VehicleSetting::NoFlipping, HELP);
        static const char* const POWER_NAMES[] = { "Normal", "x1.5", "x2", "x3", "x5" };
        static const float POWER[] = { 1.0f, 1.5f, 2.0f, 3.0f, 5.0f };
        ONE_FOR_EACH(POWER_NAMES, CountOf(POWER));
        if (Choice("Engine power", M.power, POWER_NAMES, HELP))
            PostCommand(Command::Vehicle, (int)VehicleSetting::EnginePower, POWER[M.power]);
        static const char* const TOP_NAMES[] = { "Normal", "x1.25", "x1.5", "x2", "x3" };
        static const float TOP[] = { 1.0f, 1.25f, 1.5f, 2.0f, 3.0f };
        ONE_FOR_EACH(TOP_NAMES, CountOf(TOP));
        if (Choice("Top speed", M.speed, TOP_NAMES, "Raises the limit. Engine power gets you there"))
            PostCommand(Command::Vehicle, (int)VehicleSetting::TopSpeed, TOP[M.speed]);
    }
    { const Need need(Feature::Upgrades); BoughtChoice("Nitrous", M.nitrous, Command::Nitrous, "Speed boost for the vehicle you are in"); }
    CheatRows(cheats, VEHICLES);
    const Need need(Feature::Spawning);
    static const char* const WHERE[] = { "In front", "Garage" };
    // In step with METRES.
    static const char* const AWAY[] = { "5 m", "8 m", "12 m", "20 m", "30 m" };
    ONE_FOR_EACH(AWAY, CountOf(METRES));
    Choice("Deliver to", M.where, WHERE, "Where the vehicles below go");
    if (M.where == 0) Choice("Spawn distance", M.away, AWAY, "Step aside before spawning a second one");
    CheatList(cheats, CheatKind::Vehicle, M.where == 0 ? "Spawn" : "Store",
              M.where == 0 ? (float)METRES[M.away] : 0.0f);
    const std::vector<ExtraVehicle> extra = ReadShowroom();
    for (int i = 0; i < (int)extra.size(); ++i)
        if (Push(extra[i].label.c_str(), M.where == 0 ? "Spawn" : "Store", "Extra: no cheat for it, may be odd"))
            PostCommand(Command::GiveVehicle, i, M.where == 0 ? (float)METRES[M.away] : 0.0f);
}

static bool Offer(const char* name, const char* verb, const char* help, bool full, const char* fullHelp)
{
    if (!full) return Push(name, verb, help);
    Row(name, Kind::Push, "Full", false, fullHelp);
    return false;
}

static const char* HelpFor(const std::string& person)
{
    if (person == "Dysfunctional Tiger") return "Follows you. The game has no animations for a walking tiger";
    if (person == "Saints gang member") return "Follows you. The game picks one from your gang";
    return "Follows you, usually armed. Zombies and brutes fight with their hands";
}

static void DrawHomies()
{
    const Need need(Feature::Homies);
    if (!Works(Feature::Homies)) { Row("Homies", Kind::Push, "", false, NULL); return; }
    const std::vector<Homie> homies = ReadHomies();
    if (homies.empty()) return;
    const Party party = ReadParty();
    static char help[80];
    const bool full = party.now >= party.limit;
    snprintf(help, sizeof(help), "%d of %d follow you", party.now, party.limit);
    static char fullHelp[80];
    snprintf(fullHelp, sizeof(fullHelp), "%d of %d follow you already, send somebody home first", party.now, party.limit);
    for (const Follower& f : party.followers)
        if (Push(("Send home: " + f.name).c_str(), "Send", "Leaves you, the others stay")) PostCommand(Command::SendHome, (int)f.id);
    if (Push("Send everybody home", "Send", help)) PostCommand(Command::SendAllHome);
    if (DetailedLog()) { // for finding out whom to leave out of the list
        const PeopleTest test = ReadPeopleTest();
        static char about[120];
        if (!test.total) snprintf(about, sizeof(about), "Stand still, flat open ground, 15 m free ahead. Takes long");
        else snprintf(about, sizeof(about), "%d of %d, %d do not follow, %d unarmed. Stand still", test.done, test.total, test.stay, test.unarmed);
        if (Toggle("Test everybody", test.running, about)) PostCommand(Command::TestPeople, !test.running);
    }
    static const char* const LIMIT_NAMES[] = { "As in game", "4", "5" };
    static const int LIMIT[] = { 0, 4, 5 };
    ONE_FOR_EACH(LIMIT_NAMES, CountOf(LIMIT));
    static int limit = 0;
    if (Choice("Follower limit", limit, LIMIT_NAMES, "3 in the game, and it has no room for more than 5. Its screen shows 3"))
        PostCommand(Command::FollowerLimit, LIMIT[limit]);
    for (int i = 0; i < (int)homies.size(); ++i)
        if (homies[i].usable && !homies[i].here && Offer(homies[i].label.c_str(), "Call", "Appears next to you and follows you", full, fullHelp))
            PostCommand(Command::CallHomie, i);
    for (const Person& p : ReadPeopleList())
        if (Offer(p.label.c_str(), "Spawn", HelpFor(p.label), full, fullHelp)) PostCommand(Command::SpawnGuard, p.index);
}

// One of several factors of the game's own value.
template <int N> static void Factor(const char* name, WorldSetting which, const float (&values)[N], const char* const (&names)[N],
                                   const char* help)
{
    const Need need(Feature::World);
    float& mine = M.world[(int)which];
    int at = 0;
    while (at < N - 1 && values[at] != mine) ++at;
    if (!Choice(name, at, names, help)) return;
    mine = values[at];
    PostCommand(Command::World, (int)which, mine);
}

static void DrawWorld(const std::vector<GameCheat>& cheats)
{
    std::vector<int> weather;
    for (int i = 0; i < (int)cheats.size(); ++i)
        if (cheats[i].kind == CheatKind::Weather && cheats[i].usable && cheats[i].toggle) weather.push_back(i);
    CheatChoice("Weather", cheats, weather, "As in game", "As in game: changes by itself");

    const int clock = ReadClock();
    char text[8] = "--:--";
    if (clock >= 0) snprintf(text, sizeof(text), "%02d:%02d", clock / 60 % 24, clock % 60);
    const TimeStage stage = ReadTimeStage();
    static char help[40];
    snprintf(help, sizeof(help), stage.count ? "Part of the day %d of %d" : "", stage.index + 1, stage.count);
    { const Need need(Feature::World); if (const int step = Step("Time of day", text, help)) PostCommand(Command::StepTimeStage, step); }

    static const char* const PEDS[] = { "Normal", "Zombies", "Mascots", "Pimps and hos" };
    static int peds = 0;
    if (Choice("Pedestrian type", peds, PEDS, "Only for those who appear from now on")) PostCommand(Command::PedType, peds);
    {
        const Need need(Feature::World);
        static const char* const HATE[] = { "As in the story", "Never" };
        if (Choice("Passers-by hate you", M.neverHated, HATE, "Late in the story some attack you. Never: the story itself stays as it is"))
            PostCommand(Command::NeverHated, M.neverHated);
    }
    static const char* const CROWD_NAMES[] = { "Normal", "x1.5", "x2", "x3", "None", "Half" };
    static const float CROWD[] = { 1.0f, 1.5f, 2.0f, 3.0f, 0.0f, 0.5f };
    Factor("Crowd size", WorldSetting::Pedestrians, CROWD, CROWD_NAMES, "At most 150 in all. None: nobody in the distance either");
    Factor("Traffic", WorldSetting::Traffic, CROWD, CROWD_NAMES, "Takes a while. None: no cars in the distance either");
    static const char* const PATROL_NAMES[] = { "Normal", "None" };
    static const float PATROL[] = { 1.0f, 0.0f };
    Factor("Police patrols", WorldSetting::Police, PATROL, PATROL_NAMES, "None: only those who chase you still come");
    Factor("Gang patrols", WorldSetting::Gangs, PATROL, PATROL_NAMES, "None: only those who chase you still come");
    // Right goes faster from normal, left slower.
    static const char* const SPEED_NAMES[] = { "Normal", "125%", "150%", "200%", "25%", "50%", "75%" };
    static const float SPEED[] = { 1.0f, 1.25f, 1.5f, 2.0f, 0.25f, 0.5f, 0.75f };
    Factor("Game speed", WorldSetting::GameSpeed, SPEED, SPEED_NAMES, "Slow or fast motion");
    static const char* const INTERFACE_NAMES[] = { "Normal", "150%", "200%", "300%", "400%" };
    Factor("Interface speed", WorldSetting::Interface, INTERFACE, INTERFACE_NAMES, "Animations of the game's own screens, such as the phone and upgrades");
    {
        const Need need(Feature::Allies);
        if (Toggle("Protect allies", M.protect, "Followers, and whom activities and most missions tell you to defend")) {
            M.protect = !M.protect;
            PostCommand(M.protect ? Command::ProtectAlliesOn : Command::ProtectAlliesOff);
        }
    }
    {
        const Need need(Feature::Timers);
        if (Toggle("Freeze timers", M.freeze, "Only where running out of time means failing")) {
            M.freeze = !M.freeze;
            PostCommand(M.freeze ? Command::FreezeTimersOn : Command::FreezeTimersOff);
        }
    }
    CheatRows(cheats, WORLD);
}

static void DrawCity()
{
    {
        const Need need(Feature::City);
        const bool ready = CityReady() || !Works(Feature::City);
        for (int i = 0; i < CityPartCount(); ++i) {
            const CityPart& part = GetCityPart(i);
            int choice = ReadCityPart(i);
            if (!ready) Row(part.name, Kind::Push, "Mission", false, "Not during a mission");
            else if (!CityPartYours(i) && Works(Feature::City)) Row(part.name, Kind::Push, "Not yours", false, "Needs the crib");
            else {
                const int level = CityPartLevel(i);
                static std::string help[20]; // the one of the selected row is drawn later
                if (level > 0 && i < CountOf(help)) help[i] = std::string(part.help) + ". Yours is level " + std::to_string(level);
                if (Choice(part.name, choice, part.choices, part.count, level > 0 && i < CountOf(help) ? help[i].c_str() : part.help)) RequestCityPart(i, choice);
            }
        }
    }
    const Need need(Feature::Upgrades);
    // No "Sure?" here: the game opens its map, and asks there once a district is chosen.
    if (Push("Take over a district", "Map", "Pick it on the map. The game asks, then it is for good")) {
        PostCommand(Command::TakeOverDistrict);
        CloseMenu(); // the map needs the input
    }
    if (Sure("Take over the city", "All", "For good: every district, and the achievements with it"))
        PostCommand(Command::TakeOverCity);
}

static const char* Coordinates(const Position& p, int row) // the help line keeps the pointer
{
    static char texts[MAX_PLACES][48];
    char (&text)[48] = texts[row];
    snprintf(text, sizeof(text), "%.0f / %.0f / %.0f", p.x, p.y, p.z);
    return text;
}

static void SavePlace(const Position& p)
{
    if ((int)M.places.size() >= MAX_PLACES) return;
    char name[16];
    for (int n = 1; ; ++n) { // the first free number
        snprintf(name, sizeof(name), "Place %d", n);
        bool taken = false;
        for (const Settings::Place& other : M.places) taken = taken || other.name == name;
        if (!taken) break;
    }
    M.places.push_back({ name, p.x, p.y, p.z });
}

// While a teleport is on its way the game would ignore the next one.
static bool GoRow(const char* name, const char* help)
{
    if (!TeleportBusy()) return Push(name, "Go", help);
    Row(name, Kind::Push, "Wait", false, "Until you have arrived");
    return false;
}

static void FinderRow()
{
    const Need need(Feature::Upgrades);
    if (!Toggle("Collectible finder", M.finder, "On the minimap. For the phone's map: its Collectibles filter")) return;
    M.finder = !M.finder;
    PostCommand(Command::CollectibleFinder, M.finder);
}

static void DrawTeleport()
{
    if (!Works(Feature::Teleport)) {
        { const Need need(Feature::Teleport); Row("Teleport", Kind::Push, "", false, NULL); }
        FinderRow();
        return;
    }
    Position here, last;
    if (!ReadPosition(here)) return;
    if (Push("Save this place", "Save", "Rename places in TheThirdWheel.ini")) SavePlace(here);
    static char now[80];
    snprintf(now, sizeof(now), "Also with the menu closed. Now %.0f / %.0f / %.0f", here.x, here.y, here.z);
    if (Toggle("Show coordinates", M.coordinates, now)) M.coordinates = !M.coordinates;
    if (ReadLastPosition(last) && GoRow("Go back", "Where you were before")) RequestTeleport(last);
    if (!HasWaypoint()) Row("Map waypoint", Kind::Push, "None", false, "Mark a place on the game's map first");
    else if (GoRow("Map waypoint", "The road closest to it")) RequestWaypointTeleport();
    {
        const Need need(Feature::Upgrades);
        const Progress now = ReadProgress();
        static const char* const KINDS[] = { "Any", "Drug packages", "Money pallets", "Sex dolls", "Photo ops" };
        ONE_FOR_EACH(KINDS, CountOf(now.found));
        static const int PHOTO_OPS = 4;
        static int kind = 0;
        Choice("Collectible type", kind, KINDS, "Which ones the row below looks for");
        static char help[80];
        snprintf(help, sizeof(help), "You have %d of %d%s", now.found[kind], now.collectibles[kind],
                 now.near_[kind] && kind == PHOTO_OPS ? ". No fan there? Walk away and come back" : "");
        if (!now.near_[kind]) Row("Nearest collectible", Kind::Push, "None", false, help);
        else if (GoRow("Nearest collectible", help)) PostCommand(Command::GoToCollectible, kind);
    }
    FinderRow();
    static const char* const USES[] = { "Go there", "Delete" };
    static int use = 0;
    if (!M.places.empty()) Choice("Saved places", use, USES, "What choosing one below does");
    else use = 0;
    for (int i = 0; i < (int)M.places.size(); ++i) {
        const Settings::Place& place = M.places[i];
        const Position p = { place.x, place.y, place.z };
        const bool chosen = use ? Push(place.name.c_str(), "Delete", Coordinates(p, i))
                                : GoRow(place.name.c_str(), Coordinates(p, i));
        if (!chosen) continue;
        if (use) {
            M.places.erase(M.places.begin() + i);
            use = 0; // one at a time, so nothing is lost by accident
            break;
        }
        RequestTeleport(p);
    }
}

static void DrawNotoriety()
{
    const Need need(Feature::Notoriety);
    bool& halt = M.halt;
    if (Toggle("No new notoriety", halt, "It can still fall")) {
        halt = !halt;
        PostCommand(halt ? Command::HaltNotorietyOn : Command::HaltNotorietyOff);
    }
    static const char* const GROUPS[] = { "Luchadores", "Deckers", "Morningstar", "Police" };
    for (int i = 0; i < 4; ++i) {
        const int level = ReadNotorietyLevel(i);
        char text[8] = "-";
        if (level >= 0) snprintf(text, sizeof(text), "%d", level);
        const int next = level + Step(GROUPS[i], text, "How much they are after you, 0 to 5");
        if (level >= 0 && next != level && next >= 0 && next <= 5)
            PostCommand(Command::SetNotoriety, i, (float)next);
    }
    if (Push("Clear all notoriety", "Clear", "Gangs and police to 0"))
        for (int i = 0; i < 4; ++i) PostCommand(Command::SetNotoriety, i, 0.0f);
}

// ---- Frame ----

static void SelectSection(int section)
{
    L.section = (section + SECTIONS) % SECTIONS;
    L.search.clear();
}

static void ReadInput(bool focused)
{
    const ImGuiIO& io = ImGui::GetIO();
    L.mouseMoved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
    L.click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (PadBusy()) L.pad = true;
    else if (L.mouseMoved || L.click) L.pad = false;
    L.enter = Pressed(MenuKey::Use, focused);
    L.step = (int)Pressed(MenuKey::Right, focused, true) - (int)Pressed(MenuKey::Left, focused, true);
    const int page = (int)Pressed(MenuKey::NextSection, focused) - (int)Pressed(MenuKey::PreviousSection, focused);
    if (page) SelectSection(L.section + page);

    // Typing searches the section.
    const size_t before = L.search.size();
    const bool combo = focused && ((GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_CONTROL)) & 0x8000);
    for (int key = '0'; key <= 'Z'; ++key) {
        if (key > '9' && key < 'A') continue;
        if (Typed(key, focused) && !combo && L.search.size() < 16) L.search += (char)key;
    }
    if (Typed(VK_SPACE, focused) && !L.search.empty() && L.search.size() < 16) L.search += ' ';
    if (Typed(VK_BACK, focused, true) && !L.search.empty()) L.search.pop_back();

    int& selected = L.selected[L.section];
    int& first = L.first[L.section];
    if (L.search.size() != before) {
        selected = first = 0;
        L.pad = false;
    }

    // Counts are from the last frame this section was drawn.
    const int count = L.count[L.section];
    const int move = (int)Pressed(MenuKey::Down, focused, true) - (int)Pressed(MenuKey::Up, focused, true);
    const bool toFirst = Pressed(MenuKey::First, focused), toLast = Pressed(MenuKey::Last, focused);
    if ((move || toFirst || toLast) && count > 0) {
        if (toFirst) selected = 0;
        else if (toLast) selected = count - 1;
        else selected = (selected + move + count) % count;
        if (selected < first) first = selected;
        if (selected >= first + VISIBLE) first = selected - VISIBLE + 1;
    }
    if (io.MouseWheel != 0.0f) {
        first -= (int)(io.MouseWheel * 3.0f);
        L.mouseMoved = true; // the row under the mouse changed
    }
    const int last = count > VISIBLE ? count - VISIBLE : 0;
    if (count > 0 && first > last) first = last;
    if (first < 0) first = 0;
    if (io.MouseWheel != 0.0f) {
        if (selected < first) selected = first;
        if (selected >= first + VISIBLE) selected = first + VISIBLE - 1;
    }
    g_opened = false;
}

static bool ArrowButton(float x, float y, float size)
{
    const float half = 17 * g_scale;
    const ImVec2 a(x - half, y - half), b(x + half, y + half), m = ImGui::GetIO().MousePos;
    const bool over = m.x >= a.x && m.x < b.x && m.y >= a.y && m.y < b.y;
    L.draw->AddRectFilled(a, b, over ? GOLD_TOP : GOLD);
    Triangle(x, y, size * g_scale, INK);
    return over && L.click;
}

// The game's background is tilted by 15 degrees, marks included.
static const float TILT_COS = 0.965926f, TILT_SIN = 0.258819f;

// Along the tilted lines (u, to the right) and across them (v, down).
static ImVec2 Tilted(const ImVec2& at, float u, float v)
{
    return ImVec2(at.x + u * TILT_COS + v * TILT_SIN, at.y - u * TILT_SIN + v * TILT_COS);
}

static void Mark(const MenuPicture& picture, const ImVec2& at, float height, float strength)
{
    const float h = height * 0.5f;
    if (picture.texture) {
        const float w = h * picture.aspect;
        L.draw->AddImageQuad(picture.texture, Tilted(at, -w, -h), Tilted(at, w, -h),
                             Tilted(at, w, h), Tilted(at, -w, h), ImVec2(0, 0), ImVec2(1, 0),
                             ImVec2(1, 1), ImVec2(0, 1), IM_COL32(255, 255, 255, (int)(16 * strength)));
        return;
    }
    const float w = h * 0.64f;
    L.draw->AddQuad(Tilted(at, 0, -h), Tilted(at, w, 0), Tilted(at, 0, h), Tilted(at, -w, 0),
                    IM_COL32(190, 150, 230, (int)(26 * strength)), 1.5f * g_scale);
    L.draw->AddQuadFilled(Tilted(at, 0, -h / 2), Tilted(at, w / 2, 0), Tilted(at, 0, h / 2),
                          Tilted(at, -w / 2, 0), IM_COL32(190, 150, 230, (int)(16 * strength)));
}

// As the game's bg_saints.vint_doc: 75 units in 10 seconds, up along the tilt.
// Spacing and mark size are those of the game's tile, ui_sr3_bg_tile.
static void DrawPattern(const MenuArt& art)
{
    const float S = g_scale;
    const float apart = 75.0f, line = 37.5f, height = 37.0f;
    // Two lines later the pattern repeats, so the jump back is not visible.
    const float scroll = (float)fmod(ImGui::GetTime() * 7.5, 2.0 * line);
    const ImVec2 origin(L.right, 0);

    for (int n = -5; n * line < 780.0f; ++n) {
        const int kind = n & 1;
        const MenuPicture& picture = art.marks[kind].texture ? art.marks[kind] : art.marks[!kind];
        for (int k = -11; k <= 1; ++k) {
            const float u = k * apart + (kind ? apart * 0.5f : 0.0f);
            const ImVec2 at = Tilted(origin, u * S, (n * line - scroll) * S);
            if (at.y < -30 * S || at.y > L.bottom + 30 * S) continue;
            // Fade out towards the slanted edge instead of being cut by it.
            const float room = (at.x - EdgeAt(at.y) - 32 * S) / (24 * S);
            if (room > 0.0f) Mark(picture, at, height * S, room < 1.0f ? room : 1.0f);
        }
    }
}

static void DrawPanel(const MenuArt& art)
{
    const float S = g_scale, top = EdgeAt(0), bottom = EdgeAt(L.bottom), strip = 11 * S;
    const float over = 2.0f; // past the screen, so its smoothed border is not visible
    L.draw->AddQuadFilled(ImVec2(top, -over), ImVec2(L.right + over, -over),
                          ImVec2(L.right + over, L.bottom + over), ImVec2(bottom, L.bottom + over), PANEL);
    DrawPattern(art);
    L.draw->AddQuadFilled(ImVec2(top, -over), ImVec2(top + strip, -over),
                          ImVec2(bottom + strip, L.bottom + over), ImVec2(bottom, L.bottom + over), GOLD);
}

static void DrawHeader(const MenuPicture& logo)
{
    const float S = g_scale, end = L.right - RIGHT * S;
    const float x = EdgeAt(80 * S) + 36 * S;
    float room = end - x;
    if (logo.texture) {
        float w = 84 * S * logo.aspect, h = 84 * S;
        if (w > 120 * S) { w = 120 * S; h = w / logo.aspect; }
        const float y = 54 * S;
        L.draw->AddImage(logo.texture, ImVec2(end - w, y - h / 2), ImVec2(end, y + h / 2));
        room -= w + 14 * S;
    }
    Text(g_small, x, 30 * S, DIM,
         MOD_STAGE[0] ? "THE THIRD WHEEL  " MOD_VERSION : "THE THIRD WHEEL", room);

    const std::string title = Upper(SECTION_NAMES[L.section]);
    float size = g_heading->FontSize;
    const float width = Width(g_heading, size, title.c_str());
    if (width > room) size *= room / width;
    const ImVec2 at(x, floorf(74 * S - size * 0.5f));
    L.draw->AddText(g_heading, size, ImVec2(at.x + 3 * S, at.y + 3 * S), SHADOW, title.c_str());
    const int from = L.draw->VtxBuffer.Size;
    L.draw->AddText(g_heading, size, at, IM_COL32_WHITE, title.c_str());
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(L.draw, from, L.draw->VtxBuffer.Size,
        ImVec2(at.x, at.y + size * 0.2f), ImVec2(at.x, at.y + size * 0.8f), GOLD_TOP, GOLD_LOW);

    const float y = 134 * S;
    char text[48];
    if (L.search.empty())
        snprintf(text, sizeof(text), "%d / %d   %s", L.section + 1, SECTIONS,
                 L.pad ? "LB / RB" : "TYPE TO SEARCH");
    else
        snprintf(text, sizeof(text), "SEARCH: %s_", L.search.c_str());
    Text(g_small, x, y, L.search.empty() ? DIM : GOLD_TOP, text, end - 84 * S - x);
    int go = 0;
    if (ArrowButton(end - 55 * S, y, -13)) go = -1;
    if (ArrowButton(end - 17 * S, y, 13)) go = 1;
    if (go) SelectSection(L.section + go);
}

static void DrawFooter()
{
    const float S = g_scale, end = L.right - RIGHT * S;
    const float x = EdgeAt(L.bottom) + 34 * S;
    if (L.help) Text(g_small, x, 662 * S, GOLD_TOP, L.help, end - x);

    const int flag = ReadSaveFlag();
    const char* status = flag == 1 ? "SAVE: MARKED AS CHEATED" : flag == 0 ? "SAVE: CLEAN" : "SAVE: UNKNOWN";
    Text(g_small, x, 692 * S, flag == 1 ? IM_COL32(255, 110, 110, 255) : LIGHT, status, 230 * S);
    const std::string close = L.pad ? "B: CLOSE" : Upper(KeyName(MenuKey::Open).c_str()) + ": CLOSE";
    Text(g_small, end - 160 * S, 692 * S, DIM, close.c_str(), 160 * S, 1.0f);
}

static void DrawScrollbar()
{
    const int count = L.count[L.section];
    if (count <= VISIBLE) return;
    const float S = g_scale, x = L.right - 9 * S;
    const float top = LIST_TOP * S, height = (VISIBLE * ROW_STEP - (ROW_STEP - ROW)) * S;
    const float thumb = ImMax(height * VISIBLE / count, 24 * S);
    const float y = top + (height - thumb) * L.first[L.section] / (count - VISIBLE);
    L.draw->AddRectFilled(ImVec2(x, top), ImVec2(x + 4 * S, top + height), IM_COL32(255, 255, 255, 30));
    L.draw->AddRectFilled(ImVec2(x, y), ImVec2(x + 4 * S, y + thumb), GOLD);
}

void MenuOpened() { g_opened = true; }

bool HudWanted()
{
    Position here;
    return M.coordinates && !IsCoop() && ReadPosition(here);
}

void DrawHud()
{
    Position here;
    if (!M.coordinates || IsCoop() || !ReadPosition(here)) return;
    const float S = g_scale, y = 18 * S;
    const float middle = ImGui::GetIO().DisplaySize.x * 0.5f;
    char text[80];
    snprintf(text, sizeof(text), "X %.1f    Y %.1f    Z %.1f", here.x, here.y, here.z);
    const float half = Width(g_small, g_small->FontSize, text) * 0.5f;
    ImDrawList* const before = L.draw;
    L.draw = ImGui::GetBackgroundDrawList();
    L.draw->AddRectFilled(ImVec2(middle - half - 12 * S, y - 13 * S), ImVec2(middle + half + 12 * S, y + 13 * S), IM_COL32(11, 8, 16, 170));
    Text(g_small, middle - half, y, GOLD_TOP, text, half * 2 + 1);
    L.draw = before;
}

void DrawMenu(bool focused, const MenuArt& art)
{
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(screen);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("The Third Wheel", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    L.draw = ImGui::GetWindowDrawList();
    L.right = screen.x;
    L.bottom = screen.y;
    L.index = 0;
    L.help = NULL;

    ReadInput(focused);
    DrawPanel(art);
    DrawHeader(art.header);

    const std::vector<GameCheat> cheats = ReadGameCheats();
    const int section = L.section;
    const bool coop = IsCoop();
    if (!coop) switch (section) {
    case PLAYER:    DrawPlayer(cheats); break;
    case WEAPONS:   DrawWeapons(cheats); break;
    case VEHICLES:  DrawVehicles(cheats); break;
    case HOMIES:    DrawHomies(); break;
    case WORLD:     DrawWorld(cheats); break;
    case CITY:      DrawCity(); break;
    case TELEPORT:  DrawTeleport(); break;
    case NOTORIETY: DrawNotoriety(); break;
    }
    L.count[section] = L.index;
    if (L.selected[section] >= L.index) L.selected[section] = L.index ? L.index - 1 : 0;
    if (!L.index)
        Text(g_body, EdgeAt(LIST_TOP * g_scale) + 34 * g_scale, (LIST_TOP + 20) * g_scale, DIM,
             coop ? "OFF IN CO-OP" : L.search.empty() ? "NOT LOADED YET" : "NOTHING FOUND", 300 * g_scale);
    DrawScrollbar();
    DrawFooter();
    ImGui::End();
    ImGui::PopStyleVar();
}
