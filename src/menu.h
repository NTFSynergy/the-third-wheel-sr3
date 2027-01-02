// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include "imgui.h"

// The menu itself. overlay.cpp owns the hooks, the device and the textures.

// (Re)builds the fonts for this screen height. Call outside a frame.
void LoadMenuFonts(float screenHeight);

struct MenuPicture {
    ImTextureID texture; // 0 = not there
    float       aspect;  // width / height
};
struct MenuArt {
    MenuPicture header;   // in its own colours
    MenuPicture marks[2]; // for the scrolling pattern
};

// Reads the settings file and switches on what it holds. Call once, first.
void StartMenu();

// Writes the settings file if something in it changed. Works with the menu closed.
void SaveMenuIfChanged();

// Call inside a frame. focused = the game window has the keyboard.
void DrawMenu(bool focused, const MenuArt& art);

void MenuOpened(); // call before its first frame

// What stays on screen with the menu closed: the coordinates, if wanted.
bool HudWanted();
void DrawHud(); // inside a frame
