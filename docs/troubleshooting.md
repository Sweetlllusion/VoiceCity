# Troubleshooting

Run `powershell -ExecutionPolicy Bypass -File scripts\doctor.ps1 -Probe` first: it checks the plugin, the model (a real
request with `-Probe`), the voice servers and the data files, and says what to do next. Then `VoiceCity.log` in the mods folder: every turn says `answered in N ms (model)` or `from the script` with the reason.
The launcher's **Play** tab shows its tail, **Live** shows the conversations.

| Symptom | Likely cause and fix |
|---|---|
| Nothing happens, no `VoiceCity.log` | the plugin did not load: `VoiceCity.asi` must be in the folder that holds `ViceHook.dll`; check the loader's own log. Make sure an old `ViceVersa.asi` or `SpeechWatch.asi` is not also there. |
| Log says `WARNING: the old plugin ... is still in this folder` | remove it, or run `scripts\migrate-from-old-name.ps1` ([installing.md](installing.md)) |
| Every answer twice (two voices, the **Live** tab shows each turn twice), `---- Voice City loaded` twice per start | two copies of the plugin ran: the game's own mod loader loaded `VoiceCity.asi` as well as ViceHook (larp-more-better loads every `.asi` of the mods folder itself). Start it with `LARP_PLUGIN_HOST=ViceHook.dll` in the environment, which leaves `.asi` plugins to ViceHook. Builds from this version on also keep one copy running and log `another copy of Voice City runs in this game ...: this one stands aside` for the other. |
| NPCs answer with stock lines ("Hello?", "Hey.") that ignore what you said, and the log says `answers with a recorded line: its voice ... is not on the voice server` for every NPC | the voice server reported an empty voice library (LuxTTS does), which older builds read as "no NPC voice can be spoken". Rebuild, or put `tts_library=off` in `VoiceCity.voice.ini` ([voice.md](voice.md#luxtts-a-second-voice-out-chosen-in-the-launcher)). |
| Every turn is `from the script` | the model did not answer: wrong `provider`/`base_url`/`api_key`, server not running, or it took longer than `wait_ms` / `wait_spoken_ms`. The log line says which. |
| `from the script` and the server log shows an empty answer | a reasoning model spent the token budget thinking. Start it with reasoning off (`--reasoning off`) or set `reasoning=off` in the ini. |
| 401 / 403 from llama-server | the key in `VoiceCity.llm.ini` differs from the one the server started with. Run `scripts\start-llm-server.ps1 -NewKey`, restart the game (or Insert). |
| A hosted provider says unauthorized | check the key and the model name; `provider=openrouter` and `custom` need `model=`. |
| The NPC answers in subtitles and is never spoken | with no voice server set up that is level 1 ([first-run.md](first-run.md)). With one set up, see the next row. |
| The NPC answers but never speaks | the TTS server is not reachable or refused the request: look for `tts` lines in the log; `GET /health` on the voice port; the audio must be **WAV**. |
| Push to talk records but nothing is understood | STT not reachable; check `stt_base_url`/`stt_model`, the microphone (the default Windows input device), and that the take was not silent. |
| Speech works but NPCs share one voice | that is level 2: without `VoiceCity.voices.txt` and a clip per voice the mod uses `default_male`/`default_female` or the named voices. Add the data of your own game ([tools/build-data](../tools/build-data/README.md)); see [voice.md](voice.md#voice-cloning-the-reference-library). |
| The voice is the TTS server's own, or the same odd voice for everyone | `VoiceCity.refs\default_male.wav` and `default_female.wav` are missing: `scripts\install-default-voices.ps1` ([voice.md](voice.md#default-voices-no-game-data)) |
| Recorded lines play with no subtitle | no `VoiceCity.lines.txt` (level 3 data); the model's own free words are shown as subtitles in any case |
| First spoken line is slow | models load on first use; `warm_up=1` helps. Later lines are fast. |
| Large audio responses occasionally stall for ~20 s on loopback | seen with some antivirus web shields on 127.0.0.1; the mod asks again after `tts_hedge_ms` (when nothing else is waiting). An exclusion for the voice server on loopback is a user decision. |
| Speech takes 10-30 s, lines pile up, or old answers are spoken late | the game and the voice model share the GPU: cap the game's frame rate (30 fps measured best), lower its load, or run the voice server elsewhere: [voice.md](voice.md#when-the-voice-is-slow-the-game-and-the-voice-model-share-one-graphics-card). The log shows `not back after 3000 ms` and `dropped (asked for ...)`. |
| Some turns are `from the script` though the model answers | its answer was not in the seven-field format: the log shows what it wrote. Run `llmtest.exe try-model` to see how often ([language-models.md](language-models.md#try-a-model-before-you-play-it)). |
| NPCs sometimes say a mood word aloud ("amused") | a model wrote the words and the mood on separate lines; builds from this version on repair it. Update the plugin. |
| The launcher's Play button does nothing for "local" | `llm.exe` / `llm.model` missing in `voice-city.config.json`; the launcher says so in a dialog. |
| The launcher cannot start | another instance holds the single-instance lock; close it. From a restricted shell Electron may need `--no-sandbox`. |
| Settings changes do not apply | the plugin reads the ini at start: restart the game or press Insert to reload plugins. |
| The launcher refuses to edit memory | the game is running; close it (the plugin owns those files while it runs). |
| A feature does nothing | most newer features are off by default and need others (`speak_first` needs `long_term_memory`, `respawn_npcs` needs `long_term_memory`, `arrival` needs `respawn_npcs`). Settings shows "needs X" badges. |

If an antivirus quarantines `VoiceCity.asi`, `llama-server.exe` or `audiocpp_server.exe` (unsigned local builds are a common
false positive), restore the file and add your own exclusion if you trust your build; do not run builds you did not make or
verify.
