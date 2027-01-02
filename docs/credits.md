# Credits and third-party notices

Voice City is released under the [MIT License](../LICENSE). It stands on:

| Component | Use | License |
|---|---|---|
| [ViceHook](https://github.com/0x000NULL/vicehook) | the plugin API and loader the mod is built against (SDK headers and import library; not redistributed here); the layout of the game's interior list in `plugin/interiorpool.h` is the one its ViceMenu reads | MIT |
| [miniaudio](https://miniaud.io) by David Reid ([`plugin/third_party/miniaudio.h`](../plugin/third_party/miniaudio.h)) | WAV playback and microphone capture | public domain or MIT-0 |
| [ViceNET](https://github.com/trevaun23/ViceNET), the ViceNet contributors | the way several game natives are called (turn to face, flee, combat, follow, scenarios, ped release) was checked against its plugin, and the one-line descriptions of the story cast in `plugin/characters.cpp` follow its lore notes | MIT, Copyright (c) 2026 the ViceNet contributors |
| [llama.cpp](https://github.com/ggml-org/llama.cpp) | the recommended local language-model server (not included) | MIT |
| [audio.cpp](https://github.com/0xShug0/audio.cpp) | the recommended local speech server (not included), and the models it runs, each under its own license | see its repository |
| [Electron](https://www.electronjs.org/) | the launcher | MIT |
| [SixNG](https://github.com/holdmysocks/SixNG) | optional: used by [tools/build-data](../tools/build-data/README.md) and the [dump pipeline](../tools/dump-pipeline/README.md) to export data from a game you own | see its repository |

The task-call conventions were also cross-checked against the community plugin *ai-npcs* (read for reference only; no code taken), and the layout of one native's result was first described by Kerosene (credited in `plugin/live.cpp`).

The NativeDB names in `plugin/natives.h` follow the community's [rage.tools NativeDB](https://rage.tools); hashes and meanings
that were found by testing are marked as such in the comments.

Voice City was formerly called **Vice Versa**, and **SpeechWatch** before that.

Not affiliated with Rockstar Games or Take-Two Interactive. Grand Theft Auto and Vice City are their trademarks. No game
asset is distributed here.
