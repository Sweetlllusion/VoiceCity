#!/usr/bin/env python3
"""Clone each voice from its clip and compare signatures: does one voice id keep one speaker?

The reference clips are cut from game banks and carry music and ambience (their spectra have peaks at 300-370 Hz that
are not speech harmonics), so a pitch measured on the clip is unreliable — it disagreed with the game on 6 of 13 voices.
The text-to-speech server can clone a voice from that clip and say a clean sentence in it. That clone is the same
speaker without the bed, so the pitch measured on the clone says what the clip could not, and comparing the two is a
check of the pipeline itself:

  - clone pitch close to clip pitch, and the clone's sex matching the game's table: the id keeps one speaker on both
    paths, and the clone is the trustworthy signal;
  - clone pitch always the same, whatever the clip: the server normalises, and cloning tells us nothing about identity;
  - clone pitch far from the clip: the clone is not that speaker, and neither path can name the sex.

    python tools/dump-pipeline/voice-clone-check.py --refs <mods>/VoiceCity.refs --ini <mods>/VoiceCity.voice.ini \
        [--known <mods>/VoiceCity.voicegenders.txt] [--voices a,b,c] [--count 10] [--save <dir>]
"""
import argparse
import json
import os
import re
import sys
import urllib.request
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module

gender = import_module("voice-gender")  # the same pitch estimator, so the two are comparable

SENTENCE = "This is the same person, saying a plain sentence, so the voice can be measured without any music behind it."


def read_ini(path):
    cfg = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            k, v = line.split("=", 1)
            cfg[k.strip()] = v.strip()
    return cfg


def clone(cfg, voice):
    """The WAV bytes the server made in that voice, or None."""
    body = json.dumps({"model": cfg.get("tts_model", "omni"), "input": SENTENCE, "voice": voice,
                       "response_format": "wav"}).encode()
    url = cfg.get("base_url", "http://127.0.0.1:8090").rstrip("/") + "/v1/audio/speech"
    req = urllib.request.Request(url, data=body, headers={
        "Authorization": "Bearer " + cfg.get("api_key", ""), "Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=120) as r:
        data = r.read()
    return data if len(data) > 1000 and data[:4] == b"RIFF" else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--refs", required=True)
    ap.add_argument("--ini", required=True)
    ap.add_argument("--known", default="")
    ap.add_argument("--voices", default="")
    ap.add_argument("--count", type=int, default=10)
    ap.add_argument("--save", default="")
    ap.add_argument("--out", default="", help="write <voice>\\t<male|female> for every measured voice")
    ap.add_argument("--threshold", type=float, default=175.0,
                    help="below this the clone is male, above female+25; between, no entry is written")
    ap.add_argument("--runs", type=int, default=2, help="clones per voice; the median pitch is used, and a run that "
                                                       "lands on the other side of the boundary void the voice")
    a = ap.parse_args()

    cfg = read_ini(a.ini)
    known = {}
    if a.known and os.path.exists(a.known):
        for line in open(a.known, encoding="utf-8", errors="replace"):
            f = line.split()
            if len(f) >= 2 and not f[0].startswith("#"):
                known[f[0].lower()] = f[1]

    voices = [v.strip().lower() for v in a.voices.split(",") if v.strip()]
    if not voices:
        voices = sorted(f[:-4].lower() for f in os.listdir(a.refs) if f.endswith(".wav"))
    if a.out and not a.voices:
        voices = [v for v in voices]  # every clip with a reference
    if a.save:
        os.makedirs(a.save, exist_ok=True)

    written = []
    print("%-10s %-12s %-12s %-10s %s" % ("voice", "clip f0", "clone f0", "game says", "verdict"))
    agree = 0
    for v in voices:
        ref = os.path.join(a.refs, v + ".wav")
        if not os.path.exists(ref):
            print("%-10s no clip" % v)
            continue
        x, rate = gender.mono(ref)
        clip_f0, _ = gender.median_pitch(x, rate)
        out = None
        try:
            data = clone(cfg, v)
            if data and a.save:
                path = os.path.join(a.save, v + ".clone.wav")
                open(path, "wb").write(data)
                out = path
            elif data:
                import tempfile
                fd, path = tempfile.mkstemp(suffix=".wav")
                os.write(fd, data), os.close(fd)
                out = path
        except Exception as e:
            print("%-10s clip %6.0f Hz  clone failed: %s" % (v, clip_f0, str(e)[:60]))
            continue
        if not out:
            print("%-10s clip %6.0f Hz  clone came back empty" % (v, clip_f0))
            continue
        cx, crate = gender.mono(out)
        clone_f0, _ = gender.median_pitch(cx, crate)
        runs = [clone_f0]
        for _ in range(max(0, a.runs - 1)):  # a second clone, so one odd synthesis cannot decide a sex
            try:
                more = clone(cfg, v)
            except Exception:
                continue
            if not more:
                continue
            fd, p2 = tempfile.mkstemp(suffix=".wav")
            os.write(fd, more), os.close(fd)
            x2, r2 = gender.mono(p2)
            runs.append(gender.median_pitch(x2, r2)[0])
            os.unlink(p2)
        runs = [r for r in runs if r]
        clone_f0 = float(sorted(runs)[len(runs) // 2]) if runs else 0.0
        # The boundary: below `threshold` it is a male voice, above threshold+25 a female one, and in between the
        # measurement is not sure enough to overwrite anything (a 170 Hz man and a 180 Hz woman are both ordinary).
        if clone_f0 and clone_f0 < a.threshold:
            sex_clone = "male"
        elif clone_f0 and clone_f0 > a.threshold + 25:
            sex_clone = "female"
        else:
            sex_clone = "?"
        agreed = not runs or len({("male" if r < a.threshold else "female") for r in runs}) <= 1
        if sex_clone != "?" and agreed:
            written.append((v, sex_clone))
        game = known.get(v, "-")
        verdict = "clone agrees with the game" if sex_clone == game else ("no game entry" if game == "-" else "clone CONTRADICTS the game")
        if sex_clone == game:
            agree += 1
        print("%-10s %8.0f Hz  %8.0f Hz  %-10s %s" % (v, clip_f0, clone_f0, game, verdict), flush=True)
        if out and not a.save:
            try:
                os.unlink(out)
            except OSError:
                pass
    if known and voices:
        with_game = [v for v in voices if v in known]
        print("\n%d of %d clones agree with the game's table" % (agree, len(with_game)))
    if a.out and written:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("# Voices whose sex was measured on a CLONE of the voice's own clip: the clip carries music and\n")
            f.write("# ambience, the clone does not, so the pitch of the clone is the one that can be trusted. Written by\n")
            f.write("# tools/voice-clone-check.py; <voice>\\t<male|female>. The mod reads it before voicegenders.txt.\n")
            for v, sex in sorted(written):
                f.write("%s\t%s\n" % (v, sex))
        print("wrote %d voices to %s" % (len(written), a.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
