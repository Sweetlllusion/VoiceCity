#!/usr/bin/env python3
"""Name the interiors the mod has met, from where it met them.

The game's own interior name hash is not a joaat of any name: tested against the 12,994 display names, shell names,
room names and sample models of the 1,706 interiors, in 32 and 64 bits, nothing matched. So the join is geometric
instead: the mod writes "<name hash> <x> <y> <z>" into VoiceCity.places.seen.txt (one line per interior per session,
plugin/scene.cpp), and the interior catalog from `sixng interior-export --list` says which MLO stands there. The
catalog is read from an interiors_list.json; the answer is written into VoiceCity.places.txt.

    python name-places.py --seen <mods>/VoiceCity.places.seen.txt --catalog interiors_list.json \
                          --places <mods>/VoiceCity.places.txt [--dry-run] [--selftest]

A place line is "<hash> <words>", the words being what the model is told: "you are in <words>". A display name like
tw4_26_lok_1_gfa_lok1_shl is turned into a generic phrase ("a liquor store") by the keyword table below; anything
unrecognised becomes "a building", which is still better than the bare "indoors".
"""
import argparse
import json
import os
import re
import sys

# Interior display names are technical (tw4_26_lok_1_gfa_lok1_shl). The keyword table turns the usual venue types into
# something a person would say; order matters, the first match wins.
KEYWORDS = [
    (r"(^|_)bar(_|$)|barc|tavern|pub_|_pub", "a bar"),
    (r"lok|liq|liquor", "a liquor store"),
    (r"gas|petrol", "a gas station shop"),
    (r"bank|bnk", "a bank"),
    (r"jwl|jewel", "a jewellery store"),
    (r"gun|ammu|ammo", "a gun shop"),
    (r"clo|cloth|tshirt|apparel|boutique", "a clothes shop"),
    (r"har_|hair|barber|salon", "a hair salon"),
    (r"str_|store|shop|retail", "a shop"),
    (r"hotel|motel|room_service|apt|apart|man_|man[0-9]", "an apartment"),
    (r"off|office", "an office"),
    (r"whs|warehouse|storage|lockup", "a warehouse"),
    (r"mod|garage|mech", "a garage"),
    (r"hse|house|home", "a house"),
    (r"toilet|bath|restroom", "a restroom"),
    (r"utl|utility|boiler", "a utility room"),
    (r"gym|fit_|fitness", "a gym"),
    (r"club|strp|strip", "a strip club"),
    (r"rest|diner|cafe|coffee", "a diner"),
    (r"pol|police|cop_", "a police station"),
]


def phrase_for(display_name, shell_name=""):
    for name in (display_name or "", shell_name or ""):
        low = name.lower()
        for pattern, phrase in KEYWORDS:
            if re.search(pattern, low):
                return phrase
    return "a building"


def bbox_of(instance):
    b = instance.get("bbox_world") or instance.get("bbox")
    if not b or len(b) < 2:
        p = instance.get("position")
        if not p:
            return None
        # A point with no volume: treat it as a 1 m box.
        return (p[0] - 1.0, p[1] - 1.0, p[2] - 1.0), (p[0] + 1.0, p[1] + 1.0, p[2] + 1.0)
    lo = [min(b[0][i], b[1][i]) for i in range(3)]
    hi = [max(b[0][i], b[1][i]) for i in range(3)]
    return tuple(lo), tuple(hi)


def load_catalog(path):
    raw = open(path, encoding="utf-8", errors="replace").read()
    start = raw.find("{")
    if start < 0:
        sys.exit("%s holds no JSON" % path)
    data = json.loads(raw[start:])
    items = data.get("interiors") or data.get("items") or []
    boxes = []
    for it in items:
        for inst in it.get("world_instances") or []:
            box = bbox_of(inst)
            if box:
                boxes.append((box, it))
    return boxes


def find(boxes, x, y, z, margin=2.0):
    """The interior whose box holds the point; the smallest such box, so a room wins over the building around it."""
    best, best_volume = None, None
    for (lo, hi), item in boxes:
        if lo[0] - margin <= x <= hi[0] + margin and lo[1] - margin <= y <= hi[1] + margin and \
                lo[2] - margin <= z <= hi[2] + margin:
            volume = (hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2])
            if best is None or volume < best_volume:
                best, best_volume = item, volume
    return best


def read_seen(path):
    seen = {}
    if not os.path.exists(path):
        return seen
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        f = line.split()
        if len(f) < 4:
            continue
        try:
            seen[f[0].lower()] = (float(f[1]), float(f[2]), float(f[3]))
        except ValueError:
            continue
    return seen


def read_places(path):
    named = set()
    if os.path.exists(path):
        for line in open(path, encoding="utf-8", errors="replace"):
            if line.strip() and not line.lstrip().startswith("#") and len(line.split()) >= 2:
                named.add(line.split()[0].lower())
    return named


def selftest(boxes):
    """Every box's own centre must land back on an interior; names must read like words."""
    bad = 0
    for (lo, hi), item in boxes[:400]:
        cx, cy, cz = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2
        hit = find(boxes, cx, cy, cz)
        if hit is None:
            bad += 1
    phrases = {}
    for _, item in boxes:
        p = phrase_for(item.get("display_name"), item.get("shell_name"))
        phrases[p] = phrases.get(p, 0) + 1
    print("selftest: %d boxes, %d centres found nothing" % (len(boxes), bad))
    print("phrases:", ", ".join("%s=%d" % kv for kv in sorted(phrases.items(), key=lambda kv: -kv[1])[:12]))
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seen", required=True)
    ap.add_argument("--catalog", required=True)
    ap.add_argument("--places", required=True)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()

    boxes = load_catalog(a.catalog)
    if not boxes:
        sys.exit("the catalog holds no world instances")
    if a.selftest:
        sys.exit(0 if selftest(boxes) else 1)

    seen = read_seen(a.seen)
    named = read_places(a.places)
    added = []
    for h, (x, y, z) in sorted(seen.items()):
        if h in named:
            continue
        item = find(boxes, x, y, z)
        if not item:
            print("%s at %.0f,%.0f,%.0f: no interior there" % (h, x, y, z))
            continue
        phrase = phrase_for(item.get("display_name"), item.get("shell_name"))
        added.append((h, phrase, item.get("display_name")))
        print("%s -> %s  (%s)" % (h, phrase, item.get("display_name")))
    if added and not a.dry_run:
        with open(a.places, "a", encoding="utf-8", newline="\r\n") as f:
            f.write("\n")
            for h, phrase, _ in added:
                f.write("%s %s\n" % (h, phrase))
    print("%d named, %d added%s" % (len(seen), len(added), " (dry run)" if a.dry_run else ""))


if __name__ == "__main__":
    main()
