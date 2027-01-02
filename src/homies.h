// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// Calls homies without the phone, and creates other people who follow the player.

struct Homie {
    std::string name;  // from homies.xtbl
    std::string label; // as the game shows it, or name
    bool usable;       // false: DLC not installed, or nobody in it
    bool here;         // follows the player
};
struct Follower {
    std::string name;
    unsigned    id; // for SendHome()
};
struct Party {
    int now, limit;
    std::vector<Follower> followers; // everybody, homies too
};
static const int MOST_FOLLOWERS = 5; // a party in this game has room for six, the player included

// Any thread.
void* DefinitionOf(const char* person); // from character.xtbl, null if there is no such person
std::vector<Homie> ReadHomies();
std::vector<std::string> ReadPeople(); // from character.xtbl, empty name: not for the menu
struct Person { int index; std::string label; }; // index in ReadPeople()
std::vector<Person> ReadPeopleList(); // in the order of the menu
Party ReadParty();

void StartHomies(unsigned char* exeBase); // after StartProtectHooks()

// Tick thread.
void UpdateHomies(bool coop);   // every tick
void CallHomie(int index);      // in ReadHomies(). Sends him home if he is here
void SpawnGuard(int index);     // in ReadPeople()
void SendHome(unsigned id);     // one of Party::followers
void SendAllHome();

// For people_test.cpp. Tick thread.
struct PersonFacts {
    bool alive, follows, brute, woman;
    float at[3];
    int team, rank;
    std::string build;           // the game's short name for the kind of body
    std::string inHand, carries; // names of weapons, or "nothing"
    unsigned char state[3], body;
};
bool CanTestPeople(); // on foot and no mission
const char* TestPerson(int index, const float (&at)[3], unsigned (&handle)[2]); // what went wrong, or null
PersonFacts FactsOf(const unsigned (&handle)[2], int index);
void RemovePerson(const unsigned (&handle)[2]);

void SetFollowerLimit(int limit); // 0 = as in the game
