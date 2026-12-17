'use strict';
// Small helpers the tabs share. No framework: `h` builds elements, everything else is formatting.

const UI = {
  $: (id) => document.getElementById(id),

  // h('div', { class: 'x', onclick: fn, title: 't' }, 'text', child, [more children])
  h(tag, attrs, ...kids) {
    const el = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === false || v === null || v === undefined) continue;
      if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
      else if (k === 'class') el.className = v;
      else if (k === 'value') el.value = v;
      else if (k === 'checked' || k === 'disabled' || k === 'selected') el[k] = !!v;
      else el.setAttribute(k, v === true ? '' : String(v));
    }
    const add = (kid) => {
      if (Array.isArray(kid)) kid.forEach(add);
      else if (kid !== null && kid !== undefined && kid !== false) el.append(kid.nodeType ? kid : document.createTextNode(String(kid)));
    };
    kids.forEach(add);
    return el;
  },

  clear(el) { while (el.firstChild) el.removeChild(el.firstChild); return el; },

  toast(message, bad) {
    const t = UI.$('toast');
    t.textContent = message;
    t.classList.toggle('bad', !!bad);
    t.classList.add('show');
    clearTimeout(UI._toastTimer);
    UI._toastTimer = setTimeout(() => t.classList.remove('show'), bad ? 6000 : 3200);
  },

  // "a moment ago", "12 minutes ago", "3 days ago" for an age in seconds.
  ago(seconds) {
    if (seconds === null || seconds === undefined) return '';
    const s = Math.max(0, seconds);
    if (s < 90) return 'a moment ago';
    if (s < 3600) return `${Math.round(s / 60)} minutes ago`;
    if (s < 5400) return 'an hour ago';
    if (s < 22 * 3600) return `${Math.round(s / 3600)} hours ago`;
    if (s < 36 * 3600) return 'yesterday';
    return `${Math.round(s / 86400)} days ago`;
  },

  duration(seconds) {
    if (!seconds) return '0 s';
    return seconds < 90 ? `${seconds} s` : `${Math.round(seconds / 60)} min`;
  },

  // The part of a persona before its first comma: "Maria, a woman in her twenties..." -> "Maria".
  nameOf(persona) {
    const c = persona.indexOf(',');
    return c > 0 && c < 40 ? persona.slice(0, c) : persona.slice(0, 32) || 'Passer-by';
  },

  // "2026-12-15T19:21:09.500" -> "19:21:09"
  clock(t) { return t && t.length >= 19 ? t.slice(11, 19) : t || ''; },

  async call(name, ...args) {
    const r = await window.launcher.tab(name, ...args);
    if (r && r.ok === false && r.error) UI.toast(r.error, true);
    return r;
  },
};

// The tabs register themselves here: { show(), hide() }.
const Tabs = {};
