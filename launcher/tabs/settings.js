'use strict';
// SETTINGS: every key of VoiceCity.llm.ini (settings.schema.json has the list and the text). Changes are held on the page until "Save to the ini";
// the ini is then edited in place (comments and order stay), and the plugin reads it when the game starts or after a reload (Insert).

Tabs.settings = (() => {
  let view = null;
  const pending = {};  // key -> value (in the setting's own type), only where it differs from what the ini says now

  const FEATURES = ['long_term_memory', 'respawn_npcs', 'arrival', 'speak_first', 'reflection', 'gossip', 'extra_context', 'fallback_lines'];
  const PRESETS = {
    presetSafe: Object.fromEntries(FEATURES.map((k) => [k, 0])),
    presetMemory: { long_term_memory: 1, reflection: 1, gossip: 1, extra_context: 1, fallback_lines: 1, respawn_npcs: 0, arrival: 0, speak_first: 0 },
    presetWorld: Object.fromEntries(FEATURES.map((k) => [k, 1])),
  };

  const all = () => view.groups.flatMap((g) => g.settings);
  const current = (s) => (Object.prototype.hasOwnProperty.call(pending, s.key) ? pending[s.key] : s.value);

  function set(s, value) {
    if (String(value) === String(s.value)) delete pending[s.key];
    else pending[s.key] = value;
  }

  async function load() {
    const v = await window.launcher.tab('settings');
    if (!v || v.ok === false) return;
    view = v;
    draw();
  }

  function control(s) {
    const v = current(s);
    const off = !!s.managed;
    if (s.type === 'bool') {
      const input = UI.h('input', { type: 'checkbox', checked: !!Number(v), disabled: off });
      input.addEventListener('change', () => { set(s, input.checked ? 1 : 0); draw(); });
      return UI.h('label', { class: 'switch' }, input, UI.h('span', { class: 'slider' }));
    }
    if (s.type === 'int' || s.type === 'float') {
      const input = UI.h('input', { type: 'number', value: v, min: s.min, max: s.max, step: s.type === 'float' ? 0.05 : 1, disabled: off });
      input.addEventListener('change', () => {
        let n = Number(input.value);
        if (!Number.isFinite(n)) n = s.default;
        n = Math.min(s.max, Math.max(s.min, n));
        if (s.type === 'int') n = Math.round(n);
        input.value = n;
        set(s, n);
        draw();
      });
      return UI.h('span', { class: 'control' }, input, s.unit ? UI.h('span', { class: 'unit' }, s.unit) : null);
    }
    if (s.type === 'select') {
      const sel = UI.h('select', { disabled: off }, s.options.map((o) => UI.h('option', { value: o, selected: String(o) === String(v) }, o || '(not set)')));
      sel.addEventListener('change', () => { set(s, sel.value); draw(); });
      return sel;
    }
    const input = UI.h('input', { type: 'text', value: s.secret ? '' : v, placeholder: s.secret ? '(hidden)' : '', disabled: off });
    input.addEventListener('change', () => { set(s, input.value); draw(); });
    return input;
  }

  function row(s) {
    const effective = {};
    for (const x of all()) effective[x.key] = Number(current(x));
    const blocked = (s.requires || []).filter((r) => !effective[r]);
    const edited = Object.prototype.hasOwnProperty.call(pending, s.key);
    const badges = UI.h('div', { class: 'badges' },
      edited ? UI.h('span', { class: 'badge changed' }, 'edited') : (s.changed ? UI.h('span', { class: 'badge changed' }, 'not default') : null),
      !s.tested ? UI.h('span', { class: 'badge warn', title: 'Not seen working in the game yet' }, 'untested') : null,
      blocked.length ? UI.h('span', { class: 'badge need', title: 'Switch these on first' }, `needs ${blocked.join(', ')}`) : null,
      s.managed ? UI.h('span', { class: 'badge', title: 'Set by the cards on the Play tab' }, 'Play tab') : null,
      UI.h('span', { class: 'badge since' }, s.since),
      (edited || s.changed) && !s.managed
        ? UI.h('button', { class: 'reset', title: `Back to ${s.default === '' ? 'empty' : s.default}`, onclick: () => { set(s, s.default); draw(); } }, 'reset') : null);
    return UI.h('div', { class: 'setting' + (blocked.length ? ' blocked' : '') + (edited ? ' edited' : '') },
      UI.h('div', { class: 'control' }, control(s)),
      UI.h('div', { class: 'what' }, UI.h('b', {}, s.title), UI.h('span', {}, s.help), UI.h('span', {}, s.key)),
      badges);
  }

  function draw() {
    const q = UI.$('setSearch').value.trim().toLowerCase();
    const list = UI.$('setList');
    const top = list.scrollTop;
    UI.clear(list);
    for (const g of view.groups) {
      const shown = g.settings.filter((s) => !q || `${s.key} ${s.title} ${s.help}`.toLowerCase().includes(q));
      if (!shown.length) continue;
      list.append(UI.h('section', { class: 'group' },
        UI.h('header', {}, UI.h('h3', {}, g.title), UI.h('p', {}, g.blurb)),
        shown.map(row)));
    }
    list.scrollTop = top;
    const n = Object.keys(pending).length;
    UI.$('saveText').textContent = n ? `${n} change${n === 1 ? '' : 's'} not saved yet.` : 'No changes.';
    UI.$('saveBar').classList.toggle('dirty', n > 0);
    UI.$('setSave').disabled = !n;
    UI.$('setRevert').disabled = !n;
    const b = UI.$('setBanner');
    b.classList.toggle('on', true);
    b.classList.add('info');
    b.textContent = (window.gameRunning ? 'The game is running: ' : '') +
      'a saved change applies when the game starts, or after a reload (Insert). New features are OFF until you switch them on here.' +
      (view.exists ? '' : ' (There is no ini yet: it is made on the first start.)');
  }

  async function save() {
    const r = await UI.call('saveSettings', { ...pending });
    if (r && r.ok) {
      for (const k of Object.keys(pending)) delete pending[k];
      view = r.view;
      draw();
      UI.toast('Saved to the ini. It applies at the game\'s next start or after a reload (Insert).');
    }
  }

  return {
    init() {
      UI.$('setSearch').addEventListener('input', () => view && draw());
      UI.$('setSave').addEventListener('click', save);
      UI.$('setRevert').addEventListener('click', () => { for (const k of Object.keys(pending)) delete pending[k]; draw(); });
      for (const [id, values] of Object.entries(PRESETS)) {
        UI.$(id).addEventListener('click', () => {
          if (!view) return;
          for (const [k, v] of Object.entries(values)) {
            const s = all().find((x) => x.key === k);
            if (s) set(s, v);
          }
          draw();
        });
      }
    },
    show() { load(); },
  };
})();
