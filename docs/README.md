# Voice City documentation

| If you want to... | Read |
|---|---|
| get a first conversation working, and know what more each step gives | [first-run.md](first-run.md) |
| understand what the mod does and which parts are optional | [getting-started.md](getting-started.md) |
| compile the plugin | [building.md](building.md) |
| put it in the game, or upgrade from an old name | [installing.md](installing.md) |
| choose, run or add a language model | [language-models.md](language-models.md) |
| set up speech-to-text and text-to-speech, or use other providers | [voice.md](voice.md) |
| use the control panel | [launcher.md](launcher.md) |
| see every feature and how far it is tested | [features.md](features.md) |
| look up one ini setting | [settings.md](settings.md) |
| know which files the mod writes and which ones are private | [data-files.md](data-files.md) |
| see how the code is organised | [architecture.md](architecture.md) |
| add a provider, a dialect, a setting or a prompt | [extending.md](extending.md) |
| run the tests, send a change | [development.md](development.md) |
| fix something that does not work (start with `scripts\doctor.ps1`) | [troubleshooting.md](troubleshooting.md) |
| build the per-NPC voice data from your own game | [../tools/build-data/README.md](../tools/build-data/README.md) |
| see who made what this is built on | [credits.md](credits.md) |

Conventions used everywhere:

- **The mods folder** is the folder the loader reads plugins from (it holds `ViceHook.dll` and `VoiceCity.asi`), for example
  `%LOCALAPPDATA%\larp\mods`. Every data file of the mod lives there, named `VoiceCity.<something>`.
- **`voice-city.config.json`** (repository root, ignored by git) is *your* setup: paths of your servers and game launcher.
  Copy [`voice-city.config.example.json`](../voice-city.config.example.json) and edit it. Every script and the launcher read it.
- **`.env`** (repository root, ignored by git) holds the API keys of hosted providers. Copy [`.env.example`](../.env.example).
