# Getting started

## What you are installing

Voice City has one piece that runs **inside the game** and several optional pieces that run **beside it**:

| Piece | Runs where | Required? |
|---|---|---|
| `VoiceCity.asi`, the plugin | inside the game process (loaded by ViceHook) | yes |
| A language model server | a program on your PC, another PC, or a hosted API | for AI answers (without it the mod plays the game's recorded lines) |
| A speech-to-text server | a program on your PC | only to talk with your voice |
| A text-to-speech server | a program on your PC | only for spoken free answers (without it the free words are shown as subtitles) |
| The launcher | an Electron window | no; it is a convenience |
| Python tools in `tools/` | your PC | no; they build the optional data of [first-run.md](first-run.md) level 3 from your own game |

## Requirements

- **Windows 10/11, 64-bit.**
- **The game** and **a ViceHook-compatible loader**. The plugin API is [ViceHook](https://github.com/0x000NULL/vicehook)'s.
  Neither the game nor a loader is in this repository, and you must own the game.
- **To build the plugin:** Visual Studio 2022 (or Build Tools) with the C++ workload, CMake 3.21+, and ViceHook's SDK (the
  `SDK` folder of a ViceHook release: headers and `ViceHook.lib`). See [building.md](building.md).
- **For a local language model:** a GPU is recommended. A 7-35B instruction-tuned model answers in one to three seconds on a
  recent card; hosted providers need only an API key.
- **For the launcher:** Node.js 20+ (22 recommended). `npm install` pulls Electron.
- **For voice:** a few GB of free VRAM for the speech models, beside what the game uses. See [voice.md](voice.md) for what
  each model costs.

## The smallest setup that does something

The quick way: build the plugin ([building.md](building.md)), then
`powershell -ExecutionPolicy Bypass -File scripts\setup.ps1`, which does the steps below for you and ends with a health check.
By hand:

1. Build and install the plugin ([building.md](building.md), [installing.md](installing.md)).
2. Put an API key in `.env`, then run

   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts\voice-city.ps1 -Provider deepseek -NoLaunch
   ```

   This writes `VoiceCity.llm.ini` in your mods folder. (`-Provider` can be `deepseek`, `openai`, `claude`, `groq`, `mistral`,
   `openrouter`, or `local` / `remote` / `custom` once you configured a server.)
3. Check it: `powershell -ExecutionPolicy Bypass -File scripts\doctor.ps1 -Probe`.
4. Start the game, lock on to a pedestrian with LT, and use the LT menu. The model answers; subtitles show the words.

That is the whole mod minus voice. Add a speech server later ([voice.md](voice.md)) to talk and to hear, and see
[first-run.md](first-run.md) for what each step up gives you.

## Controls

| Action | Control |
|---|---|
| Choose who you talk to | lock on with LT; otherwise the nearest NPC in front of you |
| Pick a reply | the LT menu slots (filled by the model while a conversation lasts) |
| Talk with your voice | with the lock on, hold LT then **Y** (keyboard: **U**) and speak |
| Turn the model on/off in the game | the **8** key (`enabled=0` in the ini keeps scripted dialogue) |
| Reload plugins | **Insert** (ViceHook) |

Nothing else makes the mod listen or speak. Until you talk, the game's own LT menu is untouched, and story characters keep it.

## Where to go next

- Pick or run a model: [language-models.md](language-models.md)
- Add voice: [voice.md](voice.md)
- Turn on the experimental features: [features.md](features.md) and the launcher's Settings tab
- Make NPCs yours: edit personas and prompts in the launcher ([launcher.md](launcher.md))
