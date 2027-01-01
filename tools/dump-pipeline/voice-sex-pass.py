#!/usr/bin/env python3
"""Measure the sex of every voice in the library, on a clone of its clip.

Why: a voice's reference clip is cut from a game bank and carries music and ambience, so a pitch measured on the clip
disagrees with what the game says about the voice (7 of 13). The text-to-speech server can clone the voice from that
clip and say a clean sentence in it; the clone is what the player actually hears when a free line is spoken, and its
pitch is stable (three runs of one male voice: 86, 88, 87 Hz). So the clone is the measurement, and the clip is not.

Each voice is cloned two times. A voice is written only when both clones land on the same side of the boundary, so one
odd synthesis cannot decide a sex:

    <voice 8 hex>\\t<male|female>      into VoiceCity.voicegenders.audio.txt

The mod reads that file after its in-game table (which stays the authority for voices it learned by exact match); a
voice that is not in either is left alone and the NPC answers with a recorded line instead of a clone.

    python tools/dump-pipeline/voice-sex-pass.py --refs <mods>/VoiceCity.refs --ini <mods>/VoiceCity.voice.ini \
        --out <mods>/VoiceCity.voicegenders.audio.txt [--runs 2] [--limit 0] [--threshold 175] \
        [--report <file>.jsonl] [--allow-game]

Resumable: voices already in --out are skipped, and every result is flushed as it is written, so the script can be
stopped and run again. It refuses to run while the game is up (GAME_PROCESS below) (the server synthesises one line at a time and a game
session must not be disturbed) unless --allow-game is given.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time
import urllib.request

GAME_PROCESS = os.environ.get("VOICECITY_GAME_PROCESS", "game_scarlett_master.exe")  # the game's process name

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from importlib import import_module

gender = import_module("voice-gender")  # mono() and median_pitch(), the same estimator used for validation

SENTENCES = [
    "The quick brown fox jumps over the lazy dog while the band plays on.",
    "I was walking down the street when I saw the whole thing happen.",
    "Nobody told me the shop was closed, so I stood there for an hour.",
]


def read_ini(path):
    cfg = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            k, v = line.split("=", 1)
            cfg[k.strip()] = v.strip()
    return cfg


def game_running(mods_dir):
    """Is a playtest going on? The mod writes its log every few seconds while the game runs, so a log touched in the
    last 90 s means the game is up — a better test than tasklist, whose piped output is not always readable under a
    sandbox."""
    log = os.path.join(mods_dir, "VoiceCity.log")
    try:
        age = time.time() - os.path.getmtime(log)
        if age < 90:
            return True, "VoiceCity.log was written %d s ago" % age
    except OSError:
        pass
    try:
        out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq " + GAME_PROCESS, "/NH"], capture_output=True, text=True,
                             timeout=20)
        if GAME_PROCESS.lower() in (out.stdout or "").lower():
            return True, "tasklist shows " + GAME_PROCESS
    except Exception:
        pass
    return False, "no sign of a playtest"


def server_up(cfg):
    url = cfg.get("base_url", "http://127.0.0.1:8090").rstrip("/")
    try:
        req = urllib.request.Request(url + "/v1/audio/voices",
                                     headers={"Authorization": "Bearer " + cfg.get("api_key", "")})
        with urllib.request.urlopen(req, timeout=20) as r:
            return r.status == 200
    except Exception:
        return False


def clone(cfg, voice, text, timeout=120):
    body = json.dumps({"model": cfg.get("tts_model", "omni"), "input": text, "voice": voice,
                       "response_format": "wav"}).encode()
    url = cfg.get("base_url", "http://127.0.0.1:8090").rstrip("/") + "/v1/audio/speech"
    req = urllib.request.Request(url, data=body, headers={
        "Authorization": "Bearer " + cfg.get("api_key", ""), "Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        data = r.read()
    return data if len(data) > 1000 and data[:4] == b"RIFF" else None


def pitch_of_wav_bytes(data):
    """f0 of a WAV in memory, through a temp file (the estimator reads files)."""
    import tempfile
    fd, path = tempfile.mkstemp(suffix=".wav")
    try:
        os.write(fd, data)
        os.close(fd)
        x, rate = gender.mono(path)
        hz, _ = gender.median_pitch(x, rate)
        return hz
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--refs", required=True)
    ap.add_argument("--ini", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", type=int, default=2)
    ap.add_argument("--limit", type=int, default=0, help="voices to measure this run (0: all that are left)")
    ap.add_argument("--threshold", type=float, default=175.0,
                    help="below: male; above threshold+25: female; between: left unwritten")
    ap.add_argument("--report", default="", help="jsonl of every voice's runs, for review")
    ap.add_argument("--allow-game", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    cfg = read_ini(a.ini)
    if not cfg.get("api_key"):
        sys.exit("no api_key in %s" % a.ini)
    playing, why = game_running(os.path.dirname(os.path.abspath(a.out)))
    if playing and not a.allow_game:
        sys.exit("a playtest is running (%s): close the game first, or pass --allow-game" % why)
    if not server_up(cfg):
        sys.exit("the voice server at %s is not answering: start it with start-voice-server.ps1"
                 % cfg.get("base_url", "http://127.0.0.1:8090"))
    if not os.path.isdir(a.refs):
        sys.exit("no refs folder at %s" % a.refs)

    done = {}
    if os.path.exists(a.out):
        for line in open(a.out, encoding="utf-8", errors="replace"):
            f = line.split()
            if len(f) >= 2 and not f[0].startswith("#"):
                done[f[0].lower()] = f[1]
    todo = [f[:-4].lower() for f in sorted(os.listdir(a.refs)) if f.endswith(".wav") and f[:-4].lower() not in done]
    if a.limit:
        todo = todo[:a.limit]
    print("%d voices in the table, %d to measure" % (len(done), len(todo)), flush=True)
    if not todo:
        return 0

    report = open(a.report, "a", encoding="utf-8") if a.report else None
    written = uncertain = failed = 0
    failures_in_a_row = 0
    started = time.time()
    for i, voice in enumerate(todo, 1):
        text = SENTENCES[i % len(SENTENCES)]
        runs = []
        for r in range(max(1, a.runs)):
            try:
                data = clone(cfg, voice, text)
            except Exception as e:
                print("%-10s run %d failed: %s" % (voice, r + 1, str(e)[:70]), flush=True)
                data = None
            if data:
                hz = pitch_of_wav_bytes(data)
                if hz:
                    runs.append(round(hz, 1))
        if not runs:
            failed += 1
            failures_in_a_row += 1
            print("%-10s FAILED (no audio)" % voice, flush=True)
            if failures_in_a_row >= 5:
                print("five voices in a row produced nothing: is the server still up?", flush=True)
                break
            continue
        failures_in_a_row = 0
        sides = {("male" if hz < a.threshold else "female" if hz > a.threshold + 25 else "?") for hz in runs}
        hz_sorted = sorted(runs)
        hz = hz_sorted[len(hz_sorted) // 2]
        if len(sides) == 1 and "?" not in sides:
            sex = sides.pop()
            with open(a.out, "a", encoding="utf-8", newline="\n") as f:
                f.write("%s\t%s\n" % (voice, sex))
            written += 1
            print("%-10s %-8s %s Hz  %s" % (voice, sex, "/".join(str(int(x)) for x in runs), "(median %d)" % hz), flush=True)
        else:
            uncertain += 1
            print("%-10s uncertain %s Hz (%s)" % (voice, "/".join(str(int(x)) for x in runs), ",".join(sorted(sides))),
                  flush=True)
        if report:
            report.write(json.dumps({"voice": voice, "runs": runs, "sex": "written" if len(sides) == 1 and "?" not in sides
                                     else "uncertain"}) + "\n")
            report.flush()
        if i % 25 == 0:
            left = len(todo) - i
            per = (time.time() - started) / i
            print("... %d/%d, about %d min left" % (i, len(todo), per * left / 60), flush=True)
    if report:
        report.close()
    mins = (time.time() - started) / 60
    print("\nwritten %d, uncertain %d, failed %d in %.1f min -> %s" % (written, uncertain, failed, mins, a.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
