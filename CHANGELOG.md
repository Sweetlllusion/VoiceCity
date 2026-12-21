# Changelog

All notable changes. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[Semantic Versioning](https://semver.org/) once there is a 1.0 (until then, expect changes in any release).

## [Unreleased]

- Voice engine choice in the launcher: `omni` (audio.cpp, the default) or `LuxTTS` (a second voice out, `scripts/luxtts-server.py`,
  port 8092). See [docs/voice.md](docs/voice.md#luxtts-a-second-voice-out-chosen-in-the-launcher).

## [0.1.0] - first public preview

Not yet tagged or released: this entry is what the first preview will say. Tested on one PC, with ViceHook 0.3.4 and, as the
language model, DeepSeek (`deepseek-chat`); see [docs/language-models.md](docs/language-models.md#which-models-have-been-tried).

### The mod

- Talk to a pedestrian (LT lock-on, the LT menu, or push to talk); a language model answers as that person, in free words,
  with a mood and a body act (walk away, flee, follow, hands up, smoke, drink, dance, phone, cheer, stretch), and offers your
  next two replies. Lip sync, positional voice, subtitles, ten-minute memory.
- Providers: llama.cpp (with a grammar), Ollama, LM Studio, OpenAI, DeepSeek, OpenRouter, Claude, Groq, Mistral, and any
  OpenAI-compatible server (`provider=custom`).
- Speech: speech-to-text and text-to-speech over HTTP, audio.cpp (with voice cloning), OpenAI-style audio routes, or a custom
  JSON route.
- Works from a clean install: with no data from your game, NPCs still answer in free words, in two generic voices or as
  subtitles (`generic_voices`).
- Optional, off by default: long-term memory, respawn, arrival, speak first, reflection, gossip, extra context, fallback lines.
- The game's own facts (the model of the ped: a salon clerk, a gang member, a police officer) outrank the invented persona.
- Renamed from SpeechWatch, with an automatic migration of its files ([docs/installing.md](docs/installing.md#coming-from-speechwatch)).
- Electron launcher: model choice, servers, live conversations, memory browser, settings and prompt editor, GTA-VI-flavoured.
- Scripts: `setup.ps1` (wizard), `doctor.ps1` (health check), `vice-versa.ps1`, `start-llm-server.ps1`,
  `start-voice-server.ps1`, `install-default-voices.ps1`, `migrate-from-speechwatch.ps1`.

### Added since the first draft

- **`llmtest try-model`**: asks the model your ini names the way the mod does and says how many answers were readable and how
  fast ([docs](docs/language-models.md#try-a-model-before-you-play-it)).
- **Voice server under load**: a line is asked for again (`tts_hedge_ms`) only when it is the one line in flight, and a line
  older than `tts_stale_ms` with a later one behind it is dropped, instead of doubling a busy server's work and replaying stale
  answers. `start-voice-server.ps1 -BindHost` runs the server for another PC.
- **Docs**: how to cap the game's frame rate for fast voice (30 fps measured best: 1.3-2.9 s per piece against 8-29 s uncapped),
  which models were tried, other models and APIs, and whose voices these are.

### Fixed

- A model that wrote the words and the mood on separate lines made the voice say the mood aloud ("amused"): the break is now
  repaired. Also repaired: an extra `|` inside the words, an answer broken over several lines.
- The "game facts beat the persona" rule: the NPC no longer claims a trade its model contradicts.

### Known limits

- Never watched in the game: walking and the Insert key through synthetic input, a real microphone with the lock-on button,
  the subtitles on screen, a wrong API key, long sessions. See [docs/features.md](docs/features.md#not-checked-in-the-game-at-all).
- Needs ViceHook; a game or ViceHook update may break the plugin until it is rebuilt against the new SDK.
- No prebuilt plugin yet: build it ([docs/building.md](docs/building.md)).
