// See scene.h.
#include "scene.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <unordered_map>

#include "interiorpool.h"
#include "log.h"
#include "natives.h"
#include "text.h"
#include "textfile.h"

using namespace game;

namespace scene {
namespace {

struct Named {
    uint32_t hash;  // how the game names it: joaat of the engine's own name
    const char* what;
};

// The relationship groups worth telling the model about. A name that the game hashes differently simply never matches
// (the log then shows the raw hash); the civilian ones are left unnamed so the model keeps its own invented trade.
const Named kGroups[] = {
    {text::joaat("COP"), "a police officer on duty"},
    {text::joaat("SWAT"), "a SWAT officer"},
    {text::joaat("ARMY"), "a soldier on duty"},
    {text::joaat("MEDIC"), "a paramedic"},
    {text::joaat("FIREMAN"), "a firefighter"},
    {text::joaat("SECURITY"), "a private security guard"},
    {text::joaat("BOUNCER"), "a bouncer"},
    {text::joaat("DEALER"), "a street dealer"},
    {text::joaat("GANG_1"), "a gang member"},
    {text::joaat("GANG_2"), "a gang member"},
    {text::joaat("GANG_3"), "a gang member"},
    {text::joaat("GANG_4"), "a gang member"},
    {text::joaat("GANG_5"), "a gang member"},
    {text::joaat("GANG_6"), "a gang member"},
    {text::joaat("GANG_7"), "a gang member"},
    {text::joaat("GANG_8"), "a gang member"},
    {text::joaat("GANG_9"), "a gang member"},
    {text::joaat("GANG_10"), "a gang member"},
    {text::joaat("GANG_11"), "a gang member"},
    {text::joaat("HILLBILLY"), "a local from out in the hills"},
    {text::joaat("LOST"), "a biker"},
    {text::joaat("VAGOS"), "a gang member"},
    {text::joaat("FAMILIES"), "a gang member"},
    {text::joaat("BALLAS"), "a gang member"},
};

const Named kWeapons[] = {
    {text::joaat("WEAPON_PISTOL"), "a pistol"},
    {text::joaat("WEAPON_COMBATPISTOL"), "a handgun"},
    {text::joaat("WEAPON_APPISTOL"), "a machine pistol"},
    {text::joaat("WEAPON_SMG"), "a submachine gun"},
    {text::joaat("WEAPON_MICROSMG"), "a machine pistol"},
    {text::joaat("WEAPON_CARBINERIFLE"), "a rifle"},
    {text::joaat("WEAPON_ASSAULTRIFLE"), "a rifle"},
    {text::joaat("WEAPON_PUMPSHOTGUN"), "a shotgun"},
    {text::joaat("WEAPON_SAWNOFFSHOTGUN"), "a sawn-off shotgun"},
    {text::joaat("WEAPON_KNIFE"), "a knife"},
    {text::joaat("WEAPON_BAT"), "a baseball bat"},
    {text::joaat("WEAPON_GOLFCLUB"), "a golf club"},
    {text::joaat("WEAPON_BOTTLE"), "a bottle"},
};

const char* lookup(const Named* table, size_t count, uint32_t h) {
    for (size_t i = 0; i < count; i++)
        if (table[i].hash == h) return table[i].what;
    return nullptr;
}

// VoiceCity.looks.txt: what the player wrote of a model — "<model, 16 hex digits> <what it looks like>, one per
// line. The game cannot name a model or describe a body, so the description is taught once per model instead.
// Read once, lazily; a missing file just means no descriptions.
const std::string& lookOf(uint64_t model) {
    static const std::unordered_map<uint64_t, std::string> looks = [] {
        auto t = textfile::readKeyed<uint64_t>(g_dir + L"\\VoiceCity.looks.txt");
        if (!t.empty()) logf("looks: %zu model descriptions in VoiceCity.looks.txt", t.size());
        return t;
    }();
    static const std::string none;
    auto it = looks.find(model);
    return it == looks.end() ? none : it->second;
}

// VoiceCity.places.txt: what the player wrote of an interior — "<interior key, 16 hex digits> <where it is>, one per
// line, e.g. "0f3c11a4d5e6b789 a bar". The game cannot name a venue in words, so the place is taught once per interior
// instead, the way looks are. With interior_names=1 the log prints the key of every interior met, which is what a line
// is made from. Read once, lazily; a missing file just means no places.
std::string placeOf(uint64_t key) {
    static const std::unordered_map<uint64_t, std::string> places = [] {
        auto t = textfile::readKeyed<uint64_t>(g_dir + L"\\VoiceCity.places.txt");
        if (!t.empty()) logf("places: %zu interiors named in VoiceCity.places.txt", t.size());
        return t;
    }();
    return interiorpool::placeFor(places, key);
}

// VoiceCity.streets.txt: "<street hash 8 hex> <name>" (tools/build-streets.py, from the game's road graph).
// GET_STREET_NAME_AT_COORD returns exactly those hashes (19 of 20 road probes in the game, 2026-12-11).
const std::string& streetOf(uint32_t hash) {
    static const std::unordered_map<uint32_t, std::string> streets = [] {
        auto t = textfile::readKeyed<uint32_t>(g_dir + L"\\VoiceCity.streets.txt");
        if (!t.empty()) logf("streets: %zu named in VoiceCity.streets.txt", t.size());
        return t;
    }();
    static const std::string none;
    auto it = streets.find(hash);
    return it == streets.end() ? none : it->second;
}

// The game's list of interiors, found once: where its pointer is, and ViceHook's read that cannot crash (0.12.0 or
// later; looked up by name, so the plugin still loads in an older one).
using MemReadFn = BOOL (*)(const void*, void*, size_t);
using PatternFindFn = void* (*)(const char*, int*);
struct InteriorList {
    MemReadFn memRead = nullptr;
    uintptr_t pointer = 0;  // 0: not found on this game build
    bool read(uintptr_t at, void* out, size_t size) const { return memRead(reinterpret_cast<const void*>(at), out, size) != FALSE; }
};

const InteriorList& interiorList() {
    static const InteriorList list = [] {
        InteriorList l;
        const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        l.memRead = vh ? reinterpret_cast<MemReadFn>(GetProcAddress(vh, "memRead")) : nullptr;
        const auto patternFind = vh ? reinterpret_cast<PatternFindFn>(GetProcAddress(vh, "patternFind")) : nullptr;
        int count = 0;
        void* match = l.memRead && patternFind ? patternFind(interiorpool::kPattern, &count) : nullptr;
        if (match && count == 1)
            l.pointer = interiorpool::listPointer(reinterpret_cast<uintptr_t>(match),
                                                  [&l](uintptr_t a, void* o, size_t n) { return l.read(a, o, n); });
        if (!l.pointer) logf("places: the game's interior list was not found (%d matches): indoors stays unnamed", count);
        return l;
    }();
    return list;
}

// Which interior it is, into the facts. Each one met is logged once.
void nameInterior(int id, Facts& f) {
    const InteriorList& list = interiorList();
    interiorpool::Interior in;
    if (!list.pointer ||
        !interiorpool::find(list.pointer, id, [&list](uintptr_t a, void* o, size_t n) { return list.read(a, o, n); }, in))
        return;
    f.interiorKey = in.key;
    f.place = placeOf(in.key);
    static std::set<uint64_t> met;
    if (met.insert(in.key).second)
        logf("places: interior %d, key %016llx, name %016llx: %s", id, static_cast<unsigned long long>(in.key),
             static_cast<unsigned long long>(in.name), f.place.empty() ? "not named" : f.place.c_str());
}

}  // namespace

bool g_interiorNames = false;

Facts of(const Entity& ped) {
    Facts f;
    f.hour = vh::invoke<int>(N::GET_CLOCK_HOURS);
    f.minute = vh::invoke<int>(N::GET_CLOCK_MINUTES);
    if (f.hour < 0 || f.hour > 23) f.hour = 12;
    if (f.minute < 0 || f.minute > 59) f.minute = 0;
    Vector3 where = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, ped, false);
    int interior = vh::invoke<int>(N::GET_INTERIOR_FROM_ENTITY, ped);
    if (!interior) interior = vh::invoke<int>(N::GET_INTERIOR_AT_COORDS, where);  // the player reads 0 by entity inside the bar, not by coordinates
    f.indoors = interior != 0;
    if (f.indoors) {
        if (g_interiorNames) nameInterior(interior, f);
    } else {
        uint64_t street[4] = {};
        vh::invoke<void>(N::GET_STREET_NAME_AT_COORD, where, reinterpret_cast<uint64_t>(&street[0]), reinterpret_cast<uint64_t>(&street[2]));
        f.street = streetOf(static_cast<uint32_t>(street[0]));
    }
    f.inVehicle = vh::invoke<bool>(N::IS_PED_IN_ANY_VEHICLE, ped, false);
    f.group = vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, ped);
    if (const char* g = lookup(kGroups, sizeof(kGroups) / sizeof(kGroups[0]), f.group)) f.groupName = g;
    f.model = vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, ped);
    f.look = lookOf(f.model);
    f.armed = vh::invoke<bool>(N::IS_PED_ARMED, ped, 0);
    if (f.armed) {
        uint64_t buf[2] = {};
        if (vh::invoke<bool>(N::GET_CURRENT_PED_WEAPON, ped, reinterpret_cast<uint64_t>(buf), 0, false))
            f.weapon = static_cast<uint32_t>(buf[0]);
        if (const char* w = lookup(kWeapons, sizeof(kWeapons) / sizeof(kWeapons[0]), f.weapon)) f.weaponName = w;
    }
    return f;
}

std::string weaponWords(uint32_t weapon) {
    const char* w = lookup(kWeapons, sizeof(kWeapons) / sizeof(kWeapons[0]), weapon);
    return w ? w : "";
}

std::string groupWords(uint32_t group) {
    const char* g = lookup(kGroups, sizeof(kGroups) / sizeof(kGroups[0]), group);
    return g ? g : "";
}

std::string clock(int hour, int minute) {
    char b[8];
    snprintf(b, sizeof(b), "%02d:%02d", hour, minute);
    return b;
}

std::string timeOfDay(int hour) {
    if (hour < 4) return "late at night";
    if (hour < 7) return "just before dawn";
    if (hour < 11) return "morning";
    if (hour < 14) return "midday";
    if (hour < 18) return "afternoon";
    if (hour < 21) return "evening";
    if (hour < 23) return "night";
    return "late at night";
}

std::string describe(const Facts& f, bool male) {
    const char* he = male ? "He" : "She";
    // Where it is: the place the player named for that interior ("a bar") when VoiceCity.places.txt has it, else the
    // bare in/out of doors. A venue is what the model gets wrong most without it: "indoors" is true of a bar, a bank
    // and a bedroom alike.
    std::string where = !f.place.empty() ? "you are in " + f.place
                                         : (f.indoors ? std::string("you are indoors")
                                                  : (f.street.empty() ? std::string("you are outdoors") : "you are outdoors on " + f.street));
    std::string s = "It is " + clock(f.hour, f.minute) + ", " + timeOfDay(f.hour) + " and " + where + ".";
    if (!f.groupName.empty()) s += " " + std::string(he) + " is " + f.groupName + ".";
    if (!f.look.empty()) s += " " + std::string(he) + " looks like " + f.look + ".";
    // What it holds and whether it is in a car change from one minute to the next: live.cpp says them, now and as they change.
    return s;
}

}  // namespace scene
