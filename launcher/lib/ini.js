'use strict';
// ViceVersa.llm.ini as the plugin reads it: key=value lines, '#' comments, a later line of the same key wins. These functions work on the
// text, so what the user wrote by hand (comments, order, line endings) stays.

const LIVE = /^\s*([A-Za-z0-9_]+)\s*=\s*(.*?)\s*$/;

// The ini as a map. A later line of a key wins, as it does in the plugin.
function parse(text) {
  const map = {};
  for (const line of String(text).split(/\r?\n/)) {
    if (/^\s*[#;]/.test(line)) continue;
    const m = line.match(LIVE);
    if (m) map[m[1]] = m[2];
  }
  return map;
}

function clean(value) {
  return String(value).replace(/[\r\n]+/g, ' ').trim();
}

const MARK = '# --- added by the launcher (Settings tab) ---';

// `changes`: { key: value } (null removes the key's live lines). Every live line of a changed key gets the new value (so the first and
// the last agree); keys not in the file are appended under one comment. Returns the new text, in the file's own line ending.
function update(text, changes) {
  const eol = /\r\n/.test(text) ? '\r\n' : '\n';
  const lines = String(text).split(/\r?\n/);
  if (lines.length && lines[lines.length - 1] === '') lines.pop();
  const done = new Set();
  const out = [];
  for (const line of lines) {
    const m = /^\s*[#;]/.test(line) ? null : line.match(LIVE);
    if (m && Object.prototype.hasOwnProperty.call(changes, m[1])) {
      const v = changes[m[1]];
      done.add(m[1]);
      if (v === null || v === undefined) continue;  // removed
      out.push(`${m[1]}=${clean(v)}`);
    } else {
      out.push(line);
    }
  }
  const added = Object.keys(changes).filter((k) => !done.has(k) && changes[k] !== null && changes[k] !== undefined);
  if (added.length) {
    if (!out.includes(MARK)) out.push(MARK);
    for (const k of added) out.push(`${k}=${clean(changes[k])}`);
  }
  return out.join(eol) + eol;
}

module.exports = { parse, update, MARK };
