#!/usr/bin/env python3
"""Merge everything known about each voice into one profile, and write the sex table the mod reads.

Evidence per voice (all measured on this PC from the game's own recordings, nothing from the network):
  * the game's own word: ViceVersa.voicegenders.txt (learned from exact matches with peds of known sex)   -> wins
  * audeering age-gender model on the 9-12 s reference clip (refs_scan.npz)                                  -> 26/26 vs the game
  * the same model on every transcribed take of the voice (voice_audio.jsonl, from banks/*.npz)              -> take-level share
  * speaker embeddings (ECAPA): is the voice one speaker? (clusters), which voices are the same person, twins
  * clone_eval.jsonl: does the cloned voice keep the sex, and how close is it to the reference (per TTS model)
  * profile_text.jsonl: role / temperament from the repertoire and the words
Sex rule: voices whose takes split between the sexes (take purity < 0.8; the speaker embeddings show ONE speaker: centroid cosine 0.8-0.94) are left out. Otherwise s = mean(ref share female, take share female); female if s >= 0.65, male if s <= 0.35, else left out (the mod
then falls back to the ped's own sex, which it always knows). The clone-pitch method (voice-sex-pass.py) is NOT used:
it disagreed with the classifier on ~30% of voices and with the game on 2 of 4 of its first entries.

    python tools/dump-pipeline/voice-profiles.py --analysis <voice analysis folder> --mods <mods dir> --text profile_text.jsonl \
        --meta speech_meta/voices.jsonl [--write]
"""
import argparse, collections, json, os, sys
import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument("--analysis", required=True); ap.add_argument("--mods", required=True)
ap.add_argument("--text", required=True); ap.add_argument("--meta", required=True)
ap.add_argument("--write", action="store_true")
a = ap.parse_args()
A, M = a.analysis, a.mods

refs = np.load(os.path.join(A, "refs_scan.npz"))
ref = {v: dict(pf=float(refs["pf"][i]), pm=float(refs["pm"][i]), age=float(refs["age"][i]), secs=float(refs["secs"][i]), emb=refs["emb"][i])
       for i, v in enumerate(refs["voices"])}
take = {}
p = os.path.join(A, "voice_audio.jsonl")
if os.path.exists(p):
    for l in open(p):
        d = json.loads(l); take[d["voice"]] = d
clone = collections.defaultdict(lambda: collections.defaultdict(list))
p = os.path.join(A, "clone_eval.jsonl")
if os.path.exists(p):
    for l in open(p):
        d = json.loads(l); clone[d["voice"]][d["model"]].append(d)
text = {}
for l in open(a.text, encoding="utf-8"):
    d = json.loads(l); text[d["voice"]] = d
truth = {}
for l in open(os.path.join(M, "ViceVersa.voicegenders.txt"), encoding="utf-8"):
    f = l.split()
    if len(f) >= 2 and not f[0].startswith("#"):
        truth[f[0]] = f[1]
personas = {}
pp = os.path.join(M, "ViceVersa.personas.txt")
if os.path.exists(pp):
    for l in open(pp, encoding="utf-8"):
        if "\t" in l and not l.startswith("#"):
            v, t = l.rstrip("\n").split("\t", 1); personas[v] = t

# twin groups: voices whose FULL repertoire (context set) is identical
rep = {}
for l in open(a.meta, encoding="utf-8"):
    d = json.loads(l); rep.setdefault(d["voice_hash"], set()).update(c["context_hash"] for c in d["contexts"])
g = collections.defaultdict(list)
for v, s in rep.items():
    g[frozenset(s)].append(v)
twin = {}
for grp in g.values():
    if len(grp) > 1:
        for v in grp: twin[v] = sorted(grp)

# same-person clusters among voices with embeddings (refs): cosine above the 99th percentile of random pairs
V = sorted(ref)
E = np.stack([ref[v]["emb"] for v in V]); E = E / np.linalg.norm(E, axis=1, keepdims=True)
S = E @ E.T
iu = np.triu_indices(len(V), 1)
thr = float(np.percentile(S[iu], 99.5))
same = {v: [V[j] for j in np.where(S[i] > max(thr, 0.6))[0] if j != i] for i, v in enumerate(V)}

profiles = []
sex_table = {}
stats = collections.Counter()
for v in sorted(set(ref) | set(take) | set(text)):
    r, t, x = ref.get(v), take.get(v), text.get(v, {})
    shares, src = [], []
    if r: shares.append(r["pf"] / max(1e-6, r["pf"] + r["pm"])); src.append("ref")
    if t and "female_share" in t and t.get("usable", 0) >= 20: shares.append(t["female_share"]); src.append("takes")
    s = float(np.mean(shares)) if shares else None
    if v in truth: sex, how = truth[v], "game"
    elif s is None: sex, how = None, "none"
    elif t and t.get("usable", 0) >= 20 and t.get("sex_purity", 1) < 0.8: sex, how = None, "uncertain"   # the classifier flips between takes: an ambiguous voice, not two speakers (measured)
    elif s >= 0.65: sex, how = "female", "audio"
    elif s <= 0.35: sex, how = "male", "audio"
    else: sex, how = None, "uncertain"
    stats[how] += 1
    if sex: sex_table[v] = sex
    age = (t or {}).get("age_med") or (r or {}).get("age")
    cl = {}
    for model, rows in clone.get(v, {}).items():
        sex_ok = np.mean([(row["pf"] > row["pm"]) == (sex == "female") for row in rows]) if sex else None
        cl[model] = dict(sim=round(float(np.mean([row["sim_ref"] for row in rows])), 3), sex_kept=None if sex_ok is None else round(float(sex_ok), 2), n=len(rows))
    best = None
    ok = {m: c for m, c in cl.items() if c["sex_kept"] is None or c["sex_kept"] >= 0.99}
    if ok: best = max(ok, key=lambda m: ok[m]["sim"])
    profiles.append(dict(voice=v, sex=sex, sex_source=how, female_score=None if s is None else round(s, 3), age=None if age is None else round(age),
                         age_iqr=(t or {}).get("age_iqr"), speakers=(t or {}).get("speakers"), take_sex_purity=(t or {}).get("sex_purity"),
                         usable_takes=(t or {}).get("usable"), has_ref=bool(r), roles=x.get("roles", []), hostile_share=x.get("hostile_share"),
                         profanity=x.get("profanity"), spanish=x.get("spanish"), words_per_take=x.get("words_per_take"),
                         contexts=x.get("contexts"), signature=x.get("signature", []), twins=[w for w in twin.get(v, []) if w != v],
                         same_person_as=same.get(v, []), clone=cl, tts_model=best, persona_old=personas.get(v)))
print("sex decisions:", dict(stats), "-> table of", len(sex_table))
bad = [(v, truth[v], sex_table.get(v)) for v in truth if v in ref and sex_table.get(v) != truth[v]]
print("agreement with the game's own table: %d/%d" % (sum(1 for v in truth if v in ref) - len(bad), sum(1 for v in truth if v in ref)), bad[:5])
print("twin groups:", len({tuple(x) for x in twin.values()}), "; voices with a same-person partner:", sum(1 for v in same if same[v]))
if a.write:
    with open(os.path.join(M, "ViceVersa.voiceprofiles.jsonl"), "w", encoding="utf-8") as f:
        for d in profiles: f.write(json.dumps(d, ensure_ascii=False) + "\n")
    with open(os.path.join(M, "ViceVersa.voicegenders.audio.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Voices whose sex was measured on the voice's own recordings (audeering age-gender model on the reference clip and on its takes;\n"
                "# the game's own table wins). tools/voice-profiles.py. <voice>\\t<male|female>; voices left out are undecided: the mod uses the ped's sex.\n")
        for v in sorted(sex_table): f.write("%s\t%s\n" % (v, sex_table[v]))
    with open(os.path.join(M, "ViceVersa.voicetwins.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Voices with an identical repertoire cannot be told apart by DOES_CONTEXT_EXIST_FOR_THIS_PED, and they are DIFFERENT people.\n"
                "# One line per group: <voice>:<male|female|?> ...  (tools/voice-profiles.py)\n")
        for grp in sorted({tuple(x) for x in twin.values()}):
            f.write(" ".join("%s:%s" % (v, {"male": "m", "female": "f"}.get(sex_table.get(v), "?")) for v in grp) + "\n")
    print("written to", M)
