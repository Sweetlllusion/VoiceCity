#!/usr/bin/env python3
"""Guess a voice's sex from its reference clip, by pitch.

Each voice in ViceVersa.refs/<voice>.wav holds a few seconds of that voice speaking, so the fundamental frequency is
measurable directly: a man's speech sits around 85-155 Hz, a woman's around 165-255 Hz. The estimate is the median of
the voiced frames' pitch (autocorrelation, 70-300 Hz search), which is stable against jokes, shouts and music.

    python tools/dump-pipeline/voice-gender.py --refs <mods>/ViceVersa.refs [--known <mods>/ViceVersa.voicegenders.txt]
        [--out <mods>/ViceVersa.voicegenders.txt] [--report]

--known is the table already established (the mod writes it from exact matches; the logs seeded it), so the estimates
can be checked against what the game already told us before they are trusted. --report writes nothing, only prints.
The guesses are appended to --out in the same "voice male|female" format, so the mod's clone never crosses sexes.
"""
import argparse
import os
import sys
import wave

import numpy as np


def mono(path):
    with wave.open(path, "rb") as w:
        n, ch, width, rate = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(n)
    if width == 2:
        x = np.frombuffer(raw, dtype="<i2").astype(np.float32) / 32768.0
    elif width == 4:
        x = np.frombuffer(raw, dtype="<i4").astype(np.float32) / 2147483648.0
    else:
        x = np.frombuffer(raw, dtype=np.uint8).astype(np.float32) / 128.0 - 1.0
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return x, rate


def median_pitch(x, rate, lo=70.0, hi=300.0):
    """f0 of the clip, from the long-term spectrum: the LOWEST strong peak in 70-300 Hz.

    Autocorrelation doubled the pitch on rich voices (a 100 Hz man read as 200 Hz, "female"), because the second
    harmonic is often the taller peak. The spectrum has the same harmonics but in frequency order, so the lowest one
    above half the band's maximum is the fundamental, whatever the timbre.
    """
    if len(x) < rate * 0.2:
        return 0.0, 0.0
    n = 8192
    win = np.hanning(n).astype(np.float32)
    acc = np.zeros(n // 2 + 1, dtype=np.float64)
    frames = 0
    for start in range(0, len(x) - n, n // 2):
        f = x[start:start + n]
        if float(np.sqrt(np.mean(f * f))) < 0.01:
            continue
        acc += np.abs(np.fft.rfft(f * win)) ** 2
        frames += 1
    if not frames:
        return 0.0, 0.0
    freqs = np.fft.rfftfreq(n, 1.0 / rate)
    band = (freqs >= lo) & (freqs <= hi)
    if not band.any():
        return 0.0, 0.0
    p = acc[band]
    # Smooth so a single noisy bin is not mistaken for a peak.
    k = 5
    p = np.convolve(p, np.ones(k) / k, mode="same")
    fb = freqs[band]
    top = float(p.max())
    if top <= 0:
        return 0.0, 0.0
    for i in range(1, len(p) - 1):  # first local maximum that is a real peak
        if p[i] >= p[i - 1] and p[i] >= p[i + 1] and p[i] >= 0.5 * top:
            # Parabolic interpolation around the bin, for a steadier number.
            d = p[i - 1] - 2 * p[i] + p[i + 1]
            off = 0.5 * (p[i - 1] - p[i + 1]) / d if d != 0 else 0.0
            return float(fb[i] + off * (fb[1] - fb[0])), 1.0
    return float(fb[int(np.argmax(p))]), 1.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--refs", required=True)
    ap.add_argument("--known", default="")
    ap.add_argument("--out", default="")
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()

    known = {}
    if a.known and os.path.exists(a.known):
        for line in open(a.known, encoding="utf-8", errors="replace"):
            f = line.split()
            if len(f) >= 2 and not f[0].startswith("#"):
                known[f[0].lower()] = f[1]

    rows = []
    for name in sorted(os.listdir(a.refs)):
        if not name.endswith(".wav"):
            continue
        voice = name[:-4].lower()
        try:
            x, rate = mono(os.path.join(a.refs, name))
        except Exception as e:
            print("%s: unreadable (%s)" % (voice, str(e)[:60]), file=sys.stderr)
            continue
        hz, voiced = median_pitch(x, rate)
        if not hz:
            rows.append((voice, 0.0, voiced, "?"))
            continue
        if hz < 150:
            sex = "male"
        elif hz > 165:
            sex = "female"
        else:
            sex = "male" if hz < 157 else "female"
        rows.append((voice, hz, voiced, sex))

    agree = disagree = 0
    for voice, hz, voiced, sex in rows:
        if voice in known:
            if known[voice] == sex:
                agree += 1
            else:
                disagree += 1
                print("  disagrees with the game: %s %.0f Hz -> %s, game said %s" % (voice, hz, sex, known[voice]))
    unsure = sum(1 for r in rows if r[3] == "?")
    print("%d clips, %d with a pitch, %d unsure" % (len(rows), sum(1 for r in rows if r[1]), unsure))
    if known:
        print("against the %d voices the game told us: %d agree, %d disagree" % (len(known), agree, disagree))
    male = sum(1 for r in rows if r[3] == "male")
    female = sum(1 for r in rows if r[3] == "female")
    print("guessed: %d male, %d female" % (male, female))

    if a.report:
        vals = [r[1] for r in rows if r[1]]
        if vals:
            print("pitch: min %.0f, median %.0f, max %.0f Hz" % (min(vals), float(np.median(vals)), max(vals)))
        return 0

    if a.out:
        have = set()
        if os.path.exists(a.out):
            for line in open(a.out, encoding="utf-8", errors="replace"):
                f = line.split()
                if f and not f[0].startswith("#"):
                    have.add(f[0].lower())
        added = 0
        with open(a.out, "a", encoding="utf-8", newline="\n") as f:
            for voice, hz, voiced, sex in rows:
                if sex == "?" or voice in have:
                    continue
                f.write("%s\t%s\n" % (voice, sex))
                added += 1
        print("appended %d voices to %s" % (added, a.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
