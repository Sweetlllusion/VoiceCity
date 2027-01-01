# The dump pipeline (advanced, optional)

These scripts build the **game-derived data** that makes the mod richer: a library of reference recordings for voice
cloning, a persona per voice, the names of streets and interiors, names of ped models. **None of that data is in this
repository and none of it may ever be committed**: it comes from files of a game you own, and it stays on your PC, in your
mods folder.

You do **not** need any of this to use Voice City. Without it:

- every NPC gets an *invented* persona (name, age, trade, manner) from the lists in the prompts file;
- spoken answers use the TTS server's named voices (or its default male/female cloned voice);
- the model is told the street's name only where `VoiceCity.streets.txt` exists, and so on.

The stage before this one (the voice fingerprint, the line table and the reference clips that give each NPC its own cloned
voice) is in [`../build-data/`](../build-data/README.md): start there. The scripts here are research tools written against one machine's dump (they assume paths and tools you may not have, such as
[SixNG](https://github.com/holdmysocks/SixNG) exports, an audio analysis folder, and a few helper scripts that are not part
of this repository). Read each file's header before running it; each takes its paths as arguments and refuses to guess.

| Script | What it makes |
|---|---|
| `voice-profile-text.py`, `voice-profiles.py`, `voice-gender.py`, `voice-sex-pass.py`, `voice-clone-check.py` | what is measured of each voice (sex, age, roles) from its reference clip |
| `voice-personas*.py`, `voice-personas-polish.py` | `VoiceCity.personas.txt`: one persona per voice, written by a language model from the measured facts |
| `make-story-refs.py` | reference clips for story voices |
| `build-streets.py`, `build-places.py`, `name-places.py`, `make-sweep.py` | `VoiceCity.streets.txt`, `VoiceCity.places.txt`: street and interior names |
| `make-pednames.py`, `name-peds.py` | model-name tables, `VoiceCity.looks.txt` templates |

Format samples for the small hand-editable files are in [`config/`](../../config).
