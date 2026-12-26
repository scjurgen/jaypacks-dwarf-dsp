#!/usr/bin/env python3
"""What the free knobs do in each factory script of a plugin, taken from the scripts' header comments.

Ship Ahoy and Dissanova have two knobs without a meaning of their own, X and Y; the running script decides what they do
and says so in its header comment, in two lines:

  -- X: what X does
  -- Y: what Y does          (or "-- X, Y: not used")

Jays Organ has five knobs, Colour, Shape, Percussion, Click and Bass, with a line for each.

The table in docs/plugins/<plugin>.md between <!-- xy:begin --> and <!-- xy:end --> is generated from
plugins/<plugin>/scripts/*.lua in the order of the Script port (plugins/<plugin>/<plugin>.json); tools/test_script_headers.py
fails when a script lacks the lines or the table differs, so they cannot go stale.

As a script:
  script_headers.py update [plugin]   rewrite the table from the scripts (default: every plugin that has one)
  script_headers.py check [plugin]    exit 1 if a script lacks the lines or the table is out of date

Standard library only.
"""

import json
import re
import sys
from pathlib import Path

REPO_DIR = Path(__file__).resolve().parent.parent
BEGIN = "<!-- xy:begin -->"
END = "<!-- xy:end -->"
PLUGINS = ("shipahoy", "dissanova", "particklelay", "jaysorgan")
KNOBS = {"jaysorgan": ("Colour", "Shape", "Percussion", "Click", "Bass")}


def paths(plugin):
    """(page, scripts folder, blueprint) of a plugin."""
    return (REPO_DIR / "docs" / "plugins" / f"{plugin}.md", REPO_DIR / "plugins" / plugin / "scripts",
            REPO_DIR / "plugins" / plugin / f"{plugin}.json")


PAGE, SCRIPTS, BLUEPRINT = paths("shipahoy")
LINE = re.compile(r"^--\s*(X|Y|X, Y|Colour|Shape|Percussion|Click|Bass):\s*(.+?)\s*$", re.M)


def knobs(blueprint):
    """The names of the plugin's free knobs."""
    return KNOBS.get(blueprint.stem, ("X", "Y"))


def factory_scripts(blueprint=BLUEPRINT):
    """[(menu name, file stem)] of the plugin's own scripts, in the order of the Script port (the entries before User 1)."""
    port = next(p for p in json.loads(blueprint.read_text())["ports-control"] if p["symbol"] == "script")
    names = []
    for item in port["listitems"]:
        if item.startswith("User "):
            break
        names.append((item, item.lower().replace(" ", "-")))
    return names


def header_lines(text):
    """{"X": text, "Y": text} from a script's header comment; "X, Y: not used" gives both the same text."""
    found = {}
    for key, value in LINE.findall(text):
        for axis in key.split(", "):
            found.setdefault(axis, value)
    return found


def missing(scripts=SCRIPTS, blueprint=BLUEPRINT):
    """The scripts of the Script port that lack the line of a knob, or whose file does not exist."""
    problems = []
    for menu, stem in factory_scripts(blueprint):
        path = scripts / f"{stem}.lua"
        if not path.exists():
            problems.append(f"{menu}: {path.name} does not exist")
            continue
        lines = header_lines(path.read_text(encoding="ascii"))
        for axis in knobs(blueprint):
            if axis not in lines:
                problems.append(f"{menu}: no '-- {axis}:' line in {path.name}")
    return problems


def table(scripts=SCRIPTS, blueprint=BLUEPRINT):
    names = knobs(blueprint)
    rows = ["| Script | " + " | ".join(names) + " |", "|---" * (len(names) + 1) + "|"]
    for menu, stem in factory_scripts(blueprint):
        lines = header_lines((scripts / f"{stem}.lua").read_text(encoding="ascii"))
        rows.append(f"| {menu} (`{stem}.lua`) | " + " | ".join(lines[name] for name in names) + " |")
    return "\n".join(rows)


def updated(page_text, new_table):
    begin = page_text.index(BEGIN) + len(BEGIN)
    end = page_text.index(END)
    return page_text[:begin] + "\n" + new_table + "\n" + page_text[end:]


def main(argv):
    if len(argv) not in (2, 3) or argv[1] not in ("update", "check") or (len(argv) == 3 and argv[2] not in PLUGINS):
        print(__doc__)
        return 2
    status = 0
    for plugin in (argv[2],) if len(argv) == 3 else PLUGINS:
        page, scripts, blueprint = paths(plugin)
        problems = missing(scripts, blueprint)
        if problems:
            print("\n".join(problems))
            status = 1
            continue
        text = page.read_text(encoding="ascii")
        fresh = updated(text, table(scripts, blueprint))
        if argv[1] == "check":
            if fresh != text:
                print(f"{page.relative_to(REPO_DIR)}: the table of the knobs is out of date (script_headers.py update {plugin})")
                status = 1
        else:
            page.write_text(fresh, encoding="ascii")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
