# Vice Versa launcher

The control panel for the mod (Electron). Full guide: [`docs/launcher.md`](../docs/launcher.md).

    cd launcher
    npm install
    npm start

Your paths (game launcher, model and voice servers) go in `vice-versa.config.json` in the repository root; copy
[`vice-versa.config.example.json`](../vice-versa.config.example.json).

    node --test test/lib.test.js      # tests that need no Electron
