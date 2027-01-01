'use strict';
// The files that hold what NPCs remember: VoiceCity.roster.jsonl (roster.cpp: records and spots, one JSON object a line) and
// VoiceCity.memory.txt (chronicle.cpp: street rumours and story-character notes). These read them and apply the edits of the Memory tab
// (the caller writes only while the game is not running: the plugin owns them then).

function parseRoster(text) {
  const records = [], spots = [], other = [];
  for (const raw of String(text).split(/\r?\n/)) {
    const line = raw.trim();
    if (!line) continue;
    try {
      const o = JSON.parse(line);
      if (o.k === 'npc') records.push(o);
      else if (o.k === 'spot') spots.push(o);
      else other.push(o);
    } catch { /* not ours: left out */ }
  }
  return { records, spots, other };
}

function serializeRoster(data) {
  const lines = [...data.records, ...data.spots, ...data.other].map((o) => JSON.stringify(o));
  return lines.length ? lines.join('\n') + '\n' : '';
}

function deleteRecord(data, id) {
  const before = data.records.length;
  data.records = data.records.filter((r) => r.id !== id);
  return before !== data.records.length;
}

function deleteNote(data, id, index) {
  const r = data.records.find((x) => x.id === id);
  if (!r || !Array.isArray(r.notes) || index < 0 || index >= r.notes.length) return false;
  r.notes.splice(index, 1);
  return true;
}

// A record's persona is what the NPC is told about itself the next time you meet. Empty text is refused (the record would lose who it is).
function setPersona(data, id, text) {
  const r = data.records.find((x) => x.id === id);
  const p = String(text == null ? '' : text).replace(/[\t\r\n]+/g, ' ').replace(/ {2,}/g, ' ').trim().slice(0, 700);
  if (!r || !p) throw new Error('A persona cannot be empty.');
  if (r.persona === p) return false;
  r.persona = p;
  return true;
}

function deleteSpot(data, index) {
  if (index < 0 || index >= data.spots.length) return false;
  data.spots.splice(index, 1);
  return true;
}

// The page's view of a record: what a person wants to read.
function describeRecord(r, nowSeconds) {
  return {
    id: r.id, persona: r.persona || '', mood: r.mood || 'neutral', male: !!r.male, scenes: r.scenes || 0, turns: r.turns || 0,
    talkSeconds: r.talk || 0, tags: r.tags || [], created: r.created || 0, seen: r.seen || 0, respawns: r.respawns || 0,
    street: r.street || '', place: r.place || '', hour: r.ah, model: r.model || '', speaker: r.speaker || '',
    ageSeconds: r.seen ? Math.max(0, nowSeconds - r.seen) : null,
    notes: (r.notes || []).map((n) => ({ at: n.at, weight: n.w || 1, text: n.text })),
  };
}

// VoiceCity.memory.txt: "<kind>\t<unix time>\t<where>\t<text>[\t<x> <y>]".
function parseChronicle(text) {
  const lines = [];
  for (const raw of String(text).split(/\r?\n/)) {
    if (!raw || raw.startsWith('#')) continue;
    const p = raw.split('\t');
    if (p.length < 4) continue;
    lines.push({ kind: p[0], at: Number(p[1]) || 0, where: p[2], text: p[3], pos: p[4] || '' });
  }
  return lines;
}

function serializeChronicle(lines) {
  return lines.map((l) => [l.kind, l.at, l.where, l.text, ...(l.pos ? [l.pos] : [])].join('\t')).join('\n') + (lines.length ? '\n' : '');
}

module.exports = { parseRoster, serializeRoster, deleteRecord, deleteNote, setPersona, deleteSpot, describeRecord, parseChronicle, serializeChronicle };
