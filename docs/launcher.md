# The launcher

An Electron control panel for the mod, in [`launcher/`](../launcher), styled after a Vice City sunset. It is optional: every
thing it does can be done by editing the ini files and running the scripts. It reads and writes the same files the plugin
does, and refuses to change memory while the game runs.

```powershell
cd launcher
npm install      # once: downloads Electron
npm start
```

Node.js 20+ (22 recommended) is required. Electron is pinned to 36 in `package.json`.

## Your setup file: `voice-city.config.json`

Nothing in the launcher is specific to one PC. What is specific to yours goes in `voice-city.config.json` in the repository
root (ignored by git; override the location with the `VOICECITY_CONFIG` environment variable; if you run the launcher from a
copy elsewhere, `VOICECITY_ROOT` names the repository folder). Copy
[`voice-city.config.example.json`](../voice-city.config.example.json), and keep only the parts you use:

| Key | Meaning | Default |
|---|---|---|
| `modsDir` | the mods folder | `VOICECITY_MODS`, else the first existing of `%LOCALAPPDATA%\larp\mods`, `\victory\mods`, `\darner\mods` |
| `games` | `{ "name": "path" }`: what **Play** starts: a `.ps1` launcher script (run in its own PowerShell window), or any program or shortcut | none: Play only prepares the servers |
| `defaultGame` | the name pre-selected | the first one |
| `gameProcesses` | process names that count as "the game is running" | `["game_scarlett_master.exe"]` |
| `cards` | which model cards show on the Play tab, in order: `local`, `deepseek`, `openai`, `openrouter`, `claude`, `groq`, `mistral`, `remote` | `local`, `deepseek`, and `remote` when defined |
| `remote` | `{ label, baseUrl, model, reasoning }`: a model server on another machine; adds the `remote` card | none |
| `llm` | `{ exe, model, port, args }`: the local llama-server ([language-models.md](language-models.md)) | port 8089 |
| `voice` | `{ exe, port, backend, keyEnv, models }`: the local voice server ([voice.md](voice.md)) | port 8090 |

Hosted providers read their key from `.env` (see `.env.example`).

## The tabs

- **Play**: pick who answers the NPCs, voice in and out (STT, TTS) and the game, then **Play**. For the local card it asks,
  stops whatever is on the model port, starts the model server, warms it up with one request, and starts the game once the
  port is up. For a hosted or remote card it writes `VoiceCity.llm.ini` through `scripts\voice-city.ps1` and starts the game
  directly. With voice in or out **on**, Play starts the voice server if none is listening; with both **off**, it stops the
  voice server of this PC (so it does not take the graphics card from the game). **voice engine** picks the voice out: **omni** (audio.cpp) or **LuxTTS** (its own server, see [voice.md](voice.md#luxtts-a-second-voice-out-chosen-in-the-launcher)). **Stop server** and **Stop game** do what they say. The header shows three lights: model port, voice port (LuxTTS's port when that engine is on), game.
- **Live**: the conversation log as a chat. It follows new lines as they are written. Each scene shows:
  - the context, what the NPC remembered, and what it was heard saying before you spoke (a line the mod has no name for shows
    as `#hex`; its words, quoted, when they are certain);
  - its words in a conversation of the game's own (a mission's), as the game's subtitles showed them (ViceHook 0.27), or,
    when they were not caught, only that it was in one just before;
  - the acts the model may choose;
  - each turn: what you said, what it said, the mood, the act the model chose and whether the game did it (✓) or refused it
    (✗, with why), the `face` line the model chose, the lines that moved its face and arms, the two replies the menu offered
    next, latency and failures.

  Click an NPC's line (or its **raw ↗**) for the whole pass behind it: every message the model was sent (system prompt,
  scene, turns), the request's other fields, what the model wrote, and the response as it came, late answers included. This
  needs `conversation_log=1`: the plugin writes each pass to `VoiceCity.passes.jsonl`, moved to `VoiceCity.passes.old.jsonl`
  past 32 MB.

  **On your phone**: the **On my phone** button, top right, shows this tab in a page of its own, made for a phone (below).
- **Memory**, in two views kept apart on purpose:
  - **People**: who remembers you: one record per NPC (persona, notes, mood, times met) and the notes about story characters.
    Edit a record's persona, delete a note, forget an NPC.
  - **Places**: what happened *where*: street rumours (grouped by street; marked still-told or too old; with how far they reach
    if gossip is on) and the spots where people were seen. Gossip is **place-based**: a rumour is tied to a street and a
    position and spreads by distance and age to whoever you meet near it; only `char:` notes are tied to a person.
  - Deleting is refused while the game runs (it would overwrite the plugin's own file).
- **Settings**: every ini key with a title, help, range, switches for the on/off features, "needs X" badges, and presets (Safe,
  Memory, The whole world). Saves into `VoiceCity.llm.ini` keeping its comments, with a `.settings.bak` backup. Keys the Play
  tab owns (provider, model, key...) are read-only here. The same schema generates [settings.md](settings.md).
- **Personas**: one persona per voice (`VoiceCity.personas.txt`) with what was measured of the voice (sex, age, trades, lines)
  from `VoiceCity.voiceprofiles.jsonl` when you have it. Voices without a persona get an invented one at runtime; they are
  listed too so you can write one. The first copy of the file is kept as `VoiceCity.personas.txt.before-launcher`.
- **Prompts**: shows at the top, read only, **the main prompt**: the system prompt as the plugin last sent it
  (`VoiceCity.prompt.txt`, written when it changes). Below that, it edits `VoiceCity.prompts.txt`: talk styles, on-mind
  lines, traits, **names** (male/female), **trades** with age ranges, house rules (your own standing instructions to the
  model), opening rules, fallback lines. A section with at least one line replaces the built-in one
  ([`config/prompts.defaults.txt`](../config/prompts.defaults.txt) shows them all). Applies at the next game start, or after
  Insert.

## The Live tab on your phone

To follow your conversations from your phone while you play, click **On my phone** at the top right of the Live tab.

The launcher then runs a small web server (`launcher/live-web.js`, Node, no packages) that shows the Live tab, chat and raw
passes alike, in a page made for a phone. The server listens on this PC only (`127.0.0.1:8094`). When
[Tailscale](https://tailscale.com) is installed, the launcher also puts the page on your tailnet with `tailscale serve`, over
HTTPS (your tailnet needs HTTPS certificates turned on). It shows the address as a QR code for the phone's camera, and in
place of the button: `https://<this PC>.<your tailnet>.ts.net:8444/`, with **QR code** (to show it again) and **Copy link**
beside it. The phone needs Tailscale on. Only your own devices reach that address: the launcher never uses
`tailscale funnel`, which would put your conversations on the internet.

Without Tailscale, or when `tailscale serve` fails, the page still runs, on this PC only (`http://127.0.0.1:8094/`): the
address is marked **this PC only**, and hovering it says why. **Stop** ends the page and takes it off the tailnet; so does
closing the launcher. The page is off each time the launcher starts.

Other ports go in `voice-city.config.json`: `"liveWeb": { "port": 8094, "tailnetPort": 8444 }` (on this PC, on the tailnet).

**Without the launcher**, run in a PowerShell window:

```powershell
scripts\start-live-web.ps1            # Ctrl+C stops it
```

It does the same and prints the address. Do not run it while the launcher's page is on: both use port 8094.

- `-Port` / `-HttpsPort`: other ports (8094 on this PC, 8444 on the tailnet).
- `-NoTailscale`: this PC only (`http://127.0.0.1:8094/`).
- `-Stop`: removes the tailnet entry. It stays otherwise, and the phone gets an error page while the server is not running.

The page is read only. The server answers GET requests for its own few files and the log, never a path from the URL, and
leaves the paths of this PC's files out of its answers. It refuses a request that does not name this PC as `localhost` or by
its tailnet name, so a web page open in a browser here cannot read the log through a name of its own (DNS rebinding).

## Changing the launcher

| File | What |
|---|---|
| `config.js` | every path, port, script name and the config file; **start here** |
| `main.js` | behaviour: Play, Stop, status text, snapshot, IPC handlers (`tab:*`) |
| `data.js` | what the tabs read and change (settings, live, memory, prompts, personas); plain Node, tested |
| `lib/` | `ini.js` (comment-keeping ini editor), `schema.js`, `conv.js`, `memory.js`, `prompts.js`, `personas.js`, `qr.js` (a QR code encoder for the phone page's link) |
| `index.html`, `styles.css`, `ui.js`, `renderer.js`, `tabs/*.js`, `boot.js` | the page; it only draws what `main` sends |
| `preload.js` | the calls the page may make (an allow-list) |
| `live-web.js`, `web/` | the Live tab on a phone: a read-only web server over `data.js` and its tailnet entry (`createShare`, run by `main.js` for the **On my phone** button), the page, and its bridge (`web/phone.js`) that fetches where the launcher asks Electron |

The page's Content-Security-Policy is `default-src 'self'; style-src 'self'`: no inline styles, no `<style>`.

The page shows text the launcher did not write (a model's answers, log lines), so it is kept on a short leash: it runs
sandboxed with context isolation and no Node, cannot navigate away from `index.html` or open a window, is refused every
permission (microphone, notifications), and builds its DOM with `textContent` (never `innerHTML`). What it may ask of the
main process is the allow-list in `preload.js`, and every change it asks for is checked in `data.js` (a setting against
its schema, a voice id, a pass id).

A new ini key appears in **Settings** once it is in [`config/settings.schema.json`](../config/settings.schema.json);
`python -I tools\check-settings.py --markdown` checks the schema against `plugin/config.cpp` and regenerates
[settings.md](settings.md).

## Tests

```powershell
node --test launcher/test/lib.test.js          # data layer, config reading: no Electron
```

A second check needs no Electron: it loads the page in jsdom, feeds it the real snapshot and data layer, opens every tab against the
fixture and fails on any script error or empty tab:

```powershell
cd launcher; npm install --no-save jsdom; node test/dom-smoke.js      # dom smoke ok ...
```

It waits for the first snapshot to draw the model cards (up to 15 s: finding who holds the ports and whether the game runs
takes about 3 s on some PCs).

The **Electron smoke test** loads the real window against a fake mods folder, opens every tab, collects console errors and optionally
saves a picture per tab. [`launcher/test/fixtures/mods/`](../launcher/test/fixtures/mods) holds invented data for it:

```powershell
copy-item -Recurse launcher\test\fixtures\mods $env:TEMP\vv-mods
$env:VOICECITY_MODS = "$env:TEMP\vv-mods"
$env:VOICECITY_LAUNCHER_SMOKE = "$env:TEMP\smoke.txt"
$env:VOICECITY_LAUNCHER_SHOTS = "$env:TEMP\shots"        # optional: one PNG per tab, drawn offscreen
launcher\node_modules\electron\dist\electron.exe launcher
Get-Content $env:TEMP\smoke.txt                          # should read: smoke ok ... "errors":[]
```

If another launcher is open, add `--user-data-dir=<a new folder>` (one launcher at a time holds the single-instance lock). Some
sandboxed shells need `--no-sandbox`.
