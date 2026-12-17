'use strict';
// ViceVersa.prompts.txt (prompts.cpp): "[section]" headings, one line each, '#' comments. prompts.defaults.txt (at the repo root, written by
// llmtest --write-prompt-defaults) is the built-in text in the same format. The Prompts tab shows the defaults and writes only what differs.

function parse(text) {
  const order = [];
  const sections = {};
  const comments = {};
  let section = null;
  let pending = [];
  for (const raw of String(text).split(/\r?\n/)) {
    const line = raw.trim();
    const m = line.match(/^\[([^\]]+)\]$/);
    if (m) {
      section = m[1].trim();
      if (!sections[section]) { sections[section] = []; order.push(section); }
      comments[section] = pending.filter(Boolean).join(' ');
      pending = [];
      continue;
    }
    if (line.startsWith('#')) { pending.push(line.replace(/^#\s?/, '')); continue; }
    if (!line) { pending = []; continue; }
    if (section) sections[section].push(line);
  }
  return { order, sections, comments };
}

// The text of a prompts file that holds the sections of `edited` ({name: [lines]}) that differ from `defaults` and have a line.
function serialize(defaults, edited) {
  const out = ['# ViceVersa.prompts.txt: written by the launcher\'s Prompts tab. A section here replaces the built-in one; delete it to go back.'];
  for (const name of defaults.order) {
    const mine = (edited[name] || []).map((l) => l.trim()).filter((l) => l && !l.startsWith('#'));
    const base = defaults.sections[name] || [];
    if (!mine.length) continue;
    if (mine.length === base.length && mine.every((l, i) => l === base[i])) continue;
    out.push('', `[${name}]`, ...mine);
  }
  return out.join('\n') + '\n';
}

module.exports = { parse, serialize };
