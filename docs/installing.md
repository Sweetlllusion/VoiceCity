# Installing

## 1. The plugin

Copy `VoiceCity.asi` into the **mods folder**: the folder your loader reads plugins from, the one that contains
`ViceHook.dll`. Typical locations are `%LOCALAPPDATA%\larp\mods`, `%LOCALAPPDATA%\victory\mods` or
`%LOCALAPPDATA%\darner\mods`, depending on the loader.

Start the game once. The plugin writes, beside itself:

| File | What |
|---|---|
| `VoiceCity.log` | what the mod is doing; each turn says `answered in N ms` or `from the script` |
| `VoiceCity.llm.ini` | the language-model settings and every feature switch ([settings.md](settings.md)) |
| `VoiceCity.voice.ini` | speech settings ([voice.md](voice.md)); copy [`config/VoiceCity.voice.ini.sample`](../config/VoiceCity.voice.ini.sample) as a starting point |

Press **Insert** in the game to reload plugins after replacing `VoiceCity.asi` (close the game if the file is locked).

## 2. The model, and optionally the voice

Choose a provider with `scripts\voice-city.ps1` or the [launcher](launcher.md), or edit `VoiceCity.llm.ini` by hand:
[language-models.md](language-models.md). For speech: [voice.md](voice.md).

## 3. Your setup file

Everything that is specific to your PC (the game launcher, server executables, a remote server) lives in
`voice-city.config.json`, which the launcher and scripts read. Copy the example and fill in what you use:

```powershell
copy voice-city.config.example.json voice-city.config.json
copy .env.example .env
```

Both files are ignored by git. Every part is optional.

## Coming from an old name

Voice City was called **Vice Versa**, and **SpeechWatch** before that. Nothing is lost by upgrading:

- **Automatic:** the first time `VoiceCity.asi` loads, it renames every file and folder called `ViceVersa.<anything>` or
  `SpeechWatch.<anything>` in the mods folder to `VoiceCity.<anything>` (inis, memory, personas, prompts, references, logs),
  but only where the new name is free, and never overwriting anything. Where both old names left a file, the `ViceVersa` one is
  taken. It logs what it moved and what it left, e.g. `migrated from the old name: ViceVersa.llm.ini -> VoiceCity.llm.ini`.
- **An old plugin is not touched.** If `ViceVersa.asi` or `SpeechWatch.asi` is still in the folder, the log warns. Remove it.
- **Or do it up front** with the script, which also retires the old plugin:

  ```powershell
  powershell -ExecutionPolicy Bypass -File scripts\migrate-from-old-name.ps1 -DryRun   # show what it would do
  powershell -ExecutionPolicy Bypass -File scripts\migrate-from-old-name.ps1 -Plugin plugin\build\Release\VoiceCity.asi
  ```

  It refuses to run while the game is open, renames the files, moves the old `.asi` to `<name>.before-voicecity` (so it stops
  loading, and nothing is deleted), and copies the new plugin in.
- Old file contents are compatible: the file formats did not change in the rename.
- Your own `vice-versa.config.json` in the repository folder is now `voice-city.config.json`: rename it.
- Scripts and shortcuts of yours that mention `vice-versa.ps1`, `SpeechWatch.ps1`, `llm-server.ps1` or `voice-server.ps1` need
  the new names: `scripts\voice-city.ps1`, `scripts\start-llm-server.ps1`, `scripts\start-voice-server.ps1`.
- Environment variables that began with `VICEVERSA_` or `SPEECHWATCH_` begin with `VOICECITY_` now.

## Uninstalling

Delete `VoiceCity.asi` from the mods folder. The `VoiceCity.*` data files can stay (they are only read by the plugin) or go;
`VoiceCity.refs\` is the large one if you built a voice library.
