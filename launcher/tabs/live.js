'use strict';
// LIVE: ViceVersa.conversations.jsonl as a chat, newest scene first. Polled while the tab is shown (and slowly in the background, so the
// tab's dot shows when a scene is going on).

Tabs.live = (() => {
  let timer = null, bg = null, last = '', visible = false;
  const expanded = new Set();
  const collapsed = new Set();

  async function poll() {
    const d = await window.launcher.tab('live');
    if (!d || d.ok === false) return;
    const busy = d.exists && (d.scenes.some((s) => s.open) || Date.now() - d.mtime < 20000);
    UI.$('livePulse').classList.toggle('on', !!busy);
    const stamp = d.exists ? `${d.mtime}:${d.size}` : 'none';
    if (visible && stamp !== last) {
      last = stamp;
      draw(d);
    }
  }

  function npcName(s) { return s.storyCharacter || UI.nameOf(s.who); }

  function pill(text, cls) { return UI.h('span', { class: 'pill ' + (cls || '') }, text); }

  function sceneBody(s) {
    const body = UI.h('div', { class: 'body' });
    const facts = UI.h('div', { class: 'facts' },
      UI.h('div', {}, UI.h('b', {}, 'Who: '), s.who || '(unknown)'),
      UI.h('div', {}, UI.h('b', {}, 'Where: '), [s.where, s.clock, s.indoors ? 'indoors' : ''].filter(Boolean).join(' · ') || '(unknown)',
        s.model ? `  ·  ${s.model}` : ''),
      s.reunion ? UI.h('div', {}, UI.h('b', {}, 'A chance meeting: '), `it was brought back (record ${s.record}).`) : null,
      s.context ? UI.h('div', {}, UI.h('b', {}, 'Scene: '), s.context) : null,
      s.relation ? UI.h('div', {}, UI.h('b', {}, 'To you: '), s.relation) : null,
      s.remembers.length ? UI.h('div', {}, UI.h('b', {}, 'Remembers:'), UI.h('ul', {}, s.remembers.map((r) => UI.h('li', {}, r)))) : null);
    body.append(facts);
    for (const t of s.turns) {
      const model = t.source === 'model';
      const turn = UI.h('div', { class: 'turn' });
      if (t.mode === 'opening') turn.append(UI.h('div', { class: 'end' }, `${npcName(s)} spoke first.`));
      else if (t.you) turn.append(UI.h('div', { class: 'bubble you' }, UI.h('small', {}, t.mode === 'spoken' ? 'you said' : 'you chose'), t.you));
      turn.append(UI.h('div', { class: 'bubble npc' + (model ? '' : ' script') }, UI.h('small', {}, model ? npcName(s) : `${npcName(s)} (script)`), t.npc || '…'));
      turn.append(UI.h('div', { class: 'meta' },
        pill(t.mood, 'mood'),
        t.act && t.act !== 'stay' ? pill(t.act, 'act') : null,
        t.ms ? pill(`${Math.round(t.ms)} ms`) : null,
        t.how && t.how !== 'nothing' ? pill(t.how) : pill('said nothing', 'bad'),
        t.miss ? pill(`model missed: ${t.miss}`, 'bad') : null,
        t.news ? pill(t.news.trim()) : null));
      body.append(turn);
    }
    for (const a of s.acts) {
      body.append(UI.h('div', { class: 'end' }, a.done === a.asked ? `It did: ${a.asked}.` : `It was asked to ${a.asked} but did not (${a.why}).`));
    }
    if (s.end) body.append(UI.h('div', { class: 'end' }, `Ended: ${s.end.why}, after ${s.end.turns} turn(s), ${UI.duration(s.end.seconds)}. ${s.end.gist || ''}`));
    return body;
  }

  function draw(d) {
    const list = UI.$('liveList');
    const top = list.scrollTop;
    UI.clear(list);
    const st = d.stats;
    UI.clear(UI.$('liveStats')).append(
      UI.h('span', { class: 'stat' }, UI.h('b', {}, st.scenes), 'scenes'),
      UI.h('span', { class: 'stat' }, UI.h('b', {}, st.turns), 'turns'),
      UI.h('span', { class: 'stat' }, UI.h('b', {}, st.spoken), 'spoken'),
      UI.h('span', { class: 'stat' }, UI.h('b', {}, st.meanMs ? `${st.meanMs} ms` : '–'), 'model, on average'));
    if (!d.exists || !d.scenes.length) {
      list.append(UI.h('div', { class: 'empty' }, UI.h('b', {}, d.exists ? 'No conversation yet.' : 'No log yet.'), UI.h('br'),
        'The mod writes ViceVersa.conversations.jsonl as you talk to NPCs (conversation_log=1 in Settings).'));
      return;
    }
    const scenes = d.scenes.slice().reverse();
    scenes.forEach((s, i) => {
      const isOpen = expanded.has(s.key) || (!collapsed.has(s.key) && (s.open || i === 0));
      const card = UI.h('div', { class: 'scene' + (s.open ? ' open' : '') + (isOpen ? ' expanded' : '') });
      const head = UI.h('header', {
        onclick: () => {
          if (card.classList.toggle('expanded')) { expanded.add(s.key); collapsed.delete(s.key); } else { collapsed.add(s.key); expanded.delete(s.key); }
        },
      },
        UI.h('div', { class: 'who' }, UI.h('b', {}, `${npcName(s)}${s.open ? '  ·  live' : ''}`),
          UI.h('span', {}, `${UI.clock(s.t)}  ·  ${s.where || 'somewhere'}  ·  NPC #${s.npc}`)),
        pill(s.mood, 'mood'), pill(`${s.turns.length} turn${s.turns.length === 1 ? '' : 's'}`),
        s.record ? pill(`record ${s.record}`) : null);
      card.append(head, sceneBody(s));
      list.append(card);
    });
    if (!UI.$('liveFollow').checked) list.scrollTop = top;
    else list.scrollTop = 0;
  }

  return {
    init() { bg = setInterval(() => { if (!visible) poll(); }, 5000); poll(); },
    show() { visible = true; last = ''; poll(); timer = setInterval(poll, 2000); },
    hide() { visible = false; clearInterval(timer); },
  };
})();
