#!/usr/bin/env python3
"""Unattended place sweep: a VoiceCity.cmd.txt that teleports the player into sampled interiors (and a few streets) one
after the other and logs what the game says there (`where`), plus a manifest of what build-places.py PREDICTS for each, so
check-sweep.py can say how many keys / names / streets came out right.

    python tools/dump-pipeline/make-sweep.py --places <mods>/VoiceCity.places.txt --mlo <meta/levels dir> --catalog interiors_list.json \
        --out-cmd <mods>/VoiceCity.cmd.txt --manifest sweep.json [--per-type 5] [--random 30] [--wait 7000]
Run with the game at the world, nothing else going on; ends with `tp home`.
"""
import argparse, collections, glob, json, os, random, struct

ap = argparse.ArgumentParser()
ap.add_argument("--places", required=True); ap.add_argument("--mlo", required=True); ap.add_argument("--catalog", required=True)
ap.add_argument("--out-cmd", required=True); ap.add_argument("--manifest", required=True)
ap.add_argument("--per-type", type=int, default=5); ap.add_argument("--random", type=int, default=30)
ap.add_argument("--wait", type=int, default=7000); ap.add_argument("--seed", type=int, default=3)
a = ap.parse_args()
random.seed(a.seed)
phrase = {}
for l in open(a.places, encoding="utf-8"):
    f = l.rstrip("\n").split(" ", 1)
    if len(f) == 2 and len(f[0]) == 16 and not l.startswith("#"):
        phrase[f[0]] = f[1]
cat = {i["archetype_hash"]: i for i in json.load(open(a.catalog, encoding="utf-8-sig"))["interiors"]}
inst = []
for f in glob.glob(os.path.join(a.mlo, "*.json")):
    d = json.load(open(f, encoding="utf-8-sig"))
    for m in d.get("instances", {}).get("09cc28be", []):
        arch = "%08x" % m["archetypeName"]
        key = arch + "%08x" % struct.unpack("<I", struct.pack("<f", m["position"][2]))[0]
        it = cat.get(arch)
        pos = m["position"]
        if it:  # centre of that instance's world box: inside the shell, where a ped would stand
            for w in it.get("world_instances", []):
                if abs(w["position"][0] - pos[0]) < 0.01 and abs(w["position"][1] - pos[1]) < 0.01:
                    b = w["bbox_world"]; pos = [(b[0][i] + b[1][i]) / 2 for i in range(3)]
        inst.append(dict(key=key, arch=arch, shell=(it or {}).get("shell_name"), phrase=phrase.get(key, "?"), pos=pos))
by = collections.defaultdict(list)
for i in inst: by[i["phrase"].split(" (")[0].split(" with ")[0]].append(i)
pick = []
for p, lst in by.items():
    if p == "a building": continue
    pick += random.sample(lst, min(a.per_type, len(lst)))
pick += random.sample(by["a building"], min(a.random, len(by["a building"])))
random.shuffle(pick)
with open(a.out_cmd, "w", newline="\n") as f:
    f.write("log sweep start: %d interiors\n" % len(pick))
    for i, p in enumerate(pick):
        f.write("log sweep %d %s\n" % (i, p["key"]))
        f.write("tp %.2f %.2f %.2f\nwait %d\nwhere\n" % (p["pos"][0], p["pos"][1], p["pos"][2], a.wait))
    f.write("tp home\nwait 3000\nwhere\nlog sweep end\n")
json.dump(pick, open(a.manifest, "w"), indent=1)
print(len(pick), "interiors;", "about %.0f min" % (len(pick) * (a.wait + 400) / 60000.0))
