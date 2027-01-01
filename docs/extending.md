# Extending Voice City

Checklists for the common changes. Run the tests in [development.md](development.md) after each.

## A new language-model provider

- OpenAI-compatible: `provider=custom` with `base_url=`, `model=`, `api_key=`: no code. To give it a name, add a row to
  `kPresets` in `plugin/provider.cpp`, the name to `scripts/voice-city.ps1` (`$Presets`, `ValidateSet`) and, for a launcher card,
  to `launcher/config.js` (`CARD_TEXT`).
- A new wire format: add a `Dialect` value; add its branch to `requestBody`, `plainBody`, `readReply`, `streamedText` and
  `headers` in `provider.cpp` (copy the Anthropic branch). Test in `llmtest.cpp`. Details: [language-models.md](language-models.md).
- Either way, point `VoiceCity.llm.ini` at a real server and run `llmtest.exe try-model`: it asks the model the way the mod does
  and says how many answers were readable ([language-models.md](language-models.md#try-a-model-before-you-play-it)).

## A new speech-to-text or text-to-speech dialect

`plugin/speechapi.cpp`: add the name to `sttProviders()` / `ttsProviders()`, a request-builder branch and a reply-reader branch.
No network code is allowed in this file. Test it in `llmtest.cpp`. Or use `tts_provider=custom` and a body template.
Details: [voice.md](voice.md).

## A new setting (ini key)

1. `plugin/config.cpp`: read it in `readKeyValues` and add it to the default template `kLlmIni` (or the voice reader for
   `VoiceCity.voice.ini`).
2. `config/settings.schema.json`: add the key with a title, help, type, default, range, group, `since`, and `tested`
   (`unit` / `game`). This file also drives the launcher's Settings tab.
3. `python -I tools\check-settings.py --markdown`: fails if the schema and the plugin disagree, and regenerates
   [settings.md](settings.md).
4. Use `g_llmCfg.<field>` where it matters; if it needs a unit test, add it to `llmtest.cpp`.

## A new built-in prompt section

Prompt text that is meant to be tuned lives in `plugin/prompts.cpp` (a section id such as `kOnMind`, a one-line description, and the built-in lines). Add the
section there, use it where the prompt is built (`director.cpp` or `mind.cpp`), then regenerate the defaults file and check it:

```powershell
plugin\build\Release\llmtest.exe --write-prompt-defaults config\prompts.defaults.txt
plugin\build\Release\llmtest.exe --check-prompt-defaults config\prompts.defaults.txt
```

The launcher's Prompts tab shows every section found in that file.

## A new feature behind a switch

Features that call the game for the first time ship **off by default**. Keep the decision logic in a pure module (like
`initiative.cpp`) and the game calls in a thin one (like `approach.cpp`); guard every game call with the switch so that with
the switch off the function returns immediately. Add the key (above), a row in [features.md](features.md) saying honestly how
far it has been checked, and tests for the pure part.

## A new tab in the launcher

Add a `tabs/<name>.js` registering itself in `Tabs`, a `pane` in `index.html`, a button in the tab bar, a data function in
`data.js` (pure Node, test it in `launcher/test/lib.test.js`), an IPC handler in `main.js` and its name in the allow-list of
`preload.js`. The page's CSP forbids inline styles: put them in `styles.css`.
