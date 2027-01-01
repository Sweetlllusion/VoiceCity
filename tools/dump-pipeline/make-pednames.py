#!/usr/bin/env python3
"""Builds VoiceCity.pednames.txt (model key -> model name) and VoiceCity.scenarios.txt (scenario hash -> name).

  python -I make-pednames.py <pedmodels_data.txt> <scenarios.tsv> <out dir>

pedmodels_data.txt: "category|model name" per line (ViceNET's list, from Kerosene's peds.txt, MIT).
scenarios.tsv:      "hash<TAB>name" (ai-npcs' helper data: the game's own scenario names; names and hashes are facts of the game).
A model key is the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case name (checked: player_story000_00 = 6B13B6B43F959856).
"""
import sys, os

M = 0xFFFFFFFFFFFFFFFF
def rotl(x, r): return ((x << r) | (x >> (64 - r))) & M
def fmix(k):
    k ^= k >> 33; k = (k * 0xff51afd7ed558ccd) & M
    k ^= k >> 33; k = (k * 0xc4ceb9fe1a85ec53) & M
    return k ^ (k >> 33)

def murmur3_x64_128(data, seed=0):
    c1, c2 = 0x87c37b91114253d5, 0x4cf5ad432745937f
    h1 = h2 = seed
    n = len(data); nb = n // 16
    for i in range(nb):
        k1 = int.from_bytes(data[i*16:i*16+8], 'little'); k2 = int.from_bytes(data[i*16+8:i*16+16], 'little')
        k1 = (k1 * c1) & M; k1 = rotl(k1, 31); k1 = (k1 * c2) & M; h1 ^= k1
        h1 = rotl(h1, 27); h1 = (h1 + h2) & M; h1 = (h1 * 5 + 0x52dce729) & M
        k2 = (k2 * c2) & M; k2 = rotl(k2, 33); k2 = (k2 * c1) & M; h2 ^= k2
        h2 = rotl(h2, 31); h2 = (h2 + h1) & M; h2 = (h2 * 5 + 0x38495ab5) & M
    t = data[nb*16:]
    k1 = k2 = 0
    for i in range(len(t) - 1, 7, -1): k2 ^= t[i] << ((i - 8) * 8)
    if len(t) > 8:
        k2 = (k2 * c2) & M; k2 = rotl(k2, 33); k2 = (k2 * c1) & M; h2 ^= k2
    for i in range(min(len(t), 8) - 1, -1, -1): k1 ^= t[i] << (i * 8)
    if len(t) > 0:
        k1 = (k1 * c1) & M; k1 = rotl(k1, 31); k1 = (k1 * c2) & M; h1 ^= k1
    h1 ^= n; h2 ^= n
    h1 = (h1 + h2) & M; h2 = (h2 + h1) & M
    h1 = fmix(h1); h2 = fmix(h2)
    h1 = (h1 + h2) & M; h2 = (h2 + h1) & M
    return h1, h2

def key(name): return murmur3_x64_128(name.lower().encode())[0]

if __name__ == '__main__':
    assert key('player_story000_00') == 0x6B13B6B43F959856, hex(key('player_story000_00'))
    models, scen, out = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    n = 0
    with open(os.path.join(out, 'VoiceCity.pednames.txt'), 'w', newline='\n') as o:
        o.write('# <model key, 16 hex digits> <model name>; made by tools/make-pednames.py\n')
        for l in open(models, encoding='utf8'):
            if l.startswith('#') or '|' not in l: continue
            nm = l.strip().split('|', 1)[1]
            if nm: o.write('%016x %s\n' % (key(nm), nm)); n += 1
    m = 0
    with open(os.path.join(out, 'VoiceCity.scenarios.txt'), 'w', newline='\n') as o:
        o.write('# <scenario hash, 8 hex digits> <scenario name>; made by tools/make-pednames.py\n')
        for i, l in enumerate(open(scen, encoding='utf8')):
            p = l.rstrip('\r\n').split('\t')
            if i == 0 or len(p) < 2 or not p[1]: continue
            o.write('%08x %s\n' % (int(p[0], 16), p[1])); m += 1
    print(n, 'models,', m, 'scenarios')
