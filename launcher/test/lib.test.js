'use strict';
// node --test launcher/test: the parts of the launcher that are plain data work (no Electron).
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const path = require('path');

const ini = require('../lib/ini');
const schemaLib = require('../lib/schema');
const conv = require('../lib/conv');
const memory = require('../lib/memory');
const prompts = require('../lib/prompts');
const personas = require('../lib/personas');

const root = path.resolve(__dirname, '..', '..');
const schema = schemaLib.load(path.join(root, 'config', 'settings.schema.json'));

test('ini.parse: a later key wins, comments are skipped', () => {
  const m = ini.parse('# c\nacts=1\r\n; x=1\nacts = 0\nprovider=llama\n');
  assert.deepStrictEqual(m, { acts: '0', provider: 'llama' });
});

test('ini.update: changes every live line of a key, keeps comments and the line ending, appends the rest once', () => {
  const text = '# header\r\nacts=1\r\nmemory_minutes=10\r\nacts=1\r\n';
  const out = ini.update(text, { acts: '0', speak_first: '1', gossip: '1' });
  assert.strictEqual(out, '# header\r\nacts=0\r\nmemory_minutes=10\r\nacts=0\r\n' + ini.MARK + '\r\nspeak_first=1\r\ngossip=1\r\n');
  const again = ini.update(out, { reflection: '1' });
  assert.strictEqual(again.split(ini.MARK).length, 2);  // one mark only
  assert.deepStrictEqual(ini.parse(again), { acts: '0', memory_minutes: '10', speak_first: '1', gossip: '1', reflection: '1' });
});

test('ini.update: null removes a key, newlines in a value cannot add a line', () => {
  const out = ini.update('a=1\nb=2\n', { a: null, b: '3\nevil=1' });
  assert.deepStrictEqual(ini.parse(out), { b: '3 evil=1' });
});

test('schema: every group is well formed, defaults are in range, requires point at keys', () => {
  const keys = new Set(schemaLib.all(schema).map((s) => s.key));
  assert.ok(keys.size >= 45);
  for (const s of schemaLib.all(schema)) {
    assert.ok(['bool', 'int', 'float', 'text', 'select'].includes(s.type), s.key);
    assert.ok(s.title && s.since && typeof s.tested === 'boolean', s.key);
    for (const r of s.requires || []) assert.ok(keys.has(r), `${s.key} requires ${r}`);
    if (s.type === 'int' || s.type === 'float') assert.ok(s.default >= s.min && s.default <= s.max, s.key);
  }
});

test('schema.toText: clamps numbers, refuses managed keys and bad selects', () => {
  const f = (k) => schemaLib.find(schema, k);
  assert.strictEqual(schemaLib.toText(f('speak_first_chance_percent'), 250), '100');
  assert.strictEqual(schemaLib.toText(f('speak_first_chance_percent'), -5), '0');
  assert.strictEqual(schemaLib.toText(f('temperature'), '0.55'), '0.55');
  assert.strictEqual(schemaLib.toText(f('gossip'), true), '1');
  assert.strictEqual(schemaLib.toText(f('gossip'), 0), '0');
  assert.strictEqual(schemaLib.toText(f('gossip'), '0'), '0');
  assert.throws(() => schemaLib.toText(f('provider'), 'x'), /Play tab/);
  assert.throws(() => schemaLib.toText(f('reasoning'), 'maybe'));
  assert.throws(() => schemaLib.toText(f('memory_minutes'), 'abc'));
});

test('schema.view: values come from the ini, defaults otherwise; blocked says what is off; the key is never shown', () => {
  const v = schemaLib.view(schema, { long_term_memory: '0', speak_first: '1', api_key: 'abcdef', acts: '0', memory_minutes: '30' });
  const get = (k) => v.groups.flatMap((g) => g.settings).find((s) => s.key === k);
  assert.strictEqual(get('memory_minutes').value, 30);
  assert.strictEqual(get('memory_minutes').changed, true);
  assert.strictEqual(get('acts').value, 0);
  assert.strictEqual(get('lipsync').value, 0);  // the default
  assert.deepStrictEqual(get('speak_first').blocked, ['long_term_memory']);
  assert.strictEqual(get('api_key').value, '');
  assert.deepStrictEqual(get('respawn_chance_percent').blocked, ['respawn_npcs']);
});

const SAMPLE = [
  '{"t":"2026-12-15T19:20:11.123","session":"S1","event":"session","note":"Vice Versa v12"}',
  '{"t":"2026-12-15T19:21:02.001","session":"S1","event":"scene_start","scene":1,"npc":4,"persona":"Maria, a bartender","npc_sex":"female","street":"Ocean Drive","clock":"23:14","mood":"neutral","remembers":["x"]}',
  '{"t":"2026-12-15T19:21:09.500","session":"S1","event":"turn","scene":1,"npc":4,"turn":1,"mode":"spoken","you_said":"Got a light?","npc_said":"Sorry, I quit.","how":"voice server","source":"model","mood":"amused","act":"smoke","model_ms":800}',
  '{"t":"2026-12-15T19:21:12.000","session":"S1","event":"act","scene":1,"npc":4,"asked":"smoke","done":"stay","why_not":"it is not at ease"}',
  '{"t":"2026-12-15T19:22:02.000","session":"S1","event":"scene_end","scene":1,"npc":4,"why":"you moved on","turns":1,"seconds":60,"mood":"amused","gist":"g"}',
  '{"t":"2026-12-15T19:25:00.000","session":"S1","event":"scene_start","scene":2,"npc":5,"persona":"Ray","street":"Collins Ave"}',
  '{"t":"2026-12-15T19:25:01.000","session":"S1","event":"turn","scene":2,"npc":5,"turn":1,"mode":"opening","npc_said":"Hey, you again.","source":"model","model_ms":900}',
  '{"t":"2026-12-15T19:26:00.000","session":"S1","event":"initiative","how":"speak_first","npc":5,"record":3}',
  '{"broken": ',
].join('\n');

test('conv: scenes are grouped, an unfinished one is open, a cut line is ignored', () => {
  const ev = conv.parseEvents(SAMPLE);
  assert.strictEqual(ev.length, 8);
  const g = conv.group(ev);
  assert.strictEqual(g.scenes.length, 2);
  assert.strictEqual(g.scenes[0].open, false);
  assert.strictEqual(g.scenes[1].open, true);
  assert.strictEqual(g.sessions.length, 1);
  assert.deepStrictEqual(g.loose.map((e) => e.event), ['session', 'initiative']);
  const s = conv.summarize(g.scenes[0]);
  assert.strictEqual(s.who, 'Maria, a bartender');
  assert.strictEqual(s.turns[0].you, 'Got a light?');
  assert.strictEqual(s.acts[0].why, 'it is not at ease');
  assert.strictEqual(s.end.seconds, 60);
  assert.strictEqual(conv.summarize(g.scenes[1]).turns[0].mode, 'opening');
  const st = conv.stats(g.scenes);
  assert.deepStrictEqual([st.scenes, st.turns, st.model, st.spoken, st.meanMs], [2, 2, 2, 1, 850]);
});

test('conv: a log written twice (two copies of the plugin in one game) shows each scene and turn once, the first copy', () => {
  const lines = SAMPLE.split('\n').filter((l) => !l.startsWith('{"broken'));
  const doubled = lines.flatMap((l) => [l, l.replace('"Sorry, I quit."', '"generic_greet"').replace('"gist":"g"', '"gist":"other"')]);
  const g = conv.group(conv.parseEvents(doubled.join('\n')));
  assert.strictEqual(g.sessions.length, 1);
  assert.strictEqual(g.scenes.length, 2);
  const s = conv.summarize(g.scenes[0]);
  assert.strictEqual(s.turns.length, 1);
  assert.strictEqual(s.turns[0].npc, 'Sorry, I quit.');
  assert.strictEqual(s.end.gist, 'g');
  assert.strictEqual(conv.summarize(g.scenes[1]).turns.length, 1);
  const st = conv.stats(g.scenes);
  assert.deepStrictEqual([st.scenes, st.turns], [2, 2]);
});

test('conv: a recorded line with no subtitle shows as one, not as its bare name', () => {
  const turn = (said, line) => conv.summarize({ start: null, acts: [], end: null, turns: [{ turn: 1, npc_said: said, npc_line: line }] }).turns[0].npc;
  assert.strictEqual(turn('generic_greet', 'generic_greet'), '(a recorded line: generic greet)');
  assert.strictEqual(turn('Hi, baby.', 'greet_friendly'), 'Hi, baby.');
  assert.strictEqual(turn('Doug? Never heard of him.', ''), 'Doug? Never heard of him.');
  assert.strictEqual(turn('', ''), '');
});

test('conv: a turn carries its act, its face and mouth, the next choices and its pass', () => {
  const lines = [
    '{"t":"2026-12-21T20:00:00.000","session":"S2","event":"scene_start","scene":1,"npc":3,"persona":"Ana","acts_offered":["stay","follow"],"acts":"done in the game"}',
    '{"t":"2026-12-21T20:00:05.000","session":"S2","event":"turn","scene":1,"npc":3,"turn":1,"mode":"spoken","you_said":"Come with me?","npc_said":"Sure, lead the way.","source":"model","mood":"friendly","act":"follow","face":"agree_friendly","pass":7,"next_a":"Chat","next_a_line":"generic_interested","next_x":"Tease","next_x_line":"vocal_fx_mock"}',
    '{"t":"2026-12-21T20:00:06.000","session":"S2","event":"mouth","scene":1,"npc":3,"turn":1,"line":"agree_friendly","take":2,"ms":1800,"mood":"friendly","face":"agree_friendly","why":"the model\'s face"}',
    '{"t":"2026-12-21T20:00:08.000","session":"S2","event":"act","scene":1,"npc":3,"turn":1,"asked":"follow","done":"stay","why_not":"it is sitting","mood":"friendly"}',
    '{"t":"2026-12-21T20:00:09.000","session":"S2","event":"act","scene":1,"npc":3,"asked":"dance","done":"dance","why_not":"","mood":"friendly"}',
  ].join('\n');
  const s = conv.summarize(conv.group(conv.parseEvents(lines)).scenes[0]);
  assert.deepStrictEqual(s.actsOffered, ['stay', 'follow']);
  const t = s.turns[0];
  assert.deepStrictEqual([t.face, t.pass, t.nextALine, t.nextXLine], ['agree_friendly', 7, 'generic_interested', 'vocal_fx_mock']);
  assert.deepStrictEqual(t.actDone, { asked: 'follow', done: 'stay', why: 'it is sitting', t: '2026-12-21T20:00:08.000' });
  assert.strictEqual(t.mouth[0].line, 'agree_friendly');
  assert.deepStrictEqual(s.acts.map((a) => a.asked), ['dance']);  // an act with no turn (an older plugin) stays with the scene
});

test('conv.findPass: the pass of a turn, with its late answer, from the pass log', () => {
  const req = { model: 'deepseek-chat', messages: [{ role: 'system', content: 'You direct...' }, { role: 'user', content: 'A new scene.' }, { role: 'user', content: 'Jason said aloud: "hi"' }], temperature: 0.7 };
  const text = [
    `{"t":"x","session":"20261221-200000","event":"pass","id":7,"scene":1,"npc":3,"turn":1,"provider":"deepseek","model":"deepseek-chat","back":false,"status":0,"ms":0.0,"error":"","reply":"","used":false,"why_not":"no answer 2500 ms after your line","request":${JSON.stringify(req)},"response":""}`,
    '{"t":"x","session":"20261221-200000","event":"pass","id":17,"scene":1,"npc":3,"turn":2,"back":true,"request":{},"response":"{}"}',
    '{"t":"x","session":"20261221-190000","event":"pass","id":7,"scene":1,"npc":3,"turn":1,"back":true,"request":{},"response":"{}"}',
    '{"t":"y","session":"20261221-200000","event":"pass_late","id":7,"status":200,"ms":3100.0,"error":"","response":"{\\"choices\\":[]}"}',
  ].join('\n');
  const p = conv.findPass(text, '20261221-200000', 7);
  assert.ok(p && p.turn === 1 && p.late && p.late.ms === 3100);
  const d = conv.describePass(p);
  assert.deepStrictEqual(d.messages.map((m) => m.role), ['system', 'user', 'user']);
  assert.deepStrictEqual(d.params, { model: 'deepseek-chat', temperature: 0.7 });
  assert.strictEqual(d.whyNot, 'no answer 2500 ms after your line');
  assert.ok(d.late.response.includes('"choices": []'));  // pretty-printed
  assert.strictEqual(conv.findPass(text, '20261221-200000', 8), null);
  assert.strictEqual(conv.findPass(text, '20261221-190000', 7).back, true);
});

test('conv.summarize: what it was heard saying before, and a conversation of the game\'s own (none in an older log)', () => {
  const lines = [
    '{"t":"a","session":"s1","event":"scene_start","scene":1,"npc":5,"heard":["generic_hi: \\"Hey.\\"","#a1b2c3d4"],"game_talk_s_ago":40,' +
      '"game_lines":["them: Got a light, friend?","Jason: Nah."]}',
    '{"t":"b","session":"s1","event":"scene_start","scene":2,"npc":6}',
  ].join('\n');
  const [a, b] = conv.group(conv.parseEvents(lines)).scenes.map(conv.summarize);
  assert.deepStrictEqual(a.heard, ['generic_hi: "Hey."', '#a1b2c3d4']);
  assert.strictEqual(a.gameTalkSAgo, 40);
  assert.deepStrictEqual(a.gameLines, ['them: Got a light, friend?', 'Jason: Nah.']);
  assert.deepStrictEqual(b.heard, []);
  assert.strictEqual(b.gameTalkSAgo, -1);
  assert.deepStrictEqual(b.gameLines, []);
});

const ROSTER = [
  '{"k":"npc","id":1,"created":1,"seen":1000,"respawned":0,"respawns":0,"model":"00000000ABCDEF01","speaker":"84a40358","voice":"84a40358","male":false,"persona":"María, a bartender","mood":"amused","scenes":2,"turns":9,"talk":200,"tags":["friendly"],"ax":1.5,"ay":2.5,"az":3,"ah":23,"ain":false,"street":"Ocean Drive","place":"","notes":[{"at":10,"w":1,"text":"a"},{"at":20,"w":3,"text":"b"}]}',
  '{"k":"npc","id":2,"created":2,"seen":2000,"model":"0000000000000002","speaker":"00000001","voice":"00000001","male":true,"persona":"Ray","mood":"neutral","scenes":1,"turns":1,"talk":5,"tags":[],"notes":[]}',
  '{"k":"spot","x":1,"y":2,"z":3,"h":21,"in":false,"at":5,"street":"Collins Ave","place":""}',
].join('\n') + '\n';

test('memory: the roster round-trips, 64-bit model keys survive, edits do what they say', () => {
  const d = memory.parseRoster(ROSTER);
  assert.strictEqual(d.records.length, 2);
  assert.strictEqual(d.spots.length, 1);
  assert.strictEqual(memory.serializeRoster(d), ROSTER.replace('María', 'María'));  // same content (JSON order kept)
  assert.ok(memory.deleteNote(d, 1, 0));
  assert.strictEqual(d.records[0].notes.length, 1);
  assert.ok(!memory.deleteNote(d, 1, 5));
  assert.ok(memory.deleteRecord(d, 2));
  assert.ok(!memory.deleteRecord(d, 2));
  assert.ok(memory.deleteSpot(d, 0));
  const out = memory.serializeRoster(d);
  assert.strictEqual(out.trim().split('\n').length, 1);
  assert.ok(out.includes('"model":"00000000ABCDEF01"'));
  const view = memory.describeRecord(memory.parseRoster(ROSTER).records[0], 1100);
  assert.strictEqual(view.ageSeconds, 100);
  assert.strictEqual(view.street, 'Ocean Drive');
  assert.strictEqual(view.notes[1].weight, 3);
});

test('memory: the chronicle round-trips with and without a position', () => {
  const text = 'street\t100\tOcean Drive\ta man pulled a pistol\t10.0 20.0\nchar:Lucia\t200\t\tJason told her\n';
  const l = memory.parseChronicle(text);
  assert.strictEqual(l.length, 2);
  assert.strictEqual(l[0].pos, '10.0 20.0');
  assert.strictEqual(memory.serializeChronicle(l), text);
});

test('prompts: defaults parse, an edit is written only where it differs, a default file is current', () => {
  const defaults = prompts.parse(fs.readFileSync(path.join(root, 'config', 'prompts.defaults.txt'), 'utf8'));
  assert.deepStrictEqual(defaults.order, ['talk_styles', 'on_mind', 'traits', 'names_male', 'names_female', 'trades', 'house_rules', 'opening_rules', 'fallback_lines']);
  assert.strictEqual(defaults.sections.talk_styles.length, 16);
  assert.strictEqual(defaults.sections.house_rules.length, 0);
  assert.ok(defaults.comments.talk_styles.includes('How a passer-by talks'));
  const same = prompts.serialize(defaults, defaults.sections);
  assert.ok(!same.includes('['));  // nothing differs: no section is written
  const edited = { ...defaults.sections, talk_styles: ['only one'], house_rules: ['Never mention food.', '', '# no'] };
  const text = prompts.serialize(defaults, edited);
  const back = prompts.parse(text);
  assert.deepStrictEqual(back.order, ['talk_styles', 'house_rules']);
  assert.deepStrictEqual(back.sections.talk_styles, ['only one']);
  assert.deepStrictEqual(back.sections.house_rules, ['Never mention food.']);
});

// ---- data.js against a temporary mods folder ----------------------------------------------------------------------------------------
const os = require('os');
const data = require('../data');

function fixture() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sw-launcher-'));
  const cfg = {
    llmIni: path.join(dir, 'ViceVersa.llm.ini'), conversations: path.join(dir, 'c.jsonl'), roster: path.join(dir, 'r.jsonl'),
    chronicle: path.join(dir, 'm.txt'), promptsFile: path.join(dir, 'p.txt'),
    personas: path.join(dir, 'personas.txt'), voiceProfiles: path.join(dir, 'profiles.jsonl'),
    schemaFile: path.join(root, 'config', 'settings.schema.json'), promptDefaults: path.join(root, 'config', 'prompts.defaults.txt'),
  };
  return { dir, cfg };
}

test('data.settings / saveSettings: edits reach the file and nothing else changes', () => {
  const { dir, cfg } = fixture();
  fs.writeFileSync(cfg.llmIni, '# mine\r\nenabled=1\r\nprovider=llama\r\napi_key=secretsecretsecret\r\nacts=1\r\n');
  let game = false;
  const d = data.create(cfg, () => game);
  const s = d.settings();
  const all = s.groups.flatMap((g) => g.settings);
  assert.strictEqual(all.find((x) => x.key === 'api_key').value, '');
  assert.strictEqual(all.find((x) => x.key === 'acts').value, 1);
  const r = d.saveSettings({ acts: false, speak_first: true, speak_first_chance_percent: 500 });
  assert.deepStrictEqual(r.written, { acts: '0', speak_first: '1', speak_first_chance_percent: '100' });
  const text = fs.readFileSync(cfg.llmIni, 'utf8');
  assert.ok(text.startsWith('# mine\r\nenabled=1\r\nprovider=llama\r\napi_key=secretsecretsecret\r\nacts=0\r\n'));
  assert.deepStrictEqual(ini.parse(text).speak_first, '1');
  assert.ok(fs.existsSync(cfg.llmIni + '.settings.bak'));
  assert.throws(() => d.saveSettings({ provider: 'deepseek' }), /Play tab/);
  assert.throws(() => d.saveSettings({ nonsense: 1 }), /not a Vice Versa setting/);
  assert.ok(!fs.existsSync(cfg.llmIni + '.launcher.tmp'));
  game = true;
  d.saveSettings({ gossip: 1 });  // the ini may be edited with the game running
  assert.strictEqual(ini.parse(fs.readFileSync(cfg.llmIni, 'utf8')).gossip, '1');
  fs.rmSync(dir, { recursive: true });
});

test('data.live: reads the log, keeps the newest scenes, says when there is no file', () => {
  const { dir, cfg } = fixture();
  const d = data.create(cfg, () => false);
  assert.strictEqual(d.live().exists, false);
  fs.writeFileSync(cfg.conversations, SAMPLE + '\n');
  const l = d.live();
  assert.strictEqual(l.exists, true);
  assert.strictEqual(l.scenes.length, 2);
  assert.strictEqual(l.scenes[0].turns[0].npc, 'Sorry, I quit.');
  assert.strictEqual(l.recent.length, 1);  // the initiative event (not the session line)
  assert.strictEqual(d.live(1).scenes.length, 1);
  fs.rmSync(dir, { recursive: true });
});

test('data.readTail: only the end of a file is read, from a line boundary', () => {
  const { dir } = fixture();
  const f = path.join(dir, 'tail.txt');
  fs.writeFileSync(f, 'aaaa\nbbbb\ncccc\n');
  assert.strictEqual(data.readTail(f, 8), 'cccc\n');      // the last 8 bytes start inside "bbbb": that line is dropped
  assert.strictEqual(data.readTail(f, 100), 'aaaa\nbbbb\ncccc\n');
  fs.writeFileSync(f, 'one\ndos é\nthree\n');              // the last 8 bytes start inside "é" (2 bytes): its line goes with it
  assert.strictEqual(data.readTail(f, 8), 'three\n');
  assert.strictEqual(data.readTail(path.join(dir, 'none.txt'), 8), '');
  fs.rmSync(dir, { recursive: true });
});

test('data.memory / memoryOp: edits are refused while the game runs, and done when it does not', () => {
  const { dir, cfg } = fixture();
  fs.writeFileSync(cfg.roster, ROSTER);
  fs.writeFileSync(cfg.chronicle, 'street\t100\tOcean Drive\ta man pulled a pistol\nstreet\t200\tCollins\tsomeone ran\n');
  let game = true;
  const d = data.create(cfg, () => game);
  assert.strictEqual(d.memory().locked, true);
  assert.strictEqual(d.memory().records.length, 2);
  assert.strictEqual(d.memory().records[0].id, 2);  // newest seen first
  assert.throws(() => d.memoryOp({ type: 'deleteRecord', id: 1 }), /game is running/);
  game = false;
  assert.deepStrictEqual(d.memoryOp({ type: 'deleteNote', id: 1, index: 0 }), { ok: true });
  assert.strictEqual(d.memory().records.find((r) => r.id === 1).notes.length, 1);
  assert.deepStrictEqual(d.memoryOp({ type: 'deleteRecord', id: 2 }), { ok: true });
  assert.deepStrictEqual(d.memoryOp({ type: 'deleteRecord', id: 2 }), { ok: false });
  assert.deepStrictEqual(d.memoryOp({ type: 'setPersona', id: 1, persona: '  María,\ta   night-shift nurse\n' }), { ok: true });
  assert.strictEqual(d.memory().records.find((r) => r.id === 1).persona, 'María, a night-shift nurse');
  assert.deepStrictEqual(d.memoryOp({ type: 'setPersona', id: 1, persona: 'María, a night-shift nurse' }), { ok: false });  // unchanged
  assert.throws(() => d.memoryOp({ type: 'setPersona', id: 1, persona: '   ' }), /empty/);
  assert.throws(() => d.memoryOp({ type: 'setPersona', id: 99, persona: 'x' }), /empty|persona/);
  assert.strictEqual(d.memory().records.find((r) => r.id === 1).notes.length, 1);  // the rest of the record is untouched
  d.memoryOp({ type: 'clearSpots' });
  assert.strictEqual(d.memory().spots.length, 0);
  d.memoryOp({ type: 'chronicleDelete', index: 0 });
  assert.strictEqual(d.memory().chronicle.length, 1);
  assert.deepStrictEqual(d.memory().spots.length, 0);  // cleared above; indexes are checked in the places test
  d.memoryOp({ type: 'clearRoster' });
  assert.strictEqual(d.memory().records.length, 0);
  assert.throws(() => d.memoryOp({ type: 'nope' }), /unknown/);
  fs.rmSync(dir, { recursive: true });
});

test('data.prompts / savePrompts: only what differs is written; back to the defaults removes the file', () => {
  const { dir, cfg } = fixture();
  const d = data.create(cfg, () => false);
  let p = d.prompts();
  assert.strictEqual(p.exists, false);
  assert.strictEqual(p.sections.length, 9);
  for (const n of ['names_male', 'names_female', 'trades']) assert.ok(p.sections.some((s) => s.name === n), n);
  assert.strictEqual(p.sections[0].lines.length, 16);
  const edited = {};
  for (const s of p.sections) edited[s.name] = s.lines;
  edited.house_rules = ['No swearing.'];
  edited.traits = ['kind'];
  assert.strictEqual(d.savePrompts(edited).changed, 2);
  p = d.prompts();
  assert.strictEqual(p.exists, true);
  assert.deepStrictEqual(p.sections.find((s) => s.name === 'house_rules').lines, ['No swearing.']);
  assert.strictEqual(p.sections.find((s) => s.name === 'talk_styles').changed, false);
  edited.house_rules = [];
  edited.traits = p.sections.find((s) => s.name === 'traits').defaults;
  assert.strictEqual(d.savePrompts(edited).changed, 0);
  assert.strictEqual(fs.existsSync(cfg.promptsFile), false);
  fs.rmSync(dir, { recursive: true });
});

const PERSONAS = '# header\n# two\n0019cadb\tHarlan Rainey, a dealer in his fifties.\nnot a voice line\n001f178e Rex, a cop in his forties.\n\nBADHEX99\tignored line kept\n';

test('personas: parse keeps comments and odd lines, set replaces or appends, clean makes one line, empty removes', () => {
  const doc = personas.parse(PERSONAS);
  assert.strictEqual(personas.get(doc, '0019CADB'), 'Harlan Rainey, a dealer in his fifties.');
  assert.strictEqual(personas.get(doc, '001f178e'), 'Rex, a cop in his forties.');  // a space also separates
  assert.strictEqual(personas.serialize(personas.parse(PERSONAS)).replace('001f178e\tRex', '001f178e Rex'), PERSONAS);  // nothing else moves
  assert.strictEqual(personas.set(doc, '0019cadb', 'Harlan Rainey, a dealer in his fifties.'), false);  // same text: no change
  assert.strictEqual(personas.set(doc, '0019cadb', ' Harlan,\ta   changed\r\nman '), true);
  assert.strictEqual(personas.get(doc, '0019cadb'), 'Harlan, a changed man');
  assert.strictEqual(personas.set(doc, 'abc', 'New voice, a baker'), true);
  assert.strictEqual(personas.get(doc, '00000abc'), 'New voice, a baker');  // padded to 8
  assert.strictEqual(personas.set(doc, '001f178e', ''), true);
  assert.strictEqual(personas.get(doc, '001f178e'), '');
  assert.strictEqual(personas.set(doc, '001f178e', ''), false);
  assert.throws(() => personas.set(doc, 'zzzz', 'x'), /not a voice id/);
  const out = personas.serialize(doc);
  assert.ok(out.startsWith('# header\n# two\n0019cadb\tHarlan, a changed man\nnot a voice line\n'));
  assert.ok(out.includes('BADHEX99\tignored line kept\n') && out.endsWith('00000abc\tNew voice, a baker\n'));
  assert.strictEqual(personas.parse('a\r\n0019cadb\tx\r\n').eol, '\r\n');
  assert.strictEqual(personas.clean('x'.repeat(2000)).length, personas.MAX_PERSONA);
});

test('personas.profiles: reads what was measured, skips bad lines', () => {
  const m = personas.profiles('{"voice":"0019cadb","sex":"male","age":54.4,"roles":["gang member"],"signature":["Roll over and die!"],"has_ref":true}\nnot json\n{"voice":"nothex"}\n{"voice":"12","sex":"?"}\n');
  assert.strictEqual(m.size, 2);
  assert.deepStrictEqual([m.get('0019cadb').sex, m.get('0019cadb').age, m.get('0019cadb').hasRef], ['male', 54, true]);
  assert.strictEqual(m.get('00000012').sex, '');
});

test('data.personas / savePersonas: measured voices without a persona are listed, saves change only what changed and keep the original', () => {
  const { dir, cfg } = fixture();
  fs.writeFileSync(cfg.personas, PERSONAS);
  fs.writeFileSync(cfg.voiceProfiles, '{"voice":"0019cadb","sex":"male","age":54,"roles":["drug dealer"]}\n{"voice":"00000777","sex":"female","age":30,"roles":["waitress"],"signature":["What can I get you?"]}\n');
  const d = data.create(cfg, () => true);  // the game may run: the file is read once at its start
  let v = d.personas();
  assert.strictEqual(v.withPersona, 2);
  assert.strictEqual(v.without, 1);
  assert.deepStrictEqual(v.voices.map((r) => r.voice), ['0019cadb', '001f178e', '00000777']);  // with a persona first
  assert.strictEqual(v.voices[0].roles[0], 'drug dealer');
  assert.strictEqual(v.voices[2].measured, true);
  assert.strictEqual(d.savePersonas({}).changed, 0);
  assert.strictEqual(d.savePersonas({ '00000777': 'Tina, a waitress in her thirties: quick, kind.', '001f178e': 'Rex, a cop in his forties.' }).changed, 1);  // the second is unchanged
  v = d.personas();
  assert.strictEqual(v.without, 0);
  assert.strictEqual(fs.readFileSync(cfg.personas + '.before-launcher', 'utf8'), PERSONAS);
  d.savePersonas({ '00000777': '' });
  assert.strictEqual(fs.readFileSync(cfg.personas + '.before-launcher', 'utf8'), PERSONAS);  // the first copy is never overwritten
  assert.strictEqual(d.personas().without, 1);
  assert.ok(!fs.existsSync(cfg.personas + '.launcher.tmp'));
  fs.rmSync(dir, { recursive: true });
  assert.strictEqual(data.create(cfg, () => false).personas().exists, false);  // no file: an empty list, not an error
});

test('data.memory: places and people stay apart: rumours vs story characters, the window and gossip come from the ini, spots carry an index', () => {
  const { dir, cfg } = fixture();
  fs.writeFileSync(cfg.roster, ROSTER);
  fs.writeFileSync(cfg.chronicle, 'street\t100\tOcean Drive\ta man pulled a pistol\t1 2\nchar:Lucia\t110\tOcean Drive\tJason told her about the job\nchar:Cal\t120\t\tCal laughed\nstreet\t130\tCollins\tsomeone ran\nchar:Lucia\t140\t\tLucia smiled\n');
  fs.writeFileSync(cfg.llmIni, 'memory_minutes=5\ngossip=1\ngossip_radius=250\n');
  const d = data.create(cfg, () => false);
  let m = d.memory();
  assert.strictEqual(m.windowMinutes, 5);
  assert.deepStrictEqual(m.gossip, { on: true, radius: 250 });
  assert.deepStrictEqual(m.spots.map((s) => s.index), [0]);
  assert.strictEqual(m.chronicle.length, 5);
  assert.strictEqual(m.chronicle[0].pos, '1 2');
  assert.deepStrictEqual(d.memoryOp({ type: 'chronicleClearCharacter', name: 'Lucia' }), { ok: true });
  assert.deepStrictEqual(d.memory().chronicle.map((l) => l.kind), ['street', 'char:Cal', 'street']);  // only Lucia's notes went
  assert.deepStrictEqual(d.memoryOp({ type: 'chronicleClearStreet' }), { ok: true });
  assert.deepStrictEqual(d.memory().chronicle.map((l) => l.kind), ['char:Cal']);  // the rumours went, the story character stayed
  assert.deepStrictEqual(d.memoryOp({ type: 'deleteSpot', index: 0 }), { ok: true });
  fs.writeFileSync(cfg.llmIni, '');
  m = d.memory();
  assert.strictEqual(m.windowMinutes, 10);  // the plugin's own defaults when the ini is silent
  assert.deepStrictEqual(m.gossip, { on: false, radius: 400 });
  fs.rmSync(dir, { recursive: true });
});

// config.js reads vice-versa.config.json (or the file VICEVERSA_CONFIG names); it is loaded fresh each time because it reads at require.
function loadConfig(env) {
  const saved = { ...process.env };
  for (const k of ['VICEVERSA_CONFIG', 'VICEVERSA_MODS']) delete process.env[k];
  Object.assign(process.env, env);
  const file = require.resolve('../config');
  delete require.cache[file];
  try { return require('../config'); } finally {
    process.env = saved;
    delete require.cache[file];
  }
}

test('config: no config file means local + DeepSeek, no game, the stock process name', () => {
  const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'vv-cfg-'));
  const cfg = loadConfig({ VICEVERSA_CONFIG: path.join(dir, 'missing.json'), VICEVERSA_MODS: dir });
  assert.deepStrictEqual(cfg.cards.map((c) => c.id), ['local', 'deepseek']);
  assert.deepStrictEqual(cfg.games, {});
  assert.strictEqual(cfg.defaultGame, '');
  assert.deepStrictEqual(cfg.gameProcesses, ['game_scarlett_master.exe']);
  assert.strictEqual(cfg.llmServer.configured, false);
  assert.strictEqual(cfg.configProblem, '');
  assert.strictEqual(cfg.mods, dir);
  assert.ok(cfg.llmIni.endsWith('ViceVersa.llm.ini'));
  fs.rmSync(dir, { recursive: true });
});

test('config: games, remote card, ports and process names come from the file; a broken file is reported, not fatal', () => {
  const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'vv-cfg-'));
  const good = path.join(dir, 'c.json');
  fs.writeFileSync(good, JSON.stringify({
    modsDir: path.join(dir, 'mods'),
    games: { One: 'a.ps1', Two: 'b.exe' }, defaultGame: 'Two', gameProcesses: ['Game.EXE'],
    remote: { label: 'Back room', baseUrl: 'http://10.0.0.2:8080/v1' },
    cards: ['remote', 'local', 'nonsense'],
    llm: { exe: 'x.exe', model: 'm.gguf', port: 9000 }, voice: { exe: 'v.exe', port: 9001 },
  }));
  const cfg = loadConfig({ VICEVERSA_CONFIG: good });
  assert.strictEqual(cfg.mods, path.join(dir, 'mods'));
  assert.deepStrictEqual(cfg.cards.map((c) => c.id), ['remote', 'local']);
  assert.strictEqual(cfg.cards[0].title, 'Back room');
  assert.strictEqual(cfg.defaultGame, 'Two');
  assert.deepStrictEqual(cfg.gameProcesses, ['game.exe']);
  assert.deepStrictEqual(cfg.ports, { llm: 9000, voice: 9001, lux: 8092 });
  assert.strictEqual(cfg.llmServer.configured, true);
  assert.strictEqual(cfg.voiceServer.configured, true);
  assert.strictEqual(cfg.luxServer.configured, false);  // no "luxtts" block in this file

  const bad = path.join(dir, 'bad.json');
  fs.writeFileSync(bad, '{ not json');
  const cfg2 = loadConfig({ VICEVERSA_CONFIG: bad, VICEVERSA_MODS: dir });
  assert.match(cfg2.configProblem, /could not be read/);
  assert.deepStrictEqual(cfg2.cards.map((c) => c.id), ['local', 'deepseek']);
  fs.rmSync(dir, { recursive: true });
});
// ---- live-web.js: the Live tab on a phone --------------------------------------------------------------------------------------------
const http = require('http');
const liveWeb = require('../live-web');

function request(port, p, { method = 'GET', host } = {}) {
  return new Promise((resolve, reject) => {
    const headers = host ? { host } : {};
    const req = http.request({ host: '127.0.0.1', port, path: p, method, headers }, (res) => {
      let body = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { body += c; });
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, body }));
    });
    req.on('error', reject);
    req.end();
  });
}

test('live-web: the page and the log, read only, without file paths, to this PC\'s own names only', async () => {
  const { dir, cfg } = fixture();
  cfg.passes = [path.join(dir, 'passes.jsonl')];
  fs.writeFileSync(cfg.conversations, SAMPLE + '\n');
  fs.writeFileSync(cfg.passes[0], '{"t":"x","session":"20261221-200000","event":"pass","id":7,"back":true,"status":200,"request":{"messages":[]},"response":"{}"}\n');
  const server = liveWeb.createServer(cfg);
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const port = server.address().port;
  try {
    let r = await request(port, '/');
    assert.strictEqual(r.status, 200);
    assert.match(r.headers['content-type'], /text\/html/);
    assert.match(r.headers['content-security-policy'], /default-src 'self'/);
    assert.match(r.body, /tabs\/live\.js/);
    for (const f of ['/ui.js', '/tabs/live.js', '/web/phone.js', '/styles.css', '/web/phone.css']) assert.strictEqual((await request(port, f)).status, 200, f);
    const live = JSON.parse((await request(port, '/api/live')).body);
    assert.strictEqual(live.scenes.length, 2);
    assert.strictEqual(live.file, undefined);  // no path of this PC in an answer
    const pass = JSON.parse((await request(port, '/api/pass?session=20261221-200000&id=7')).body);
    assert.ok(pass.ok && pass.pass && pass.pass.id === 7 && pass.file === undefined);
    assert.strictEqual(JSON.parse((await request(port, '/api/pass?session=../x&id=7')).body).ok, false);
    // Nothing but the list: no other file of the launcher, no way out of its folder.
    for (const f of ['/main.js', '/config.js', '/../config.js', '/web/', '/%2e%2e/config.js', '/data.js']) assert.strictEqual((await request(port, f)).status, 404, f);
    assert.strictEqual((await request(port, '/api/live', { method: 'POST' })).status, 405);
    // A name of its own (DNS rebinding) is refused; localhost and a tailnet name are not.
    assert.strictEqual((await request(port, '/api/live', { host: 'evil.example:8094' })).status, 403);
    assert.strictEqual((await request(port, '/api/live', { host: 'pc.tail1234.ts.net' })).status, 200);
    assert.ok(liveWeb.allowedHost('localhost:8094') && liveWeb.allowedHost('[::1]:8094') && !liveWeb.allowedHost('ts.net.evil.example'));
  } finally {
    await new Promise((resolve) => server.close(resolve));
    fs.rmSync(dir, { recursive: true });
  }
});

// ---- lib/qr.js: the phone page's link as a QR code -------------------------------------------------------------------------------
const qr = require('../lib/qr');

test('qr.encode: the modules of a reference encoder, the finders in place, and null past version 10', () => {
  const crypto = require('crypto');
  const digest = (code) => crypto.createHash('sha256').update(code.rows.join('\n')).digest('hex').slice(0, 16);
  const url = 'https://pc.tail1234.ts.net:8444/';
  const code = qr.encode(url);
  assert.deepStrictEqual([code.version, code.size, code.rows.length, code.rows[28].length], [3, 29, 29, 29]);
  // These three were the qrcode package's own modules (byte mode, level M, the same mask), and jsQR read them back, when
  // this was written: version 3 under two masks, and version 8 (its version information, four blocks of two lengths).
  assert.strictEqual(digest(qr.encode(url, { forceMask: 0 })), '0454312beacfe33d');
  assert.strictEqual(digest(qr.encode(url, { forceMask: 5 })), '5e6c759a77533bef');
  assert.strictEqual(digest(qr.encode('https://x.ts.net/' + 'abcdefghij'.repeat(11), { forceMask: 3 })), '80c9506c3822d53b');
  // The three finders, and the light line around them.
  const finder = ['1111111', '1000001', '1011101', '1011101', '1011101', '1000001', '1111111'];
  finder.forEach((line, y) => {
    assert.strictEqual(code.rows[y].slice(0, 7), line);
    assert.strictEqual(code.rows[y].slice(22), line);
    assert.strictEqual(code.rows[22 + y].slice(0, 7), line);
  });
  assert.strictEqual(code.rows[7].slice(0, 8), '00000000');
  assert.strictEqual(qr.encode('x'.repeat(213)).version, 10);
  assert.strictEqual(qr.encode('x'.repeat(214)), null);
});

// The launcher's "On my phone" button: a stand-in for Tailscale's command line records what it was asked.
function fakeTailscale({ serve = { code: 0, out: '', err: '' }, name = 'pc.tail1234.ts.net.' } = {}) {
  const calls = [];
  const exec = async (file, args) => {
    calls.push(args.join(' '));
    if (args[0] === 'status') return { code: 0, out: JSON.stringify({ Self: { DNSName: name } }), err: '' };
    if (args[0] === 'serve' && args.includes('--bg')) return serve;
    return { code: 0, out: '', err: '' };
  };
  const execNow = (file, args) => { calls.push(args.join(' ')); };
  return { calls, exec, execNow, findTailscale: () => 'tailscale' };
}

test('live-web share: on puts the page on the tailnet (serve, never funnel), off takes it off and frees the port', async () => {
  const { dir, cfg } = fixture();
  cfg.liveWeb = { port: 0, tailnetPort: 8444 };
  const ts = fakeTailscale();
  const share = liveWeb.createShare(cfg, ts);
  try {
    assert.deepStrictEqual(share.view(), { ok: true, on: false, url: '', tailnet: false, note: '' });
    const on = await share.set(true);
    assert.ok(on.ok && on.on && on.tailnet);
    assert.strictEqual(on.url, 'https://pc.tail1234.ts.net:8444/');
    assert.match(ts.calls[0], /^serve --bg --https=8444 http:\/\/127\.0\.0\.1:\d+$/);
    const port = Number(ts.calls[0].match(/:(\d+)$/)[1]);
    assert.strictEqual((await request(port, '/')).status, 200);
    assert.strictEqual((await share.set(true)).url, on.url);   // a second click changes nothing
    const off = await share.set(false);
    assert.ok(off.ok && !off.on && off.url === '');
    assert.strictEqual(ts.calls[ts.calls.length - 1], 'serve --https=8444 off');
    await assert.rejects(request(port, '/'));                  // the port is free again
    assert.ok(!ts.calls.some((c) => /funnel/.test(c)));
  } finally {
    share.stopNow();
    fs.rmSync(dir, { recursive: true });
  }
});

test('live-web share: without Tailscale, or when serve fails, the page is on this PC only and says why', async () => {
  const { dir, cfg } = fixture();
  cfg.liveWeb = { port: 0, tailnetPort: 8444 };
  const none = liveWeb.createShare(cfg, { exec: async () => assert.fail('no Tailscale to call'), findTailscale: () => '' });
  const failing = fakeTailscale({ serve: { code: 1, out: '', err: 'Serve is not enabled on your tailnet.\nTo enable, visit: ...' } });
  const refused = liveWeb.createShare(cfg, failing);
  try {
    const a = await none.set(true);
    assert.ok(a.on && !a.tailnet && /^http:\/\/127\.0\.0\.1:\d+\/$/.test(a.url));
    assert.match(a.note, /not installed/);
    const b = await refused.set(true);
    assert.ok(b.on && !b.tailnet);
    assert.match(b.note, /tailscale serve failed \(Serve is not enabled on your tailnet\.\)/);
    await refused.set(false);
    assert.ok(!failing.calls.includes('serve --https=8444 off'));  // nothing of its own on the tailnet to take off
  } finally {
    none.stopNow();
    refused.stopNow();
    fs.rmSync(dir, { recursive: true });
  }
});

test('live-web share: a port already taken is a clear error, and the button works again once it is free', async () => {
  const { dir, cfg } = fixture();
  const other = http.createServer(() => {});
  await new Promise((resolve) => other.listen(0, '127.0.0.1', resolve));
  cfg.liveWeb = { port: other.address().port, tailnetPort: 8444 };
  const share = liveWeb.createShare(cfg, { findTailscale: () => '' });
  try {
    await assert.rejects(share.set(true), /is taken: is scripts\\start-live-web\.ps1 running\?/);
    assert.strictEqual(share.view().on, false);
    await new Promise((resolve) => other.close(resolve));
    assert.strictEqual((await share.set(true)).on, true);
  } finally {
    share.stopNow();
    fs.rmSync(dir, { recursive: true });
  }
});

test('live-web share: the launcher quitting closes the page and takes its tailnet entry off at once', async () => {
  const { dir, cfg } = fixture();
  cfg.liveWeb = { port: 0, tailnetPort: 8444 };
  const ts = fakeTailscale();
  const share = liveWeb.createShare(cfg, ts);
  try {
    await share.set(true);
    const port = Number(ts.calls[0].match(/:(\d+)$/)[1]);
    share.stopNow();
    assert.strictEqual(share.view().on, false);
    assert.strictEqual(ts.calls[ts.calls.length - 1], 'serve --https=8444 off');
    await assert.rejects(request(port, '/'));
  } finally {
    fs.rmSync(dir, { recursive: true });
  }
});
