#!/usr/bin/env python3
"""VoiceCity.streets.txt: street-name hash -> street name, from the game's own road graph.

`sixng paths levels` writes the road-node graph and `sixng annotate levels` adds to every named node
    street       = joaat(lower-case location key)   (what GET_STREET_NAME_AT_COORD is expected to return)
    street_label = the text label of that location key in common.rpf's location name table
    street_text  = its English text ("Sunbelt Hwy")
This keeps one line per street hash (the text agrees across all of its nodes), plus the centre of the street's nodes
for a nearest-street fallback when the native gives nothing.

    python tools/dump-pipeline/build-streets.py --graph <out>/paths/levels/graph.json --out <mods>/VoiceCity.streets.txt
"""
import argparse, collections, json

ap = argparse.ArgumentParser()
ap.add_argument("--graph", required=True)
ap.add_argument("--out", required=True)
a = ap.parse_args()
g = json.load(open(a.graph, encoding="utf-8-sig"))
names, pts = collections.defaultdict(collections.Counter), collections.defaultdict(list)
for n in g["nodes"]:
    t = n.get("street_text")
    if t and n.get("street") not in (None, "00000000"):
        names[n["street"]][t] += 1
        pts[n["street"]].append(n["p"])
with open(a.out, "w", encoding="utf-8", newline="\n") as f:
    f.write("# Voice City streets: <street hash 8 hex> <name>, from the game's road graph (tools/build-streets.py).\n")
    for h in sorted(names):
        f.write("%s %s\n" % (h, names[h].most_common(1)[0][0]))
print(len(names), "streets ->", a.out)
