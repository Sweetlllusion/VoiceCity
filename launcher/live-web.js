'use strict';
// The Live tab on another device, a phone: a small read-only web server over the same data as the launcher's Live tab
// (data.js live() and pass()), showing the same page code (tabs/live.js) with a bridge that fetches (web/phone.js) where
// the launcher asks Electron. Plain Node, no packages.
//
// It listens on 127.0.0.1 only. scripts/start-live-web.ps1 starts it and puts it on your tailnet with Tailscale's own
// HTTPS proxy (`tailscale serve`, never `funnel`: only your own devices reach it). See docs/launcher.md.
//
// Usage: node launcher/live-web.js [--port 8094]
//
// What it allows: GET of a fixed list of files (nothing from the URL becomes a path on the disk) and of two answers,
// /api/live and /api/pass, without the paths of the files they come from. A request must name this PC as localhost or
// by its tailnet name (*.ts.net): a web page open in a browser here cannot reach it through a name of its own (DNS
// rebinding). The page may load nothing but its own files (CSP).

const http = require('http');
const fs = require('fs');
const path = require('path');
const dataLib = require('./data');

const DEFAULT_PORT = 8094;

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

function main() {
  const i = process.argv.indexOf('--port');
  const port = i > 0 ? Number(process.argv[i + 1]) : DEFAULT_PORT;
  if (!Number.isInteger(port) || port <= 0 || port > 65535) {
    console.error('--port: a number from 1 to 65535');
    process.exit(2);
  }
  const cfg = require('./config');
  const server = createServer(cfg);
  server.on('error', (err) => {
    console.error(err.code === 'EADDRINUSE' ? `Port ${port} is taken: --port <another>` : err.message);
    process.exit(1);
  });
  server.listen(port, '127.0.0.1', () => {
    console.log(`Vice Versa Live: http://127.0.0.1:${port}/ (this PC only), reading ${cfg.conversations}`);
    console.log('Ctrl+C stops it.');
  });
}

if (require.main === module) main();

module.exports = { createServer, allowedHost };
