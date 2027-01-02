# Notes for coding agents

Voice City is a GTA VI plugin (a ViceHook `.asi`, C++17/MSVC) that lets the player talk with pedestrians through a
language model, plus an Electron launcher and Python tools that build data from the player's own copy of the game.
The game cannot run here: everything that can be decided without it lives in pure modules tested offline.

## Where to start

| You want | Read |
|---|---|
| The module map, one turn end to end, how an NPC becomes a voice and a character | [docs/architecture.md](docs/architecture.md) |
| The entry point and the per-frame steps | [plugin/voicecity.cpp](plugin/voicecity.cpp) (`DllMain`, `scriptMain`, `tick`) |
| A module's role | the comment at the top of its `.h` (every file has one; a `.cpp` says `// See x.h.`) |
| Settings and files | [docs/settings.md](docs/settings.md) (generated), [docs/data-files.md](docs/data-files.md) |
| What has been seen working in the game | [docs/features.md](docs/features.md) |
| The data tools | [tools/build-data/README.md](tools/build-data/README.md) (a table of scripts and what they make) |
| The launcher | [launcher/README.md](launcher/README.md), [docs/launcher.md](docs/launcher.md) |

From a line of `VoiceCity.log` to the code: its prefix names the module.

| Prefix | Module | Prefix | Module |
|---|---|---|---|
| `voices:`, `personas:` | `voices.cpp`, `pedvoice.cpp` | `characters:` | `characters.cpp` |
| `language model` | `config.cpp`, `model.cpp`, `turn.cpp`, `mind.cpp` | `dialogue:` | `turn.cpp` |
| `voice:` | `vox.cpp` (microphone, speech server) | `subtitles:` | `subtitle.cpp` |
| `actor:` | `actor.cpp` (the NPC's body, hush, mouth) | `memory:`, `roster:` | `mind.cpp`, `respawn.cpp` |
| `ambient:`, `ped speech:` | `ambient.cpp` | `game conversation:`, `game line:` | `gamelines.cpp` |
| `menu:`, `LT menu:` | `ltmenu.cpp` | `remote:` | `remote.cpp` (the test command file) |
| `initiative:` | `approach.cpp` | `respawn:` | `respawn.cpp` |
| `reflection:` | `reflect.cpp` | `streets:`, `places:`, `looks:` | `scene.cpp` |
| `weather:` | `live.cpp` | `frame:` | `voicecity.cpp` (the plugin's cost per frame) |
| `translation:` | `turn.cpp` (your words put into English) | | |

## Build and check

All four checks run without the game ([docs/development.md](docs/development.md)); run the ones your change touches.

- Offline test (no ViceHook needed): `cmake -S plugin -B plugin/build` then
  `cmake --build plugin/build --config Release --target llmtest`, and run `plugin/build/Release/llmtest.exe`: it must
  end with `all passed`.
- `llmtest.exe --check-prompt-defaults config/prompts.defaults.txt`
- `python -I tools/check-settings.py --markdown` (every ini key needs a schema entry; regenerates docs/settings.md)
- `node --test launcher/test/lib.test.js`

To read the system prompt the mod sends (after a change to `director.cpp` or to a built-in prompt):
`llmtest.exe system-prompt` (add `json` for the JSON answer format, `lucia` to play Lucia, `prompts=<path>` for a prompts
file instead of the built-in text). `llmtest.exe --help` lists its other commands; those that ask a real model
(`try-model`, `replay`, `talk`, `probe`, `live`) cost money with a hosted one.

The plugin itself needs ViceHook's SDK ([docs/building.md](docs/building.md)). Python scripts run with `python -I`.

## Rules

- **Nothing made from the game or from play is ever committed**: voice ids beyond the public examples, recordings,
  extracted text or lines, personas or briefs written from them, `VoiceCity.*` data, screenshots, `.env`,
  `voice-city.config.json`, API keys. Examples in docs and code use public names only. CI's `nothing-from-a-game` job
  is a safety net, not the rule.
- **Logic goes in the pure modules** (no game, no network: listed in docs/architecture.md) or in a header like
  `plugin/charline.h`, with a check in `plugin/llmtest.cpp` (one `test...` function per subject, called in order from
  `main`: add to the one that fits, or a new one). Game-facing files stay thin.
- **The script fiber never blocks**: network and audio run on worker threads (`llm::Channel`, `audio.cpp`); a native is
  called only from the fiber.
- **What a server sends is untrusted** (sizes capped, no redirects, bounded JSON): keep it that way.
- **New behaviour that touches the game is off by default** and marked "never in game" in docs/features.md until it has
  been seen working.
- `.ps1` files are ASCII. The launcher page has a strict CSP (no inline styles).

## Style

Comments are plain sentences that say what a thing is for and why, in the codebase's own voice ("the NPC", "you" for
the player). Names say what a thing is (`readTargets`, `endSceneWhenLeft`); a long function is split into named steps
rather than commented sections. Keep a file's header comment true when its role changes.
