# Settings (VoiceCity.llm.ini)

Generated from `config/settings.schema.json` by `python -I tools/check-settings.py --markdown`: edit the schema, not this file.
The launcher's **Settings** tab edits these. A change applies when the game starts or after a reload (Insert).
`tested: no` means it has not been seen working in the game yet.

## The model

Who answers the NPCs, and how long the game waits for it. The provider, address and key are set by the cards on the Play tab.

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `enabled` | 1 |  |  | v1 | yes | **Language model on.** Off keeps the scripted dialogue only (recorded lines, no model). |
| `provider` | llama |  |  | v1 | yes | **Provider.** llama (this PC), deepseek, openrouter, claude, openai, groq, mistral, ollama, lmstudio, custom. Set by the Play tab's cards. |
| `model` | (empty) |  |  | v1 | yes | **Model name.** Empty uses the provider's own. Set by the Play tab's cards. |
| `base_url` | (empty) |  |  | v1 | yes | **Server address.** Empty uses the provider's own address. |
| `api_key` | (empty) |  |  | v1 | yes | **API key.** Written by the scripts that start the server; never shown here. |
| `timeout_ms` | 20000 | 2000..120000 ms |  | v1 | yes | **Longest wait for a request.** A request still unanswered after this is given up. |
| `wait_ms` | 2500 | 500..30000 ms |  | v1 | yes | **NPC waits for the model (menu).** How long the NPC waits for the model once you stop; then it answers with a recorded line. Raise it for a hosted model. |
| `wait_spoken_ms` | 9000 | 1000..60000 ms |  | v7 | yes | **NPC waits for the model (spoken).** The same after you spoke into the microphone: free words take longer to write. |
| `stream_say` | 0 |  |  | v8 | yes | **Speak while the model writes.** The voice server starts speaking the first words while the rest is still being written. Sooner, but each piece is read on its own, so a sentence can sound cut in the middle. Off: the whole answer is sent once it is written. |
| `answer_format` | auto | auto / bars / json |  | v13 | no | **How the model writes its answer.** auto: one JSON object where the API can be held to JSON (DeepSeek, OpenAI, Groq, Mistral), else eight fields separated by bars. A local llama-server always uses bars: its grammar holds the model to them. |
| `generic_voices` | 1 |  |  | v13 | yes | **Free words without voice data.** When you have no VoiceCity.voices.txt (no data from your own game), NPCs still answer in free words: in the voice server's default male/female voice, or as subtitles if there is no voice server. Has no effect once that data exists. |
| `special_models` | (empty) |  |  | v7 | yes | **Models that keep the game's LT menu.** Model keys in hex, separated by commas, whose NPC keeps its own menu as a scripted one does. |
| `reasoning` | (empty) | (empty) / off |  | v8 | yes | **Reasoning.** off asks the server not to think. Needed for a llama-server started without --reasoning off. |

## The NPC as a body

What the NPC does with its body while you talk (actor.cpp).

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `acts` | 1 |  |  | v9 | yes | **Acts.** The NPC stops, faces you and does what the model decides: walks off, flees, fights, follows, puts its hands up, smokes, drinks, dances... |
| `lipsync` | 0 |  |  | v9 | yes | **Mouth moves.** Its mouth moves while the voice server's words play: one of its own recorded lines plays with its voice turned down. Off by default: in play the game still plays that line aloud, under the words. |
| `quiet_radius` | 0 | 0..30 m |  | v13 | no | **Quiet the people around.** While you talk to someone, the people this close to you neither speak nor react on their own, so the game's show does not run over your conversation. Story characters are left alone. 0 is off. |
| `interior_names` | 1 |  |  | v13 | yes | **Name the place indoors.** Indoors, the model is told which kind of place you are in, when VoiceCity.places.txt names that interior. |
| `translate_speech` | 0 |  |  | v13 | no | **Speak another language.** What you say aloud is put into English by a short request to the model before the NPC is asked, so you can speak any language your speech-to-text understands. It adds a moment to each answer. |
| `hush` | 1 |  |  | v9 | yes | **Hush its chatter.** What it is saying when you start talking is cut off, and its voice is turned down for the scene (which the game may not honour). |
| `positional` | 1 |  |  | v9 | yes | **Positional voice.** Its voice is panned and softened by where it stands. |
| `live_context` | 1 |  |  | v9 | yes | **Live context.** The model is told what the NPC is doing and what changes around you. |
| `overhear` | 0 |  |  | v13 | no | **Overhear the people around.** The model is also told what was said around the NPC in the last minute, by it and by others, each line marked with how far its speaker is. Needs VoiceCity.ambient.txt for passers-by's words. |

## On screen

What the mod shows besides your conversations (ambient.cpp, subtitle.cpp).

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `ambient_subtitles` | 1 |  |  | v13 | yes | **Subtitles for passers-by.** The words of what passers-by say by themselves (a greeting, a remark), which the game shows no subtitle for, in grey, when the mod is sure of them (needs VoiceCity.ambient.txt). Off hides them; the model is told them all the same. VoiceCity.voice.ini's ambient_subtitles is read only when this file does not set it. |

## Memory

What an NPC remembers, for how long, and what is logged.

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `memory_minutes` | 10 | 1..1440 min |  | v10 | no | **Forgets you after.** An NPC forgets you this long after you stopped talking to it (an NPC with a long-term record keeps its record). |
| `conversation_log` | 1 |  |  | v10 | no | **Conversation log.** Writes VoiceCity.conversations.jsonl: every scene, turn and act (the Conversations tab reads it). |
| `long_term_memory` | 0 |  |  | v11 | yes | **Long-term memory (about people).** About people: keeps a record of every NPC you talk to (VoiceCity.roster.jsonl) and tells the model what it remembers, with the age of each memory. |
| `reflection` | 0 |  | `long_term_memory` | v12 | yes | **Reflection.** When a record has many notes, the model folds the older ones into one summary, in the background while nothing else is going on. |
| `reflection_min_notes` | 7 | 5..10 |  | v12 | no | **Notes before folding.** A record with at least this many notes is folded. |
| `reflection_idle_seconds` | 45 | 10..600 s |  | v12 | no | **Quiet time before folding.** Nothing may be going on for this long: the server has one slot, so a request in flight delays your next turn. |
| `gossip` | 0 |  |  | v12 | yes | **Gossip (about places).** About places, not people: a rumour belongs to a street and a spot, made when you fight, shoot, pull a weapon or scare someone during a conversation. It spreads from where it happened (25 m plus 0.6 m a second, up to the radius), less exact the farther it goes, and whoever you talk to may have heard it. Seen in the Memory tab, under Places. |
| `gossip_radius` | 400 | 50..2000 m | `gossip` | v12 | no | **Gossip radius.** The farthest a rumour travels from the place it happened. |

## Coming back

An NPC you talked to for a long time may be brought back later, out of your sight, somewhere that suits it.

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `respawn_npcs` | 0 |  | `long_term_memory` | v11 | yes | **Respawn NPCs.** Needs places the roster has seen people stand at: play a while with long-term memory on first. |
| `respawn_min_talk_seconds` | 120 | 10..3600 s | `respawn_npcs` | v11 | no | **A long interaction: seconds.** Talked at least this long in all... |
| `respawn_min_turns` | 8 | 1..100 | `respawn_npcs` | v11 | no | **A long interaction: turns.** ...and at least this many turns. |
| `respawn_min_absence_minutes` | 20 | 1..1440 min | `respawn_npcs` | v11 | no | **Not before.** Not brought back before this long after you last saw it. |
| `respawn_interval_minutes` | 5 | 1..120 min | `respawn_npcs` | v11 | no | **Considered every.** How often the mod considers bringing someone back. |
| `respawn_chance_percent` | 20 | 0..100 % | `respawn_npcs` | v11 | no | **Chance.** The chance, at each consideration, that one comes back. |
| `respawn_max_per_npc` | 3 | 1..50 | `respawn_npcs` | v11 | no | **At most per NPC.** How many times the same NPC may return. |
| `respawn_min_distance` | 50 | 20..500 m | `respawn_npcs` | v11 | no | **Appears at least.** Metres away from you (out of your view). |
| `respawn_max_distance` | 220 | 50..1000 m | `respawn_npcs` | v11 | no | **Appears at most.** Metres away from you. |
| `arrival` | 0 |  | `respawn_npcs` | v12 | yes | **Walks up to you.** A respawned NPC walks up to you and speaks first, instead of only wandering. |
| `arrival_max_seconds` | 150 | 20..600 s | `arrival` | v12 | no | **Gives up after.** An arriving NPC that has not reached you by then wanders off. |

## Speaking first

An NPC that knows you may open the conversation.

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `speak_first` | 0 |  | `long_term_memory` | v12 | yes | **NPCs speak first.** An NPC with a record, standing where you met it (or a respawned one), may turn to you and open the conversation when you come near. Never a scripted NPC. |
| `speak_first_chance_percent` | 15 | 0..100 % | `speak_first` | v12 | no | **Chance.** Drawn once per NPC per cooldown. |
| `speak_first_cooldown_minutes` | 10 | 1..240 min | `speak_first` | v12 | no | **Per-NPC cooldown.** An NPC is not considered again before this. |
| `speak_first_gap_minutes` | 3 | 0..60 min | `speak_first` | v12 | no | **Gap between any two.** Nobody speaks first within this long of the last one who did. |
| `speak_first_max_distance` | 14 | 3..40 m | `speak_first` | v12 | no | **Reach.** A known NPC farther than this is not considered. |

## Context and fallbacks

What the model is told, and what happens when it fails.

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `extra_context` | 0 |  |  | v12 | no | **Extra context.** Also tells the model the day and month, how hurt you or the NPC look, a fistfight, an explosion nearby. |
| `fallback_lines` | 0 |  |  | v12 | no | **Fallback lines.** When the model failed and no recorded line is left, the NPC says a short filler in its own voice instead of nothing. |
| `prompts_file` | 1 |  |  | v12 | no | **Read the prompts file.** Reads VoiceCity.prompts.txt (the Prompts tab). Off ignores it and uses the built-in text. |

## Sampling

How the model writes (llama-server and most hosted models).

| Key | Default | Range | Needs | Since | Tested | What it does |
|---|---|---|---|---|---|---|
| `temperature` | 0.7 | 0..2 |  | v1 | yes | **Temperature.** Higher is more varied. |
| `top_p` | 0.8 | 0.1..1 |  | v1 | yes | **Top P.**  |
| `top_k` | 20 | 0..200 |  | v1 | yes | **Top K.**  |
| `presence_penalty` | 0 | -2..2 |  | v1 | yes | **Presence penalty.**  |
| `max_tokens` | 160 | 40..1000 |  | v1 | yes | **Longest answer.** In tokens. The answer line is about 25 tokens plus the spoken words. |
