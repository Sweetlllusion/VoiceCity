'use strict';
// Starts everything once all the scripts are loaded.
window.launcher.onState(render);
window.launcher.snapshot().then(render);
for (const name of Object.keys(Tabs)) if (Tabs[name].init) Tabs[name].init();
