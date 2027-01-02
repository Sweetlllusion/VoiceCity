// See config.h.
#include "config.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "ambient.h"
#include "chronicle.h"
#include "convlog.h"
#include "initiative.h"
#include "live.h"
#include "log.h"
#include "prompts.h"
#include "reflect.h"
#include "roster.h"
#include "textfile.h"

LlmConfig g_llmCfg;
bool g_llmOn = true;

namespace {

const char kLlmIni[] =
    "# Voice City's language model. provider= picks who answers:\n"
    "#   llama      this PC's llama-server, the default, at http://127.0.0.1:8089/v1\n"
    "#   ollama, lmstudio, openai, deepseek, openrouter, claude, groq, mistral, custom\n"
    "# A hosted provider needs api_key=. model= and base_url= override the provider's own (openrouter and\n"
    "# custom need a model=; custom needs a base_url= too, such as https://my-host/v1).\n"
    "# enabled=0 keeps the scripted dialogue and turns the language model off.\n"
    "enabled=1\nprovider=llama\nmodel=\nbase_url=\n"
    "# llama-server's key: start-llm-server.ps1 makes one and writes it here. A hosted provider's key goes here too.\n"
    "api_key=\n"
    "# A request's longest wait, and how long an NPC waits for the model once you stop speaking (ms).\n"
    "# A hosted model is slower to start talking than a local one: raise wait_ms if turns fall back.\n"
    "# wait_spoken_ms: the same after you spoke into the microphone (free words take longer).\n"
    "# stream_say: 0 (the default) sends the whole answer to the voice server once it is written, so it is read as one\n"
    "# sentence; 1 has it speak the first words while the rest is still coming (sooner, but cut into pieces that are read\n"
    "# each on its own, with the tone and pauses of a sentence that has ended).\n"
    "# special_models: models (hex, with commas) whose NPC keeps the game's own LT menu, as every scripted NPC (a\n"
    "# mission's, a shop's, a story character) does: the replies of ours never replace it, you talk to it with the talk\n"
    "# button all the same. The log says each NPC's model and whether the game scripts it.\n"
    "# generic_voices: 1 lets an NPC speak free words even when the mod has no voice data of your game (no VoiceCity.voices.txt): in the\n"
    "# server's default_male / default_female voice, or as subtitles when there is no voice server. It never applies once that data exists.\n"
    "# answer_format: how the model writes its answer. auto: one JSON object where the API can be held to JSON (deepseek, openai,\n"
    "# groq, mistral), else eight fields separated by bars; json or bars to choose. A local llama-server always uses bars (its\n"
    "# grammar holds the model to them).\n"
    "timeout_ms=20000\nwait_ms=2500\nwait_spoken_ms=9000\nstream_say=0\nanswer_format=auto\nspecial_models=\ngeneric_voices=1\n"
    "# What the NPC does as a body while you talk: acts (it stops and faces you, and does what the model decides:\n"
    "# walks off, flees, fights, follows, puts its hands up), lipsync (its mouth moves while the voice server's words\n"
    "# play, from one of its own lines played with its voice turned down; off by default, as the game still plays that line\n"
    "# aloud), hush (what it is saying is cut off and its voice turned down for the scene), positional (its voice is panned\n"
    "# and softened by where it stands), live_context (the model is told what it is doing and what changes). 1 on, 0 off.\n"
    "acts=1\nlipsync=0\nhush=1\npositional=1\nlive_context=1\n"
    "# quiet_radius: while you talk to someone, the people within this many metres of you neither speak nor react on their\n"
    "# own (story characters are left alone). 0 off. NEVER RUN IN GAME.\n"
    "quiet_radius=0\n"
    "# translate_speech: 1 lets you speak another language. What you say is first put into English by a short request of its\n"
    "# own to the model, and the NPC's answer is asked with the English. It adds that request's time to each answer (a line\n"
    "# that is clearly English is not sent).\n"
    "translate_speech=0\n"
    "# interior_names: 1 tells the model which kind of place you are in indoors (VoiceCity.places.txt), read from the game's\n"
    "# list of interiors. 0 leaves it at \"indoors\".\n"
    "interior_names=1\n"
    "# ambient_subtitles: the words of what passers-by say by themselves (a greeting, a remark), which the game shows none\n"
    "# for, as grey subtitles, when the mod is sure of them (VoiceCity.ambient.txt). 0 hides them; the model is told them all\n"
    "# the same.\n"
    "ambient_subtitles=1\n"
    "# overhear: 1 tells the model what was said around the NPC in the last minute too, not only what it said itself: every\n"
    "# line whole, marked with how far its speaker is (the words VoiceCity.ambient.txt is sure of, and the game's\n"
    "# conversation subtitles). NEVER RUN IN GAME, off.\n"
    "overhear=0\n"
    "# memory_minutes: an NPC forgets you this long after you stopped talking to it, and the scenes, mood and acts of before go\n"
    "# with it (a story character's notes too). conversation_log=1 writes VoiceCity.conversations.jsonl, one JSON object a\n"
    "# line for each scene, turn and act (tools\\conversations.py reads it).\n"
    "memory_minutes=10\nconversation_log=1\n"
    "# PREPARED, NOT PLAYED, OFF. long_term_memory=1 keeps a record of every NPC you talk to (VoiceCity.roster.jsonl) and tells\n"
    "# the model what it remembers, with the age of each memory, whatever the age (it replaces the ten minutes above for an NPC\n"
    "# that has a record). respawn_npcs=1 (needs long_term_memory=1) lets the mod bring back, out of your sight, someone you spoke\n"
    "# to for at least respawn_min_talk_seconds and respawn_min_turns, not before respawn_min_absence_minutes, at most respawn_max_per_npc\n"
    "# times, with respawn_chance_percent per consideration every respawn_interval_minutes; it appears respawn_min_distance to\n"
    "# respawn_max_distance metres away.\n"
    "long_term_memory=0\nrespawn_npcs=0\nrespawn_min_talk_seconds=120\nrespawn_min_turns=8\nrespawn_min_absence_minutes=20\n"
    "respawn_interval_minutes=5\nrespawn_chance_percent=20\nrespawn_max_per_npc=3\nrespawn_min_distance=50\nrespawn_max_distance=220\n"
    "# NEW IN v12, all OFF (0): the launcher's Settings tab edits these. speak_first=1 (needs long_term_memory=1): an NPC that knows you,\n"
    "# standing where you met it, or a respawned one, may open the conversation when you come within speak_first_max_distance metres,\n"
    "# with a chance of speak_first_chance_percent once per speak_first_cooldown_minutes for each NPC, and not twice within\n"
    "# speak_first_gap_minutes of anyone. arrival=1 (needs respawn_npcs=1): a respawned NPC walks up to you and speaks, giving up after\n"
    "# arrival_max_seconds. reflection=1 (needs long_term_memory=1): when a record holds reflection_min_notes notes the model folds the older\n"
    "# ones into one summary while nothing else goes on for reflection_idle_seconds. gossip=1: a rumour of what you did travels from where it\n"
    "# happened, up to gossip_radius metres, less exact the farther it goes. extra_context=1: the model is also told the day and month, how\n"
    "# hurt you or the NPC look, a fistfight, an explosion. fallback_lines=1: a short filler in the NPC's voice when the model failed and no\n"
    "# recorded line is left. prompts_file=1 reads VoiceCity.prompts.txt (the launcher's Prompts tab), 0 ignores it.\n"
    "speak_first=0\nspeak_first_chance_percent=15\nspeak_first_cooldown_minutes=10\nspeak_first_gap_minutes=3\nspeak_first_max_distance=14\n"
    "arrival=0\narrival_max_seconds=150\nreflection=0\nreflection_min_notes=7\nreflection_idle_seconds=45\n"
    "gossip=0\ngossip_radius=400\nextra_context=0\nfallback_lines=0\nprompts_file=1\n"
    "# reasoning=off asks the server's chat template not to think. start-llm-server.ps1 starts with --reasoning off, so the\n"
    "# local one does not need it; a llama-server started plainly (this ini's own default) does, or its answer lands\n"
    "# in reasoning_content and the dialogue falls back to the script.\n"
    "#reasoning=off\n"
    "# Sampling.\ntemperature=0.7\ntop_p=0.8\ntop_k=20\npresence_penalty=0\nmax_tokens=160\n";

// The file's key = value lines (textfile.h: a value of any length, so a long API key or many special models fit). A key
// with an empty value keeps its default.
void readKeyValues(const std::string& text, LlmConfig& cfg) {
    textfile::forEachSetting(text, [&cfg](const std::string& k, const std::string& v) {
        if (v.empty()) return;
        if (k == "enabled") cfg.enabled = atoi(v.c_str()) != 0;
        else if (k == "provider") cfg.providerName = v;
        else if (k == "model") cfg.model = v;
        else if (k == "base_url") cfg.baseUrl = v;
        else if (k == "api_key") cfg.apiKey = v;
        else if (k == "timeout_ms") cfg.timeoutMs = atoi(v.c_str());
        else if (k == "wait_ms") cfg.waitMs = atoi(v.c_str());
        else if (k == "wait_spoken_ms") cfg.waitSpokenMs = atoi(v.c_str());
        else if (k == "reasoning") cfg.noThinking = (v == "off" || v == "0" || v == "none");
        else if (k == "acts") cfg.acts = atoi(v.c_str()) != 0;
        else if (k == "lipsync") cfg.lipSync = atoi(v.c_str()) != 0;
        else if (k == "hush") cfg.hush = atoi(v.c_str()) != 0;
        else if (k == "quiet_radius") cfg.quietRadius = std::clamp(atoi(v.c_str()), 0, 30);
        else if (k == "translate_speech") cfg.translateSpeech = atoi(v.c_str()) != 0;
        else if (k == "interior_names") cfg.interiorNames = atoi(v.c_str()) != 0;
        else if (k == "positional") cfg.positional = atoi(v.c_str()) != 0;
        else if (k == "live_context") cfg.liveContext = atoi(v.c_str()) != 0;
        else if (k == "ambient_subtitles") ambient::g_settings.subtitles = atoi(v.c_str()) != 0, ambient::g_settings.subtitlesSet = true;
        else if (k == "overhear") cfg.overhear = atoi(v.c_str()) != 0;
        else if (k == "memory_minutes") cfg.memoryMinutes = atoi(v.c_str());
        else if (k == "conversation_log") cfg.convLog = atoi(v.c_str()) != 0;
        else if (k == "long_term_memory") roster::g_settings.longTerm = atoi(v.c_str()) != 0;
        else if (k == "respawn_npcs") roster::g_settings.respawn = atoi(v.c_str()) != 0;
        else if (k == "respawn_min_talk_seconds") roster::g_settings.minTalkSeconds = atoi(v.c_str());
        else if (k == "respawn_min_turns") roster::g_settings.minTurns = atoi(v.c_str());
        else if (k == "respawn_min_absence_minutes") roster::g_settings.minAbsenceMinutes = atoi(v.c_str());
        else if (k == "respawn_interval_minutes") roster::g_settings.intervalMinutes = atoi(v.c_str());
        else if (k == "respawn_chance_percent") roster::g_settings.chancePercent = atoi(v.c_str());
        else if (k == "respawn_max_per_npc") roster::g_settings.maxRespawns = atoi(v.c_str());
        else if (k == "respawn_min_distance") roster::g_settings.minDistance = atoi(v.c_str());
        else if (k == "respawn_max_distance") roster::g_settings.maxDistance = atoi(v.c_str());
        else if (k == "speak_first") initiative::g_settings.speakFirst = atoi(v.c_str()) != 0;
        else if (k == "speak_first_chance_percent") initiative::g_settings.chancePercent = atoi(v.c_str());
        else if (k == "speak_first_cooldown_minutes") initiative::g_settings.cooldownMinutes = atoi(v.c_str());
        else if (k == "speak_first_gap_minutes") initiative::g_settings.globalCooldownMinutes = atoi(v.c_str());
        else if (k == "speak_first_max_distance") initiative::g_settings.maxDistance = atoi(v.c_str());
        else if (k == "arrival") initiative::g_settings.arrival = atoi(v.c_str()) != 0;
        else if (k == "arrival_max_seconds") initiative::g_settings.arrivalMaxSeconds = atoi(v.c_str());
        else if (k == "reflection") reflect::g_settings.on = atoi(v.c_str()) != 0;
        else if (k == "reflection_min_notes") reflect::g_settings.minNotes = atoi(v.c_str());
        else if (k == "reflection_idle_seconds") reflect::g_settings.idleSeconds = atoi(v.c_str());
        else if (k == "gossip") chronicle::g_gossip.on = atoi(v.c_str()) != 0;
        else if (k == "gossip_radius") chronicle::g_gossip.radius = atoi(v.c_str());
        else if (k == "extra_context") live::g_extraContext = atoi(v.c_str()) != 0;
        else if (k == "fallback_lines") cfg.fallbackLines = atoi(v.c_str()) != 0;
        else if (k == "prompts_file") cfg.customPrompts = atoi(v.c_str()) != 0;
        else if (k == "stream_say") cfg.streamSay = atoi(v.c_str()) != 0;
        else if (k == "answer_format") cfg.answerFormat = v;
        else if (k == "generic_voices") cfg.genericVoices = atoi(v.c_str()) != 0;
        else if (k == "special_models") {
            cfg.specialModels.clear();
            for (size_t at = 0; at < v.size();) {
                size_t c = v.find(',', at);
                std::string item = v.substr(at, c == std::string::npos ? std::string::npos : c - at);
                if (!item.empty() && item.find_first_not_of(" ") != std::string::npos) cfg.specialModels.push_back(strtoull(item.c_str(), nullptr, 16));
                at = c == std::string::npos ? v.size() : c + 1;
            }
        }
        else if (k == "temperature") cfg.sampling.temperature = atof(v.c_str());
        else if (k == "top_p") cfg.sampling.topP = atof(v.c_str());
        else if (k == "top_k") cfg.sampling.topK = atoi(v.c_str());
        else if (k == "presence_penalty") cfg.sampling.presencePenalty = atof(v.c_str());
        else if (k == "max_tokens") cfg.sampling.maxTokens = atoi(v.c_str());
    });
}

}  // namespace

void loadLlmConfig() {
    const std::wstring path = g_dir + L"\\VoiceCity.llm.ini";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {  // the first start: the file with its comments, to edit
        if (FILE* f = _wfsopen(path.c_str(), L"w", _SH_DENYWR)) fputs(kLlmIni, f), fclose(f);
    }
    readKeyValues(textfile::readFile(path), g_llmCfg);
    g_llmCfg.provider = ai::resolve(g_llmCfg.providerName, g_llmCfg.model, g_llmCfg.baseUrl, g_llmCfg.apiKey,
                                    g_llmCfg.problem);
    g_llmCfg.provider.noThinking = g_llmCfg.noThinking;  // resolve() builds a fresh Provider from the preset
    g_llmOn = g_llmCfg.enabled && g_llmCfg.problem.empty();
    {  // the answer's shape: a llama-server's grammar holds it to the bars, whatever the ini says
        const std::string& af = g_llmCfg.answerFormat;
        const bool json = !g_llmCfg.provider.grammar && (af == "json" || (af != "bars" && ai::apiJsonMode(g_llmCfg.provider)));
        dlg::g_answerFormat = json ? dlg::Format::Json : dlg::Format::Bars;
        logf("language model: answers as %s (answer_format=%s%s)", json ? "one JSON object" : "eight fields with bars", af.c_str(),
             json && ai::apiJsonMode(g_llmCfg.provider) ? ", held to it by the API's JSON mode"
             : af == "json" && g_llmCfg.provider.grammar ? ": the local server's grammar holds the bars" : "");
    }
    if (roster::g_settings.respawn && !roster::g_settings.longTerm) roster::g_settings.respawn = false;  // a respawn needs the record
    if (roster::g_settings.longTerm) logf("long-term memory is ON (respawn %s)", roster::g_settings.respawn ? "ON" : "off");
    // The v12 features lean on the roster: without its records there is nobody to speak first, reflect on or walk up to you.
    if (initiative::g_settings.speakFirst && !roster::g_settings.longTerm) initiative::g_settings.speakFirst = false, logf("speak_first needs long_term_memory=1: off");
    if (reflect::g_settings.on && !roster::g_settings.longTerm) reflect::g_settings.on = false, logf("reflection needs long_term_memory=1: off");
    if (initiative::g_settings.arrival && !roster::g_settings.respawn) initiative::g_settings.arrival = false, logf("arrival needs respawn_npcs=1: off");
    if (chronicle::g_gossip.radius < 50) chronicle::g_gossip.radius = 50;
    if (initiative::g_settings.chancePercent < 0) initiative::g_settings.chancePercent = 0;
    prompts::load(g_llmCfg.customPrompts ? g_dir + L"\\VoiceCity.prompts.txt" : std::wstring());
    logf("generic voices (free words with no voice data of the game): %s", g_llmCfg.genericVoices ? "allowed" : "off");
    logf("v12 features: speak_first %s, arrival %s, reflection %s, gossip %s, extra_context %s, fallback_lines %s, prompts file %s (%s)",
         initiative::g_settings.speakFirst ? "ON" : "off", initiative::g_settings.arrival ? "ON" : "off", reflect::g_settings.on ? "ON" : "off",
         chronicle::g_gossip.on ? "ON" : "off", live::g_extraContext ? "ON" : "off", g_llmCfg.fallbackLines ? "ON" : "off",
         g_llmCfg.customPrompts ? "read" : "ignored", prompts::overridden(prompts::kTalkStyles) || prompts::overridden(prompts::kOnMind) ||
         prompts::overridden(prompts::kTraits) || prompts::overridden(prompts::kHouseRules) || prompts::overridden(prompts::kOpening) ||
         prompts::overridden(prompts::kFallback) ? "with changes" : "no changes"
    );
    chronicle::setWindow(static_cast<long long>(g_llmCfg.memoryMinutes > 0 ? g_llmCfg.memoryMinutes : 10) * 60);
    convlog::open(g_llmCfg.convLog ? g_dir + L"\\VoiceCity.conversations.jsonl" : std::wstring(),
                  "Voice City v12: memory " + std::to_string(g_llmCfg.memoryMinutes) + " min");
    if (!g_llmCfg.problem.empty())
        logf("language model: not used, %s", g_llmCfg.problem.c_str());
    else
        logf("language model %s: %s (%s%s%s%s), the NPC waits %d ms after you speak, timeout %d ms, temperature %.2f",
             g_llmOn ? "on" : "off", g_llmCfg.provider.name.c_str(), g_llmCfg.provider.baseUrl.c_str(),
             g_llmCfg.provider.model.empty() ? "" : ", model ", g_llmCfg.provider.model.c_str(),
             g_llmCfg.apiKey.empty() ? "" : ", API key set", g_llmCfg.waitMs, g_llmCfg.timeoutMs,
             g_llmCfg.sampling.temperature);
}
