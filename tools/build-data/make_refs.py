"""Builds a voice reference for every voice that has transcribed takes: ~9 s of its own clean-looking lines,
joined with short gaps, with their text (what a cloning TTS needs), plus a guess of the voice's sex from its pitch.
Exports each bank with SixNG (read-only on the game), then deletes the wav files.
Run with python -I.

Usage: make_refs.py <takes.jsonl> <out dir> <tmp dir>
Environment: SIXNG_EXE, SIXNG_GAME, SIXNG_WORK
Output: <out>/<voice>.wav, <voice>.txt, and <out>/refs.idx with lines "<voice> <f0 Hz> <seconds> <male|female>"."""
import json, os, re, shutil, subprocess, sys, wave
import numpy as np

takes, out, tmp = sys.argv[1:4]
exe, game, work = os.environ['SIXNG_EXE'], os.environ['SIXNG_GAME'], os.environ['SIXNG_WORK']
os.makedirs(out, exist_ok=True); os.makedirs(tmp, exist_ok=True)
byBank = {}
for l in open(takes, encoding='utf-8'):
    t = json.loads(l)
    byBank.setdefault(t['bank'], {}).setdefault(t['voice'], []).append(t)
idxp = os.path.join(out, 'refs.idx')
have = set(l.split()[0] for l in open(idxp)) if os.path.exists(idxp) else set()

def clean(t):
    x = t['text']
    return 1.4 <= t['secs'] <= 5.5 and len(x.split()) >= 3 and not re.search(r'[\[\(\*]|\bahh+\b|\.\.\.', x, re.I)

def f0(x, rate):  # median pitch by autocorrelation over voiced frames
    x = x.astype(np.float32) / 32768
    n = int(rate * 0.04); hop = n // 2; lo = int(rate / 400); hi = int(rate / 70); vals = []
    for s in range(0, len(x) - 2 * n, hop):
        f = x[s:s + n] - x[s:s + n].mean()
        if (f ** 2).mean() < 1e-4: continue
        ac = np.correlate(f, f, 'full')[n - 1:]
        if ac[0] <= 0: continue
        k = lo + int(np.argmax(ac[lo:hi]))
        if ac[k] / ac[0] > 0.45: vals.append(rate / k)
    return float(np.median(vals)) if vals else 0.0

n = 0
for bank in sorted(byBank):
    voices = [v for v in byBank[bank] if v not in have]
    if not voices: continue
    d = os.path.join(tmp, bank); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    r = subprocess.run([exe, 'audio-export', '--bank', bank, '--format', 'wav', '-o', d, '--quiet', '--game', game, '--work', work], capture_output=True, text=True)
    if r.returncode:
        print('bank', bank, 'export failed', r.returncode, flush=True); continue
    for v in voices:
        cand = [t for t in byBank[bank][v] if clean(t)]
        seen, picked, total = set(), [], 0.0
        for t in sorted(cand, key=lambda t: (t['ctx'] in seen, -t['secs'])):  # one per context first
            seen.add(t['ctx']); picked.append(t); total += t['secs'] + 0.25
            if total >= 9: break
        bufs, texts, rate = [], [], None
        for t in picked:
            p = os.path.join(d, f"{bank}_{t['id']}.wav")
            try: w = wave.open(p)
            except Exception: continue
            rate = w.getframerate(); x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2')
            if w.getnchannels() > 1: x = x.reshape(-1, w.getnchannels())[:, 0]
            bufs += [x, np.zeros(int(rate * .25), dtype='<i2')]; texts.append(t['text'].strip())
        if not bufs or sum(len(b) for b in bufs) / rate < 4: continue
        x = np.concatenate(bufs); pitch = f0(x, rate)
        o = wave.open(os.path.join(out, v + '.wav'), 'wb'); o.setnchannels(1); o.setsampwidth(2); o.setframerate(rate); o.writeframes(x.tobytes()); o.close()
        open(os.path.join(out, v + '.txt'), 'w', encoding='utf-8').write(' '.join(texts))
        with open(idxp, 'a') as fi: fi.write(f"{v} {pitch:.0f} {len(x)/rate:.1f} {'female' if pitch >= 165 else 'male'}\n")
        have.add(v); n += 1
    shutil.rmtree(d, ignore_errors=True)
    print('bank', bank, 'done;', n, 'refs', flush=True)
