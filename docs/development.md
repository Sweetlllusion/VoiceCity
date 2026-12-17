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

## Conventions

- C++17, MSVC, `/MT`. Avoid the names `near` and `far` (Windows headers define them), and `min`/`max` macros (`NOMINMAX` is set).
- Modules that talk to the game are thin; logic lives in pure modules with offline tests ([architecture.md](architecture.md)).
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
