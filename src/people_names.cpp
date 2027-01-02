// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <string.h>
#include <algorithm>
#include <map>
#include "people_names.h"

namespace {

// In the order of the menu.
enum Group { KNOWN, GANG, LAW, CIVILIAN, ZOMBIE, TARGET, ODD, LAST };

struct Rule {
    const char* start; // of the name in character.xtbl; the first one that fits counts
    const char* man;
    const char* woman; // null: the same
    Group group;
};

// "What (which one)". Several with the same words get a number.
const Rule RULES[] = {
    { "npc_tiger",                "Dysfunctional Tiger", nullptr, LAST },
    { "npc_questionmark",         "Question Mark", nullptr, ODD },
    { "skinballs",                "Four Spheres", nullptr, ODD },
    { "npc_creationpreset",       "Character preset", nullptr, ODD },
    { "npc_target_",              "Assassination target", nullptr, TARGET },

    { "npc_Gat_zombie",           "Johnny Gat (zombie)", nullptr, ZOMBIE },
    { "npc_zombie_STAG",          "STAG zombie", nullptr, ZOMBIE },
    { "npc_zombie",               "Zombie", nullptr, ZOMBIE },
    { "npc_s_zombie",             "Zombie", nullptr, ZOMBIE },

    { "npc_AishaBrutella",        "Aisha Brutella", nullptr, KNOWN },
    { "npc_AlienBrutella",        "Space Brutina", nullptr, KNOWN },
    { "gang_male_andy",           "Andy", nullptr, KNOWN },
    { "npc_Angel_clean",          "Angel (clean)", nullptr, KNOWN },
    { "npc_Angel_noMask",         "Angel (no mask)", nullptr, KNOWN },
    { "npc_Angel_withMask",       "Angel (mask)", nullptr, KNOWN },
    { "npc_Angel",                "Angel", nullptr, KNOWN },
    { "npc_angrytiger",           "Angry Tiger", nullptr, KNOWN },
    { "gang_male_bobby",          "Bobby", nullptr, KNOWN },
    { "npc_CheapyD",              "CheapyD", nullptr, KNOWN },
    { "saints_female_cypher",     "Cypher", nullptr, KNOWN },
    { "npc_Cyrus_Temple",         "Cyrus Temple", nullptr, KNOWN },
    { "npc_GatSpace",             "Johnny Gat (space)", nullptr, KNOWN },
    { "npc_Gat",                  "Johnny Gat", nullptr, KNOWN },
    { "npc_ped_genki",            "Professor Genki", nullptr, KNOWN },
    { "npc_jane_valderrama",      "Jane Valderrama", nullptr, KNOWN },
    { "npc_kwilanna",             "Jenny", nullptr, KNOWN },
    { "gang_male_torbitson",      "Jimmy Torbitson", nullptr, KNOWN },
    { "ped_male_jimmy",           "Jimmy Torbitson", nullptr, KNOWN },
    { "saints_male_johnny_tag",   "Johnny Tag", nullptr, KNOWN },
    { "npc_Josh_nightblade",      "Josh Birk (Nyte Blayde)", nullptr, KNOWN },
    { "npc_Josh",                 "Josh Birk", nullptr, KNOWN },
    { "npc_Kia",                  "Kia", nullptr, KNOWN },
    { "npc_Kiki",                 "Kiki DeWynter", nullptr, KNOWN },
    { "npc_Killbane_blk_nomask",  "Killbane (black, no mask)", nullptr, KNOWN },
    { "npc_Killbane_flamboyant",  "Killbane (flamboyant)", nullptr, KNOWN },
    { "npc_Killbane_nomask",      "Killbane (no mask)", nullptr, KNOWN },
    { "npc_Killbane_wrestling",   "Killbane (wrestling)", nullptr, KNOWN },
    { "npc_Killbane",             "Killbane", nullptr, KNOWN },
    { "npc_Kinzie",               "Kinzie Kensington", nullptr, KNOWN },
    { "gang_male_nudelew",        "Lew (nude)", nullptr, KNOWN },
    { "npc_Matt_Miller",          "Matt Miller", nullptr, KNOWN },
    { "npc_Mayor_Reynolds",       "Mayor Reynolds", nullptr, KNOWN },
    { "npc_monica_hughes",        "Monica Hughes", nullptr, KNOWN },
    { "npc_Nightblade",           "Nyte Blayde", nullptr, KNOWN },
    { "npc_Oleg_nude",            "Oleg Kirrlov (nude)", nullptr, KNOWN },
    { "npc_Oleg",                 "Oleg Kirrlov", nullptr, KNOWN },
    { "npc_Phillipe_battered",    "Phillipe Loren (battered)", nullptr, KNOWN },
    { "npc_Phillipe_eyepatch",    "Phillipe Loren (eyepatch)", nullptr, KNOWN },
    { "npc_Phillipe",             "Phillipe Loren", nullptr, KNOWN },
    { "npc_PierceSpace",          "Pierce Washington (space)", nullptr, KNOWN },
    { "npc_Pierce",               "Pierce Washington", nullptr, KNOWN },
    { "saints_male_pierce_a",     "Pierce Washington (gang member)", nullptr, KNOWN },
    { "npc_sadpanda",             "Sad Panda", nullptr, KNOWN },
    { "npc_sexykitten",           "Sexy Kitten", nullptr, KNOWN },
    { "npc_Shaundi_bobblehead",   "Shaundi (bobblehead)", nullptr, KNOWN },
    { "npc_ShaundiSpace",         "Shaundi (space)", nullptr, KNOWN },
    { "npc_Shaundi",              "Shaundi", nullptr, KNOWN },
    { "npc_tami",                 "Tammy Tolliver", nullptr, KNOWN },
    { "npc_Viola_morningstar",    "Viola DeWynter (Morningstar)", nullptr, KNOWN },
    { "npc_Viola_nightblade",     "Viola DeWynter (Nyte Blayde)", nullptr, KNOWN },
    { "npc_Viola_saints",         "Viola DeWynter (Saints)", nullptr, KNOWN },
    { "ped_male_zach",            "Zach", nullptr, KNOWN },
    { "npc_Zimos_bondage",        "Zimos (bondage)", nullptr, KNOWN },
    { "npc_Zimos",                "Zimos", nullptr, KNOWN },

    // The game decides which one: it takes somebody of the player's gang as customized.
    { "npc_s_",                   "Saints gang member", nullptr, GANG },
    { "npc_saint_",               "Saints gang member", nullptr, GANG },
    { "gang_female_",             "Saints gang member", nullptr, GANG },
    { "GenkiGood",                "Saints gang member", nullptr, GANG },
    { "npc_alien_eliteS01",       "Saints gang member", nullptr, GANG },
    { "npc_alien_saintssoldier",  "Saints gang member", nullptr, GANG },
    { "npc_alien_elite",          "Alien elite", nullptr, GANG },
    { "npc_alien_soldier",        "Alien soldier", nullptr, GANG },
    { "npc_deckers_cyberblader",  "Decker roller blader (cyberspace)", nullptr, GANG },
    { "npc_deckers_rollerblader", "Decker roller blader", nullptr, GANG },
    { "npc_deckers_cyber",        "Decker (cyberspace)", nullptr, GANG },
    { "npc_cyberavatar",          "Cyberspace avatar", nullptr, GANG },
    { "npc_cyber_ambient",        "Cyberspace avatar", nullptr, GANG },
    { "npc_deckers_",             "Decker", nullptr, GANG },
    { "npc_fake_",                "Fake Saint", nullptr, GANG },
    { "npc_hos_gimp",             "Gimp", nullptr, CIVILIAN },
    { "npc_hos_grenaho",          "Ho grenadier", nullptr, GANG },
    { "npc_hos_riotho",           "Ho with a riot shield", nullptr, GANG },
    { "npc_hos_rollerho",         "Ho roller blader", nullptr, GANG },
    { "npc_hos_sniperho",         "Ho sniper", nullptr, GANG },
    { "npc_luchador_grenadier",   "Luchador grenadier", nullptr, GANG },
    { "npc_luchador_space",       "Luchador (space)", nullptr, GANG },
    { "npc_luchador_",            "Luchador", nullptr, GANG },
    { "npc_morningstar_lt",       "Morningstar lieutenant", nullptr, GANG },
    { "npc_morningstar_sniper",   "Morningstar sniper", nullptr, GANG },
    { "npc_mstar_",               "Morningstar", nullptr, GANG },

    { "npc_cop_alejandro",        "Officer Alejandro", nullptr, LAW },
    { "npc_cop_iory",             "Officer Iory", nullptr, LAW },
    { "npc_cop_john",             "Officer John", nullptr, LAW },
    { "npc_cop_jones",            "Officer Jones", nullptr, LAW },
    { "npc_cop_mayweather",       "Officer Mayweather", nullptr, LAW },
    { "npc_cop_motorcycle",       "Motorcycle cop", nullptr, LAW },
    { "npc_cop_security",         "Security guard", nullptr, LAW },
    { "npc_security",             "Security guard", nullptr, LAW },
    { "npc_cop_sniper",           "Police sniper", nullptr, LAW },
    { "npc_cop_swat_riot",        "SWAT with a riot shield", nullptr, LAW },
    { "npc_cop_swat_sniper",      "SWAT sniper", nullptr, LAW },
    { "npc_cop_SWAT",             "SWAT officer", nullptr, LAW },
    { "npc_cop",                  "Policeman", "Policewoman", LAW },
    { "npc_ng_riotshield",        "National Guard with a riot shield", nullptr, LAW },
    { "npc_ng_",                  "National Guard", nullptr, LAW },
    { "npc_stag_riotshield",      "STAG with a riot shield", nullptr, LAW },
    { "npc_stag_sniper",          "STAG sniper", nullptr, LAW },
    { "npc_stag_stagcommando",    "STAG commando", nullptr, LAW },
    { "npc_stag_",                "STAG soldier", nullptr, LAW },

    { "npc_bum",                  "Homeless man", "Homeless woman", CIVILIAN },
    { "npc_emt_",                 "Paramedic", nullptr, CIVILIAN },
    { "npc_ped_EMT",              "Paramedic", nullptr, CIVILIAN },
    { "npc_ped_biker",            "Biker", "Biker (woman)", CIVILIAN },
    { "npc_ped_bizman",           "Businessman", "Businesswoman", CIVILIAN },
    { "npc_ped_bizwoman",         "Businesswoman", nullptr, CIVILIAN },
    { "npc_ped_clubber",          "Clubber", "Clubber (woman)", CIVILIAN },
    { "npc_ped_construction",     "Construction worker", nullptr, CIVILIAN },
    { "npc_ped_gimp",             "Gimp", "Gimp (woman)", CIVILIAN },
    { "npc_ped_ho",               "Ho", nullptr, CIVILIAN },
    { "npc_ped_mascot",           "Mascot", nullptr, CIVILIAN },
    { "npc_ped_middleage",        "Middle-aged man", "Middle-aged woman", CIVILIAN },
    { "npc_ped_old",              "Old man", "Old woman", CIVILIAN },
    { "npc_ped_papparazzi",       "Paparazzo", nullptr, CIVILIAN },
    { "npc_ped_punk",             "Punk", "Punk (woman)", CIVILIAN },
    { "npc_ped_referee",          "Referee", nullptr, CIVILIAN },
    { "npc_ped_roadcrew",         "Road worker", nullptr, CIVILIAN },
    { "npc_ped_saintfan",         "Saints fan", "Saints fan (woman)", CIVILIAN },
    { "npc_ped_servstaff",        "Waiter", "Waitress", CIVILIAN },
    { "npc_ped_stripper",         "Stripper", nullptr, CIVILIAN },
    { "npc_ped_young",            "Young man", "Young woman", CIVILIAN },
    { "npc_wrestler",             "Wrestler", nullptr, CIVILIAN },
};

const Rule* RuleFor(const std::string& name)
{
    for (const Rule& r : RULES) if (_strnicmp(name.c_str(), r.start, strlen(r.start)) == 0) return &r;
    return nullptr;
}

// Somebody no rule knows, from a later mod for example: "npc_some_body" is "Some body".
std::string Plain(const std::string& name)
{
    std::string text = _strnicmp(name.c_str(), "npc_", 4) == 0 && name.size() > 4 ? name.substr(4) : name;
    for (char& c : text) if (c == '_') c = ' ';
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] -= 'a' - 'A';
    return text;
}

} // namespace

std::vector<int> LabelPeople(std::vector<PersonRow>& people)
{
    struct Key { int group; std::string words; int number, index; };
    std::vector<Key> keys;
    std::map<std::string, int> count, next;
    std::vector<int> groups;
    for (PersonRow& p : people) {
        const Rule* rule = RuleFor(p.name);
        groups.push_back(rule ? rule->group : ODD);
        if (!rule) p.label = Plain(p.name);
        else p.label = p.woman && rule->woman ? rule->woman : rule->man;
        if (rule && rule->group == TARGET) p.label += " " + p.name.substr(strlen(rule->start)); // has its own number
        if (p.listed) ++count[p.label];
    }
    for (int i = 0; i < (int)people.size(); ++i) {
        PersonRow& p = people[i];
        if (!p.listed) continue;
        const Key key = { groups[i], p.label, ++next[p.label], i };
        keys.push_back(key);
        if (count[key.words] > 1) p.label += " " + std::to_string(key.number);
    }
    std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
        if (a.group != b.group) return a.group < b.group;
        if (a.words != b.words) return a.words < b.words;
        return a.number < b.number;
    });
    std::vector<int> order;
    for (const Key& k : keys) order.push_back(k.index);
    return order;
}
