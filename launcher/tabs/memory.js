'use strict';
// MEMORY, in two views that are kept apart on purpose:
//   People: who remembers you. The roster (ViceVersa.roster.jsonl, long_term_memory=1): one record per NPC you finished a scene with, and
//           the notes of the story characters (ViceVersa.memory.txt lines "char:<name>").
//   Places: what happened where. Street rumours (ViceVersa.memory.txt "street" lines: a place, a time, a position) and the spots where
//           people were seen (the roster's spots, where a respawned NPC may come back). A rumour belongs to no one: whoever you talk to
//           later may have heard of it, by distance and age.
// Reading is always possible; changes are refused (by the main process too) while the game runs, because the plugin owns the files then.

Tabs.memory = (() => {
  let data = null, selected = null, editing = null, view = 'people';  // selected: 'npc:<id>' or 'char:<name>'; editing: a record id

  async function load() {
    const d = await window.launcher.tab('memory');
    if (!d || d.ok === false) return;
    data = d;
    draw();
  }

  async function op(o, sure) {
    if (sure && !window.confirm(sure)) return;
    const r = await UI.call('memoryOp', o);
    if (r && r.memory) { data = r.memory; draw(); if (r.ok) UI.toast('Done.'); }
    return r;
  }

  const when = (sec) => (sec ? new Date(sec * 1000).toLocaleString() : '');
  const nowSec = () => Math.floor(Date.now() / 1000);
  const isChar = (l) => l.kind.startsWith('char:');
  const charName = (l) => l.kind.slice(5);
  const plural = (n, w) => `${n} ${w}${n === 1 ? '' : 's'}`;

  // The story characters that have notes: [{ name, notes: [chronicle line] oldest first }]
  function characters() {
    const by = new Map();
    for (const l of data.chronicle) if (isChar(l)) { const n = charName(l); if (!by.has(n)) by.set(n, []); by.get(n).push(l); }
    return [...by].map(([name, notes]) => ({ name, notes })).sort((a, b) => b.notes[b.notes.length - 1].at - a.notes[a.notes.length - 1].at);
  }
  const rumours = () => data.chronicle.filter((l) => !isChar(l));

  // ---- People ----------------------------------------------------------------------------------------------------------------------
  function npcDetail(box, r) {
    const locked = data.locked;
    box.append(UI.h('h3', {}, `${UI.nameOf(r.persona)}  ·  record ${r.id}`));
    box.append(UI.h('div', { class: 'sub' }, 'A remembered NPC: only this person knows what is listed here. Street rumours are under Places.'));
    if (editing === r.id) {
      const text = UI.h('textarea', { rows: 4, spellcheck: 'false', id: 'memPersonaBox' });
      text.value = r.persona;
      box.append(text, UI.h('div', { class: 'bar-buttons left' },
        UI.h('button', { class: 'primary', onclick: async () => { const res = await op({ type: 'setPersona', id: r.id, persona: text.value }); if (res && !res.error) { editing = null; draw(); } } }, 'Save persona'),
        UI.h('button', { onclick: () => { editing = null; draw(); } }, 'Cancel')),
        UI.h('div', { class: 'end' }, 'This is what the NPC is told about itself the next time you meet. Keep "Manner: ..." if you want its manner kept.'));
    } else {
      box.append(UI.h('div', { class: 'persona' }, r.persona),
        UI.h('div', { class: 'bar-buttons left' },
          UI.h('button', { disabled: locked, title: locked ? 'The game is running' : 'Change who this NPC is', onclick: () => { editing = r.id; draw(); } }, 'Edit persona')));
    }
    box.append(UI.h('div', { class: 'tagrow' },
      UI.h('span', { class: 'pill mood' }, `ended ${r.mood}`),
      UI.h('span', { class: 'pill' }, `${plural(r.scenes, 'scene')}, ${r.turns} turns, ${UI.duration(r.talkSeconds)} talking`),
      UI.h('span', { class: 'pill' }, `seen ${UI.ago(r.ageSeconds)}`),
      r.respawns ? UI.h('span', { class: 'pill act' }, `came back ${r.respawns}×`) : null,
      r.street ? UI.h('span', { class: 'pill' }, `met on ${r.street}`) : null,
      ...r.tags.map((t) => UI.h('span', { class: 'pill act' }, t))));
    box.append(UI.h('h4', {}, `What this NPC remembers (${r.notes.length})`));
    if (!r.notes.length) box.append(UI.h('div', { class: 'end' }, 'Nothing yet.'));
    r.notes.forEach((n, i) => {
      box.append(UI.h('div', { class: 'note' + (n.weight >= 3 ? ' heavy' : '') },
        UI.h('div', { class: 'when', title: when(n.at) }, UI.ago(nowSec() - n.at)),
        UI.h('div', { class: 'text' }, n.text),
        UI.h('button', { disabled: locked, title: 'Forget this', onclick: () => op({ type: 'deleteNote', id: r.id, index: i }) }, '✕')));
    });
    box.append(UI.h('div', { class: 'bar-buttons left' },
      UI.h('button', { class: 'danger', disabled: locked, onclick: () => op({ type: 'deleteRecord', id: r.id }, `Forget ${UI.nameOf(r.persona)} completely?`) }, 'Forget this NPC')));
    box.append(UI.h('div', { class: 'end' }, `model ${r.model}  ·  speaker ${r.speaker}`));
  }

  function charDetail(box, c) {
    const locked = data.locked;
    box.append(UI.h('h3', {}, `${c.name}  ·  story character`));
    box.append(UI.h('div', { class: 'sub' }, 'What the game keeps of your talks with this character. Only they are told these; it is not gossip, and it does not spread.'));
    box.append(UI.h('h4', {}, `Notes (${c.notes.length})`));
    for (const l of c.notes.slice().reverse()) {
      box.append(UI.h('div', { class: 'note' },
        UI.h('div', { class: 'when', title: when(l.at) }, UI.ago(nowSec() - l.at)),
        UI.h('div', { class: 'text' }, l.text),
        UI.h('button', { disabled: locked, title: 'Forget this', onclick: () => op({ type: 'chronicleDelete', index: l.index }) }, '✕')));
    }
    box.append(UI.h('div', { class: 'bar-buttons left' },
      UI.h('button', { class: 'danger', disabled: locked, onclick: () => op({ type: 'chronicleClearCharacter', name: c.name }, `Forget everything ${c.name} knows about you?`) }, `Forget ${c.name}'s notes`)));
  }

  function people() {
    const list = UI.clear(UI.$('memList')), box = UI.clear(UI.$('memDetail'));
    const chars = characters();
    list.append(UI.h('h4', {}, `Remembered NPCs (${data.records.length})`));
    if (!data.records.length) {
      list.append(UI.h('div', { class: 'empty' }, UI.h('b', {}, 'Nobody is remembered yet.'), UI.h('br'),
        'Switch on long_term_memory in Settings, then talk to someone: each NPC you finish a scene with gets a record here.'));
    }
    for (const r of data.records) {
      const key = `npc:${r.id}`;
      list.append(UI.h('div', { class: 'npc' + (key === selected ? ' on' : ''), onclick: () => { selected = key; draw(); } },
        UI.h('b', {}, UI.nameOf(r.persona)),
        UI.h('span', {}, `${r.mood} · ${plural(r.scenes, 'scene')} · ${UI.ago(r.ageSeconds)}${r.street ? ' · ' + r.street : ''}`)));
    }
    list.append(UI.h('h4', {}, `Story characters (${chars.length})`));
    if (!chars.length) list.append(UI.h('div', { class: 'end' }, 'No notes kept about any story character yet.'));
    for (const c of chars) {
      const key = `char:${c.name}`;
      list.append(UI.h('div', { class: 'npc char' + (key === selected ? ' on' : ''), onclick: () => { selected = key; draw(); } },
        UI.h('b', {}, c.name),
        UI.h('span', {}, `${plural(c.notes.length, 'note')} · last ${UI.ago(nowSec() - c.notes[c.notes.length - 1].at)}`)));
    }
    const rec = selected && selected.startsWith('npc:') ? data.records.find((r) => `npc:${r.id}` === selected) : null;
    const ch = selected && selected.startsWith('char:') ? chars.find((c) => `char:${c.name}` === selected) : null;
    if (rec) npcDetail(box, rec);
    else if (ch) charDetail(box, ch);
    else box.append(UI.h('div', { class: 'empty' }, UI.h('b', {}, 'Pick someone on the left.'), UI.h('br'),
      'This view is about people: what each NPC, or each story character, remembers about you. What happened on a street, and where people were seen, is under Places.'));
  }

  // ---- Places ----------------------------------------------------------------------------------------------------------------------
  function placesView() {
    const box = UI.clear(UI.$('memPlaces'));
    const g = data.gossip, windowSec = data.windowMinutes * 60, locked = data.locked, now = nowSec();
    box.append(UI.h('div', { class: 'explain' },
      UI.h('b', {}, 'Places are not people. '),
      'A rumour is made when, during a conversation, you fight, shoot, pull a weapon or scare the person into running. It is stored with the street and where you stood, and it belongs to no one. ',
      'Whoever you talk to afterwards may have heard of it, and only within the last ', UI.h('b', {}, plural(data.windowMinutes, 'minute')), ' (memory_minutes). ',
      g.on
        ? ['Gossip is ', UI.h('b', {}, 'on'), `: a rumour spreads from where it happened (25 m plus 0.6 m a second, up to ${g.radius} m), and the farther it went, the vaguer it is.`]
        : ['Gossip is ', UI.h('b', {}, 'off'), ': a passer-by on the same street always hears it, one on another street about a quarter of the time.']));

    // Street rumours, grouped by street.
    const all = rumours().slice().reverse();
    box.append(UI.h('h4', {}, `Street rumours (${all.length}) · ViceVersa.memory.txt`));
    if (!all.length) box.append(UI.h('div', { class: 'end' }, 'No rumours yet. One is made when you do something violent during a conversation.'));
    const groups = new Map();
    for (const l of all) { const k = l.where || ''; if (!groups.has(k)) groups.set(k, []); groups.get(k).push(l); }
    for (const [street, lines] of groups) {
      const grp = UI.h('div', { class: 'streetgroup' }, UI.h('h5', {}, street || 'No street named'));
      for (const l of lines) {
        const age = now - l.at, told = age <= windowSec;
        const pills = [
          told ? UI.h('span', { class: 'pill act' }, `still told for ${UI.duration(Math.max(0, windowSec - age))}`) : UI.h('span', { class: 'pill' }, 'too old to be told; only kept in the file'),
        ];
        if (told && g.on) pills.push(UI.h('span', { class: 'pill' }, l.pos ? `reaches about ${Math.round(Math.min(g.radius, 25 + 0.6 * Math.max(0, age)))} m from where it happened, by now` : 'no position: only its own street hears it'));
        grp.append(UI.h('div', { class: 'note' + (told ? '' : ' old') },
          UI.h('div', { class: 'when', title: when(l.at) }, UI.ago(age)),
          UI.h('div', { class: 'text' }, l.text, UI.h('div', { class: 'pills' }, pills)),
          UI.h('button', { disabled: locked, title: 'Forget this', onclick: () => op({ type: 'chronicleDelete', index: l.index }) }, '✕')));
      }
      box.append(grp);
    }

    // The spots where people were seen.
    box.append(UI.h('h4', {}, `Places where people were seen (${data.spots.length}) · ViceVersa.roster.jsonl`));
    box.append(UI.h('div', { class: 'sub' }, 'Where an NPC you talked to for long may come back (respawn_npcs). Collected while long_term_memory is on.'));
    if (!data.spots.length) box.append(UI.h('div', { class: 'end' }, 'No places yet.'));
    for (const s of data.spots.slice().reverse()) {
      box.append(UI.h('div', { class: 'note' },
        UI.h('div', { class: 'when', title: when(s.at) }, s.at ? UI.ago(now - s.at) : ''),
        UI.h('div', { class: 'text' }, s.place || s.street || 'Somewhere', UI.h('div', { class: 'pills' },
          s.place && s.street ? UI.h('span', { class: 'pill' }, s.street) : null,
          s.hour !== undefined && s.hour !== null ? UI.h('span', { class: 'pill' }, `around ${s.hour}:00`) : null)),
        UI.h('button', { disabled: locked, title: 'Forget this place', onclick: () => op({ type: 'deleteSpot', index: s.index }) }, '✕')));
    }
  }

  // ---- the frame -----------------------------------------------------------------------------------------------------------------------
  function draw() {
    const d = data, locked = d.locked;
    UI.$('memBanner').classList.toggle('on', locked);
    UI.$('memBanner').textContent = locked ? 'The game is running: it owns these files. You can read them, not change them.' : '';
    for (const b of UI.$('memSeg').children) b.classList.toggle('on', b.dataset.view === view);
    UI.$('memPeople').hidden = view !== 'people';
    UI.$('memPlaces').hidden = view !== 'places';
    const stat = (n, text) => UI.h('span', { class: 'stat' }, UI.h('b', {}, n), text);
    const rs = rumours();
    const told = rs.filter((l) => nowSec() - l.at <= d.windowMinutes * 60).length;
    UI.clear(UI.$('memStats')).append(...(view === 'people'
      ? [stat(d.records.length, 'NPCs remembered'), stat(characters().length, 'story characters with notes')]
      : [stat(rs.length, 'street rumours'), stat(told, 'still told'), stat(d.spots.length, 'places seen')]));
    UI.clear(UI.$('memButtons')).append(...(view === 'people'
      ? [UI.h('button', { class: 'danger', disabled: locked || !d.records.length, onclick: () => op({ type: 'clearRoster' }, 'Forget every NPC? Their records are deleted.') }, 'Forget every NPC')]
      : [UI.h('button', { disabled: locked || !rs.length, onclick: () => op({ type: 'chronicleClearStreet' }, 'Forget every street rumour? The story characters\' notes stay.') }, 'Clear rumours'),
         UI.h('button', { disabled: locked || !d.spots.length, onclick: () => op({ type: 'clearSpots' }, 'Forget every place people were seen at? Respawns need them.') }, 'Clear places')]));
    if (view === 'people') people(); else placesView();
  }

  return {
    init() {
      for (const b of UI.$('memSeg').children) b.addEventListener('click', () => { view = b.dataset.view; if (data) draw(); });
    },
    show() { load(); },
    // For the smoke test: which view to open.
    setView(v) { view = v; if (data) draw(); },
  };
})();
