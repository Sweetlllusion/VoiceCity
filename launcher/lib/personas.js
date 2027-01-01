'use strict';
// VoiceCity.personas.txt: "<voice 8 hex><tab><persona>", one a line, '#' lines are comments (voices.cpp personaOf reads it once at the first
// use). The file is edited here without losing anything it holds: comments, unknown lines and the order stay as they were; a changed
// persona replaces its line, a new one is appended. VoiceCity.voiceprofiles.jsonl (tools/voice-profiles.py) says what was measured of
// each voice (sex, age, roles, lines it says), which is what a person needs to write a persona for it.

const MAX_PERSONA = 700;

const isVoice = (s) => /^[0-9a-f]{1,8}$/i.test(s);
const normVoice = (s) => String(s).toLowerCase().padStart(8, '0');

// One line of text, no tabs, no extra blanks: what the plugin can read back.
function clean(text) {
  return String(text == null ? '' : text).replace(/[\t\r\n]+/g, ' ').replace(/ {2,}/g, ' ').trim().slice(0, MAX_PERSONA);
}

// -> { items: [{ raw } | { voice, persona }], eol }
function parse(text) {
  const eol = /\r\n/.test(text) ? '\r\n' : '\n';
  const items = [];
  const lines = String(text).split(/\r?\n/);
  if (lines.length && lines[lines.length - 1] === '') lines.pop();
  for (const raw of lines) {
    if (!raw.trim() || raw.startsWith('#')) { items.push({ raw }); continue; }
    let cut = raw.indexOf('\t');
    if (cut < 0) cut = raw.indexOf(' ');
    const voice = cut > 0 ? raw.slice(0, cut) : '';
    const persona = cut > 0 ? clean(raw.slice(cut + 1)) : '';
    if (isVoice(voice) && persona) items.push({ voice: normVoice(voice), persona });
    else items.push({ raw });
  }
  return { items, eol };
}

function serialize(doc) {
  const out = doc.items.map((i) => (i.raw !== undefined ? i.raw : `${i.voice}\t${i.persona}`));
  return out.length ? out.join(doc.eol) + doc.eol : '';
}

function get(doc, voice) {
  const v = normVoice(voice);
  const it = doc.items.find((i) => i.voice === v);
  return it ? it.persona : '';
}

// Sets (or, for an empty text, removes) the persona of a voice. Returns true when the document changed.
function set(doc, voice, text) {
  if (!isVoice(String(voice))) throw new Error(`${voice} is not a voice id (up to 8 hex digits)`);
  const v = normVoice(voice), p = clean(text);
  const at = doc.items.findIndex((i) => i.voice === v);
  if (!p) {
    if (at < 0) return false;
    doc.items.splice(at, 1);
    return true;
  }
  if (at >= 0) {
    if (doc.items[at].persona === p) return false;
    doc.items[at].persona = p;
    return true;
  }
  doc.items.push({ voice: v, persona: p });
  return true;
}

// VoiceCity.voiceprofiles.jsonl -> Map voice -> what was measured. Lines that are not JSON are skipped.
function profiles(text) {
  const map = new Map();
  for (const raw of String(text).split(/\r?\n/)) {
    if (!raw.trim()) continue;
    let o;
    try { o = JSON.parse(raw); } catch { continue; }
    if (!o || !isVoice(String(o.voice || ''))) continue;
    map.set(normVoice(o.voice), {
      sex: o.sex === 'male' || o.sex === 'female' ? o.sex : '',
      age: Number.isFinite(o.age) && o.age > 0 ? Math.round(o.age) : 0,
      roles: Array.isArray(o.roles) ? o.roles.map(String).slice(0, 6) : [],
      signature: Array.isArray(o.signature) ? o.signature.map(String).slice(0, 6) : [],
      hostile: Number.isFinite(o.hostile_share) ? o.hostile_share : null,
      profanity: Number.isFinite(o.profanity) ? o.profanity : null,
      spanish: Number.isFinite(o.spanish) ? o.spanish : null,
      hasRef: !!o.has_ref,
    });
  }
  return map;
}

module.exports = { parse, serialize, get, set, profiles, clean, isVoice, normVoice, MAX_PERSONA };
