# Changelog

All notable changes. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[Semantic Versioning](https://semver.org/) once there is a 1.0 (until then, expect changes in any release).

## [Unreleased]

- **Speak another language**, off by default, never in game (`translate_speech=1`): what you say is put into English by
  a short request of its own to the model, and the NPC is asked with the English. A line that is clearly English is not sent.
- **LuxTTS on the processor** (`--device cpu` of `luxtts-server.py`): lines came out cut short and very short ones failed.
  They are now as long as on the graphics card. `--threads` sets how many processor threads it uses (8).
- **Indoor place names no longer call the function that crashed.** The game's
  `GET_INTERIOR_LOCATION_AND_NAMEHASH` faulted on every call in play, inside a lock, which can hang the game. It is not
  called any more. The interior's key is read from the game's list of interiors instead, with ViceHook's `memRead`,
  which cannot crash (`interior_names`, on by default).
- **Quieter spoken replies**: the default `volume` is now 0.5 (it was 1.0, much louder than the game's own lines). A
  value set in `VoiceCity.voice.ini` is kept.
- **Ambient subtitles only nearby** (`ambient_subtitle_range`): a shorter distance for what is shown than for what is heard.
- **Talk that stays on what was said.** The system prompt now asks for street talk the way improv partners do it (answer
  first, add one small thing, keep it short, give little away), and a passer-by's invented persona goes after the game's
  facts as a backstory to draw on, not a subject to bring up.
- **Quiet the people around while you talk**, off by default, never in game (`quiet_radius`): within that many metres
  of you they neither speak nor react on their own until the conversation ends. Story characters are left alone.
- **Long ambient subtitles in pieces**, off by default (`split_subtitles=1`): a sentence or two at a time.
- **The NPC hears the people around it, off by default** (`overhear=1`): the model is told what was said around the NPC
  you talk to in the last minute, not only what it said itself, in time order and every line whole. Each is marked
  with how far its speaker is, and the model is told to take the near ones as close talk and the others as background.
  It uses the passers-by's words the mod is sure of and the game's conversation subtitles. Never run in game.
- **Exact subtitles for ambient lines, off by default, never in game** (`exact_lines=1` in `VoiceCity.voice.ini`,
  ViceHook 0.39 or later): the name of the recording the game plays tells the take, so a line whose takes differ is
  shown, and told to the model, with its own words.
- **A speech probe, off by default** (`speech_probe=1`, ViceHook 0.39 or later): each line a ped near you starts is
  logged with the recording, voice and length the game gives it, to learn whether they tell which take plays.
- **Renamed from Vice Versa to Voice City** (another mod had the name). The plugin is `VoiceCity.asi`, its files are
  `VoiceCity.*` and your settings file `voice-city.config.json`. Files of the old name are renamed when the plugin first loads
  ([docs](docs/installing.md#coming-from-an-old-name)).
- **The game's own words for its lines.** The game keeps a subtitle for about 60% of its ambient takes in its text tables
  and never shows it, under the label `"%X_%02d"` of the voice hash XOR the context's hash and the take.
  `tools/build-data/game_text.py` reads them. Speech-to-text is needed only for the rest (ambient chatter, phone calls,
  breaths), which halves the hours it takes. Where the two differ, the game's words win:
  - the mod's own lines (`make_lines.py --game`);
  - the clips' reference texts.
  Of the 44,000 recorded takes the mod plays that the game has words for, the transcription had 17,000 slightly wrong
  (a misheard word, a contraction written out).
- **Subtitles for the game's own ambient lines**, which the game shows none for: a passer-by's greeting, a remark, a
  retort (`ambient_subtitles`, `ambient_range`; `VoiceCity.ambient.txt`, from `make_lines.py --ambient`):
  - A line's words are shown when they are certain: the context has one take, or all its takes say the same thing. That is
    about 270,000 contexts of 780 voices.
  - Which take the game plays is not read, so the words of a context whose takes differ are not shown (see Fixed: the
    search for it froze the game).
  - The words also tell the model what an NPC said before you spoke to it, quoted, whether they are shown or not.
  - They are shown in grey (the game's own `~COLOR_GREY~` markup), apart from the lines of your conversations.
  - The launcher's Settings tab turns them off ("Subtitles for passers-by": `ambient_subtitles` is now a key of
    `VoiceCity.llm.ini`; one in `VoiceCity.voice.ini` is read only when `VoiceCity.llm.ini` has none). Before, turning
    them off also kept their words from the model.
  ([docs](docs/voice.md#subtitles))
- **Subtitles through the game's own renderer** (ViceHook 0.14 or later; `game_subtitles=1`, the default). With an older
  ViceHook, or `game_subtitles=0`, the mod's overlay draws them as before.
- **Three new moods**: flirty, excited and sad, beside friendly, warm, amused, neutral, bored, wary, annoyed, angry and
  scared. Before, a model's "flirty" or "excited" became warm. The scripted replies, the face line, the acts and the roster
  treat flirty and excited as friendly, and sad as calm.
- **A clip per mood**: an answer is cloned from the voice's own takes of its mood (eleven manners; warm uses friendly), so
  that a kind line is not said in the manner of an insult (`mood_voices`, `VoiceCity.refs\moods`, `make_refs.py --moods`).
  A voice with no clip of the mood takes the nearest one it has, never one of the other side.
  - The manner of each of the game's 6,400 speech contexts is read by a language model from its name and lines
    (`mood_contexts.py`). Then each line is checked against it: a line whose words belong to another manner is left
    out (an insult among amused lines).
  - The takes of a manner are picked by loudness and words: shouted, sworn lines for anger, quiet ones for boredom and
    charm, laughs for amusement.
  ([docs](docs/voice.md#a-clip-per-mood))
- **Mission and story voices**: a ped whose voice is one of the game's conversations' (a mission's, a street encounter's)
  and not in the ambient index now speaks, cloned from a clip of its own recorded lines with the game's subtitles as the
  words (`VoiceCity.refs\story`, `make_story_refs.py`). Before, it answered nothing. 1,621 voices have one.
  ([docs](docs/voice.md#mission-and-story-voices))
- **Briefs for the story's characters**: `tools/build-data/story_dossiers.py` gathers the scenes each of the story's people
  speaks in, named or not. A language model reads them and writes who they are, how they talk and what they are to Jason
  and to Lucia, for `VoiceCity.characters.txt`. A brief may name the player in its persona too (`{you}`).
  ([docs](tools/build-data/README.md#briefs-for-the-storys-characters))
- **Mission characters in their mission voice**: the voice a mission gives a ped in one of its conversations comes first,
  whatever voice the ped holds besides. The game speaks the mission's lines in that voice; before, a mission's man who also
  held an ambient voice answered in that one, with a stranger's persona, right after twenty lines in his own. Build 1.0.2.1
  passes that voice to `ADD_PED_TO_CONVERSATION` as a hash, not a name, so it was never taken before. A watched NPC takes the
  new voice at once (`voices: NPC #N now has voice ...`).
- **Story characters known without the game's memory**: a story voice is the game's hash of its voice name. When the
  ped's voice cannot be read (another game build, `read_voice=0`), the mod finds it from the voice a mission gives the
  ped in one of its conversations, then from the ped's model (a fifth field of `VoiceCity.characters.txt`: `cs_cal`). Every
  voice the game holds is checked against the story's, not only its first. The speech-to-text hint names Jason, Lucia and
  the NPC you talk to, not every character of the file.
  ([docs](docs/voice.md#mission-and-story-voices))
- Fixed: the built-in Jason and Lucia were set field by field in the wrong order (the name in the model, the persona in
  the name). Their briefs read as their relation.
- **The game's conversations, read** (ViceHook 0.27): the subtitles the game shows are read as it shows them and given to
  the ped speaking. When you talk to one of its people afterwards, the model is told the words of that exchange, and the
  Live tab lists them. The game shows its conversations' lines through a second function of its renderer, the add with a
  speaker (named in [VISE](https://github.com/letilav0/VISE), MIT), and the mod reads both: before, it read only the plain
  add, and not one line of a mission was taken in play, with the game's subtitles on and the lines on screen. The game
  gives each line the key of its speaker's name in its text tables: `VoiceCity.speakers.txt` names those of the
  characters the mod knows (`tools/build-data/speaker_names.py`), and a line goes to your character or to the ped near
  you that is that character, even while another still speaks. A speaker with no known name is tied to the ped speaking
  as two of its lines show, until two minutes pass without one (the game shows many strangers by one word, "Local"). In
  the first conversation read in play, one line of ten had gone to the wrong one of its two speakers before. The words
  are in the game's language (a French game's subtitles are French); the model is told they were spoken in English.
  ([docs](docs/voice.md#subtitles))
- `make_refs.py`: the takes it picks spread over the voice's contexts, as they were meant to (they did not).
- Builds against the ViceHook 0.27 SDK; the newer functions are looked up at run time, so ViceHook 0.3.4 still loads it.
- Voice engine choice in the launcher: `omni` (audio.cpp, the default) or `LuxTTS` (a second voice out, `scripts/luxtts-server.py`,
  port 8092). See [docs/voice.md](docs/voice.md#luxtts-a-second-voice-out-chosen-in-the-launcher).
- **The Live tab on your phone**: its **On my phone** button (or `scripts\start-live-web.ps1`) serves it as a page made for
  a phone, read only, and with Tailscale puts it on your own devices over HTTPS (never on the internet). The button shows
  the address as a QR code for the phone's camera, and copies it; Stop, or closing the launcher, takes the page off again
  ([docs](docs/launcher.md#the-live-tab-on-your-phone)).
- **`llmtest replay` and `llmtest talk`**: play the scenes of your conversation log again against a model, or type your own lines
  in one of them ([docs](docs/language-models.md#replay-your-own-conversations)).
- An NPC's job from the game's own lines: a ped heard saying `bartender_welcome`, or whose voice has a dancer's or a bouncer's
  lines, is told to the model as their job (certain, like a uniform). Dancers, bartenders, bouncers, bottle girls, wait staff,
  clerks, security, promoters.
- **Twin voices told apart**: about a third of the voices share their whole repertoire with another voice, so the context
  probes could not say which one a ped has. Such an NPC was given one of the twins (`pin_voice`), so once you spoke to it,
  it sounded like another person (with `pin_voice=0`, it only answered with recorded lines). The mod now reads the ped's
  voice from the game's memory, by the route the game's own context check takes. Only in build 1.0.2.1 and only when the
  code it relies on is the code studied, byte for byte. In the first session it named the probes' voice for all 8 exact
  matches. It also corrected a man the probes had matched exactly to a woman's voice: his own was a man's voice 2 contexts
  away. So it now wins whenever it names a voice of the index; a voice the index lacks leaves the probes' answer.
  `read_voice=0` in `VoiceCity.voice.ini` turns it off ([docs](docs/voice.md#which-voice-an-npc-has)).
- **The model picks the face**: a new field, `face`, names one of the NPC's own recorded lines. The mod plays it silently
  under the spoken words, so the face and arms go with what is said. The mod checks that the line suits the mood. When it
  does not (an angry line under gentle words), the mod takes a line of the NPC's that does, or keeps the face still.
- **JSON answers**: `answer_format=auto|bars|json` in `VoiceCity.llm.ini`. With `auto` (the default), DeepSeek, OpenAI, Groq
  and Mistral answer with one JSON object, which their APIs hold them to; llama-server and the others keep the bar line.
  Against DeepSeek, 99 of 99 answers were read as JSON, against 98 of 99 with bars. The field was given in every JSON answer,
  but in two of three bar answers ([docs](docs/language-models.md#what-the-model-has-to-do)).
- **The pass log**: with `conversation_log=1` the plugin writes every request to the model and its response, whole, to
  `VoiceCity.passes.jsonl`, with whether the answer was used and why not, and answers that came back too late. In the
  launcher's Live tab, click an NPC's line to see the pass behind it.
- `VoiceCity.prompt.txt`: the system prompt as last sent. The launcher's Prompts tab shows it, read only.
- The Live tab shows more of each scene:
  - the acts the model may choose;
  - for each turn, the act it chose, and whether it was done or refused (and why);
  - the face line, and the lines that moved the face;
  - the two replies the menu offered next;
  - what the NPC was heard saying before you spoke, and whether the game had it in a conversation of its own.
- An NPC the game had in a conversation of its own (a mission's lines) in the last five minutes: the model is told it
  happened. It is not told the words, which the mod cannot read, but it no longer acts as if you had never spoken when you
  thank them for their advice.

### Changed

- The log says more about what is not yet read from the game: whether the hook on the game's subtitles is in their path
  at all (it says so the first time it sees one of the mod's own; no game line was ever taken in play), why an ambient
  line got no subtitle (a context with no name, each named once; a voice with no takes; takes that differ), and a story
  character the game files leave unnamed by the name `VoiceCity.characters.txt` gives it, not by its hash.
- An NPC using a phone in a scenario is "standing with his phone out", not "standing on their phone" (read as standing on
  it), and the scenario words' "their" says "his" or "her" once the NPC's sex is known.
- **`lipsync` is now off by default**: the NPC's mouth moved by playing one of its own recorded lines with its voice at
  volume 0, and in play the game still plays that line aloud, under the cloned words. Turn it on again where the game
  honours the volume.
- **An NPC remembers the whole talk, and picks it up again**: talked to again within two minutes of the last scene (it
  walked off and you followed, you looked away), the talk goes on from that scene's own messages, told how long it has
  been and what is true now. Before, every press on an NPC that was walking away started a new scene. What is kept of a
  scene for later is now as many of its exchanges as fit in 800 characters, not the last two cut at 90 (a talk about
  being "the cops" five turns before its end was forgotten). A story character no longer gets this session's scenes
  twice, from its notes and from its memory (six copies after three scenes).
- **Less small talk about the hour, fewer questions back**: the prompt says the scene's facts are the world the NPC lives
  in, not a topic (the hour at most once a scene), that a persona's habit or catchphrase shows now and then, not in every
  answer, and that most answers end on a statement. Replayed on 8 scenes of a real session (DeepSeek): answers naming the
  hour went from 10 of 13 to 5, and those ending on a question from 10 to 5.
- The Y button no longer scans the game's 200,000 interaction ids (360 to 570 ms of a frozen frame at each press) when the
  NPC you talk to is an ambient one: only a scripted NPC keeps the game's own menu, which may have an option on Y.
- `stream_say` is now off by default: the whole answer goes to the voice once the model has written it. Read in pieces, a
  sentence could be cut in the middle.
- **Calmer NPCs**: the prompt says most people are civil with a civil stranger, and an NPC's recorded lines are only what its
  voice happens to have, not its temper. In replays of a real session, about one answer in six now reads hostile, against
  about one in three before. Acts are now asked for when the words say the NPC does them ("I'm out of here"
  walks away).
- An invented menu label no longer loses the whole answer: that menu slot keeps the script's choice.
- **The crowd and the traffic**:
  - "Traffic is heavy" is no longer told to the model.
  - The people counted are those on foot within 15 m, on the same level. The drivers of passing cars and people on a floor
    above made every street "crowded".
  - The words are plainer ("Other people are around."; "Many people" only past 12).
  - A count that changes during the scene is no longer sent as news.
  - Police nearby are a sentence of their own, still told as news.
- **Safer with servers and pages it does not control**: the HTTP client follows no redirect (and sends nothing when it
  cannot make sure of that), drops line breaks from header values, refuses a bad port and a URL with a password in it,
  and drops an answer over 64 MB. The log warns when an API key would go to another machine over plain `http://`.
  The launcher's page is sandboxed explicitly, cannot navigate or open a window, and is refused every permission.
- **The plugin's cost per frame is watched**: once a minute, when its slowest frame took over 4 ms, the log says so
  (`frame:`).
- **Less work on the game's frame**: a voice whose clip goes with every line (a story voice, or a server without a voice
  library) no longer reads and encodes its clip (up to 5 MB) for each line; the last twelve are kept. Whether a voice has
  a clip is asked of the disk without reading the file. A subtitle the mod draws itself is laid out once, not measured
  word by word every frame.
- **`VoiceCity.ambient.txt` loads three times faster and takes half the memory**: its 384,000 lines are read in one go
  into one buffer with a sorted index (`ambientfile.*`), about 110 ms and 23 MB, against 350 ms and 47 MB for a table
  entry per line. Every line gives the same words as before.
- The conversation log and the model's passes stay open between events, each line flushed as it is written: about
  0.06 ms an event on the game's frame, against 0.6 ms to open and close the file each time. The launcher's Live tab
  reads only the last 3 MB of the log, not the whole file, so the log can grow as long as you play.
- For contributors:
  - `AGENTS.md` (read by coding agents, and a quick map for anyone) says where to start, which module writes each log
    prefix, the checks, and the rules.
  - The build-data scripts of this release (`story_dossiers.py`, `make_story_refs.py`, `mood_contexts.py`, `make_refs.py`)
    are split into named steps, with the same output byte for byte; the folder's README maps each script to what it makes.
  - The plugin's long functions are split into named steps: the frame (`voicecity.cpp`), a turn (`turn::stepTurn`), the
    start of a scene (`mind::ensureMind`), identifying a voice (`voices::identify`) and loading the voice files, the
    system prompt (`director.cpp`), an NPC's acts and each frame of a scene (`actor.cpp`), what the game says of a scene
    (`live.cpp`), an HTTP request (`llm.cpp`), the voice server's frame (`vox.cpp`) and the offline tests (`llmtest.cpp`).
    The test command file is a table of small commands (`remote.cpp`), and every ini file is read by one tested reader
    (`textfile.h`).
  - `llmtest system-prompt` prints the system prompt as the mod sends it.
  - `docs/architecture.md` says how an NPC becomes a voice and a character (`voices::identify`, then `characters::find`).

### Fixed

- **The game froze for up to 1.3 s on a press of Y at a mission's character**: to know whether the game's own menu has an
  option on Y, the mod asked the game about 200,000 interaction ids in one frame. That took 4 ms in earlier sessions and
  358 and 1,277 ms on 2026-12-22. The ids are now asked a few at a time, 2 ms a frame, while such a character is locked
  on, and a press asks only those found (the log says what a whole pass cost, and when a press came before one ended).
- **The game hitched for about 160 ms every few seconds, all session long**: the mod asked ViceHook for the missions'
  start and end, only to log them (none ever was). While a plugin asks, ViceHook searches the game's script heaps on the
  game's frame, 100 to 300 ms each time, every 20 times what the last search took. The mod no longer asks.
- **Insert (reload the plugins) switched the mod off for the rest of the game**: the audio thread held the plugin until
  told to stop, and only the plugin's unloading told it, so the old copy was never unloaded. It kept its claim to the game,
  and every new copy stood aside ("another copy of Voice City runs in this game"). The mod now lets go in ViceHook's unload
  handler, which runs before the reload; Insert never reached the mod's own key handler, as ViceHook keeps its keys. And a
  reload's copy now beats a copy of an earlier load, so installing this build and pressing Insert works even in a game
  that an older build had already switched off that way. The old copy is now also freed: its threads return once told to
  stop, and the C runtime lets the plugin go as each returns (an old copy stayed loaded, idle, until the game closed).
- **The game froze for 2.5 s a dozen times in the first minutes of play**: to read which take of an ambient line the game
  plays, the mod searched the ped's memory two pointers deep, on the game's frame, for the first twelve lines heard. It
  found the take in no session. The search is gone.
- Long-term memory (`VoiceCity.roster.jsonl`) could be cut short on a full disk: a write that failed was not noticed, and
  the short file replaced the good one. The street's memory (`VoiceCity.memory.txt`) was emptied and written again in
  place when it passed 300 lines, so a crash at that moment lost it. Both are now written to a temporary file and moved
  into place only once whole; a failure keeps the old file and says so in the log.
- An API key longer than 159 characters (an OpenAI project key, `sk-proj-...`) was cut short in `VoiceCity.llm.ini`, so
  every request failed; `special_models` held at most nine models. A value now runs to the end of its line, whatever its
  length. In `VoiceCity.voice.ini`, `subtitles = 0` (with spaces around the `=`) is no longer ignored, and a file saved
  with a byte order mark (Notepad's UTF-8) reads its first key.
- The launcher's Play tab said "No voice server set up" beside "Voice server on 8090" whenever the omni engine was picked.
- An NPC that stretched, or stopped following you, forgot it by the next scene: those two acts had no sentence in its
  memory.
- `VoiceCity.prompts.txt`: a line over 2047 bytes was split in two, its tail kept as a line of its own; a file saved as
  "UTF-8 with BOM" lost its first section; and a line cut at the 800-byte cap could end inside an accented letter. The
  player's `VoiceCity.looks.txt` and `VoiceCity.places.txt` lost their first entry to the same mark. Every text file the
  mod reads now goes through one reader that takes lines of any length and skips the mark.
- When a spoken line was sent again to the second voice connection, the first connection's answers waited a frame, and
  a later retry of that line could go back to the connection it was already on.
- A spoken line the voice server had just been asked for could be dropped as stale, or asked for twice at once. Its time
  stamp could be later than the frame's clock, and the subtraction went below zero.
- **Every answer twice** under larp-more-better: its mod loader loads `VoiceCity.asi` itself while ViceHook loads a copy of it,
  so two plugins ran (two requests and two voices per turn, every log line twice). One copy now runs and the other stands aside
  with a log line; `LARP_PLUGIN_HOST=ViceHook.dll` keeps lmb from loading it at all ([troubleshooting](docs/troubleshooting.md)).
  The launcher's Live tab shows a log written twice once, and a recorded line it has no words for as
  "(a recorded line: ...)", not as its bare name.
- **With LuxTTS, no NPC spoke its own words**: the server's empty voice list read as "no voice can be spoken", so every NPC
  answered with a recorded line that had nothing to do with what was said. An empty list now means "send each voice's
  recording"; `voice-city.ps1 -TtsEngine lux` also writes `tts_library=off`.
- When an NPC's voice cannot be cloned, the model is told plainly to pick a recorded line (DeepSeek wrote free words anyway on
  every such turn, and the script's unrelated reply played): replayed on the strip-club scenes, 7 of 8 turns now got a fitting
  recorded line.
- A voice whose every match is of the other sex no longer gives its persona to the ped (a female bartender was played as "a dog
  walker in his forties").
- Speaking another language than English to an NPC (French, Spanish, any): the prompt now says the language is the player's,
  not the story's (in the game the player's character speaks English), so the NPC understands it and answers in English,
  without a word of that language or a remark on it; NPCs had answered "Sorry, I don't follow" to French. A word in another
  alphabet that slips into the free words anyway (Cyrillic, Japanese, an emoji) is taken out before it reaches the voice.
- Scene wording: wordless sounds (`vocal_fx_*`) are no longer "heard saying something like: vocal fx dancing"; job lines and
  more scenarios read as words ("dancing provocatively waiting for a customer (a dancer at work)", not "standing dancing
  provocatively waiting dancer").
- An answer with a field that is only the format's own name (`...|x_label|Provoke|taunt`) is repaired instead of lost.
- **Long-term memory never recognised an NPC met before** (`long_term_memory=1`): it looked for the same model, place and
  "speaker", and the speaker came from the native the tables call `GET_AMBIENT_VOICE_NAME_HASH`. In this build that native makes
  a new engine object for the ped and returns its address, a different number at every call, so no NPC was ever found again
  (the same bartender got a new record at each visit) and `speak_first` never fired for one. The speaker is now the voice the
  mod identifies, keyed so that voices the probes cannot tell apart count as one; records written before are re-keyed from
  their voice when they load. The native is no longer called.

## [0.1.0] - first public preview

Not yet tagged or released: this entry is what the first preview will say. Tested on one PC, with ViceHook 0.3.4 and, as the
language model, DeepSeek (`deepseek-chat`); see [docs/language-models.md](docs/language-models.md#which-models-have-been-tried).

### The mod

- Talk to a pedestrian (LT lock-on, the LT menu, or push to talk); a language model answers as that person, in free words,
  with a mood and a body act (walk away, flee, follow, hands up, smoke, drink, dance, phone, cheer, stretch), and offers your
  next two replies. Lip sync, positional voice, subtitles, ten-minute memory.
- Providers: llama.cpp (with a grammar), Ollama, LM Studio, OpenAI, DeepSeek, OpenRouter, Claude, Groq, Mistral, and any
  OpenAI-compatible server (`provider=custom`).
- Speech: speech-to-text and text-to-speech over HTTP, audio.cpp (with voice cloning), OpenAI-style audio routes, or a custom
  JSON route.
- Works from a clean install: with no data from your game, NPCs still answer in free words, in two generic voices or as
  subtitles (`generic_voices`).
- Optional, off by default: long-term memory, respawn, arrival, speak first, reflection, gossip, extra context, fallback lines.
- The game's own facts (the model of the ped: a salon clerk, a gang member, a police officer) outrank the invented persona.
- Renamed from SpeechWatch, with an automatic migration of its files ([docs/installing.md](docs/installing.md#coming-from-an-old-name)).
- Electron launcher: model choice, servers, live conversations, memory browser, settings and prompt editor, GTA-VI-flavoured.
- Scripts: `setup.ps1` (wizard), `doctor.ps1` (health check), `voice-city.ps1`, `start-llm-server.ps1`,
  `start-voice-server.ps1`, `install-default-voices.ps1`, `migrate-from-old-name.ps1`.

### Added since the first draft

- **`llmtest try-model`**: asks the model your ini names the way the mod does and says how many answers were readable and how
  fast ([docs](docs/language-models.md#try-a-model-before-you-play-it)).
- **Voice server under load**: a line is asked for again (`tts_hedge_ms`) only when it is the one line in flight, and a line
  older than `tts_stale_ms` with a later one behind it is dropped, instead of doubling a busy server's work and replaying stale
  answers. `start-voice-server.ps1 -BindHost` runs the server for another PC.
- **Docs**: how to cap the game's frame rate for fast voice (30 fps measured best: 1.3-2.9 s per piece against 8-29 s uncapped),
  which models were tried, other models and APIs, and whose voices these are.

### Fixed

- A model that wrote the words and the mood on separate lines made the voice say the mood aloud ("amused"): the break is now
  repaired. Also repaired: an extra `|` inside the words, an answer broken over several lines.
- The "game facts beat the persona" rule: the NPC no longer claims a trade its model contradicts.

### Known limits

- Never watched in the game: walking and the Insert key through synthetic input, a real microphone with the lock-on button,
  the subtitles on screen, a wrong API key, long sessions. See [docs/features.md](docs/features.md#not-checked-in-the-game-at-all).
- Needs ViceHook; a game or ViceHook update may break the plugin until it is rebuilt against the new SDK.
- No prebuilt plugin yet: build it ([docs/building.md](docs/building.md)).
