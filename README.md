# Voice City

**Talk to the street. The street talks back.**

Voice City is a plugin for GTA VI on PC (a [ViceHook](https://github.com/0x000NULL/vicehook) `.asi` plugin) that lets you have
real conversations with the people in the city. Walk up to a pedestrian, lock on, hold the talk button and say something. A
language model answers *as that person*, in subtitles or out loud, with their mouth moving, their body reacting, and a memory
of what you said. With extra data made from your own game, each person is also cloned from their own recorded voice.

> **Status: experimental, tested on one PC.** The core (talk, answer, speak, lip sync, ten-minute memory) has been played, and
> a clean install (plugin, a hosted model, generic voices) was run through in the game. Long-term memory, respawn, speak-first,
> arrival, reflection and gossip ran once in an overnight test pass and are off by default; extra context and fallback lines are
> unit-tested only. [docs/features.md](docs/features.md) says, for every feature, how far it has been checked. Only DeepSeek
> was used as a language model in the game ([which models were tried](docs/language-models.md#which-models-have-been-tried)).

---

## Why

Immersion is already one of GTA VI's strong points: a city that looks, sounds and behaves like a place people live in. But
it falls short in one important way. You can talk to every NPC in town, yet their conversations are very rarely
interesting, and very often just an aggressive comeback. A world that rich deserves a street that can hold a conversation.

Voice City fills that gap:

- **Every pedestrian becomes a person.** A name, a job, an age, a manner of speaking and something on their mind, instead of
  a shared pool of one-liners. Out of the box the person is invented; with data extracted from your own game it is grounded in
  the ped's real voice and model ([first run](docs/first-run.md)).
- **They answer you, not a script.** What you say (typed from the menu or spoken into the microphone) goes to a language model
  that replies in character and in context: time of day, weather, the street, who is nearby, what happened a minute ago.
- **They sound like someone.** The reply is spoken by a text-to-speech model, with subtitles, lip sync and a position in the
  world. Out of the box it is a generic male or female voice; with data from your own game it is cloned from that pedestrian's
  own recorded voice.
- **They react.** The model can decide the NPC walks off, follows you, flees, puts their hands up, lights a cigarette. It
  is a conversation with consequences, not a text box.
- **They remember** (optional). Ten minutes by default; with long-term memory, a record per person that survives sessions. A
  person you wronged can bring it up later; a person you befriended greets you by name.
- **The street talks** (optional). Rumours spread by distance and age, so what you did on one corner is half-heard on the
  next.

It is not a replacement for the game's writing. Missions and story characters keep their own scripted dialogue; Voice City
is for the thousands of people who used to have nothing to say.

---

## How it works

```
 you ── hold LT + Y (or U) ──▶  microphone ──▶  speech-to-text server  ─┐
                                                                        ▼
 ┌─────────────────────────────  Voice City  (ViceHook .asi plugin, in the game)  ─────────────────────────────┐
 │  who is this NPC? (persona, manner, memory)    what is happening? (time, weather, place, who is near)       │
 │                              builds a prompt  ──▶  language-model server                                    │
 │  one-line answer: words + mood + act + your next replies   ◀──────────────────────────────────────────────  │
 │                     words ──▶  text-to-speech server (voice cloned from the NPC's recordings)               │
 └──────────────────────────  plays the voice, subtitles, lip sync, acts, fills the LT menu  ──────────────────┘
```

The three servers are **separate programs that speak plain HTTP**, and each one is replaceable:

| Role | Default | Alternatives |
|---|---|---|
| Language model | a local `llama-server` ([llama.cpp](https://github.com/ggml-org/llama.cpp)) | Ollama, LM Studio, OpenAI, DeepSeek, OpenRouter, Claude, Groq, Mistral, or any OpenAI-compatible server (`provider=custom`) |
| Speech-to-text | [audio.cpp](https://github.com/0xShug0/audio.cpp) server (OpenAI `/v1/audio/transcriptions`) | any OpenAI-compatible transcription server |
| Text-to-speech | audio.cpp-style server with voice cloning | any OpenAI-compatible speech server (named voices), or any JSON route via a body template |

Everything works without the voice servers too: you pick replies from the LT menu and read subtitles, and the NPC still
answers through the language model. Everything works without a language model too: the mod falls back to the game's own
recorded lines. See [docs/voice.md](docs/voice.md) and [docs/language-models.md](docs/language-models.md).

---

## Quick start

You need: Windows 10/11, the game, and a loader that runs [ViceHook](https://github.com/0x000NULL/vicehook) plugins. The
repository does not contain, and does not distribute, the game, a loader, or any game file.

> **Voice City is built on ViceHook and cannot run without it.** ViceHook is the plugin API and loader this mod is written
> against (its SDK headers and import library are needed to *build* the plugin, and it is what loads `VoiceCity.asi` into
> the game). It is a separate project by its own authors and Voice City is independent of it. **Tested with ViceHook 0.3.4**
> (the version `ViceHook.log` prints), on one PC, with the loader that keeps its mods in `%LOCALAPPDATA%\larp\mods`.
> The scripts also look in `victory` and `darner`, which are untested. The game and ViceHook change: after a game update or a
> new ViceHook the plugin may need a rebuild against the new SDK, or may stop working until it gets one. Look at ViceHook's
> own releases and at [docs/troubleshooting.md](docs/troubleshooting.md) before blaming the mod.

1. **Build the plugin** ([docs/building.md](docs/building.md): Visual Studio Build Tools, CMake and ViceHook's SDK), or use a
   release build of `VoiceCity.asi`.
2. **Run the wizard:**

   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
   ```

   It finds your mods folder, installs the plugin, asks which language model should answer (a hosted API with a key, or a
   local one), stores the key, and runs `scripts\doctor.ps1` to tell you what works and what to do next. Coming from the old
   names, Vice Versa or SpeechWatch? Your files are migrated ([docs/installing.md](docs/installing.md#coming-from-an-old-name)).
3. **Play.** In the game, lock on to a pedestrian (LT) and use the LT menu. The NPC answers in subtitles.
   Voice slow, or the game stuttering while an NPC speaks? They share the graphics card: cap the game's frame rate
   ([docs/voice.md](docs/voice.md#when-the-voice-is-slow-the-game-and-the-voice-model-share-one-graphics-card)).
   Using another model than DeepSeek? Check how well it follows the format first: `llmtest.exe try-model`
   ([docs/language-models.md](docs/language-models.md#try-a-model-before-you-play-it)).
4. **(Optional) give them a voice and make them yours:** [docs/first-run.md](docs/first-run.md) walks through the next two steps.

[docs/getting-started.md](docs/getting-started.md) covers the same steps by hand.

### What you get, and what more takes

| | **1. Basic** (5 minutes) | **2. Voice** (+ a speech server) | **3. Full** (+ data from your own game) |
|---|---|---|---|
| The model answers as the NPC, with acts, mood and memory | yes | yes | yes |
| Their words | subtitles | spoken in one generic male and one generic female voice | spoken in each NPC's **own cloned voice** |
| Talk into your microphone | no (LT menu) | yes | yes |
| Who they are | invented persona | invented persona | persona per voice, real street and place names |

Levels 1 and 2 need nothing from the author. Level 3 needs files that can only be made from *your* copy of the game, so they
cannot be shipped: [tools/build-data](tools/build-data/README.md) makes them. Details: [docs/first-run.md](docs/first-run.md).
A fresh install without the author's data has not been played in the game yet; this table is the author's reading of the code
and of each script's own tests.

The **launcher** (an Electron app in [`launcher/`](launcher/), `npm install && npm start`) is the control panel: choose the
model, start the servers and the game, watch conversations live, browse and edit what NPCs remember, tune every setting and
every prompt. See [docs/launcher.md](docs/launcher.md).

---

## What is in the box

| Feature | Default | Where it is described |
|---|---|---|
| Talk to an NPC, the model answers in one line | on | [docs/features.md](docs/features.md) |
| Spoken words (generic voices, or each NPC's own cloned voice with your game data), subtitles, lip sync, positional audio, body acts | on | [docs/voice.md](docs/voice.md) |
| Live context: time, weather, place, who is near | on | [docs/features.md](docs/features.md) |
| Ten-minute memory, a manner of speaking per ped, six emotes | on | [docs/features.md](docs/features.md) |
| Conversation log (`VoiceCity.conversations.jsonl`) | on | [docs/data-files.md](docs/data-files.md) |
| Long-term memory, respawn, speak-first, arrival, reflection, gossip, extra context, fallback lines | **off** | [docs/features.md](docs/features.md) |
| Editable personas and prompts (including names and trades), 49 settings | file-based | [docs/settings.md](docs/settings.md), [docs/launcher.md](docs/launcher.md) |

## Documentation

Start at **[docs/README.md](docs/README.md)**. The short list:

- [First run](docs/first-run.md): the three levels, what each one gives, the setup wizard and the doctor
- [Getting started](docs/getting-started.md): requirements, the minimum setup, what you can skip
- [Building](docs/building.md) and [installing](docs/installing.md)
- [Language models](docs/language-models.md): providers, local servers, **which ones were tried, how to try yours**, other APIs, adding a provider
- [Voice: speech-to-text and text-to-speech](docs/voice.md): installing a server, **adapting to another provider**
- [The launcher](docs/launcher.md) and [its configuration file](voice-city.config.example.json)
- [Settings reference](docs/settings.md) (generated from [`config/settings.schema.json`](config/settings.schema.json))
- [Data files and privacy](docs/data-files.md): what the mod writes, what is yours, what never to share
- [Architecture](docs/architecture.md), [extending](docs/extending.md), [development and tests](docs/development.md)
- [Troubleshooting](docs/troubleshooting.md), [credits](docs/credits.md), [changelog](CHANGELOG.md)

## Voices, and whose they are

This repository contains no recording, no voice, no model and nothing made from a game. With data you make yourself from
your own copy of the game, each NPC can speak in a voice cloned from the game's own recording of that voice. Those clips and
what the clones say belong to the game's owners and performers: keep them on your PC, **never share them**, and do not post the
generated speech as if it were the real actors. For the generic voices use only voices you have the right to clone. The details
and the reasons are in [docs/voice.md](docs/voice.md#whose-voices-these-are).

## Privacy and safety in one paragraph

Servers listen on `127.0.0.1` only and the mod sends an API key with every request. Nothing leaves your machine unless you
pick a hosted provider, and then it is the prompt (persona, scene, what you said) that goes there, never files or
recordings. API keys live in `.env` and `VoiceCity.llm.ini`, both ignored by git. The mod's own data (memory, personas,
voice references) is derived from your game install and your play; it stays in your mods folder and is never part of this
repository. See [docs/data-files.md](docs/data-files.md).

## Disclaimer

Voice City is a fan project. It is not affiliated with, endorsed by, or connected to Rockstar Games or Take-Two Interactive.
Grand Theft Auto and Vice City are trademarks of their owners. This repository contains no game assets.

## License

[MIT](LICENSE). Third-party components and credits: [docs/credits.md](docs/credits.md).
