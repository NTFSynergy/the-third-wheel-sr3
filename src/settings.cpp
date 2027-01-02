// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"

void Log(const char* fmt, ...); // main.cpp

struct Switch { const char* key; bool Settings::*value; };
static const Switch SWITCHES[] = {
    { "god_mode",          &Settings::godMode },
    { "never_die",         &Settings::neverDie },
    { "infinite_sprint",   &Settings::sprint },
    { "infinite_ammo",     &Settings::ammo },
    { "no_reload",         &Settings::noReload },
    { "bloody_mess",       &Settings::bloodyMess },
    { "vehicle_no_damage", &Settings::vehicleNoDamage },
    { "halt_notoriety",    &Settings::haltNotoriety },
    { "protect_allies",    &Settings::protectAllies },
    { "no_overheating",    &Settings::noOverheating },
    { "collectible_finder", &Settings::finder },
    { "no_health_regeneration", &Settings::noRegen },
    { "never_hated",       &Settings::neverHated },
    { "bulletproof_glass", &Settings::bulletproofGlass },
    { "no_flipping",       &Settings::noFlipping },
    { "strong_tyres",      &Settings::strongTyres },
    { "spawn_to_garage",   &Settings::toGarage },
    { "show_coordinates",  &Settings::coordinates },
};

std::string FormatSettings(const Settings& s)
{
    std::string out = "; Written by the mod. Delete this file to start with everything off.\r\n";
    char line[80];
    for (const Switch& w : SWITCHES) {
        snprintf(line, sizeof(line), "%s=%d\r\n", w.key, s.*w.value ? 1 : 0);
        out += line;
    }
    snprintf(line, sizeof(line), "spawn_distance=%d\r\n", s.distance);
    out += line;
    snprintf(line, sizeof(line), "damage_taken=%.1f\r\ndamage_dealt=%.1f\r\n", s.damageTaken, s.damageDealt);
    out += line;
    snprintf(line, sizeof(line), "dual_wield=%d\r\nnitrous=%d\r\nno_ragdoll=%d\r\n", s.dualWield, s.nitrous, s.noRagdoll);
    out += line;
    snprintf(line, sizeof(line), "respect_gain=%.2f\r\ninterface_speed=%.2f\r\n", s.respectGain, s.interfaceSpeed);
    out += line;
    out += "; Keys of the menu. Change them while the game is off. Several for one: with a comma. Names: F1 to F24,\r\n"
           "; Insert, Delete, Home, End, PageUp, PageDown, Up, Down, Left, Right, Enter, Tab, Pause, ScrollLock,\r\n"
           "; Num0 to Num9, NumPlus, NumMinus, NumMultiply, NumDivide, NumDecimal, or a Windows key code like 0xC0.\r\n"
           "; Not possible: letters, digits, Space and Backspace (for the search), Escape, Shift, Ctrl and Alt.\r\n";
    for (int i = 0; i < MENU_KEYS; ++i)
        out += std::string(KeySetting(i)) + "=" + (s.keys[i].empty() ? KeyDefault(i) : s.keys[i]) + "\r\n";
    out += "; For bug reports: 1 writes much more to TheThirdWheel.log, from the next start of the game on.\r\n";
    out += s.detailedLog ? "detailed_log=1\r\n" : "detailed_log=0\r\n";
    for (const std::string& name : s.cheats) out += "cheat=" + name + "\r\n";
    if (!s.places.empty()) out += "; Places to teleport to. You can change the names here while the game is off.\r\n";
    for (const Settings::Place& p : s.places) {
        snprintf(line, sizeof(line), "|%.2f|%.2f|%.2f\r\n", p.x, p.y, p.z);
        out += "place=" + p.name + line;
    }
    return out;
}

static std::string Trim(const std::string& text)
{
    const size_t from = text.find_first_not_of(" \t");
    return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(" \t") - from + 1);
}

static bool ParsePlace(const std::string& value, Settings::Place& place)
{
    const size_t bar = value.find('|');
    if (bar == std::string::npos) return false;
    for (size_t i = 0; i < bar && i < 32; ++i) // the menu's font has plain ASCII
        place.name += value[i] >= 32 && value[i] < 127 ? value[i] : '?';
    if (place.name.empty()) return false;
    if (sscanf(value.c_str() + bar, "|%f|%f|%f", &place.x, &place.y, &place.z) != 3) return false;
    for (const float n : { place.x, place.y, place.z })
        if (!(n > -20000.0f && n < 20000.0f)) return false;
    return true;
}

static float Number(const char* text, float highest, float fallback)
{
    char* end = NULL;
    const float n = strtof(text, &end);
    return end != text && n >= 0.0f && n <= highest ? n : fallback;
}

Settings ParseSettings(const std::string& text)
{
    Settings s;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t equals = line.find('=');
        if (equals == std::string::npos || line[0] == ';') continue;
        const std::string key = Trim(line.substr(0, equals)), value = Trim(line.substr(equals + 1));
        for (const Switch& w : SWITCHES)
            if (key == w.key) s.*w.value = value == "1";
        for (int i = 0; i < MENU_KEYS; ++i)
            if (key == KeySetting(i)) s.keys[i] = value.substr(0, 100);
        if (key == "detailed_log") s.detailedLog = value == "1";
        if (key == "spawn_distance") s.distance = (int)Number(value.c_str(), 50.0f, 8.0f);
        if (key == "damage_taken") s.damageTaken = Number(value.c_str(), 5.0f, 1.0f);
        if (key == "damage_dealt") s.damageDealt = Number(value.c_str(), 10.0f, 1.0f);
        if (key == "dual_wield") s.dualWield = (int)Number(value.c_str(), 2.0f, 0.0f);
        if (key == "nitrous") s.nitrous = (int)Number(value.c_str(), 2.0f, 0.0f);
        if (key == "no_ragdoll") s.noRagdoll = (int)Number(value.c_str(), 2.0f, 0.0f);
        if (key == "respect_gain") s.respectGain = Number(value.c_str(), 3.0f, 1.0f);
        if (key == "interface_speed") s.interfaceSpeed = Number(value.c_str(), 4.0f, 1.0f);
        Settings::Place place;
        if (key == "place" && s.places.size() < MAX_PLACES && ParsePlace(value, place))
            s.places.push_back(place);
        if (key == "cheat" && !value.empty() && s.cheats.size() < 200) s.cheats.push_back(value);
    }
    return s;
}

bool SettingsPath(char (&path)[MAX_PATH], const char* extension)
{
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
        | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&LoadSettings, &self);
    const DWORD length = GetModuleFileNameA(self, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    char* dot = strrchr(path, '.');
    if (!dot || dot - path + strlen(extension) + 1 > MAX_PATH) return false;
    memcpy(dot, extension, strlen(extension) + 1);
    return true;
}

static bool g_detailedLog = false;
bool DetailedLog() { return g_detailedLog; }

// The first time is before anything else starts, for the log.
Settings LoadSettings()
{
    static bool first = true;
    Settings s;
    char path[MAX_PATH];
    FILE* f = SettingsPath(path, ".ini") ? fopen(path, "rb") : NULL;
    if (f) {
        std::string text(16384, '\0');
        text.resize(fread(&text[0], 1, text.size(), f));
        fclose(f);
        s = ParseSettings(text);
    }
    if (first) {
        first = false;
        g_detailedLog = s.detailedLog;
        Log("settings: %s, detailed log %s", f ? "loaded" : "no file yet", s.detailedLog ? "on" : "off");
    }
    return s;
}

// Through a second file, so a crash cannot leave half a settings file.
void SaveSettings(const Settings& s)
{
    char path[MAX_PATH], temporary[MAX_PATH];
    if (!SettingsPath(path, ".ini") || !SettingsPath(temporary, ".tmp")) return;
    const std::string text = FormatSettings(s);
    FILE* f = fopen(temporary, "wb");
    bool ok = f != NULL;
    if (f) {
        ok = fwrite(text.data(), 1, text.size(), f) == text.size();
        ok = fclose(f) == 0 && ok;
    }
    if (ok) ok = MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING) != 0;
    static bool failed = false;
    if (!ok && !failed) Log("settings: could not save");
    failed = !ok;
}
