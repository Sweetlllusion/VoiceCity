#!/usr/bin/env python3
"""Write a persona per voice, from the subtitles of that voice's own takes.

A voice in ViceVersa.voices.txt was recorded for a fixed set of contexts, and ViceVersa.lines.txt holds their
subtitles. Read together they say who that person is: a voice with "What can I get you?", "Last call", "You gonna
drink that?" is a bartender, not a cop. So one request per voice, on the provider the mod already uses, writes a
one-line persona:

    Ray, a bartender in his fifties: dry, watchful, generous with regulars.

The result is ViceVersa.personas.txt ("<voice 8 hex>\\t<persona>"), which the mod reads in voices::personaOf and uses
instead of the invented persona whenever a ped's voice is known. Written once per voice, so every ped given that voice
shares it, across sessions.

    python tools/dump-pipeline/voice-personas.py --lines <mods>/ViceVersa.lines.txt --ini <mods>/ViceVersa.llm.ini \
        --out <mods>/ViceVersa.personas.txt [--limit 24] [--sample 12] [--dry-run]

Resumable: voices already in the output file are skipped, so it can be run for a few hundred at a time.
"""
import argparse
import json
import os
import re
import sys
import threading
import time
import urllib.request

# Names are assigned, not invented: 653 requests would otherwise produce a dozen Danas.
NAMES = [n.strip() for n in '''Ray Marla Otis Nadia Curtis Wanda Hector Yolanda Vince Doreen Manny Pilar Gus Rosalind
Terrance Beva Lyle Consuela Duane Shayla Emmett Petra Ruben Gretchen Alonso Maribel Wendell Charmaine
Foster Yvette Desmond Loretta Buster Corinne Amos Dahlia Cliff Renata Ernie Sylvia Rudy Maeve Otis Jr.
'''.replace(chr(10), ' ').split()]


SYSTEM = (
    "You write the character notes for a game about street encounters in a sunny American crime city. You are given "
    "the subtitles of lines that ONE voice actor recorded for ONE pedestrian. Write that pedestrian as one line: a first "
    "name, then what they are (age, trade or situation) and how they talk (two traits). Under 25 words, one line, no "
    "quotes, no explanation. If the lines are mostly greetings and small talk say so plainly rather than inventing a "
    "story. Example: 'Ray, a bartender in his fifties: dry, watchful, generous with the regulars.'"
)


def parse_lines(path):
    """voice -> [(context, text)] from ViceVersa.lines.txt ("v <voice8>" then "<context>\\t<var>\\t<ms>\\t<text>")."""
    voices, cur = {}, None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line:
                continue
            if line.startswith("v "):
                cur = line.split()[1].lower()
                voices.setdefault(cur, [])
                continue
            if line.startswith("player "):
                cur = None
                continue
            if cur is None:
                continue
            f2 = line.split("\t")
            if len(f2) < 4:
                continue
            ctx, text = f2[0].strip(), f2[3].strip()
            if text and text not in ("", ".", "-"):
                voices[cur].append((ctx, text))
    return {v: t for v, t in voices.items() if t}


def sample(takes, n):
    """The most telling few: one per context family first, shortest texts, no duplicates."""
    seen_family, picked = set(), []
    ordered = sorted(takes, key=lambda ct: (len(ct[1]), ct[0]))
    for ctx, text in ordered:
        family = ctx.split("_")[0]
        if family in seen_family:
            continue
        seen_family.add(family)
        picked.append((ctx, text))
        if len(picked) >= n:
            break
    for ctx, text in ordered:  # top up with anything, if the families were few
        if len(picked) >= n:
            break
        if (ctx, text) not in picked:
            picked.append((ctx, text))
    return picked[:n]


def read_ini(path):
    cfg = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line[0] == "#" or "=" not in line:
            continue
        k, v = line.split("=", 1)
        cfg[k.strip()] = v.strip()
    return cfg


def ask(cfg, lines_text, name, sex="", tries=3):
    hint = "Use the first name %s." % name
    if sex:
        hint += " This voice is a %s." % sex
    body = json.dumps({
        "model": cfg.get("model", "deepseek-chat"),
        "messages": [{"role": "system", "content": SYSTEM + " " + hint},
                     {"role": "user", "content": "The lines:\n" + lines_text}],
        "temperature": 0.4,
        "max_tokens": 80,
    }).encode()
    url = cfg.get("base_url", "https://api.deepseek.com/v1").rstrip("/") + "/chat/completions"
    for attempt in range(tries):
        try:
            req = urllib.request.Request(url, data=body, headers={
                "Authorization": "Bearer " + cfg["api_key"], "Content-Type": "application/json"})
            with urllib.request.urlopen(req, timeout=60) as r:
                j = json.loads(r.read())
            text = j["choices"][0]["message"]["content"].strip().strip('"').replace("\n", " ")
            text = re.sub(r"\s+", " ", text)
            return text if text else None
        except Exception as e:
            if attempt == tries - 1:
                print("  request failed: %s" % str(e)[:100], file=sys.stderr)
                return None
            time.sleep(1.5 * (attempt + 1))
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lines", required=True)
    ap.add_argument("--ini", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--limit", type=int, default=0, help="voices to write (0: all)")
    ap.add_argument("--sample", type=int, default=12, help="lines shown to the model per voice")
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--dry-run", action="store_true", help="print the prompt for the first voice and stop")
    a = ap.parse_args()

    cfg = read_ini(a.ini)
    if not cfg.get("api_key") and not a.dry_run:
        sys.exit("no api_key in %s" % a.ini)
    voices = parse_lines(a.lines)
    print("%d voices with subtitles" % len(voices))

    done = set()
    if os.path.exists(a.out):
        for line in open(a.out, encoding="utf-8", errors="replace"):
            if line.strip() and not line.startswith("#"):
                done.add(line.split("\t")[0].split()[0].lower())
    todo = [v for v in sorted(voices) if v not in done]
    if a.limit:
        todo = todo[:a.limit]
    print("%d already written, %d to do" % (len(done), len(todo)))

    if a.dry_run:
        v = todo[0]
        print("--- %s ---" % v)
        for ctx, text in sample(voices[v], a.sample):
            print("  [%s] %s" % (ctx, text))
        sys.exit(0)

    lock, written = threading.Lock(), []
    used = set()
    for line in (open(a.out, encoding='utf-8', errors='replace') if os.path.exists(a.out) else []):
        f = line.split(None, 1)
        if len(f) == 2: used.add(f[1].split(',')[0].strip().lower())
    sexes = {}
    gp = a.out.replace('.personas.txt', '.voicegenders.txt')
    if os.path.exists(gp):
        for line in open(gp, encoding='utf-8', errors='replace'):
            f = line.split()
            if len(f) >= 2: sexes[f[0].lower()] = f[1]

    def pick_name(v):
        with lock:
            for n in NAMES:
                if n.lower() not in used:
                    used.add(n.lower())
                    return n
            return NAMES[hash(v) % len(NAMES)]

    def work(v):
        picked = sample(voices[v], a.sample)
        lines_text = "\n".join('- "%s"' % t for _, t in picked)
        persona = ask(cfg, lines_text, pick_name(v), sexes.get(v, ""))
        if not persona:
            return
        with lock:
            written.append((v, persona))
            print("%s  %s" % (v, persona), flush=True)

    threads = []
    for v in todo:
        t = threading.Thread(target=work, args=(v,))
        t.start()
        threads.append(t)
        if len(threads) >= a.workers:
            for t in threads:
                t.join()
            threads = []
    for t in threads:
        t.join()

    if written:
        new_file = not os.path.exists(a.out)
        with open(a.out, "a", encoding="utf-8", newline="\n") as f:
            if new_file:
                f.write("# Vice Versa personas: one per voice, written from the subtitles of its own takes.\n")
                f.write("# <voice 8 hex>\\t<persona>. voices::personaOf reads it; a ped whose voice is known uses it.\n")
            for v, p in sorted(written):
                f.write("%s\t%s\n" % (v, p))
    print("\n%d personas written" % len(written))


if __name__ == "__main__":
    main()

