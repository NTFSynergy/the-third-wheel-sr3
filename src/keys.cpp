// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "keys.h"
#include "tables.h"

void Log(const char* fmt, ...); // main.cpp

namespace {

struct Setting { const char* name; const char* usual; };
const Setting SETTINGS[] = {
    { "key_open",             "Insert" },
    { "key_up",               "Up" },
    { "key_down",             "Down" },
    { "key_left",             "Left" },
    { "key_right",            "Right" },
    { "key_use",              "Enter" },
    { "key_next_section",     "PageDown,Tab" },
    { "key_previous_section", "PageUp" },
    { "key_first_row",        "Home" },
    { "key_last_row",         "End" },
};
ONE_FOR_EACH(SETTINGS, MENU_KEYS);

struct Name { const char* name; int code; };
const Name NAMES[] = {
    { "Insert", VK_INSERT }, { "Delete", VK_DELETE }, { "Home", VK_HOME }, { "End", VK_END },
    { "PageUp", VK_PRIOR }, { "PageDown", VK_NEXT }, { "Up", VK_UP }, { "Down", VK_DOWN },
    { "Left", VK_LEFT }, { "Right", VK_RIGHT }, { "Enter", VK_RETURN }, { "Tab", VK_TAB },
    { "Pause", VK_PAUSE }, { "ScrollLock", VK_SCROLL }, { "NumPlus", VK_ADD }, { "NumMinus", VK_SUBTRACT },
    { "NumMultiply", VK_MULTIPLY }, { "NumDivide", VK_DIVIDE }, { "NumDecimal", VK_DECIMAL },
};

struct Bound { int code; std::string name; };
std::vector<Bound> g_bound[MENU_KEYS];

// 0 = not a key the menu can use. Letters, digits, Space and Backspace are for the search,
// Escape belongs to the game, and mouse buttons, Shift, Ctrl and Alt are no keys of their own.
int Code(const std::string& name)
{
    for (const Name& n : NAMES) if (_stricmp(n.name, name.c_str()) == 0) return n.code;
    char* end = NULL;
    const char* text = name.c_str();
    if ((text[0] == 'F' || text[0] == 'f') && text[1]) {
        const long n = strtol(text + 1, &end, 10);
        return !*end && n >= 1 && n <= 24 ? VK_F1 + (int)n - 1 : 0;
    }
    if (_strnicmp(text, "Num", 3) == 0 && text[3] >= '0' && text[3] <= '9' && !text[4]) return VK_NUMPAD0 + text[3] - '0';
    if (text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return 0;
    const long code = strtol(text, &end, 16);
    const bool search = (code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z') || code == VK_SPACE;
    const bool modifier = (code >= VK_SHIFT && code <= VK_MENU) || (code >= VK_LSHIFT && code <= VK_RMENU);
    return *end || code <= VK_BACK || code >= 0xFF || code == VK_ESCAPE || search || modifier ? 0 : (int)code;
}

std::vector<std::string> Split(const std::string& text)
{
    std::vector<std::string> parts(1);
    for (const char c : text) {
        if (c == ',') parts.emplace_back();
        else if (c != ' ' && c != '\t') parts.back() += c;
    }
    return parts;
}

bool Taken(int code)
{
    for (const auto& keys : g_bound) for (const Bound& b : keys) if (b.code == code) return true;
    return false;
}

void Bind(int key, const std::string& text, bool tell)
{
    for (const std::string& name : Split(text)) {
        if (name.empty()) continue;
        const int code = Code(name);
        if (code && !Taken(code)) g_bound[key].push_back({ code, name });
        else if (tell) Log("settings: %s: \"%s\" %s", SETTINGS[key].name, name.c_str(), code ? "is used already" : "is not a key the menu can use");
    }
}

} // namespace

const char* KeySetting(int key) { return SETTINGS[key].name; }
const char* KeyDefault(int key) { return SETTINGS[key].usual; }

void SetKeys(const std::string (&texts)[MENU_KEYS])
{
    for (auto& keys : g_bound) keys.clear();
    for (int i = 0; i < MENU_KEYS; ++i) Bind(i, texts[i], true);
    // Nothing usable there: the usual one, if nobody else has it now.
    for (int i = 0; i < MENU_KEYS; ++i) if (g_bound[i].empty()) Bind(i, KeyDefault(i), false);
    // A menu that cannot be opened helps nobody.
    for (int code = VK_F1; g_bound[(int)MenuKey::Open].empty() && code <= VK_F12; ++code) {
        char name[8];
        snprintf(name, sizeof(name), "F%d", code - VK_F1 + 1);
        Bind((int)MenuKey::Open, name, false);
    }
    for (int i = 0; i < MENU_KEYS; ++i) {
        std::string now;
        for (const Bound& b : g_bound[i]) now += (now.empty() ? "" : ",") + b.name;
        if (now != KeyDefault(i)) Log("settings: %s is %s", SETTINGS[i].name, now.empty() ? "not set" : now.c_str());
    }
}

bool KeyHeld(MenuKey key)
{
    for (const Bound& b : g_bound[(int)key]) if (GetAsyncKeyState(b.code) & 0x8000) return true;
    return false;
}

const std::string& KeyName(MenuKey key)
{
    static const std::string none = "-";
    const auto& keys = g_bound[(int)key];
    return keys.empty() ? none : keys[0].name;
}
