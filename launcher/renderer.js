'use strict';
// The Play tab (what the model cards, the voice rows and the buttons do) and the tab bar. The main process builds the snapshot; this draws it.

// The model cards and the game buttons come from the snapshot (vice-versa.config.json decides which exist), so they are built once.
let built = false;
function build(state) {
  built = true;
  const cards = UI.$('cards');
  for (const c of state.cards) {
    const card = UI.h('button', { class: 'card', 'data-model': c.id },
      UI.h('span', { class: 'title' }, c.title), UI.h('span', { class: 'sub' }, c.sub));
    card.addEventListener('click', async () => render(await window.launcher.set('model', c.id)));
    cards.append(card);
  }
  const row = UI.$('gameRow');
  if (!state.games.length) row.hidden = true;
  for (const name of state.games) {
    const button = UI.h('button', { 'data-value': name }, name);
    button.addEventListener('click', async () => render(await window.launcher.set('game', name)));
    row.append(button);
  }
  for (const r of document.querySelectorAll('.choices .row:not(#gameRow)')) {
    for (const button of r.querySelectorAll('button')) {
      button.addEventListener('click', async () => render(await window.launcher.set(r.dataset.key, button.dataset.value)));
    }
  }
}

function markChoices(state) {
  for (const card of document.querySelectorAll('.card')) {
    card.classList.toggle('on', card.dataset.model === state.model);
  }
  for (const row of document.querySelectorAll('.choices .row')) {
    const current = state[row.dataset.key];
    for (const button of row.querySelectorAll('button')) {
      button.classList.toggle('on', button.dataset.value === current);
    }
  }
}

function setStatus(id, status) {
  UI.$(id).classList.toggle('good', status.on);
  UI.$('text' + id.slice(3)).textContent = status.text;
  UI.$('text' + id.slice(3)).classList.toggle('muted', !status.on);
}

function render(state) {
  if (!built) build(state);
  markChoices(state);
  setStatus('dotPort', state.status.port);
  setStatus('dotVoice', state.status.voice);
  setStatus('dotGame', state.status.game);
  UI.$('message').textContent = state.message;
  UI.$('log').textContent = state.log;
  for (const button of document.querySelectorAll('[data-action]')) button.disabled = state.busy;
  window.gameRunning = state.status.game.on;
}

for (const button of document.querySelectorAll('[data-action]')) {
  button.addEventListener('click', () => window.launcher.act(button.dataset.action));
}

// The tab bar.
let currentTab = 'play';
function showTab(name) {
  if (Tabs[currentTab] && Tabs[currentTab].hide) Tabs[currentTab].hide();
  currentTab = name;
  for (const b of document.querySelectorAll('.tab')) b.classList.toggle('on', b.dataset.tab === name);
  for (const p of document.querySelectorAll('.pane')) p.classList.toggle('on', p.id === 'pane-' + name);
  if (Tabs[name] && Tabs[name].show) Tabs[name].show();
}
for (const b of document.querySelectorAll('.tab')) b.addEventListener('click', () => showTab(b.dataset.tab));
