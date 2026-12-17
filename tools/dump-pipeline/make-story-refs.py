"""Reference clips for Jason and Lucia (the story voices), so the voice server can say free words as them.
make_refs.py only covers the ambient voices; the story banks are exported already (story_extract.py) and their takes
are in <data>/you-<voice>.jsonl (ctx, take, secs, text, bank). The wav of a take is <bank>_<stream id>.wav with
stream id = joaat("<ctx>_<NN>") & 0x1fffffff.
Usage: python -I make-story-refs.py <jsonl dir> <exported banks dir> <refs out dir>   (voices 257e5bac, 2fe5af54)"""
import json, os, re, sys, wave
import numpy as np

src, banks, out = sys.argv[1:4]

def jp(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    return h
def full(h):
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11; return (h + (h << 15)) & 0xffffffff
sid = lambda n, t: '%08x' % (full(jp('%s_%02d' % (n, t))) & 0x1fffffff)

def clean(t):
    x = t['text']
    return 1.4 <= t['secs'] <= 5.5 and len(x.split()) >= 3 and not re.search(r'[\[\(\*]|\bahh+\b|\.\.\.', x, re.I)

for voice in ('257e5bac', '2fe5af54'):
    path = os.path.join(src, f'you-{voice}.jsonl')
    takes = [json.loads(l) for l in open(path, encoding='utf-8')]
    cand = [t for t in takes if clean(t)]
    seen, bufs, texts, total, rate = set(), [], [], 0.0, None
    for t in sorted(cand, key=lambda t: (t['ctx'] in seen, -t['secs'])):
        p = os.path.join(banks, t['bank'], f"{t['bank']}_{sid(t['ctx'], t['take'])}.wav")
        try: w = wave.open(p)
        except Exception: continue
        seen.add(t['ctx']); rate = w.getframerate()
        x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2')
        if w.getnchannels() > 1: x = x.reshape(-1, w.getnchannels())[:, 0]
        bufs += [x, np.zeros(int(rate * .25), dtype='<i2')]; texts.append(t['text'].strip()); total += len(x) / rate + .25
        if total >= 10: break
    if not bufs: print(voice, 'no takes found'); continue
    x = np.concatenate(bufs)
    o = wave.open(os.path.join(out, voice + '.wav'), 'wb'); o.setnchannels(1); o.setsampwidth(2); o.setframerate(rate); o.writeframes(x.tobytes()); o.close()
    open(os.path.join(out, voice + '.txt'), 'w', encoding='utf-8').write(' '.join(texts))
    print(voice, round(len(x) / rate, 1), 's;', ' '.join(texts))
