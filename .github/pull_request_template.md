## What and why

## Checks (see CONTRIBUTING.md and docs/development.md)

- [ ] `llmtest.exe` ends with `all passed`
- [ ] `llmtest.exe --check-prompt-defaults config\prompts.defaults.txt`
- [ ] `python -I tools\check-settings.py --markdown` (and `docs/settings.md` is committed)
- [ ] `node --test launcher/test/lib.test.js`
- [ ] Touches the game? Off by default, and `docs/features.md` says honestly whether it was seen working.
- [ ] Nothing made from game files or from play: no voice clips, `ViceVersa.*` data, screenshots of the game, keys.
