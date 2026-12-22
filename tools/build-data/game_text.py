"""The game's own words for its ambient takes, from its text tables: no speech-to-text needed for them.

The game keeps a subtitle for most ambient takes (a greeting, an insult, a cop's order): a text label made of the voice hash
XOR the context name's hash, in hex, and the 2-digit take number, "%X_%02d" % (voice ^ joaat(context), take). About half the
takes have one; the rest are breaths and cries, or lines the game never subtitles (ambient chatter, phone calls), which only
speech-to-text can give. Writes, in transcribe_banks.py's format plus "src": "game", every take that has one, so that
transcribe_banks.py --known skips them and make_lines.py --ambient prefers them. Run with python -I.

Usage: game_text.py <voice-banks.json> <english text table.json> <out.jsonl>

The text table is SixNG's `text` output for the game's English tables (label hash -> string), merged into one
{"strings": {"<hash hex>": "<text>"}} file; README.md says how.
"""
import json, re, sys


def joaat(s):
    """The game's hash of a lower-case name (the plugin's text::joaat)."""
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def clean(s):
    """The words as said: the game's markup (~n~, ~sl:..~, ~tone~) and stage directions ([laughs]) out."""
    s = re.sub(r'~n~', ' ', s)
    s = re.sub(r'~[^~]*~', '', s)
    s = re.sub(r'\[[^\]]*\]', ' ', s)
    return re.sub(r'\s+', ' ', s).strip()


def main():
    """For every take of every voice's banks, the string under its label, if the table has one."""
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    vbf, tablef, out = sys.argv[1:]
    vb = json.load(open(vbf, encoding='utf-8-sig'))
    table = json.load(open(tablef, encoding='utf-8-sig'))
    strings = table.get('strings', table)
    n = found = 0
    with open(out, 'w', encoding='utf-8') as fo:
        for v, d in vb.items():
            V = int(v, 16)
            for off, ctxs in d['banks'].items():
                for c, ts in ctxs.items():
                    base = '%X' % (V ^ joaat(c))
                    for take, sid, secs in ts:
                        n += 1
                        text = strings.get('%08x' % joaat('%s_%02d' % (base, take)))
                        if text is None:
                            continue
                        text = clean(text)
                        if not text:
                            continue
                        found += 1
                        fo.write(json.dumps({'voice': v, 'bank': off, 'ctx': c, 'take': take, 'id': sid, 'secs': secs,
                                             'text': text, 'src': 'game'}, ensure_ascii=False) + '\n')
    print(f'{found} of {n} takes have the game\'s words ({100 * found / max(n, 1):.1f}%)')


if __name__ == '__main__':
    main()
