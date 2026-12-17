'use strict';
// settings.schema.json (at the repo root) is the one list of the plugin's ini keys. This turns it into what the Settings tab needs: the
// groups with each key's current value, and the ini text for a change, checked against the key's type and range.

const fs = require('fs');

function load(file) {
  return JSON.parse(fs.readFileSync(file, 'utf8'));
}

function all(schema) {
  return schema.groups.flatMap((g) => g.settings);
}

function find(schema, key) {
  return all(schema).find((s) => s.key === key);
}

// The value an ini map gives for a setting, in its own type (the default when the file does not say).
function valueOf(setting, map) {
  const raw = Object.prototype.hasOwnProperty.call(map, setting.key) ? map[setting.key] : String(setting.default);
  return fromText(setting, raw);
}

function fromText(setting, raw) {
  switch (setting.type) {
    case 'bool': { const n = parseInt(raw, 10); return Number.isFinite(n) ? (n !== 0 ? 1 : 0) : (raw === 'true' ? 1 : 0); }  // as the plugin's atoi
    case 'int': { const n = parseInt(raw, 10); return Number.isFinite(n) ? n : setting.default; }
    case 'float': { const n = parseFloat(raw); return Number.isFinite(n) ? n : setting.default; }
    default: return String(raw);
  }
}

// A value from the page, as the text for the ini; throws when it is not acceptable. Numbers are clamped to the key's range.
function toText(setting, value) {
  if (setting.managed) throw new Error(`${setting.key} is set by the Play tab`);
  switch (setting.type) {
    case 'bool': return value && value !== '0' ? '1' : '0';
    case 'int': case 'float': {
      let n = Number(value);
      if (!Number.isFinite(n)) throw new Error(`${setting.key}: not a number`);
      if (setting.type === 'int') n = Math.round(n);
      if (setting.min !== undefined) n = Math.max(setting.min, n);
      if (setting.max !== undefined) n = Math.min(setting.max, n);
      return String(n);
    }
    case 'select':
      if (!setting.options.includes(String(value))) throw new Error(`${setting.key}: not one of ${setting.options.join(', ')}`);
      return String(value);
    default: {
      const t = String(value).replace(/[\r\n]+/g, ' ').trim();
      if (t.length > 150) throw new Error(`${setting.key}: too long for the ini (150 characters)`);
      return t;
    }
  }
}

// The groups for the page: each setting with its current value and whether what it requires is on.
function view(schema, map) {
  const values = {};
  for (const s of all(schema)) values[s.key] = valueOf(s, map);
  return {
    groups: schema.groups.map((g) => ({
      ...g,
      settings: g.settings.map((s) => ({
        ...s,
        secret: !!s.secret,
        value: s.secret ? '' : values[s.key],
        blocked: (s.requires || []).filter((r) => !values[r]),
        changed: Object.prototype.hasOwnProperty.call(map, s.key) && String(map[s.key]) !== String(s.default),
      })),
    })),
  };
}

module.exports = { load, all, find, valueOf, fromText, toText, view };
