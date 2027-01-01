# Building the game-derived data (level 3)

This folder makes what the mod cannot ship: the files that tell it **which of the game's voices a pedestrian has**, **what
each recorded line says**, and **a reference clip per voice** for cloning. With them each NPC speaks in its own cloned voice
with subtitles. Without them the mod still works ([docs/first-run.md](../../docs/first-run.md), levels 1 and 2).

> **Never publish what these scripts make.** Every output is derived from files of a game you own: voice ids, recordings, the
> words of the lines. Keep them in your mods folder. They are ignored by this repository's `.gitignore`.
>
> **Status:** the scripts of [the steps](#the-steps) are the ones the author used, with only names changed for the project's
> rename: compile-checked, not re-run end to end after it. Those of the later sections were run end to end on the game's
> build 1.0.2.1. Expect to read a script's header when something differs on your machine.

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

## The scripts at a glance

| Script | Makes | Section |
|---|---|---|
| `bank_index.py` | `voice-banks.json`: which bank holds each voice's takes | [steps](#the-steps), 2 |
| `make_fingerprint.py` | `VoiceCity.voices.txt`: each voice's repertoire, by which a ped's voice is recognised | [steps](#the-steps), 3 |
| `transcribe_banks.py` | `takes.jsonl`: the words of each take, by speech-to-text | [steps](#the-steps), 4 |
| `make_lines.py` | `VoiceCity.lines.txt` (the lines the mod plays); with `--ambient`, `VoiceCity.ambient.txt` | [steps](#the-steps), 5; [ambient subtitles](#subtitles-for-the-games-own-ambient-lines-optional) |
| `make_refs.py`, `mkref.py` | `VoiceCity.refs\<voice>.wav/.txt`, a clip per voice; with `--moods`, `VoiceCity.refs\moods` | [steps](#the-steps), 6; [a clip per mood](#a-clip-per-mood-optional) |
| `english_text.py` | `english-text.json`: the game's English text tables, merged | [the game's own words](#the-games-own-words-recommended-before-step-4) |
| `game_text.py` | `game-takes.jsonl`: the takes whose words the game's tables hold | [the game's own words](#the-games-own-words-recommended-before-step-4) |
| `mood_contexts.py` | `moods.tsv`: the manner of each speech context (a language model sorts them) | [a clip per mood](#a-clip-per-mood-optional) |
| `make_story_refs.py` | `VoiceCity.refs\story`: a clip per voice of the game's own conversations | [mission and story voices](#mission-and-story-voices-optional) |
| `story_dossiers.py` | dossiers of the story's characters, then `VoiceCity.characters.txt` from their briefs | [briefs](#briefs-for-the-storys-characters) |
| `speaker_names.py` | `VoiceCity.speakers.txt`: the names the game's conversations show their speakers by | [speakers' names](#the-speakers-names) |

Each script's header says its exact usage, inputs and outputs. Each stands alone: `python -I` keeps a script's own
folder off the import path, so the few helpers they share are repeated, and must be changed together: the game's hash
`joaat` (`game_text.py`, `story_dossiers.py`; the plugin's `text::joaat`), the pitch estimate `f0` (`make_refs.py`,
`make_story_refs.py`) and the Spanish filter (`make_refs.py`, `mood_contexts.py`).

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
   `python -I make_fingerprint.py $W/audio_voices_audio.json VoiceCity.voices.txt`
4. **Transcribe the wanted lines.** The speech server must be running and `STT_URL` (and `STT_KEY`, `STT_MODEL`) set;
   the script has SixNG export each bank, sends the wanted takes to the server, and deletes the audio again. It is resumable.
   `python -I transcribe_banks.py voice-banks.json wanted-contexts.json takes.jsonl $T [max banks]`
   `wanted-contexts.json` (in this folder) lists the speech contexts the mod can play, so only those takes are transcribed. Try
   `max banks` = 20 first to see it work.
5. **The line table** (subtitles, and what each line says):
   `python -I make_lines.py takes.jsonl VoiceCity.lines.txt`
6. **One reference clip per voice** (9-12 s with their words, plus a guess of the voice's sex), again via SixNG exports:
   `python -I make_refs.py takes.jsonl VoiceCity.refs $T`
   `mkref.py` cuts a single clip by hand when one is poor.
7. Copy `VoiceCity.voices.txt`, `VoiceCity.lines.txt` and the `VoiceCity.refs` folder into your mods folder, restart the voice
   server (it rebuilds its voice library), and run `scripts\doctor.ps1`: it should say **level 3**.

## The game's own words (recommended before step 4)

The game keeps a subtitle for most of its ambient takes, and never shows it: its English text tables hold the words of about
60% of all takes (a greeting, an insult, a cop's order), under the label `"%X_%02d" % (voice hash ^ joaat(context name), take)`.
Those words are exact, where speech-to-text differs in about a third of the takes (a misheard word, a contraction written
out), and they need no server.
The rest (breaths and cries, and the lines the game never subtitles: ambient chatter, phone calls) still needs step 4.

1. **Extract the text tables** with SixNG (`sixng text data -o $W/out`, and `sixng text pack/story000/story000 -o $W/out` for
   the story's), then keep the English ones:
   `python -I english_text.py english-text.json $W/out/text/data $W/out/text/pack__story000__story000`
2. **The game's words per take:**
   `python -I game_text.py voice-banks.json english-text.json game-takes.jsonl`
3. **Step 4 with them known**: `--known game-takes.jsonl` (it may be given more than once; a later file wins) skips every take
   the game has words for, and writes them with `"src": "game"`.
   `python -I transcribe_banks.py voice-banks.json wanted-contexts.json takes.jsonl $T --known game-takes.jsonl`
4. **Step 5 with them**: `make_lines.py takes.jsonl VoiceCity.lines.txt --game game-takes.jsonl` puts the game's words in place
   of what was heard.

## Subtitles for the game's own ambient lines (optional)

`VoiceCity.ambient.txt` gives the mod the words of what passers-by say by themselves, which the game shows no subtitle for
([docs/voice.md](../../docs/voice.md#subtitles)). It needs every take of every voice, not only the wanted ones:

1. The game's words, as above (`game-takes.jsonl`).
2. **Transcribe the rest of every voice** (`all` in place of the wanted list; about 115 000 takes after the earlier steps, an hour on a GPU):
   `python -I transcribe_banks.py voice-banks.json all takes-all.jsonl $T --known takes.jsonl --known game-takes.jsonl --workers 4`
3. **The table** (`--banks` leaves out a context some of whose takes are missing, if the run was cut short):
   `python -I make_lines.py --ambient --banks voice-banks.json takes-all.jsonl game-takes.jsonl VoiceCity.ambient.txt`
4. Copy it into your mods folder.

## A clip per mood (optional)

`VoiceCity.refs\moods\<voice>.<manner>.wav/.txt`: each voice's own takes of one manner (friendly, flirty, amused, excited,
neutral, bored, sad, wary, annoyed, angry, scared), so that an answer is cloned in the manner of its mood
([docs/voice.md](../../docs/voice.md#a-clip-per-mood)).

1. **The manner of each context.** A language model reads each context's name and a few of its lines. Then, with
   `--takes`, it reads the lines of the contexts said in mixed manners one by one. With `--check`, it checks every other
   line against its context's manner. A context says how it was meant, not what each line says: an amused context holds
   insults too, a sad one cries of pain.
   - For friendly, flirty, amused, excited, bored and sad, a line stays only when its own words sound that way. These
     manners are the rare ones, and a voice with no clip of one falls back on the nearest it has.
   - For the others, a line goes only when its words clearly belong to another manner. There, the voice carries the
     manner.
   Lines with Spanish in them are kept out too: a clip of them gives the English clone an accent.
   Any OpenAI-style chat API works. The run prints the tokens it used:
   - the sorting is about 1.5 million tokens;
   - the check is about 9 million more. It drops about one line in nine in all. Of the strict manners it drops more: a
     third of the amused and bored lines, two in five of the excited ones, and nearly two thirds of the sad ones.
   With DeepSeek, the whole game costs a few dollars and takes about twenty minutes:
   `$env:DEEPSEEK_API_KEY = '...'; python -I mood_contexts.py takes-all.jsonl moods.tsv --takes --check --jobs 8`
   (`--base-url`, `--model`, `--key-env` for another API.) Some contexts are kept out by their names, whatever their lines
   say: police radio, megaphones, vocal effects, a drunk, a whisper. A clip of them would put that delivery into every line
   of the mood. So are the excited ones named for a fight, a chase or the police: the rush of a gunfight is not the joy
   of a passer-by.
2. **The clips** (several exports at once; 24 kHz, which is what the cloning model uses):
   `python -I make_refs.py takes-all.jsonl VoiceCity.refs $T --moods moods.tsv --jobs 8 --rate 24000`
   The takes file is best with the game's words in it (step 3 above): a clone follows its reference text. Inside a manner,
   the takes that sound like it go first, by loudness against the voice's usual level and by their words. Shouted and
   sworn lines go first for anger, loud ones for joy and fear, quiet ones for boredom, sadness and charm, and laughs for
   amusement.
3. Copy `VoiceCity.refs\moods` into your mods folder's `VoiceCity.refs`, in place of an older one: the clips of the
   earlier tones (`warm`, `cold`, `hostile`) are no longer read.

## Mission and story voices (optional)

The people of the game's own conversations (missions, street encounters, the story cast) have voices the ambient index lacks.
`VoiceCity.refs\story\<voice>.wav/.txt` gives each a clip of its recorded lines, with the game's subtitles as the words
([docs/voice.md](../../docs/voice.md#mission-and-story-voices)).

1. **Index the story pack and the audio archive** with SixNG: for both `pack/story000/story000` and `audio`, `sixng index`,
   `sixng audio --limit 0` and `sixng audio-meta`; and extract the text tables (step 1 of "The game's own words").
2. **Link the conversations' lines to their audio and subtitles:**
   `sixng dialogue-links --conversations pack/story000/story000 --text-table english-text.json -o dialogue_links.json`
3. **The clips:**
   `python -I make_story_refs.py dialogue_links.json english-text.json VoiceCity.refs/story $T --jobs 8 --rate 24000`
4. Copy `VoiceCity.refs\story` into your mods folder's `VoiceCity.refs`.

### Briefs for the story's characters

A story voice the mod has a clip for but no brief speaks as a passer-by with an invented name and trade. A brief in
`VoiceCity.characters.txt` (`<voice>|<name>|<persona>|<relation>|<models>`, `{you}` for the player's name) makes it the
character: how they talk, what they are to Jason and to Lucia. A line for Jason's or Lucia's voice replaces the mod's own
short one. The models are how the mod knows the character when the game's memory does not say its voice
([docs/voice.md](../../docs/voice.md#mission-and-story-voices)).

1. **A dossier per character**: the scenes they speak in, as transcripts, and who they talk with most. For every voice
   with a clip, named or not:
   `python -I story_dossiers.py dialogue_links.json english-text.json VoiceCity.refs/story/story.idx dossiers --unnamed --min-lines 1 --chars 15000 --models VoiceCity.pednames.txt`
   About 1,600 dossiers, 8 MB in all. 107 speakers have a name in the game's tables; hashing the model names gives 21 more
   (a story voice's id is the hash of its voice name: `cs_lori_heder` gives `lori_heder`). About 120 characters
   are tied to their models. Without `--unnamed`, only the named ones; `--min-lines 100` keeps the 57 with the most lines.
2. **The briefs**: give a language model `dossiers/INSTRUCTIONS.txt` and a few dossiers at a time (up to about 150 KB of
   them, 60 small ones). It answers one JSON object a line; save its answers as `.jsonl` files. A speaker nobody names gets
   a role for a name ("Store Clerk"). Read the answers: a model can take an alias for a surname, write a sound cue into a
   persona, or tell what happens later in the story.
3. **The file**: `python -I story_dossiers.py --assemble dossiers briefs-*.jsonl VoiceCity.characters.txt`, then copy it
   into your mods folder. A brief that breaks the format is left out and said; edit the file freely afterwards.

### The speakers' names

The game hands each line of its conversations to the subtitle renderer with the key of the speaker's name in its text
tables, not with a voice. `VoiceCity.speakers.txt` (`<name key> <name>`) names the keys of the characters the mod knows,
so that the mod gives each line to the right ped even when two speak at once
([docs/voice.md](../../docs/voice.md#subtitles)). Make it after `VoiceCity.characters.txt`, and again whenever that changes:

`python -I speaker_names.py english-text.json VoiceCity.characters.txt VoiceCity.speakers.txt`

then copy it into your mods folder. A character has several keys for its name, under labels not all known, so the script
takes every key whose text is a character's whole name or first name: about 1,200 keys of 400 names, 20 KB. A first word
that begins several names is a role ("Street ..."), not a first name, and is left out. Without the file, a line goes to
the ped speaking as it shows, and a speaker's key is tied to a ped once two of its lines agree. The game may show an
unnamed speaker by another word than its brief's role name; such a speaker is found the second way.

## Richer data (optional)

Everything below is optional and lives in [`../dump-pipeline/`](../dump-pipeline/README.md): measured voice profiles (sex, age),
a persona per voice written by a language model, street and interior names, ped model names. They need a dump of the game's map
and tables as well as the audio, and are the least polished part of the repository.

## Reading the game's tables yourself

What the scripts above rely on, found in build 1.0.2.1 and true of every take checked:

- An ambient take's wave is named `<context>_<NN>` (its stream id is `joaat("<context>_<NN>")` with the top 3 bits cleared);
  `NN` is the take, the variation the game plays.
- Its subtitle label is `"%X_%02d" % (voice hash ^ joaat(context name), take)`, hashed with joaat; the game builds it the
  same way at game+0x2A9D2E0, from the request of the line it plays.
- The speech metadata (`sixng speech-meta`) gives each context by its partial joaat (no final mix), as
  `GET_PLAYING_SPEECH_CONTEXT` does.
- A conversation's line keeps its own subtitle label: `sixng dialogue-links` reads it.

## Not included

- The scripts that find the **story characters'** voices (the protagonists) and calibrate them. They contain voice ids of one
  specific game build, and the protagonists' lines are not needed for the NPC conversations.
- Any data. Ever.
