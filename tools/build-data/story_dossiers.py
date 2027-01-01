"""Dossiers of the story's characters, from the game's own conversations: for each named speaker, the scenes it speaks
in as transcripts (its lines with the lines around them, in order) and who it talks with most. A language model reads a
dossier and writes the character's brief for VoiceCity.characters.txt (docs/data-files.md): who they are, how they talk,
what they are to Jason and to Lucia. Without a brief, a mission character the mod meets is a passer-by with an invented
name and trade. INSTRUCTIONS.txt in the output folder is what the model is told; give it a dossier with it.

The order of a scene comes from its recordings' names ("<block>_<line code>_<take>": the codes follow each other through
an exchange). Only the first take of a line is kept.

Usage: story_dossiers.py <dialogue_links.json> <english table.json> <story.idx> <out dir> [--min-lines 100] [--chars 60000]
       [--context 2] [--unnamed] [--models VoiceCity.pednames.txt]
(dialogue_links.json from `sixng dialogue-links`, the table from english_text.py, story.idx from make_story_refs.py: a
character needs a clip to be met as itself.)
--unnamed: the speakers the tables give no name too (their label is their voice id). --models: the ped model names (the
mods folder's VoiceCity.pednames.txt). A story voice's id is joaat of its voice name ("cal" -> f7550e55), so hashing the
model names finds some of the missing names ("cs_lori_heder" -> lori_heder); and each character is tied to the
models named after it (cs_cal; the player models for Jason and Lucia), by which the mod knows it in the world when the
game's memory does not say its voice. --context: the lines shown around each of the character's own.
Output: <out>/<label>.txt for each speaker with a clip and at least --min-lines lines, each at most --chars characters
long; <out>/index.tsv "<label><TAB><voice><TAB><lines><TAB><name from a model><TAB><models>"; <out>/INSTRUCTIONS.txt.
Run with python -I.

Then, with the model's answers (one JSON object a line, as INSTRUCTIONS.txt asks):
  story_dossiers.py --assemble <out dir> <briefs.jsonl>... <VoiceCity.characters.txt>
writes the characters file ("<voice>|<name>|<persona>|<relation>|<models>", docs/data-files.md). "If {you} is Jason, " becomes
"With Jason, ". A brief that breaks the rules (a "|", a persona that does not start with the name, a relation that names
neither {you} nor Jason nor Lucia) is left out and said; one with a word that tells an event ("killed", "arrested",
"betrayed") is kept and said, to be read. Read the briefs before using them: a model can take an alias for a surname, or
write a sound cue ("[laughs]") into a persona.

The steps, in the order main() runs them: read_subtitles, read_clips, read_links (the game's tables); pick_targets (whom
to write about); recover_names, match_models (what the ped models tell); write_index, dossier, write_instructions.
assemble() is the second run.
"""
import collections, difflib, json, os, re, sys

UNNAMED = re.compile(r'[0-9a-f]{8}')  # a speaker whose voice name the tables do not give: its label is the voice
WAVE = re.compile(r'^(.*)_([A-Z0-9]{4})_(\d\d)$')  # a recording's name: "<block>_<line code>_<take>"
# Words that tell an event: a brief with one is kept but said, to be read (the brief must not tell the story).
EVENT = re.compile(r'\b(killed|kills|murder\w*|died|dies|dead|death|arrest\w*|jail\w*|prison\w*|betray\w*|heist\w*|'
                   r'robbed|shot|escap\w*|turned on|double-cross\w*)\b', re.I)
# Words that make a model someone else than the character it is named after: cs_<name>_dad is not <name>.
OTHER = {'dad', 'mom', 'mum', 'father', 'mother', 'uncle', 'aunt', 'brother', 'sister', 'son', 'daughter', 'wife',
         'husband', 'assistant', 'driver', 'friend', 'bodyguard', 'guard', 'girlfriend', 'boyfriend', 'cousin', 'kid',
         'baby', 'child', 'double', 'corpse', 'dead', 'body'}
# The player models, for the protagonists when the other one walks beside you: label, a pattern of the model's name.
PLAYER_MODELS = (('jason', r'_player01_m_'), ('lucia', r'_player02_f_'))


def joaat(s):
    """The game's hash of a name: a story voice's id is joaat of its voice name ("cal" -> f7550e55). The plugin's
    text::joaat (plugin/text.h) is the same function."""
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11
    return (h + (h << 15)) & 0xffffffff


def flat(s):
    """A name with only its letters and digits, to compare names written differently ("dre_quan" = "drequan")."""
    return re.sub(r'[^a-z0-9]', '', s.lower())


def pretty(lab, named):
    """How a speaker is shown in a transcript: "andres_de_leon" -> "ANDRES DE LEON"; an unnamed voice by the name its
    model gave, if any (named: label -> voice name, from recover_names)."""
    return named.get(lab, lab).replace('_', ' ').upper()


# --- The game's tables ------------------------------------------------------------------------------------------------

def read_subtitles(path):
    """The English table (english_text.py): subtitle key "%08x" -> text."""
    return json.load(open(path, encoding='utf-8'))['strings']


def words(text, key):
    """A subtitle's words without the game's markup ("~z~", colours), or '' when the table lacks it."""
    t = text.get('%08x' % key)
    return re.sub(r'\s+', ' ', re.sub(r'~[^~]{0,40}~', ' ', t)).strip() if t else ''


def read_clips(path):
    """story.idx (make_story_refs.py): voice -> seconds of its clip. A voice with no clip cannot be met as itself."""
    clip = {}
    for l in open(path):
        p = l.split()
        if len(p) >= 3: clip[p[0]] = float(p[2])
    return clip


def read_links(path, text):
    """The game's conversation lines (`sixng dialogue-links`), as scenes. Returns
    blocks: block -> line code -> (label, words), the first take of each line (the codes give the order);
    loose: label -> words of its lines with no recording to place them by;
    voiceOf: label -> voice id "%08x"; count: label -> its lines, with or without words."""
    blocks = collections.defaultdict(dict)
    loose = collections.defaultdict(list)
    voiceOf, count = {}, collections.Counter()
    for x in json.load(open(path, encoding='utf-8'))['links']:
        s = x['speaker']; lab = s['label']; w = words(text, x['subtitle_key'])
        voiceOf.setdefault(lab, '%08x' % s['hash']); count[lab] += 1
        if not w: continue
        m = WAVE.match(x.get('audio', {}).get('wave', ''))
        if not m: loose[lab].append(w); continue
        blk, code, take = m.groups()
        if code not in blocks[blk] or take == '01': blocks[blk][code] = (lab, w)
    return blocks, loose, voiceOf, count


def pick_targets(count, voiceOf, clip, min_lines, unnamed):
    """The speakers to write a dossier for, most lines first: at least min_lines lines and a clip; named ones only,
    unless unnamed."""
    return [lab for lab, n in count.most_common() if n >= min_lines and (unnamed or not UNNAMED.fullmatch(lab))
            and clip.get(voiceOf[lab], 0) > 0]


# --- The ped models ---------------------------------------------------------------------------------------------------

def read_models(path):
    """The model names of VoiceCity.pednames.txt ("<key> <name>" a line)."""
    return [l.split()[1] for l in open(path, encoding='utf-8') if len(l.split()) > 1 and not l.startswith('#')]


def recover_names(allModels, targets, voiceOf):
    """The voice names the tables lack, found by hashing the model names: label -> voice name. A model is often named
    after the voice ("cs_lori_heder", "cs_lori_heder_02" -> voice "lori_heder")."""
    named = {}
    want = {int(voiceOf[l], 16): l for l in targets if UNNAMED.fullmatch(l)}
    for m in allModels:
        low = m.lower()
        stem = low[3:] if low.startswith('cs_') else low
        for c in {low, stem, re.sub(r'_\d\d$', '', stem)}:
            if joaat(c) in want: named[want[joaat(c)]] = c
    return named


def fits(stem, name):
    """Whether a cs_ model's stem may be the character's without being exactly its name: it adds words to the name
    (cs_<name>_<surname>, cs_<name>_<outfit>2), is a short form of it, holds it (cs_dj_<name>, not cs_<name>bodyguard)
    or is a letter off; never when the added words make it someone else (cs_<name>_dad)."""
    toks, nt = set(stem.split('_')), set(name.split('_'))
    fs, fn = flat(stem), flat(name)
    return (((nt <= toks and len(fn) >= 3) or (toks <= nt and len(fs) >= 4)
             or (len(fn) >= 6 and fn in fs and not any(o in fs.replace(fn, '') for o in OTHER))
             or (len(fn) >= 8 and difflib.SequenceMatcher(None, fn, fs).ratio() >= 0.9))
            and not (toks - nt) & OTHER)


def match_models(allModels, targets, named):
    """The models each character is found by in the world (characters.cpp, when the ped's voice cannot be read):
    label -> [model]. A cs_ model is a character's when its name is the character's: an exact match first ("cs_<name>"
    for <name>, not for <name>_<surname>), then a model only one character fits (fits()). A model two names fit
    (cs_<a>_<b>, characters a and b) goes to the only one of them that has no model yet. Jason and Lucia get the
    player models, never a cs_ one (cs_lucia_dad)."""
    models = {}
    cs = [m for m in allModels if m.lower().startswith('cs_')]
    who = {l: named.get(l, l) for l in targets if not UNNAMED.fullmatch(named.get(l, l))}
    exact, loose = collections.defaultdict(list), collections.defaultdict(set)
    for m in cs:
        stem = m[3:].lower()
        for l, n in who.items():
            if n in ('jason', 'lucia'): continue
            if flat(stem) == flat(n): exact[m].append(l)
            elif fits(stem, n): loose[m].add(l)
    for m in cs:
        ls = exact[m] or (list(loose[m]) if len(loose[m]) == 1 else [])
        if len(ls) == 1: models.setdefault(ls[0], []).append(m)
    for m in cs:
        if not exact[m] and len(loose[m]) > 1:
            free = [l for l in loose[m] if l not in models]
            if len(free) == 1: models[free[0]] = [m]
    for m in allModels:
        for l, rx in PLAYER_MODELS:
            if l in who and re.search(rx, m.lower()): models.setdefault(l, []).append(m)
    return models


# --- Writing the dossiers ---------------------------------------------------------------------------------------------

def write_index(out, targets, voiceOf, count, named, models):
    """index.tsv: "<label><TAB><voice><TAB><lines><TAB><name from a model><TAB><models>", what assemble() reads."""
    with open(os.path.join(out, 'index.tsv'), 'w', encoding='utf-8', newline='\n') as fi:
        for lab in targets:
            fi.write(f'{lab}\t{voiceOf[lab]}\t{count[lab]}\t{named.get(lab, "")}\t{",".join(models.get(lab, []))}\n')


def dossier(lab, blocks, loose, count, named, context, budget):
    """A character's dossier: a header (its name, how many lines and scenes, whom it talks with most), then its scenes,
    those it says most in first, each cut to its lines and `context` lines around each so that many fit in `budget`
    characters; then its lines with no scene (all of them when it has fewer than 3 scenes: every line helps)."""
    mine = []  # (block, its lines in order, how many are the character's)
    with_ = collections.Counter()
    for blk, lines in blocks.items():
        seq = [lines[c] for c in sorted(lines)]
        n = sum(1 for l, _ in seq if l == lab)
        if not n: continue
        for l, _ in seq:
            if l != lab: with_[l] += 1
        mine.append((blk, seq, n))
    mine.sort(key=lambda b: -b[2])
    parts, used = [], 0
    for blk, seq, n in mine:
        keep = set()
        for i, (l, _) in enumerate(seq):
            if l == lab: keep.update(range(max(0, i - context), min(len(seq), i + context + 1)))
        shown, last = [], -2
        for i in sorted(keep):
            if i != last + 1 and shown: shown.append('   ...')
            l, w = seq[i]; shown.append(f'{pretty(l, named)}: {w}'); last = i
        if len(shown) > 60: shown = shown[:60] + ['   ...']
        part = f'--- scene {blk}\n' + '\n'.join(shown) + '\n'
        if used + len(part) > budget: continue
        parts.append(part); used += len(part)
    extra = [w for w in loose[lab] if len(w) > 20 or len(mine) < 3][:40]
    me = pretty(lab, named)
    who = (f'{me} (the game\'s label "{lab}")' if not UNNAMED.fullmatch(lab) else
           f'{me} (label "{lab}"; the game\'s name for this voice: "{named[lab]}")' if lab in named else
           f'{me} (label "{lab}"; the game gives this speaker no name: other speakers so shown are unnamed too)')
    head = (f'CHARACTER: {who}\n'
            f'Lines in the game: {count[lab]}; scenes: {len(mine)}; scenes shown below: {len(parts)}.\n'
            f'Talks most with: ' + ', '.join(f'{pretty(l, named)} ({n})' for l, n in with_.most_common(8)) + '\n\n')
    tail = ('\n--- other lines of theirs (no scene)\n' + '\n'.join(f'{me}: {w}' for w in extra) + '\n') if extra else ''
    return head + ''.join(parts) + tail


def write_dossier(out, lab, text):
    with open(os.path.join(out, lab + '.txt'), 'w', encoding='utf-8', newline='\n') as fo:
        fo.write(text)


# What the model that writes the briefs is told (INSTRUCTIONS.txt). The rules on slurs and events are the user's.
INSTRUCTIONS = """Write the brief of one character of the game, from its dossier (transcripts of the scenes it speaks in). The mod
gives the brief to a language model that plays the character when the player, Jason or Lucia, stops to talk with them
in the street, outside any mission. The brief is all the model will know of them.

Write in English, plain and concrete. Give:
- name: what people call them in the scenes (a full name if the scenes give it, as it is spelled; "Dre'Quan Priest").
  A surname only when the character is called by it or gives it; a name used for someone posing as another is an alias.
  When the dossier gives the game's name for the voice ("lori_heder"), that is their name: "Lori Heder". When
  the game gives the speaker no name and nobody in the scenes names them, the name is a short role in title case, what
  a passer-by would call them: "Dock Worker", "Motel Clerk", "Security Guard".
- sex: man or woman, from how others speak of them.
- persona: one paragraph, 80 to 150 words, starting with the name: "<name>, a <man|woman> in <their> <age band if the
  scenes show it>: <trade or place in the world>." Then their temperament and what they care about, and how they talk:
  their manner, their kind of words (slang, swearing, formality, an accent the words show, pet names, a habit or two),
  how long they talk, whether they joke. End with "Manner: <a few words>." It must let the model sound like them.
  With few lines (under 30), write 40 to 80 words and nothing the lines do not show: their trade or place if the scenes
  show it, and how they talk. A guard in a mission is a guard: write who they are, not their part in the mission.
- relation: one to three sentences on what they are to Jason and to Lucia, written with {you} for the player's name.
  When the two differ, say both: "With Jason, ... With Lucia, ...". Say how they treat {you}: as a friend, a business
  contact, someone to look down on. Say who else they know that the player knows, if the scenes show it. Name the player
  ({you}, Jason, Lucia, he, she), never "you" or "the player". When the scenes do not show them knowing Jason or Lucia,
  say so: "They do not know {you}." (they meet a stranger).

No stage directions or sound cues ("[laughs]"): the brief describes, the model's words are spoken aloud. A slur only
where the character uses it a lot (one line in ten or more): name the word itself, never "a slur", so the model does
not pick another.

Never tell events. No deaths, arrests, betrayals, heists, jobs done, debts, twists, or anything that happens later: the
player may not be there yet in the story, and a meeting in the street is not a mission. Write who they are, not what
they did. Do not quote whole lines; a few words of their usual phrases are fine. No "|" character anywhere.

Answer with one JSON object per character, one per line:
{"label": "<the game's label>", "name": "...", "sex": "man|woman", "persona": "...", "relation": "..."}
"""


def write_instructions(out):
    with open(os.path.join(out, 'INSTRUCTIONS.txt'), 'w', encoding='utf-8', newline='\n') as fo:
        fo.write(INSTRUCTIONS)


# --- Assembling the characters file -----------------------------------------------------------------------------------

HEADER = ('# The story\'s characters, by voice: "<voice>|<name>|<persona>|<relation>|<models>" ({you}: the player\'s\n'
          '# name; models: the ped models it is found by when its voice cannot be read).\n'
          '# Written from the game\'s own conversations (tools/build-data/story_dossiers.py). Edit freely.\n')


def read_index(d):
    """index.tsv of a dossier folder: (label -> voice, label -> "model,model"), in the index's order."""
    voice, models = {}, {}
    for l in open(os.path.join(d, 'index.tsv'), encoding='utf-8'):
        f = l.rstrip('\n').split('\t')
        voice[f[0]] = f[1]
        if len(f) > 4 and f[4]: models[f[0]] = f[4]
    return voice, models


def check_brief(b, voice):
    """A brief (one JSON object of the model's answers) as (label, name, persona, relation, why): why is '' when the
    brief may be used, else the rule it breaks. Spaces are normalized; "If {you} is Jason, " becomes "With Jason, "
    ({you} becomes the player's name: it would read "If Jason is Jason")."""
    lab, name = b.get('label', ''), ' '.join(str(b.get('name', '')).split())
    persona, relation = ' '.join(str(b.get('persona', '')).split()), ' '.join(str(b.get('relation', '')).split())
    relation = re.sub(r'\b[Ii]f \{you\} is (Jason|Lucia), ', r'With \1, ', relation)
    why = ('no such character' if lab not in voice else 'a "|"' if '|' in name + persona + relation else
           'no name but the voice number' if re.search(r'\b[0-9A-Fa-f]{8}\b', name) else
           'the persona does not start with the name' if not persona.startswith(name.split()[0] if name else '\0') else
           'the relation names neither {you} nor Jason nor Lucia' if not re.search(r'\{you\}|\bJason\b|\bLucia\b', relation)
           else '')
    return lab, name, persona, relation, why


def assemble(d, briefs, dest):
    """Writes the characters file from the briefs (JSONL files; a later brief of a label replaces an earlier one), in
    the index's order, each line with its models. Says what it left out and what is to be read."""
    voice, models = read_index(d)
    got, bad, toRead = {}, 0, []
    for f in briefs:
        for l in open(f, encoding='utf-8-sig'):
            if not l.strip(): continue
            try: b = json.loads(l)
            except ValueError: print('not JSON in', f, ':', l[:80]); bad += 1; continue
            lab, name, persona, relation, why = check_brief(b, voice)
            if why: print(f'left out {lab}: {why}'); bad += 1; continue
            said = persona + ' ' + relation
            if EVENT.search(said):
                toRead.append(f'{lab}: ' + ', '.join(sorted(set(m.lower() for m in EVENT.findall(said)))))
            got[lab] = f'{voice[lab]}|{name}|{persona}|{relation}' + (f'|{models[lab]}' if lab in models else '')
    with open(dest, 'w', encoding='utf-8', newline='\n') as fo:
        fo.write(HEADER)
        for lab in voice:
            if lab in got: fo.write(got[lab] + '\n')
    if toRead: print(f'{len(toRead)} to read (a word that may tell an event):\n  ' + '\n  '.join(toRead[:40]) +
                     (f'\n  ... and {len(toRead) - 40} more' if len(toRead) > 40 else ''))
    print(len(got), 'characters written to', dest, f'({sum(1 for l in got if l in models)} with models)' +
          (f'; {bad} left out' if bad else ''))


# --- The command line -------------------------------------------------------------------------------------------------

def take_option(args, name, default=None):
    """Removes "name value" from args and returns the value (default when absent)."""
    if name not in args: return default
    i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v


def main(args):
    if args and args[0] == '--assemble':
        assemble(args[1], args[2:-1], args[-1])
        return
    min_lines = int(take_option(args, '--min-lines', '100')); budget = int(take_option(args, '--chars', '60000'))
    context = int(take_option(args, '--context', '2')); modelsf = take_option(args, '--models')
    unnamed = '--unnamed' in args
    if unnamed: args.remove('--unnamed')
    linksf, textf, idxf, out = args[:4]
    os.makedirs(out, exist_ok=True)

    text = read_subtitles(textf)
    clip = read_clips(idxf)
    blocks, loose, voiceOf, count = read_links(linksf, text)
    targets = pick_targets(count, voiceOf, clip, min_lines, unnamed)
    named, models = {}, {}
    if modelsf:
        allModels = read_models(modelsf)
        named = recover_names(allModels, targets, voiceOf)
        models = match_models(allModels, targets, named)
        print(f'{len(named)} voice names found from the models; {len(models)} characters with a model', file=sys.stderr)

    write_index(out, targets, voiceOf, count, named, models)
    for lab in targets:
        write_dossier(out, lab, dossier(lab, blocks, loose, count, named, context, budget))
    write_instructions(out)
    print(len(targets), 'dossiers in', out)


if __name__ == '__main__':
    main(sys.argv[1:])
