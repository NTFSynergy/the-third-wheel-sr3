# The Third Wheel

An unofficial in-game cheat menu for the original 2011 *Saints Row: The Third*
(`SaintsRowTheThird_DX11.exe`, 32-bit, DirectX 11). Free, open source, and it works
with keyboard, mouse and Xbox controllers.

**It does not mark your save as cheated.** The menu runs the game's cheat functions
without the step that marks the session. Achievements still unlock.
Back up your saves anyway.

Not affiliated with Volition, Deep Silver or Plaion. No game files are included; you
need your own copy of the game.

## Which game version

The Steam and GOG versions, with `SaintsRowTheThird_DX11.exe` (tested with the file whose MD5 is
`7d63affe27488f36322cc9d8b78d5981`). The mod uses fixed addresses, so at start it
checks that the game's code is what it expects. If it is not, the mod does nothing and
writes the reason to `TheThirdWheel.log`.

The GOG version was confirmed by a player. *The Third Remastered* and the
DirectX 9 exe do not work.

## Together with other mods

From 0.12.0 on it works with MadeOfPuddin's
[Limit Adjuster](https://github.com/MadeOfPuddin/SRTT-LimitAdjuster),
[Packfile Loader](https://github.com/MadeOfPuddin/SRTT-PackfileLoader) and
[User Track Player](https://github.com/MadeOfPuddin/SRTT-UserTrackPlayer) (tested with 1.0.2,
1.0.2 and 1.1.0). You do not need them. Cheats, weapons and vehicles that mods add to the game's cheat table should show up
in the menu too; that has not been tried with such a mod yet.

If another mod changed a part of the game that this one needs, only the features that need it are
switched off. They say "Clash" in the menu, and `scripts\TheThirdWheel.log` says what was changed.
If the basics were changed, the mod does not start.

## Install

1. Put the 32-bit `dinput8.dll` of the
   [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/)
   next to the game exe.
2. Copy the `scripts` folder from the download next to the game exe.
3. Start the game in DirectX 11 mode and press Insert.

To uninstall, delete `scripts\TheThirdWheel.asi`, `.ini` and `.log`.

## Controls

| Action | Keyboard | Controller (XInput) |
|---|---|---|
| Open / close | Insert | L3 + R3 / B |
| Move, change a value | Arrows | D-pad or left stick |
| Use, switch on or off | Enter | A |
| Top / bottom of the list | Home / End | LT / RT |
| Change section | PageUp / PageDown, Tab | LB / RB |
| Search the section | Type; Backspace deletes | - |

The mouse works for everything except search. The keys can be changed in `scripts\TheThirdWheel.ini`, see [Settings](#settings).

## What it can do

| Section | Contents |
|---|---|
| Player | God mode, never die, super powered mode, sprint, pratfalls, health, damage, size, cash, respect (add, set the level, earn faster), staying on your feet in explosions, all upgrades at once or none |
| Weapons | Ammo, reload, overheating, fire rate, one-hit kills, bloody mess, super explosions, ammo refill, dual wield, every weapon that works outside of missions, also those without a cheat |
| Vehicles | No damage, smash other cars, repair, infinite mass, bulletproof glass, no flat tyres, resist flipping, engine power, top speed, nitrous, nearly every vehicle, also those without a cheat, in front of you or in the garage |
| World | Weather, time of day, pedestrian types, how full the streets are, patrols, slow and fast motion, protected allies, frozen timers, hidden HUD, low gravity, raining peds and the rest of the game's cheat list, taking over a district or the whole city |
| Teleport | Save places and go back to them, or go to the waypoint on the map, with your vehicle. To the nearest collectible (any, or one of the four types), or show them on the minimap and, with its Collectibles filter, on the phone's map. Your coordinates on screen |
| Notoriety | Stop it rising, or set the level per gang and for the police |

The mod is for single player. In co-op it switches its cheats off and the menu says
so. That part has not been tested with a second player yet.

**Protect allies** keeps homies and others who follow you alive, and those you have to look
after in Heli Assault, Guardian Angel and Trafficking. Nobody else. **Freeze timers** stops countdowns where running out of time means
failing. In a mission, teleporting can confuse the script, so better do it outside of one.

**Respect, upgrades and takeovers change your progress for good.** They do not mark the save as cheated. The menu
can lower the level and take upgrades away again, but a takeover can only be undone with an older save.
Taking over districts or the whole city also unlocks achievements, and those stay even with an older save.

## Settings

`scripts\TheThirdWheel.ini` remembers what is switched on and where vehicles are
delivered. Remembered cheats come back a few seconds after the player appears, also
after loading a save. Delete the file to start with everything off.

Not remembered: ped war, evil cars, pratfalls, one-hit kills, vehicle smash, pedestrian types, low
gravity, raining peds, player size, notoriety levels, time of day, frozen timers,
super powered mode, engine power, top speed, fire rate, crowds, traffic, patrols, game speed.

The lines starting with `key_` in that file are the keys of the menu. Change them while the game is off. The file is
created at the first start and lists the names you can use; a key that does not work is named in `scripts\TheThirdWheel.log`.
Letters and digits are not possible, they are for the search. The controller buttons cannot be changed.

`detailed_log=1` in that file makes the mod write much more to `scripts\TheThirdWheel.log`, from the next
start of the game on. Switch it on before you reproduce a bug for a report.

## Pictures

The crest and the background pattern are not part of the mod. At start it reads them
from your own `packfiles\pc\cache\misc.vpp_pc` into memory, and changes nothing there.
If another mod replaced that file and they cannot be found, the menu draws simple
diamonds instead.

## Antivirus warnings

Some antivirus programs, Windows Defender included, report `TheThirdWheel.asi` as a trojan.
Names such as `Wacatac.B!ml` or `ML.Attribute` mean that machine learning found the file
suspicious, not that a known virus was found. The mod does have things in common with
malware: it is a small unsigned file, loaded into another program, whose code and memory
it changes. That is how a menu inside the game works.

What it does not do: it has no network code, does not touch other programs, and only
writes its settings and log next to itself.

You do not have to take my word for it:

- The source is here, and GitHub builds the files from it, not my computer.
- From 0.12.0 on, `gh attestation verify TheThirdWheel.asi --repo NTFSynergy/the-third-wheel-sr3`
  shows that your file was built here, and each release lists the SHA-256 of its files.
- You can [build it yourself](#build-it-yourself-windows).

Only download it from this page, Nexus Mods or saintsrowmods.com. If you are not comfortable with
it, do not install it, and please do not turn your antivirus off for it.

## Reporting a problem

Open an issue, say what you did, and attach `scripts\TheThirdWheel.log`. It is written
new at every start, so copy it before starting the game again.

## Build it yourself (Windows)

You do not need to know how to program. The tools are free, but take several GB of disk space.

**1. Install the tools (once)**

- [Visual Studio Community](https://visualstudio.microsoft.com/downloads/) 2022 or newer. In the
  installer, tick **Desktop development with C++** and leave the rest as it is. This includes CMake.
- [Git](https://git-scm.com/downloads/win). The suggested settings are fine.

**2. Get the source**

Open **Developer PowerShell for VS** from the Start menu (not the normal PowerShell, which may
not find CMake). Copy these lines into it one by one and press Enter after each:

```powershell
cd $HOME
git clone https://github.com/NTFSynergy/the-third-wheel-sr3.git
cd the-third-wheel-sr3
```

**3. Build it**

```powershell
cmake -S . -B build -A Win32
cmake --build build --config Release
```

The first line also downloads MinHook and Dear ImGui, so you need to be online. Yellow warnings
are fine, red errors are not.

**4. Use it**

The result is `build\Release\TheThirdWheel.asi`. This opens its folder:

```powershell
explorer build\Release
```

Close the game and copy the file into the `scripts` folder next to the game exe, over the old one.
For a first install, follow [Install](#install) as well.

**To update later**, open Developer PowerShell for VS again:

```powershell
cd $HOME\the-third-wheel-sr3
git pull
cmake -S . -B build -A Win32
cmake --build build --config Release
```

**If something goes wrong**

| Message | What to do |
|---|---|
| `cmake` is not recognized | Use Developer PowerShell for VS, and check that the C++ part is installed |
| `git` is not recognized, or CMake could not find git | Install Git, then open a new window |
| could not find any instance of Visual Studio, or no C++ compiler | Open the Visual Studio Installer, choose Modify and tick Desktop development with C++ |
| does not match the generator used previously | Delete the `build` folder and repeat step 3 |

Your file will not have the same SHA-256 as the one in the release, because every build differs a
little. Your antivirus may complain about it too, see [Antivirus warnings](#antivirus-warnings).

## How it was made

The starting points were the game's own cheat system and the community's Cheat Engine
table. The functions behind them were found by taking apart the 2011 exe with Ghidra,
and the menu was written from scratch.

Most of the code was written by Claude, Anthropic's AI, directed and tested in the
game by NTFSynergy.

## Licence

GNU GPL version 3 or later, with a permission to combine it with the game. See
[COPYRIGHT.md](COPYRIGHT.md) and [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

## Saints Hall of Fame

Nobody takes over Steelport alone.

### The founders

- **Volition**, for Saints Row: The Third, and for leaving a complete cheat system in
  it that was just waiting for a better menu.
- **Deep Silver**, who published it and kept the Saints in business.
- **[SatouTatsuhiro22](https://www.nexusmods.com/saintsrow3remaster/mods/58)**, for the
  Saints Command Menu, the inspiration for having a menu like this in the 2011 game. If
  you play the Remastered, that is the menu you want.

### In memory of IdolNinja

**Mike "IdolNinja" Watson** (1971-2021) made Gentlemen of the Row for Saints Row 2 and
Gentlemen of Steelport for The Third, and was at the heart of the Saints Row modding
community. Volition made him its community manager, and he led the work on the Saints
Row 2 patch until the end. His guides to the game's files are still where you start.
Every Saints Row mod owes him something, this one included.

### The crew that runs inside the game

- **[ThirteenAG](https://github.com/ThirteenAG/Ultimate-ASI-Loader)**, for the Ultimate
  ASI Loader. Without it nothing here gets through the door.
- **[Omar Cornut (ocornut)](https://github.com/ocornut/imgui)** and the Dear ImGui
  contributors, for the library that draws the menu.
- **[Sean Barrett](https://github.com/nothings/stb)**, for the stb libraries inside Dear
  ImGui, which turn the font into pixels.
- **[Tsuda Kageyu](https://github.com/TsudaKageyu/minhook)**, for MinHook, which lets the
  menu step in between the game and its own functions.
- **Vyacheslav Patkov**, for the Hacker Disassembler Engine inside MinHook.
- **[GUST e-foundry](https://www.gust.org.pl/projects/e-foundry)** (B. Jackowski, J. M.
  Nowacki and others), for TeX Gyre Adventor, the font of the menu.

### The safecrackers

- **[The Ghidra team at the NSA](https://github.com/NationalSecurityAgency/ghidra)**, for
  the tool that opened up the exe. Most of what is known here came out of it.
- **Skooma** and **Cielos**, for their Cheat Engine table for the 2011 game. It pointed to
  the player's health and cash and to several of the cheat flags.
- **[Eric "Dark Byte" Heijnen](https://www.cheatengine.org/)**, for Cheat Engine.
- **Minimaul (Thomas Jepp)**, for the ThomasJepp.SaintsRow tools, which unpacked the
  game's archives.
- **scanti**, for the SR3 Texture Utilities, which opened the game's picture files.
- **Knobby** of Volition, for explaining the packfile format on the Saints Row Mods
  forum. The menu's own archive reader started from there.
- **Gibbed**, for the Gibbed.SaintsRow3 tools, part of this project's toolbox from the
  start.

### The neighbourhood

- Everyone at **[Saints Row Mods](https://www.saintsrowmods.com/forum/)**,
  for years of guides on how the game's files work.
- **The editors of the [Saints Row Wiki](https://saintsrow.fandom.com/)**, for the weapon
  and cheat lists used as a cross-check.
- **Microsoft**, for the Windows parts used here (Direct3D 11, XInput, the image reader),
  and **Kitware**, for CMake.

### The Boss

- **Claude (Anthropic)**, for the code and for reading the disassembly.
