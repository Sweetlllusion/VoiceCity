"""Concatenates a voice's takes into one reference clip: mkref.py <voice-banks.json> <voice hex> <wav dir (bank export)> <out.wav> [seconds] [ctx ...]
Takes of the given contexts first (else the longest clean-looking ones), up to `seconds` of audio, 0.25 s apart."""
import json, sys, wave, numpy as np
vb, voice, wdir, out = sys.argv[1:5]
secs = float(sys.argv[5]) if len(sys.argv) > 5 else 10
want = sys.argv[6:]
d = json.load(open(vb))[voice]['banks']
off, ctxs = next(iter(d.items()))
order = []
for c in want:
    for t in ctxs.get(c, []): order.append((c, t))
for c, ts in sorted(ctxs.items()):
    if c in want: continue
    for t in ts:
        if 1.2 <= t[2] <= 3.5: order.append((c, t))
buf, total, used, rate = [], 0.0, [], None
for c, t in order:
    p = f'{wdir}/{off}_{t[1]}.wav'
    try: w = wave.open(p)
    except Exception: continue
    rate = w.getframerate(); x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2')
    buf.append(x); buf.append(np.zeros(int(rate * .25), dtype='<i2')); total += len(x) / rate + .25; used.append(f'{c}_{t[0]:02d}')
    if total >= secs: break
x = np.concatenate(buf)
w = wave.open(out, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(x.tobytes()); w.close()
print(out, round(total, 1), 's', used)
