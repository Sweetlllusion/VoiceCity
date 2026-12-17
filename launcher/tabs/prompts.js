'use strict';
// PROMPTS: the words of the prompts that are meant to be tuned (ViceVersa.prompts.txt; the built-in text is prompts.defaults.txt). Each section
// is a text box, one entry a line. Only sections that differ from the built-in ones are written, so the file stays small; a section back at its
// default is dropped, and the plugin uses the built-in text for it.

Tabs.prompts = (() => {
  let view = null;
  const boxes = {};  // section name -> textarea

  async function load() {
    const v = await window.launcher.tab('prompts');
    if (!v || v.ok === false) return;
    view = v;
    draw();
  }

  const linesOf = (box) => box.value.split(/\r?\n/).map((l) => l.trim()).filter((l) => l && !l.startsWith('#'));
  const same = (a, b) => a.length === b.length && a.every((l, i) => l === b[i]);

  function dirtyCount() {
    return view.sections.filter((s) => boxes[s.name] && !same(linesOf(boxes[s.name]), s.lines)).length;
  }

  function refresh() {
    const n = dirtyCount();
    UI.$('prText').textContent = n ? `${n} section${n === 1 ? '' : 's'} not saved yet.` : 'No changes.';
    UI.$('prSave').disabled = !n;
    UI.$('prRevert').disabled = !n;
    UI.$('prText').parentElement.classList.toggle('dirty', n > 0);
    for (const s of view.sections) {
      const card = boxes[s.name].closest('.prompt');
      const differsFromBuiltin = !same(linesOf(boxes[s.name]), s.defaults);
      card.classList.toggle('edited', differsFromBuiltin);
      card.querySelector('.state').textContent = differsFromBuiltin ? 'differs from the built-in text' : 'built-in text';
    }
  }

  function draw() {
    const list = UI.clear(UI.$('prList'));
    const b = UI.$('prBanner');
    b.classList.add('on');
    b.textContent = view.defaultsMissing
      ? 'prompts.defaults.txt is missing: run llmtest --write-prompt-defaults prompts.defaults.txt, then reopen this tab.'
      : 'One entry per line. An empty list means the built-in text. A change applies when the game starts or after a reload (Insert). Needs prompts_file=1 in Settings (the default).';
    for (const k of Object.keys(boxes)) delete boxes[k];
    for (const s of view.sections) {
      const box = UI.h('textarea', { spellcheck: 'false', rows: Math.min(14, Math.max(4, s.lines.length + 1)) });
      box.value = s.lines.join('\n');
      box.addEventListener('input', refresh);
      boxes[s.name] = box;
      list.append(UI.h('section', { class: 'prompt' },
        UI.h('header', {}, UI.h('h3', {}, s.name), UI.h('span', { class: 'state end' }, ''),
          UI.h('button', { onclick: () => { box.value = s.defaults.join('\n'); refresh(); } }, 'Use the built-in text')),
        UI.h('p', {}, s.comment), box));
    }
    refresh();
  }

  async function save() {
    const edited = {};
    for (const s of view.sections) edited[s.name] = linesOf(boxes[s.name]);
    const r = await UI.call('savePrompts', edited);
    if (r && r.ok) {
      view = r.view;
      draw();
      UI.toast(r.changed ? `Saved ${r.changed} section${r.changed === 1 ? '' : 's'} to ViceVersa.prompts.txt.` : 'Back to the built-in text: the prompts file is removed.');
    }
  }

  return {
    init() {
      UI.$('prSave').addEventListener('click', save);
      UI.$('prRevert').addEventListener('click', () => view && draw());
    },
    show() { load(); },
  };
})();
