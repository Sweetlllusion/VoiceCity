#!/usr/bin/env python3
"""Personas v3: the same facts as v2 (measured sex, age decade, roles) plus a CHARACTER CARD drawn from decks, so that
a thousand pedestrians do not all come out as "terse, dismissive, quick to escalate".

Why v2 felt samey (measured on the 579 lines): 'dismissive' in 162, 'terse' 133, 'confrontational' 107, 'blunt' 90, with
only 20 surnames in rotation. Two causes: (1) the sample shown to the model was the SHORTEST line of each context family,
and the shortest lines of a street voice are "get lost" and "back off"; (2) the model had no material besides the lines,
so it filled the gap with the same adjectives. Over the whole repertoire the median voice is hostile in 14% of its
contexts (profile `hostile_share`), so the hostility was an artefact of the sampling, not of the voices.

v3 gives each voice, deterministically from its hash and spread evenly over the decks (the least used card first):
  * a baseline temperament picked from the bucket its measured hostile share falls in (calm / mixed / edgy),
  * a way of talking, something on their mind, how they act when pushed, and one concrete detail;
  * a name from a larger pool, unique across the library, in a pool that fits Spanish speakers when the voice speaks it.
The model only has to weave the card, the facts and a few lines into one or two sentences. Voices whose sex is
undecided get no name and no gendered word at all (the mod knows the ped's own sex). Local model only.

    python tools/dump-pipeline/voice-personas3.py --lines <mods>/VoiceCity.lines.txt --profiles <mods>/VoiceCity.voiceprofiles.jsonl \
        --base-url http://127.0.0.1:8089/v1 --key-file <file holding the server key> --model qwen \
        --out <mods>/VoiceCity.personas.txt [--limit N] [--workers 2] [--dry-run]
"""
import argparse, collections, hashlib, json, os, re, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module
base = import_module("voice-personas")
v2 = import_module("voice-personas2")

# --- names: Florida in the round (Cuban, Haitian, Black American, white 'Cracker', Jewish retirees, Brazilian, Vietnamese, Irish...)
MALE = """Ray Otis Curtis Hector Vince Manny Gus Terrance Lyle Duane Emmett Ruben Alonso Wendell Foster Desmond Buster Amos Cliff Ernie
Rudy Marcus Dante Julio Andre Carlos Tyrone Eddie Frankie Reggie Walt Leon Mateo Ivan Hugo Silas Nico Raul Theo Boone Cal Jerome
Lamar Percy Darnell Ulises Esteban Gilbert Harlan Mose Dwight Alvaro Roque Tito Wes Barry Clay Floyd Odell Sal Lionel Quincy Bryce
Dominic Stanley Rafael Omar Kareem Ignacio Pete Chad Trent Jamal Rolando Dewey Armando Nestor Cyrus Elias Gordon Jean-Marc Wilfrid
Yosef Murray Irv Sheldon Thiago Caio Anh Binh Declan Seamus Kyle Cody Dale Tucker Hank Everett Lucio Pedro Orlando Ángel Efrain
Bertrand Fitz Rashad Malik Devonte Tobias Warren Nate Lenny Gil Mort Abe Joaquin Santiago Felipe Leandro Marlon Calvin Rex""".split()
FEMALE = """Marla Nadia Wanda Yolanda Doreen Pilar Rosalind Beva Consuela Shayla Petra Gretchen Maribel Charmaine Yvette Loretta Corinne Dahlia
Renata Sylvia Maeve Tasha Lucinda Mercedes Camila Imani Dolores Bernice Odalys Keisha Marisol Noemi Priya Tamika Lourdes Flora Ingrid
Zaida Gloria Ximena Denise Latoya Ines Rochelle Vera Magda Aaliyah Fatima Leticia Brenda Alma Celeste Dessa Opal Paloma Raquel Selena
Trina Willa Angie Bianca Chloe Dani Esme Gisele Hattie Jolene Kiki Luz Mabel Nia Olive Rosa Tess Una Marie-Claude Fabienne Ghislaine
Sadie Bev Shirley Estelle Gladys Rhoda Thuy Linh Mai Fernanda Larissa Beatriz Siobhan Colleen Kayla Brittany Tiffani Dot Verna Odessa
Maxine Jasmine Ebony Yesenia Xiomara Dayana Katia Mirta Ofelia Graciela Nereida Tula Lupe Eunice Phyllis Lorna Rita""".split()
HISP_M = set("Manny Hector Julio Alonso Ruben Alvaro Roque Tito Ulises Esteban Ignacio Rolando Armando Nestor Mateo Raul Rafael Lucio Pedro Orlando Ángel Efrain Joaquin Santiago Felipe Leandro Thiago Caio Carlos Ivan Hugo Nico".split())
HISP_F = set("Pilar Consuela Maribel Mercedes Camila Dolores Odalys Marisol Noemi Lourdes Zaida Ximena Ines Magda Leticia Paloma Raquel Luz Rosa Fernanda Larissa Beatriz Yesenia Xiomara Dayana Katia Mirta Ofelia Graciela Nereida Lupe Gloria Alma".split())
SURN = """Castillo Briggs Okafor Delgado Whitfield Pruitt Nguyen Alvarez Booker Kowalski Fontaine Reyes Vance Odom Salazar Hargrove Mendez
Tillman Beaumont Cruz Doyle Estrada Ferreira Gaines Holloway Ibarra Jessup Kline Lopez Marsh Navarro Ortiz Pike Quintero Rhodes Soto Tran
Underwood Vega Whitaker Yates Zamora Banks Cole Dixon Ellis Frost Greer Hale Irving Joyner Knox Baptiste Jean-Louis Pierre Cadet Toussaint
Goldfarb Rosenthal Katz Shapiro Brennan Gallagher O'Dell McCready Pettigrew Tuttle Cobb Skaggs Bellamy Lafleur Sims Tubbs Mabry Rucker
Pham Le Vo Duarte Moreira Teixeira Sandoval Pacheco Mora Acosta Arroyo Batista Carrillo Dominguez Espinosa Figueroa Guerrero Hidalgo
Lugo Machado Nieves Olivera Paredes Quesada Rosario Segura Trujillo Urrutia Valdes Zayas Abbott Barlow Crenshaw Dunleavy Eubanks
Fairchild Gilliam Haskell Ingram Jarrett Kimbrough Lockhart Maddox Nesbitt Ogden Prescott Rainey Stroud Thibodeaux Upchurch Vickers""".split()

# --- decks. Each card is a fragment the model weaves in; all are plain facts about a person, none is an adjective list.
CALM = ["unhurried and generous with their time", "wry, finds most things a little funny", "warm and chatty, treats strangers as regulars",
        "tired in a patient way", "cheerful in the stubborn manner of someone who decided to be", "shy, answers a half-beat late",
        "dreamy, half somewhere else", "formal and polite to the point of being stiff", "nosy in a friendly way", "gentle, apologises for existing",
        "laid-back to the edge of falling asleep", "earnest, takes every question seriously", "mild and slightly anxious, hates conflict",
        "proud and quietly dignified", "playful, teases people they like", "philosophical, drifts toward big questions"]
MIXED = ["sarcastic but not unkind", "guarded until you have earned their trust", "restless, always looking past you", "world-weary, has heard every story",
         "gossipy and a little conspiratorial", "easily flustered, then embarrassed about it", "suspicious of anyone who is too friendly",
         "bossy in a way they think is helpful", "bitter about the city but loyal to their block", "jumpy, startles at sudden noises",
         "vain, checks their reflection in every window", "overly confident and usually wrong", "melancholy, sighs between sentences",
         "talkative when nervous, silent when comfortable", "a bit of a snob about taste", "dry-humoured, delivers the joke deadpan"]
EDGY = ["short fuse that burns out as fast as it lights", "intimidating on purpose, soft underneath", "swaggering, performs toughness for an audience",
        "paranoid, convinced someone is always watching", "mean when cornered, charming otherwise", "hot-headed but quick to apologise",
        "menacing in a quiet, patient way", "loud because they were never listened to", "territorial about their corner",
        "bitterly funny, insults as affection", "twitchy and hard to read", "proud and easily insulted", "grudge-keeper, remembers everything"]
HABIT = ["calls everyone by a nickname", "answers a question with a question", "trails off mid-sentence", "peppers speech with sports metaphors",
         "says 'listen' before every point", "quotes their mother", "tells small lies for no reason", "hums or whistles between words",
         "uses a lot of slang older than the listener", "speaks in short bursts and long silences", "counts things on their fingers while talking",
         "ends statements with 'you know what I mean'", "gives directions to places that don't exist", "uses formal words in casual places",
         "laughs at their own jokes first", "repeats the last word the other person said", "swears creatively rather than often",
         "slips into Spanish or Creole when excited", "talks about the weather as a safe subject", "narrates their own actions aloud",
         "sprinkles in old pop-song lines", "whispers the important part", "gestures so much they need space", "never uses names, only 'friend'",
         "mixes up well-known sayings", "asks about your shoes, your car, your watch", "tells you the time whether you asked or not"]
CONCERN = ["saving up for a boat they'll never buy", "worried about a sick dog", "trying to quit smoking, badly", "running a fantasy-football league",
           "has a feud with their landlord", "is studying for a night-school exam", "owes money to a cousin", "waiting for a call that isn't coming",
           "just broke up and isn't talking about it", "has a side hustle selling something small", "wants to be famous online",
           "swears the neighbourhood was better ten years ago", "is training for a half-marathon", "has a daughter starting school",
           "cares for a mother who forgets things", "is convinced the heat is getting worse every year", "is hung over and pretending not to be",
           "is fixing up an old car in their spare time", "writes songs nobody has heard", "has a lottery ticket they check hourly",
           "is saving for a move out of state", "dreams of owning a food truck", "has a bad knee and a long walk ahead",
           "is hiding a small embarrassing hobby (a hobby, not a look)", "is trying to get a friend a job", "holds a grudge against the local pigeons",
           "is learning English from television", "is planning a surprise party", "is behind on rent and cheerful about it",
           "believes they've seen a celebrity here before", "keeps losing their keys", "has been awake since the night before"]
PUSHED = ["goes quiet and watchful", "makes a joke to take the heat out", "calls a cousin who 'knows people'", "pleads and offers a deal",
          "squares up and talks louder", "walks away without a word", "pretends not to understand", "threatens, but never follows through",
          "stalls until someone else shows up", "turns icily polite", "gets flustered and over-explains", "gets sentimental and tells a story"]
SYSTEM = (
    "You write character notes for a game about street encounters in a sunny American crime city (Vice City, Florida). "
    "You get FACTS about ONE pedestrian (true: measured from the voice actor's recordings) and a CHARACTER CARD of "
    "specifics. Write that pedestrian as ONE or TWO sentences, 28 to 45 words, no quotes: first the given name (when there is "
    "one), what they are (age decade and trade or situation from the facts), then a vivid, specific portrait that weaves in "
    "the card's temperament, way of talking, what is on their mind and how they react when pushed. Describe only manner, speech, habits, worries and history: NEVER appearance, clothing, accessories, body, hair, scars, tattoos or smell, because the same voice is heard coming out of different-looking people. "
    "Be concrete and a little funny or touching; avoid generic adjectives, and vary how you phrase the reaction (never write cornered or pressed). NEVER use these words: dismissive, terse, blunt, "
    "curt, clipped, confrontational, volatile, reactive, brusque, abrasive, quick to escalate, quick to snap. "
    "Use only the pronouns of the stated sex; if no sex is given use no pronouns or gendered words and no name. "
    "The sample lines are only for vocabulary and language (e.g. Spanish): do not make the person hostile because of them. "
    "Example: 'Ray Castillo, a bartender in his fifties: wry and unhurried, calls every customer chief, worries over a sick "
    "beagle, and turns icily polite when pushed.'")

_TONE = "cornered|pressed|corners?|dismissive|terse|blunt|curt|clipped|confrontational|volatile|reactive|brusque|abrasive|escalat\\w*"
# Looks are not the voice's to give: the same voice comes out of differently-dressed, differently-built people.
_LOOKS = ("sunglasses|hats?|caps?|chains?|jerseys?|tattoos?|scars?|limp|hands|eyebrows?|lanyard|rings|flip-flops|toothpick|headphones|"
          "crucifix|tan line|bandaged|wears?|wearing|worn|smells?|haircut|hair|beard|tall|stocky|skinny|dressed|outfit|jewelry|"
          "tote bag|cracked|paint-stained|gold|faded|eyes|jaw|grin|frown|smile|wrinkled|sunburn\\w*|glasses|boots|shirt|jacket")
BAN = re.compile(r"\b(%s|%s)\b" % (_TONE, _LOOKS), re.I)
GENDER = re.compile(r"\b(he|his|him|she|her|hers|man|woman|guy|girl|lady|gentleman|boy|mother|father|mom|dad|waitress|waiter|male|female)\b", re.I)


def ask(a, key, system, user, tries=3):
    import urllib.request
    body = json.dumps({"model": a.model, "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}],
                       "temperature": 0.9, "top_p": 0.95, "max_tokens": 150, "chat_template_kwargs": {"enable_thinking": False}}).encode()
    for t in range(tries):
        try:
            req = urllib.request.Request(a.base_url.rstrip("/") + "/chat/completions", data=body,
                                         headers={"Authorization": "Bearer " + key, "Content-Type": "application/json"})
            with urllib.request.urlopen(req, timeout=120) as r:
                j = json.loads(r.read())
            s = j["choices"][0]["message"]["content"].strip().strip('"').replace("\n", " ")
            return re.sub(r"\s+", " ", re.sub(r"<think>.*?</think>", "", s, flags=re.S)).strip()
        except Exception as e:
            if t == tries - 1: print("  request failed:", str(e)[:100], file=sys.stderr)
            time.sleep(1.5 * (t + 1))
    return None


def h32(*parts):
    return int(hashlib.sha1("|".join(map(str, parts)).encode()).hexdigest(), 16)


class Dealer:
    """Cards spread evenly: of the cards least used so far, the one the voice's hash lands on."""
    def __init__(self):
        self.used = collections.defaultdict(collections.Counter)
        self.lock = threading.Lock()

    def draw(self, deck_name, deck, voice, salt=""):
        with self.lock:
            c = self.used[deck_name]
            lo = min(c[i] for i in range(len(deck)))
            pool = [i for i in range(len(deck)) if c[i] == lo]
            i = pool[h32(voice, deck_name, salt) % len(pool)]
            c[i] += 1
            return deck[i]


def pick_name(voice, sex, spanish, taken):
    names = FEMALE if sex == "female" else MALE
    hisp = HISP_F if sex == "female" else HISP_M
    h = h32(voice, "name")
    pool = [n for n in names if (n in hisp)] if spanish > 0.08 and h % 3 else names
    if not pool: pool = names
    for k in range(len(pool) * len(SURN)):
        n = "%s %s" % (pool[(h + k) % len(pool)], SURN[(h // 11 + k * 7) % len(SURN)])
        if n not in taken:
            taken.add(n)
            return n
    return pool[h % len(pool)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lines", required=True); ap.add_argument("--profiles", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--base-url", required=True); ap.add_argument("--model", required=True)
    ap.add_argument("--key", default=""); ap.add_argument("--key-file", default="")
    ap.add_argument("--limit", type=int, default=0); ap.add_argument("--workers", type=int, default=2)
    ap.add_argument("--sample", type=int, default=5); ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--redo-all", action="store_true")
    a = ap.parse_args()
    key = a.key or (open(os.path.expanduser(a.key_file)).read().strip() if a.key_file else "")
    prof = {}
    for l in open(a.profiles, encoding="utf-8"):
        d = json.loads(l); prof[d["voice"]] = d
    voices = base.parse_lines(a.lines)
    old = {}
    if os.path.exists(a.out):
        for l in open(a.out, encoding="utf-8", errors="replace"):
            if "\t" in l and not l.startswith("#"):
                v, t = l.rstrip("\n").split("\t", 1); old[v.lower()] = t
    side = a.out + ".v3"
    done = set(open(side).read().split()) if os.path.exists(side) else set()
    todo = [v for v in sorted(voices) if v in prof and (a.redo_all or v not in done)]
    if a.limit: todo = todo[:a.limit]
    print("%d voices with subtitles and a profile; %d to write" % (sum(1 for v in voices if v in prof), len(todo)))
    taken, lock, out, deal = set(), threading.Lock(), dict(old), Dealer()
    # names are dealt in a fixed pass so that a rerun gives the same names whatever the thread timing
    names = {}
    for v in sorted(voices):
        p = prof.get(v)
        if p and p.get("sex") in ("male", "female"):
            names[v] = pick_name(v, p["sex"], p.get("spanish") or 0, taken)

    def work(v):
        p = prof[v]; sex = p.get("sex") if p.get("sex") in ("male", "female") else None
        hs = p.get("hostile_share") or 0
        temper = deal.draw("calm" if hs < 0.08 else "mixed" if hs < 0.22 else "edgy", CALM if hs < 0.08 else MIXED if hs < 0.22 else EDGY, v)
        card = [("Temperament", temper), ("Way of talking", deal.draw("habit", HABIT, v)), ("On their mind", deal.draw("concern", CONCERN, v)),
                ("When pushed", deal.draw("pushed", PUSHED, v))]
        facts = []
        if sex: facts += ["Name: " + names[v], "Sex: " + sex]
        else: facts += ["Sex: not known (use no name and no gendered words)"]
        if p.get("age"): facts.append("Age: " + v2.age_words(p["age"]))
        if p.get("roles"): facts.append("Kind of voice (from its recorded repertoire): " + ", ".join(p["roles"]))
        if (p.get("spanish") or 0) > 0.08: facts.append("Sometimes speaks Spanish")
        if (p.get("profanity") or 0) > 0.3: facts.append("Swears a fair amount")
        lines = "\n".join('- "%s"' % t for _, t in base.sample(voices[v], a.sample))
        user = "FACTS:\n" + "\n".join("- " + f for f in facts) + "\n\nCHARACTER CARD:\n" + "\n".join("- %s: %s" % c for c in card) + "\n\nSample lines (vocabulary only):\n" + lines
        if a.dry_run:
            print(user); return
        for attempt in range(4):
            s = ask(a, key, SYSTEM, user)
            if not s: continue
            s = re.sub(r"\s*[\u2013\u2014]\s*", ", ", s).replace("\u2019", "'").replace("\u201c", '"').replace("\u201d", '"').replace("\u2026", "...")
            if re.search(r"[^\x20-\x7e]", s): s = s.encode("ascii", "ignore").decode()  # the mod's text path is plain ASCII
            if sex and not s.lower().startswith(names[v].split()[0].lower()): continue
            if sex and not v2.consistent(s, sex): continue
            if not sex and GENDER.search(s): continue
            if BAN.search(s) or not 18 <= len(s.split()) <= 60: continue
            with lock:
                out[v] = s; print(v, s, flush=True)
                open(side, "a").write(v + "\n")
            return
        print(v, "no usable answer", flush=True)

    ts = []
    for v in todo:
        t = threading.Thread(target=work, args=(v,)); t.start(); ts.append(t)
        while sum(1 for x in ts if x.is_alive()) >= a.workers: time.sleep(0.05)
        if a.dry_run and len(ts) >= 2: break
    for t in ts: t.join()
    if not a.dry_run:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("# Voice City personas: one per voice, from the voice's measured sex/age/role plus a character card (tools/voice-personas3.py).\n")
            f.write("# <voice 8 hex>\\t<persona>. voices::personaOf reads it; a ped whose voice is known uses it.\n")
            for v in sorted(out): f.write("%s\t%s\n" % (v, out[v]))


if __name__ == "__main__":
    main()
