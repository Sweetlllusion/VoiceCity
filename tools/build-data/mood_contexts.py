"""Sorts the game's speech contexts by the manner their lines are said in, for make_refs.py --moods. A language model
(any OpenAI-style chat API) reads each context's name and a few of its lines and names one manner:

  friendly flirty amused excited neutral bored sad wary annoyed angry scared

or `mixed` when its lines are said in clearly different manners, or `none` when its takes are no use as a sample of a
person's everyday voice (a radio or a loudspeaker, singing, sounds without words, a drunk or a whisper). The plugin
speaks a line in the clip of its mood (docs/voice.md). A context's name says how it was meant to be said only now and
then ("thanks_wary"); its lines say it for most of the game's 6 000. Some names keep a context out whatever the model
says: police radio, vocal effects, a drunk, a whisper; and for excited, a fight, a chase or the police.

With --takes, the takes of the `mixed` contexts are then read one by one (those make_refs.py could use: 0.8 to 6 s, two
words or more), and get lines "<bank>:<take id><TAB><manner>" that make_refs.py puts before their context's.

With --check, every other take make_refs.py could use is checked against its context's manner: a context says how it
was meant, not what each line says, and an amused context holds a threat now and then, a bored one an insult. A clone
copies its clip's words as well as their sound, so a line that does not fit gets "none" (it was still said in its
context's manner, so it is not moved to another one). For friendly, flirty, amused, excited, bored and sad, a line fits
only when its own words sound that way: those are rare, and a voice with no clip of one falls back on the nearest it has.
For the others, a line fails only when its words clearly belong to another manner. Some 240 000 takes: about 9 million
tokens.

Usage: mood_contexts.py <takes.jsonl> <out.tsv> [--takes] [--check] [--base-url https://api.deepseek.com/v1]
                        [--model deepseek-chat] [--key-env DEEPSEEK_API_KEY] [--batch 40] [--jobs 4]
Output: "<ctx><TAB><manner>" per context. Resumable: what the output already has is not asked again. Run with python -I.

The steps, in the order main() runs them: sort_contexts, then sort_takes (--takes) and check_takes (--check), each
asking through Answers.ask_all; then keep_fights_out over the whole file.
"""
import json, os, re, sys, threading, time, urllib.request
from concurrent.futures import ThreadPoolExecutor

MANNERS = ['friendly', 'flirty', 'amused', 'excited', 'neutral', 'bored', 'sad', 'wary', 'annoyed', 'angry', 'scared']
# What the model is told, for every request.
GUIDE = """Each item is a speech context of a video game's pedestrians: its name, then lines recorded for it by different
voice actors. Say in which manner its lines are spoken, one of:
friendly: pleasant, kind, polite, glad, grateful (greetings, thanks, agreeing, helping)
flirty: flirting, seductive, suggestive, hitting on someone, compliments on looks, catcalls, a dancer luring a client
amused: laughing, joking, playful teasing, light mockery, irony
excited: joy and enthusiasm: cheering, thrilled, hyped, celebrating (urgency is not excitement: orders, alarms and
shouts in a chase, a raid or a fight are angry, annoyed, scared or none)
neutral: plain, matter-of-fact, small talk, a story told evenly, ordinary questions
bored: bored, uninterested, tired, flat, dismissive without heat
sad: sad, upset, disappointed, gloomy, crying, sorry for oneself (not physical pain)
wary: suspicious, cautious, nervous, uneasy, guarded
annoyed: irritated, impatient, exasperated, complaining, telling someone off without rage
angry: furious, shouting in anger, insulting, threatening, picking a fight
scared: frightened, panicking, begging, fleeing, crying for help
mixed: the lines are clearly said in different manners
none: no use as a sample of a person's everyday voice: police or radio dispatch, a radio, a phone's or a loudspeaker's
sound, an announcement, singing, sounds rather than words (grunts, screams, breaths, laughter alone), cries of pain, a
drunk's slurred speech, a whisper, orders shouted in a chase, a raid or a gunfight
Judge by how the lines would be said, the name helping. Answer with a JSON object mapping each item's number to its
manner, and nothing else."""
# Before the items of --takes and of --check.
TAKES_HEAD = 'Here each item is a single line, after its context\'s name: say the manner of that line (never mixed).\n\n'
CHECK_HEAD = ("Now each item is one line, after the manner its context was recorded in and the context's name. For these, "
              "answer yes or no instead of a manner.\n"
              "For friendly, flirty, amused, excited, bored and sad: yes only when the words themselves sound that way. "
              "Friendliness is warmth, not orders, alarms or a fight; flirting is charm or desire; amusement is a joke or a "
              "laugh, not an insult or a threat; excitement is joy, not an alarm, a fight or pain; boredom is flat or "
              "indifferent, not angry; sadness is sorrow or disappointment, not pain, fear or rage.\n"
              "For neutral, wary, annoyed, angry and scared: no only when the words clearly belong to another manner (joy or "
              "a compliment among annoyed or angry lines). A plain line there is still yes: the voice carries the manner.\n"
              "A line in another language than English is no.\n\n")

# Spanish said in a take (speech-to-text writes it as it is heard): a clip of it gives the English clone an accent.
SPANISH = re.compile(r"\b(que|por|pero|esto|eso|para|est[aá]s?|aqu[ií]|vamos|mira|oye|dios|mierda|co[ñn]o|pendej\w*|"
                     r"chingad\w*|carajo|usted|nada|bueno|gracias|hermano|mujer|hombre|qu[eé]|c[oó]mo|d[oó]nde|tengo|"
                     r"tienes|vete|ahora|todo|nunca|algo|ella|ellos|mi|tu|el|los|las|una|del|con|muy|s[ií])\b", re.I)
# Kept out by their names, whatever their lines say: the model sorts a police radio call by its feelings, and a clip of
# them would put the radio's clipped delivery, a slur or a whisper into every line said in that mood.
NONE = re.compile(r'dispatch|air_unit|(^|_)atc_|(^|_)gps_|megaphone|radio|vocal_fx|drunk|whisper|mutter|under_breath|'
                  r'(^|_)(sing|sings|singing|hum|humming)(_|$)')
# Joy is not the rush of a fight: the model calls "Subject down!", a melee's cheering or "Over there!" excited, and the
# loudest of them would be the clip of a passer-by delighted to meet you. An excited context (or take of one) named for a
# fight, a chase or the police is kept out (keep_fights_out).
FIGHT = re.compile(r'combat|melee|fight|subject|suspect|arrest|intruder|(^|_)heli|chase|threaten|taunt|goad|reload|shoot|'
                   r'open_fire|(^|_)gun|armed|hostage|robber|breach|lock_it_down|target|backup|support|i_hit|spotted|'
                   r'call_out|call_for|visual|(^|_)cover|attack')


def spanish(x):
    return bool(re.search(r'[ñáéíóú¿¡]', x)) or len(SPANISH.findall(x)) >= 2


def usable(t):
    """Whether make_refs.py --moods could pick this take: 0.8 to 6 s, two words or more, English, nothing unsaid."""
    return 0.8 <= t['secs'] <= 6.0 and len(t['text'].split()) >= 2 and not spanish(t['text']) and \
        not re.search(r'[\[\(\*]|\bahh+\b|\.\.\.|in spanish', t['text'], re.I)


def samples(ts, n=6):
    """A few lines of a context for the model: of different voices, preferring ones of a few words, never the same words
    twice."""
    seen, voices, got = set(), set(), []
    for t in sorted(ts, key=lambda t: (not (2 <= len(t['text'].split()) <= 25), t['voice'], t['take'])):
        w = re.sub(r'\W+', ' ', t['text'].lower()).strip()
        if not w or w in seen or (t['voice'] in voices and len(voices) < n): continue
        seen.add(w); voices.add(t['voice']); got.append(t['text'].strip()[:140])
        if len(got) >= n: break
    return got


def named(k, a):
    """An answer that is a manner (or mixed, or none), else None: the item is asked again on the next run."""
    return a if a in MANNERS or a in ('mixed', 'none') else None


def take_key(t):
    return f"{t['bank']}:{t['id']}"


class Chat:
    """An OpenAI-style chat API, asked with GUIDE as the system message; counts the tokens a run costs."""

    def __init__(self, base, model, key):
        self.base, self.model, self.key = base, model, key
        self.tokens = [0, 0]  # in, out
        self.lock = threading.Lock()

    def ask(self, prompt):
        """The model's JSON answer as {item number: answer, lower case}; {} after four failed tries."""
        body = json.dumps({'model': self.model, 'temperature': 0, 'response_format': {'type': 'json_object'},
                           'messages': [{'role': 'system', 'content': GUIDE}, {'role': 'user', 'content': prompt}]}).encode()
        for attempt in range(4):
            try:
                r = urllib.request.urlopen(urllib.request.Request(self.base + '/chat/completions', body, {
                    'Content-Type': 'application/json', 'Authorization': 'Bearer ' + self.key}), timeout=180)
                got = json.loads(r.read())
                use = got.get('usage') or {}
                with self.lock: self.tokens[0] += use.get('prompt_tokens', 0); self.tokens[1] += use.get('completion_tokens', 0)
                text = got['choices'][0]['message']['content']
                text = re.sub(r'^```(json)?|```$', '', text.strip()).strip()
                return {str(k): str(v).strip().lower() for k, v in json.loads(text).items()}
            except Exception as e:
                if attempt == 3: print('ERR', type(e).__name__, str(e)[:200], flush=True); return {}
                time.sleep(3 * (attempt + 1))


class Answers:
    """The output file: "<key><TAB><manner>" a line, a context's name or a take's "<bank>:<id>" as the key. done holds
    what it has (read at start, so a run resumes), and each answer is appended as it comes."""

    def __init__(self, out, chat, batch, jobs):
        self.out, self.chat, self.batch, self.jobs = out, chat, batch, jobs
        self.done = {}
        if os.path.exists(out):
            for l in open(out, encoding='utf-8'):
                if '\t' in l: k, m = l.rstrip('\n').split('\t'); self.done[k] = m
        self.lock = threading.Lock()
        self.fo = open(out, 'a', encoding='utf-8', newline='\n')

    def put(self, k, m):
        self.fo.write(f'{k}\t{m}\n'); self.done[k] = m

    def ask_all(self, items, head, what, accept=named):
        """items: [(key, text for the model)], asked `batch` at a time on `jobs` threads, after `head`. Writes each answer
        accept(key, answer) takes."""
        chunks = [items[i:i + self.batch] for i in range(0, len(items), self.batch)]
        got = [0]

        def one(chunk):
            answer = self.chat.ask(head + '\n\n'.join(f'{i + 1}. {txt}' for i, (_, txt) in enumerate(chunk)))
            with self.lock:
                for i, (k, _) in enumerate(chunk):
                    m = accept(k, answer.get(str(i + 1), ''))
                    if m: self.put(k, m); got[0] += 1
                self.fo.flush()
                if got[0] % 2000 < self.batch or got[0] == len(items): print(f'{what}: {got[0]} of {len(items)}', flush=True)
        with ThreadPoolExecutor(max_workers=self.jobs) as pool: list(pool.map(one, chunks))

    def close(self):
        self.fo.close()


def read_takes(path):
    """takes.jsonl (transcribe_banks.py, game_text.py): context -> its takes."""
    byCtx = {}
    for l in open(path, encoding='utf-8-sig'):
        if l.strip():
            t = json.loads(l); byCtx.setdefault(t['ctx'], []).append(t)
    return byCtx


def sort_contexts(byCtx, ans):
    """Each context's manner, from its name and a few of its lines. One with no words, or whose name NONE matches, is
    none without asking."""
    todo = []
    for c in sorted(byCtx):
        if c in ans.done: continue
        lines = samples(byCtx[c])
        if not lines or NONE.search(c): ans.put(c, 'none'); continue
        todo.append((c, c + '\n' + '\n'.join('   "' + x + '"' for x in lines)))
    print(len(byCtx), 'contexts,', len(todo), 'to ask', flush=True)
    ans.ask_all(todo, '', 'contexts')


def sort_takes(byCtx, ans):
    """--takes: each usable take of a mixed context, by its own words."""
    todo = [(take_key(t), f"{c}: \"{t['text'].strip()[:200]}\"") for c, ts in sorted(byCtx.items()) if ans.done.get(c) == 'mixed'
            for t in ts if usable(t) and take_key(t) not in ans.done]
    print(len(todo), 'takes of mixed contexts to ask', flush=True)
    ans.ask_all(todo, TAKES_HEAD, 'takes')


def check_takes(byCtx, ans):
    """--check: each usable take of a sorted context against its context's manner; one that does not fit is none."""
    manners, todo = {}, []
    for c, ts in sorted(byCtx.items()):
        cm = ans.done.get(c)
        if cm not in MANNERS or (cm == 'excited' and FIGHT.search(c)): continue
        for t in ts:
            k = take_key(t)
            if usable(t) and k not in ans.done: manners[k] = cm; todo.append((k, f"{cm} | {c}: \"{t['text'].strip()[:200]}\""))
    print(len(todo), "takes to check against their context's manner", flush=True)
    ans.ask_all(todo, CHECK_HEAD, 'checked', lambda k, a: manners[k] if a == 'yes' else 'none' if a == 'no' else None)


def keep_fights_out(byCtx, done, out):
    """An excited context or take named for a fight, a chase or the police (FIGHT) becomes none. Over the whole file,
    so a resumed run gets it too; the file is rewritten when anything changed."""
    ctxOf = {take_key(t): c for c, ts in byCtx.items() for t in ts}
    fixed = 0
    for k, m in done.items():
        if m == 'excited' and FIGHT.search(ctxOf.get(k, k)): done[k] = 'none'; fixed += 1
    if fixed:
        with open(out + '.new', 'w', encoding='utf-8', newline='\n') as fn:
            for k, m in done.items(): fn.write(f'{k}\t{m}\n')
        os.replace(out + '.new', out)
        print(fixed, 'excited contexts or takes of a fight or the police kept out')


def take_option(args, name, default=None):
    """Removes "name value" from args and returns the value (default when absent)."""
    if name not in args: return default
    i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v


def main(args):
    base = take_option(args, '--base-url', 'https://api.deepseek.com/v1').rstrip('/')
    model = take_option(args, '--model', 'deepseek-chat')
    key = os.environ.get(take_option(args, '--key-env', 'DEEPSEEK_API_KEY'), '')
    batch = int(take_option(args, '--batch', '40')); jobs = int(take_option(args, '--jobs', '4'))
    perTake, check = '--takes' in args, '--check' in args
    for a in ('--takes', '--check'):
        if a in args: args.remove(a)
    takesf, out = args[:2]

    byCtx = read_takes(takesf)
    chat = Chat(base, model, key)
    ans = Answers(out, chat, batch, jobs)
    sort_contexts(byCtx, ans)
    if perTake: sort_takes(byCtx, ans)
    if check: check_takes(byCtx, ans)
    ans.close()
    keep_fights_out(byCtx, ans.done, out)

    count = {}
    for k, m in ans.done.items():
        if ':' not in k: count[m] = count.get(m, 0) + 1
    print('contexts:', ' '.join(f'{m} {n}' for m, n in sorted(count.items(), key=lambda x: -x[1])))
    print(f'tokens: {chat.tokens[0]} in, {chat.tokens[1]} out')


if __name__ == '__main__':
    main(sys.argv[1:])
