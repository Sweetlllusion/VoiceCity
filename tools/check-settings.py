#!/usr/bin/env python
"""Keeps settings.schema.json (what the launcher's Settings tab and docs/settings.md show) honest against plugin/config.cpp (what the plugin
really reads and writes into a fresh VoiceCity.llm.ini).

  python -I tools/check-settings.py              check; exit 1 and say what differs
  python -I tools/check-settings.py --markdown   check, then rewrite docs/settings.md from the schema

A key is "in sync" when config.cpp parses it (k == "key"), the schema lists it, and the default in config.cpp's ini template is the schema's
default. A key that is optional (a commented line in the template, like reasoning) is not required to be in the template.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCHEMA = ROOT / "config" / "settings.schema.json"
CONFIG = ROOT / "plugin" / "config.cpp"


def c_string_literals(text):
    """The concatenated C string literals between 'kLlmIni[] =' and the closing ';', with escapes decoded (only \\n, \\\\, \\")."""
    start = text.index("kLlmIni[] =")
    end = text.index(";\n", start)
    body = text[start:end]
    out = []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', body):
        s = m.group(1)
        s = s.replace("\\n", "\n").replace('\\"', '"').replace("\\\\", "\\")
        out.append(s)
    return "".join(out)


def template_defaults(text):
    d = {}
    for line in c_string_literals(text).split("\n"):
        if not line or line.startswith("#"):
            continue
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def main():
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    cfg = CONFIG.read_text(encoding="utf-8")
    parsed = set(re.findall(r'k == "([a-z_0-9]+)"', cfg))
    tmpl = template_defaults(cfg)
    entries = {}
    problems = []
    for g in schema["groups"]:
        for s in g["settings"]:
            if s["key"] in entries:
                problems.append("schema lists %s twice" % s["key"])
            entries[s["key"]] = s
    for k in sorted(parsed - set(entries)):
        problems.append("config.cpp reads %s but settings.schema.json does not list it" % k)
    for k in sorted(set(entries) - parsed):
        problems.append("settings.schema.json lists %s but config.cpp does not read it" % k)
    for k, s in sorted(entries.items()):
        if s.get("optional"):
            if k in tmpl:
                problems.append("%s is optional in the schema but is a live line in the config.cpp template" % k)
            continue
        if k not in tmpl:
            problems.append("%s is missing from the ini template in config.cpp" % k)
            continue
        want = str(s["default"])
        have = tmpl[k]
        if s["type"] == "float":
            same = abs(float(have or 0) - float(want or 0)) < 1e-9
        else:
            same = have == want
        if not same:
            problems.append("%s: the template default is %r, the schema says %r" % (k, have, want))
        if s["type"] in ("int", "float") and not (s["min"] <= float(want) <= s["max"]):
            problems.append("%s: the default %s is outside its own range %s..%s" % (k, want, s["min"], s["max"]))
        for r in s.get("requires", []):
            if r not in entries:
                problems.append("%s requires %s, which is not in the schema" % (k, r))
    for k in sorted(set(tmpl) - set(entries)):
        problems.append("the ini template has %s, which the schema does not list" % k)

    if problems:
        print("settings are out of sync:")
        for p in problems:
            print("  - " + p)
        return 1
    print("settings in sync: %d keys" % len(entries))

    if "--markdown" in sys.argv:
        lines = ["# Settings (VoiceCity.llm.ini)", "",
                 "Generated from `config/settings.schema.json` by `python -I tools/check-settings.py --markdown`: edit the schema, not this file.",
                 "The launcher's **Settings** tab edits these. A change applies when the game starts or after a reload (Insert).",
                 "`tested: no` means it has not been seen working in the game yet.", ""]
        for g in schema["groups"]:
            lines += ["## " + g["title"], "", g["blurb"], "", "| Key | Default | Range | Needs | Since | Tested | What it does |", "|---|---|---|---|---|---|---|"]
            for s in g["settings"]:
                rng = ""
                if s["type"] in ("int", "float"):
                    rng = "%s..%s%s" % (s["min"], s["max"], (" " + s["unit"]) if s.get("unit") else "")
                elif s["type"] == "select":
                    rng = " / ".join(o or "(empty)" for o in s["options"])
                default = "(empty)" if str(s["default"]) == "" else str(s["default"])
                lines.append("| `%s` | %s | %s | %s | %s | %s | **%s.** %s |" % (
                    s["key"], default, rng, ", ".join("`%s`" % r for r in s.get("requires", [])) or "", s["since"],
                    "yes" if s["tested"] else "no", s["title"], s["help"].replace("|", "/")))
            lines.append("")
        (ROOT / "docs" / "settings.md").write_text("\n".join(lines), encoding="utf-8")
        print("wrote docs/settings.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
