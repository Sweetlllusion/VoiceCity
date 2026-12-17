# Contributing

Thanks for looking. The short version is in [docs/development.md](docs/development.md); the rules that matter most:

1. **Never commit anything made from game files or from your play**: voice references, extracted audio or text, `ViceVersa.*`
   data, screenshots of the game, `.env`, `vice-versa.config.json`. See [docs/data-files.md](docs/data-files.md).
2. **Run the checks** that apply and say which in your change: `llmtest.exe`, `llmtest.exe --check-prompt-defaults`,
   `python -I tools/check-settings.py --markdown`, `node --test launcher/test/lib.test.js`.
3. **Be honest about what ran in the game.** New behaviour that touches the game ships **off by default** and is marked
   *never in game* in [docs/features.md](docs/features.md) until somebody has seen it work.
4. Keep logic in the pure modules (no game, no network) so it can be tested offline: [docs/architecture.md](docs/architecture.md).
