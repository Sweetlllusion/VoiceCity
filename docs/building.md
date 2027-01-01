# Building the plugin

The plugin is one C++17 project in [`plugin/`](../plugin) built with CMake and MSVC. It produces `VoiceCity.asi` (a DLL with a
different extension) and, always, `llmtest.exe`, an offline test that needs neither the game nor ViceHook.

## What you need

- Visual Studio 2022, or the *Build Tools for Visual Studio 2022*, with **Desktop development with C++**.
- CMake 3.21 or newer (Visual Studio ships one; any `cmake` on `PATH` works).
- **ViceHook's SDK.** Download a [ViceHook release](https://github.com/0x000NULL/vicehook/releases) and unpack it. The `SDK`
  folder holds the headers (`inc/`) and `ViceHook.lib`. Alternatively point at a built ViceHook checkout.

The runtime library is linked statically (`/MT`), so no Visual C++ redistributable is needed beside the game. The only
third-party source in the tree is [`plugin/third_party/miniaudio.h`](../plugin/third_party/miniaudio.h) (audio playback and
capture); there is nothing to download besides the SDK.

## Build

From the repository root, in a normal PowerShell (or a Developer prompt):

```powershell
cmake -S plugin -B plugin\build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_DIR=C:\path\to\ViceHook\SDK
cmake --build plugin\build --config Release
```

`VICEHOOK_DIR` may also be an environment variable. CMake looks for `main.h` under `inc`, `sdk/inc`, `SDK/inc` or
`SDK/sdk/inc`, and for `ViceHook.lib` in the folder itself, `lib`, `SDK`, `build/Release` or `Release`. If it cannot find
them it says what it found.

Outputs, in `plugin\build\Release\`:

| File | What |
|---|---|
| `VoiceCity.asi` | the plugin: copy it to the mods folder ([installing.md](installing.md)) |
| `llmtest.exe` | the offline test: a mock model server, the persona golden hash, the migration test, hundreds of checks |

## Building without ViceHook (tests only)

Leave `VICEHOOK_DIR` unset. CMake warns and builds only `llmtest`, which is enough to work on the dialogue logic, the
providers, the prompts and the settings:

```powershell
cmake -S plugin -B plugin\build -G "Visual Studio 17 2022" -A x64
cmake --build plugin\build --config Release --target llmtest
plugin\build\Release\llmtest.exe
```

It ends with `all passed`. See [development.md](development.md) for the full list of checks.

## Keeping the generated files current

Two files are generated from the code and a test fails when they are stale:

- [`config/prompts.defaults.txt`](../config/prompts.defaults.txt): the built-in prompt text.
  `llmtest.exe --write-prompt-defaults config\prompts.defaults.txt` rewrites it; `--check-prompt-defaults <file>` checks it.
- [`docs/settings.md`](settings.md): `python -I tools\check-settings.py --markdown` rewrites it from
  [`config/settings.schema.json`](../config/settings.schema.json) and fails if the schema and `plugin/config.cpp` disagree.
