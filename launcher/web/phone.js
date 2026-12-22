'use strict';
// The phone's bridge (launcher/live-web.js serves this page). The Live tab asks `window.launcher.tab(name, ...)` for its
// data, as in the launcher; here that is a request to the server. The line at the top right says whether the PC answers.

(() => {
  const conn = UI.$('conn');
  let lastOk = 0;
  const time = (ms) => new Date(ms).toLocaleTimeString();

  function state(ok, text) {
    conn.textContent = text;
    conn.classList.toggle('bad', !ok);
  }

  async function get(url) {
    try {
      const r = await fetch(url, { cache: 'no-store' });
      const body = await r.json();
      lastOk = Date.now();
      state(true, `updated ${time(lastOk)}`);
      return body;
    } catch {
      state(false, lastOk ? `no answer since ${time(lastOk)}` : 'the PC does not answer');
      return null;
    }
  }

  window.launcher = {
    tab(name, ...args) {
      if (name === 'live') return get('api/live');
      if (name === 'pass') return get(`api/pass?session=${encodeURIComponent(args[0])}&id=${encodeURIComponent(args[1])}`);
      return Promise.reject(new Error(`unknown call ${name}`));
    },
  };

  Tabs.live.init();
  Tabs.live.show();
  // A phone puts a page in the background to sleep: stop asking then, and ask at once when it is back.
  document.addEventListener('visibilitychange', () => {
    Tabs.live.hide();
    if (!document.hidden) Tabs.live.show();
  });
})();
