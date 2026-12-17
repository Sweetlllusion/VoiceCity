"""Transcribes the wanted contexts' takes of every voice: exports each bank with SixNG (read-only on the game),
sends each wanted take to the local STT server, appends {voice, bank, ctx, take, id, secs, text} to the output
jsonl, deletes the wav files. Resumable (banks done are listed in <out>.done). Run with python -I.

Usage: transcribe_banks.py <voice-banks.json> <wanted-contexts.json> <out.jsonl> <tmp dir> [max banks]
Environment: SIXNG_EXE, SIXNG_GAME, SIXNG_WORK, STT_URL, STT_KEY, STT_MODEL
"""
import http.client, json, os, queue, re, shutil, subprocess, sys, threading, time, uuid
from urllib.parse import urlparse

vbf, wantf, out, tmp = sys.argv[1:5]
maxb = int(sys.argv[5]) if len(sys.argv) > 5 else 10**9
vb = json.load(open(vbf)); want = set(json.load(open(wantf)))
exe, game, work = os.environ['SIXNG_EXE'], os.environ['SIXNG_GAME'], os.environ['SIXNG_WORK']
u = urlparse(os.environ['STT_URL']); key = os.environ['STT_KEY']; model = os.environ.get('STT_MODEL', 'stt')
done = set(open(out + '.done').read().split()) if os.path.exists(out + '.done') else set()

# bank -> [(voice, ctx, take, id, secs)]
banks = {}
for v, d in vb.items():
    for off, ctxs in d['banks'].items():
        for c, ts in ctxs.items():
            if c in want or re.sub(r'_(male|female)$', '', c) in want:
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
        r = subprocess.run([exe, 'audio-export', '--bank', off, '--format', 'wav', '-o', d, '--quiet', '--game', game, '--work', work],
                           capture_output=True, text=True)
        q.put((off, d, r.returncode))
    q.put(None)
threading.Thread(target=exporter, daemon=True).start()

t0 = time.time(); n = 0
with open(out, 'a', encoding='utf-8') as fo:
    while True:
        it = q.get()
        if it is None: break
        off, d, rc = it
        for (v, c, take, sid, secs) in banks[off]:
            p = os.path.join(d, f'{off}_{sid}.wav')
            if not os.path.exists(p): continue
            try: text = post(p)
            except Exception as e:
                print('ERR', off, sid, e, flush=True); continue
            fo.write(json.dumps({'voice': v, 'bank': off, 'ctx': c, 'take': take, 'id': sid, 'secs': secs, 'text': text}, ensure_ascii=False) + '\n'); n += 1
        fo.flush()
        shutil.rmtree(d, ignore_errors=True)
        open(out + '.done', 'a').write(off + '\n')
        print(f'bank {off} done; {n} takes, {time.time()-t0:.0f}s', flush=True)
