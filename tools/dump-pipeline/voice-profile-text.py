#!/usr/bin/env python3
"""Stage 1 of a profile per voice: what the voice's REPERTOIRE and WORDS say about the person (no audio).

Inputs (all made on this PC from the game files, none in git):
  speech_meta/voices.jsonl   per voice every context it can say (hash)  -> `sixng speech-meta`
  ViceVersa.names.txt      context hash -> context name (99.2% of the 338,891 context slots resolve)
  data/takes.jsonl           per transcribed take: voice, context, take, seconds, text (651 voices)

A voice's repertoire is a much better job description than its handful of transcribed lines: a bartender has
bartender_* contexts, a lap dancer lap_dance_*, a cop dispatch_* and suspect_*. Role tags come from context-name
tokens (families), temperament from the share of hostile / friendly contexts and the words' profanity, language from
common Spanish words in the transcripts.

    python voice-profile-text.py --meta speech_meta/voices.jsonl --names <mods>/ViceVersa.names.txt \
        --takes data/takes.jsonl --out profile_text.jsonl
"""
import argparse, collections, json, math, os, re

# role tag -> regex matched against each CONTEXT NAME of the voice (underscores kept), and how many names must match.
# Bimodal in the data: a role voice has 40+ matching names, any other 0-5, so the minimum is not delicate.
ROLES = [
    ("police officer", r"^(dispatch|suspect|arrest|wanted|suspicion|pinned|cop_|officer|patrol|backup)", 12),
    ("lap dancer / strip-club worker", r"(^lap_|lap_dance|^dancer_|_dancer_(?!riff)|^patron_|megaphone)", 8),
    ("store clerk", r"^(clerk|customer|till|cashier|staff_)|(^|_)clerk_", 8),
    ("bartender", r"^bartender_(?!dancer|bouncer)", 10),
    ("bouncer", r"^bouncer_", 10),
    ("taxi driver", r"^taxi_(?!air)", 5),
    ("gang member", r"^(gang|territory|turf|compound|outsider|intruder|riff)|_territory", 10),
    ("drug dealer", r"(^|_)(dealer|product|stash)(_|$)|^deal_|^drug_", 8),
    ("drunk", r"^(drunk|vomit)|_drunk(_|$)", 8),
    ("party / influencer type", r"^(vc_|party|hookup|selfie|influencer)|_selfie|_influencer", 8),
    ("dog walker", r"dogwalker", 4),
    ("elderly resident", r"elderly|senior_", 3),
    ("restaurant / hotel staff", r"^(restaurant|hotel|highend|order_)|_restaurant", 6),
    ("nightclub crowd", r"nightclub|^dj_|dancefloor|vyb", 6),
    ("manual labourer", r"^(labor|labour|worker|construction)", 4),
    ("criminal / robber", r"^(rob|robbery|criminal|heist|hostage|mugging)", 10),
]
HOSTILE = r"(insult|threat|taunt|fight|punch|attack|assault|goad|shove|berate|outrage|curse|hate|kill|beat|brawl|aggress|angry|agitated|warning|warn)"
FRIENDLY = r"(greet|compliment|thank|friend|welcome|nice|good|smile|help|goodbye|polite|please|laugh|cheer|delight)"
PROFANE = re.compile(r"\b(fuck\w*|shit\w*|bitch\w*|ass\w*|damn\w*|dick\w*|bastard|crap|piss\w*|motherfuck\w*|hell|pussy|cunt|nigga|nigger)\b", re.I)
SPANISH = re.compile(r"\b(que|qué|pero|mira|hola|amigo|vete|gracias|por favor|oye|vamos|loco|puta|mierda|carajo|dios|mi vida|papi|mami|ay|coño|chico|ñ\w+|está|estás|tú|señor|hermano)\b", re.I)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--meta", required=True); ap.add_argument("--names", required=True)
    ap.add_argument("--takes", required=True); ap.add_argument("--out", required=True)
    a = ap.parse_args()
    names = {}
    for l in open(a.names, encoding="utf-8"):
        f = l.rstrip("\n").split(" ", 2)
        if f[0] == "ctx" and len(f) == 3:
            names[f[1]] = f[2]
    rep = {}
    for l in open(a.meta, encoding="utf-8"):
        d = json.loads(l)
        rep.setdefault(d["voice_hash"], []).extend((names.get(c["context_hash"], ""), c["takes"]) for c in d["contexts"])
    takes = collections.defaultdict(list)
    for l in open(a.takes, encoding="utf-8"):
        t = json.loads(l); takes[t["voice"]].append(t)
    # idf over words of all transcripts, for signature lines
    df = collections.Counter()
    for v, ts in takes.items():
        df.update(set(w for t in ts for w in re.findall(r"[a-z']+", t["text"].lower())))
    N = max(1, len(takes))
    out = []
    for v in sorted(set(rep) | set(takes)):
        ctxs = rep.get(v, [])
        nm = [n for n, _ in ctxs if n]
        total_takes = sum(k for _, k in ctxs)
        text_ctx = " ".join(nm)
        roles = []
        for role, pat, mn in ROLES:
            c = sum(1 for n in nm if re.search(pat, n))
            if c >= mn:
                roles.append((role, c))
        roles.sort(key=lambda x: -x[1])
        hostile = sum(1 for n in nm if re.search(HOSTILE, n)); friendly = sum(1 for n in nm if re.search(FRIENDLY, n))
        ts = takes.get(v, [])
        words = [w for t in ts for w in re.findall(r"[a-z']+", t["text"].lower())]
        prof = sum(1 for t in ts if PROFANE.search(t["text"]))
        spa = sum(1 for t in ts if SPANISH.search(t["text"]))
        q = sum(1 for t in ts if t["text"].strip().endswith("?"))
        # signature lines: the 3 takes whose words are rarest across voices (tf-idf), 4-14 words
        def score(t):
            ws = re.findall(r"[a-z']+", t["text"].lower())
            return sum(math.log(N / (1 + df[w])) for w in set(ws)) / (len(ws) + 3) if 4 <= len(ws) <= 14 else -1
        sig = [t["text"].strip() for t in sorted(ts, key=score, reverse=True)[:3] if score(t) > 0]
        out.append(dict(voice=v, contexts=len(nm), takes_total=total_takes, roles=[r for r, _ in roles[:3]],
                        role_scores=dict(roles[:3]), hostile_share=round(hostile / max(1, len(nm)), 3),
                        friendly_share=round(friendly / max(1, len(nm)), 3), transcribed=len(ts),
                        words_per_take=round(len(words) / max(1, len(ts)), 2), profanity=round(prof / max(1, len(ts)), 3),
                        spanish=round(spa / max(1, len(ts)), 3), questions=round(q / max(1, len(ts)), 3), signature=sig))
    with open(a.out, "w", encoding="utf-8") as f:
        for r in out:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")
    c = collections.Counter(r["roles"][0] if r["roles"] else "(no role)" for r in out)
    print(len(out), "voices;", dict(c.most_common()))


if __name__ == "__main__":
    main()
