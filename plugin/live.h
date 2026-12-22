// What is going on right now around an NPC and the player, as far as the game can be asked: what the NPC is doing (a
// scenario, a phone call, walking, running), what the player is doing (on foot, in a car, holding a weapon and pointing it,
// wanted), who is around (people, police, traffic) and the weather. Asked once when a scene starts and again for each turn;
// the model is told the first as the picture and the later ones as what changed (a gun drawn, a car pulling up).
// Nothing here draws or plays: it only reads.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "context.h"
#include "game.h"

namespace live {

// extra_context=1: read the day, health, a fistfight and an explosion too (context.h). OFF by default.
inline bool g_extraContext = false;

struct Fact {
    std::string key;   // what it is a fact about ("you.weapon"): a changed text under the same key is news
    std::string text;  // the sentence, "Jason is pointing a pistol at her."
    std::string gone;  // what to say when the key disappears ("Jason lowered the weapon."), or ""
    bool quiet = false;  // part of the picture, never news: a count of passers-by that went up or down by one is not an event
};

struct Snapshot {
    // The NPC
    bool inVehicle = false, scenario = false, phone = false, running = false, sprinting = false, walking = false, still = false;
    bool inCombat = false, fleeing = false, ragdoll = false, swimming = false, drunk = false, ducking = false, armed = false;
    uint32_t scenarioHash = 0, weapon = 0;
    std::string scenarioName;  // "sit_ground_smoke_pipe" ("": not in one, or not named in ViceVersa.scenarios.txt)
    float dist = 0;            // metres to the player
    bool facingYou = false;    // it faces the player (within 100 degrees)
    // The player
    bool youInVehicle = false, youRunning = false, youSprinting = false, youWalking = false, youSwimming = false;
    bool youDucking = false, youArmed = false, youAiming = false, youShooting = false, youDrunk = false;
    uint32_t youWeapon = 0;
    int wanted = 0;
    // Around
    // people: on foot within 15 m and about the same height (not drivers going by, not a balcony above); police and fighting:
    // anyone within 25 m, in a car or not; vehicles: within 40 m (only for remote.cpp's report: traffic is not told to the model,
    // the player talks to people on foot); nearPeople: on foot within 6 m.
    int people = 0, police = 0, fighting = 0, vehicles = 0, nearPeople = 0;
    std::string weather;
    int hour = 12, minute = 0;
    context::Extra extra;  // only when g_extraContext
};

// Reads everything for `ped` (the NPC) and the player `me`. Costs a few dozen native calls: once per scene and per turn, not per frame.
Snapshot read(const Entity& ped, const Entity& me);
// The peds the game lists around `me` (GET_PED_NEARBY_PEDS), whoever and however far; empty when the list cannot be read.
std::vector<Entity> nearbyPeds(const Entity& me);
// Fills `people`... for a ped (nearby people and cars): the game's own lists (GET_PED_NEARBY_PEDS), read with care.
void readAround(const Entity& me, const Entity& ped, Snapshot& s);

// Who the sentences are about: the player's name and sex, and the NPC's sex.
struct Who {
    std::string you = "Jason";
    bool youMale = true, male = false;
};
// The facts of a snapshot as sentences for the model.
std::vector<Fact> facts(const Snapshot& s, const Who& who);
// "Right now: ..." (all of it) and "[Now: ...]" (only what changed since `before`; "" when nothing did).
std::string picture(const std::vector<Fact>& now);
std::string news(const std::vector<Fact>& before, const std::vector<Fact>& now);

// Where the NPC is from the player's view: pan (-1 left ... 1 right) and gain (0.2 ... 1) for its voice. False when the game
// could not say (then the voice stays centred and full).
bool placement(const Entity& me, const Entity& ped, float& pan, float& gain);

// The names the tables give: what the model key is called ("a_m_m_aa_corporate_formal_mixed_high_00"), and what a scenario is.
const std::string& modelName(uint64_t key);
const std::string& scenarioNameOf(uint32_t hash);

}  // namespace live
