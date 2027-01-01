"""Reads VoiceCity.conversations.jsonl and prints the conversations as a transcript.

    python -I tools\conversations.py [FILE] [--last N] [--npc NUMBER] [--session ID] [--follow]

FILE defaults to VoiceCity.conversations.jsonl in the mods folder ($VOICECITY_MODS, else the loader's). Each scene (a conversation with one NPC) is
printed as a header (who the NPC is, where, when, what it remembered of you), then its turns, then a summary line. The
file is only read: it is safe to run while the game is on. --follow keeps printing new events as they are written.
"""
import argparse
import json
import os
import sys
import time


def default_path():
    mods = os.environ.get("VOICECITY_MODS")
    if not mods:
        base = os.environ.get("LOCALAPPDATA", ".")
        candidates = [os.path.join(base, name, "mods") for name in ("larp", "victory", "darner")]
        mods = next((c for c in candidates if os.path.isdir(c)), candidates[0])
    return os.path.join(mods, "VoiceCity.conversations.jsonl")


def read_events(path, offset=0):
    events = []
    with open(path, "rb") as f:
        f.seek(offset)
        data = f.read()
        offset += len(data)
    for raw in data.decode("utf-8", "replace").splitlines():
        raw = raw.strip()
        if not raw:
            continue
        try:
            events.append(json.loads(raw))
        except ValueError:
            continue  # a line cut in the middle of a write: it is read again next time
    return events, offset


def clock(e):
    t = e.get("t", "")
    return t[11:19] if len(t) >= 19 else t


def fmt_event(e):
    kind = e.get("event")
    if kind == "session":
        return "=== session %s (%s) ===" % (e.get("session"), e.get("note", ""))
    if kind == "scene_start":
        lines = [
            "",
            "--- scene %s  %s  NPC #%s  (%s) ---" % (e.get("scene"), clock(e), e.get("npc"), e.get("npc_sex", "")),
            "  who:      %s" % e.get("persona", ""),
        ]
        if e.get("story_character"):
            lines.append("  story:    %s" % e["story_character"])
        where = ", ".join(x for x in [e.get("place"), e.get("street"), e.get("clock")] if x)
        lines.append("  where:    %s%s" % (where, " (indoors)" if e.get("indoors") else ""))
        if e.get("ped_model"):
            lines.append("  model:    %s   voice %s%s" % (e["ped_model"], e.get("voice", ""), "   [scripted menu]" if e.get("scripted_menu") else ""))
        lines.append("  mood:     %s" % e.get("mood", ""))
        if e.get("remembers"):
            lines.append("  remembers:")
            lines += ["    - " + n for n in e["remembers"]]
        lines.append("  context:  %s" % e.get("context", ""))
        if e.get("relation"):
            lines.append("  to you:   %s" % e["relation"])
        return "\n".join(lines)
    if kind == "turn":
        you = e.get("you_said") or ""
        how = e.get("how", "")
        lines = []
        if e.get("news"):
            lines.append("    %s" % e["news"].strip())
        if e.get("mode") == "spoken":
            lines.append("  [%s] YOU (spoken): %s" % (clock(e), you))
        else:
            lines.append("  [%s] YOU (menu: %s): %s" % (clock(e), e.get("you_choice", "?"), you or "(nothing said)"))
        said = e.get("npc_said") or "(nothing)"
        extra = []
        if e.get("mood"):
            extra.append("mood " + e["mood"])
        if e.get("act") and e["act"] != "stay":
            extra.append("act " + e["act"])
        if e.get("model_ms"):
            extra.append("%d ms" % e["model_ms"])
        if e.get("source") != "model":
            extra.append("%s%s" % (e.get("source"), ": " + e["miss"] if e.get("miss") else ""))
        lines.append("           NPC (%s): %s   [%s]" % (how, said, "; ".join(extra)))
        offers = [x for x in (e.get("next_a"), e.get("next_x")) if x]
        if offers:
            lines.append("           next: %s" % " / ".join(offers))
        return "\n".join(lines)
    if kind == "act":
        done = e.get("done")
        if done == e.get("asked"):
            return "           * the NPC does: %s" % done
        return "           * the NPC would %s but does not: %s" % (e.get("asked"), e.get("why_not", ""))
    if kind == "scene_end":
        return "  --- scene %s ended (%s) after %s s, %s turns, mood %s%s" % (
            e.get("scene"), e.get("why"), e.get("seconds"), e.get("turns"), e.get("mood"),
            ("\n      gist: " + e["gist"]) if e.get("gist") else "")
    return "  %s" % json.dumps(e, ensure_ascii=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", nargs="?", default=default_path())
    ap.add_argument("--last", type=int, help="only the last N scenes")
    ap.add_argument("--npc", type=int, help="only this NPC number (as in VoiceCity.log)")
    ap.add_argument("--session", help="only this session id (the date and time the game started the mod)")
    ap.add_argument("--follow", action="store_true", help="keep printing events as they are written")
    args = ap.parse_args()

    if not os.path.exists(args.file):
        sys.exit("no such file: %s" % args.file)
    events, offset = read_events(args.file)
    if args.session:
        events = [e for e in events if e.get("session") == args.session]
    if args.npc is not None:
        events = [e for e in events if e.get("npc") == args.npc or e.get("event") == "session"]
    if args.last:
        starts = [i for i, e in enumerate(events) if e.get("event") == "scene_start"]
        if len(starts) > args.last:
            events = events[starts[-args.last]:]
    for e in events:
        print(fmt_event(e))
    sys.stdout.flush()
    while args.follow:
        time.sleep(1.0)
        more, offset = read_events(args.file, offset)
        for e in more:
            if args.npc is not None and e.get("npc") != args.npc and e.get("event") != "session":
                continue
            print(fmt_event(e))
        sys.stdout.flush()


if __name__ == "__main__":
    main()
