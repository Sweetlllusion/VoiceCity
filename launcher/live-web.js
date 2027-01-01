'use strict';
// The Live tab on another device, a phone: a small read-only web server over the same data as the launcher's Live tab
// (data.js live() and pass()), showing the same page code (tabs/live.js) with a bridge that fetches (web/phone.js) where
// the launcher asks Electron. Plain Node, no packages.
//
// It listens on 127.0.0.1 only. The Live tab's "On my phone" button (main.js) or scripts/start-live-web.ps1 starts it and
// puts it on your tailnet with Tailscale's own HTTPS proxy (`tailscale serve`, never `funnel`: only your own devices reach
// it). See docs/launcher.md.
//
// Usage: node launcher/live-web.js [--port <port>]   (default: "liveWeb.port" of voice-city.config.json, else 8094)
//
// What it allows: GET of a fixed list of files (nothing from the URL becomes a path on the disk) and of two answers,
// /api/live and /api/pass, without the paths of the files they come from. A request must name this PC as localhost or
// by its tailnet name (*.ts.net): a web page open in a browser here cannot reach it through a name of its own (DNS
// rebinding). The page may load nothing but its own files (CSP).

const http = require('http');
const fs = require('fs');
const path = require('path');
const { execFile, execFileSync } = require('child_process');
const dataLib = require('./data');

// URL -> [file under launcher/, content type]
const FILES = {
  '/': ['web/index.html', 'text/html; charset=utf-8'],
  '/styles.css': ['styles.css', 'text/css; charset=utf-8'],
  '/web/phone.css': ['web/phone.css', 'text/css; charset=utf-8'],
  '/ui.js': ['ui.js', 'text/javascript; charset=utf-8'],
  '/tabs/live.js': ['tabs/live.js', 'text/javascript; charset=utf-8'],
  '/web/phone.js': ['web/phone.js', 'text/javascript; charset=utf-8'],
};

const HEADERS = {
  'Content-Security-Policy': "default-src 'self'; style-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
  'X-Content-Type-Options': 'nosniff',
  'X-Frame-Options': 'DENY',
  'Referrer-Policy': 'no-referrer',
  'Cache-Control': 'no-store',
};

// This PC by a name of its own: localhost, or its name on the tailnet (`tailscale serve` passes the name the phone asked for).
function allowedHost(host) {
  const name = String(host || '').toLowerCase().replace(/:\d+$/, '').replace(/^\[(.*)\]$/, '$1');
  return name === 'localhost' || name === '127.0.0.1' || name === '::1' || name.endsWith('.ts.net');
}

// An answer of data.js, without the path of the file it read (the page has no use for it).
function withoutFile(value) {
  if (!value || typeof value !== 'object') return value;
  const { file, ...rest } = value;
  return rest;
}

function send(res, status, type, body) {
  res.writeHead(status, { ...HEADERS, 'Content-Type': type });
  res.end(body);
}

function sendJson(res, status, value) {
  send(res, status, 'application/json; charset=utf-8', JSON.stringify(value));
}

// What the page asks for: a file of the list, the log (`live`), or one pass of the model (`pass`).
function answer(data, req, res) {
  if (req.method !== 'GET' && req.method !== 'HEAD') return send(res, 405, 'text/plain; charset=utf-8', 'read only');
  if (!allowedHost(req.headers.host)) return send(res, 403, 'text/plain; charset=utf-8', 'not this name');
  const url = new URL(req.url, 'http://localhost');
  if (url.pathname === '/api/live') return sendJson(res, 200, withoutFile(data.live()));
  if (url.pathname === '/api/pass') {
    try {
      return sendJson(res, 200, withoutFile(data.pass(url.searchParams.get('session'), url.searchParams.get('id'))));
    } catch (err) {
      return sendJson(res, 200, { ok: false, error: err.message });
    }
  }
  const file = FILES[url.pathname];
  if (!file) return send(res, 404, 'text/plain; charset=utf-8', 'not here');
  return send(res, 200, file[1], fs.readFileSync(path.join(__dirname, file[0])));
}

// The server over the files `cfg` names (config.js, or a test's folder). Not yet listening.
function createServer(cfg) {
  const data = dataLib.create(cfg, () => true);  // read only: nothing here edits, so the game always counts as running
  return http.createServer((req, res) => {
    try {
      answer(data, req, res);
    } catch {
      if (!res.headersSent) sendJson(res, 500, { ok: false, error: 'the log could not be read' });
      else res.end();
    }
  });
}

// ---- the launcher's "On my phone" button --------------------------------------------------------------------------------------------

// Where Tailscale's command line is: its usual install folder, then the PATH; '' when it is not installed.
function tailscaleExe() {
  const exe = process.platform === 'win32' ? 'tailscale.exe' : 'tailscale';
  const dirs = [path.join(process.env.ProgramFiles || 'C:\\Program Files', 'Tailscale'),
    ...(process.env.PATH || '').split(path.delimiter).filter(Boolean)];
  for (const dir of dirs) if (fs.existsSync(path.join(dir, exe))) return path.join(dir, exe);
  return '';
}

// Runs a program (no shell): { code, out, err }.
function execProgram(file, args) {
  return new Promise((resolve) => {
    execFile(file, args, { windowsHide: true, timeout: 20000, maxBuffer: 4 * 1024 * 1024 }, (err, stdout, stderr) =>
      resolve({ code: err ? (Number.isInteger(err.code) ? err.code : 1) : 0, out: String(stdout || ''), err: String(stderr || '') }));
  });
}

// The same, blocking, output ignored: for the launcher's last moment, when nothing waits on a promise any more.
function execProgramNow(file, args) {
  execFileSync(file, args, { windowsHide: true, timeout: 5000, stdio: 'ignore' });
}

// The page started and stopped from the launcher: the server in the launcher's own process, and its entry on the tailnet when
// Tailscale is installed (`tailscale serve --https`, never funnel), removed again when it stops. One change at a time: a second
// click waits for the first. `exec`, `execNow` and `findTailscale` are the tests' stand-ins.
function createShare(cfg, { exec = execProgram, execNow = execProgramNow, findTailscale = tailscaleExe } = {}) {
  const off = { server: null, url: '', tailnet: false, note: '' };
  let s = { ...off };
  let queue = Promise.resolve();
  const tailnetPort = cfg.liveWeb.tailnetPort;

  const view = () => ({ ok: true, on: !!s.server, url: s.url, tailnet: s.tailnet, note: s.note });

  async function listen() {
    const server = createServer(cfg);
    await new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(cfg.liveWeb.port, '127.0.0.1', resolve);
    }).catch((err) => {
      throw new Error(err.code === 'EADDRINUSE'
        ? `Port ${cfg.liveWeb.port} is taken: is scripts\\start-live-web.ps1 running? Stop it, or set "liveWeb": { "port": ... } in voice-city.config.json.`
        : `The page could not start: ${err.message}`);
    });
    return server;
  }

  async function start() {
    if (s.server) return view();
    const server = await listen();
    const local = `http://127.0.0.1:${server.address().port}`;
    s = { server, url: `${local}/`, tailnet: false, note: '' };
    const ts = findTailscale();
    if (!ts) {
      s.note = 'Tailscale is not installed: the page is on this PC only.';
      return view();
    }
    const r = await exec(ts, ['serve', '--bg', `--https=${tailnetPort}`, local]);
    if (r.code !== 0) {
      const why = (r.err || r.out).trim().split(/\r?\n/)[0] || `exit code ${r.code}`;
      s.note = `tailscale serve failed (${why}): the page is on this PC only. HTTPS must be on for your tailnet.`;
      return view();
    }
    s.tailnet = true;
    try {
      const name = String(JSON.parse((await exec(ts, ['status', '--json'])).out).Self.DNSName || '').replace(/\.$/, '');
      if (name) s.url = `https://${name}:${tailnetPort}/`;
      else s.note = 'On the tailnet, but Tailscale gave no name for this PC (tailscale status).';
    } catch {
      s.note = 'On the tailnet, but its address could not be read (tailscale status).';
    }
    return view();
  }

  async function stop() {
    const { server, tailnet } = s;
    s = { ...off };
    if (server) {
      if (server.closeAllConnections) server.closeAllConnections();  // a phone keeps its connection open
      await new Promise((resolve) => server.close(() => resolve()));
    }
    const ts = tailnet ? findTailscale() : '';
    if (ts) await exec(ts, ['serve', `--https=${tailnetPort}`, 'off']);
    return view();
  }

  function set(on) {
    const task = queue.then(() => (on ? start() : stop()));
    queue = task.catch(() => {});
    return task;
  }

  // The launcher is quitting: everything at once, without waiting on anything but the tailnet entry's removal.
  function stopNow() {
    const { server, tailnet } = s;
    s = { ...off };
    if (server) {
      if (server.closeAllConnections) server.closeAllConnections();
      server.close();
    }
    const ts = tailnet ? findTailscale() : '';
    if (ts) try { execNow(ts, ['serve', `--https=${tailnetPort}`, 'off']); } catch { /* gone already */ }
  }

  return { view, set, stopNow };
}

function main() {
  const cfg = require('./config');
  const i = process.argv.indexOf('--port');
  const port = i > 0 ? Number(process.argv[i + 1]) : cfg.liveWeb.port;
  if (!Number.isInteger(port) || port <= 0 || port > 65535) {
    console.error('--port: a number from 1 to 65535');
    process.exit(2);
  }
  const server = createServer(cfg);
  server.on('error', (err) => {
    console.error(err.code === 'EADDRINUSE' ? `Port ${port} is taken: --port <another>` : err.message);
    process.exit(1);
  });
  server.listen(port, '127.0.0.1', () => {
    console.log(`Voice City Live: http://127.0.0.1:${port}/ (this PC only), reading ${cfg.conversations}`);
    console.log('Ctrl+C stops it.');
  });
}

if (require.main === module) main();

module.exports = { createServer, createShare, allowedHost };
