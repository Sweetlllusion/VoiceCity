#!/usr/bin/env python3
"""Turn the NPCs the mod has met into templates for VoiceCity.looks.txt.

The mod records every ped model it watches, once per session, into VoiceCity.peds.seen.txt:
"<model 16 hex> <male|female> <personality 8 hex> <group 8 hex> <interior 16 hex>". What a face looks like is not in
any hash — the game's model keys are not a joaat of a name (tested: 6 keys against the 14,987 named entries of
data.rpf + packs.rpf, 32 and 64 bits, no hit; the archetypes the archive does name are called archetyperoot_2729), so
the description has to be written by a person, once per model. This script makes that quick:

    python tools/dump-pipeline/name-peds.py --seen <mods>/VoiceCity.peds.seen.txt --looks <mods>/VoiceCity.looks.txt

It prints the catalogue (model, sex, personality, group, where it was met — with the place named from places.txt when
possible) and appends a commented template line for every model that has no description yet. Uncomment it and write
what the person looks like; the mod then tells the model "he looks like <that>".
"""
import argparse
import os
import sys


def read_seen(path):
    rows = []
    if not os.path.exists(path):
        return rows
    for line in open(path, encoding="utf-8", errors="replace"):
        f = line.split()
        if len(f) < 3 or f[0].startswith("#"):
            continue
        rows.append({"model": f[0].lower(), "sex": f[1], "personality": f[2],
                     "group": f[3] if len(f) > 3 else "", "interior": f[4] if len(f) > 4 else ""})
    return rows


def read_places(path):
    places = {}
    if os.path.exists(path):
        for line in open(path, encoding="utf-8", errors="replace"):
            f = line.split(None, 1)
            if len(f) == 2 and not f[0].startswith("#"):
                places[f[0].lower()] = f[1].strip()
    return places


def read_looks(path):
    known = set()
    if os.path.exists(path):
        for line in open(path, encoding="utf-8", errors="replace"):
            f = line.split(None, 1)
            if len(f) == 2 and not f[0].startswith("#"):
                known.add(f[0].lower())
    return known


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seen", required=True)
    ap.add_argument("--looks", required=True)
    ap.add_argument("--places", default="")
    a = ap.parse_args()

    rows = read_seen(a.seen)
    places = read_places(a.places) if a.places else {}
    known = read_looks(a.looks)
    # One row per model: the first sighting is enough to describe a face.
    models = {}
    for r in rows:
        models.setdefault(r["model"], r)

    missing = []
    print("%-18s %-7s %-10s %-10s %s" % ("model", "sex", "personality", "group", "met in"))
    for model, r in sorted(models.items()):
        where = places.get(r["interior"], "") or ("interior " + r["interior"] if r["interior"] else "outdoors")
        print("%-18s %-7s %-10s %-10s %s" % (model, r["sex"], r["personality"], r["group"], where))
        if model not in known:
            missing.append((model, r))

    if missing:
        with open(a.looks, "a", encoding="utf-8", newline="\r\n") as f:
            f.write("\n# --- met but not described yet: uncomment a line and say what the person looks like ---------------\n")
            for model, r in missing:
                f.write("# %s %s — e.g. a broad %s in a stained work shirt\n" % (model, r["sex"], "man" if r["sex"] == "male" else "woman"))
            f.write("\n")
    print("\n%d models met, %d without a description (%d written as templates)" % (len(models), len(missing), len(missing)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
