# Data files and privacy

Everything the mod reads or writes sits **beside the plugin**, in the mods folder, named `VoiceCity.<something>`. None of
it is part of this repository, and the files in the second and third tables must **never be committed or shared**: they are
derived from files of the game you own (voice recordings, their texts, names, maps) or from your play.

The plugin runs without any of the optional files: it logs what is missing (for example `no VoiceCity.names.txt: hashes and
numbers only`) and carries on. The minimum is the plugin and a language model. The richer features (cloned voices, a persona per
real voice, street and place names) need data made from your own game; see [first-run.md](first-run.md) and [tools/build-data](../tools/build-data/README.md).
That minimal mode (no game-derived tables at all) is covered by unit tests and was played once from a clean install
(plugin only, a hosted model, generic voices): the NPCs answered, in free words, with a generic voice or subtitles. Expect
rougher edges than with the extra data.

The voice clips, `VoiceCity.refs`, `VoiceCity.voices.txt` and anything the cloned voices said belong to the game's owners
and performers: [voice.md](voice.md#whose-voices-these-are) says what that means for sharing.

## Settings and keys (yours; contain secrets)

| File | What | Notes |
|---|---|---|
| `VoiceCity.llm.ini` | language model and every feature switch | holds `api_key=`: **do not share**. Written by the plugin on first start, edited by the launcher and scripts (comments kept). |
| `VoiceCity.voice.ini` | STT and TTS servers | holds `api_key=`: do not share. [Sample](../config/VoiceCity.voice.ini.sample). |
| `VoiceCity.prompts.txt` | your edits to the built-in prompt text, names, trades | safe to share; only the sections you changed. [Defaults](../config/prompts.defaults.txt). |
| `VoiceCity.voicemap.txt` | `<voice id> <voice name>` for the `openai`/`custom` TTS dialects | safe to share |

## What the mod writes about your play (private)

| File | What |
|---|---|
| `VoiceCity.log` | the engine's account: each turn, errors, what was migrated, timings |
| `VoiceCity.conversations.jsonl` | one JSON object per scene, turn, act and respawn: everything you and the NPCs said. Read by the launcher's Live tab and [`tools/conversations.py`](../tools/conversations.py). Turn off with `conversation_log=0`. |
| `VoiceCity.roster.jsonl` | long-term memory (`long_term_memory=1`): one record per NPC (persona, notes) and the places you were seen |
| `VoiceCity.memory.txt` | the chronicle: street rumours and story-character notes |
| `VoiceCity.dialogue.txt`, `VoiceCity.trace.txt` | development logs |

## Game-derived data (never share)

None of it is required: [first-run.md](first-run.md) says what each file adds, and [`tools/build-data`](../tools/build-data/README.md) makes the voice, line and clip files.

| File | What | Made by |
|---|---|---|
| `VoiceCity.refs\<voice>.wav/.txt` | reference recordings of the game's voices, for TTS cloning | extracted from your game |
| `VoiceCity.lines.txt` | the texts of the game's recorded lines | STT over your extracted audio |
| `VoiceCity.voices.txt`, `VoiceCity.voicetwins.txt` | which voice a ped has (repertoire fingerprints) | your game's speech metadata |
| `VoiceCity.names.txt`, `VoiceCity.pednames.txt`, `VoiceCity.scenarios.txt` | names of speech contexts, ped models, scenarios | your game's tables |
| `VoiceCity.personas.txt`, `VoiceCity.voiceprofiles.jsonl`, `VoiceCity.voicegenders*.txt` | a persona and measurements per voice | made from the above |
| `VoiceCity.streets.txt`, `VoiceCity.places.txt`, `VoiceCity.looks.txt` | street, interior and ped-model names | your game's map data; samples in [`config/`](../config) |
| `VoiceCity.characters.txt` | the story's characters by voice, `<voice>\|<name>\|<persona>\|<relation>\|<models>`: who they are, what they are to Jason and to Lucia (`{you}`), and the ped models they are known by when their voice cannot be read | a language model reading your game's conversations (`tools/build-data/story_dossiers.py`), or you |
| `VoiceCity.speakers.txt` | the names the game's conversations show their speakers by, `<name key> <name>`, for the characters of `VoiceCity.characters.txt` | your game's text tables (`tools/build-data/speaker_names.py`) |

`VoiceCity.personas.txt` and `VoiceCity.looks.txt` are partly *written by you* (the launcher edits them), but their voice ids
and base content come from the game, so treat them as private too.

## What goes over the network

| What | To where | When |
|---|---|---|
| the prompt: the NPC's persona, the scene (place, time, weather), what it remembers of you, what you said | your language-model server | every turn |
| your recorded voice (16 kHz WAV) and a hint of names | your STT server | when you talk |
| the NPC's words and a voice id or reference recording | your TTS server | when an NPC speaks free words |

With the default local servers all of this stays on `127.0.0.1`. With a hosted provider the first row (and the others if you
use hosted speech) goes to that provider: choose one whose terms you accept. No file is uploaded and no telemetry is sent by
the mod.

Servers started by the scripts bind `127.0.0.1` only and take requests with a random API key kept in the inis above.

## Cleaning up

Delete the `VoiceCity.*` files you no longer want; the plugin recreates the inis with defaults. The launcher's Memory tab
forgets individual people or places while the game is closed.
