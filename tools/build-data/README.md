# Building the game-derived data (level 3)

This folder makes what the mod cannot ship: the files that tell it **which of the game's voices a pedestrian has**, **what
each recorded line says**, and **a reference clip per voice** for cloning. With them each NPC speaks in its own cloned voice
with subtitles. Without them the mod still works ([docs/first-run.md](../../docs/first-run.md), levels 1 and 2).

> **Never publish what these scripts make.** Every output is derived from files of a game you own: voice ids, recordings, the
> words of the lines. Keep them in your mods folder. They are ignored by this repository's `.gitignore`.
>
> **Status:** the scripts are the ones the author used, with only names changed for the project's rename. They were compile-checked,
> and not re-run end to end after the rename. Expect to read a script's header when something differs on your machine.

## What you need

- A copy of the game on your PC, and [SixNG](https://github.com/holdmysocks/SixNG) (the tool that reads the game's archives and
  audio banks). Follow SixNG's own documentation for building and for what it needs.
- Python 3.9+ with `numpy` (run scripts with `python -I`).
- A speech-to-text server (the one from [docs/voice.md](../../docs/voice.md), Option A or B) to transcribe the lines. This is the
  slow part: a few hours on a GPU for the whole game, much less for a subset.
- Tens of GB free for the extracted audio. It can be deleted afterwards.

Scripts that need a path take it as an argument or from these environment variables:

| Variable | Meaning |
|---|---|
| `SIXNG_EXE` | the SixNG executable |
| `SIXNG_GAME` | the game's install folder |
| `SIXNG_WORK` | an empty folder for the extracted audio and the indexes |
| `STT_URL`, `STT_KEY`, `STT_MODEL` | the speech-to-text server's address, key and model |

## The steps

Names below: `$W` is your `SIXNG_WORK` folder, `$T` an empty scratch folder. Each script has its exact usage in its header; run it
with no arguments to see it.

1. **Let SixNG index the game and list its audio** (see SixNG's documentation for the commands; the author used `sixng index`,
   then `sixng audio --limit 0 > audio-list.json`). You need, in `$W`: `audio_voices_audio.json` (each voice and the speech
   contexts it has), `audio_containers_audio.json` (which bank holds which voice) and `audio-list.json`.
2. **Voice to bank table:**
   `python -I bank_index.py $W audio-list.json voice-banks.json`
3. **The voice fingerprint** (needs `numpy`): which voice a ped has is recognised in the game by *which speech contexts it
   has*; this file stores that pattern per voice.
   `python -I make_fingerprint.py $W/audio_voices_audio.json ViceVersa.voices.txt`
4. **Transcribe the wanted lines.** The speech server must be running and `STT_URL` (and `STT_KEY`, `STT_MODEL`) set;
   the script has SixNG export each bank, sends the wanted takes to the server, and deletes the audio again. It is resumable.
   `python -I transcribe_banks.py voice-banks.json wanted-contexts.json takes.jsonl $T [max banks]`
   `wanted-contexts.json` (in this folder) lists the speech contexts the mod can play, so only those takes are transcribed. Try
   `max banks` = 20 first to see it work.
5. **The line table** (subtitles, and what each line says):
   `python -I make_lines.py takes.jsonl ViceVersa.lines.txt`
6. **One reference clip per voice** (9-12 s with their words, plus a guess of the voice's sex), again via SixNG exports:
   `python -I make_refs.py takes.jsonl ViceVersa.refs $T`
   `mkref.py` cuts a single clip by hand when one is poor.
7. Copy `ViceVersa.voices.txt`, `ViceVersa.lines.txt` and the `ViceVersa.refs` folder into your mods folder, restart the voice
   server (it rebuilds its voice library), and run `scripts\doctor.ps1`: it should say **level 3**.

## Richer data (optional)

Everything below is optional and lives in [`../dump-pipeline/`](../dump-pipeline/README.md): measured voice profiles (sex, age),
a persona per voice written by a language model, street and interior names, ped model names. They need a dump of the game's map
and tables as well as the audio, and are the least polished part of the repository.

## Not included

- The scripts that find the **story characters'** voices (the protagonists) and calibrate them. They contain voice ids of one
  specific game build, and the protagonists' lines are not needed for the NPC conversations.
- Any data. Ever.
