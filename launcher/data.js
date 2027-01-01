'use strict';
// What the tabs read and change, as plain functions over the files in the mods folder (paths come from config.js, so a test can point them
// at a temporary folder). Nothing here knows about Electron.
//
// Rules: the ini may be edited any time (the plugin reads it when the game starts or after a reload). The roster and the chronicle belong to
// the plugin while the game runs, so they are changed only when `gameRunning()` says it is not. Everything is written to a temporary file and
// moved into place.

const fs = require('fs');
const path = require('path');
const iniLib = require('./lib/ini');
const schemaLib = require('./lib/schema');
const conv = require('./lib/conv');
const mem = require('./lib/memory');
const promptsLib = require('./lib/prompts');
const personaLib = require('./lib/personas');

function readText(file) {
  try { return fs.readFileSync(file, 'utf8'); } catch { return ''; }
}

// The end of a file: its last `maxBytes`, from the first whole line in them (the whole file when it is smaller); '' when it
// cannot be read. Only that much is read, however large the file has grown.
function readTail(file, maxBytes) {
  let fd;
  try {
    fd = fs.openSync(file, 'r');
    const size = fs.fstatSync(fd).size;
    const start = Math.max(0, size - maxBytes);
    const buf = Buffer.alloc(size - start);
    const text = buf.toString('utf8', 0, fs.readSync(fd, buf, 0, buf.length, start));
    if (start === 0) return text;
    const cut = text.indexOf('\n');  // the first line may begin before `start`, or inside a letter: it is dropped
    return cut < 0 ? '' : text.slice(cut + 1);
  } catch {
    return '';
  } finally {
    if (fd !== undefined) try { fs.closeSync(fd); } catch { /* already gone */ }
  }
}

function writeAtomic(file, text) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const tmp = `${file}.launcher.tmp`;
  fs.writeFileSync(tmp, text, 'utf8');
  fs.renameSync(tmp, file);
}

function create(cfg, gameRunning) {
  const schema = schemaLib.load(cfg.schemaFile);
  let backedUp = false;
  let cache = { key: '', value: null };  // the last reading of the conversation log

  // ---- settings --------------------------------------------------------------------------------------------------------------
  function settings() {
    const text = readText(cfg.llmIni);
    return { exists: fs.existsSync(cfg.llmIni), file: cfg.llmIni, ...schemaLib.view(schema, iniLib.parse(text)) };
  }

  // `changes`: { key: value } from the page. Unknown or managed keys are refused; the rest are written. Returns what was written.
  function saveSettings(changes) {
    const text = readText(cfg.llmIni);
    const write = {};
    for (const [key, value] of Object.entries(changes)) {
      const s = schemaLib.find(schema, key);
      if (!s) throw new Error(`${key} is not a Voice City setting`);
      write[key] = schemaLib.toText(s, value);
    }
    if (!Object.keys(write).length) return { written: {} };
    if (!backedUp && fs.existsSync(cfg.llmIni)) {
      try { fs.copyFileSync(cfg.llmIni, `${cfg.llmIni}.settings.bak`); } catch { /* best effort */ }
      backedUp = true;
    }
    writeAtomic(cfg.llmIni, iniLib.update(text, write));
    return { written: write };
  }

  // ---- the conversation log ----------------------------------------------------------------------------------------------------
  function live(maxScenes = 40) {
    let st;
    try { st = fs.statSync(cfg.conversations); } catch { return { exists: false, file: cfg.conversations, scenes: [], stats: conv.stats([]), recent: [], sessions: [] }; }
    if (cache.key === `${st.mtimeMs}:${st.size}:${maxScenes}`) return cache.value;  // nothing was written since the last look
    const text = readTail(cfg.conversations, 3 * 1024 * 1024);  // the last scenes: the file itself only grows
    const events = conv.parseEvents(text);
    const g = conv.group(events);
    const scenes = g.scenes.slice(-maxScenes).map(conv.summarize);
    const value = {
      exists: true, file: cfg.conversations, mtime: st.mtimeMs, size: st.size, scenes, stats: conv.stats(g.scenes),
      recent: g.loose.filter((e) => e.event !== 'session').slice(-30), sessions: g.sessions.slice(-8),
    };
    cache = { key: `${st.mtimeMs}:${st.size}:${maxScenes}`, value };
    return value;
  }

  // One pass of the model (VoiceCity.passes.jsonl, or the .old one it was set aside as), for the Live tab's raw view.
  function pass(session, id) {
    if (typeof session !== 'string' || !/^[0-9-]{6,20}$/.test(session) || !Number.isInteger(Number(id)) || Number(id) <= 0) {
      throw new Error('no such pass');
    }
    for (const file of cfg.passes) {
      const found = conv.findPass(readText(file), session, Number(id));
      if (found) return { ok: true, file, pass: conv.describePass(found) };
    }
    return { ok: false, error: 'This turn\'s pass is not in VoiceCity.passes.jsonl (a plugin older than the pass log, or the file was cleared).' };
  }

  // ---- memory --------------------------------------------------------------------------------------------------------------------
  function memory() {
    const roster = mem.parseRoster(readText(cfg.roster));
    const now = Math.floor(Date.now() / 1000);
    const ini = iniLib.parse(readText(cfg.llmIni));
    const num = (k, d) => { const n = parseInt(ini[k], 10); return Number.isFinite(n) ? n : d; };
    return {
      locked: !!gameRunning(), now,
      // What decides whether a rumour is still told, and how far it travels (the plugin's own defaults when the ini says nothing).
      windowMinutes: num('memory_minutes', 10), gossip: { on: num('gossip', 0) !== 0, radius: num('gossip_radius', 400) },
      rosterFile: cfg.roster, rosterExists: fs.existsSync(cfg.roster),
      records: roster.records.map((r) => mem.describeRecord(r, now)).sort((a, b) => (b.seen || 0) - (a.seen || 0)),
      spots: roster.spots.map((s, index) => ({ index, x: s.x, y: s.y, hour: s.h, street: s.street || '', place: s.place || '', at: s.at || 0 })),
      chronicleFile: cfg.chronicle, chronicle: mem.parseChronicle(readText(cfg.chronicle)).map((l, i) => ({ ...l, index: i })),
    };
  }

  function memoryOp(op) {
    if (gameRunning()) throw new Error('The game is running: it owns these files. Close it first.');
    if (['chronicleDelete', 'chronicleClear', 'chronicleClearStreet', 'chronicleClearCharacter'].includes(op.type)) {
      let lines = mem.parseChronicle(readText(cfg.chronicle));
      const isChar = (l) => l.kind.startsWith('char:');  // a story character's note; everything else is a street rumour
      if (op.type === 'chronicleClear') lines = [];
      else if (op.type === 'chronicleClearStreet') lines = lines.filter(isChar);
      else if (op.type === 'chronicleClearCharacter') lines = lines.filter((l) => l.kind !== `char:${op.name}`);
      else lines = lines.filter((_, i) => i !== op.index);
      writeAtomic(cfg.chronicle, mem.serializeChronicle(lines));
      return { ok: true };
    }
    const data = mem.parseRoster(readText(cfg.roster));
    let did = false;
    switch (op.type) {
      case 'deleteRecord': did = mem.deleteRecord(data, op.id); break;
      case 'setPersona': did = mem.setPersona(data, op.id, op.persona); break;
      case 'deleteNote': did = mem.deleteNote(data, op.id, op.index); break;
      case 'deleteSpot': did = mem.deleteSpot(data, op.index); break;
      case 'clearSpots': did = data.spots.length > 0; data.spots = []; break;
      case 'clearRoster': did = data.records.length > 0; data.records = []; break;
      default: throw new Error(`unknown operation ${op.type}`);
    }
    if (!did) return { ok: false };
    writeAtomic(cfg.roster, mem.serializeRoster(data));
    return { ok: true };
  }

  // ---- prompts ---------------------------------------------------------------------------------------------------------------------
  function prompts() {
    const defaults = promptsLib.parse(readText(cfg.promptDefaults));
    const mine = fs.existsSync(cfg.promptsFile) ? promptsLib.parse(readText(cfg.promptsFile)) : null;
    let systemPrompt = null;
    try {
      const st = fs.statSync(cfg.systemPrompt);
      systemPrompt = { file: cfg.systemPrompt, text: readText(cfg.systemPrompt), mtime: st.mtimeMs };
    } catch { /* not written yet: the plugin writes it with its first request to the model */ }
    return {
      file: cfg.promptsFile, exists: !!mine, order: defaults.order, systemPrompt,
      sections: defaults.order.map((name) => ({
        name, comment: defaults.comments[name] || '', defaults: defaults.sections[name],
        lines: mine && mine.sections[name] && mine.sections[name].length ? mine.sections[name] : defaults.sections[name],
        changed: !!(mine && mine.sections[name] && mine.sections[name].length),
      })),
      defaultsMissing: !defaults.order.length,
    };
  }

  function savePrompts(edited) {
    const defaults = promptsLib.parse(readText(cfg.promptDefaults));
    if (!defaults.order.length) throw new Error('prompts.defaults.txt is missing: nothing to compare with');
    const clean = {};
    for (const name of defaults.order) if (Array.isArray(edited[name])) clean[name] = edited[name].map(String);
    const text = promptsLib.serialize(defaults, clean);
    if (/^\[/m.test(text)) writeAtomic(cfg.promptsFile, text);
    else if (fs.existsSync(cfg.promptsFile)) fs.rmSync(cfg.promptsFile);  // nothing differs from the built-in text: no file
    return { ok: true, changed: (text.match(/^\[/gm) || []).length };
  }

  // ---- personas ----------------------------------------------------------------------------------------------------------------
  // One row per voice: every voice that has a persona, and every measured voice that has none yet (the plugin invents one for those).
  // The plugin reads the file once, at its first use, so a change here applies when the game next starts: it is safe to save any time.
  function personas() {
    const doc = personaLib.parse(readText(cfg.personas));
    const prof = personaLib.profiles(readText(cfg.voiceProfiles));
    const rows = new Map();
    for (const i of doc.items) if (i.voice) rows.set(i.voice, { voice: i.voice, persona: i.persona });
    for (const v of prof.keys()) if (!rows.has(v)) rows.set(v, { voice: v, persona: '' });
    const list = [...rows.values()].map((r) => ({ ...r, ...(prof.get(r.voice) || { sex: '', age: 0, roles: [], signature: [], hasRef: false }), measured: prof.has(r.voice) }));
    list.sort((a, b) => (a.persona ? 0 : 1) - (b.persona ? 0 : 1) || a.voice.localeCompare(b.voice));
    return {
      file: cfg.personas, exists: fs.existsSync(cfg.personas), profilesFile: cfg.voiceProfiles, profilesExist: fs.existsSync(cfg.voiceProfiles),
      voices: list, withPersona: list.filter((r) => r.persona).length, without: list.filter((r) => !r.persona).length,
    };
  }

  // `changes`: { "<voice>": "text" } (an empty text removes the persona of that voice). Returns how many lines changed.
  function savePersonas(changes) {
    const doc = personaLib.parse(readText(cfg.personas));
    let n = 0;
    for (const [voice, text] of Object.entries(changes || {})) if (personaLib.set(doc, voice, text)) n++;
    if (!n) return { ok: true, changed: 0 };
    // The file as it was before the launcher first changed it is kept, once, and never overwritten.
    const keep = `${cfg.personas}.before-launcher`;
    if (fs.existsSync(cfg.personas) && !fs.existsSync(keep)) {
      try { fs.copyFileSync(cfg.personas, keep); } catch { /* best effort */ }
    }
    writeAtomic(cfg.personas, personaLib.serialize(doc));
    return { ok: true, changed: n };
  }

  return { schema, personas, savePersonas, settings, saveSettings, live, pass, memory, memoryOp, prompts, savePrompts };
}

module.exports = { create, readTail };
