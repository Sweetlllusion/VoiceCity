# Installing

## 1. The plugin

Copy `ViceVersa.asi` into the **mods folder**: the folder your loader reads plugins from, the one that contains
`ViceHook.dll`. Typical locations are `%LOCALAPPDATA%\larp\mods`, `%LOCALAPPDATA%\victory\mods` or
`%LOCALAPPDATA%\darner\mods`, depending on the loader.

Start the game once. The plugin writes, beside itself:

| File | What |
|---|---|
| `ViceVersa.log` | what the mod is doing; each turn says `answered in N ms` or `from the script` |
| `ViceVersa.llm.ini` | the language-model settings and every feature switch ([settings.md](settings.md)) |
| `ViceVersa.voice.ini` | speech settings ([voice.md](voice.md)); copy [`config/ViceVersa.voice.ini.sample`](../config/ViceVersa.voice.ini.sample) as a starting point |

Press **Insert** in the game to reload plugins after replacing `ViceVersa.asi` (close the game if the file is locked).

## 2. The model, and optionally the voice

Choose a provider with `scripts\vice-versa.ps1` or the [launcher](launcher.md), or edit `ViceVersa.llm.ini` by hand:
[language-models.md](language-models.md). For speech: [voice.md](voice.md).

## 3. Your setup file

Everything that is specific to your PC (the game launcher, server executables, a remote server) lives in
`vice-versa.config.json`, which the launcher and scripts read. Copy the example and fill in what you use:

```powershell
copy vice-versa.config.example.json vice-versa.config.json
copy .env.example .env
```

Both files are ignored by git. Every part is optional.

## Coming from SpeechWatch

Vice Versa is the new name of **SpeechWatch**. Nothing is lost by upgrading:

- **Automatic:** the first time `ViceVersa.asi` loads, it renames every file and folder called `SpeechWatch.<anything>` in the
  mods folder to `ViceVersa.<anything>` (inis, memory, personas, prompts, references, logs), but only where the new name is
  free, and never overwriting anything. It logs what it moved and what it left, e.g.
  `migrated from the old name: SpeechWatch.llm.ini -> ViceVersa.llm.ini`.
- **The old plugin is not touched.** If `SpeechWatch.asi` is still in the folder, the log warns that two copies of the mod
  would both run. Remove it.
- **Or do it up front** with the script, which also retires the old plugin:

  ```powershell
  powershell -ExecutionPolicy Bypass -File scripts\migrate-from-speechwatch.ps1 -DryRun   # show what it would do
  powershell -ExecutionPolicy Bypass -File scripts\migrate-from-speechwatch.ps1 -Plugin plugin\build\Release\ViceVersa.asi
  ```

  It refuses to run while the game is open, renames the files, moves `SpeechWatch.asi` to
  `SpeechWatch.asi.before-viceversa` (so it stops loading, and nothing is deleted), and copies the new plugin in.
- Old file contents are compatible: the file formats did not change in the rename.
- Scripts and shortcuts of yours that mention `SpeechWatch.ps1`, `llm-server.ps1` or `voice-server.ps1` need the new names:
  `scripts\vice-versa.ps1`, `scripts\start-llm-server.ps1`, `scripts\start-voice-server.ps1`. The paths they used to hard-code
  are now in `vice-versa.config.json`.
- Environment variables that began with `SPEECHWATCH_` begin with `VICEVERSA_` now.

## Uninstalling

Delete `ViceVersa.asi` from the mods folder. The `ViceVersa.*` data files can stay (they are only read by the plugin) or go;
`ViceVersa.refs\` is the large one if you built a voice library.
