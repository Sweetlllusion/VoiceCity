'use strict';
// Every path, port and script name the launcher uses. Your own setup lives in vice-versa.config.json (see
// vice-versa.config.example.json and docs/launcher.md); nothing in this file is specific to one PC.

const fs = require('fs');
const path = require('path');

// VICEVERSA_ROOT: the repository folder, when the launcher runs from a copy elsewhere (some systems will not start Electron from
// inside a user's source folder): '..' is then not the repository.
const root = process.env.VICEVERSA_ROOT ? path.resolve(process.env.VICEVERSA_ROOT) : path.resolve(__dirname, '..');  // the repository folder
const localAppData = process.env.LOCALAPPDATA || path.join(process.env.USERPROFILE || '', 'AppData', 'Local');

// The optional user config. VICEVERSA_CONFIG points at another file (a test, a second setup).
const userConfigFile = process.env.VICEVERSA_CONFIG || path.join(root, 'vice-versa.config.json');
let user = {};
let configProblem = '';
try {
  user = JSON.parse(fs.readFileSync(userConfigFile, 'utf8').replace(/^﻿/, ''));
} catch (err) {
  if (err.code !== 'ENOENT') configProblem = `vice-versa.config.json could not be read (${err.message})`;
}
const section = (name) => (user[name] && typeof user[name] === 'object' && !Array.isArray(user[name]) ? user[name] : {});

// The mods folder: VICEVERSA_MODS (a test fixture), then the config, then the first loader folder that exists.
function findMods() {
  if (process.env.VICEVERSA_MODS) return process.env.VICEVERSA_MODS;
  if (typeof user.modsDir === 'string' && user.modsDir.trim()) return user.modsDir.trim();
  const candidates = ['larp', 'victory', 'darner'].map((n) => path.join(localAppData, n, 'mods'));
  return candidates.find((d) => fs.existsSync(d)) || candidates[0];
}
const mods = findMods();

// The model cards on the Play tab. 'remote' is yours (config "remote"), the others are presets of scripts/vice-versa.ps1.
const CARD_TEXT = {
  local: { title: 'Local llama-server', sub: 'this PC, private, no key' },
  deepseek: { title: 'DeepSeek', sub: 'api.deepseek.com, key in .env' },
  openai: { title: 'OpenAI', sub: 'OPENAI_API_KEY in .env' },
  openrouter: { title: 'OpenRouter', sub: 'one key, many models' },
  claude: { title: 'Claude', sub: 'ANTHROPIC_API_KEY in .env' },
  groq: { title: 'Groq', sub: 'very fast, key in .env' },
  mistral: { title: 'Mistral', sub: 'MISTRAL_API_KEY in .env' },
};
const remote = section('remote');
const hasRemote = typeof remote.baseUrl === 'string' && remote.baseUrl.trim() !== '';
if (hasRemote) CARD_TEXT.remote = { title: String(remote.label || 'Remote server'), sub: 'another machine, no local server' };

const wantedCards = Array.isArray(user.cards) ? user.cards : ['local', 'deepseek', 'remote'];
const cards = wantedCards.filter((id) => CARD_TEXT[id]).map((id) => ({ id, ...CARD_TEXT[id] }));
if (!cards.length) cards.push({ id: 'local', ...CARD_TEXT.local });

// The games Play can start: name -> a .ps1 launcher script, or any program or shortcut.
const games = {};
const gameSection = section('games');
for (const [name, target] of Object.entries(gameSection)) {
  if (typeof target === 'string' && target.trim()) games[name] = target.trim();
}
const gameNames = Object.keys(games);

const llm = section('llm');
const voice = section('voice');
const luxtts = section('luxtts');   // the LuxTTS speech server (scripts/luxtts-server.py), the second voice out
const liveWeb = section('liveWeb'); // the Live tab on a phone (live-web.js)

module.exports = {
  root,
  mods,
  configProblem,
  userConfigFile,
  logFile: path.join(mods, 'ViceVersa.log'),
  llmIni: path.join(mods, 'ViceVersa.llm.ini'),
  voiceIni: path.join(mods, 'ViceVersa.voice.ini'),
  conversations: path.join(mods, 'ViceVersa.conversations.jsonl'),  // convlog.cpp
  passes: [path.join(mods, 'ViceVersa.passes.jsonl'), path.join(mods, 'ViceVersa.passes.old.jsonl')],  // convlog.cpp: each request to the model, whole
  systemPrompt: path.join(mods, 'ViceVersa.prompt.txt'),           // convlog.cpp: the system prompt as last sent
  roster: path.join(mods, 'ViceVersa.roster.jsonl'),                // roster.cpp (long_term_memory)
  chronicle: path.join(mods, 'ViceVersa.memory.txt'),               // chronicle.cpp
  promptsFile: path.join(mods, 'ViceVersa.prompts.txt'),            // prompts.cpp
  personas: path.join(mods, 'ViceVersa.personas.txt'),              // voices.cpp personaOf: one persona per voice
  voiceProfiles: path.join(mods, 'ViceVersa.voiceprofiles.jsonl'),  // tools/voice-profiles.py: what was measured of each voice
  schemaFile: path.join(root, 'config', 'settings.schema.json'),    // every ini key, with its text
  promptDefaults: path.join(root, 'config', 'prompts.defaults.txt'),// the built-in prompt text (llmtest --write-prompt-defaults)

  // The PowerShell scripts the launcher runs (they stay the source of truth).
  scripts: {
    switch: path.join(root, 'scripts', 'vice-versa.ps1'),            // writes the llm and voice inis (-NoLaunch)
    llm: path.join(root, 'scripts', 'start-llm-server.ps1'),         // the local llama-server
    voice: path.join(root, 'scripts', 'start-voice-server.ps1'),     // the local voice server (STT + TTS)
    lux: path.join(root, 'scripts', 'start-luxtts-server.ps1'),      // the LuxTTS speech server (voice out, engine "lux")
  },
  llmServer: {
    configured: typeof llm.exe === 'string' && llm.exe.trim() !== '' && typeof llm.model === 'string' && llm.model.trim() !== '',
    exe: llm.exe || '',
    args: Array.isArray(llm.launcherArgs) ? llm.launcherArgs.map(String) : [],   // extra arguments for start-llm-server.ps1
  },
  voiceServer: {
    configured: typeof voice.exe === 'string' && voice.exe.trim() !== '',
    exe: voice.exe || '',
  },
  luxServer: {
    configured: typeof luxtts.python === 'string' && luxtts.python.trim() !== '' && typeof luxtts.src === 'string' && luxtts.src.trim() !== '',
  },

  // The remote card (a model server on another machine).
  remote: hasRemote ? { label: String(remote.label || 'Remote server'), baseUrl: remote.baseUrl.trim() } : null,
  cards,

  // The game launchers. Play starts the one picked in the "game" row; with none, Play only starts the servers.
  games,
  defaultGame: games[user.defaultGame] ? user.defaultGame : (gameNames[0] || ''),
  // Process names that count as "the game is running" (lower case).
  gameProcesses: (Array.isArray(user.gameProcesses) && user.gameProcesses.length ? user.gameProcesses : ['game_scarlett_master.exe'])
    .map((n) => String(n).toLowerCase()),

  ports: {
    llm: Number.isInteger(llm.port) ? llm.port : 8089,
    voice: Number.isInteger(voice.port) ? voice.port : 8090,
    lux: Number.isInteger(luxtts.port) ? luxtts.port : 8092,
  },
  // The Live tab on a phone: live-web.js listens on this PC's `port` (127.0.0.1 only); `tailscale serve` puts it on the tailnet at
  // https://<this PC>.<tailnet>.ts.net:<tailnetPort>/.
  liveWeb: {
    port: Number.isInteger(liveWeb.port) ? liveWeb.port : 8094,
    tailnetPort: Number.isInteger(liveWeb.tailnetPort) ? liveWeb.tailnetPort : 8444,
  },
  pollMs: 2000,
  warmupTimeoutMs: 180000,
};
