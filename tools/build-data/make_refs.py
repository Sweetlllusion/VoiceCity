"""Builds a voice reference for every voice that has transcribed takes: ~9 s of its own clean-looking lines,
joined with short gaps, with their text (what a cloning TTS needs), plus a guess of the voice's sex from its pitch.
Exports each bank with SixNG (read-only on the game), then deletes the wav files.
Run with python -I.

Usage: make_refs.py <takes.jsonl> <out dir> <tmp dir> [--moods <moods.tsv>] [--jobs N] [--rate 24000]
(--rate needs scipy)
Environment: SIXNG_EXE, SIXNG_GAME, SIXNG_WORK
Output: <out>/<voice>.wav, <voice>.txt, and <out>/refs.idx with lines "<voice> <f0 Hz> <seconds> <male|female>".

With --moods (moods.tsv from mood_contexts.py: the manner of each context, and of each take of a context said in mixed
ones), a reference per manner instead: <out>/moods/<voice>.<manner>.wav and .txt for each of the manners below that the
voice has at least 3 s of clean takes in, and <out>/moods/moods.idx with lines "<voice> <manner> <seconds> <takes>".
A clone copies the manner of its reference: a voice cloned from its insults says a kind line harshly. The plugin speaks a
line in the clip of its mood (ViceVersa.refs\\moods, docs/voice.md). The base references are not touched. Resumable: a
voice the index has is not made again.

The steps: main() exports each bank (export_bank) and, for each of its voices, makes base_ref or mood_refs; both pick
takes (pick, with score() for a manner), join their audio and write the clip.
"""
import json, os, re, shutil, subprocess, sys, threading, wave
from concurrent.futures import ThreadPoolExecutor
import numpy as np

MANNERS = ('friendly', 'flirty', 'amused', 'excited', 'neutral', 'bored', 'sad', 'wary', 'annoyed', 'angry', 'scared')
# Spanish said in a take (speech-to-text writes it as it is heard): a clip of it gives the English clone an accent.
SPANISH = re.compile(r"\b(que|por|pero|esto|eso|para|est[aá]s?|aqu[ií]|vamos|mira|oye|dios|mierda|co[ñn]o|pendej\w*|"
                     r"chingad\w*|carajo|usted|nada|bueno|gracias|hermano|mujer|hombre|qu[eé]|c[oó]mo|d[oó]nde|tengo|"
                     r"tienes|vete|ahora|todo|nunca|algo|ella|ellos|mi|tu|el|los|las|una|del|con|muy|s[ií])\b", re.I)
# A context says the manner it was written for, not how each take came out: an angry context holds a calm "You all
# right?" too. Inside a manner, the takes that sound and read like it go first: loud ones (against the voice's own usual
# level) for anger, fear and joy, quiet ones for boredom, sadness and charm; an exclamation or a swear word for anger,
# never a question; a laugh for amusement.
SWEAR = re.compile(r"\b(fuck|shit|damn|bitch|bastard|asshole|prick|dick|hell)\w*", re.I)
LAUGH = re.compile(r"\b(ha(ha)+|heh|hah|hehe+)\b", re.I)


def clean(t):
    """A take for a base reference: 1.4 to 5.5 s, three words or more, nothing that isn't said."""
    x = t['text']
    return 1.4 <= t['secs'] <= 5.5 and len(x.split()) >= 3 and not re.search(r'[\[\(\*]|\bahh+\b|\.\.\.|in spanish', x, re.I)


def cleanForMood(t):
    """A take for a mood reference: shorter ones too (a short "Back off!" says a manner as well as a long line does),
    and no Spanish."""
    x = t['text']
    return 0.8 <= t['secs'] <= 6.0 and len(x.split()) >= 2 and not re.search(r'[\[\(\*]|\bahh+\b|\.\.\.|in spanish|[ñáéíóú¿¡]', x, re.I) \
        and len(SPANISH.findall(x)) < 2


def manner(tones, bank, t):
    """A take's manner: its own (a take of a mixed context), else its context's; None when it is no use or mixed."""
    m = tones.get(f"{bank}:{t['id']}") or tones.get(t['ctx'])
    return m if m in MANNERS else None


def f0(x, rate):
    """Median pitch in Hz by autocorrelation over voiced frames; 0 when none is voiced."""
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


def pick(cand, enough, score=None):
    """Takes until there is enough audio. Without a score: the longest first, one take per context before any second one
    (more kinds of line). With one: the best first whatever their context (the manner matters more than variety), never
    the same words twice."""
    if score is None:
        seen, first, rest = set(), [], []
        for t in sorted(cand, key=lambda t: -t['secs']):
            (rest if t['ctx'] in seen else first).append(t); seen.add(t['ctx'])
        order = first + rest
    else:
        said, order = set(), []
        for t in sorted(cand, key=lambda t: -score(t)):
            k = re.sub(r'\W+', ' ', t['text'].lower()).strip()
            if k not in said: said.add(k); order.append(t)
    picked, total = [], 0.0
    for t in order:
        picked.append(t); total += t['secs'] + 0.25
        if total >= enough: break
    return picked


def loudness(d, bank, t):
    """RMS in dB of the take's voiced part, None when it can't be read."""
    try: w = wave.open(os.path.join(d, f"{bank}_{t['id']}.wav"))
    except Exception: return None
    x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').astype(np.float32) / 32768
    if w.getnchannels() > 1: x = x.reshape(-1, w.getnchannels())[:, 0]
    n = max(1, int(w.getframerate() * 0.03)); frames = x[:len(x) // n * n].reshape(-1, n)
    e = (frames ** 2).mean(axis=1); e = e[e > 1e-5]
    return float(10 * np.log10(e.mean())) if len(e) else None


def scorer(m, loud, median):
    """How well a take says manner m (higher first): loud: take id -> loudness, median: the voice's usual loudness."""
    def score(t):
        z = (loud.get(t['id'], median) - median) / 4.0  # about one per 4 dB louder than the voice usually is
        x = t['text']; bang, swear, ask, laugh = '!' in x, bool(SWEAR.search(x)), x.rstrip().endswith('?'), bool(LAUGH.search(x))
        if m == 'angry': return z + 0.8 * bang + 0.8 * swear - 1.2 * ask
        if m == 'annoyed': return 0.3 * z + 0.3 * bang + 0.3 * swear
        if m == 'scared': return z + 0.5 * bang
        if m == 'excited': return z + 0.8 * bang - 0.3 * swear
        if m == 'amused': return 0.8 * laugh + 0.3 * bang - 0.3 * swear
        if m == 'friendly': return -0.4 * max(z, 0) - 0.8 * swear + 0.2 * bang
        if m == 'flirty': return -0.5 * max(z, 0) - 0.3 * bang
        if m == 'wary': return -0.3 * z - 0.5 * bang + 0.3 * ask
        if m in ('bored', 'sad'): return -0.5 * z - 0.5 * bang - 0.3 * swear
        return -abs(z) - 0.5 * bang - 0.5 * swear  # neutral: an ordinary level, plainly said
    return score


def join(d, bank, picked):
    """The takes' audio (first channel), 0.25 s apart, their words, and the rate; (None, None, None) when none reads."""
    bufs, texts, rate = [], [], None
    for t in picked:
        p = os.path.join(d, f"{bank}_{t['id']}.wav")
        try: w = wave.open(p)
        except Exception: continue
        r = w.getframerate()
        if rate is not None and r != rate: continue
        rate = r; x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2')
        if w.getnchannels() > 1: x = x.reshape(-1, w.getnchannels())[:, 0]
        bufs += [x, np.zeros(int(rate * .25), dtype='<i2')]; texts.append(t['text'].strip())
    if not bufs: return None, None, None
    return np.concatenate(bufs), ' '.join(texts), rate


def resample(x, rate, to):
    """16-bit samples from rate to `to` Hz (needs scipy)."""
    from math import gcd
    from scipy.signal import resample_poly
    g = gcd(rate, to)
    y = resample_poly(x.astype(np.float32), to // g, rate // g)
    return np.clip(np.round(y), -32768, 32767).astype('<i2')


def write(path, x, rate, text, rateOut):
    """<path>.wav (mono, at rateOut when given) and <path>.txt."""
    if rateOut and rate != rateOut: x, rate = resample(x, rate, rateOut), rateOut
    o = wave.open(path + '.wav', 'wb'); o.setnchannels(1); o.setsampwidth(2); o.setframerate(rate); o.writeframes(x.tobytes()); o.close()
    open(path + '.txt', 'w', encoding='utf-8').write(text)


def base_ref(d, bank, v, takes, out, rateOut):
    """The voice's reference: ~9 s of its clean takes, written when it reaches 4 s. Returns its refs.idx line, or None."""
    x, text, rate = join(d, bank, pick([t for t in takes if clean(t)], 9))
    if x is None or len(x) / rate < 4: return None
    pitch = f0(x, rate)
    write(os.path.join(out, v), x, rate, text, rateOut)
    return f"{v} {pitch:.0f} {len(x)/rate:.1f} {'female' if pitch >= 165 else 'male'}\n"


def mood_refs(d, bank, v, takes, tones, out, rateOut):
    """A reference per manner the voice has 3 s of usable takes in: ~7 s of those that say it best (LuxTTS clones from
    the first 5 s). Returns its moods.idx lines; "<voice> none 0 0" when it has none, so that a rerun skips it."""
    made = []
    usable = [(t, m) for t in takes for m in [manner(tones, bank, t)] if m and cleanForMood(t)]
    loud = {t['id']: l for t, _ in usable for l in [loudness(d, bank, t)] if l is not None}
    median = float(np.median(list(loud.values()))) if loud else -20.0
    for m in MANNERS:
        picked = pick([t for t, tm in usable if tm == m], 7, scorer(m, loud, median))
        x, text, rate = join(d, bank, picked)
        if x is None or len(x) / rate < 3: continue
        write(os.path.join(out, f'{v}.{m}'), x, rate, text, rateOut)
        made.append(f"{v} {m} {len(x)/rate:.1f} {len(picked)}")
    return '\n'.join(made) + '\n' if made else f"{v} none 0 0\n"


def export_bank(sixng, bank, d):
    """Every take of a bank as <d>/<bank>_<id>.wav, by SixNG. False, said, when it fails. sixng: (exe, game, work)."""
    exe, game, work = sixng
    r = subprocess.run([exe, 'audio-export', '--bank', bank, '--format', 'wav', '-o', d, '--quiet', '--game', game, '--work', work],
                       capture_output=True, text=True)
    if r.returncode:
        print('bank', bank, 'export failed', r.returncode, r.stdout[-300:], r.stderr[-300:], flush=True)
        return False
    return True


def take_option(args, name):
    """Removes "name value" from args and returns the value (None when absent)."""
    if name not in args: return None
    i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v


def main(args):
    moodsf = take_option(args, '--moods')
    tones = None  # context, or "<bank>:<take id>", -> its manner (or none, mixed)
    if moodsf is not None:
        tones = dict(l.rstrip('\n').split('\t') for l in open(moodsf, encoding='utf-8') if '\t' in l)
    jobs = max(1, int(take_option(args, '--jobs') or 1))  # banks exported at once
    # --rate N: clips written at N Hz (24000 is what the cloning models use: half the size of the game's 48000)
    rateOut = int(take_option(args, '--rate') or 0)
    takesf, out, tmp = args[:3]
    sixng = (os.environ['SIXNG_EXE'], os.environ['SIXNG_GAME'], os.environ['SIXNG_WORK'])
    if tones is not None: out = os.path.join(out, 'moods')
    os.makedirs(out, exist_ok=True); os.makedirs(tmp, exist_ok=True)
    byBank = {}  # bank -> voice -> its takes
    for l in open(takesf, encoding='utf-8-sig'):  # a file PowerShell wrote starts with a byte order mark
        if not l.strip(): continue
        t = json.loads(l)
        byBank.setdefault(t['bank'], {}).setdefault(t['voice'], []).append(t)
    idxp = os.path.join(out, 'moods.idx' if tones is not None else 'refs.idx')
    have = set(l.split()[0] for l in open(idxp)) if os.path.exists(idxp) else set()
    lock = threading.Lock()
    n = [0]

    def do_bank(bank):
        voices = [v for v in byBank[bank] if v not in have]
        if not voices: return
        d = os.path.join(tmp, bank); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
        if not export_bank(sixng, bank, d): return
        for v in voices:
            if tones is None: line = base_ref(d, bank, v, byBank[bank][v], out, rateOut)
            else: line = mood_refs(d, bank, v, byBank[bank][v], tones, out, rateOut)
            if not line: continue  # too little for a base reference: another bank of the voice may have more
            with lock, open(idxp, 'a') as fi: fi.write(line)
            with lock: have.add(v); n[0] += 1
        shutil.rmtree(d, ignore_errors=True)
        print('bank', bank, 'done;', n[0], 'voices', flush=True)

    with ThreadPoolExecutor(max_workers=jobs) as pool:  # SixNG's export is most of the time, and runs outside Python
        for f in [pool.submit(do_bank, b) for b in sorted(byBank)]: f.result()


if __name__ == '__main__':
    main(sys.argv[1:])
