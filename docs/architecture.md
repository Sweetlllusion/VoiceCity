# Architecture

Voice City is a ViceHook plugin: a DLL loaded into the game process, called every frame from a script fiber and on key events.
Everything slow (HTTP, audio, file scans) runs on worker threads; the fiber only reads results and calls the game.

```
                                  ┌──────────────── plugin (in the game) ────────────────┐
 game natives  ◀──── game.h ──────│  targets  npc  scene  live  describe  context        │
 (targets, speech, tasks, UI)     │     │       │     └────── "what is happening" ─┐      │
                                  │     ▼       ▼                                  ▼      │
 LT menu   ◀──── ltmenu ──────────│   turn ──▶ model ──▶ director (prompt + parse) ──▶ provider ──▶ llm (HTTP worker) ──▶ LLM server
 subtitles ◀──── subtitle         │     │                    ▲                                          
 body acts ◀──── actor, approach  │     ▼                    │ persona, notes                           
 audio out ◀──── audio ◀── vox ◀──│  speechapi (STT/TTS dialects) ──▶ llm (HTTP worker) ──▶ voice server
 mic in    ────▶ audio ──▶ vox ───│                                                                    
                                  │  mind ◀── roster / chronicle (long-term memory, gossip) ◀── respawn, initiative, reflect
                                  └───────────────────────────────────────────────────────┘
```

## Modules (`plugin/`)

| Layer | Modules | Role |
|---|---|---|
| Entry | `voicecity.cpp`, `instance.*`, `config.*`, `textfile.h`, `migrate.*`, `log.*`, `remote.*`, `trace.*` | plugin lifecycle, one live copy per game (a loader may map the plugin twice), ini reading/writing (`textfile.h` reads every text file the mod and the player write: ini keys, tables, lines of any length, Notepad's byte order mark skipped), file migration from the old names, the log, a command file for unattended tests, ViceHook traces |
| The game | `game.h`, `natives.h`, `text.h`, `targets.*`, `npc.*`, `speech.*`, `choices.*`, `ltmenu.*`, `characters.*`, `charline.h`, `names.h`, `voices.*`, `pedvoice.*`, `ambient.*`, `ambientfile.*`, `gamelines.*` | the natives the mod uses (by id) and the game's string hash, lock-on target, the watched NPCs, how a recorded line is asked for, the LT menu slots, story characters (and their file's line format), which voice a ped has (and, read from the game's memory, which voice and take it is saying), the words of the game's own ambient lines (`ambientfile.*`: their 400,000-line file as a sorted index over one buffer), the game's own conversations as its subtitles show them (and the voice each gives its speakers) |
| The moment | `scene.*`, `live.*`, `describe.h`, `context.*` | who the ped is and where/when it is, what it and the player are doing, weather, nearby people; wording for it (pure functions, tested offline) |
| Dialogue | `director.*`, `mind.*`, `prompts.*`, `turn.*`, `model.*` | the prompt (persona, scene, notes, rules), the answer parser/repairer (one `|`-separated line), what a turn does |
| Wire | `provider.*`, `llm.*`, `json.*`, `speechapi.*` | request bodies and reply readers for each provider and speech dialect; one HTTP worker + queue per server |
| Voice | `vox.*`, `audio.*`, `subtitle.*`, `actor.*` | push to talk, STT/TTS requests (queues, retries, hedging, gapless playback), miniaudio playback and capture, subtitles, lip sync, positional audio, body acts |
| Memory | `roster.*`, `chronicle.*`, `respawn.*`, `initiative.*`, `approach.*`, `reflect.*`, `convlog.*` | long-term records, gossip, respawn, speak-first and arrival, reflection, the conversation log |

The files `names.h`, `text.h`, `charline.h`, `textfile.h`, `ambientfile.*`, `ambientline.h`, `sentences.h`, `bystanders.h`, `interiorpool.h`, `translate.h`, `describe.h`, `director.*`, `provider.*`, `speechapi.*`, `prompts.*`,
`initiative.*`, `chronicle.*`, `context.*`, `overheard.h` and `migrate.*` **never call the game or the network**: they are pure, and
`llmtest.exe` compiles them with a mock model server to test the whole conversation logic offline. The game-facing files
are the thin layer around them. A rule that can be decided without the game goes in one of them, or in a header like
`charline.h`, so that `llmtest` can check it (`plugin/CMakeLists.txt` lists what it links).

## One turn

1. **You act.** Lock-on target (`targets`) → `npc::find`. A menu pick fires a reply; push to talk starts the microphone
   (`vox`), the take goes to STT (`speechapi` + `llm`), and what was heard is name-repaired (`names.h`).
2. **The scene is described.** `scene`, `live`, `describe`, `context`: place, time, weather, what the NPC is doing, who is
   near. `mind` adds the persona, mood and notes (ten-minute memory or the long-term roster record, plus gossip).
3. **The prompt.** `director` writes the system prompt (house rules from `prompts` included) and, for llama-server, a GBNF
   grammar holding the answer to the valid names.
4. **The request.** `provider` builds the body for the dialect; `llm` sends it on the server's worker thread; the answer may
   stream (`stream_say=1`, off by default), so the first clause reaches TTS early.
5. **The answer.** `director` parses/repairs the eight fields (a JSON object, or a line of bars: `answer_format`): *line*,
   *mood*, *act*, *face* (a recorded line played silently under the words, for the face and arms), and the two replies you may
   choose next. A reply that is late or unreadable falls back to a recorded line (or a fallback line). With
   `conversation_log=1`, `convlog` writes the whole request and response to `VoiceCity.passes.jsonl` and the system prompt to
   `VoiceCity.prompt.txt`.
6. **The world reacts.** `vox` has the TTS speak the words in the NPC's voice (`audio`), `subtitle` shows them, `actor` moves
   the mouth, faces you, hushes the crowd and performs the act, `ltmenu` fills the two menu slots, `convlog` writes the turn.
7. **The scene ends** when you walk away: notes go to `mind` / `roster`, `chronicle` may record a rumour, `reflect` may summarise
   old notes later.

## Who the NPC is

`npc` watches a ped; `voices::identify` names its voice once (then remembers it while the ped exists), in this order:

1. **A story voice**: one of the game's own conversations (a mission's, a street encounter's) that has a clip of its
   recordings in `VoiceCity.refs\story`. Its id is the game's hash of its voice name (`text::joaat("cal")`). It is
   the voice the game's memory holds for the ped (`pedvoice`), else, when the memory holds none, the voice name a
   mission gave the ped (`gamelines`, from `ADD_PED_TO_CONVERSATION`), else its model (`characters::voiceOfModel`).
2. **An ambient voice of the index** (`VoiceCity.voices.txt`): the voices whose repertoire is nearest the ped's answers
   to ~290 probe contexts. The voice the game's memory holds overrules them when it is one of the index (it settles
   twins). Then only the candidates of the ped's sex, then those that fit its relationship group, then one of them by
   the ped's handle, given to the ped (`SET_AMBIENT_VOICE_NAME`) when it is a guess.

`mind` then makes the persona: a story character (`characters::find`: Jason, Lucia and the briefs of
`VoiceCity.characters.txt`, by voice, else by model) is who the game says; anyone else is the same person as last time
(`roster`), else the persona written for its voice (`VoiceCity.personas.txt`), else an invented passer-by (`director`).
The `voices:` and `characters:` lines of `VoiceCity.log` say which way each was found. More:
[voice.md](voice.md#mission-and-story-voices); the files, [data-files.md](data-files.md); how the briefs are written,
[tools/build-data/README.md](../tools/build-data/README.md#briefs-for-the-storys-characters).

## Why pure modules matter

The game cannot run in CI, and some of its natives are unverified. So everything that can be decided without the game *is*
decided in code that has no game headers, with tests that run in a second. `llmtest.cpp` holds the golden values (e.g.
that the same 600 invented personas are generated, bit for bit, so a change to the persona generator is deliberate).

## Threads and safety

- The script fiber never waits on the network: `llm::Channel` is a worker thread plus a queue per server.
- What a server sends is not trusted (`llm.h`): a response over 64 MB is dropped, a redirect is never followed (it would
  carry the API key elsewhere; nothing is sent when it cannot be turned off), certificates are checked, a header value
  cannot add a header, and a URL with a password in it is refused. A key bound for another machine over plain `http://`
  is warned about in the log (`llm::inClear`). JSON nesting is
  bounded (`json.cpp`); audio goes through miniaudio's decoder after a size check (`audio.cpp`). API keys are never
  logged: the log says "API key set", and the pass log holds bodies, not headers.
- The frame's cost is watched: when a tick took over 4 ms in the last minute, `VoiceCity.log` says so (`frame: ...`,
  `voicecity.cpp`). A frame at 30 fps is 33 ms.
- A late answer is dropped for the turn it belonged to (`model`).
- A reload (Insert) runs the plugin's unload handler (ViceHook's `unloadHandlerRegister`, `voicecity.cpp`): the copy gives
  up its claim to the game, so the next copy runs (`instance.h`), and tells its threads (audio, the model link, the ambient
  read) to stop. Each is a `std::thread`, which holds the DLL until its function returns (the C runtime's
  `_beginthreadex`), so no code is unmapped under one. None may end itself with `ExitThread`: that reference would stay.
- Files are opened with sharing allowed, so the launcher can read them while the game runs; the launcher refuses to *change*
  the plugin's own files (memory) while the game is open.
- `plugin/CMakeLists.txt` links the runtime statically; the plugin has no dependencies beside Windows, ViceHook and miniaudio.
