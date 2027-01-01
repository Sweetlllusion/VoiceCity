#!/usr/bin/env python3
"""Name EVERY interior of the city for VoiceCity.places.txt, without visiting any of them.

The game's interior key (GET_INTERIOR_LOCATION_AND_NAMEHASH, what the log prints as "interior name <16 hex>") is not a
hash of a name, so name-places.py joined it by coordinates after a visit. It is, though, built from two plain fields of
the map's interior definition (CMloInstanceDef, struct 09cc28be) — verified on the one interior the game was seen in,
d25d700c403d8ac2, found in the map resource levels.rpf@715dac010 (a `sixng find-u32` over levels.rpf):

    key = (archetypeName hash << 32) | float32 bits of the instance's world Z

so 0xd25d700c = the archetype ky27b_bar1b_roomshell_1 and 0x403d8ac2 = the float 2.9615941 = its Z. With the map's
2,590 interior instances dumped (sixng meta levels --id-file <their map ids> --dump --instances), every key the game
can print is known in advance. The interior's words come from the catalog (sixng interior-export --list: shell name,
rooms, sample props) and, for the 134 instances that carry business-name extensions (struct 337c21f7, a text label
hash + offset), from the English text table.

    python tools/dump-pipeline/build-places.py --mlo <dump dir of meta/levels/*.json> --catalog interiors_list.json \
        --text <English text table json> --out <mods>/VoiceCity.places.txt [--keep <old places.txt>]

With --keep, lines of the old file whose key this script does not produce are kept; a key it does produce takes the
catalog's words.
"""
import argparse, collections, glob, json, os, re, struct, sys

# Order matters: the first rule that matches a name token wins. Tokens are the _-separated words of the shell /
# display name, with trailing digits and a block letter stripped ("bar1b" -> "bar"). Only codes whose meaning the
# props or names confirm are here; the rest stay "a building".
RULES = [
    (r"^(bar|pub|tavern)$", "a bar"),
    (r"^(clb|club|nightclub|dancefloor)$", "a nightclub"),
    (r"^(lok|lqr|liquor)$", "a liquor store"),
    (r"^(gas)$", "a gas station shop"),
    (r"^(cnv|convenience)$", "a convenience store"),
    (r"^(del|deli)$", "a deli"),
    (r"^(ffd|cluckinshells|cluckin|burger)$", "a fast-food restaurant"),
    (r"^(clt|cloth|clothes|clothing)$", "a clothing store"),
    (r"^(jwl|jewel|jewelry)$", "a jewellery store"),
    (r"^(gun|ammu|ammunation)$", "a gun shop"),
    (r"^(bnk|bank)$", "a bank"),
    (r"^(tattoo)$", "a tattoo parlour"),
    (r"^(barber|hair|salon)$", "a barber shop"),
    (r"^(gym)$", "a gym"),
    (r"^(mod|modshop)$", "a car modification garage"),
    (r"^(grg|garage)$", "a garage"),
    (r"^(hng|hangar)$", "an aircraft hangar"),
    (r"^(whs|warehouse|lockup)$", "a warehouse"),
    (r"^(bkr|bunker)$", "a bunker"),
    (r"^(trl|trailer)$", "a trailer home"),
    (r"^(mot|motel)$", "a motel"),
    (r"^(hot|hotel)$", "a hotel"),
    (r"^(man|mansion)$", "a mansion"),
    (r"^(hse|house)$", "a house"),
    (r"^(apt|aph|apartment)$", "an apartment building"),
    (r"^(off|office)$", "an office"),
    (r"^(sbs|substation)$", "an electrical substation"),
    (r"^(ter|terminal)$", "a terminal"),
    (r"^(ret|shp|sho|shop|store|str)$", "a shop"),
    (r"^(utl|utility)$", "a utility room"),
    (r"^(toilet|bathroom|restroom)$", "a restroom"),
]


def tokens(name):
    out = []
    for w in re.split(r"[_\W]+", (name or "").lower()):
        w = re.sub(r"\d+[a-z]?$", "", w)   # bar1b -> bar, lok1 -> lok
        if w:
            out.append(w)
    return out


# Props are weak evidence (a bathroom is in every flat): when the names say nothing, only these count.
PROP_OK = {"a bar", "a nightclub", "a liquor store", "a gas station shop", "a convenience store", "a deli",
           "a fast-food restaurant", "a clothing store", "a jewellery store", "a gun shop", "a bank", "a tattoo parlour",
           "a barber shop", "a gym", "a car modification garage", "a motel", "a hotel"}


def phrase_for(*names, props=False):
    # a business code in the shell name beats one in a room name; props only decide when the names say nothing
    for name in names:
        toks = tokens(name)
        for pat, ph in RULES:
            if props and ph not in PROP_OK:
                continue
            if any(re.match(pat, t) for t in toks):
                return ph
    return ""


def f32bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mlo", required=True)
    ap.add_argument("--catalog", required=True)
    ap.add_argument("--text", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--keep", default="")
    a = ap.parse_args()

    text = json.load(open(a.text, encoding="utf-8-sig"))["strings"]
    cat = {i["archetype_hash"]: i for i in json.load(open(a.catalog, encoding="utf-8-sig"))["interiors"]}
    lines, counts, per = {}, collections.Counter(), []
    for f in sorted(glob.glob(os.path.join(a.mlo, "*.json"))):
        d = json.load(open(f, encoding="utf-8-sig"))
        for m in d.get("instances", {}).get("09cc28be", []):
            arch = "%08x" % m["archetypeName"]
            key = "%08x%08x" % (m["archetypeName"], f32bits(m["position"][2]))
            it = cat.get(arch, {})
            tenants = []
            for e in m.get("72631399", []):
                if "45a7e2db" in e:
                    t = text.get("%08x" % e["45a7e2db"])
                    if t and t not in tenants:
                        tenants.append(t)
            ph = phrase_for(it.get("shell_name"), it.get("display_name"))
            if not ph:  # props are weak: the same business type must show in two different models
                votes = collections.Counter(phrase_for(m, props=True) for m in it.get("sample_models", []))
                votes.pop("", None)
                ph = next((p for p, c in votes.most_common(1) if c >= 2), "")
            if tenants:
                shown = tenants[:4]
                if len(tenants) == 1 or len(set(t.split(" - ")[0] for t in tenants)) == 1:
                    ph = ("%s (%s)" % (ph, shown[0])) if ph and shown[0].lower() not in ph else (shown[0] if not ph else ph)
                else:
                    ph = "%s with %s" % (ph or "a building", ", ".join(shown))
            if not ph:
                ph = "a building"
            lines[key] = ph
            counts[ph.split(" (")[0].split(" with ")[0]] += 1
    if a.keep and os.path.exists(a.keep):  # lines for keys the map does not know stay; a known key takes the catalog's words
        for l in open(a.keep, encoding="utf-8", errors="replace"):
            f = l.split(None, 1)
            if len(f) == 2 and not l.startswith("#") and re.fullmatch(r"[0-9a-f]{16}", f[0].lower()):
                k = f[0].lower()
                if k not in lines:
                    lines[k] = f[1].strip()
    with open(a.out, "w", encoding="utf-8", newline="\n") as fo:
        fo.write("# Voice City places: what the model is told of WHERE an NPC is, one line per interior.\n")
        fo.write("# <16 hex: the game's interior key = archetype hash << 32 | float bits of its Z>  <where it is, in words>\n")
        fo.write("# Generated by tools/build-places.py from the map's interior definitions; edit a line by hand and it stays\n")
        fo.write("# (re-run with --keep to preserve hand-written lines).\n")
        for k in sorted(lines):
            fo.write("%s %s\n" % (k, lines[k]))
    print("%d interiors written to %s" % (len(lines), a.out))
    for p, c in counts.most_common(40):
        print("  %5d  %s" % (c, p))


if __name__ == "__main__":
    main()
