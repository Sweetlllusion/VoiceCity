// See approach.h.
#include "approach.h"

#include <cmath>
#include <cstdlib>
#include <vector>

#include "actor.h"
#include "convlog.h"
#include "initiative.h"
#include "live.h"
#include "log.h"
#include "ltmenu.h"
#include "mind.h"
#include "npc.h"
#include "roster.h"
#include "turn.h"
#include "voices.h"
#include "vox.h"

using namespace game;

namespace approach {
namespace {

constexpr ULONGLONG kScanEveryMs = 2000, kStepEveryMs = 600, kRetaskMs = 4000;

struct Walker {
    Entity e;
    uint32_t record = 0;
    ULONGLONG since = 0, retask = 0;
};
std::vector<Walker> g_walk;
initiative::Ledger g_ledger;
ULONGLONG g_scanNext = 0, g_stepNext = 0;

float flat(const Vector3& a, const Vector3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

// You are doing something that must not be interrupted by someone coming up to you.
bool youBusy() {
    return turn::g_turn.active || turn::g_sceneNpc.valid() || lt::g_lt.npc.valid() || vox::talking() || vox::speaking();
}

void wander(const Entity& e) {
    if (!exists(e)) return;
    vh::invoke<void>(N::CLEAR_PED_TASKS, e, false, false);
    vh::invoke<void>(N::TASK_WANDER_STANDARD, e, 10.0f, 10);
    vh::invoke<void>(N::SET_PED_KEEP_TASK, e, true);
}

void logOpen(const npc::Watch& w, uint32_t record, bool arrival, float metres) {
    logf("initiative: NPC #%d (record %u) speaks first, %.0f m from you (%s)", w.number, record, static_cast<double>(metres),
         arrival ? "it walked up" : "it noticed you");
    if (convlog::on())
        convlog::write(convlog::Event("initiative").str("how", arrival ? "arrival" : "speak_first").num("npc", w.number).num("record", record)
                           .real("metres", static_cast<double>(metres)));
}

void stepWalkers(ULONGLONG now) {
    const Entity me = npc::g_me;
    const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    for (size_t i = 0; i < g_walk.size();) {
        Walker k = g_walk[i];
        bool done = false;
        if (!exists(k.e)) {
            done = true;
        } else {
            const float d = flat(vh::invoke<Vector3>(N::GET_ENTITY_COORDS, k.e, false), mp);
            switch (initiative::arrivalStep(initiative::g_settings, d, now - k.since, youBusy())) {
                case initiative::Walk::Open: {
                    npc::watch(k.e, "arrival", now);
                    npc::Watch* w = npc::find(k.e);
                    if (w && turn::open(*w, true, now)) {
                        initiative::opened(g_ledger, k.record, now);
                        logOpen(*w, k.record, true, d);
                    } else {
                        logf("initiative: record %u arrived but could not speak (model off or busy): it wanders on", k.record);
                        wander(k.e);
                    }
                    done = true;
                    break;
                }
                case initiative::Walk::GiveUp:
                    logf("initiative: record %u gave up walking to you (%.0f m, %llu s)", k.record, static_cast<double>(d),
                         static_cast<unsigned long long>((now - k.since) / 1000));
                    wander(k.e);
                    done = true;
                    break;
                case initiative::Walk::Keep:
                    if (now >= g_walk[i].retask && !youBusy()) {  // the follow call actor.cpp makes for the `follow` act, in front of you
                        Vector3 off;
                        off.x = 0.f, off.y = 1.6f;
                        vh::invoke<void>(N::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, k.e, me, off, 1.4f, -1, 1.5f, true, false, false, false, false);
                        vh::invoke<void>(N::SET_PED_KEEP_TASK, k.e, true);
                        g_walk[i].retask = now + kRetaskMs;
                    }
                    break;
            }
        }
        if (done) g_walk.erase(g_walk.begin() + static_cast<long>(i));
        else i++;
    }
}

// One look at who is near: an NPC with a roster record that stands within reach may speak first.
void scan(ULONGLONG now) {
    if (!initiative::g_settings.speakFirst || !roster::g_settings.longTerm) return;
    if (youBusy() || !g_walk.empty()) return;
    const Entity me = npc::g_me;
    if (!me.valid() || !exists(me)) return;
    const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    const float reach = static_cast<float>(initiative::g_settings.maxDistance);
    for (const Entity& e : live::nearbyPeds(me)) {
        if (!exists(e) || !vh::invoke<bool>(N::IS_ENTITY_A_PED, e) || vh::invoke<bool>(N::IS_PED_DEAD_OR_DYING, e, true)) continue;
        const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
        const float d = flat(p, mp);
        if (d > reach) continue;
        uint32_t id = npc::recordIdOf(e);  // one the mod brought back, or one already linked
        if (!id) {  // one standing where a record of its model was made: its voice says whether it is that person
            const uint64_t model = vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e);
            if (roster::anyNear(model, p.x, p.y, p.z))
                id = roster::match(model, voices::speaker(voices::identify(e, false).voice), p.x, p.y, p.z);
        }
        if (!id) continue;
        live::Snapshot you = live::read(me, me), it = live::read(e, me);
        initiative::Situation sit;
        sit.youOnFoot = !you.youInVehicle, sit.youWanted = you.wanted > 0, sit.youAiming = you.youAiming || you.youShooting;
        sit.youBusy = youBusy();
        sit.npcOnFoot = !it.inVehicle, sit.npcBusy = it.inCombat || it.fleeing || it.phone || it.ragdoll || it.swimming;  // (a bartender at his bar is in a scenario: that is not busy)
        sit.dist = d;
        const initiative::Verdict v = initiative::mayOpen(initiative::g_settings, g_ledger, id, sit, now, rand() % 100);
        if (v != initiative::Verdict::Yes) continue;
        npc::watch(e, "initiative", now);
        npc::Watch* w = npc::find(e);
        if (!w || w->special) {
            logf("initiative: record %u would speak first but it is a scripted NPC: left alone", id);
            continue;
        }
        if (turn::open(*w, false, now)) {
            initiative::opened(g_ledger, id, now);
            logOpen(*w, id, false, d);
            return;
        }
    }
}

}  // namespace

void arrive(const Entity& ped, uint32_t record, ULONGLONG now) {
    if (!initiative::g_settings.arrival) return;
    g_walk.push_back({ped, record, now, 0});
    logf("initiative: record %u is walking up to you", record);
}

size_t walking() { return g_walk.size(); }

void tick(ULONGLONG now) {
    if (!initiative::g_settings.arrival && !initiative::g_settings.speakFirst) return;
    if (!g_walk.empty() && now >= g_stepNext) {
        g_stepNext = now + kStepEveryMs;
        stepWalkers(now);
    }
    if (now >= g_scanNext) {
        g_scanNext = now + kScanEveryMs;
        scan(now);
    }
}

}  // namespace approach
