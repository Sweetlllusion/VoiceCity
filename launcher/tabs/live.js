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

  function pill(text, cls, title) { return UI.h('span', { class: 'pill ' + (cls || ''), title }, text); }

  // What became of the act the model chose this turn: done, refused (and why), or not seen yet.
  function actPill(t) {
    if (!t.act || t.act === 'stay') return null;
    const a = t.actDone;
    if (!a) return pill(`act: ${t.act}`, 'act', 'The model chose it; it is done once the NPC has finished speaking.');
    if (a.done === a.asked) return pill(`act: ${a.asked} ✓ done`, 'act');
    return pill(`act: ${a.asked} ✗ ${a.why}${a.done && a.done !== 'stay' ? ` (did ${a.done})` : ''}`, 'bad', 'The model chose it; the game\'s facts refused it.');
  }

  // The silent line of its own that moved its face and arms under the words.
  function mouthRow(t) {
    if (!t.mouth.length) return null;
    const played = t.mouth.filter((m) => m.line);
    const text = played.length
      ? played.map((m) => `${m.line.replace(/_/g, ' ')} ${(m.ms / 1000).toFixed(1)} s`).join('  ·  ')
      : 'still: no line of its fits the mood';
    const why = played.length ? played[0].why : t.mouth[0].why;
    return UI.h('div', { class: 'aside' }, UI.h('b', {}, 'Face and gestures: '), text, why ? UI.h('span', { class: 'muted' }, `  (${why})`) : null);
  }

  // The two replies the menu offered next: the label on the button and the line the model chose for it.
  function nextRow(t) {
    if (!t.nextA && !t.nextX) return null;
    const one = (pad, label, line) => `${pad} ${label || '?'}${line ? ` (${line.replace(/_/g, ' ')})` : ''}`;
    return UI.h('div', { class: 'aside' }, UI.h('b', {}, t.source === 'model' ? 'Next, the model offered: ' : 'Next, the script offered: '),
      one('A', t.nextA, t.nextALine), '  ·  ', one('X', t.nextX, t.nextXLine));
  }

  function sceneBody(s) {
    const body = UI.h('div', { class: 'body' });
    const facts = UI.h('div', { class: 'facts' },
      UI.h('div', {}, UI.h('b', {}, 'Who: '), s.who || '(unknown)'),
      UI.h('div', {}, UI.h('b', {}, 'Where: '), [s.where, s.clock, s.indoors ? 'indoors' : ''].filter(Boolean).join(' · ') || '(unknown)',
        s.model ? `  ·  ${s.model}` : ''),
      s.reunion ? UI.h('div', {}, UI.h('b', {}, 'A chance meeting: '), `it was brought back (record ${s.record}).`) : null,
      s.context ? UI.h('div', {}, UI.h('b', {}, 'Scene: '), s.context) : null,
      s.relation ? UI.h('div', {}, UI.h('b', {}, 'To you: '), s.relation) : null,
      s.remembers.length ? UI.h('div', {}, UI.h('b', {}, 'Remembers:'), UI.h('ul', {}, s.remembers.map((r) => UI.h('li', {}, r)))) : null,
      s.heard.length ? UI.h('div', {}, UI.h('b', {}, 'Heard saying before you spoke: '),
        // "greet_wary" or, when its words are certain, 'greet_wary: "Hi, you okay?"' (only the name's underscores go)
        s.heard.map((h) => { const i = h.indexOf(': "'); return i < 0 ? h.replace(/_/g, ' ') : h.slice(0, i).replace(/_/g, ' ') + h.slice(i); }).join(', '),
        s.heard.some((h) => h.startsWith('#')) ? UI.h('span', { class: 'muted' }, '  (#: a line the mod has no name for, so not told to the model)') : null) : null,
      s.gameLines.length ? UI.h('div', {}, UI.h('b', {}, 'Its words in a conversation of the game\'s own (its subtitles): '),
        UI.h('ul', { class: 'gamelines' }, s.gameLines.map((l) => UI.h('li', {}, l)))) : null,
      !s.gameLines.length && s.gameTalkSAgo >= 0 ? UI.h('div', {}, UI.h('b', {}, 'A conversation of the game\'s own: '),
        `${UI.duration(s.gameTalkSAgo)} before this scene (its words were not caught; ${s.gameTalkSAgo <= 300 ? 'the model is told it happened' : 'too long ago to tell the model'})`) : null,
      s.actsOffered.length ? UI.h('div', {}, UI.h('b', {}, 'Acts the model may choose: '), s.actsOffered.join(', '),
        s.actsNote ? UI.h('span', { class: 'muted' }, `  (${s.actsNote})`) : null) : null);
    body.append(facts);
    for (const t of s.turns) {
      const model = t.source === 'model';
      const turn = UI.h('div', { class: 'turn' });
      if (t.mode === 'opening') turn.append(UI.h('div', { class: 'end' }, `${npcName(s)} spoke first.`));
      else if (t.you) turn.append(UI.h('div', { class: 'bubble you' }, UI.h('small', {}, t.mode === 'spoken' ? 'you said' : 'you chose'), t.you));
      const npc = UI.h('div', {
        class: 'bubble npc' + (model ? '' : ' script') + (t.pass ? ' clickable' : ''),
        title: t.pass ? 'Click: what the model was sent, and what it answered' : null,
        onclick: t.pass ? () => openPass(s, t) : null,
      }, UI.h('small', {}, model ? npcName(s) : `${npcName(s)} (script)`), t.npc || '…');
      turn.append(npc);
      turn.append(UI.h('div', { class: 'meta' },
        pill(t.mood, 'mood'),
        actPill(t),
        t.face ? pill(`face: ${t.face.replace(/_/g, ' ')}`, 'face', 'The recorded line the model chose to play, silent, under its words') : null,
        t.ms ? pill(`${Math.round(t.ms)} ms`) : null,
        t.how && t.how !== 'nothing' ? pill(t.how) : pill('said nothing', 'bad'),
        t.miss ? pill(`model missed: ${t.miss}`, 'bad') : null,
        t.news ? pill(t.news.trim()) : null,
        t.pass ? pill('raw ↗', 'link', 'What the model was sent, and what it answered') : null));
      const mouth = mouthRow(t), next = nextRow(t);
      if (mouth) turn.append(mouth);
      if (next) turn.append(next);
      body.append(turn);
    }
    for (const a of s.acts) {  // acts of a plugin that did not yet say which turn chose them
      body.append(UI.h('div', { class: 'end' }, a.done === a.asked ? `It did: ${a.asked}.` : `It was asked to ${a.asked} but did not (${a.why}).`));
    }
    if (s.end) body.append(UI.h('div', { class: 'end' }, `Ended: ${s.end.why}, after ${s.end.turns} turn(s), ${UI.duration(s.end.seconds)}. ${s.end.gist || ''}`));
    return body;
  }

  // A box over the page, closed with its Close button, Escape, or a click beside it. `box(close)` builds it.
  function openOverlay(box) {
    const close = () => { overlay.remove(); document.removeEventListener('keydown', onKey); };
    const onKey = (e) => { if (e.key === 'Escape') close(); };
    const overlay = UI.h('div', { class: 'overlay', onclick: (e) => { if (e.target === overlay) close(); } }, box(close));
    document.body.append(overlay);
    document.addEventListener('keydown', onKey);
  }

  // The raw view of one pass: every message the model was sent (the system prompt, the scene, the turns), the request's other
  // fields, what it wrote, and the response as it came.
  async function openPass(s, t) {
    const r = await UI.call('pass', s.session, t.pass);
    if (!r || r.ok === false || !r.pass) {
      openOverlay((close) => UI.h('div', { class: 'passbox small' },
        UI.h('header', {}, UI.h('div', {}, UI.h('b', {}, `${npcName(s)} · turn ${t.n}`)), UI.h('button', { onclick: close }, 'Close')),
        UI.h('div', { class: 'scroll' }, (r && r.error) || 'This turn\'s pass could not be read.')));
      return;
    }
    const p = r.pass;
    const pre = (text) => UI.h('pre', { class: 'raw' }, text);
    const n = p.messages.length;
    const messages = p.messages.map((m, i) => UI.h('details', { class: 'msg ' + m.role, open: i === n - 1 ? true : null },
      UI.h('summary', {}, `${m.role}${i === 0 && m.role === 'system' ? ' prompt' : i === 1 ? ' · the scene' : i === n - 1 ? ' · this turn' : ''}`,
        UI.h('span', { class: 'muted' }, `  ${m.content.length} characters`)),
      pre(m.content)));
    const status = !p.back ? (p.late ? `came back late, after ${Math.round(p.late.ms)} ms` : 'no answer in time') : `HTTP ${p.status}, ${Math.round(p.ms)} ms`;
    openOverlay((close) => UI.h('div', { class: 'passbox' },
      UI.h('header', {},
        UI.h('div', {}, UI.h('b', {}, `${npcName(s)} · turn ${t.n}`),
          UI.h('span', { class: 'muted' }, `  ${p.provider}${p.model ? ` / ${p.model}` : ''} · ${status} · pass ${p.id}`)),
        UI.h('button', { onclick: close }, 'Close')),
      UI.h('div', { class: 'scroll' },
        UI.h('div', { class: 'facts' },
          UI.h('div', {}, UI.h('b', {}, 'Used: '), p.used ? 'yes, this answer was played' : `no: ${p.whyNot || p.error || 'not readable'}`),
          p.reply ? UI.h('div', {}, UI.h('b', {}, 'The model wrote: '), UI.h('code', {}, p.reply)) : null),
        UI.h('h4', {}, `Sent: ${n} message${n === 1 ? '' : 's'}`), messages,
        UI.h('details', {}, UI.h('summary', {}, 'The request\'s other fields'), pre(JSON.stringify(p.params, null, 2))),
        UI.h('details', { open: !p.used ? true : null }, UI.h('summary', {}, 'The response, as it came'), pre(p.response || '(none)')),
        p.late ? UI.h('details', { open: true }, UI.h('summary', {}, 'The late response'), pre(p.late.response || p.late.error || '(none)')) : null)));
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

  // The "On my phone" button, top right: the launcher's main process runs this tab as a page for a phone and puts it on the
  // tailnet (live-web.js createShare); this draws its state and sends the clicks. The phone's own page has no #livePhone.
  let phoneBusy = '';

  function drawPhone(v) {
    const box = UI.$('livePhone');
    if (!box) return;
    UI.clear(box);
    if (phoneBusy) {
      box.append(UI.h('button', { disabled: true }, phoneBusy));
    } else if (!v || v.ok === false || !v.on) {
      box.append(UI.h('button', {
        title: 'Show this tab on your phone: a read-only page on your tailnet (Tailscale), so your own devices only',
        onclick: () => phone(true),
      }, 'On my phone'));
    } else {
      box.append(
        v.tailnet ? null : pill('this PC only', 'bad', v.note),
        UI.h('span', { class: 'phone-url', title: v.note || 'Open it on your phone, with Tailscale on there too' }, v.url),
        v.qr ? UI.h('button', { title: 'The link as a QR code, for the phone\'s camera', onclick: () => showQr(v) }, 'QR code') : null,
        UI.h('button', { onclick: copyLink }, 'Copy link'),
        UI.h('button', { title: 'Stop the page and take it off the tailnet', onclick: () => phone(false) }, 'Stop'));
    }
  }

  // The link as a QR code (main.js sends its rows once the page is on the tailnet): black on white with the four modules of
  // light border a reader needs, whole pixels per module so its edges stay sharp.
  function showQr(v) {
    const n = v.qr.length, quiet = 4;
    const scale = Math.max(4, Math.floor(320 / (n + 2 * quiet)));
    const side = (n + 2 * quiet) * scale;
    const canvas = UI.h('canvas', { width: side, height: side, 'aria-label': `QR code of ${v.url}` });
    const g = canvas.getContext && canvas.getContext('2d');
    if (g) {
      g.fillStyle = '#fff';
      g.fillRect(0, 0, side, side);
      g.fillStyle = '#000';
      v.qr.forEach((row, y) => {
        for (let x = 0; x < n; x++) if (row[x] === '1') g.fillRect((x + quiet) * scale, (y + quiet) * scale, scale, scale);
      });
    }
    openOverlay((close) => UI.h('div', { class: 'passbox small qrbox' },
      UI.h('header', {}, UI.h('div', {}, UI.h('b', {}, 'The Live tab on your phone')), UI.h('button', { onclick: close }, 'Close')),
      UI.h('div', { class: 'qrbody' }, canvas,
        UI.h('span', { class: 'phone-url' }, v.url),
        UI.h('div', { class: 'muted' }, 'Point the phone\'s camera at it. Tailscale has to be on there too: only your own devices reach this address.'))));
  }

  async function phone(on) {
    phoneBusy = on ? 'Starting…' : 'Stopping…';
    drawPhone(null);
    const r = await UI.call('phoneSet', on);
    phoneBusy = '';
    if (!r || r.ok === false) {
      drawPhone(await window.launcher.tab('phone'));
      return;
    }
    drawPhone(r);
    if (on && r.on) {
      if (r.qr) showQr(r);
      else if (r.note) UI.toast(r.note, true);
    }
  }

  async function copyLink() {
    const r = await UI.call('phoneCopy');
    if (r && r.ok) UI.toast('Link copied.');
  }

  return {
    init() {
      bg = setInterval(() => { if (!visible) poll(); }, 5000);
      poll();
      if (UI.$('livePhone')) window.launcher.tab('phone').then(drawPhone);
    },
    show() { visible = true; last = ''; poll(); timer = setInterval(poll, 2000); },
    hide() { visible = false; clearInterval(timer); },
  };
})();
