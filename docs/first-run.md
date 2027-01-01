# First run: what you get, and how to get more

Voice City works in three levels. You can stop at any of them; each one is a real step up from the one before and none of
them needs files from the author. This page says exactly what each level gives you and what it takes.

> **Honest status.** The three levels are unit-tested and each script was run against sample folders, but a *fresh install
> with none of the author's data* has not been played in the game yet. The author's own setup is level 3. If something here
> does not match what you see, [troubleshooting.md](troubleshooting.md) and an issue are the way to fix it.

## The three levels

| | **1. Basic** | **2. Voice** | **3. Full** |
|---|---|---|---|
| What you need | the plugin and a language-model key | + a speech server and two reference clips | + data extracted from your own game |
| NPC answers through the model | yes | yes | yes |
| Their words | **subtitles** (free words, written by the model) | **spoken**, in one generic male and one generic female voice | spoken in **each NPC's own cloned voice** |
| Talk with your own voice (microphone) | no, pick replies from the LT menu | yes | yes |
| Who the NPC is | an invented persona (name, trade, manner, what is on their mind) | the same | a persona written for that exact voice, plus real ped model, street and place names |
| The game's own recorded lines | played when the model picks one (you hear them, with no subtitle) | the same | played with their subtitles |
| Body: walk away, flee, follow, hands up, smoke... | yes | yes | yes |
| Ten-minute memory, time, weather, who is near | yes | yes | yes |
| Time to set up | 5 minutes | 30-60 minutes (downloads) | several hours (an extraction pipeline) |

Level 1 is not a demo: the conversation is the same conversation, with the same model, acts and memory. What you give up is
**the sound** (the NPC does not speak aloud) and **the specificity** (the NPC is an invented person, not "the bartender whose
voice this is").

### What exactly each data file adds

| File (in the mods folder) | Without it | With it |
|---|---|---|
| `VoiceCity.voices.txt` | the mod cannot tell which of the game's voices a pedestrian has, so it has no voice identity | every ped is matched to its voice: its own cloned voice, a persona per voice, subtitles of its recorded lines |
| `VoiceCity.refs\<voice>.wav` + `.txt` | every NPC uses `default_male` / `default_female` (or the server's named voices) | each voice is cloned from its own clip |
| `VoiceCity.lines.txt` | recorded lines play without subtitles | their words are shown, and the model knows what each line says |
| `VoiceCity.personas.txt` | the persona is invented from the ped's hash | one persona per voice, written from what that voice says |
| `VoiceCity.pednames.txt` | the model does not know a ped's age or trade from its model | it does |
| `VoiceCity.streets.txt`, `VoiceCity.places.txt` | the scene says "outdoors" or "indoors" | it names the street and what the interior is |

The switch `generic_voices` ([settings.md](settings.md)) is what makes level 1 and 2 speak freely. It is on by default and
turns itself off as soon as `VoiceCity.voices.txt` exists (with that file the mod knows who is who, and the stricter rule
"the NPC's own voice or a recorded line" applies).

## Level 1: five minutes

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
```

The wizard finds your mods folder, copies the plugin in (build it first: [building.md](building.md)), asks which model should
answer, stores the key, and runs [`scripts\doctor.ps1`](#the-doctor) to say what works. Without the wizard, the same steps are
in [getting-started.md](getting-started.md).

A hosted model needs a key and a few cents per hour of play; a local model is free and private but needs a GPU and a model
file ([language-models.md](language-models.md)).

In the game: lock on to a pedestrian with LT and use the LT menu. The NPC answers in subtitles.

## Level 2: give them a voice

1. Install a speech server: [voice.md](voice.md), Option A (audio.cpp: one server for speech-to-text and text-to-speech, with
   cloning) or Option B (anything OpenAI-compatible: Kokoro, Whisper servers, hosted APIs).
2. For audio.cpp, give the NPCs two voices to clone, one male and one female:

   ```powershell
   scripts\install-default-voices.ps1 -Male me.wav  -MaleText "the words said in me.wav" `
                                      -Female her.wav -FemaleText "the words said in her.wav"
   ```

   Any clear recording of 6 to 15 seconds works, but **use a voice you have the right to clone**: your own, a friend's who
   agreed, or a clip whose licence allows it. Do not clone a real person without their consent.
   (With Option B you name voices instead: `tts_voice_male` / `tts_voice_female`, no clip needed.)
3. Run `scripts\doctor.ps1`; it checks the server, the clips and the ini.

Every NPC of a sex then shares the same voice. That is the honest limit of level 2, and it is why level 3 exists.

## Level 3: the data from your own game

This is what makes each NPC sound like *themselves*. It cannot be shipped: it is made from your game files, on your PC.
[`tools/build-data/README.md`](../tools/build-data/README.md) walks through it: extract the game's speech with
[SixNG](https://github.com/holdmysocks/SixNG), index which voice says what, take the words of the lines from the game's own
text tables where it has them and transcribe the rest with your speech server, and cut one reference clip per voice. It takes hours of mostly unattended processing and tens of GB of scratch space. Everything it
makes stays on your PC; nothing in it may be published.

You can do it partly: `voices.txt` alone already gives each ped a voice identity and a persona per voice; the clips and lines
add the cloning and the subtitles.

## The doctor

```powershell
powershell -ExecutionPolicy Bypass -File scripts\doctor.ps1          # look only
powershell -ExecutionPolicy Bypass -File scripts\doctor.ps1 -Probe   # also send one tiny request to the model
```

It changes nothing. It checks the mods folder and the plugin, the model (provider, key, address, and with `-Probe` a real
answer), the voice servers and clips, and which data files exist, then tells you which level you are on and what the next step
is. Run it first whenever something does not work.
