"""The names the game's conversations show their speakers by, for VoiceCity.speakers.txt.

The game hands each line of its conversations to its subtitle renderer with the key of the speaker's name in its text
tables (a label hash; the text is the character's first name, as the subtitles show it). A character has several such
keys, under labels not all known, so this takes every key whose text is the name of a character the mod knows: the
characters of VoiceCity.characters.txt, by their whole name or its first word, and the protagonists. The plugin matches
the name to the ped of that character near the player (plugin/gamelines.h). Run with python -I.

Usage: speaker_names.py <english text table.json> <VoiceCity.characters.txt> <out VoiceCity.speakers.txt>

The text table is english_text.py's merged file ({"strings": {"<hash hex>": "<text>"}}); README.md says how. Only the
keys matter: the game's other languages use the same keys, and the plugin never shows these names.
"""
import collections, json, re, sys


def clean(s):
    """The text as shown: the game's markup (~n~, ~COLOR_GREY~, ~s~) out."""
    s = re.sub(r'~[^~]*~', '', s)
    return re.sub(r'\s+', ' ', s).strip()


def names_of(characters_path):
    """The names a speaker may be shown by: each character's whole name, and the first word of a name of two words or
    more (a surname is rarely shown). Not a first word that begins several names: that is a role ("Street Fighter",
    "Street Racer": a speaker unnamed in the game's files has a role for a name), and a speaker the game shows by that
    word would be given to whichever of them is near."""
    names = {'jason': 'Jason', 'lucia': 'Lucia'}
    full = []
    for line in open(characters_path, encoding='utf-8-sig'):
        if line.startswith('#') or '|' not in line:
            continue
        name = line.split('|')[1].strip()
        if name:
            full.append(name)
    firsts = collections.Counter(n.split(' ')[0].lower() for n in full if ' ' in n)
    for name in full:
        names.setdefault(name.lower(), name)
        first = name.split(' ')[0]
        if first != name and len(first) >= 2 and first[0].isupper() and firsts[first.lower()] == 1:
            names.setdefault(first.lower(), first)
    return names


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    tablef, charf, out = sys.argv[1:]
    table = json.load(open(tablef, encoding='utf-8-sig'))
    strings = table.get('strings', table)
    names = names_of(charf)
    keys = []
    for k, text in strings.items():
        t = clean(text)
        if len(t) <= 40 and t.lower() in names:
            keys.append((int(k, 16), t))
    keys.sort()
    with open(out, 'w', encoding='utf-8', newline='\n') as fo:
        fo.write('# The names the game\'s conversations show their speakers by: "<name key> <name>" (the key a line of a\n'
                 '# conversation comes with). Only the names of VoiceCity.characters.txt\'s characters and the protagonists.\n'
                 '# Written by tools/build-data/speaker_names.py from the game\'s text tables.\n')
        for k, t in keys:
            fo.write('%08x %s\n' % (k, t))
    shown = len({t.lower() for _, t in keys})
    print(f'{len(keys)} keys of {shown} of the {len(names)} names (whole names and first names) -> {out}')


if __name__ == '__main__':
    main()
