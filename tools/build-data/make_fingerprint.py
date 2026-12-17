"""Chooses probe contexts that tell the voices apart, and writes the file the mod reads (ViceVersa.voices.txt):
  probe <partial context hash hex>   (in order, bit 0 first)
  voice <voice hex> <mask hex>       one per voice: which probes the voice has
Usage: make_fingerprint.py <audio_voices_audio.json> <out.txt> [probes=64]"""
import json, sys, collections
import numpy as np
src, out = sys.argv[1:3]; K = int(sys.argv[3]) if len(sys.argv) > 3 else 64
v = json.load(open(src))
names = sorted(v); ctxs = sorted({c for d in v.values() for c in d})
ci = {c: i for i, c in enumerate(ctxs)}
M = np.zeros((len(names), len(ctxs)), dtype=bool)
for r, n in enumerate(names):
    for c in v[n]: M[r, ci[c]] = True
cls = np.zeros(len(names), dtype=np.int64)  # class id per voice
chosen = []
true_classes = len({frozenset(v[n]) for n in names})
frac = M.mean(0)
while len(chosen) < K:
    ncls = len(set(cls.tolist()))
    if ncls >= true_classes: break
    # the largest class that can still be split by some context
    best, bs = None, None
    big = np.bincount(cls).argsort()[::-1]
    for cid in big:
        mem = np.where(cls == cid)[0]
        if len(mem) < 2: break
        sub = M[mem]
        cand = np.where(sub.any(0) & ~sub.all(0))[0]
        if len(cand) == 0: continue
        cand = cand[np.argsort(-np.minimum(frac[cand], 1 - frac[cand]))][:1500]
        for j in cand:
            key = cls * 2 + M[:, j]
            _, cnt = np.unique(key, return_counts=True)
            s2 = (cnt.astype(np.int64) ** 2).sum()
            if bs is None or s2 < bs: best, bs = j, s2
        break
    if best is None: break
    chosen.append(best)
    _, cls = np.unique(cls * 2 + M[:, best], return_inverse=True)
    if len(chosen) % 32 == 0: print(len(chosen), 'probes ->', len(set(cls.tolist())), 'classes, largest', np.bincount(cls).max())
print('final', len(chosen), 'probes', len(set(cls.tolist())), 'classes of', true_classes)
with open(out, 'w') as f:
    for j in chosen: f.write(f'probe {ctxs[j]}\n')
    for r, n in enumerate(names):
        mask = sum(1 << b for b, j in enumerate(chosen) if M[r, j])
        f.write(f'voice {n} {mask:x}\n')
print('voices', len(names), 'true distinct sets', len({frozenset(v[n]) for n in names}))
