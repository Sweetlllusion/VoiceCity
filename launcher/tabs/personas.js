'use strict';
// PERSONAS: who each voice is (VoiceCity.personas.txt: one persona per voice, read by the plugin once at its first use). Every measured
// voice is listed with what was measured of it (sex, age, trades, lines it says) so a persona can be written for it; a voice with no persona
// gets an invented one in the game. Edits wait in the save bar; saving rewrites only the lines that changed and keeps a copy of the original.

Tabs.personas = (() => {
  let view = null;
  const edits = new Map();   // voice -> text (only where it differs from the file)
  const PAGE = 60;
  let shown = PAGE;

  async function load() {
    const v = await window.launcher.tab('personas');
    if (!v || v.ok === false) return;
    view = v;
    prune();
    draw();
  }

  // An edit that now equals the file is no edit.
  function prune() {
    for (const [voice, text] of [...edits]) {
      const row = view.voices.find((r) => r.voice === voice);
      if (!row || row.persona === text) edits.delete(voice);
    }
  }

  const clean = (t) => t.replace(/[\t\r\n]+/g, ' ').replace(/ {2,}/g, ' ').trim();
  const current = (r) => (edits.has(r.voice) ? edits.get(r.voice) : r.persona);

  function matches(r) {
    const f = UI.$('peFilter').value, sex = UI.$('peSex').value, q = UI.$('peSearch').value.trim().toLowerCase();
    if (f === 'with' && !r.persona) return false;
    if (f === 'without' && r.persona) return false;
    if (f === 'edited' && !edits.has(r.voice)) return false;
    if (sex && r.sex !== sex) return false;
    if (!q) return true;
    return [r.voice, current(r), r.roles.join(' '), r.sex, r.signature.join(' ')].join(' ').toLowerCase().includes(q);
  }

  function refreshBar() {
    const n = edits.size;
    UI.$('peText').textContent = n ? `${n} persona${n === 1 ? '' : 's'} changed, not saved yet.` : 'No changes.';
    UI.$('peSave').disabled = !n;
    UI.$('peRevert').disabled = !n;
    UI.$('peText').parentElement.classList.toggle('dirty', n > 0);
  }

  function card(r) {
    const box = UI.h('textarea', { spellcheck: 'false', rows: 3, placeholder: 'No persona: the game invents one for this voice. Write one here.' });
    box.value = current(r);
    const el = UI.h('section', { class: 'persona-card' });
    const mark = () => el.classList.toggle('edited', edits.has(r.voice));
    box.addEventListener('input', () => {
      const t = clean(box.value);
      if (t === r.persona) edits.delete(r.voice); else edits.set(r.voice, t);
      mark();
      refreshBar();
    });
    const says = r.signature.length
      ? UI.h('details', {}, UI.h('summary', {}, 'What this voice says'), UI.h('ul', {}, r.signature.map((s) => UI.h('li', {}, s))))
      : null;
    el.append(
      UI.h('header', {},
        UI.h('code', {}, r.voice),
        r.sex ? UI.h('span', { class: 'pill ' + (r.sex === 'female' ? 'mood' : '') }, r.sex) : null,
        r.age ? UI.h('span', { class: 'pill' }, `about ${r.age}`) : null,
        ...r.roles.map((x) => UI.h('span', { class: 'pill act' }, x)),
        r.hasRef ? UI.h('span', { class: 'pill', title: 'A reference recording exists: this voice can speak free words' }, 'can be cloned') : null,
        UI.h('span', { class: 'end' }, ''),
        r.persona || edits.has(r.voice) ? UI.h('button', { title: 'Remove the persona: the game invents one again', onclick: () => { edits.set(r.voice, ''); box.value = ''; if (!r.persona) edits.delete(r.voice); mark(); refreshBar(); } }, 'Clear') : null),
      box, says);
    mark();
    return el;
  }

  function draw() {
    const b = UI.$('peBanner');
    b.classList.add('on');
    b.textContent = view.profilesExist
      ? 'The plugin reads this file once, when the game starts, so a saved change applies at the next start. A ped\'s manner and what is on its mind are added after the persona, unless the text contains "Manner:". Someone already remembered (Memory tab) keeps the persona saved in their record.'
      : 'VoiceCity.voiceprofiles.jsonl is missing, so only voices that already have a persona are listed.';
    UI.clear(UI.$('peStats')).append(
      UI.h('span', { class: 'stat' }, UI.h('b', {}, view.withPersona), 'voices with a persona'),
      UI.h('span', { class: 'stat' }, UI.h('b', {}, view.without), 'without one'));
    const list = UI.clear(UI.$('peList'));
    const rows = view.voices.filter(matches);
    if (!view.voices.length) {
      list.append(UI.h('div', { class: 'empty' }, UI.h('b', {}, 'No personas file yet.'), UI.h('br'), `Expected at ${view.file}`));
    }
    rows.slice(0, shown).forEach((r) => list.append(card(r)));
    if (rows.length > shown) list.append(UI.h('button', { class: 'more', onclick: () => { shown += PAGE; draw(); } }, `Show more (${rows.length - shown} left)`));
    if (view.voices.length && !rows.length) list.append(UI.h('div', { class: 'empty' }, 'Nothing matches.'));
    refreshBar();
  }

  async function save() {
    const changes = {};
    for (const [voice, text] of edits) changes[voice] = text;
    const r = await UI.call('savePersonas', changes);
    if (r && r.ok) {
      edits.clear();
      view = r.view;
      draw();
      UI.toast(r.changed ? `Saved ${r.changed} persona${r.changed === 1 ? '' : 's'}. They apply when the game next starts.` : 'Nothing to save.');
    }
  }

  return {
    init() {
      UI.$('peSave').addEventListener('click', save);
      UI.$('peRevert').addEventListener('click', () => { edits.clear(); draw(); });
      for (const id of ['peFilter', 'peSex']) UI.$(id).addEventListener('change', () => { shown = PAGE; draw(); });
      UI.$('peSearch').addEventListener('input', () => { shown = PAGE; draw(); });
    },
    show() { load(); },
  };
})();
