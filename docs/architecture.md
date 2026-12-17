# Architecture

Vice Versa is a ViceHook plugin: a DLL loaded into the game process, called every frame from a script fiber and on key events.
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
| Entry | `viceversa.cpp`, `config.*`, `migrate.*`, `log.*`, `remote.*`, `trace.*` | plugin lifecycle, ini reading/writing, SpeechWatch→Vice Versa file migration, the log, a command file for unattended tests, ViceHook traces |
| The game | `game.h`, `natives.h`, `text.h`, `targets.*`, `npc.*`, `speech.*`, `choices.*`, `ltmenu.*`, `characters.*`, `names.h`, `voices.*` | the natives the mod uses (by id), lock-on target, the watched NPCs, how a recorded line is asked for, the LT menu slots, story characters, which voice a ped has |
| The moment | `scene.*`, `live.*`, `describe.h`, `context.*` | who the ped is and where/when it is, what it and the player are doing, weather, nearby people; wording for it (pure functions, tested offline) |
| Dialogue | `director.*`, `mind.*`, `prompts.*`, `turn.*`, `model.*` | the prompt (persona, scene, notes, rules), the answer parser/repairer (one `|`-separated line), what a turn does |
| Wire | `provider.*`, `llm.*`, `json.*`, `speechapi.*` | request bodies and reply readers for each provider and speech dialect; one HTTP worker + queue per server |
| Voice | `vox.*`, `audio.*`, `subtitle.*`, `actor.*` | push to talk, STT/TTS requests (queues, retries, hedging, gapless playback), miniaudio playback and capture, subtitles, lip sync, positional audio, body acts |
| Memory | `roster.*`, `chronicle.*`, `respawn.*`, `initiative.*`, `approach.*`, `reflect.*`, `convlog.*` | long-term records, gossip, respawn, speak-first and arrival, reflection, the conversation log |

The files `names.h`, `describe.h`, `director.*`, `provider.*`, `speechapi.*`, `prompts.*`, `initiative.*`, `chronicle.*`,
`context.*` and `migrate.*` **never call the game or the network**: they are pure, and `llmtest.exe` compiles them with
a mock model server to test the whole conversation logic offline. The game-facing files are the thin layer around them.

## One turn

1. **You act.** Lock-on target (`targets`) → `npc::find`. A menu pick fires a reply; push to talk starts the microphone
   (`vox`), the take goes to STT (`speechapi` + `llm`), and what was heard is name-repaired (`names.h`).
2. **The scene is described.** `scene`, `live`, `describe`, `context`: place, time, weather, what the NPC is doing, who is
   near. `mind` adds the persona, mood and notes (ten-minute memory or the long-term roster record, plus gossip).
3. **The prompt.** `director` writes the system prompt (house rules from `prompts` included) and, for llama-server, a GBNF
   grammar holding the answer to the valid names.
4. **The request.** `provider` builds the body for the dialect; `llm` sends it on the server's worker thread; the answer may
   stream (`stream_say`), so the first clause reaches TTS early.
5. **The answer.** `director` parses/repairs the seven fields: *line*, *mood*, *act*, and the two replies you may choose next.
   A reply that is late or unreadable falls back to a recorded line (or a fallback line).
6. **The world reacts.** `vox` has the TTS speak the words in the NPC's voice (`audio`), `subtitle` shows them, `actor` moves
   the mouth, faces you, hushes the crowd and performs the act, `ltmenu` fills the two menu slots, `convlog` writes the turn.
7. **The scene ends** when you walk away: notes go to `mind` / `roster`, `chronicle` may record a rumour, `reflect` may summarise
   old notes later.

## Why pure modules matter

The game cannot run in CI, and some of its natives are unverified. So everything that can be decided without the game *is*
decided in code that has no game headers, with tests that run in a second. `llmtest.cpp` holds the golden values (e.g.
that the same 600 invented personas are generated, bit for bit, so a change to the persona generator is deliberate).

## Threads and safety

- The script fiber never waits on the network: `llm::Channel` is a worker thread plus a queue per server.
- A late answer is dropped for the turn it belonged to (`model`).
- Audio runs on its own threads and is shut down before ViceHook reloads plugins (Insert).
- Files are opened with sharing allowed, so the launcher can read them while the game runs; the launcher refuses to *change*
  the plugin's own files (memory) while the game is open.
- `plugin/CMakeLists.txt` links the runtime statically; the plugin has no dependencies beside Windows, ViceHook and miniaudio.
