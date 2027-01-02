// What the moment gives the model: who the passer-by is as far as the game can tell, and where and when it is. The game
// has no getter for a description: what it can be asked is the clock, whether the ped is indoors or in a car, whether it
// is armed and with what, and its relationship group (the game's own word for "cop", "gang member", "civilian"). Names
// for the last two are guessed by hashing the names the engine uses (`COP`, `WEAPON_PISTOL`, ...) the way the game
// hashes: treat them as best-effort. Nothing here calls the network or draws.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "game.h"

namespace scene {

struct Facts {
    int hour = 12, minute = 0;
    bool indoors = false;
    bool inVehicle = false;
    bool armed = false;
    uint32_t weapon = 0;      // the weapon it holds, 0: none read
    uint32_t group = 0;       // relationship group hash
    uint64_t model = 0;       // the ped's model key: what VoiceCity.looks.txt is keyed by
    uint64_t interiorKey = 0;  // the interior's key in VoiceCity.places.txt (0: outdoors, or not read)
    std::string groupName;    // "a police officer on duty" (empty: not one of the known groups)
    std::string weaponName;   // "a pistol" (empty: none known)
    std::string look;         // what the player wrote of that model in VoiceCity.looks.txt (empty: nothing)
    std::string street;       // the street outdoors, from VoiceCity.streets.txt (empty: indoors or unknown)
    std::string place;        // where it is, when VoiceCity.places.txt names that interior ("a bar", "a liquor store")
};

// interior_names=1: the interior you are in is looked up (interiorpool.h), so that `place` can be filled.
extern bool g_interiorNames;
// Asks the game about the ped and the clock. Cheap enough for once per ped, at the moment it is first watched.
Facts of(const Entity& ped);
// "a pistol", "a knife"... for a weapon hash the dialogue knows, else "". "a police officer on duty"... for a relationship group.
std::string weaponWords(uint32_t weapon);
std::string groupWords(uint32_t group);
// "23:14" and "late at night"/"morning"/...
std::string clock(int hour, int minute);
std::string timeOfDay(int hour);
// One or two English sentences for the model, e.g. "It is 23:14, late at night and outdoors. She is a police officer on
// duty, carrying a pistol. She is in a car, not walking."
std::string describe(const Facts& f, bool male);

}  // namespace scene
