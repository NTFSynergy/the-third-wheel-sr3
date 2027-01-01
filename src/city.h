// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Parts of the city that the story swaps for others, such as the lockdown of downtown.
// "As in the story" puts back what was there before the first change.

struct CityPart { const char* name; const char* help; const char* const* choices; int count; };
int  CityPartCount();
const CityPart& GetCityPart(int part);
int  ReadCityPart(int part);              // any thread: what is chosen, 0 = as in the story
bool CityReady();                         // any thread: false during a mission
bool CityPartYours(int part);             // any thread: false for a crib the player does not have
void RequestCityPart(int part, int choice); // any thread

void StartCity(unsigned char* exeBase); // after MH_Initialize()
void CityAfterLoad();                   // the game starts a load, tick thread
// A zone of a mission, for the files that come with it. Never goes into the save.
bool BorrowZone(const char* name);      // tick thread: false if the game refuses
void ReturnZone();                      // tick thread: out again, unless the game has taken it over
void UpdateCity(bool coop);             // tick thread, every tick
