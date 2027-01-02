# Features

Every feature is behind an ini key in `VoiceCity.llm.ini` (the launcher's **Settings** tab edits them; [settings.md](settings.md)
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
| The NPC's own voice: free words spoken by a cloned TTS (`say:`) | `stream_say`, `VoiceCity.voice.ini` | on | game |
| **Generic voices**: with no data from your game, free words in a generic voice, or as subtitles | `generic_voices` | on | game (a clean install: free words in two default voices, then subtitles only) |
| Face you, hush the crowd, positional voice, body acts (walk off, flee, follow, hands up...) | `hush`, `positional`, `acts` | on | game |
| Lip sync, and its **face**: the model picks one of the NPC's recorded lines to play under its words with the NPC's voice turned down, checked against the mood | `lipsync` | off: in play the game still plays that line aloud | unit, offline against DeepSeek, and in game (heard under the words) |
| The answer as one JSON object (DeepSeek, OpenAI, Groq, Mistral) or a line of bars | `answer_format` | auto | offline against DeepSeek (99 of 99 read as JSON) |
| **Pass log**: every request to the model and its response, whole, shown in the launcher's Live tab | `conversation_log` | on | unit (plugin and launcher); not yet in game |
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
| **Editable personas**: who each voice is | `VoiceCity.personas.txt` | file absent = invented personas | unit (launcher), played (plugin side) |
| **Editable prompts**: talk styles, on-mind lines, traits, **names**, **trades with ages**, house rules, opening rules, fallback lines | `prompts_file` | on (file absent = built-in text) | unit |
| Subtitles, push to talk, free-text speech with names repaired in what the recogniser heard | `VoiceCity.voice.ini` | on | game |
| Subtitles through the game's own renderer (ViceHook 0.14 or later), else drawn by the mod | `game_subtitles` | on | build only; not yet in game |
| **Ambient subtitles**: the words of what passers-by say by themselves, when certain, in grey; quoted to the model too, shown or not | `ambient_subtitles` (launcher Settings), `ambient_range`, `VoiceCity.ambient.txt` | on | game (grey: build only) |
| **Exact ambient lines**: the take from the recording's name, so lines whose takes differ get their words too (ViceHook 0.39) | `exact_lines`, `VoiceCity.voice.ini` | off | never in game |
| **Quiet bystanders**: while you talk, the people near you neither speak nor react on their own | `quiet_radius` | off | never in game |
| **Place names indoors**: the model is told which kind of place you are in | `interior_names` | on | game (five interiors named, each by its exact key in `VoiceCity.places.txt`) |
| **Speak another language**: your words are put into English before the NPC is asked | `translate_speech` | off | never in game |
| **Overhear**: the model is told what was said around the NPC you talk to (others' ambient and conversation lines, by distance) | `overhear` | off | never in game |
| **Long ambient subtitles in pieces**: a sentence or two at a time, over the line's length | `split_subtitles`, `VoiceCity.voice.ini` | off | never in game |
| **Speech probe**: the recording, voice and length ViceHook gives for each line a ped starts, logged beside what the mod knows (ViceHook 0.39) | `speech_probe`, `VoiceCity.voice.ini` | off | never in game |
| **Mood clips**: an answer cloned from the voice's own takes of its mood (flirty, excited, sad, angry...), or of the nearest one it has | `mood_voices`, `VoiceCity.refs\moods` | on | clips made offline; not yet in game |
| **Story voices**: a mission or encounter NPC whose voice the index lacks speaks in a clip of its own recordings | `VoiceCity.refs\story` | on (with the clips) | clips made offline; not yet in game |
| **Game lines**: the game's own subtitles read as they show (ViceHook 0.27), given to the speaker, told to the model | none | on | build only; not yet in game |

## Not checked in the game at all

Walking and the Insert key through synthetic input (the test pass could not press them), a real microphone with the lock-on
button, reading the subtitles on screen, a wrong API key, and any long session. Say so in a report if you meet a problem there.

## Story characters and mission NPCs

Scripted NPCs (a mission's, a shop's, the story cast) keep the game's own LT menu; the mod's replies never replace it. They are
talked to with the same button. The mod knows the main cast by name and gives each a short persona and relation to you
(see [credits.md](credits.md)); `special_models=` lists more models to leave alone.

What a mission NPC says in the game's own conversation reaches the mod through the game's subtitles (ViceHook 0.27 or later):
each line is given to the ped speaking when it shows, and the model is told the words of that exchange. Without them (an older
ViceHook, or a line the game showed no subtitle for), when the game reports that the NPC was in such a conversation in the last
five minutes, the model is told that it happened, not what was said. A mission NPC whose voice is in no index speaks in its own
voice when `VoiceCity.refs\story` has a clip of it ([voice.md](voice.md#mission-and-story-voices)); without one, and with no
recorded line the mod knows, it cannot be voiced and answers nothing.

## Opinionated defaults

- The model never gets to make anyone do something unbelievable: an act other than `stay` has to fit the mood, an unarmed person
  does not attack an armed stranger, and what the model chooses is *really done*. Keep acts on only if you like that.
- A reply that is not back in time falls back to the game's recorded lines (or a fallback line, if on), so the street never
  freezes while the model thinks.
- Memory is forgotten after `memory_minutes` unless long-term memory is on.
