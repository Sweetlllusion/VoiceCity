// See remote.h.
#include "remote.h"

#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "actor.h"
#include "live.h"
#include "log.h"
#include "mind.h"
#include "ltmenu.h"
#include "npc.h"
#include "speech.h"
#include "subtitle.h"
#include "turn.h"
#include "text.h"
#include "voices.h"
#include "vox.h"
#include "main.h"

using namespace game;
using namespace text;

namespace remote {

static Entity g_target;  // set by near/spawn
static std::deque<std::string> g_queue;  // commands waiting their turn (a `wait <ms>` holds the ones behind it)
static ULONGLONG g_waitUntil;
static ULONGLONG g_talkUntil;  // a remote push to talk, to end

static Entity targetNpc() {
    if (g_target.valid() && exists(g_target)) return g_target;
    if (lt::g_lt.npc.valid() && exists(lt::g_lt.npc)) return lt::g_lt.npc;
    for (auto& w : npc::g_watched)
        if (exists(w.e)) return w.e;
    return Entity();
}

static void run(const std::string& line, ULONGLONG now) {
    size_t sp = line.find(' ');
    std::string cmd = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
    if (cmd == "sub") {
        size_t bar = rest.find('|');
        std::string who = bar == std::string::npos ? "" : rest.substr(0, bar);
        subtitle::say(who, bar == std::string::npos ? rest : rest.substr(bar + 1), now);
        logf("remote: subtitle %s", rest.c_str());
    } else if (cmd == "say" || cmd == "you") {
        std::istringstream in(rest);
        std::string ctx;
        int take = 0;
        in >> ctx >> take;
        Entity who = cmd == "you" ? Entity(npc::g_me) : targetNpc();
        if (!who.valid()) {
            logf("remote: %s %s: no NPC", cmd.c_str(), ctx.c_str());
            return;
        }
        speech::Said s = speech::sayNamed(who, ctx, -1, cmd == "you" ? targetNpc() : Entity(npc::g_me), take);
        logf("remote: %s %s take %d -> %s (%s) as %s%s%s%s", cmd.c_str(), ctx.c_str(), take, s.ok ? "played" : "refused",
             s.how.c_str(), s.line.c_str(), s.tried.c_str(), s.text.empty() ? "" : " says: ", s.text.c_str());
        if (s.ok && !s.text.empty()) subtitle::say(cmd == "you" ? "You" : "NPC", s.text, now, static_cast<ULONGLONG>(s.ms) + 900);
    } else if (cmd == "near") {
        float r = rest.empty() ? 12.f : static_cast<float>(atof(rest.c_str()));
        Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
        uint64_t buf[8] = {};
        Entity e = outEntity(vh::invoke<bool>(N::GET_CLOSEST_PED, p, r, true, true, reinterpret_cast<uint64_t>(buf), true, true,
                                              true, true),
                             buf);
        if (e.valid() && e != npc::g_me && vh::invoke<bool>(N::IS_PED_HUMAN, e)) {
            g_target = e;
            logf("remote: target is %s, model %016llx, %s", npc::tag(e).c_str(),
                 static_cast<unsigned long long>(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)),
                 vh::invoke<bool>(N::IS_PED_MALE, e) ? "male" : "female");
        } else {
            logf("remote: no ped within %.0f m", r);
        }
    } else if (cmd == "spawn") {
        uint64_t key = strtoull(rest.c_str(), nullptr, 16);
        Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
        Vector3 f = vh::invoke<Vector3>(N::GET_ENTITY_FORWARD_VECTOR, npc::g_me);
        Vector3 at;
        at.x = p.x + f.x * 2.2f, at.y = p.y + f.y * 2.2f, at.z = p.z;
        Ped out;
        bool ok = spawnPed(key, at, 0.f, &out);
        if (ok && out.valid()) g_target = out, npc::g_spawned.push_back(out);
        logf("remote: spawn %016llx -> %s", static_cast<unsigned long long>(key), ok ? npc::tag(out).c_str() : "refused");
    } else if (cmd == "voice") {
        Entity who = targetNpc();
        unsigned v = static_cast<unsigned>(strtoul(rest.c_str(), nullptr, 16));
        if (who.valid()) vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, who, static_cast<int>(v)), voices::assume(who, v);
        logf("remote: voice %08x for %s", v, who.valid() ? npc::tag(who).c_str() : "nobody");
    } else if (cmd == "tts") {  // tts <who>|<text>[|<mood>]: the free-text path, in the target NPC's voice (in a mood's clip)
        size_t bar = rest.find('|');
        std::string who = bar == std::string::npos ? "NPC" : rest.substr(0, bar);
        std::string text = bar == std::string::npos ? rest : rest.substr(bar + 1), mood;
        if (size_t bar2 = text.find('|'); bar2 != std::string::npos) mood = text.substr(bar2 + 1), text.resize(bar2);
        Entity e = targetNpc();
        voices::Id id = e.valid() ? voices::identify(e, false) : voices::Id();
        bool male = e.valid() && vh::invoke<bool>(N::IS_PED_MALE, e);
        bool ok = vox::speak(who, text, id.voice, male, 0, mood);
        logf("remote: tts %s%s -> %s", text.c_str(), mood.empty() ? "" : (" (" + mood + ")").c_str(), ok ? "asked" : "not set up");
    } else if (cmd == "talk") {  // talk <ms>: push to talk for that long, as if the key were held
        g_talkUntil = now + static_cast<ULONGLONG>(rest.empty() ? 3000 : atoi(rest.c_str()));
        vox::talkDown();
        logf("remote: talk until +%s ms", rest.empty() ? "3000" : rest.c_str());
    } else if (cmd == "heard") {  // heard <wav path>: as if the microphone had recorded that file
        std::wstring p(rest.begin(), rest.end());
        logf("remote: heard %s -> %s", rest.c_str(), vox::transcribeFile(p) ? "sent" : "not sent");
    } else if (cmd == "said") {   // said <words>: as if the server had understood these words
        vox::inject(rest);
        logf("remote: said %s", rest.c_str());
    } else if (cmd == "choose") {  // choose <0|1>: as if the LT menu's A (0) or X (1) had been pressed
        int slot = atoi(rest.c_str());
        if (npc::Watch* w = npc::find(lt::g_lt.npc)) turn::choose(*w, slot ? 1 : 0, now);
        else logf("remote: choose: no LT menu on a watched NPC");
    } else if (cmd == "pick") {  // pick <0|1>: the target NPC gets the A (0) or X (1) reply of the menu, with no lock-on and no LT (for unattended tests)
        Entity e = targetNpc();
        if (!e.valid()) {
            logf("remote: pick: nobody");
        } else {
            npc::watch(e, "remote", now);
            if (npc::Watch* w = npc::find(e)) turn::choose(*w, atoi(rest.c_str()) ? 1 : 0, now);
        }
    } else if (cmd == "speak") {  // speak <words>: as if you had said them aloud to the target NPC (no microphone, no lock-on)
        Entity e = targetNpc();
        if (!e.valid()) {
            logf("remote: speak: nobody");
        } else {
            npc::watch(e, "remote", now);
            if (npc::Watch* w = npc::find(e)) turn::spoke(*w, rest, now);
        }
    } else if (cmd == "open") {  // open [arrival]: the target NPC speaks first, as speak_first or arrival would have it
        Entity e = targetNpc();
        if (!e.valid()) {
            logf("remote: open: nobody");
        } else {
            npc::watch(e, "remote", now);
            if (npc::Watch* w = npc::find(e)) logf("remote: open -> %s", turn::open(*w, rest == "arrival", now) ? "it speaks" : "refused");
        }
    } else if (cmd == "endscene") {  // endscene: the conversation ends as if you had walked away (memory written, menu dropped)
        if (turn::g_sceneNpc.valid()) {
            mind::endScene(turn::g_sceneNpc);
            if (lt::g_lt.npc == turn::g_sceneNpc) lt::dropLt();
            turn::g_sceneNpc = Entity();
        }
        logf("remote: endscene");
    } else if (cmd == "probe") {  // probe [me]: what marks the target (or you) as scripted
        Entity e = rest == "me" ? Entity(npc::g_me) : targetNpc();
        if (!e.valid()) {
            logf("remote: probe: nobody");
        } else {
            logf("remote: probe %s: mission entity %d, script %08x, personality %08x, interaction personality %08x, in conversation %d, model %016llx",
                 e == npc::g_me ? "you" : npc::tag(e).c_str(), vh::invoke<bool>(N::IS_ENTITY_A_MISSION_ENTITY, e),
                 vh::invoke<uint32_t>(N::GET_ENTITY_SCRIPT, e), vh::invoke<uint32_t>(N::GET_PED_PERSONALITY, e),
                 vh::invoke<uint32_t>(N::GET_PED_INTERACTION_PERSONALITY, e), vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, e, false),
                 static_cast<unsigned long long>(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)));
        }
    } else if (cmd == "live") {  // live: what the game says is happening around the target and you (live.cpp), as the model would be told
        Entity e = targetNpc();
        if (!e.valid()) {
            logf("remote: live: nobody");
        } else {
            live::Snapshot sn = live::read(e, npc::g_me);
            live::Who who;
            who.you = "Jason", who.youMale = vh::invoke<bool>(N::IS_PED_MALE, npc::g_me), who.male = vh::invoke<bool>(N::IS_PED_MALE, e);
            logf("remote: live %s: %s", npc::tag(e).c_str(), live::picture(live::facts(sn, who)).c_str());
            float pan = 0, gain = 1;
            bool ok = live::placement(npc::g_me, e, pan, gain);
            logf("remote: live: scenario %08x \"%s\", model \"%s\", pan %.2f gain %.2f (%s), people %d police %d fighting %d cars %d, wanted %d",
                 sn.scenarioHash, sn.scenarioName.c_str(), live::modelName(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)).c_str(),
                 static_cast<double>(pan), static_cast<double>(gain), ok ? "placed" : "unknown", sn.people, sn.police, sn.fighting,
                 sn.vehicles, sn.wanted);
        }
    } else if (cmd == "facts") {  // facts [me]: raw answers of the natives that might give more facts, for the target (or you): which ones work
        Entity e = rest == "me" ? Entity(npc::g_me) : targetNpc();
        if (!e.valid()) {
            logf("remote: facts: nobody");
        } else {
            logf("remote: facts %s: health %d/%d, money %u, population type %08x, entity type %u, alpha %d, in group %d, carrying %d, on screen %d, in water %d",
                 e == npc::g_me ? "you" : npc::tag(e).c_str(), vh::invoke<int>(N::GET_ENTITY_HEALTH, e), vh::invoke<int>(N::GET_PED_MAX_HEALTH, e),
                 vh::invoke<uint32_t>(N::GET_PED_MONEY, e), vh::invoke<uint32_t>(N::GET_ENTITY_POPULATION_TYPE, e),
                 vh::invoke<uint32_t>(N::GET_ENTITY_TYPE, e), vh::invoke<int>(N::GET_ENTITY_ALPHA, e), vh::invoke<bool>(N::IS_PED_IN_GROUP, e, false),
                 vh::invoke<bool>(N::IS_PED_CARRYING_SOMETHING, e, 0), vh::invoke<bool>(N::IS_ENTITY_ON_SCREEN, e), vh::invoke<bool>(N::IS_ENTITY_IN_WATER, e));
            std::string vit;
            for (int i = 0; i < 8; i++) {
                char b[64];
                snprintf(b, sizeof(b), " %d=%.1f/%.1f", i, static_cast<double>(vh::invoke<float>(N::VI_GET_PED_VITAL, e, i)),
                         static_cast<double>(vh::invoke<float>(N::VI_GET_PED_VITAL_MAX, e, i)));
                vit += b;
            }
            logf("remote: facts: vitals%s | usable %d, persistent character %08x, default group %08x (now %08x), writhing %d, arrested %d",
                 vit.c_str(), vh::invoke<bool>(N::VI_IS_PED_USABLE, e, 0), vh::invoke<uint32_t>(N::VI_GET_PERSCHAR_CHARACTER_HASH, e),
                 vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH, e), vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, e),
                 vh::invoke<bool>(N::IS_PED_IN_WRITHE, e), vh::invoke<int>(N::IS_PED_BEING_ARRESTED, e));
            logf("remote: facts: world: rain %.2f snow %.2f wind %.2f, day %d of month %d (0-based) %d, weekday %d, player character %08x, your last vehicle %d",
                 static_cast<double>(vh::invoke<float>(N::GET_RAIN_LEVEL)), static_cast<double>(vh::invoke<float>(N::GET_SNOW_LEVEL)),
                 static_cast<double>(vh::invoke<float>(N::GET_WIND_SPEED)), vh::invoke<int>(N::GET_CLOCK_DAY_OF_MONTH), vh::invoke<int>(N::GET_CLOCK_MONTH),
                 vh::invoke<int>(N::GET_CLOCK_YEAR), vh::invoke<int>(N::GET_CLOCK_DAY_OF_WEEK), vh::invoke<uint32_t>(N::VI_GET_PLAYER_CHARACTER_HASH, 0),
                 vh::invoke<int>(N::VI_GET_PLAYERS_LAST_VEHICLE_B));
        }
    } else if (cmd == "act") {  // act <stay|walk_away|flee|fight|follow|stop_following|hands_up> [mood]: as if the model had decided it
        std::istringstream in(rest);
        std::string act, mood = "neutral";
        in >> act >> mood;
        if (npc::Watch* w = npc::find(targetNpc())) {
            std::string why;
            std::string done = actor::perform(*w, act, mood, now, why);
            logf("remote: act %s (mood %s) -> %s%s%s", act.c_str(), mood.c_str(), done.c_str(), why.empty() ? "" : ": ", why.c_str());
        } else {
            logf("remote: act: the target is not watched");
        }
    } else if (cmd == "face") {  // face: the target stops and faces you, hushed, as at the talk button (ends with `unface`)
        if (npc::Watch* w = npc::find(targetNpc())) {
            mind::ensureMind(*w, now);
            actor::begin(*w, now);
            logf("remote: face %s", npc::tag(w->e).c_str());
        }
    } else if (cmd == "unface") {
        actor::end(targetNpc(), now);
        logf("remote: unface");
    } else if (cmd == "tp") {  // tp x y z: put you there and hold you still (the sweep reads `where` after a `wait`)
        static Vector3 home;
        static bool homeKnown = false;
        if (!homeKnown) {  // the first tp remembers where you were, for `tp home`
            home = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
            homeKnown = true;
        }
        float x = 0, y = 0, z = 0;
        Vector3 to;
        if (rest == "home") {
            to = home;
        } else {
            std::istringstream in(rest);
            in >> x >> y >> z;
            to.x = x, to.y = y, to.z = z;
        }
        x = to.x, y = to.y, z = to.z;
        vh::invoke<void>(N::SET_ENTITY_INVINCIBLE, npc::g_me, true);
        vh::invoke<void>(N::FREEZE_ENTITY_POSITION, npc::g_me, true);
        vh::invoke<void>(N::SET_ENTITY_COORDS_NO_OFFSET, npc::g_me, to, false, false, true, 0.f);
        vh::invoke<void>(N::REQUEST_COLLISION_AT_COORD, to);
        logf("remote: tp to %.1f, %.1f, %.1f", static_cast<double>(x), static_cast<double>(y), static_cast<double>(z));
        if (rest == "home") {
            vh::invoke<void>(N::FREEZE_ENTITY_POSITION, npc::g_me, false);
            vh::invoke<void>(N::SET_ENTITY_INVINCIBLE, npc::g_me, false);
        }
    } else if (cmd == "unfreeze") {
        vh::invoke<void>(N::FREEZE_ENTITY_POSITION, npc::g_me, false);
        vh::invoke<void>(N::SET_ENTITY_INVINCIBLE, npc::g_me, false);
        logf("remote: unfrozen");
    } else if (cmd == "where") {  // where [npc]: every way the game will tell where you (or the target) are, raw
        Entity e = rest == "npc" ? targetNpc() : Entity(npc::g_me);
        if (!e.valid()) {
            logf("remote: where: nobody");
        } else {
            Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
            uint64_t street[4] = {};  // two 16-byte slots, so a Hash or an int64 each lands whole
            vh::invoke<void>(N::GET_STREET_NAME_AT_COORD, p, reinterpret_cast<uint64_t>(&street[0]),
                             reinterpret_cast<uint64_t>(&street[2]));
            int interior = vh::invoke<int>(N::GET_INTERIOR_FROM_ENTITY, e);
            int at = vh::invoke<int>(N::GET_INTERIOR_AT_COORDS, p);
            uint64_t loc[4] = {}, name[4] = {}, loc2[4] = {}, name2[4] = {};
            if (interior)
                vh::invoke<void>(N::GET_INTERIOR_LOCATION_AND_NAMEHASH, interior, reinterpret_cast<uint64_t>(&loc[0]),
                                 reinterpret_cast<uint64_t>(&name[0]));
            if (at)  // the handle from the coordinates works where the entity's own reads 0 (seen on the player in the bar)
                vh::invoke<void>(N::GET_INTERIOR_LOCATION_AND_NAMEHASH, at, reinterpret_cast<uint64_t>(&loc2[0]),
                                 reinterpret_cast<uint64_t>(&name2[0]));
            logf("remote: where interior-at-coords loc %016llx %016llx name %016llx %016llx", static_cast<unsigned long long>(loc2[0]),
                 static_cast<unsigned long long>(loc2[1]), static_cast<unsigned long long>(name2[0]), static_cast<unsigned long long>(name2[1]));
            uint32_t room = vh::invoke<uint32_t>(N::GET_ROOM_KEY_FROM_ENTITY, e);
            uint32_t area = vh::invoke<uint32_t>(N::FIND_SCRIPT_AREA_AT_COORDS, p);
            logf("remote: where %s at %.2f, %.2f, %.2f | street %016llx %016llx / crossing %016llx %016llx | interior %d (at coords %d) "
                 "loc %016llx %016llx name %016llx %016llx | room %08x | script area %08x",
                 e == npc::g_me ? "you" : npc::tag(e).c_str(), static_cast<double>(p.x), static_cast<double>(p.y),
                 static_cast<double>(p.z), static_cast<unsigned long long>(street[0]), static_cast<unsigned long long>(street[1]),
                 static_cast<unsigned long long>(street[2]), static_cast<unsigned long long>(street[3]), interior, at,
                 static_cast<unsigned long long>(loc[0]), static_cast<unsigned long long>(loc[1]),
                 static_cast<unsigned long long>(name[0]), static_cast<unsigned long long>(name[1]), room, area);
        }
    } else if (cmd == "itarget") {  // the interaction target with each pair of flags
        int player = vh::invoke<int>(N::GET_PLAYER_INDEX);
        std::string o;
        for (int f = 0; f < 4; f++) {
            uint64_t buf[16] = {};
            bool ok = vh::invoke<bool>(N::GET_PLAYER_INTERACTION_TARGET_ENTITY, player, reinterpret_cast<uint64_t>(buf), (f & 1) != 0, (f & 2) != 0);
            Entity e = outEntity(ok, buf);
            o += std::string(" [") + ((f & 1) ? "T" : "F") + ((f & 2) ? "T" : "F") + " " + (ok ? "ok " : "no ") + (e.valid() ? npc::tag(e) : std::string("-")) + "]";
        }
        logf("remote: interaction target:%s", o.c_str());
    } else if (cmd == "vol") {  // vol <me|npc> <float>: the ped's voice volume
        std::istringstream in(rest);
        std::string who;
        float v = 1.f;
        in >> who >> v;
        Entity e = who == "me" ? Entity(npc::g_me) : targetNpc();
        if (e.valid()) vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, v);
        logf("remote: voice volume of %s -> %.2f", e.valid() ? (e == npc::g_me ? "you" : npc::tag(e).c_str()) : "nobody", static_cast<double>(v));
    } else if (cmd == "sayp") {  // sayp <me|npc> <ctx> <take> <speech params preset>: one line, played with that preset
        std::istringstream in(rest);
        std::string who, ctx, preset;
        int take = 0;
        in >> who >> ctx >> take >> preset;
        Entity e = who == "me" ? Entity(npc::g_me) : targetNpc();
        if (!e.valid()) {
            logf("remote: sayp: nobody");
        } else {
            uint32_t h = speech::contextOf(e, ctx.c_str());
            Entity listener = e == npc::g_me ? targetNpc() : Entity(npc::g_me);
            bool ok = h && speech::playSpeech(e, h, preset == "-" ? 0 : joaat(preset.c_str()), listener, take);
            logf("remote: sayp %s %s take %d preset %s -> %s", who.c_str(), ctx.c_str(), take, preset.c_str(), ok ? "played" : "refused");
        }
    } else if (cmd == "wait") {  // handled in poll
    } else if (cmd == "log") {
        logf("remote: %s", rest.c_str());
    } else {
        logf("remote: unknown command %s", line.c_str());
    }
}

void poll(ULONGLONG now) {
    if (g_talkUntil && now >= g_talkUntil) g_talkUntil = 0, vox::talkUp();
    // The queue: commands run in order, and `wait <ms>` holds back the ones behind it.
    while (!g_queue.empty() && now >= g_waitUntil) {
        std::string line = g_queue.front();
        g_queue.pop_front();
        if (line.rfind("wait ", 0) == 0) {
            g_waitUntil = now + static_cast<ULONGLONG>(atoi(line.c_str() + 5));
            break;
        }
        run(line, now);
    }
    static ULONGLONG next;
    if (now < next) return;
    next = now + 500;
    std::wstring path = g_dir + L"\\ViceVersa.cmd.txt";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    std::string content;
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) return;
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }
    if (content.empty()) return;
    if (!DeleteFileW(path.c_str())) return;  // someone is writing it: next time
    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') g_queue.push_back(line);
    }
}

}  // namespace remote
