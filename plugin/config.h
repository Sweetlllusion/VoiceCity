// The ini beside the plugin, VoiceCity.llm.ini: who answers (a provider and its key), and how long the NPC
// waits for it. Everything in the file is optional: what the mod ships with is written on its first start.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "director.h"
#include "provider.h"

struct LlmConfig {
    bool enabled = true;
    std::string providerName = "llama";  // who answers: llama, deepseek, openrouter, claude...
    std::string model, baseUrl;          // empty: the provider's own
    std::string apiKey;                  // its key, in the place its API wants it
    int timeoutMs = 20000;               // a request's longest wait
    int waitMs = 2500;                   // how long the NPC waits for the model once you stop speaking
    int waitSpokenMs = 9000;             // the same when you spoke into the microphone: free words take longer to write
    std::vector<uint64_t> specialModels; // models (hex in the ini) whose NPC keeps the game's own LT menu, as the scripted ones do
    std::string answerFormat = "auto";   // how the model answers: auto (JSON where the API has a JSON mode, else bars), json, bars
    bool streamSay = false;             // free words are spoken piece by piece as the model writes them (off: the whole answer at once, read as one sentence)
    // What the NPC does as a body while you talk (actor.h); each can be switched off in the ini.
    // lipSync is off: its mouth plays one of its own lines with SET_PED_VOICE_VOLUME at 0, which the game still plays aloud.
    bool acts = true, lipSync = false, hush = true, positional = true, liveContext = true;
    int quietRadius = 0;  // quiet_radius, metres
    bool translateSpeech = false;        // your spoken words are put into English first (ini: translate_speech; translate.h)
    bool interiorNames = true;           // the interior you are in is named (ini: interior_names; interiorpool.h)
    int memoryMinutes = 10;              // how long an NPC remembers you once you stop talking to it (ini: memory_minutes)
    bool overhear = false;               // the model is told what was said around the NPC (ini: overhear; overheard.h)
    bool convLog = true;                 // VoiceCity.conversations.jsonl (ini: conversation_log)
    bool genericVoices = true;           // with no voice data of your game (no VoiceCity.voices.txt), free words in a generic voice, or as subtitles (ini: generic_voices)
    bool fallbackLines = false;          // a filler line in the NPC's voice when the model failed and no recorded line is left (ini: fallback_lines)
    bool customPrompts = true;           // VoiceCity.prompts.txt is read (ini: prompts_file)
    int retryMs = 15000;                 // after "no server", how long before asking again
    bool noThinking = false;             // the server runs reasoning on: ask it not to think (ini: reasoning=off)
    ai::Provider provider;               // providerName, model and baseUrl resolved (provider.h)
    std::string problem;                 // why the ini names no usable provider, when it doesn't
    dlg::Sampling sampling;
};

extern LlmConfig g_llmCfg;
extern bool g_llmOn;  // the ini says the model is used and set up

// Reads VoiceCity.llm.ini (writing the defaults first when there is none) into g_llmCfg, and logs what it
// found. A misconfiguration leaves g_llmCfg.problem set and g_llmOn false.
void loadLlmConfig();
