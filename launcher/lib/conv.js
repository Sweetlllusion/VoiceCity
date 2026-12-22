'use strict';
// ViceVersa.conversations.jsonl (convlog.cpp): one JSON object a line. This groups the events into scenes (a conversation with one NPC)
// for the Live tab. Read only.

function parseEvents(text) {
  const events = [];
  for (const raw of String(text).split(/\r?\n/)) {
    const line = raw.trim();
    if (!line) continue;
    try {
      const e = JSON.parse(line);
      if (e && typeof e === 'object' && e.event) events.push(e);
    } catch { /* a line cut in the middle of a write: it is read whole next time */ }
  }
  return events;
}

// The scenes (oldest first), the events that belong to no scene (session starts, respawns, initiatives), and the session ids.
// Two copies of the plugin running in one game (a loader that loads the .asi itself next to ViceHook's copy; the plugin now
// stands aside in that case) wrote every event twice, with the same session, scene and turn numbers: the first one is kept.
function group(events) {
  const scenes = new Map();
  const loose = [];
  const sessions = [];
  const seenSessions = new Set();
  const sceneOf = (e) => {
    const key = `${e.session}#${e.scene}`;
    if (!scenes.has(key)) scenes.set(key, { key, session: e.session, scene: e.scene, npc: e.npc, t: e.t, start: null, turns: [], acts: [], mouths: [], end: null });
    return scenes.get(key);
  };
  for (const e of events) {
    if (e.event === 'session') {
      if (seenSessions.has(e.session)) continue;
      seenSessions.add(e.session);
      sessions.push({ id: e.session, t: e.t, note: e.note || '' }); loose.push(e); continue;
    }
    if (e.event === 'scene_start') { const s = sceneOf(e); if (!s.start) { s.start = e; s.t = e.t; } continue; }
    if (e.event === 'turn') {
      const s = sceneOf(e);
      if (e.turn !== undefined && s.turns.some((t) => t.turn === e.turn)) continue;  // a turn number comes once a scene
      s.turns.push(e); continue;
    }
    if (e.event === 'act') { sceneOf(e).acts.push(e); continue; }
    if (e.event === 'mouth') { sceneOf(e).mouths.push(e); continue; }
    if (e.event === 'scene_end') { const s = sceneOf(e); if (!s.end) s.end = e; continue; }
    loose.push(e);
  }
  const list = [...scenes.values()].map((s) => ({ ...s, open: !s.end }));
  return { scenes: list, loose, sessions };
}

// What the NPC said: its words, or for a recorded line whose words the game has no subtitle for (the plugin then logs the
// line's name as npc_said), that name, marked as one.
function npcWords(t) {
  const said = t.npc_said || '', line = t.npc_line || '';
  if (line && (!said || said === line)) return `(a recorded line: ${line.replace(/_/g, ' ')})`;
  return said;
}

// What the page needs of a scene: a compact object. An act and the mouth's lines are put with the turn they belong to (events
// of a plugin before that was logged carry no turn: they stay with the scene).
function summarize(s) {
  const st = s.start || {};
  const actOf = (a) => ({ asked: a.asked, done: a.done, why: a.why_not || '', t: a.t });
  const mouthOf = (m) => ({ line: m.line || '', take: m.take, ms: m.ms || 0, mood: m.mood || '', face: m.face || '', why: m.why || '' });
  return {
    key: s.key, session: s.session, scene: s.scene, npc: s.npc, t: s.t, open: s.open,
    who: st.persona || '', sex: st.npc_sex || '', storyCharacter: st.story_character || '', model: st.ped_model || '',
    where: [st.place, st.street].filter(Boolean).join(', '), clock: st.clock || '', indoors: !!st.indoors, mood: st.mood || '',
    context: st.context || '', relation: st.relation || '', remembers: st.remembers || [], record: st.record || 0, reunion: !!st.reunion,
    actsOffered: st.acts_offered || [], actsNote: st.acts || '',
    heard: st.heard || [], gameTalkSAgo: typeof st.game_talk_s_ago === 'number' ? st.game_talk_s_ago : -1,
    gameLines: st.game_lines || [],
    turns: s.turns.map((t) => ({
      n: t.turn, mode: t.mode, you: t.you_said || t.you_choice || '', youLine: t.you_line || '', npc: npcWords(t),
      how: t.how, source: t.source, miss: t.miss || '', mood: t.mood, act: t.act, ms: t.model_ms, news: t.news || '',
      nextA: t.next_a, nextX: t.next_x, nextALine: t.next_a_line || '', nextXLine: t.next_x_line || '', face: t.face || '',
      pass: t.pass || 0, t: t.t,
      actDone: s.acts.filter((a) => a.turn !== undefined && a.turn === t.turn).map(actOf)[0] || null,
      mouth: (s.mouths || []).filter((m) => m.turn === t.turn).map(mouthOf),
    })),
    acts: s.acts.filter((a) => a.turn === undefined || !s.turns.some((t) => t.turn === a.turn)).map(actOf),
    end: s.end ? { why: s.end.why, turns: s.end.turns, seconds: s.end.seconds, mood: s.end.mood, gist: s.end.gist } : null,
  };
}

// The last `maxBytes` of a file's text, starting at a line boundary.
function tail(text, maxBytes) {
  if (text.length <= maxBytes) return text;
  const cut = text.indexOf('\n', text.length - maxBytes);
  return cut < 0 ? '' : text.slice(cut + 1);
}

// Counts for the header of the tab: scenes, turns, how many answers came from the model, the model's mean time.
function stats(scenes) {
  let turns = 0, model = 0, ms = 0, spoken = 0;
  for (const s of scenes) {
    for (const t of s.turns) {
      turns++;
      if (t.source === 'model') { model++; ms += (t.ms !== undefined ? t.ms : t.model_ms) || 0; }  // a summarised turn (ms) or a raw event (model_ms)
      if (t.mode === 'spoken') spoken++;
    }
  }
  return { scenes: scenes.length, turns, model, spoken, meanMs: model ? Math.round(ms / model) : 0 };
}

// ViceVersa.passes.jsonl (convlog.cpp): the model's pass `id` of `session`, whole, with the late answer merged in when the turn
// gave up waiting for it. null when the file has no such pass.
function findPass(text, session, id) {
  let pass = null, late = null;
  const idText = `"id":${Number(id)},`;
  const sessionText = `"session":${JSON.stringify(String(session))}`;
  for (const raw of String(text).split(/\r?\n/)) {
    if (!raw.includes(idText) || !raw.includes(sessionText)) continue;  // most lines are skipped unparsed
    let e;
    try { e = JSON.parse(raw); } catch { continue; }
    if (e.session !== session || Number(e.id) !== Number(id)) continue;
    if (e.event === 'pass') pass = e;
    else if (e.event === 'pass_late') late = e;
  }
  if (!pass) return null;
  if (late && !pass.back) pass = { ...pass, late: { ms: late.ms, status: late.status, error: late.error || '', response: late.response || '' } };
  return pass;
}

// What the page shows of a pass: the messages sent (system, the scene, the turns), the other request fields, and the answer.
function describePass(p) {
  const req = p.request && typeof p.request === 'object' ? p.request : {};
  const messages = [];
  if (typeof req.system === 'string') messages.push({ role: 'system', content: req.system });  // Anthropic: the system prompt is a field
  for (const m of Array.isArray(req.messages) ? req.messages : []) {
    messages.push({ role: String(m.role || ''), content: typeof m.content === 'string' ? m.content : JSON.stringify(m.content) });
  }
  const params = {};
  for (const [k, v] of Object.entries(req)) if (k !== 'messages' && k !== 'system') params[k] = v;
  const pretty = (s) => { try { return JSON.stringify(JSON.parse(s), null, 2); } catch { return s || ''; } };
  return {
    id: p.id, t: p.t, scene: p.scene, npc: p.npc, turn: p.turn, provider: p.provider || '', model: p.model || '', back: !!p.back,
    status: p.status || 0, ms: p.ms || 0, error: p.error || '', reply: p.reply || '', used: !!p.used, whyNot: p.why_not || '',
    messages, params, response: pretty(p.response), late: p.late ? { ...p.late, response: pretty(p.late.response) } : null,
  };
}

module.exports = { parseEvents, group, summarize, tail, stats, findPass, describePass };
