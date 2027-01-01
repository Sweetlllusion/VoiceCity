#!/usr/bin/env python3
"""Personas v2: one line per voice, written with the voice's measured SEX, AGE and ROLE as facts.

Why a v2: voice-personas.py picked first names from one mixed list in order and passed the sex only for the 26 voices the
game had confirmed, so 209 of the 384 personas with gendered words (54%) described the wrong sex for the voice
("Yolanda ... her thirties" for a man). The facts now come from voice-profiles (the audeering age-gender model on the voice's
own takes, checked 26/26 against the game's own table), names are drawn per sex, and every answer is checked for pronouns
of the wrong sex before it is written. Meant for a LOCAL model (llama-server on 127.0.0.1): game lines never leave the PC.

    python tools/dump-pipeline/voice-personas2.py --lines <mods>/VoiceCity.lines.txt --profiles <mods>/VoiceCity.voiceprofiles.jsonl \
        --base-url http://127.0.0.1:8089/v1 --key-file <file holding the server key> --model <name> \
        --out <mods>/VoiceCity.personas.txt [--limit N] [--workers 2] [--redo-all]

Resumable: voices written by this tool are listed in <out>.v2 and skipped (unless --redo-all); the rest are redone.
"""
import argparse, hashlib, json, os, re, sys, threading, time, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module
base = import_module("voice-personas")   # parse_lines, sample

MALE = """Ray Otis Curtis Hector Vince Manny Gus Terrance Lyle Duane Emmett Ruben Alonso Wendell Foster Desmond Buster Amos Cliff
Ernie Rudy Marcus Dante Julio Andre Carlos Tyrone Eddie Frankie Reggie Walt Leon Mateo Ivan Hugo Silas Nico Raul Theo Boone Cal
Jerome Lamar Percy Darnell Ulises Esteban Gilbert Harlan Mose Dwight Alvaro Roque Tito Wes Barry Clay Floyd Odell Sal Lionel Quincy
Bryce Dominic Stanley Rafael Omar Kareem Ignacio Pete Chad Trent Jamal Rolando Dewey Armando Nestor Cyrus Elias Gordon""".split()
FEMALE = """Marla Nadia Wanda Yolanda Doreen Pilar Rosalind Beva Consuela Shayla Petra Gretchen Maribel Charmaine Yvette Loretta Corinne
Dahlia Renata Sylvia Maeve Tasha Lucinda Mercedes Camila Imani Dolores Bernice Odalys Keisha Marisol Noemi Priya Tamika Lourdes
Flora Ingrid Zaida Gloria Ximena Denise Latoya Ines Rochelle Vera Magda Aaliyah Fatima Leticia Brenda Alma Celeste Dessa Opal
Paloma Raquel Selena Trina Willa Angie Bianca Chloe Dani Esme Gisele Hattie Jolene Kiki Luz Mabel Nia Olive Rosa Tess Una""".split()
SURN = """Castillo Briggs Okafor Delgado Whitfield Pruitt Nguyen Alvarez Booker Kowalski Fontaine Reyes Vance Odom Salazar Hargrove
Mendez Tillman Beaumont Cruz Doyle Estrada Ferreira Gaines Holloway Ibarra Jessup Kline Lopez Marsh Navarro Ortiz Pike Quintero
Rhodes Soto Tran Underwood Vega Whitaker Yates Zamora Banks Cole Dixon Ellis Frost Greer Hale Irving Joyner Knox""".split()

SYSTEM = (
    "You write character notes for a game about street encounters in a sunny American crime city (Vice City, Florida). "
    "You are given FACTS about ONE pedestrian (they are true: the voice was measured) and the subtitles of lines that "
    "pedestrian's voice actor recorded. Write that pedestrian as ONE line: the given full name, then what they are (age, "
    "trade or situation, in the facts' terms) and how they talk (two traits taken from the lines). Under 28 words, no "
    "quotes, no explanation. Use ONLY the pronouns of the stated sex. If the lines are mostly small talk say so plainly "
    "instead of inventing a story. Example: 'Ray Castillo, a bartender in his fifties: dry, watchful, generous with the regulars.'")


def pick_name(voice, sex, taken):
    names = FEMALE if sex == "female" else MALE
    h = int(hashlib.sha1(voice.encode()).hexdigest(), 16)
    for k in range(len(names) * len(SURN)):
        n = "%s %s" % (names[(h + k) % len(names)], SURN[(h // 7 + k * 3) % len(SURN)])
        if n not in taken:
            taken.add(n)
            return n
    return names[h % len(names)]


FEM = re.compile(r"\b(she|her|hers|woman|girl|lady|mother|mom|waitress|female)\b", re.I)
MAL = re.compile(r"\b(he|his|him|man|guy|boy|father|dad|waiter|male|dude)\b", re.I)


def consistent(text, sex):
    f, m = len(FEM.findall(text)), len(MAL.findall(text))
    return not (f > m and sex == "male") and not (m > f and sex == "female")


def age_words(age):
    # The age model's own spread within one voice is ~13 years (IQR over takes), so only a decade-wide band is honest.
    age = max(18, min(74, age))
    return "in their %ds" % (int(age // 10) * 10)


def ask(a, key, system, user, tries=3):
    body = json.dumps({"model": a.model, "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}],
                       "temperature": 0.5, "max_tokens": 90, "chat_template_kwargs": {"enable_thinking": False}}).encode()
    for t in range(tries):
        try:
            req = urllib.request.Request(a.base_url.rstrip("/") + "/chat/completions", data=body,
                                         headers={"Authorization": "Bearer " + key, "Content-Type": "application/json"})
            with urllib.request.urlopen(req, timeout=120) as r:
                j = json.loads(r.read())
            s = j["choices"][0]["message"]["content"].strip().strip('"').replace("\n", " ")
            return re.sub(r"\s+", " ", re.sub(r"<think>.*?</think>", "", s, flags=re.S)).strip()
        except Exception as e:
            if t == tries - 1:
                print("  request failed:", str(e)[:100], file=sys.stderr)
            time.sleep(1.5 * (t + 1))
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lines", required=True); ap.add_argument("--profiles", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--base-url", required=True); ap.add_argument("--model", required=True)
    ap.add_argument("--key", default=""); ap.add_argument("--key-file", default="")
    ap.add_argument("--limit", type=int, default=0); ap.add_argument("--workers", type=int, default=2)
    ap.add_argument("--sample", type=int, default=12); ap.add_argument("--redo-all", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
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
    side = a.out + ".v2"   # voices already rewritten by this tool (every old persona is redone: its NAME may be of the wrong sex too)
    v2done = set(open(side).read().split()) if os.path.exists(side) else set()
    todo = []
    for v in sorted(voices):
        p = prof.get(v)
        if not p or p.get("sex") not in ("male", "female"):
            continue   # no confident sex: the old persona (if any) stays, the mod's own fallback covers the rest
        if v in v2done and not a.redo_all:
            continue
        todo.append(v)
    if a.limit: todo = todo[:a.limit]
    print("%d voices with subtitles, %d with a confident sex, %d to write" % (len(voices), sum(1 for v in voices if prof.get(v, {}).get("sex") in ("male", "female")), len(todo)))
    taken, lock, out = set(), threading.Lock(), dict(old)

    def work(v):
        p = prof[v]; sex = p["sex"]; age = p.get("age")
        name = pick_name(v, sex, taken)
        facts = ["Full name: %s" % name, "Sex: %s" % sex]
        if age: facts.append("Age: about %d (%s)" % (round(age), age_words(age)))
        if p.get("roles"): facts.append("Kind of voice (from its recorded repertoire): " + ", ".join(p["roles"]))
        if p.get("hostile_share", 0) > 0.25: facts.append("Recorded mostly hostile or aggressive lines")
        if p.get("spanish", 0) > 0.08: facts.append("Sometimes speaks Spanish")
        if p.get("profanity", 0) > 0.3: facts.append("Swears a lot")
        lines = "\n".join('- "%s"' % t for _, t in base.sample(voices[v], a.sample))
        user = "FACTS:\n" + "\n".join("- " + f for f in facts) + "\n\nThe lines:\n" + lines
        if a.dry_run:
            print(user); return
        for attempt in range(3):
            s = ask(a, key, SYSTEM, user)
            if s and s.lower().startswith(name.split()[0].lower()) and consistent(s, sex) and len(s.split()) <= 40:
                with lock:
                    out[v] = s; print(v, s, flush=True)
                    open(side, "a").write(v + "\n")
                return
        print(v, "no usable answer", flush=True)

    ts = []
    for v in todo:
        t = threading.Thread(target=work, args=(v,)); t.start(); ts.append(t)
        while sum(1 for x in ts if x.is_alive()) >= a.workers: time.sleep(0.05)
        if a.dry_run: break
    for t in ts: t.join()
    if not a.dry_run:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("# Voice City personas: one per voice, written from the subtitles of its own takes AND the voice's measured sex/age/role.\n")
            f.write("# <voice 8 hex>\\t<persona>. voices::personaOf reads it; a ped whose voice is known uses it. (tools/voice-personas2.py)\n")
            for v in sorted(out):
                f.write("%s\t%s\n" % (v, out[v]))


if __name__ == "__main__":
    main()
