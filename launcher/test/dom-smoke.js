'use strict';
// Smoke test without Electron: loads index.html and the page's scripts in jsdom, feeds them the real snapshot of main.js and the real
// data layer, opens every tab against the fixture mods folder, and fails on any script error or empty tab.
//
//   cd launcher && npm install --no-save jsdom && node test/dom-smoke.js
//
// (jsdom is not a dependency of the launcher: it is only needed for this check. The Electron smoke test in docs/launcher.md covers the
// real window, offscreen drawing and screenshots.) Nothing is written to the fixture: it is copied to a temp folder first.
const fs = require('fs');
const os = require('os');
const path = require('path');
const vm = require('vm');
const Module = require('module');

const L = path.resolve(__dirname, '..');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vv-dom-'));
fs.cpSync(path.join(__dirname, 'fixtures', 'mods'), path.join(tmp, 'mods'), { recursive: true });
process.env.VICEVERSA_MODS = path.join(tmp, 'mods');
if (!process.env.VICEVERSA_CONFIG) process.env.VICEVERSA_CONFIG = path.join(tmp, 'no-config.json');

let JSDOM;
try { ({ JSDOM } = require('jsdom')); } catch { console.error('jsdom is missing: npm install --no-save jsdom'); process.exit(2); }

// main.js needs Electron: give it a stand-in that only records the IPC handlers.
const handlers = {};
const electron = {
  app: { requestSingleInstanceLock: () => true, on() {}, whenReady: () => new Promise(() => {}), quit() {}, disableHardwareAcceleration() {} },
  BrowserWindow: function BrowserWindow() {}, dialog: {}, shell: { openPath: () => '' },
  ipcMain: { handle: (name, fn) => { handlers[name] = fn; } },
};
const load = Module._load;
Module._load = function (request, ...rest) { return request === 'electron' ? electron : load.call(this, request, ...rest); };
require(path.join(L, 'main.js'));
Module._load = load;

(async () => {
  const cfg = require(path.join(L, 'config'));
  const D = require(path.join(L, 'data')).create(cfg, () => false);
  const html = fs.readFileSync(path.join(L, 'index.html'), 'utf8').replace(/<script src="[^"]+"><\/script>/g, '');
  const dom = new JSDOM(html, { runScripts: 'outside-only', pretendToBeVisual: true });
  const w = dom.window;
  const errors = [];
  w.addEventListener('error', (e) => errors.push(e.message));
  const calls = {
    settings: () => D.settings(), saveSettings: (c) => ({ ok: true, ...D.saveSettings(c || {}), view: D.settings() }), live: () => D.live(), memory: () => D.memory(),
    memoryOp: (op) => ({ ...D.memoryOp(op || {}), memory: D.memory() }), prompts: () => D.prompts(), savePrompts: (e) => ({ ...D.savePrompts(e || {}), view: D.prompts() }),
    personas: () => D.personas(), savePersonas: (c) => ({ ...D.savePersonas(c || {}), view: D.personas() }), openFolder: () => ({ ok: true }),
    // The phone page is never started here (it would listen on a port and ask Tailscale): its button is drawn off.
    phone: () => ({ ok: true, on: false, url: '', tailnet: false, note: '' }), phoneSet: () => ({ ok: false, error: 'not in the smoke test' }), phoneCopy: () => ({ ok: false }),
  };
  w.launcher = {
    snapshot: () => handlers.snapshot(),
    set: (key, value) => handlers.set(null, key, value),
    act: (name) => Promise.resolve(name),
    onState() {},
    tab: async (name, ...args) => { try { return await calls[name](...args); } catch (err) { return { ok: false, error: err.message }; } },
  };
  const context = dom.getInternalVMContext();
  const run = (code, filename) => new vm.Script(code, { filename }).runInContext(context);
  for (const f of ['ui.js', 'renderer.js', 'tabs/live.js', 'tabs/memory.js', 'tabs/settings.js', 'tabs/personas.js', 'tabs/prompts.js', 'boot.js']) {
    try { run(fs.readFileSync(path.join(L, f), 'utf8'), f); } catch (err) { errors.push(`${f}: ${err.message}`); }
  }
  const pause = (ms) => new Promise((r) => setTimeout(r, ms));
  const d = w.document;
  // The first snapshot looks up the port owners and the game process, which can take seconds: wait for the cards it draws.
  for (let waited = 0; waited < 15000 && !d.querySelector('.card'); waited += 250) await pause(250);
  await pause(500);
  const lengths = {};
  lengths.cards = d.querySelectorAll('.card').length;
  for (const tab of ['play', 'live', 'memory', 'settings', 'personas', 'prompts']) {
    run(`showTab(${JSON.stringify(tab)})`, 'smoke');
    await pause(800);
    lengths[tab] = d.querySelector(`#pane-${tab}`).textContent.replace(/\s+/g, ' ').trim().length;
  }
  run("Tabs.memory.setView('places')", 'smoke');
  await pause(500);
  lengths.places = d.querySelector('#memPlaces').textContent.replace(/\s+/g, ' ').trim().length;
  d.querySelectorAll('.card')[1].click();   // a model card changes the selection
  await pause(2500);
  const picked = [...d.querySelectorAll('.card.on')].map((e) => e.dataset.model);

  const phone = (d.querySelector('#livePhone button') || {}).textContent;   // the Live tab's "On my phone" button, drawn off

  const empty = Object.entries(lengths).filter(([, n]) => !n).map(([k]) => k);
  const ok = !errors.length && !empty.length && picked.length === 1 && picked[0] !== 'local' && phone === 'On my phone';
  console.log(ok ? 'dom smoke ok' : 'dom smoke FAILED', JSON.stringify({ lengths, picked, phone, errors, empty }));
  fs.rmSync(tmp, { recursive: true, force: true });
  process.exit(ok ? 0 : 1);
})();
