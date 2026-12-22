"""A reference clip for each voice of the game's own conversations (the story's characters, and the people of its
missions and street encounters), from its recorded lines and their subtitles: what the mod clones when it meets a ped
whose voice the ambient index doesn't have (docs/voice.md, "Mission and story voices"). The words of a clip are the
game's own subtitles, not a transcription.

Needs `sixng dialogue-links --conversations pack/story000/story000` (which needs, for both pack/story000/story000.rpf and
audio: `sixng index`, `sixng audio --limit 0` and `sixng audio-meta`) and an English text table: the strings of the
English tables of `sixng text pack/story000/story000.rpf` and `sixng text data`, merged into one JSON table
({"strings": {"<label hash>": "<text>"}}) by english_text.py. Exports only the takes it uses (read-only on the game), then
deletes them.
Run with python -I; needs numpy (and scipy for --rate).

Usage: make_story_refs.py <dialogue_links.json> <english table.json> <out dir> <tmp dir> [--jobs N] [--rate 24000] [--min-lines 3]
Environment: SIXNG_EXE, SIXNG_GAME, SIXNG_WORK
Output: <out>/<voice hex>.wav and .txt for each speaker with enough clean lines; <out>/story.idx, one line per speaker
looked at: "<voice> <label> <seconds> <lines used> <f0 Hz> <male|female|none>" (seconds 0: no clip; the pitch and the sex
guessed from it are rough, as conversation lines are often shouted, and the plugin takes a ped's sex from the ped); and
<out>/storyvoices.txt: "<voice> <label> <lines>" for every speaker of the links (the label is the game's name for the
character, or the voice's own hash when it has none). Resumable: a speaker story.idx has is not looked at again.

The steps, in the order main() runs them: read_speakers (the links, with the subtitles' words), write_voice_list, then
make_clip for each speaker story.idx lacks (pick_lines, export, f0, resample).
"""
import json, os, re, shutil, subprocess, sys, threading, wave
from concurrent.futures import ThreadPoolExecutor
import numpy as np


def words(text, key):
    """A subtitle's words without the game's markup (~sl:0:2.26~ splits a line on screen, ~n~ a new line), or None
    when the table lacks it. text: the English table's strings ("%08x" -> text)."""
    t = text.get('%08x' % key)
    if not t: return None
    t = re.sub(r'~[^~]{0,40}~', ' ', t)
    return re.sub(r'\s+', ' ', t).strip()


def clean(t):
    """A line a cloning model can follow: plain words, not too short or long, nothing that isn't said."""
    n = len(t.split())
    return 3 <= n <= 30 and not re.search(r'[\[\(\*<>{}]|\.\.\.|--', t)


def read_speakers(linksf, text):
    """The speakers of the links: voice "%08x" -> {label, n: its lines, lines: [(words, archive, bank hex, stream hex)]},
    the lines being those with a recording and clean words."""
    speakers = {}
    for l in json.load(open(linksf, encoding='utf-8'))['links']:
        s = l.get('speaker') or {}
        h = s.get('hash')
        if h is None: continue
        sp = speakers.setdefault('%08x' % h, {'label': s.get('label') or '%08x' % h, 'n': 0, 'lines': []})
        sp['n'] += 1
        a, t = l.get('audio'), words(text, l['subtitle_key'])
        if a and t and clean(t):
            sp['lines'].append((t, a['archive'], '%x' % a['bank_offset'], '%08x' % a['stream_id']))
    return speakers


def write_voice_list(out, speakers):
    """storyvoices.txt: "<voice> <label> <lines>" for every speaker."""
    with open(os.path.join(out, 'storyvoices.txt'), 'w', encoding='utf-8', newline='\n') as f:
        for v in sorted(speakers): f.write(f"{v} {speakers[v]['label']} {speakers[v]['n']}\n")


def f0(x, rate):
    """Median pitch in Hz by autocorrelation over voiced frames (as make_refs.py); 0 when none is voiced."""
    x = x.astype(np.float32) / 32768
    n = int(rate * 0.04); hop = n // 2; lo = int(rate / 400); hi = int(rate / 70); vals = []
    for s in range(0, len(x) - 2 * n, hop):
        fr = x[s:s + n] - x[s:s + n].mean()
        if (fr ** 2).mean() < 1e-4: continue
        ac = np.correlate(fr, fr, 'full')[n - 1:]
        if ac[0] <= 0: continue
        k = lo + int(np.argmax(ac[lo:hi]))
        if ac[k] / ac[0] > 0.45: vals.append(rate / k)
    return float(np.median(vals)) if vals else 0.0


def resample(x, rate, to):
    """16-bit samples from rate to `to` Hz (needs scipy)."""
    from math import gcd
    from scipy.signal import resample_poly
    g = gcd(rate, to)
    return np.clip(np.round(resample_poly(x.astype(np.float32), to // g, rate // g)), -32768, 32767).astype('<i2')


def export(sixng, archive, bank, stream, d):
    """One recording, exported by SixNG into folder d: (its first channel's samples, its rate), or None.
    sixng: (exe, game folder, work folder)."""
    exe, game, work = sixng
    r = subprocess.run([exe, 'audio-export', '--archive', archive, '--bank', bank, '--stream', stream, '--format', 'wav', '-o', d,
                        '--quiet', '--game', game, '--work', work], capture_output=True, text=True)
    p = os.path.join(d, f'{bank}_{stream}.wav')
    if r.returncode or not os.path.exists(p): return None
    try: w = wave.open(p)
    except Exception: return None
    x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2')
    if w.getnchannels() > 1: x = x.reshape(-1, w.getnchannels())[:, 0]
    return x, w.getframerate()


def pick_lines(lines):
    """The lines to try, best first: mid-length ones (a whole sentence, said plainly), and one per bank before a second
    of the same (more than one scene)."""
    cand = sorted(lines, key=lambda c: abs(len(c[0].split()) - 10))
    seen, first, rest = set(), [], []
    for c in cand: (rest if c[2] in seen else first).append(c); seen.add(c[2])
    return first + rest


def make_clip(v, sp, sixng, out, tmp, rateOut):
    """The speaker's clip: up to 12 of its lines tried, those of 1.2 to 8 s kept, a quarter second apart, until 9 s; a
    clip of 4 s or more is written as <out>/<v>.wav and .txt. Returns its story.idx line (seconds 0 when no clip)."""
    d = os.path.join(tmp, v); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    bufs, texts, rate, total, used = [], [], None, 0.0, 0
    for t, archive, bank, stream in pick_lines(sp['lines'])[:12]:
        got = export(sixng, archive, bank, stream, d)
        if not got: continue
        x, r = got
        secs = len(x) / r
        if rate is not None and r != rate or not (1.2 <= secs <= 8.0): continue
        rate = r; bufs += [x, np.zeros(int(r * .25), dtype='<i2')]; texts.append(t); total += secs + .25; used += 1
        if total >= 9: break
    shutil.rmtree(d, ignore_errors=True)
    if not (bufs and total >= 4): return f"{v} {sp['label']} 0 0 0 none\n"
    x = np.concatenate(bufs); pitch = f0(x, rate)
    if rateOut and rate != rateOut: x, rate = resample(x, rate, rateOut), rateOut
    o = wave.open(os.path.join(out, v + '.wav'), 'wb'); o.setnchannels(1); o.setsampwidth(2); o.setframerate(rate); o.writeframes(x.tobytes()); o.close()
    open(os.path.join(out, v + '.txt'), 'w', encoding='utf-8').write(' '.join(texts))
    return f"{v} {sp['label']} {len(x)/rate:.1f} {used} {pitch:.0f} {'female' if pitch >= 165 else 'male'}\n"


def take_option(args, name, default=None):
    """Removes "name value" from args and returns the value (default when absent)."""
    if name not in args: return default
    i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v


def main(args):
    jobs = int(take_option(args, '--jobs', '6')); rateOut = int(take_option(args, '--rate', '0'))
    minLines = int(take_option(args, '--min-lines', '3'))
    linksf, textf, out, tmp = args[:4]
    sixng = (os.environ['SIXNG_EXE'], os.environ['SIXNG_GAME'], os.environ['SIXNG_WORK'])
    os.makedirs(out, exist_ok=True); os.makedirs(tmp, exist_ok=True)

    text = json.load(open(textf, encoding='utf-8'))['strings']
    speakers = read_speakers(linksf, text)
    write_voice_list(out, speakers)

    idxp = os.path.join(out, 'story.idx')
    have = set(l.split()[0] for l in open(idxp)) if os.path.exists(idxp) else set()
    lock = threading.Lock()

    def one(v):
        line = make_clip(v, speakers[v], sixng, out, tmp, rateOut)
        with lock:
            open(idxp, 'a').write(line)

    todo = [v for v in sorted(speakers) if v not in have and len(speakers[v]['lines']) >= minLines]
    print(len(speakers), 'speakers,', len(todo), 'to do', flush=True)
    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        for i, _ in enumerate(pool.map(one, todo)):
            if i % 100 == 99: print(i + 1, 'done', flush=True)
    print('done', flush=True)


if __name__ == '__main__':
    main(sys.argv[1:])
