"""Builds voice -> bank -> named takes, from SixNG's indexes (read only). Run with python -I.

Usage: bank_index.py <sixng work/index dir> <audio-list.json from `sixng audio --limit 0`> <out.json>
Output: {voice_hex: {"banks": {bank_off_hex: {ctx_name: [[take, stream_id_hex, seconds], ...]}}}}
Wave names are '<context>_<NN>' (NN = take, from 01).
"""
import collections, json, re, sys

idx, alist, out = sys.argv[1:4]
voices = json.load(open(idx + '/audio_voices_audio.json'))
cont = json.load(open(idx + '/audio_containers_audio.json'))
c2b = collections.defaultdict(list)
for off, m in cont.items():
    for c in m:
        c2b[c].append(off)
banks = {x['bank']: x for x in json.load(open(alist))['list']}
pat = re.compile(r'^(.*)_(\d+)$')
res = {}
for vh, ctxs in voices.items():
    cs = {c for c, n in ctxs.values()}
    vb = {}
    for c in cs:
        for off in c2b.get(c, []):
            b = banks.get(off)
            if not b:
                continue
            d = collections.defaultdict(list)
            for s in b['streams']:
                n = s.get('name')
                if not n:
                    continue
                m = pat.match(n)
                if m:
                    d[m.group(1)].append([int(m.group(2)), s['id'], round(s['seconds'], 2)])
                else:
                    d[n].append([0, s['id'], round(s['seconds'], 2)])
            vb[off] = {k: sorted(v) for k, v in d.items()}
    res[vh] = {'banks': vb}
json.dump(res, open(out, 'w'))
n = sum(len(b) for v in res.values() for b in v['banks'].values())
print('voices', len(res), 'contexts in banks', n)
