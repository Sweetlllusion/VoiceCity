"""The game's English text, from SixNG's `text` output: one {"strings": {"<label hash hex>": "<text>"}} file.

The game has each text table once per language, under the same labels; their names are not known. Tables with the same label
set are one table in its languages, and the one that reads most as English is kept. Run with python -I.

Usage: english_text.py <out.json> <sixng text dir>...
(a dir is one archive's `sixng text -o` output, with its index.jsonl: data.rpf's holds the ambient lines, the story pack's the
game's conversations)
"""
import collections, hashlib, json, os, re, sys

EN = re.compile(r"\b(the|you|and|what|this|that|is|it|i'm|don't|your|with|get|me|my|we|are|okay|yeah|hey|no)\b", re.I)
OTHER = re.compile(r"[àâçéèêëîïôûùüÿñæœäößąćęłńśźżãõ¿¡]|[\u0400-\u04ff\u3040-\u30ff\u4e00-\u9fff\uac00-\ud7af]"
                   r"|\b(que|el|los|las|der|die|das|und|nicht|le|les|est|pas|une|il|che|non|sono|não|você|się|jest|nie)\b", re.I)


def englishness(vals):
    """How English a table's strings read, from its first 400: the share with a common English word, less three times
    the share with a letter or word of another language. Below 0: not English; -1 for no strings."""
    vals = [v for v in vals if isinstance(v, str) and v.strip()][:400]
    if not vals:
        return -1.0
    en = sum(bool(EN.search(v)) for v in vals) / len(vals)
    ot = sum(bool(OTHER.search(v)) for v in vals) / len(vals)
    return en - 3 * ot


def main():
    """Groups the tables by their label set (one table in its languages), keeps each group's most English one, and
    merges them, the most English first."""
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out, dirs = sys.argv[1], sys.argv[2:]
    groups = collections.defaultdict(list)  # label set -> [(englishness, path)]
    for d in dirs:
        for l in open(os.path.join(d, 'index.jsonl'), encoding='utf-8-sig'):
            if not l.strip():
                continue
            p = os.path.join(d, json.loads(l)['file'])
            t = json.load(open(p, encoding='utf-8-sig'))
            strings = t.get('strings', {}) if isinstance(t, dict) else {}
            if not strings:
                continue
            key = hashlib.sha1(' '.join(sorted(strings)).encode()).hexdigest()
            groups[key].append((englishness(strings.values()), p))
    merged, tables, alone = {}, 0, 0
    # the most English first: a label found in two tables keeps the more English one's string
    best = []  # (englishness, languages, path) of each table's most English version
    for ts in groups.values():
        score, p = max(ts)
        best.append((score, len(ts), p))
    for score, n, p in sorted(best, reverse=True):
        if n == 1 and score < 0.2:  # a table in one language only: kept when it reads as English by itself
            alone += 1
            continue
        if score < 0:
            continue
        for k, v in json.load(open(p, encoding='utf-8-sig'))['strings'].items():
            merged.setdefault(k, v)
        tables += 1
    json.dump({'id': 'english-merged', 'key': 'joaat(lowercase label)', 'strings': merged}, open(out, 'w', encoding='utf-8'),
              ensure_ascii=False)
    print(f'{len(groups)} tables (in all languages), {tables} kept in English, {alone} single tables not English; '
          f'{len(merged)} strings')


if __name__ == '__main__':
    main()
