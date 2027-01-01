#!/usr/bin/env python3
"""Rewrites VoiceCity.personas.txt in place, by hand-made rules (no model): breaks up the phrases the generator
(voice-personas3.py) repeats, and puts a share of the old, curt temperaments back.

What it found in the 653 personas of the first v3 run: "and when cornered" in 170, "and when pressed" in 122,
"a cousin who knows people" in 48. Each is a stock reaction the model kept reaching for. This script
  * swaps those lead-ins for one of 15 others, chosen by the voice's hash so a rerun gives the same file;
  * swaps two thirds of the "cousin who knows people" lines for other connections;
  * adds one short, pronoun-free sentence of curtness ("Has no patience for small talk.") to some of the voices whose
    recorded repertoire is more hostile than the median and whose text is not already warm, so SOME NPCs are dismissive or blunt, as people are,
    just not all of them.
The text is edited, not regenerated: names, ages and roles stay as they were.

    python tools/dump-pipeline/voice-personas-polish.py <mods>/VoiceCity.personas.txt <mods>/VoiceCity.voiceprofiles.jsonl
"""
import hashlib, json, re, sys

LEAD = ["if trouble starts", "if it turns ugly", "when the talk gets tense", "when challenged", "once someone argues back", "if crowded",
        "should you insist", "when things heat up", "if you keep at it", "the moment you push back", "if you call the bluff",
        "when it gets personal", "if the mood sours", "at the first sign of a fight", "if questioned twice"]
CONNECTED = ["a cousin with connections", "an old friend who owes favors", "somebody from the old neighborhood", "a lawyer cousin",
             "a brother-in-law who knows everyone", "a guy who handles things", "an uncle who knows the right people",
             "a friend of a friend at city hall", "the one person on the block who fixes problems"]
CURT = ["Has no patience for small talk.", "Dismissive of anyone who isn't buying.", "Blunt to the point of rudeness.",
        "Curt with strangers until proven otherwise.", "Brushes people off before they finish a sentence.",
        "Terse by default and slow to warm up, if ever.", "Brusque with anyone who wastes their time.",
        "Cuts conversations short and doesn't apologise for it.", "Answers questions with as few words as possible.",
        "Treats every stranger as an interruption."]

# A curt sentence would contradict a persona that is already written warm.
WARM = re.compile(r"\b(warm|friend\w*|gentle|generous|cheerful|chatty|charm\w*|playful|kind|polite|sweet|patient|affection\w*|"
                  r"endearment|sentimental|misty|earnest|jovial|bubbly|breezy|sugar\w*|soften\w*|tender|apologi\w+|anecdote|"
                  r"stor(?:y|ies)|whisper\w*|jok\w+|laugh\w*|funny|humou?r\w*|volunteers|nickname|chirps|hums|sings|chatter\w*|"
                  r"talkative|rambl\w+|long-winded|treats strangers as regulars|wheedl\w+|plead\w*)\b", re.I)
WHEN = re.compile(r"\bwhen (?:cornered|pressed)(?: (?:too )?(?:hard|close|further))?", re.I)
COUSIN = re.compile(r"a cousin who (?:knows people|['\"‘’“”]knows people['\"‘’“”])", re.I)


def h(*parts):
    return int(hashlib.sha1("|".join(map(str, parts)).encode()).hexdigest(), 16)


def main():
    path, profiles = sys.argv[1], sys.argv[2]
    hostile = {}
    for l in open(profiles, encoding="utf-8"):
        d = json.loads(l); hostile[d["voice"]] = d.get("hostile_share") or 0
    head, rows = [], {}
    for l in open(path, encoding="utf-8"):
        if l.startswith("#") or "\t" not in l:
            head.append(l); continue
        v, t = l.rstrip("\n").split("\t", 1); rows[v] = t
    n_when = n_cousin = n_curt = 0
    for v, t in rows.items():
        def lead(mo):
            alt = LEAD[h(v, "lead", mo.start()) % len(LEAD)]
            return alt[0].upper() + alt[1:] if mo.group(0)[0].isupper() else alt
        t2, k = WHEN.subn(lead, t)
        n_when += k
        def conn(mo):
            if h(v, "cousin") % 3 == 0: return mo.group(0)
            return CONNECTED[h(v, "conn") % len(CONNECTED)]
        t2, k = COUSIN.subn(conn, t2)
        n_cousin += k
        if (hostile.get(v, 0) >= 0.14 and h(v, "curt") % 100 < 38 and not WARM.search(t2)
                and not re.search(r"\b(curt|terse|blunt|dismissive|brusque|rude)\b", t2, re.I)):
            t2 = t2.rstrip()
            if not t2.endswith((".", "!", "?")): t2 += "."
            t2 += " " + CURT[h(v, "curtline") % len(CURT)]
            n_curt += 1
        rows[v] = t2
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.writelines(head)
        for v in sorted(rows): f.write("%s\t%s\n" % (v, rows[v]))
    print("lead-ins swapped: %d, connections swapped: %d, curt sentences added: %d of %d" % (n_when, n_cousin, n_curt, len(rows)))


if __name__ == "__main__":
    main()
