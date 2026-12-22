# Development and tests

Four checks cover the repository. All run without the game.

| Check | Command | What it covers |
|---|---|---|
| Offline plugin test | `plugin\build\Release\llmtest.exe` | the dialogue logic against a mock model server: prompts, parsing and repair, providers, speech dialects, memory, gossip, respawn rules, speak-first rules, the migration from SpeechWatch, persona generation (golden hash). Ends with `all passed`. |
| Prompt defaults | `llmtest.exe --check-prompt-defaults config\prompts.defaults.txt` | the generated file is current with `prompts.cpp` |
| Settings | `python -I tools\check-settings.py --markdown` | schema == `config.cpp`; regenerates [settings.md](settings.md) |
| Launcher data layer | `node --test launcher/test/lib.test.js` | ini editing, schema, conversation log, memory, prompts, personas, config reading |

Plus two launcher smoke tests ([launcher.md](launcher.md#tests)) that load every tab against a fixture folder: `node launcher/test/dom-smoke.js`
(jsdom, no Electron) and the Electron one (real window, optional screenshots).

Build `llmtest` alone with `cmake -S plugin -B plugin\build` (no ViceHook needed) then
`cmake --build plugin\build --config Release --target llmtest` ([building.md](building.md)).

`llmtest --help` lists its other commands, which are tools rather than checks: `system-prompt` prints the system prompt as
the mod sends it (nothing is sent), and `try-model`, `replay`, `talk`, `probe` and `live` ask a real model
([language-models.md](language-models.md#try-a-model-before-you-play-it)).

## Conventions

- C++17, MSVC, `/MT`. Avoid the names `near` and `far` (Windows headers define them), and `min`/`max` macros (`NOMINMAX` is set).
- Modules that talk to the game are thin; logic lives in pure modules with offline tests ([architecture.md](architecture.md)).
- Every file starts with a comment that says what it is for (a `.cpp` may say "See x.h."). A long function is a list of
  named steps, each a function with a comment above it; a parameter a function does not use is removed, not silenced.
- One way to do each thing: settings and lists are read with `textfile.h`, and a file the mod rewrites whole is written
  with `textfile::writeFile` (all or nothing: a temporary file moved into place); every HTTP request goes through `llm.cpp`
  (redirects off, size cap, header checks), raw game memory is read under `__try` or after `VirtualQuery`.
- The script fiber never waits on the network or on audio, and reads its large data files once, at start. What runs each
  frame (`viceversa.cpp`'s tick) keeps what does not change between frames; the `frame:` log line says when a tick took
  over 4 ms. A log the fiber appends to stays open between lines (an open and a close cost ten times a write).
- Data files are plain text, built by `tools/build-data` and read whole into memory: hash maps for the small ones, a
  sorted index over one buffer for the 400,000 lines of `ViceVersa.ambient.txt` (`ambientfile.*`). None needs a
  database: the largest loads in about 0.1 s on a thread of its own, and the files the mod writes are small and capped.
- Anything new that touches the game is **off by default** and labelled "never in game" in [features.md](features.md) until
  somebody has seen it work.
- Every ini key has a schema entry; the check fails otherwise.
- `.ps1` files are ASCII (Windows PowerShell 5.1 reads BOM-less files as ANSI); line endings are normalised by `.gitattributes`.
- The page of the launcher has a strict CSP: no inline `style` attributes or `<style>`.

## Never commit

Anything made from game files or from your play (see [data-files.md](data-files.md)): voice references, extracted audio,
`ViceVersa.*` data, `.env`, `vice-versa.config.json`, screenshots from the game. `.gitignore` carries a safety net; check
`git status` before every commit.

## Sending a change

Small, tested, and honest about what was checked: say which of the four checks you ran, and whether the change touches the
game (then say whether you saw it work in play).
