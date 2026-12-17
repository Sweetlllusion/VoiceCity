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
function group(events) {
  const scenes = new Map();
  const loose = [];
  const sessions = [];
  const sceneOf = (e) => {
    const key = `${e.session}#${e.scene}`;
    if (!scenes.has(key)) scenes.set(key, { key, session: e.session, scene: e.scene, npc: e.npc, t: e.t, start: null, turns: [], acts: [], end: null });
    return scenes.get(key);
  };
  for (const e of events) {
    if (e.event === 'session') { sessions.push({ id: e.session, t: e.t, note: e.note || '' }); loose.push(e); continue; }
    if (e.event === 'scene_start') { const s = sceneOf(e); s.start = e; s.t = e.t; continue; }
    if (e.event === 'turn') { sceneOf(e).turns.push(e); continue; }
    if (e.event === 'act') { sceneOf(e).acts.push(e); continue; }
    if (e.event === 'scene_end') { sceneOf(e).end = e; continue; }
    loose.push(e);
  }
  const list = [...scenes.values()].map((s) => ({ ...s, open: !s.end }));
  return { scenes: list, loose, sessions };
}

// What the page needs of a scene: a compact object.
function summarize(s) {
  const st = s.start || {};
  return {
    key: s.key, session: s.session, scene: s.scene, npc: s.npc, t: s.t, open: s.open,
    who: st.persona || '', sex: st.npc_sex || '', storyCharacter: st.story_character || '', model: st.ped_model || '',
    where: [st.place, st.street].filter(Boolean).join(', '), clock: st.clock || '', indoors: !!st.indoors, mood: st.mood || '',
    context: st.context || '', relation: st.relation || '', remembers: st.remembers || [], record: st.record || 0, reunion: !!st.reunion,
    turns: s.turns.map((t) => ({
      n: t.turn, mode: t.mode, you: t.you_said || t.you_choice || '', youLine: t.you_line || '', npc: t.npc_said || t.npc_line || '',
      how: t.how, source: t.source, miss: t.miss || '', mood: t.mood, act: t.act, ms: t.model_ms, news: t.news || '',
      nextA: t.next_a, nextX: t.next_x, t: t.t,
    })),
    acts: s.acts.map((a) => ({ asked: a.asked, done: a.done, why: a.why_not || '', t: a.t })),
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

module.exports = { parseEvents, group, summarize, tail, stats };
