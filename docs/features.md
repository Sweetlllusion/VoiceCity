# Features

Every feature is behind an ini key in `ViceVersa.llm.ini` (the launcher's **Settings** tab edits them; [settings.md](settings.md)
describes each). **Checked** says how far a feature has been proven:

- **game**: it ran in the game and was heard or seen,
- **unit**: `plugin/llmtest.cpp` covers the logic offline (mock servers, golden values),
- **never in game**: the game-facing calls have not run.

> Everything added after the first public iteration (long-term memory, respawn, arrival, speak first, reflection, gossip,
> extra context, fallback lines) is **off by default**. Most of it ran in the game once, in an overnight test pass on one PC
> (December 2026, one session each, some triggered by a test command rather than by chance); see the *Checked* column for
> what was seen. It has not met other PCs, other models or a long play session. Turn one on at a time.

| Feature | Switch (ini key) | Default | Checked |
|---|---|---|---|
| Talk to an NPC through the model; the answer is one line | `enabled`, `provider`, `model`, `base_url` | on | game |
| The NPC's own voice: free words spoken by a cloned TTS (`say:`) | `stream_say`, `ViceVersa.voice.ini` | on | game |
| **Generic voices**: with no data from your game, free words in a generic voice, or as subtitles | `generic_voices` | on | game (a clean install: free words in two default voices, then subtitles only) |
| Lip sync, face you, hush the crowd, positional voice, body acts (walk off, flee, follow, hands up...) | `lipsync`, `hush`, `positional`, `acts` | on | game |
| The moment in words: time, weather, place, who is near | `live_context` | on | game |
| Ten-minute memory per NPC, a manner of speaking per ped, six emotes (smoke, drink, dance, phone, cheer, stretch) | `memory_minutes` | 10 | unit |
| Conversation log | `conversation_log` | on | unit |
| **Long-term memory** per NPC (roster: persona, notes with ages, mood) | `long_term_memory` | off | game (records kept across game restarts) |
| **Respawn**: an NPC you talked to at length reappears elsewhere, later | `respawn_npcs`, `respawn_*` | off | game (one NPC came back 55 m away, with shortened distances) |
| **Arrival**: a respawned NPC walks up to you and speaks first | `arrival` | off | game (walked up in 12 s and spoke; once it gave up while the voice server was backed up) |
| **Speak first**: a remembered NPC near you opens the conversation | `speak_first`, `speak_first_*` | off | unit (rules); the opening turn in game when forced by a test command, the random trigger not watched |
| **Reflection**: while idle, the model folds old notes into one summary line | `reflection`, `reflection_*` | off | game (4 notes folded into 1 in 1.6 s; waits while the voice server is busy) |
| **Gossip**: street rumours reach NPCs by distance and age (tied to a *place*, not to a person) | `gossip`, `gossip_radius` | off | game (one rumour heard after a forced flee; spreading is by chance) |
| **Extra context**: weekday, month, health, a fistfight, an explosion | `extra_context` | off | unit; health and the date read in game, the rest never |
| **Fallback lines**: a canned in-character line when the model fails | `fallback_lines` | off | unit |
| **Editable personas**: who each voice is | `ViceVersa.personas.txt` | file absent = invented personas | unit (launcher), played (plugin side) |
| **Editable prompts**: talk styles, on-mind lines, traits, **names**, **trades with ages**, house rules, opening rules, fallback lines | `prompts_file` | on (file absent = built-in text) | unit |
| Subtitles, push to talk, free-text speech with names repaired in what the recogniser heard | `ViceVersa.voice.ini` | on | game |

## Not checked in the game at all

Walking and the Insert key through synthetic input (the test pass could not press them), a real microphone with the lock-on
button, reading the subtitles on screen, a wrong API key, and any long session. Say so in a report if you meet a problem there.

## Story characters and mission NPCs

Scripted NPCs (a mission's, a shop's, the story cast) keep the game's own LT menu; the mod's replies never replace it. They are
talked to with the same button. The mod knows the main cast by name and gives each a short persona and relation to you
(see [credits.md](credits.md)); `special_models=` lists more models to leave alone.

## Opinionated defaults

- The model never gets to make anyone do something unbelievable: an act other than `stay` has to fit the mood, an unarmed person
  does not attack an armed stranger, and what the model chooses is *really done*. Keep acts on only if you like that.
- A reply that is not back in time falls back to the game's recorded lines (or a fallback line, if on), so the street never
  freezes while the model thinks.
- Memory is forgotten after `memory_minutes` unless long-term memory is on.
