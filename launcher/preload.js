'use strict';
// The only bridge between the page and the main process: the Play tab's four calls, and `tab` for the other tabs' data (an allow-list).

const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('launcher', {
  snapshot: () => ipcRenderer.invoke('snapshot'),
  set: (key, value) => ipcRenderer.invoke('set', key, value),
  act: (name) => ipcRenderer.invoke('act', name),
  onState: (callback) => ipcRenderer.on('state', (_event, state) => callback(state)),
  tab: (name, ...args) => {
    const allowed = ['settings', 'saveSettings', 'live', 'pass', 'memory', 'memoryOp', 'prompts', 'savePrompts', 'personas', 'savePersonas', 'openFolder',
      'phone', 'phoneSet', 'phoneCopy'];
    if (!allowed.includes(name)) return Promise.reject(new Error(`unknown call ${name}`));
    return ipcRenderer.invoke(`tab:${name}`, ...args);
  },
});
