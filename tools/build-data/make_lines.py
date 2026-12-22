"""takes.jsonl (from transcribe_banks.py) -> ViceVersa.lines.txt: `v <voice hex>` then `ctx<TAB>take<TAB>ms<TAB>text` lines.
The protagonists' takes, found by playing them in the game (calibrate_you.py), are added as voices of their own, and the
file says which voice is whose: `player male <voice>` / `player female <voice>`.

Usage: make_lines.py <takes.jsonl> <out.txt> [--game <game-takes.jsonl>]
                     [--you <you.jsonl> <voice hex> male|female <story voices json>]...
(--game: the game's own words for the takes it has them for, from game_text.py, in place of what speech-to-text heard; the
story voices json prunes takes beyond the number the voice really has: the game plays something for any variation)

       make_lines.py --ambient [--banks <voice-banks.json>] <takes.jsonl>... ViceVersa.ambient.txt
The words of the game's own ambient lines, for subtitles the game doesn't show (ambient.h): from every take of every voice
(game_text.py for the takes the game has words for, transcribe_banks.py with `all` for the rest; a take in a later file
replaces the same take in an earlier one, and the game's words always win). The game picks the take itself and the mod can't
tell which, so a context is kept only when its words are certain: it has one take, or all its takes say the same thing. Each
is written as `ctx<TAB>0<TAB>ms<TAB>text` under its `v <voice hex>` (take 0: whichever the game plays; ms: the longest).
The takes of a context whose takes differ are also written one by one (`ctx<TAB>take<TAB>ms<TAB>text`): when the mod can
read which take the game plays (pedvoice::line), they are exact too.
Heard takes that are wordless (a grunt, "Uh.") or too short to be read well are left out; the game's words are kept.
--banks (bank_index.py's table) leaves out a context some of whose takes the inputs lack: one not read yet may say otherwise."""
import json, sys, collections, re

FILLER = {'uh', 'um', 'umm', 'hmm', 'hm', 'mm', 'mhm', 'ah', 'ahh', 'oh', 'ooh', 'huh', 'ha', 'haha', 'heh', 'eh', 'ugh', 'whoa', 'wow', 'hey', 'yo'}
def says(t):  # at least two words that aren't a sound, or one long word
    w = [x for x in re.findall(r"[a-z']+", t.lower()) if x not in FILLER]
    return len(w) >= 2 or any(len(x) >= 5 for x in w)

def readTakes(files):  # (bank, id) -> record; a later file wins, and the game's words win over speech-to-text
    takes = {}
    for src in files:
        for l in open(src, encoding='utf-8-sig'):
            if not l.strip(): continue
            d = json.loads(l)
            d['text'] = re.sub(r'\s+', ' ', d['text']).strip()
            k = (d['bank'], d['id'])
            if k in takes and takes[k].get('src') == 'game' and d.get('src') != 'game': continue
            takes[k] = d
    return takes

if sys.argv[1:2] == ['--ambient']:
    args = sys.argv[2:]
    counts = None  # (voice, ctx) -> the takes it has, when --banks gives them
    if '--banks' in args:
        i = args.index('--banks'); vb = json.load(open(args[i + 1], encoding='utf-8-sig')); del args[i:i + 2]
        counts = collections.Counter()
        for v, d in vb.items():
            for ctxs in d['banks'].values():
                for c, ts in ctxs.items(): counts[(v, c)] += len(ts)
    srcs, out = args[:-1], args[-1]
    pairs = collections.defaultdict(list)  # (voice, ctx) -> [(take, ms, text, from the game)]
    for d in readTakes(srcs).values():
        pairs[(d['voice'], d['ctx'])].append((d['take'], int(d['secs'] * 1000), d['text'], d.get('src') == 'game'))
    def norm(t): return re.sub(r"[^a-z0-9' ]+", '', t.lower()).strip()
    def worded(ms, text, game):  # the game's words are words; a heard reading must be long enough and say something
        return bool(re.search(r'[A-Za-z]', text)) if game else ms >= 600 and says(text)
    by = collections.defaultdict(list); kept = fromGame = mixed = wordless = short = partial = takes = 0
    def certain(v, c, ts):  # the words whichever take plays, or why there are none
        if counts is not None and len(ts) < counts[(v, c)]: return None, 'partial'  # a take not read yet may say otherwise
        game = all(g for *_, g in ts)
        if not game and len(ts) == 1 and ts[0][1] < 600: return None, 'short'  # under 0.6 s a heard reading is a guess
        if len({norm(t) for _, _, t, _ in ts}) != 1: return None, 'mixed'
        text = max(ts, key=lambda x: len(x[2]))[2]
        if not (re.search(r'[A-Za-z]', text) if game else says(text)): return None, 'wordless'
        return text, 'game' if game else 'heard'
    why = collections.Counter()
    for (v, c), ts in pairs.items():
        text, how = certain(v, c, ts)
        why[how] += 1
        if text is not None:
            by[v].append((c, 0, max(ms for _, ms, _, _ in ts), text))
        elif len(ts) > 1 or how == 'partial':
            # Each take's own words, for when the game says which take it plays (pedvoice::line): exact whatever the rest say.
            for take, ms, t, g in ts:
                if worded(ms, t, g): by[v].append((c, take, ms, t)); takes += 1
    kept, fromGame, mixed, wordless, short, partial = (why['game'] + why['heard'], why['game'], why['mixed'], why['wordless'],
                                                       why['short'], why['partial'])
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        for v in sorted(by):
            f.write(f'v {v}\n')
            for c, take, ms, text in sorted(by[v]): f.write(f'{c}\t{take}\t{ms}\t{text}\n')
    print(len(by), 'voices,', kept, 'contexts with certain words (', fromGame, 'in the game\'s own words );', mixed,
          'with takes that differ,', wordless, 'wordless,', short, 'too short,', partial, 'with takes not read yet;',
          takes, 'takes of those written one by one')
    sys.exit(0)

def jp(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    return h
def unmix(h):
    h = (h * 0x3FFF8001) & 0xffffffff; h ^= (h >> 11) ^ (h >> 22); return (h * 0x38E38E39) & 0xffffffff

src, out = sys.argv[1:3]
rest = sys.argv[3:]
game = {}  # (bank, id) -> the game's own words
if rest[:1] == ['--game']:
    game = {k: d['text'] for k, d in readTakes([rest[1]]).items()}; rest = rest[2:]
by = collections.defaultdict(list); fromGame = 0
for l in open(src, encoding='utf-8'):
    d = json.loads(l)
    t = re.sub(r'\s+', ' ', d['text']).strip()
    g = game.get((d.get('bank'), d.get('id')))
    if g: t = g; fromGame += 1
    elif not t or d['secs'] < 0.6: continue  # under 0.6 s a heard reading is a guess: no subtitle beats a wrong one
    if d['take'] <= 0: continue
    by[d['voice']].append((d['ctx'], d['take'], int(d['secs'] * 1000), t))
if game: print(fromGame, 'takes in the game\'s own words')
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
