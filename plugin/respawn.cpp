// See respawn.h.
#include "respawn.h"

#include <cmath>
#include <ctime>
#include <string>
#include <vector>

#include "actor.h"
#include "approach.h"
#include "convlog.h"
#include "live.h"
#include "log.h"
#include "roster.h"
#include "text.h"
#include "turn.h"
#include "voices.h"

using namespace game;

namespace respawn {
namespace {

constexpr ULONGLONG kFirstDelayMs = 3 * 60000;   // not until the game has been played a while
constexpr ULONGLONG kKeepMs = 20 * 60000;        // a respawned ped is let go after this (unless you are talking to it)
constexpr float kFarAway = 320.f;                // ...or once you are this far from it
constexpr ULONGLONG kSaveEveryMs = 5 * 60000;    // the roster's spots are written this often when they changed

struct Out {
    Entity e;
    uint32_t record = 0;
    ULONGLONG at = 0;
};
std::vector<Out> g_out;
ULONGLONG g_next = 0, g_house = 0, g_save = 0;
bool g_dirty = false;

long long wall() { return static_cast<long long>(time(nullptr)); }

float flat(const Vector3& a, const Vector3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

// Lets the ped go to the game's own population (it is no longer ours), and tells the roster it is not out in the world any more.
void release(const Out& o, const char* why) {
    roster::markOut(o.record, false);
    if (exists(o.e)) {
        Entity q = o.e;
        vh::invoke<void>(N::SET_PED_AS_NO_LONGER_NEEDED, reinterpret_cast<uint64_t>(&q));  // by pointer, as ViceNET calls it
    }
    logf("respawn: record %u let go (%s)", o.record, why);
}

void bringBack(ULONGLONG now) {
    const Entity me = npc::g_me;
    if (!me.valid() || !exists(me)) return;
    live::Snapshot you = live::read(me, me);
    if (you.youInVehicle || you.wanted > 0 || you.youAiming || you.youShooting || you.inCombat || you.swimming) return;
    if (turn::g_sceneNpc.valid()) return;  // you are in a conversation
    if (!g_out.empty()) return;            // one at a time
    if (rand() % 100 >= roster::g_settings.chancePercent) return;
    const long long t = wall();
    const uint64_t seed = static_cast<uint64_t>(t) * 0x9E3779B97F4A7C15ull ^ now;
    const uint32_t id = roster::pickRecord(t, seed);
    roster::Record* rec = roster::find(id);
    if (!rec) return;
    const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    const int hour = vh::invoke<int>(N::GET_CLOCK_HOURS);
    const int spot = roster::pickSpot(*rec, mp.x, mp.y, mp.z, hour, seed >> 7, [](const roster::Spot& s) {
        Vector3 v;
        v.x = s.x, v.y = s.y, v.z = s.z;
        return vh::invoke<bool>(N::IS_SPHERE_VISIBLE, v, 3.0f);  // in view: it would pop in before your eyes
    });
    if (spot < 0) {
        logf("respawn: record %u (%s) qualifies but no spot suits it (%zu known)", id, rec->persona.c_str(), roster::spots().size());
        return;
    }
    const roster::Spot sp = roster::spots()[static_cast<size_t>(spot)];
    Vector3 at;
    at.x = sp.x, at.y = sp.y, at.z = sp.z;
    Ped out;
    if (!spawnPed(rec->model, at, static_cast<float>(rand() % 360), &out) || !out.valid() || !exists(out)) {
        logf("respawn: record %u: the game refused the ped (model %016llx)", id, static_cast<unsigned long long>(rec->model));
        return;
    }
    // It is who the record says: its voice, its persona, its mood. It is not a scripted ped (it carries no options of its own).
    const uint32_t voice = rec->voice ? rec->voice : rec->voiceHash;
    if (voice) {
        vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, out, static_cast<int>(voice));
        voices::assume(out, voice);
    }
    npc::Memory& mem = npc::memoryOf(out);
    mem.persona = rec->persona, mem.mood = rec->mood;
    npc::g_spawned.push_back(out);
    npc::linkRecord(out, rec->id);
    vh::invoke<void>(N::TASK_WANDER_STANDARD, out, 10.0f, 10);
    vh::invoke<void>(N::SET_PED_KEEP_TASK, out, true);
    approach::arrive(out, rec->id, now);  // arrival=1: it walks up to you instead (approach.h); else it only wanders
    rec->respawns++, rec->lastRespawn = t;
    roster::markOut(rec->id, true);
    g_out.push_back({out, rec->id, now});
    roster::save();
    const float dist = flat(mp, at);
    logf("respawn: record %u (%s) is back, %.0f m from you at %s", rec->id, rec->persona.c_str(), static_cast<double>(dist),
         sp.street.empty() ? "an unnamed street" : sp.street.c_str());
    if (convlog::on())
        convlog::write(convlog::Event("respawn").num("record", rec->id).str("persona", rec->persona).str("street", sp.street)
                           .num("hour", hour).real("metres", static_cast<double>(dist)).num("respawns", rec->respawns)
                           .str("last_seen", roster::ago(t - rec->lastSeen)));
}

}  // namespace

bool isRespawned(const Entity& e) {
    for (const Out& o : g_out)
        if (o.e == e) return true;
    return false;
}

void onWatched(npc::Watch& w, ULONGLONG) {
    if (!roster::g_settings.longTerm || !exists(w.e)) return;
    if (!w.recordId) w.recordId = npc::recordIdOf(w.e);  // a ped this mod brought back
    const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
    if (!w.recordId) {  // else: one standing where a record was made, with the same model and voice (a shopkeeper at his shop)
        if (uint32_t id = roster::match(w.model, w.voiceHash, p.x, p.y, p.z)) {
            w.recordId = id;
            npc::linkRecord(w.e, id);
            logf("roster: NPC #%d is taken for record %u (same model, voice and place)", w.number, id);
        }
    }
    if (!w.facts.indoors && !w.facts.inVehicle && !w.facts.street.empty() && !isRespawned(w.e)) {
        roster::Spot s;
        s.x = p.x, s.y = p.y, s.z = p.z, s.hour = w.facts.hour, s.street = w.facts.street, s.at = wall();
        roster::noteSpot(s);
        g_dirty = true;
    }
}

void tick(ULONGLONG now) {
    if (!roster::g_settings.longTerm) return;
    if (now >= g_save && g_dirty) {
        g_save = now + kSaveEveryMs, g_dirty = false;
        roster::save();
    }
    if (!roster::g_settings.respawn) return;
    if (now >= g_house) {  // the ones brought back: gone, far away or old ones are let go
        g_house = now + 5000;
        const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
        for (size_t i = 0; i < g_out.size();) {
            const Out o = g_out[i];
            const bool busy = actor::inScene(o.e);
            const char* why = nullptr;
            if (!exists(o.e)) why = "it is gone";
            else if (!busy && flat(vh::invoke<Vector3>(N::GET_ENTITY_COORDS, o.e, false), mp) > kFarAway) why = "far from you";
            else if (!busy && now - o.at > kKeepMs) why = "it has had its twenty minutes";
            if (why) {
                release(o, why);
                g_out.erase(g_out.begin() + static_cast<long>(i));
            } else {
                i++;
            }
        }
    }
    if (!g_next) g_next = now + kFirstDelayMs;
    if (now < g_next) return;
    g_next = now + static_cast<ULONGLONG>(roster::g_settings.intervalMinutes > 0 ? roster::g_settings.intervalMinutes : 5) * 60000;
    bringBack(now);
}

}  // namespace respawn
