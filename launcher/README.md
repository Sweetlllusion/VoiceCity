# Voice City launcher

The control panel for the mod (Electron). Full guide: [`docs/launcher.md`](../docs/launcher.md).

    cd launcher
    npm install
    npm start

Your paths (game launcher, model and voice servers) go in `voice-city.config.json` in the repository root; copy
[`voice-city.config.example.json`](../voice-city.config.example.json).

    node --test test/lib.test.js      # tests that need no Electron
