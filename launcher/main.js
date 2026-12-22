'use strict';
// Vice Versa launcher, main process. It keeps the state, runs the PowerShell scripts, watches the ports and
// the game, and pushes a snapshot to the window every poll. The window only draws it and sends clicks back.

const { app, BrowserWindow, ipcMain, dialog, session, shell, clipboard } = require('electron');
const fs = require('fs');
const net = require('net');
const path = require('path');
const { spawn, execFile } = require('child_process');
const cfg = require('./config');
const dataLib = require('./data');
const liveWeb = require('./live-web');
const qr = require('./lib/qr');

// The choices. 'on'/'off' for voice (on = this PC's voice server), a game name, a model card.
const ALLOWED = {
  model: cfg.cards.map((c) => c.id),
  stt: ['on', 'off'],
  tts: ['on', 'off'],
  ttsEngine: ['omni', 'lux'],   // omni: audio.cpp's model on the voice port; lux: LuxTTS on its own port (scripts/luxtts-server.py)
  game: Object.keys(cfg.games),
};

const state = { model: cfg.cards[0].id, stt: 'on', tts: 'on', ttsEngine: 'omni', game: cfg.defaultGame };
let pending = '';        // '' | 'playtest' | 'warmup': what is starting up right now
let warmDone = false;    // the warm-up request has finished
let busy = false;        // an action (a dialog or a kill) is running
let ticking = false;     // a poll is running
let win = null;
let gameState = { running: false };  // refreshed by every snapshot, and before any change to a file the plugin owns
let D = null;            // data.js: what the tabs read and change
let ownerCache = {};     // port -> {pid, kind} while the port is open; cleared when we kill something
const share = liveWeb.createShare(cfg);  // the Live tab's "On my phone" button: off until it is clicked, off again when the launcher quits

// ---------------------------------------------------------------------------
// Reading the inis
// ---------------------------------------------------------------------------
function readText(file) {
  try { return fs.readFileSync(file, 'utf8'); } catch { return ''; }
}

// The first value of a key in an ini file ('' when absent).
function iniValue(file, key) {
  const re = new RegExp('^\\s*' + key + '\\s*=\\s*(.*)$');
  for (const line of readText(file).split(/\r?\n/)) {
    const m = line.match(re);
    if (m) return m[1].trim();
  }
  return '';
}

// The last api_key (32+ hex chars) in the llm ini, or null.
function apiKey() {
  let k = null;
  for (const line of readText(cfg.llmIni).split(/\r?\n/)) {
    const m = line.match(/^\s*api_key\s*=\s*([0-9a-f]{32,})\s*$/);
    if (m) k = m[1];
  }
  return k;
}

// The voice ini as a map; a later key wins.
function voiceIni() {
  const v = {};
  for (const line of readText(cfg.voiceIni).split(/\r?\n/)) {
    const m = line.match(/^\s*([a-z_]+)\s*=\s*(.*)$/);
    if (m) v[m[1]] = m[2].trim();
  }
  return v;
}

// The state the panel opens on: what the inis say.
function initialState() {
  const provider = iniValue(cfg.llmIni, 'provider') || 'llama';
  const where = iniValue(cfg.llmIni, 'base_url');
  let model = provider === 'llama' ? 'local' : provider;
  if (cfg.remote && where && where.replace(/\/+$/, '') === cfg.remote.baseUrl.replace(/\/+$/, '')) model = 'remote';
  state.model = ALLOWED.model.includes(model) ? model : ALLOWED.model[0];
  const v = voiceIni();
  state.stt = v.mic === '0' ? 'off' : 'on';
  state.tts = v.tts === '0' ? 'off' : 'on';
  state.ttsEngine = v.tts_model === 'lux' ? 'lux' : 'omni';
}

// The last lines of ViceVersa.log, for the log box.
function logTail() {
  try {
    const st = fs.statSync(cfg.logFile);
    const len = Math.min(st.size, 16384);
    const buf = Buffer.alloc(len);
    const fd = fs.openSync(cfg.logFile, 'r');
    fs.readSync(fd, buf, 0, len, st.size - len);
    fs.closeSync(fd);
    let lines = buf.toString('utf8').split(/\r?\n/);
    if (len < st.size) lines.shift();              // the first line may start mid-way
    while (lines.length && lines[lines.length - 1] === '') lines.pop();
    return lines.slice(-9).join('\n');
  } catch (err) {
    if (err.code === 'ENOENT') return 'ViceVersa.log: none yet (the mod writes it once the game runs).';
    return 'ViceVersa.log: (can not read it right now)';
  }
}

// ---------------------------------------------------------------------------
// Processes and ports
// ---------------------------------------------------------------------------
function execText(file, args) {
  return new Promise((resolve) => {
    execFile(file, args, { windowsHide: true, timeout: 15000, maxBuffer: 4 * 1024 * 1024 },
      (err, stdout) => resolve(stdout ? String(stdout) : ''));
  });
}

// Run a PowerShell script and resolve with its exit code (the vice-versa.ps1 -NoLaunch call).
function runScript(file, args) {
  return new Promise((resolve) => {
    const child = spawn('powershell.exe',
      ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', file, ...args],
      { windowsHide: true, stdio: 'ignore' });
    child.on('error', () => resolve(1));
    child.on('exit', (code) => resolve(code === null ? 1 : code));
  });
}

// Open a visible PowerShell window on a script and leave it running (the server or game window).
function openScript(file, args = []) {
  const child = spawn('powershell.exe',
    ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', file, ...args],
    { windowsHide: false, stdio: 'ignore' });
  child.on('error', () => {});
  child.unref();
}

// A plain TCP connect, no HTTP request: safe while the game plays.
function portOpen(port, timeoutMs = 700) {
  return new Promise((resolve) => {
    const s = net.connect({ host: '127.0.0.1', port });
    const done = (ok) => { s.destroy(); resolve(ok); };
    s.setTimeout(timeoutMs, () => done(false));
    s.once('connect', () => done(true));
    s.once('error', () => done(false));
  });
}

// Who listens on a port, read once per time the port opens (PowerShell is slow to ask every poll).
async function owner(port) {
  if (!(await portOpen(port))) { delete ownerCache[port]; return null; }
  if (!ownerCache[port]) ownerCache[port] = await lookupOwner(port);
  return ownerCache[port];
}

async function lookupOwner(port) {
  const script = `$c = Get-NetTCPConnection -LocalPort ${port} -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1; ` +
    `if ($c) { $p = Get-CimInstance Win32_Process -Filter "ProcessId=$($c.OwningProcess)" -ErrorAction SilentlyContinue; ` +
    `[pscustomobject]@{ Pid = [int]$c.OwningProcess; Cmd = [string]$p.CommandLine } | ConvertTo-Json -Compress }`;
  const encoded = Buffer.from(script, 'utf16le').toString('base64');
  const out = await execText('powershell.exe', ['-NoProfile', '-EncodedCommand', encoded]);
  let pid = null;
  let cmd = '';
  try {
    const o = JSON.parse(out.trim());
    pid = Number.isInteger(o.Pid) ? o.Pid : null;
    cmd = o.Cmd || '';
  } catch { /* not listening, or no answer */ }
  const voiceExe = path.basename(cfg.voiceServer.exe || '').replace(/\.exe$/i, '');
  const isVoice = /audiocpp/i.test(cmd) || (voiceExe !== '' && cmd.toLowerCase().includes(voiceExe.toLowerCase()));
  const kind = /llama-server/i.test(cmd) ? 'llama-server'
    : /luxtts-server/i.test(cmd) ? 'luxtts'
    : (port === cfg.ports.voice && isVoice) ? 'voice-server' : 'unknown';
  return { pid, kind };
}

// The game's process, or null. The first match in cfg.gameProcesses.
async function gameRun() {
  const out = await execText('tasklist', ['/FO', 'CSV', '/NH']);
  for (const line of out.split(/\r?\n/)) {
    const m = line.match(/^"([^"]+)","(\d+)"/);
    if (m && cfg.gameProcesses.includes(m[1].toLowerCase())) return { pid: Number(m[2]), name: m[1] };
  }
  return null;
}

async function killPid(pid) {
  if (!pid) return;
  await execText('taskkill', ['/F', '/PID', String(pid)]);
  ownerCache = {};
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
// Starts the picked game: a .ps1 launcher runs in its own PowerShell window, anything else (a program, a shortcut) opens as it is.
// Returns false when no game is configured (Play then only starts the servers).
function launchGame() {
  const target = cfg.games[state.game];
  if (!target) return false;
  if (/\.ps1$/i.test(target)) openScript(target);
  else shell.openPath(target);
  return true;
}

function applyArgs(provider) {
  return ['-Provider', provider,
    '-Stt', state.stt === 'off' ? 'off' : 'local',
    '-Tts', state.tts === 'off' ? 'off' : 'local',
    '-TtsEngine', state.ttsEngine === 'lux' ? 'lux' : 'omni',
    '-NoLaunch'];
}

// Voice "on" (either part) starts the voice server unless one already listens. Both parts "off" stops the voice server
// this PC runs on the voice port, so it does not keep the graphics card busy; anything else on that port is left alone.
// The voice servers follow the voice choices. Both directions off: the audio.cpp voice server stops (it keeps the card busy).
// Voice out on the lux engine: LuxTTS runs. Any other choice: a LuxTTS server this launcher started is stopped.
async function startVoice() {
  const voiceOff = state.stt === 'off' && state.tts === 'off';
  if (voiceOff) {
    const v = await owner(cfg.ports.voice);
    if (v && v.kind === 'voice-server') await killPid(v.pid);
  } else if (!(await portOpen(cfg.ports.voice)) && cfg.voiceServer.configured) {
    openScript(cfg.scripts.voice);
  }
  if (state.tts === 'on' && state.ttsEngine === 'lux') {
    if (cfg.luxServer.configured && !(await portOpen(cfg.ports.lux))) openScript(cfg.scripts.lux);
  } else {
    const l = await owner(cfg.ports.lux);
    if (l && l.kind === 'luxtts') await killPid(l.pid);
  }
}

// One throwaway request with a ~1200-token prompt: pays the server's one-time costs before the first NPC line.
// Best effort: if it fails, the game starts anyway.
function startWarmup(key) {
  warmDone = false;
  const content = 'the quick brown fox jumps over the lazy dog near the riverbank while the sun sets '.repeat(60);
  fetch(`http://127.0.0.1:${cfg.ports.llm}/v1/chat/completions`, {
    method: 'POST',
    headers: { Authorization: `Bearer ${key}`, 'Content-Type': 'application/json' },
    body: JSON.stringify({ messages: [{ role: 'user', content }], max_tokens: 2, temperature: 0 }),
    signal: AbortSignal.timeout(cfg.warmupTimeoutMs),
  }).catch(() => {}).finally(() => { warmDone = true; });
}

function ask(message, title, type = 'question') {
  return dialog.showMessageBox(win, { type, title, message, buttons: ['Yes', 'No'], defaultId: 0, cancelId: 1, noLink: true })
    .then((r) => r.response === 0);
}

function say(message, title, type = 'info') {
  return dialog.showMessageBox(win, { type, title, message, buttons: ['OK'], noLink: true });
}

// Local and hosted models differ in one thing: whether a model server on this PC has to start first.
async function play() {
  if (state.tts === 'on' && state.ttsEngine === 'lux' && !cfg.luxServer.configured) {
    await say('The LuxTTS voice is not set up: fill in the "luxtts" part of vice-versa.config.json (python, src), ' +
      'or pick the omni voice. See docs/voice.md, "LuxTTS".', 'Play', 'warning');
    return;
  }
  if (state.model !== 'local') {
    const code = await runScript(cfg.scripts.switch, applyArgs(state.model));
    if (code !== 0) {
      await say(`The model "${state.model}" could not be set: scripts\\vice-versa.ps1 said no (usually a missing key in .env). ` +
        'The game was not started. Run it in a console to see which line it is.', 'Play', 'warning');
      return;
    }
    await startVoice();
    if (await gameRun()) {
      await say('That is set. The game is already running: it applies at its next start.', 'Play');
    } else if (!launchGame()) {
      await say('That is set. No game is configured (the "games" part of vice-versa.config.json): start the game yourself.', 'Play');
    }
    pending = '';
    return;
  }

  if (!cfg.llmServer.configured || !fs.existsSync(cfg.llmServer.exe)) {
    await say('The local model needs a llama-server: set "llm.exe" and "llm.model" in vice-versa.config.json (see docs/language-models.md), ' +
      'or pick a hosted model.', 'Play', 'warning');
    return;
  }
  const ok = await ask(`This stops whatever runs on port ${cfg.ports.llm}, starts the local model server, and then the game once the port is up. Continue?`, 'Play', 'warning');
  if (!ok) return;
  const code = await runScript(cfg.scripts.switch, applyArgs('local'));
  if (code !== 0) {
    await say('The local model could not be set: scripts\\vice-versa.ps1 said no. Run it in a console to see why.', 'Play', 'warning');
    return;
  }
  const o = await owner(cfg.ports.llm);
  if (o) await killPid(o.pid);
  await startVoice();
  openScript(cfg.scripts.llm, cfg.llmServer.args);
  pending = 'playtest';
}

async function stopServer() {
  const o = await owner(cfg.ports.llm);
  const v = await owner(cfg.ports.voice);
  const x = await owner(cfg.ports.lux);
  if (!o && !v && !(x && x.kind === 'luxtts')) return;
  const what = [];
  if (o) what.push(`${cfg.ports.llm} (${o.kind}, PID ${o.pid})`);
  if (v) what.push(`${cfg.ports.voice} (voice server, PID ${v.pid})`);
  if (x && x.kind === 'luxtts') what.push(`${cfg.ports.lux} (LuxTTS, PID ${x.pid})`);
  const ok = await ask(`Stop ${what.join(' and ')}?`, 'Stop server', 'warning');
  if (!ok) return;
  if (o) await killPid(o.pid);
  if (v) await killPid(v.pid);
  if (x && x.kind === 'luxtts') await killPid(x.pid);
  pending = '';
}

async function stopGame() {
  const g = await gameRun();
  if (!g) return;
  await killPid(g.pid);
}

// ---------------------------------------------------------------------------
// Snapshot: what the window shows, built here so the window stays dumb
// ---------------------------------------------------------------------------
function message() {
  const card = cfg.cards.find((c) => c.id === state.model);
  let msg;
  if (cfg.configProblem) msg = cfg.configProblem + '. ';
  else msg = '';
  if (pending === 'playtest') msg += `Starting the model server on ${cfg.ports.llm}...`;
  else if (pending === 'warmup') msg += 'Warming up the model, then the game starts...';
  else if (state.model === 'local') msg += cfg.llmServer.configured ? 'Local: Play starts the model server, then the game.' : 'Local: no llama-server set up yet (llm.exe and llm.model in vice-versa.config.json).';
  else if (state.model === 'remote') msg += `${card.title}: nothing runs here; the game talks to ${cfg.remote.baseUrl}.`;
  else msg += `${card.title} needs no local server: Play goes straight to the game.`;
  if (state.stt === 'off' && state.tts === 'off') msg += ' Voice off.';
  else if (cfg.voiceServer.configured) msg += ` Voice server on ${cfg.ports.voice}.`;
  else msg += ' No voice server set up (the "voice" part of vice-versa.config.json): the mod still works without speech.';
  if (state.tts === 'on' && state.ttsEngine === 'lux') msg += ` Voice out: LuxTTS on ${cfg.ports.lux}.`;
  if (!cfg.defaultGame) msg += ' No game set: start it yourself.';
  return msg;
}

async function snapshot() {
  const llm = await owner(cfg.ports.llm);
  const voice = await owner(cfg.ports.voice);
  const lux = await owner(cfg.ports.lux);
  const game = await gameRun();
  gameState.running = !!game;
  const voiceOff = state.stt === 'off' && state.tts === 'off';
  return {
    model: state.model,
    stt: state.stt,
    tts: state.tts,
    ttsEngine: state.ttsEngine,
    game: state.game,
    cards: cfg.cards,
    games: Object.keys(cfg.games),
    busy,
    message: message(),
    status: {
      port: llm
        ? { on: true, text: `${cfg.ports.llm}: ${llm.kind}` }
        : { on: false, text: `${cfg.ports.llm}: free` },
      voice: state.tts === 'on' && state.ttsEngine === 'lux'
        ? (lux && lux.kind === 'luxtts'
          ? { on: true, text: `${cfg.ports.lux}: LuxTTS` }
          : { on: false, text: `${cfg.ports.lux}: LuxTTS not running` })
        : voice
          ? { on: true, text: `${cfg.ports.voice}: voice server` }
          : { on: false, text: voiceOff ? `${cfg.ports.voice}: voice off` : `${cfg.ports.voice}: free` },
      game: game
        ? { on: true, text: `game: running (PID ${game.pid})` }
        : { on: false, text: 'game: not running' },
    },
    log: logTail(),
  };
}

function push() {
  if (!win || win.isDestroyed()) return;
  snapshot().then((s) => { if (win && !win.isDestroyed()) win.webContents.send('state', s); }).catch(() => {});
}

// Poll: the pending steps (warm-up, then the game) and the snapshot.
async function tick() {
  if (ticking) return;
  ticking = true;
  try {
    if (pending === 'playtest' && await portOpen(cfg.ports.llm)) {
      const key = apiKey();
      if (key) {
        startWarmup(key);
        pending = 'warmup';
      } else {
        pending = '';
        launchGame();
      }
    } else if (pending === 'warmup') {
      if (warmDone) {
        pending = '';
        launchGame();
      }
    }
    push();
  } finally {
    ticking = false;
  }
}

// ---------------------------------------------------------------------------
// IPC and window
// ---------------------------------------------------------------------------
ipcMain.handle('snapshot', () => snapshot());

// The tabs. Each call returns plain data; a refused change comes back as { ok: false, error } and never throws into the page.
async function refreshGame() { gameState.running = !!(await gameRun()); }
const guarded = (fn) => async (_event, ...args) => {
  try { return await fn(...args); } catch (err) { return { ok: false, error: err.message }; }
};
ipcMain.handle('tab:settings', guarded(() => D.settings()));
ipcMain.handle('tab:saveSettings', guarded((changes) => ({ ok: true, ...D.saveSettings(changes || {}), view: D.settings() })));
ipcMain.handle('tab:live', guarded(() => D.live()));
ipcMain.handle('tab:pass', guarded((session, id) => D.pass(session, id)));
ipcMain.handle('tab:memory', guarded(async () => { await refreshGame(); return D.memory(); }));
ipcMain.handle('tab:memoryOp', guarded(async (op) => { await refreshGame(); const r = D.memoryOp(op || {}); return { ...r, memory: D.memory() }; }));
ipcMain.handle('tab:prompts', guarded(() => D.prompts()));
ipcMain.handle('tab:savePrompts', guarded((edited) => ({ ...D.savePrompts(edited || {}), view: D.prompts() })));
ipcMain.handle('tab:personas', guarded(() => D.personas()));
ipcMain.handle('tab:savePersonas', guarded((changes) => ({ ...D.savePersonas(changes || {}), view: D.personas() })));
ipcMain.handle('tab:openFolder', guarded(() => { shell.showItemInFolder(cfg.llmIni); return { ok: true }; }));
// The Live tab on a phone (live-web.js): its state, on/off, and its link copied here (the page itself is refused the clipboard,
// and copies nothing but this link). Once it is on the tailnet the state carries the link as a QR code too (`qr`: rows of
// '1' dark, '0' light); not before, as a phone cannot open this PC's 127.0.0.1.
function phoneView(v) {
  const code = v.on && v.tailnet && v.url.startsWith('https://') ? qr.encode(v.url) : null;
  return code ? { ...v, qr: code.rows } : v;
}
ipcMain.handle('tab:phone', guarded(() => phoneView(share.view())));
ipcMain.handle('tab:phoneSet', guarded(async (on) => phoneView(await share.set(on === true))));
ipcMain.handle('tab:phoneCopy', guarded(() => {
  const { url } = share.view();
  if (url) clipboard.writeText(url);
  return { ok: !!url };
}));

ipcMain.handle('set', (_event, key, value) => {
  if (!ALLOWED[key] || !ALLOWED[key].includes(value)) return snapshot();
  state[key] = value;
  return snapshot();
});

ipcMain.handle('act', async (_event, name) => {
  if (busy) return;
  busy = true;
  try {
    if (name === 'play') await play();
    else if (name === 'stopServer') await stopServer();
    else if (name === 'stopGame') await stopGame();
  } catch (err) {
    await say(`Something went wrong: ${err.message}`, 'Vice Versa', 'error');
  } finally {
    busy = false;
    push();
  }
});

function createWindow() {
  win = new BrowserWindow({
    width: 1240,
    height: 800,
    minWidth: 980,
    minHeight: 640,
    autoHideMenuBar: true,
    backgroundColor: '#0d0221',
    title: 'Vice Versa',
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,  // the page has no Node; preload.js only bridges the named calls
      offscreen: !!process.env.VICEVERSA_LAUNCHER_SHOTS,  // pictures for the smoke test: drawn without a visible window
    },
  });
  // The page never leaves index.html and opens no window: whatever tries (a model's answer shown in the Live tab, a log line)
  // goes nowhere, so the preload's bridge is only ever offered to this page.
  win.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  win.webContents.on('will-navigate', (event) => event.preventDefault());
  win.loadFile(path.join(__dirname, 'index.html'));
  win.on('closed', () => { win = null; });
}

// Pictures of the tabs (the smoke test): a hidden or covered window cannot be captured with the GPU on, so draw in software then.
if (process.env.VICEVERSA_LAUNCHER_SHOTS) app.disableHardwareAcceleration();

// One launcher at a time: a second start brings the open one forward.
if (!app.requestSingleInstanceLock()) {
  app.quit();
} else {
  app.on('second-instance', () => {
    if (win) {
      if (win.isMinimized()) win.restore();
      win.focus();
    }
  });
  app.on('window-all-closed', () => app.quit());
  // The phone page lives in this process: it ends with it, and its tailnet entry is taken off so it does not point at nothing.
  app.on('will-quit', () => share.stopNow());

  app.whenReady().then(() => {
    // The page asks for nothing (no microphone, notifications or clipboard): any request is refused.
    session.defaultSession.setPermissionRequestHandler((_contents, _permission, callback) => callback(false));
    D = dataLib.create(cfg, () => gameState.running);
    initialState();
    createWindow();
    setInterval(() => { tick().catch(() => {}); }, cfg.pollMs);
    tick().catch(() => {});

    // Smoke test: VICEVERSA_LAUNCHER_SMOKE=<file> loads the window, opens every tab, writes what it saw (and any error the page logged) to that
    // file, and quits. With VICEVERSA_LAUNCHER_SHOTS=<folder> it also saves a picture of each tab there. (A GUI-subsystem Electron build has
    // no console, so the result goes to a file.) VICEVERSA_MODS points it at a fixture folder, so the real one is never read or changed.
    const smokeFile = process.env.VICEVERSA_LAUNCHER_SMOKE;
    if (smokeFile) {
      const errors = [];
      win.webContents.on('console-message', (_e, level, message, line, source) => { if (level >= 2) errors.push(`${path.basename(source)}:${line} ${message}`); });
      const finish = (text) => { fs.writeFileSync(smokeFile, text); app.quit(); };
      win.webContents.once('did-fail-load', (_e, code, desc) => finish(`load failed: ${code} ${desc}`));
      win.webContents.once('did-finish-load', async () => {
        try {
          const shots = process.env.VICEVERSA_LAUNCHER_SHOTS;
          if (shots) fs.mkdirSync(shots, { recursive: true });
          const seen = {};
          const pause = (ms) => new Promise((r) => setTimeout(r, ms));
          await pause(1200);
          for (const tab of ['play', 'live', 'memory', 'settings', 'personas', 'prompts']) {
            await win.webContents.executeJavaScript(`showTab(${JSON.stringify(tab)})`);
            await pause(1000);
            if (tab === 'memory') {
              await win.webContents.executeJavaScript("(document.querySelector('#memList .npc')||{click(){}}).click()");
              await win.webContents.executeJavaScript("([...document.querySelectorAll('#memDetail button')].find((b) => b.textContent === 'Edit persona')||{click(){}}).click()");
            }
            if (tab === 'personas') await win.webContents.executeJavaScript("(document.querySelector('#peList textarea')||{}).value += ' (edited)'; (document.querySelector('#peList textarea')||{dispatchEvent(){}}).dispatchEvent(new Event('input'))");
            if (tab === 'settings') await win.webContents.executeJavaScript("document.getElementById('presetWorld').click()");
            await pause(400);
            seen[tab] = await win.webContents.executeJavaScript(`document.querySelector('#pane-${tab}').innerText.length`);
            if (shots) fs.writeFileSync(path.join(shots, `tab-${tab}.png`), (await win.webContents.capturePage()).toPNG());
          }
          await win.webContents.executeJavaScript("Tabs.memory.setView('places'); showTab('memory')");
          await pause(1000);
          seen['memory-places'] = await win.webContents.executeJavaScript("document.querySelector('#memPlaces').innerText.length");
          if (shots) fs.writeFileSync(path.join(shots, 'tab-memory-places.png'), (await win.webContents.capturePage()).toPNG());
          await win.webContents.executeJavaScript("Tabs.memory.setView('people')");
          const s = await snapshot();
          finish('smoke ok ' + JSON.stringify({ model: s.model, game: s.game, status: s.status, textLengths: seen, errors }));
        } catch (err) {
          finish('smoke error ' + err.message + ' ' + JSON.stringify(errors));
        }
      });
    }
  });
}
