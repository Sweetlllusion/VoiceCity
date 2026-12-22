// See remote.h. Each command is a small function; kCommands at the end names them, with their arguments and what they do.
#include "remote.h"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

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
namespace {

using ull = unsigned long long;

Entity g_target;                  // set by near/spawn
std::deque<std::string> g_queue;  // commands waiting their turn (a `wait <ms>` holds the ones behind it)
ULONGLONG g_waitUntil;
ULONGLONG g_talkUntil;  // a remote push to talk, to end
Vector3 g_home;         // where you were before the first `tp`, for `tp home`
bool g_homeKnown;

// The NPC the commands act on: the one `near` or `spawn` chose, else the LT menu's, else the first watched one.
Entity targetNpc() {
    if (g_target.valid() && exists(g_target)) return g_target;
    if (lt::g_lt.npc.valid() && exists(lt::g_lt.npc)) return lt::g_lt.npc;
    for (auto& w : npc::g_watched)
        if (exists(w.e)) return w.e;
    return Entity();
}

// "me" names your character; anything else, the target.
Entity meOrTarget(const std::string& arg) { return arg == "me" ? Entity(npc::g_me) : targetNpc(); }

std::string nameOf(Entity e) { return e == npc::g_me ? std::string("you") : npc::tag(e); }

// The target, watched as if you had turned to it (pick, speak, open); null, and said in the log, when there is none.
npc::Watch* watchedTarget(const char* cmd, ULONGLONG now) {
    Entity e = targetNpc();
    if (!e.valid()) {
        logf("remote: %s: nobody", cmd);
        return nullptr;
    }
    npc::watch(e, "remote", now);
    return npc::find(e);
}

void holdYou(bool still) {
    vh::invoke<void>(N::SET_ENTITY_INVINCIBLE, npc::g_me, still);
    vh::invoke<void>(N::FREEZE_ENTITY_POSITION, npc::g_me, still);
}

// --- What is said and shown

void cmdSub(const std::string& rest, ULONGLONG now) {
    size_t bar = rest.find('|');
    std::string who = bar == std::string::npos ? "" : rest.substr(0, bar);
    subtitle::say(who, bar == std::string::npos ? rest : rest.substr(bar + 1), now);
    logf("remote: subtitle %s", rest.c_str());
}

// A line of the game's own: the target says it to you, or (you) your character says it to the target.
void sayLine(bool you, const std::string& rest, ULONGLONG now) {
    const char* cmd = you ? "you" : "say";
    std::istringstream in(rest);
    std::string ctx;
    int take = 0;
    in >> ctx >> take;
    Entity who = you ? Entity(npc::g_me) : targetNpc();
    if (!who.valid()) {
        logf("remote: %s %s: no NPC", cmd, ctx.c_str());
        return;
    }
    speech::Said s = speech::sayNamed(who, ctx, -1, you ? targetNpc() : Entity(npc::g_me), take);
    logf("remote: %s %s take %d -> %s (%s) as %s%s%s%s", cmd, ctx.c_str(), take, s.ok ? "played" : "refused", s.how.c_str(),
         s.line.c_str(), s.tried.c_str(), s.text.empty() ? "" : " says: ", s.text.c_str());
    if (s.ok && !s.text.empty()) subtitle::say(you ? "You" : "NPC", s.text, now, static_cast<ULONGLONG>(s.ms) + 900);
}
void cmdSay(const std::string& rest, ULONGLONG now) { sayLine(false, rest, now); }
void cmdYou(const std::string& rest, ULONGLONG now) { sayLine(true, rest, now); }

void cmdSayp(const std::string& rest, ULONGLONG) {
    std::istringstream in(rest);
    std::string who, ctx, preset;
    int take = 0;
    in >> who >> ctx >> take >> preset;
    Entity e = meOrTarget(who);
    if (!e.valid()) {
        logf("remote: sayp: nobody");
        return;
    }
    uint32_t h = speech::contextOf(e, ctx.c_str());
    Entity listener = e == npc::g_me ? targetNpc() : Entity(npc::g_me);
    bool ok = h && speech::playSpeech(e, h, preset == "-" ? 0 : joaat(preset.c_str()), listener, take);
    logf("remote: sayp %s %s take %d preset %s -> %s", who.c_str(), ctx.c_str(), take, preset.c_str(), ok ? "played" : "refused");
}

void cmdTts(const std::string& rest, ULONGLONG) {
    size_t bar = rest.find('|');
    std::string who = bar == std::string::npos ? "NPC" : rest.substr(0, bar);
    std::string text = bar == std::string::npos ? rest : rest.substr(bar + 1), mood;
    if (size_t bar2 = text.find('|'); bar2 != std::string::npos) mood = text.substr(bar2 + 1), text.resize(bar2);
    Entity e = targetNpc();
    voices::Id id = e.valid() ? voices::identify(e, false) : voices::Id();
    bool male = e.valid() && vh::invoke<bool>(N::IS_PED_MALE, e);
    bool ok = vox::speak(who, text, id.voice, male, 0, mood);
    logf("remote: tts %s%s -> %s", text.c_str(), mood.empty() ? "" : (" (" + mood + ")").c_str(), ok ? "asked" : "not set up");
}

void cmdVol(const std::string& rest, ULONGLONG) {
    std::istringstream in(rest);
    std::string who;
    float v = 1.f;
    in >> who >> v;
    Entity e = meOrTarget(who);
    if (e.valid()) vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, v);
    logf("remote: voice volume of %s -> %.2f", e.valid() ? nameOf(e).c_str() : "nobody", static_cast<double>(v));
}

// --- Choosing the target

void cmdNear(const std::string& rest, ULONGLONG) {
    float r = rest.empty() ? 12.f : static_cast<float>(atof(rest.c_str()));
    Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
    uint64_t buf[8] = {};
    Entity e = outEntity(vh::invoke<bool>(N::GET_CLOSEST_PED, p, r, true, true, reinterpret_cast<uint64_t>(buf), true, true, true, true), buf);
    if (!e.valid() || e == npc::g_me || !vh::invoke<bool>(N::IS_PED_HUMAN, e)) {
        logf("remote: no ped within %.0f m", static_cast<double>(r));
        return;
    }
    g_target = e;
    logf("remote: target is %s, model %016llx, %s", npc::tag(e).c_str(), static_cast<ull>(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)),
         vh::invoke<bool>(N::IS_PED_MALE, e) ? "male" : "female");
}

void cmdSpawn(const std::string& rest, ULONGLONG) {
    uint64_t key = strtoull(rest.c_str(), nullptr, 16);
    Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false);
    Vector3 f = vh::invoke<Vector3>(N::GET_ENTITY_FORWARD_VECTOR, npc::g_me);
    Vector3 at;
    at.x = p.x + f.x * 2.2f, at.y = p.y + f.y * 2.2f, at.z = p.z;
    Ped out;
    bool ok = spawnPed(key, at, 0.f, &out);
    if (ok && out.valid()) g_target = out, npc::g_spawned.push_back(out);
    logf("remote: spawn %016llx -> %s", static_cast<ull>(key), ok ? npc::tag(out).c_str() : "refused");
}

void cmdVoice(const std::string& rest, ULONGLONG) {
    Entity who = targetNpc();
    unsigned v = static_cast<unsigned>(strtoul(rest.c_str(), nullptr, 16));
    if (who.valid()) vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, who, static_cast<int>(v)), voices::assume(who, v);
    logf("remote: voice %08x for %s", v, who.valid() ? npc::tag(who).c_str() : "nobody");
}

// --- A conversation, without the microphone or the menu

void cmdTalk(const std::string& rest, ULONGLONG now) {
    g_talkUntil = now + static_cast<ULONGLONG>(rest.empty() ? 3000 : atoi(rest.c_str()));
    vox::talkDown();
    logf("remote: talk until +%s ms", rest.empty() ? "3000" : rest.c_str());
}

void cmdHeard(const std::string& rest, ULONGLONG) {
    std::wstring p(rest.begin(), rest.end());
    logf("remote: heard %s -> %s", rest.c_str(), vox::transcribeFile(p) ? "sent" : "not sent");
}

void cmdSaid(const std::string& rest, ULONGLONG) {
    vox::inject(rest);
    logf("remote: said %s", rest.c_str());
}

void cmdChoose(const std::string& rest, ULONGLONG now) {
    if (npc::Watch* w = npc::find(lt::g_lt.npc)) turn::choose(*w, atoi(rest.c_str()) ? 1 : 0, now);
    else logf("remote: choose: no LT menu on a watched NPC");
}

void cmdPick(const std::string& rest, ULONGLONG now) {
    if (npc::Watch* w = watchedTarget("pick", now)) turn::choose(*w, atoi(rest.c_str()) ? 1 : 0, now);
}

void cmdSpeak(const std::string& rest, ULONGLONG now) {
    if (npc::Watch* w = watchedTarget("speak", now)) turn::spoke(*w, rest, now);
}

void cmdOpen(const std::string& rest, ULONGLONG now) {
    if (npc::Watch* w = watchedTarget("open", now)) logf("remote: open -> %s", turn::open(*w, rest == "arrival", now) ? "it speaks" : "refused");
}

void cmdEndscene(const std::string&, ULONGLONG) {
    if (turn::g_sceneNpc.valid()) {
        mind::endScene(turn::g_sceneNpc);
        if (lt::g_lt.npc == turn::g_sceneNpc) lt::dropLt();
        turn::g_sceneNpc = Entity();
    }
    logf("remote: endscene");
}

// --- The NPC's body

void cmdAct(const std::string& rest, ULONGLONG now) {
    std::istringstream in(rest);
    std::string act, mood = "neutral";
    in >> act >> mood;
    npc::Watch* w = npc::find(targetNpc());
    if (!w) {
        logf("remote: act: the target is not watched");
        return;
    }
    std::string why;
    std::string done = actor::perform(*w, act, mood, now, why);
    logf("remote: act %s (mood %s) -> %s%s%s", act.c_str(), mood.c_str(), done.c_str(), why.empty() ? "" : ": ", why.c_str());
}

void cmdFace(const std::string&, ULONGLONG now) {
    if (npc::Watch* w = npc::find(targetNpc())) {
        mind::ensureMind(*w, now);
        actor::begin(*w, now);
        logf("remote: face %s", npc::tag(w->e).c_str());
    }
}

void cmdUnface(const std::string&, ULONGLONG now) {
    actor::end(targetNpc(), now);
    logf("remote: unface");
}

// --- Where you are

void cmdTp(const std::string& rest, ULONGLONG) {
    if (!g_homeKnown) g_home = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, npc::g_me, false), g_homeKnown = true;
    Vector3 to = g_home;
    if (rest != "home") {
        float x = 0, y = 0, z = 0;
        std::istringstream in(rest);
        in >> x >> y >> z;
        to.x = x, to.y = y, to.z = z;
    }
    holdYou(true);
    vh::invoke<void>(N::SET_ENTITY_COORDS_NO_OFFSET, npc::g_me, to, false, false, true, 0.f);
    vh::invoke<void>(N::REQUEST_COLLISION_AT_COORD, to);
    logf("remote: tp to %.1f, %.1f, %.1f", static_cast<double>(to.x), static_cast<double>(to.y), static_cast<double>(to.z));
    if (rest == "home") holdYou(false);
}

void cmdUnfreeze(const std::string&, ULONGLONG) {
    holdYou(false);
    logf("remote: unfrozen");
}

// --- Probes: raw answers of the game, for finding out what works

void cmdProbe(const std::string& rest, ULONGLONG) {
    Entity e = meOrTarget(rest);
    if (!e.valid()) {
        logf("remote: probe: nobody");
        return;
    }
    logf("remote: probe %s: mission entity %d, script %08x, personality %08x, interaction personality %08x, in conversation %d, model %016llx",
         nameOf(e).c_str(), vh::invoke<bool>(N::IS_ENTITY_A_MISSION_ENTITY, e), vh::invoke<uint32_t>(N::GET_ENTITY_SCRIPT, e),
         vh::invoke<uint32_t>(N::GET_PED_PERSONALITY, e), vh::invoke<uint32_t>(N::GET_PED_INTERACTION_PERSONALITY, e),
         vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, e, false), static_cast<ull>(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)));
}

void cmdLive(const std::string&, ULONGLONG) {
    Entity e = targetNpc();
    if (!e.valid()) {
        logf("remote: live: nobody");
        return;
    }
    live::Snapshot sn = live::read(e, npc::g_me);
    live::Who who;
    who.you = "Jason", who.youMale = vh::invoke<bool>(N::IS_PED_MALE, npc::g_me), who.male = vh::invoke<bool>(N::IS_PED_MALE, e);
    logf("remote: live %s: %s", npc::tag(e).c_str(), live::picture(live::facts(sn, who)).c_str());
    float pan = 0, gain = 1;
    bool ok = live::placement(npc::g_me, e, pan, gain);
    logf("remote: live: scenario %08x \"%s\", model \"%s\", pan %.2f gain %.2f (%s), people %d police %d fighting %d cars %d, wanted %d",
         sn.scenarioHash, sn.scenarioName.c_str(), live::modelName(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e)).c_str(), static_cast<double>(pan),
         static_cast<double>(gain), ok ? "placed" : "unknown", sn.people, sn.police, sn.fighting, sn.vehicles, sn.wanted);
}

void cmdFacts(const std::string& rest, ULONGLONG) {
    Entity e = meOrTarget(rest);
    if (!e.valid()) {
        logf("remote: facts: nobody");
        return;
    }
    logf("remote: facts %s: health %d/%d, money %u, population type %08x, entity type %u, alpha %d, in group %d, carrying %d, on screen %d, in water %d",
         nameOf(e).c_str(), vh::invoke<int>(N::GET_ENTITY_HEALTH, e), vh::invoke<int>(N::GET_PED_MAX_HEALTH, e),
         vh::invoke<uint32_t>(N::GET_PED_MONEY, e), vh::invoke<uint32_t>(N::GET_ENTITY_POPULATION_TYPE, e), vh::invoke<uint32_t>(N::GET_ENTITY_TYPE, e),
         vh::invoke<int>(N::GET_ENTITY_ALPHA, e), vh::invoke<bool>(N::IS_PED_IN_GROUP, e, false), vh::invoke<bool>(N::IS_PED_CARRYING_SOMETHING, e, 0),
         vh::invoke<bool>(N::IS_ENTITY_ON_SCREEN, e), vh::invoke<bool>(N::IS_ENTITY_IN_WATER, e));
    std::string vit;
    for (int i = 0; i < 8; i++) {
        char b[64];
        snprintf(b, sizeof(b), " %d=%.1f/%.1f", i, static_cast<double>(vh::invoke<float>(N::VI_GET_PED_VITAL, e, i)),
                 static_cast<double>(vh::invoke<float>(N::VI_GET_PED_VITAL_MAX, e, i)));
        vit += b;
    }
    logf("remote: facts: vitals%s | usable %d, persistent character %08x, default group %08x (now %08x), writhing %d, arrested %d", vit.c_str(),
         vh::invoke<bool>(N::VI_IS_PED_USABLE, e, 0), vh::invoke<uint32_t>(N::VI_GET_PERSCHAR_CHARACTER_HASH, e),
         vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH, e), vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, e),
         vh::invoke<bool>(N::IS_PED_IN_WRITHE, e), vh::invoke<int>(N::IS_PED_BEING_ARRESTED, e));
    logf("remote: facts: world: rain %.2f snow %.2f wind %.2f, day %d of month %d (0-based) %d, weekday %d, player character %08x, your last vehicle %d",
         static_cast<double>(vh::invoke<float>(N::GET_RAIN_LEVEL)), static_cast<double>(vh::invoke<float>(N::GET_SNOW_LEVEL)),
         static_cast<double>(vh::invoke<float>(N::GET_WIND_SPEED)), vh::invoke<int>(N::GET_CLOCK_DAY_OF_MONTH), vh::invoke<int>(N::GET_CLOCK_MONTH),
         vh::invoke<int>(N::GET_CLOCK_YEAR), vh::invoke<int>(N::GET_CLOCK_DAY_OF_WEEK), vh::invoke<uint32_t>(N::VI_GET_PLAYER_CHARACTER_HASH, 0),
         vh::invoke<int>(N::VI_GET_PLAYERS_LAST_VEHICLE_B));
}

void cmdWhere(const std::string& rest, ULONGLONG) {
    Entity e = rest == "npc" ? targetNpc() : Entity(npc::g_me);
    if (!e.valid()) {
        logf("remote: where: nobody");
        return;
    }
    Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
    uint64_t street[4] = {};  // two 16-byte slots, so a Hash or an int64 each lands whole
    vh::invoke<void>(N::GET_STREET_NAME_AT_COORD, p, reinterpret_cast<uint64_t>(&street[0]), reinterpret_cast<uint64_t>(&street[2]));
    int interior = vh::invoke<int>(N::GET_INTERIOR_FROM_ENTITY, e);
    int at = vh::invoke<int>(N::GET_INTERIOR_AT_COORDS, p);
    uint64_t loc[4] = {}, name[4] = {}, loc2[4] = {}, name2[4] = {};
    if (interior)
        vh::invoke<void>(N::GET_INTERIOR_LOCATION_AND_NAMEHASH, interior, reinterpret_cast<uint64_t>(&loc[0]), reinterpret_cast<uint64_t>(&name[0]));
    if (at)  // the handle from the coordinates works where the entity's own reads 0 (seen on the player in the bar)
        vh::invoke<void>(N::GET_INTERIOR_LOCATION_AND_NAMEHASH, at, reinterpret_cast<uint64_t>(&loc2[0]), reinterpret_cast<uint64_t>(&name2[0]));
    logf("remote: where interior-at-coords loc %016llx %016llx name %016llx %016llx", static_cast<ull>(loc2[0]), static_cast<ull>(loc2[1]),
         static_cast<ull>(name2[0]), static_cast<ull>(name2[1]));
    uint32_t room = vh::invoke<uint32_t>(N::GET_ROOM_KEY_FROM_ENTITY, e);
    uint32_t area = vh::invoke<uint32_t>(N::FIND_SCRIPT_AREA_AT_COORDS, p);
    logf("remote: where %s at %.2f, %.2f, %.2f | street %016llx %016llx / crossing %016llx %016llx | interior %d (at coords %d) "
         "loc %016llx %016llx name %016llx %016llx | room %08x | script area %08x",
         nameOf(e).c_str(), static_cast<double>(p.x), static_cast<double>(p.y), static_cast<double>(p.z), static_cast<ull>(street[0]),
         static_cast<ull>(street[1]), static_cast<ull>(street[2]), static_cast<ull>(street[3]), interior, at, static_cast<ull>(loc[0]),
         static_cast<ull>(loc[1]), static_cast<ull>(name[0]), static_cast<ull>(name[1]), room, area);
}

void cmdItarget(const std::string&, ULONGLONG) {
    int player = vh::invoke<int>(N::GET_PLAYER_INDEX);
    std::string o;
    for (int f = 0; f < 4; f++) {
        uint64_t buf[16] = {};
        bool ok = vh::invoke<bool>(N::GET_PLAYER_INTERACTION_TARGET_ENTITY, player, reinterpret_cast<uint64_t>(buf), (f & 1) != 0, (f & 2) != 0);
        Entity e = outEntity(ok, buf);
        o += std::string(" [") + ((f & 1) ? "T" : "F") + ((f & 2) ? "T" : "F") + " " + (ok ? "ok " : "no ") + (e.valid() ? npc::tag(e) : std::string("-")) + "]";
    }
    logf("remote: interaction target:%s", o.c_str());
}

// --- The file itself

void cmdWait(const std::string&, ULONGLONG) {}  // `wait <ms>` is taken by poll() before it gets here

void cmdLog(const std::string& rest, ULONGLONG) { logf("remote: %s", rest.c_str()); }

struct Command {
    const char* name;
    const char* args;
    const char* what;
    void (*run)(const std::string& rest, ULONGLONG now);
};

// Every command. "The target" is the NPC `near` or `spawn` chose, else the LT menu's, else the first watched one.
const Command kCommands[] = {
    {"sub", "<who>|<text>", "a subtitle", cmdSub},
    {"say", "<context> [take]", "the target says a line of its voice (take: the variation asked for)", cmdSay},
    {"you", "<context> [take]", "your character says one to the target", cmdYou},
    {"sayp", "<me|npc> <context> <take> <preset|->", "one line, played with that speech params preset", cmdSayp},
    {"tts", "<who>|<text>[|<mood>]", "the free-text path, in the target's voice (in a mood's clip)", cmdTts},
    {"vol", "<me|npc> <volume>", "the ped's voice volume", cmdVol},
    {"near", "[metres]", "the nearest ped around you becomes the target (default 12 m)", cmdNear},
    {"spawn", "<model key hex>", "a ped of that 64-bit model key two metres in front of you becomes the target", cmdSpawn},
    {"voice", "<hex>", "the target's ambient voice becomes that voice of the index", cmdVoice},
    {"talk", "[ms]", "push to talk for that long, as if the key were held (default 3000)", cmdTalk},
    {"heard", "<wav path>", "as if the microphone had recorded that file", cmdHeard},
    {"said", "<words>", "as if the speech server had understood these words", cmdSaid},
    {"choose", "<0|1>", "as if the LT menu's A (0) or X (1) had been pressed", cmdChoose},
    {"pick", "<0|1>", "the target gets the A or X reply of the menu (no lock-on, no LT)", cmdPick},
    {"speak", "<words>", "as if you had said them aloud to the target (no microphone, no lock-on)", cmdSpeak},
    {"open", "[arrival]", "the target speaks first, as speak_first or arrival would have it", cmdOpen},
    {"endscene", "", "the conversation ends as if you had walked away (memory written, menu dropped)", cmdEndscene},
    {"act", "<act> [mood]", "the target does an act (stay, walk_away, flee, fight, follow, ...) as if the model had decided it", cmdAct},
    {"face", "", "the target stops and faces you, hushed, as at the talk button (ends with unface)", cmdFace},
    {"unface", "", "the target lets go", cmdUnface},
    {"tp", "<x y z|home>", "puts you there and holds you still; home is where the first tp found you", cmdTp},
    {"unfreeze", "", "lets you go after a tp", cmdUnfreeze},
    {"probe", "[me]", "what marks the target (or you) as scripted", cmdProbe},
    {"live", "", "what the game says is happening around the target and you, as the model would be told", cmdLive},
    {"facts", "[me]", "raw answers of natives that might give more facts, for the target (or you)", cmdFacts},
    {"where", "[npc]", "every way the game will tell where you (or the target) are, raw", cmdWhere},
    {"itarget", "", "the interaction target with each pair of flags", cmdItarget},
    {"wait", "<ms>", "holds back the commands behind it", cmdWait},
    {"log", "<text>", "a marker in the log", cmdLog},
};

void run(const std::string& line, ULONGLONG now) {
    size_t sp = line.find(' ');
    const std::string cmd = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
    for (const Command& c : kCommands)
        if (cmd == c.name) return c.run(rest, now);
    std::string names;
    for (const Command& c : kCommands) names += std::string(names.empty() ? "" : ", ") + c.name;
    logf("remote: unknown command %s (known: %s)", line.c_str(), names.c_str());
}

// The command file's lines, without blank lines, comments (#) and trailing spaces; empty when there is no file, or it is being written.
std::deque<std::string> takeFile() {
    const std::wstring path = g_dir + L"\\ViceVersa.cmd.txt";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return {};
    std::string content;
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) return {};
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }
    if (content.empty() || !DeleteFileW(path.c_str())) return {};  // DeleteFile fails while someone writes it: next time
    std::deque<std::string> lines;
    std::istringstream in(content);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') lines.push_back(line);
    }
    return lines;
}

}  // namespace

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
    for (std::string& line : takeFile()) g_queue.push_back(std::move(line));
}

}  // namespace remote
