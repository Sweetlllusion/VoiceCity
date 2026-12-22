# Voice: speech-to-text and text-to-speech

Voice is optional. Without it you pick replies from the LT menu and the NPC answers in subtitles (and the game's recorded
lines). With it you **speak** to the NPC (speech-to-text, STT) and the NPC **speaks back** in free words, in a voice cloned from
its own recordings (text-to-speech, TTS).

The mod treats the two as **two independent HTTP servers** with their own address, key, model and dialect, so either can be
swapped without touching the other. They may even be the same program, as in the default setup.

All settings are in `ViceVersa.voice.ini` in the mods folder. A fully commented sample is
[`config/ViceVersa.voice.ini.sample`](../config/ViceVersa.voice.ini.sample).

## What the plugin asks of the servers

| | Request | Reply |
|---|---|---|
| **STT** | `POST {stt_base_url}{stt_path}` (default `/v1/audio/transcriptions`), `multipart/form-data`: `file` (16 kHz mono WAV), `model`, `language`, optionally `prompt` (names of the moment) | JSON `{"text": "..."}` |
| **TTS** `audiocpp` | `POST /v1/audio/speech`, JSON: `model`, `input`, `voice` (a name in the server's voice library) or `voice_ref` + `reference_text` (inline base64 reference WAV), `response_format: "wav"` | WAV bytes (or JSON with base64 WAV) |
| **TTS** `openai` | `POST /v1/audio/speech`, JSON: `model`, `input`, `voice` (a named voice), `response_format: "wav"` | WAV bytes |
| **TTS** `custom` | `POST {tts_path}` with the body you describe in `tts_body` | WAV bytes, or JSON holding base64 WAV in a field named `audio`, `b64_json`, `audio_content` or `data` |

Every request carries `Authorization: Bearer <api_key>` when a key is set. **The audio must come back as WAV.** The player is
built with WAV decoding only: MP3, Ogg and FLAC are refused with a log line saying so. Ask the server for WAV (most have a
`response_format`/`format` option).

## Option A: audio.cpp (voice cloning, one server for both directions)

[audio.cpp](https://github.com/0xShug0/audio.cpp) is a C++/ggml inference runtime with an HTTP server that offers
OpenAI-style `/v1/audio/transcriptions` and `/v1/audio/speech` **plus voice cloning**. It is what this mod was developed
against, and the only option that clones the NPC's own voice.

### 1. Build or download the server

Follow audio.cpp's own README for your backend (CUDA, Vulkan, HIP, CPU). You want `audiocpp_server.exe`. Check its README for
the exact build command; for example on Windows with CUDA:

```powershell
.\scripts\build_windows.ps1 -Target audiocpp_server -Jobs 16 -DeploymentBuild
```

The `-DeploymentBuild` flag builds without the model manager and web UI, which is what you want for a server that only the
game talks to. (The default build includes a web UI and a model manager; the mod works with either.)

### 2. Download models

audio.cpp ships GGUF packages on [Hugging Face](https://huggingface.co/audio-cpp/audio.cpp-gguf). Take one STT and one or
more cloning TTS models:

| Role | Model (family id in the server config) | Notes |
|---|---|---|
| STT | Cohere Transcribe 2.0 **Nano** (`cohere_asr2`), q8 | small (about 1 GB), fast: well under a second for a short sentence on a recent GPU |
| TTS | **OmniVoice** (`omnivoice`) | the best clone of the three, a little drift in pitch; about 3 GB |
| TTS | **Pocket TTS** (`pocket_tts`) | the fastest, under 1 GB: pick it when latency matters more than likeness |
| TTS | Qwen3-TTS 0.6B (`qwen3_tts`) | the slowest of the three |

Other families audio.cpp supports (Whisper-style ASR, other cloners, Chatterbox...) can be listed the same way; the mod only
requires the OpenAI routes and, for cloning, the `voice_dir` voice library or inline `voice_ref`.

**GPU memory.** Leave room for the game. As a guide, on a 24 GB card the game took about 7 GB, a 35B-A3B local language model
about 8 GB with part of it in RAM, the STT 1 GB and OmniVoice 3 GB. Do not load all three TTS models while playing.

### 3. Describe your models in `vice-versa.config.json`

```json
"voice": {
  "exe": "C:\\audio.cpp\\build\\bin\\audiocpp_server.exe",
  "port": 8090,
  "backend": "cuda",
  "keyEnv": "AUDIOCPP_API_KEY",
  "models": [
    { "id": "stt",    "family": "cohere_asr2", "path": "C:\\models\\cohere-transcribe-2.0-nano-q8_0.gguf", "task": "asr",  "mode": "offline" },
    { "id": "omni",   "family": "omnivoice",   "path": "C:\\models\\omnivoice-q8_0.gguf",                  "task": "clon", "mode": "offline" },
    { "id": "pocket", "family": "pocket_tts",  "path": "C:\\models\\pocket-tts-english-q8_0.gguf",         "task": "clon", "mode": "offline" }
  ]
}
```

`id` is the name you give a model; `ViceVersa.voice.ini` selects them with `stt_model=stt` and `tts_model=omni`. `task`
is `asr` (speech to text) or `clon` (a TTS that clones from a reference). Model file names and `family` values come from the
audio.cpp package you downloaded.

### 4. Start it

```powershell
powershell -ExecutionPolicy Bypass -File scripts\start-voice-server.ps1
```

(or let the launcher's **Play** button start it). The script writes the server's own config JSON to
`%LOCALAPPDATA%\ViceVersa\voice-server-<port>.json` and starts `audiocpp_server --config` on `127.0.0.1:<port>`. Models load on
first use and stay loaded. The first run creates `ViceVersa.voice.ini` with an API key if none exists. Add `-SttOnly` to load
only the recogniser.

**About authentication.** Stock audio.cpp has no authentication; it listens on `127.0.0.1`, which is acceptable for one user on
one PC. The mod still sends `Authorization: Bearer <api_key>`, and the script passes the key in the environment variable named by
`voice.keyEnv`. If you want the server to *enforce* it (anything else on the machine can otherwise use it), patch the server
or put an authenticating reverse proxy in front. Do not bind it to another interface without that.

### 5. Check it

```powershell
curl http://127.0.0.1:8090/health
curl -H "Authorization: Bearer <api_key from ViceVersa.voice.ini>" http://127.0.0.1:8090/v1/audio/voices
```

and look for `voice:` lines in `ViceVersa.log` when the game starts.

### Voice cloning: the reference library

To speak as *that pedestrian*, the TTS needs a few seconds of that voice. The mod looks in `ViceVersa.refs\` (mods folder):

```
ViceVersa.refs\
   <voice id>.wav     9-12 s of the voice speaking, mono
   <voice id>.txt     exactly what is said in the .wav
```

`start-voice-server.ps1` turns the folder into the server's **voice library** at every start (`prompt_text`, one
`<voice id>|<words>` per line, plus `voice_dir` in the server config). A request then names the voice instead of carrying
the recording. The plugin asks `GET /v1/audio/voices` once and uses the NPC's voice id when it exists in the library, else
`default_male` / `default_female` (add `default_male.wav|txt` and `default_female.wav|txt` to cover voices without a clip), else
sends the reference inline (`tts_library=off` forces that).

The clips of the game's own voices are **not** part of this repository and cannot be: they come from your game files, on your
PC. Read [Whose voices these are](#whose-voices-these-are) before you make or share any. [`tools/build-data/`](../tools/build-data/README.md) holds the scripts the author used to make them. Without any clips
you still get speech, in two ways:

### Which voice an NPC has

The game has no native that tells a ped's voice. The mod asks the ped which of about 290 speech contexts it has, and compares
the answer with `ViceVersa.voices.txt`. About a third of the voices are **twins**: different people recorded for exactly the
same contexts, which that test cannot tell apart. For those, the mod reads the ped's voice from the game's memory, by the
same route the game's own context check takes. That way the NPC keeps the voice you heard before you spoke to it, and its
free words are cloned from that voice.

The reading is checked against the code of game build 1.0.2.1 (Xbox Series) before anything is called. With another
build, or patched code there, it stays off and `ViceVersa.log` says why. Without it, a twin is given one of its candidate
voices (`pin_voice=1`, the default), so its words are known but it sounds like another person from then on; with
`pin_voice=0`, it answers with recorded lines only. The reading wins over the probes whenever it names a voice of
`ViceVersa.voices.txt`, as it also catches near misses (a man matched to a woman's voice two contexts from his own). A
voice outside the index (a mission character's) leaves the probes' answer, unless it has a clip of its own (next section).
`read_voice=0` in `ViceVersa.voice.ini` turns the reading off. The log lines `voices: ... read from the game (N twins)` and
`... read from the game over the probes` show it at work.

### Mission and story voices

The people of the game's own conversations (a mission's, a street encounter's, the story cast) have voices of their own,
recorded for those conversations and not in the ambient index. `ViceVersa.refs\story\<voice id>.wav` and `.txt` give such a
voice a clip, made from its recorded lines with the game's own subtitles as the words
([`make_story_refs.py`](../tools/build-data/README.md)). When the mod finds one of those voices on a ped and has its
clip, it takes that voice as certain: the NPC's free words are cloned from it (`voices: ... a voice of the game's
conversations (...) with a clip` in the log). It has no recorded lines the mod knows, so it answers in free words only. The
server's library never holds these clips: each line carries its clip.

A story voice's id is the game's hash (joaat) of its voice name: `cal` is `f7550e55`. The mod finds it on a ped in three
ways, the first that answers wins:
1. **The game's memory**: the voice the ped holds (`read_voice`; build 1.0.2.1 only). It is never overruled by the other two,
   which are tried only when the memory holds no voice name (another game build, `read_voice=0`, a ped not given a voice
   yet); a ped whose memory holds an ambient voice of the index is that ambient voice.
2. **A conversation of the game's**: when a mission adds the ped to one of its conversations, the voice name it gives
   (`game conversation: ADD_PED_TO_CONVERSATION ... voice name "CAL" is f7550e55` in the log). Needs ViceHook 0.27.
3. **The ped's model**: the models `ViceVersa.characters.txt` names for the character (`cs_cal`; the player models for Jason
   and Lucia).

Then `ViceVersa.characters.txt` says who the voice is: its name, how it talks and what it is to Jason and to Lucia
([data-files.md](data-files.md), made by [`story_dossiers.py`](../tools/build-data/README.md#briefs-for-the-storys-characters)).

### A clip per mood

A clone copies the manner of its reference: a voice cloned from its insults says a kind line harshly, and the other way
round. `ViceVersa.refs\moods\<voice id>.<manner>.wav` and `.txt` hold the voice's own takes of one manner each:
`friendly`, `flirty`, `amused`, `excited`, `neutral`, `bored`, `sad`, `wary`, `annoyed`, `angry` and `scared`
([`make_refs.py --moods`](../tools/build-data/README.md#a-clip-per-mood-optional)). With `mood_voices=1` (the default), an
answer is cloned from the clip of its mood (warm uses friendly). A voice with no clip of that manner takes the nearest one it
has, never one of the other side:
- flirty: friendly, then amused;
- excited: amused, then friendly;
- friendly: amused;
- amused: friendly, then excited;
- sad: bored;
- annoyed: bored, then wary;
- angry: annoyed;
- scared: wary.

Every mood ends with neutral, and a voice with none of these clips keeps its usual one. The clip goes with each line (the
library holds one clip per voice). The log says once per voice and mood which clip was used
(`voice: <voice> in mood flirty: its own takes said friendly (the nearest it has)`). `mood_voices=0` always uses the usual
clip. Words spoken while the model is still writing (`stream_say=1`) come before the mood is known, and use the usual clip.

## Subtitles

`subtitles=1` (the default) shows the words of every line the mod plays or speaks. With ViceHook 0.14 or later they go
through the game's own subtitle renderer (`game_subtitles=1`, the default): they look like the game's, where the game puts
its own. With an older ViceHook, or `game_subtitles=0`, the mod draws them itself. `ViceVersa.log` says which at start
(`subtitles: ...`).

**The game's own ambient lines** (a passer-by's greeting, a remark, a retort: the game shows no subtitle for them) get one
too, from `ViceVersa.ambient.txt`: the words of every take of every voice, made from your game's files
([`make_lines.py --ambient`](../tools/build-data/README.md#subtitles-for-the-game-s-own-ambient-lines-optional)). For
about 60% of the takes they are the game's own: it keeps a subtitle for them in its text tables and never shows it. The
rest (ambient chatter, phone calls, which the game has no text for) are made by speech-to-text. The game chooses the take
of an ambient line itself and the mod does not know which (a search of the ped's memory for it froze the game 2.5 s a
look and never found it, so it was taken out). A line is shown only when its words are certain: the context has one take,
or all its takes say the same thing (about five lines in six), and the ped's voice must be certain too. Lines within
`ambient_range` metres (20) are shown, the mod's own lines always first, and in grey: the game's own markup for a line that
is not the scene's (`~COLOR_GREY~`, as its radio adverts' subtitles have), so they stand apart from your conversations.
The launcher's **Settings** tab turns them off ("Subtitles for passers-by", `ambient_subtitles` in `ViceVersa.llm.ini`; an
`ambient_subtitles` line in `ViceVersa.voice.ini` is read only when `ViceVersa.llm.ini` has none). Shown or not, the same
words tell the model what an NPC said just before you spoke to it, in quotes, instead of the kind of line it was.

**A conversation of the game's own** (a mission's, a story character's) is subtitled by the game. With ViceHook 0.27 or
later the mod reads those subtitles as the game shows them, gives each to its speaker, and tells the model what was said
in that exchange when you talk to one of its people afterwards (`game line:` in the log). The game hands a conversation's
line to its renderer with the key of the speaker's name in its text tables (the renderer's add with a speaker,
game+0x27F78E0 in build 1.0.2.1, named in [VISE](https://github.com/letilav0/VISE)). With `ViceVersa.speakers.txt`
([`speaker_names.py`](../tools/build-data/README.md#the-speakers-names)) the mod knows the name and gives the line to your
character or to the ped near you that is that character, even while another still speaks (`by its name` in the log).
Without it, or for a speaker it has no name for, a line goes to the ped speaking as it shows, and once two of a speaker's
lines agree, the rest of that speaker's lines go to that ped (`game lines: speaker ... is NPC #N from now on`), until two
minutes pass without one: the game shows many strangers by one word ("Local"), and the next one may be another. The words
are in your game's language; the model is told they were spoken in English. The log's `game lines:` line at start says
whether both adds are hooked ("with a speaker's ... too") and how many names the file gives. The voice the mission gives
each of its people (`ADD_PED_TO_CONVERSATION`, a hash in build 1.0.2.1) is what the mod speaks them in afterwards, with
that voice's brief: the log says `voices: NPC #N now has voice ...` when a watched NPC takes it.

### Default voices (no game data)

Give the TTS server two voices to clone, one male and one female, and every NPC of that sex will use them:

```powershell
scripts\install-default-voices.ps1 -Male me.wav  -MaleText "exactly what is said in me.wav" `
                                   -Female her.wav -FemaleText "exactly what is said in her.wav"
```

The script checks each clip (a real PCM WAV, 3-20 s, under the plugin's 5 MB limit, a text of a plausible length) and installs
it as `ViceVersa.refs\default_male.wav` / `.txt` and `default_female`. A good clip is 6-15 s of one person speaking clearly,
without music or noise. **Use only voices you have the right to clone**: your own, a friend who agreed, or a clip whose licence
allows it; do not clone a real person without their consent. Restart the voice server afterwards (it rebuilds its library).

Or skip cloning: Option B below names voices instead (`tts_voice_male`, `tts_voice_female`) and needs no clip.

These generic voices are what `generic_voices=1` ([settings.md](settings.md)) speaks with while the mod has no game data. Once
`ViceVersa.voices.txt` exists, an NPC whose own clip is in `ViceVersa.refs` speaks in it, and the default voices become the
fallback for the rest.

## Option B: any OpenAI-compatible server

For servers that implement OpenAI's audio routes (a hosted API, or local ones such as Kokoro-FastAPI, speaches or LocalAI;
check each project's documentation for the exact model and voice names):

```ini
# ViceVersa.voice.ini
enabled=1

stt_provider=openai
stt_base_url=http://127.0.0.1:8000
stt_model=Systran/faster-whisper-small
stt_path=/v1/audio/transcriptions

tts_provider=openai
tts_base_url=http://127.0.0.1:8880
tts_model=kokoro
tts_path=/v1/audio/speech
tts_voice_male=am_adam
tts_voice_female=af_bella
```

- `tts_voice_male` / `tts_voice_female` name the voices used for every NPC of that sex.
- For individual NPCs, add `ViceVersa.voicemap.txt` beside the plugin, one `<voice id> <voice name>` per line.
- These servers have no cloning, so NPCs sound like the named voices, not like their recordings.
- `base_url` and `api_key` at the top of the ini are the defaults for both servers; the `stt_*` / `tts_*` keys override each.

With OpenAI itself, `tts_base_url=https://api.openai.com`, a key, and `tts_model=gpt-4o-mini-tts` (and a recent OpenAI voice name)
is the same shape. Hosted speech is not exercised by this repository's tests beyond the request and reply formats; try it with
the offline test and your key before relying on it. Everything you say and everything the NPC says goes to that provider.

## Option C: any other text-to-speech route

For a server with its own JSON API, use the `custom` dialect and describe the body. `{text}`, `{model}`, `{voice}`,
`{ref_b64}` and `{ref_text}` are replaced by JSON **strings** (already quoted, so don't add quotes around them):

```ini
tts_provider=custom
tts_base_url=http://127.0.0.1:5002
tts_path=/api/tts
tts_model=my-model
tts_voice_male=narrator_m
tts_voice_female=narrator_f
tts_body={"text":{text},"voice":{voice},"format":"wav"}
```

The reply must be WAV bytes, or JSON with base64 WAV in `audio`, `b64_json`, `audio_content` or `data`. A server that only
returns MP3 needs a small adapter in front of it (a few lines in any web framework), or a setting that selects WAV.

## LuxTTS: a second voice out, chosen in the launcher

[LuxTTS](https://github.com/ysharma3501/LuxTTS) (Apache-2.0) is a small, fast voice-cloning model built on ZipVoice. Vice Versa
can use it for the voice out, next to the audio.cpp omni model, and the launcher's **voice engine** row picks which one speaks:
`omni` (the default) or `LuxTTS`. Speech-to-text stays on audio.cpp either way.

It runs through `scripts/luxtts-server.py`, a small local server that answers the same speech request as audio.cpp. It listens
on 127.0.0.1 port 8092 (`luxtts.port`). A plugin built before LuxTTS was added reads the server's empty voice list as "none of
the NPCs' voices can be spoken" and every NPC falls back to recorded lines: rebuild it, or keep `tts_library=off` in the ini.

**What we measured** (one RTX 4090, the game's reference voices, English lines; the scripts are not in the repository): LuxTTS
and the omni model run at about the same speed once the GPU is free (real-time factor 0.10 for both). The omni model was more
accurate: a word error rate of 0.8% against 2.5% for LuxTTS, measured by the mod's own speech-to-text. LuxTTS starts faster (cold
first line 0.8 s against 2.9 s) and dropped no requests, where the audio.cpp server dropped a few and the mod had to retry.
Speaker similarity and naturalness were not measured. Listen before you choose.

### Install LuxTTS (once)

1. Install Python 3.10 or 3.11 and an NVIDIA driver with CUDA (or use `device` `cpu`: slow).
2. Clone the source, then make a virtual environment and install its requirements:

   ```
   git clone https://github.com/ysharma3501/LuxTTS.git
   git clone https://github.com/ysharma3501/LinaCodec.git
   python -m venv luxtts-venv
   luxtts-venv\Scripts\python.exe -m pip install torch torchaudio --index-url https://download.pytorch.org/whl/cu124
   luxtts-venv\Scripts\python.exe -m pip install -r LuxTTS\requirements.txt
   ```

   The requirements list LinaCodec as a git dependency: if pip cannot clone it, install the folder you cloned instead
   (`pip install --no-deps .\LinaCodec`, then the other requirements without the `LinaCodec` line). Install torch with the
   CUDA build that matches your driver (the command above is CUDA 12.4). The optional `k2` package is not needed; without it
   LuxTTS uses a slower PyTorch fallback.
3. Test it by hand once. It downloads the model (about 1 GB) from Hugging Face on the first start:

   ```
   luxtts-venv\Scripts\python.exe -I scripts\luxtts-server.py --src LuxTTS
   ```

   Stop it with Ctrl+C when it says ready.

### Configure it

In `vice-versa.config.json` add a `luxtts` block (the example file shows it):

| key | what |
|---|---|
| `python` | the Python of the virtual environment (`luxtts-venv\Scripts\python.exe`) |
| `src` | the LuxTTS source folder (the clone; it holds `zipvoice`) |
| `port` | 8092 |
| `device` | `cuda` (or `cpu`) |
| `defaultRef` | optional: a reference wav for the mod's warm-up request. Without it the first NPC line is slower |
| `caBundle` | optional: a certificate file for the first model download, only when an antivirus or proxy re-signs HTTPS and Python does not trust its certificate |

Then the launcher's Play pane has **voice engine**: `omni` or `LuxTTS`. Choose LuxTTS and keep voice out on: Play starts the
LuxTTS server (its own window, about 20 seconds to load) beside the audio.cpp server that still does speech-to-text. Choose omni
again and the mod goes back to audio.cpp; a LuxTTS server that the launcher started is stopped when voice out goes off or the
omni engine is chosen.

Without the launcher, `scripts\vice-versa.ps1 -TtsEngine lux` (or `omni`) writes the same choice to `ViceVersa.voice.ini`
(`tts_model`, `tts_base_url` and, for LuxTTS, `tts_library=off`), and `scripts\start-luxtts-server.ps1` starts the server.
The ini then reads:

```
tts_model=lux
tts_base_url=http://127.0.0.1:8092
tts_library=off
```

Nothing else changes: the reference recordings, the cloning, the warm-up and the fallback to the default voices work as with
omni. LuxTTS keeps no voices by name, so the mod sends each game voice's recording (`ViceVersa.refs`) with the request. A server
that answers the voice list with no voices at all is treated the same way, so `tts_library=auto` works too.

Not checked yet: how it sounds in the game (we measured the words, not the voice), and LuxTTS in a long session with a busy
card. Decide by ear.

## Latency

A spoken turn is: record, STT (~0.2 s), the model writes, TTS (0.1-0.7 s per piece). The mod hides most of it:

- `stream_say=0` (default): the whole answer is sent to the TTS once the model has written it, and is read as one sentence.
- `stream_say=1`: the model's answer is read as it is written and each clause is sent to the TTS as soon as it is complete;
  pieces play back to back. First audio is heard sooner (usually 2-4 s after you stop speaking), but each piece is read on
  its own, with the falling tone and pause of a finished sentence, so a line can sound cut in the middle.
- `tts_model=pocket` (a smaller model) trades some likeness for lower latency; running the TTS on the GPU while the language
  model writes slows both, so a second GPU, a smaller TTS or a hosted TTS also helps.
- `tts_hedge_ms=3000` asks again on a second connection when a line is not back in time (guards against a stalled loopback
  transfer; the first answer wins). It does so only when that line is the one line in flight: a server with a queue is busy,
  not stalled, and asking again would double its work.
- `tts_stale_ms=15000` drops a line that was asked for that long ago when a later line is already waiting behind it, so a
  server that is behind does not replay answers to things you said a minute ago. The newest line is always waited for.
- `warm_up=1` makes a short line at start so the first real one is not slow.

### When the voice is slow: the game and the voice model share one graphics card

This is the usual cause of "the NPC answers, but only after 10-30 seconds, or not by voice at all". The game uses the whole
GPU, and a text-to-speech model running on the same card (audio.cpp with the CUDA backend) waits for its share of it. Memory
is rarely the problem; compute is. Measured on one PC (an RTX 4090, the game at 4K with DLSS frame generation, audio.cpp's
CUDA backend, a four-turn conversation, time to make one piece of speech):

| Game frame cap | Time per piece | Timeouts (30 s) |
|---|---|---|
| none | 8-29 s | many |
| 60 fps | 3.5 s, then stalls | yes |
| 40 fps | 6 s on average, up to 30 s | 2 |
| **30 fps** | **1.3-2.9 s** | **none** |

Your numbers will differ with the card, resolution and settings. What helps, in order of how much it costs you:

1. **Cap the game's frame rate** while you use voice. A cap leaves the GPU time the voice model needs. With the larp loader it
   is the environment variable `LARP_FRAME_RATE=30` (see the loader's own documentation); any frame limiter of the game, the
   driver or a tool such as RTSS should do the same, but only the loader's was measured. Try 30, then 40.
2. **Lower the game's load**: a lower resolution or a performance upscaling mode frees GPU time without capping.
3. **Run the voice server on another PC**, or a second graphics card. The plugin only needs `base_url` in
   `ViceVersa.voice.ini`. On the other PC run `scripts\start-voice-server.ps1 -BindHost <that PC's address>`, and reach it over a
   network you trust: **stock audio.cpp checks no key**, so use a VPN (Tailscale, WireGuard) or a proxy that checks it, never
   an open network. The language model can live there too ([language-models.md](language-models.md#a-model-on-another-machine)).
4. **A smaller or hosted text-to-speech model** (`tts_model=pocket`, or Option B/C below).
5. Not a fix: the CPU backend (audio.cpp's `omnivoice` model on the CPU did not finish one sentence in 400 s on the test PC),
   and an integrated GPU (the audio.cpp build used here has `cpu` and `cuda` backends only; Vulkan or SYCL would need a rebuild
   and a weak iGPU would not be quick).

The log says what is happening: `voice: "..." (made in 2310 ms, ...)` per line, `not back after 3000 ms` when it is slow, and
`dropped (asked for 21 s ago ...)` when a stale line was skipped.

## Whose voices these are

Voice cloning makes a speech model imitate a recording. That deserves a few plain rules:

- **This repository ships no voice.** No recording, no reference clip, no model, no data made from a game. Everything of that
  kind is made on your PC, from your own copy of the game, and stays there.
- **Clips extracted from the game belong to their owners** (the studio and the actors). Using them privately, to run the mod on
  the game you own, is one thing. **Do not share them**, nor `ViceVersa.refs`, nor `ViceVersa.voices.txt`, nor recordings of
  what the cloned voices said, nor a build of the mod that contains any of it.
- **The generated speech imitates a performer's voice.** Do not post it as clips, videos or streams that present it as the
  real actor, and do not use it to impersonate anyone. A streamed or recorded playthrough is your own call; label the voices
  as synthetic.
- **For the default voices, use only voices you have the right to clone**: your own, a friend who agreed, or a clip whose
  licence allows it ([above](#default-voices-no-game-data)). Never a real person without their consent. The scripts and
  models of this project do not check that for you.
- **Check the licence of every speech model you download**: each one has its own terms, and some forbid cloning or commercial
  use. [credits.md](credits.md) names the projects; the terms are theirs.
- **Hosted speech providers** (Option B and C) receive the NPC's *words*, and with a cloning provider the reference clip as
  well. Do not send them clips you may not share.

This is the author's reading of common sense, not legal advice, and the rules of your country and of the game's publisher
apply.

## Adding another dialect

Both dialects live in one place, [`plugin/speechapi.cpp`](../plugin/speechapi.cpp) (declared in `speechapi.h`): functions that
build the request (path, body, content type) and read the reply, with no network code. To support a new server:

1. Add its name to `sttProviders()` / `ttsProviders()` and a branch in the STT or TTS request builder and reply reader.
2. If it needs new ini keys, add them in `plugin/config.cpp`'s voice reader and `config/ViceVersa.voice.ini.sample`.
3. Add cases to `plugin/llmtest.cpp` (the speech tests build each request and read canned replies, including a refused MP3).
4. `llmtest.exe` must end with `all passed`.

If the new server only needs a different JSON body, the `custom` template needs no code at all.
