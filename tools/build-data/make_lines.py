"""takes.jsonl (from transcribe_banks.py) -> ViceVersa.lines.txt: `v <voice hex>` then `ctx<TAB>take<TAB>ms<TAB>text` lines.
The protagonists' takes, found by playing them in the game (calibrate_you.py), are added as voices of their own, and the
file says which voice is whose: `player male <voice>` / `player female <voice>`.

Usage: make_lines.py <takes.jsonl> <out.txt> [--you <you.jsonl> <voice hex> male|female <story voices json>]...
(the story voices json prunes takes beyond the number the voice really has: the game plays something for any variation)"""
import json, sys, collections, re

def jp(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    return h
def unmix(h):
    h = (h * 0x3FFF8001) & 0xffffffff; h ^= (h >> 11) ^ (h >> 22); return (h * 0x38E38E39) & 0xffffffff

src, out = sys.argv[1:3]
rest = sys.argv[3:]
by = collections.defaultdict(list)
for l in open(src, encoding='utf-8'):
    d = json.loads(l)
    t = re.sub(r'\s+', ' ', d['text']).strip()
    if not t or d['take'] <= 0 or d['secs'] < 0.6: continue  # under 0.6 s the reading is a guess: no subtitle beats a wrong one
    by[d['voice']].append((d['ctx'], d['take'], int(d['secs'] * 1000), t))
players = []
while rest and rest[0] == '--you':
    f, voice, sex, story = rest[1:5]; rest = rest[5:]
    counts = json.load(open(story)).get(voice, {})
    kept = dropped = 0
    for l in open(f, encoding='utf-8'):
        d = json.loads(l)
        t = re.sub(r'\s+', ' ', d['text']).strip()
        key = '%08x' % (unmix(int(d['ctx'][1:], 16)) if d['ctx'][0] == '#' else jp(d['ctx']))
        n = counts.get(key, [None, 0])[1]
        if not t or d['take'] > n: dropped += 1; continue
        by[voice].append((d['ctx'], d['take'], int(d['secs'] * 1000), t)); kept += 1
    if (sex, voice) not in players: players.append((sex, voice))
    print(voice, sex, kept, 'calibrated takes kept,', dropped, 'dropped')
n = 0
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    for sex, voice in players: f.write(f'player {sex} {voice}\n')
    for v in sorted(by):
        f.write(f'v {v}\n')
        for c, t, ms, text in sorted(by[v]):
            f.write(f'{c}\t{t}\t{ms}\t{text}\n'); n += 1
print(len(by), 'voices', n, 'takes')
