"""Transcribes the wanted contexts' takes of every voice: exports each bank with SixNG (read-only on the game),
sends each wanted take to the local STT server, appends {voice, bank, ctx, take, id, secs, text} to the output
jsonl, deletes the wav files. Resumable (banks done are listed in <out>.done). Run with python -I.

Usage: transcribe_banks.py <voice-banks.json> <wanted-contexts.json | all> <out.jsonl> <tmp dir> [max banks]
                           [--known <takes.jsonl>]... [--workers N]
Environment: SIXNG_EXE, SIXNG_GAME, SIXNG_WORK, STT_URL, STT_KEY, STT_MODEL

`all` instead of the wanted list transcribes every take of every voice: the words of the game's own ambient lines, which
it shows no subtitle for (the mod can show them, docs/voice.md). That is about 400 000 takes; give the game's own words
first (game_text.py, about 60% of them) with --known, and only the rest is sent: some 115 000 takes, about an hour on a GPU.
--known reuses texts (matched by bank and take id) instead of sending them: an earlier run's, the game's; it may be given
more than once, a later file winning. Each output line says where its text came from ("src": "stt" or "game"). --workers
sends that many takes at once (default 2: the next one uploads while the server works on one).
"""
import http.client, json, os, queue, re, shutil, subprocess, sys, threading, time, uuid
from concurrent.futures import ThreadPoolExecutor
from urllib.parse import urlparse

args = sys.argv[1:]
def option(name, default=None):
    if name not in args: return default
    i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
knownfs = []
while '--known' in args: knownfs.append(option('--known'))
workers = int(option('--workers', '2'))
vbf, wantf, out, tmp = args[:4]
maxb = int(args[4]) if len(args) > 4 else 10**9
vb = json.load(open(vbf)); want = None if wantf == 'all' else set(json.load(open(wantf)))
exe, game, work = os.environ['SIXNG_EXE'], os.environ['SIXNG_GAME'], os.environ['SIXNG_WORK']
u = urlparse(os.environ['STT_URL']); key = os.environ['STT_KEY']; model = os.environ.get('STT_MODEL', 'stt')
done = set(open(out + '.done').read().split()) if os.path.exists(out + '.done') else set()
known = {}  # (bank, take id) -> (text, source), from an earlier run or the game's own words; a later file wins
for knownf in knownfs:
    for l in open(knownf, encoding='utf-8-sig'):
        if l.strip(): t = json.loads(l); known[(t['bank'], t['id'])] = (t['text'], t.get('src', 'stt'))

# bank -> [(voice, ctx, take, id, secs)]
banks = {}
for v, d in vb.items():
    for off, ctxs in d['banks'].items():
        for c, ts in ctxs.items():
            if want is None or c in want or re.sub(r'_(male|female)$', '', c) in want:
                for t in ts:
                    banks.setdefault(off, []).append((v, c, t[0], t[1], t[2]))
todo = [b for b in sorted(banks) if b not in done][:maxb]
print(len(banks), 'banks,', len(todo), 'to do', flush=True)
os.makedirs(tmp, exist_ok=True)

def post(path_wav):
    b = uuid.uuid4().hex
    data = open(path_wav, 'rb').read()
    body = (f'--{b}\r\nContent-Disposition: form-data; name="model"\r\n\r\n{model}\r\n'
            f'--{b}\r\nContent-Disposition: form-data; name="language"\r\n\r\nen\r\n'
            f'--{b}\r\nContent-Disposition: form-data; name="file"; filename="a.wav"\r\nContent-Type: audio/wav\r\n\r\n').encode() + data + f'\r\n--{b}--\r\n'.encode()
    c = http.client.HTTPConnection(u.hostname, u.port, timeout=120)
    c.request('POST', '/v1/audio/transcriptions', body, {'Authorization': 'Bearer ' + key, 'Content-Type': 'multipart/form-data; boundary=' + b})
    r = c.getresponse(); t = r.read(); c.close()
    if r.status != 200: raise RuntimeError(f'{r.status} {t[:200]}')
    return json.loads(t)['text']

q = queue.Queue(maxsize=3)
def exporter():
    for off in todo:
        d = os.path.join(tmp, off)
        shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
        if all((off, it[3]) in known for it in banks[off]):  # nothing left to hear in it
            q.put((off, d, 0)); continue
        r = subprocess.run([exe, 'audio-export', '--bank', off, '--format', 'wav', '-o', d, '--quiet', '--game', game, '--work', work],
                           capture_output=True, text=True)
        q.put((off, d, r.returncode))
    q.put(None)
threading.Thread(target=exporter, daemon=True).start()

def one(off, d, item):  # (text, source): an earlier run's or the game's, else the server's; None when it can't be had
    v, c, take, sid, secs = item
    if (off, sid) in known: return known[(off, sid)]
    p = os.path.join(d, f'{off}_{sid}.wav')
    if not os.path.exists(p): return None
    for attempt in range(3):
        try: return post(p), 'stt'
        except Exception as e:
            if attempt == 2: print('ERR', off, sid, e, flush=True)
            else: time.sleep(2)
    return None

t0 = time.time(); n = 0; sent = 0
pool = ThreadPoolExecutor(max_workers=max(1, workers))
with open(out, 'a', encoding='utf-8') as fo:
    while True:
        it = q.get()
        if it is None: break
        off, d, rc = it
        items = banks[off]
        for (v, c, take, sid, secs), got in zip(items, pool.map(lambda x: one(off, d, x), items)):
            if got is None: continue
            sent += (off, sid) not in known
            text, src = got
            fo.write(json.dumps({'voice': v, 'bank': off, 'ctx': c, 'take': take, 'id': sid, 'secs': secs, 'text': text, 'src': src},
                                ensure_ascii=False) + '\n'); n += 1
        fo.flush()
        shutil.rmtree(d, ignore_errors=True)
        open(out + '.done', 'a').write(off + '\n')
        print(f'bank {off} done; {n} takes ({sent} sent), {time.time()-t0:.0f}s', flush=True)
