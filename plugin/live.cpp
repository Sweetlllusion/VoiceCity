// See live.h.
#include "live.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <unordered_map>

#include "describe.h"
#include "log.h"
#include "natives.h"
#include "scene.h"
#include "text.h"
#include "textfile.h"

using namespace game;

namespace live {
namespace {

// Two tables of ours (tools/make-pednames.py): "<16 hex> <model name>" and "<8 hex> <scenario name>".
const std::string kNone;

template <typename K>
void loadTable(const wchar_t* file, std::unordered_map<K, std::string>& into, const char* what) {
    std::istringstream in(textfile::readFile(g_dir + L"\\" + file));
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        char h[40] = "", rest[340] = "";
        if (sscanf_s(line.c_str(), "%39s %339[^\r\n]", h, unsigned(sizeof(h)), rest, unsigned(sizeof(rest))) != 2) continue;
        unsigned long long k = strtoull(h, nullptr, 16);
        if (k && rest[0]) into[static_cast<K>(k)] = rest;
    }
    logf("%s: %zu in %ls", what, into.size(), file);
}

// A block of memory the game's own list lives in must be readable before it is read (the game's array, not ours).
bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}

// GET_PED_NEARBY_PEDS (and ..._VEHICLES) write a pointer to the game's array into the first cell: {type, ?, count, ?, element
// type, then 16-byte entity references from qword 5} (as found by Kerosene, and ViceNET reads it the same way: MIT).
void nearby(uint64_t native, const Entity& self, bool withMinusOne, std::vector<Entity>& out) {
    alignas(16) uint64_t buf[8] = {};
    if (withMinusOne) vh::invoke<void>(native, self, reinterpret_cast<uint64_t>(buf), -1);
    else vh::invoke<void>(native, self, reinterpret_cast<uint64_t>(buf));
    uint64_t arr = buf[0];
    if (!readable(arr, 0x30)) return;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    uint64_t count = q[2];
    if (count > 512 || !readable(arr + 0x28, static_cast<size_t>(count) * 16)) return;
    for (uint64_t i = 0; i < count && out.size() < 160; i++) {
        Entity e;
        e.a = q[5 + i * 2], e.b = q[6 + i * 2];
        if (e.valid() && e != self) out.push_back(e);
    }
}

float dist2d(const Vector3& a, const Vector3& b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

std::string weatherWords(uint32_t h) {
    struct W {
        uint32_t hash;
        const char* words;
    };
    static const W kWeather[] = {
        {text::joaat("EXTRASUNNY"), "bright and sunny"}, {text::joaat("SUNNY"), "sunny"},       {text::joaat("CLEAR"), "clear"},
        {text::joaat("CLOUDS"), "cloudy"},               {text::joaat("OVERCAST"), "overcast"}, {text::joaat("RAIN"), "raining"},
        {text::joaat("THUNDER"), "stormy, with thunder"}, {text::joaat("STORM"), "stormy"},     {text::joaat("FOGGY"), "foggy"},
        {text::joaat("SMOG"), "hazy"},                   {text::joaat("CLEARING"), "clearing up after rain"},
        {text::joaat("HAZE"), "hazy"},                   {text::joaat("HUMID"), "humid"},       {text::joaat("DRIZZLE"), "drizzling"},
    };
    for (const W& w : kWeather)
        if (w.hash == h) return w.words;
    static uint32_t logged;
    if (h && h != logged) logged = h, logf("weather: hash %08x is not a name the mod knows", h);
    return std::string();
}

const char* he(bool male) { return male ? "he" : "she"; }
const char* He(bool male) { return male ? "He" : "She"; }
const char* him(bool male) { return male ? "him" : "her"; }
const char* his(bool male) { return male ? "his" : "her"; }

// The weapon a ped holds (GET_CURRENT_PED_WEAPON), 0 when the game does not say.
uint32_t weaponOf(const Entity& ped) {
    uint64_t buf[2] = {};
    return vh::invoke<bool>(N::GET_CURRENT_PED_WEAPON, ped, reinterpret_cast<uint64_t>(buf), 0, false) ? static_cast<uint32_t>(buf[0]) : 0;
}

// --- read(), in its order: the NPC, the player, around them (readAround), then the SDK's extra natives.

void readNpc(const Entity& ped, const Entity& me, Snapshot& s) {
    s.inVehicle = vh::invoke<bool>(N::IS_PED_IN_ANY_VEHICLE, ped, false, false, false);
    s.scenario = vh::invoke<bool>(N::IS_PED_USING_ANY_SCENARIO, ped, false);
    if (s.scenario) {
        s.scenarioHash = vh::invoke<uint32_t>(N::GET_SCENARIO_TYPE_PED_IS_USING, ped);
        s.scenarioName = scenarioNameOf(s.scenarioHash);
    }
    s.phone = s.scenario ? vh::invoke<bool>(N::IS_PED_RUNNING_MOBILE_PHONE_TASK, ped, false) : false;
    s.sprinting = vh::invoke<bool>(N::IS_PED_SPRINTING, ped);
    s.running = !s.sprinting && vh::invoke<bool>(N::IS_PED_RUNNING, ped);
    s.walking = !s.sprinting && !s.running && vh::invoke<bool>(N::IS_PED_WALKING, ped);
    s.still = !s.sprinting && !s.running && !s.walking;
    s.inCombat = vh::invoke<bool>(N::IS_PED_IN_COMBAT, ped, Entity());
    s.fleeing = vh::invoke<bool>(N::IS_PED_FLEEING, ped);
    s.ragdoll = vh::invoke<bool>(N::IS_PED_RAGDOLL, ped);
    s.swimming = vh::invoke<bool>(N::IS_PED_SWIMMING, ped);
    s.drunk = vh::invoke<bool>(N::IS_PED_DRUNK, ped);
    s.ducking = vh::invoke<bool>(N::IS_PED_DUCKING, ped);
    s.armed = vh::invoke<bool>(N::IS_PED_ARMED, ped, 0);
    if (s.armed) s.weapon = weaponOf(ped);
    s.dist = dist2d(vh::invoke<Vector3>(N::GET_ENTITY_COORDS, ped, false), vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false));
    s.facingYou = vh::invoke<bool>(N::IS_PED_FACING_PED, ped, me, 100.f);
}

void readYou(const Entity& me, const Entity& ped, Snapshot& s) {
    const int player = vh::invoke<int>(N::GET_PLAYER_INDEX);
    s.youInVehicle = vh::invoke<bool>(N::IS_PED_IN_ANY_VEHICLE, me, false, false, false);
    s.youSprinting = vh::invoke<bool>(N::IS_PED_SPRINTING, me);
    s.youRunning = !s.youSprinting && vh::invoke<bool>(N::IS_PED_RUNNING, me);
    s.youWalking = !s.youSprinting && !s.youRunning && vh::invoke<bool>(N::IS_PED_WALKING, me);
    s.youSwimming = vh::invoke<bool>(N::IS_PED_SWIMMING, me);
    s.youDucking = vh::invoke<bool>(N::IS_PED_DUCKING, me);
    s.youDrunk = vh::invoke<bool>(N::IS_PED_DRUNK, me);
    s.youShooting = vh::invoke<bool>(N::IS_PED_SHOOTING, me);
    s.youArmed = vh::invoke<bool>(N::IS_PED_ARMED, me, 0);
    if (s.youArmed) {
        s.youWeapon = weaponOf(me);
        s.youAiming = vh::invoke<bool>(N::IS_PLAYER_FREE_AIMING_AT_ENTITY, player, ped);
    }
    const int wanted = vh::invoke<int>(N::GET_PLAYER_WANTED_LEVEL, player);
    s.wanted = wanted >= 0 && wanted <= 6 ? wanted : 0;
}

// The people and cars around the player, from the game's own lists (GET_PED_NEARBY_PEDS), read with care.
void readAround(const Entity& me, const Entity& ped, Snapshot& s) {
    std::vector<Entity> peds, cars;
    nearby(N::GET_PED_NEARBY_PEDS, me, true, peds);
    Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    for (const Entity& e : peds) {
        if (e == ped || !exists(e) || !vh::invoke<bool>(N::IS_ENTITY_A_PED, e) || vh::invoke<bool>(N::IS_PED_DEAD_OR_DYING, e, true)) continue;
        Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
        float d = dist2d(p, mp);
        if (d > 25.f) continue;
        // A passer-by is someone on foot, close, on the same level: the game's list also holds the drivers of the traffic and
        // people on a floor above, and counting those made an ordinary street "crowded" for the model.
        if (d <= 15.f && std::fabs(p.z - mp.z) < 4.f && !vh::invoke<bool>(N::IS_PED_IN_ANY_VEHICLE, e, false, false, false)) {
            s.people++;
            if (d < 6.f) s.nearPeople++;
        }
        uint32_t group = vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, e);
        std::string g = scene::groupWords(group);
        if (g.find("police") != std::string::npos || g.find("SWAT") != std::string::npos) s.police++;
        if (vh::invoke<bool>(N::IS_PED_IN_COMBAT, e, Entity())) s.fighting++;
    }
    nearby(N::GET_PED_NEARBY_VEHICLES, me, false, cars);
    for (const Entity& v : cars) {
        if (!exists(v)) continue;
        Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, v, false);
        if (dist2d(p, mp) <= 40.f) s.vehicles++;
    }
}

// v12: the ViceHook SDK's natives, not yet run in the game; each answer is bounded before it is believed.
void readExtra(const Entity& ped, const Entity& me, Snapshot& s) {
    context::Extra& x = s.extra;
    x.read = true, x.hour = s.hour;
    const int wd = vh::invoke<int>(N::GET_CLOCK_DAY_OF_WEEK), mo = vh::invoke<int>(N::GET_CLOCK_MONTH);
    x.weekday = wd >= 0 && wd <= 6 ? wd : -1, x.month = mo >= 0 && mo <= 11 ? mo : -1;
    auto healthPct = [](const Entity& e) {
        const int hp = vh::invoke<int>(N::GET_ENTITY_HEALTH, e), mx = vh::invoke<int>(N::GET_PED_MAX_HEALTH, e);
        return mx > 0 && hp >= 0 ? (hp * 100) / mx : 100;
    };
    x.youHealthPct = healthPct(me), x.npcHealthPct = healthPct(ped);
    x.youMelee = vh::invoke<bool>(N::IS_PED_IN_MELEE_COMBAT, me);
    x.explosionNear = vh::invoke<bool>(N::IS_EXPLOSION_IN_SPHERE, -1, vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false), 60.0f);
}

// --- facts(), in the order the model reads them: the NPC, the player, around them.

void add(std::vector<Fact>& v, const char* key, const std::string& text, const std::string& gone = std::string()) {
    v.push_back({key, text, gone});
}

// What the NPC is doing, how it is, and how it stands to the player.
void npcFacts(const Snapshot& s, const Who& w, std::vector<Fact>& v) {
    const bool nm = w.male;
    std::string doing;
    if (s.inVehicle) {
        doing = std::string(he(nm)) + " is in a vehicle";
    } else if (!s.scenarioName.empty() || s.scenario) {
        std::string what = describe::scenarioText(s.scenarioName);
        doing = std::string(he(nm)) + " is " + (what.empty() ? std::string("busy with something") : what);
        if (s.phone) doing += ", on " + std::string(his(nm)) + " phone";
    } else if (s.phone) {
        doing = std::string(he(nm)) + " is on " + his(nm) + " phone";
    } else if (s.sprinting) {
        doing = std::string(he(nm)) + " is sprinting";
    } else if (s.running) {
        doing = std::string(he(nm)) + " is running";
    } else if (s.walking) {
        doing = std::string(he(nm)) + " is walking along";
    } else {
        doing = std::string(he(nm)) + " is standing around";
    }
    doing[0] = static_cast<char>(toupper(static_cast<unsigned char>(doing[0])));
    add(v, "npc.doing", doing + ".", std::string(He(nm)) + " is no longer doing that.");
    if (s.fleeing) add(v, "npc.flee", std::string(He(nm)) + " is running away from something.");
    if (s.inCombat) add(v, "npc.combat", std::string(He(nm)) + " is in a fight.");
    if (s.ragdoll) add(v, "npc.down", std::string(He(nm)) + " has just been knocked off " + his(nm) + " feet.");
    if (s.drunk) add(v, "npc.drunk", std::string(He(nm)) + " is visibly drunk.");
    if (s.armed) {
        std::string wp = scene::weaponWords(s.weapon);
        add(v, "npc.weapon", std::string(He(nm)) + " is holding " + (wp.empty() ? "a weapon" : wp) + ".",
            std::string(He(nm)) + " put the weapon away.");
    }
    const char* fmt = s.dist < 2.8f ? "%s is right in front of %s." : s.dist < 6.f ? "%s is a few steps from %s." :
                      s.dist < 14.f ? "%s is some distance from %s, calling across." : "%s is far from %s, shouting.";
    char b[200];
    snprintf(b, sizeof(b), fmt, He(nm), w.you.c_str());
    add(v, "npc.dist", b);
    if (!s.facingYou && !s.inVehicle)
        add(v, "npc.facing", std::string(He(nm)) + " is not looking at " + w.you + ".", std::string(He(nm)) + " turned to face " + w.you + ".");
}

// What the player is doing, then what the SDK's extra natives said (context.h).
void youFacts(const Snapshot& s, const Who& w, std::vector<Fact>& v) {
    const std::string& you = w.you;
    if (s.youInVehicle) {
        add(v, "you.vehicle", you + " is in a vehicle.", you + " got out of the vehicle.");
    } else if (s.youSwimming) {
        add(v, "you.move", you + " is swimming.");
    } else if (s.youSprinting) {
        add(v, "you.move", you + " is sprinting.");
    } else if (s.youRunning) {
        add(v, "you.move", you + " is running.");
    } else if (s.youDucking) {
        add(v, "you.move", you + " is crouching.");
    }
    if (s.youArmed) {
        std::string wp = scene::weaponWords(s.youWeapon);
        std::string t = you + " is holding " + (wp.empty() ? std::string("a weapon") : wp);
        if (s.youShooting) t += " and is firing it";
        else if (s.youAiming) t += std::string(", pointing it at ") + him(w.male);
        t += ".";
        add(v, "you.weapon", t, you + " put the weapon away.");
    }
    if (s.youDrunk) add(v, "you.drunk", you + " is visibly drunk.");
    if (s.wanted > 0) {
        char b[160];
        snprintf(b, sizeof(b), "The police are after %s (wanted level %d).", you.c_str(), s.wanted);
        add(v, "you.wanted", b, you + " is no longer wanted by the police.");
    }
    for (const context::Sentence& c : context::sentences(s.extra, you, w.youMale, w.male)) add(v, c.key.c_str(), c.text, c.gone);
}

// Around. Plain words, and "many" only when there are: a model reads "quite a few people" on a normal street as a crowd and
// plays to it. Told once with the picture; a count that changes is not news (quiet). Traffic is not told at all: the player
// talks to people on foot, and "traffic is heavy" only made the street sound louder than it was.
void aroundFacts(const Snapshot& s, std::vector<Fact>& v) {
    v.push_back({"around.people", s.people == 0 ? "Nobody else is close by." : s.people <= 3 ? "A few other people are around." :
                                  s.people <= 11 ? "Other people are around." : "Many people are around them.",
                 std::string(), true});
    if (s.police > 0)
        add(v, "around.police", s.police == 1 ? "A police officer is nearby." : "Police officers are nearby.", "The police nearby have gone.");
    if (s.fighting > 0) add(v, "around.fight", "A fight is going on nearby.", "The fight nearby is over.");
    // Fair weather goes without saying at night.
    const bool fair = s.weather == "clear" || s.weather == "sunny" || s.weather == "bright and sunny";
    if (!s.weather.empty() && (!fair || (s.hour >= 7 && s.hour < 20))) add(v, "around.weather", "The weather: " + s.weather + ".");
}

}  // namespace

const std::string& modelName(uint64_t key) {
    static std::unordered_map<uint64_t, std::string> t;
    static bool loaded = false;
    if (!loaded) loaded = true, loadTable(L"ViceVersa.pednames.txt", t, "models named");
    auto it = t.find(key);
    return it == t.end() ? kNone : it->second;
}

const std::string& scenarioNameOf(uint32_t hash) {
    static std::unordered_map<uint32_t, std::string> t;
    static bool loaded = false;
    if (!loaded) loaded = true, loadTable(L"ViceVersa.scenarios.txt", t, "scenarios named");
    auto it = t.find(hash);
    return it == t.end() ? kNone : it->second;
}

std::vector<Entity> nearbyPeds(const Entity& me) {
    std::vector<Entity> v;
    nearby(N::GET_PED_NEARBY_PEDS, me, true, v);
    return v;
}

Snapshot read(const Entity& ped, const Entity& me) {
    Snapshot s;
    s.hour = vh::invoke<int>(N::GET_CLOCK_HOURS);
    s.minute = vh::invoke<int>(N::GET_CLOCK_MINUTES);
    if (s.hour < 0 || s.hour > 23) s.hour = 12;
    readNpc(ped, me, s);
    readYou(me, ped, s);
    uint32_t w = vh::invoke<uint32_t>(N::GET_NEXT_WEATHER_TYPE_HASH_NAME);
    if (!w) w = vh::invoke<uint32_t>(N::GET_PREV_WEATHER_TYPE_HASH_NAME);
    s.weather = weatherWords(w);
    readAround(me, ped, s);
    if (g_extraContext) readExtra(ped, me, s);
    return s;
}

std::vector<Fact> facts(const Snapshot& s, const Who& w) {
    std::vector<Fact> v;
    npcFacts(s, w, v);
    youFacts(s, w, v);
    aroundFacts(s, v);
    return v;
}

std::string picture(const std::vector<Fact>& now) {
    std::string s;
    for (const Fact& f : now) s += (s.empty() ? "" : " ") + f.text;
    return s;
}

std::string news(const std::vector<Fact>& before, const std::vector<Fact>& now) {
    std::string s;
    for (const Fact& f : now) {
        if (f.quiet) continue;
        const Fact* old = nullptr;
        for (const Fact& b : before)
            if (b.key == f.key) old = &b;
        if (!old || old->text != f.text) s += (s.empty() ? "" : " ") + f.text;
    }
    for (const Fact& b : before) {
        bool still = false;
        for (const Fact& f : now) still = still || f.key == b.key;
        if (!still && !b.gone.empty()) s += (s.empty() ? "" : " ") + b.gone;
    }
    return s;
}

bool placement(const Entity& me, const Entity& ped, float& pan, float& gain) {
    Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, ped, false);
    Vector3 m = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    float dx = p.x - m.x, dy = p.y - m.y;
    float d = std::sqrt(dx * dx + dy * dy);
    if (!std::isfinite(d) || d > 200.f) return false;
    // Which way is the camera looking: its yaw, else the player's heading. GTA's heading is counter-clockwise from north.
    Vector3 rot = vh::invoke<Vector3>(N::GET_FINAL_RENDERED_CAM_ROT, 2);
    float yaw = rot.z;
    if (!std::isfinite(yaw) || (rot.x == 0 && rot.y == 0 && rot.z == 0)) yaw = vh::invoke<float>(N::GET_ENTITY_HEADING, me);
    const float r = yaw * 3.14159265f / 180.f;
    const float fx = -std::sin(r), fy = std::cos(r);  // forward
    const float rx = std::cos(r), ry = std::sin(r);   // right
    float right = dx * rx + dy * ry, fwd = dx * fx + dy * fy;
    float len = std::sqrt(right * right + fwd * fwd);
    pan = len < 0.3f ? 0.f : right / len;  // sin of the angle off the camera's axis: -1 hard left, 1 hard right
    if (pan > 1.f) pan = 1.f;
    if (pan < -1.f) pan = -1.f;
    pan *= 0.75f;  // never hard to one ear: a voice in the street is in both
    gain = d <= 3.f ? 1.f : 1.f - (d - 3.f) / 40.f;
    if (gain < 0.2f) gain = 0.2f;
    return true;
}

}  // namespace live
