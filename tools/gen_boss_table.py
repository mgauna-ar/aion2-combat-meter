#!/usr/bin/env python3
"""Dungeon bosses: src/game/data/bosses.tsv to src/game/src/boss_table.inc.

The TSV is the source of truth: one `map id<TAB>npc code<TAB>name` per line, `#` for
comments; the name is there to read, the code is what counts. The .inc is generated
from it and committed, so the build never runs Python.

Usage:
  python3 tools/gen_boss_table.py            write boss_table.inc from the TSV
  python3 tools/gen_boss_table.py --check    fail if the .inc is out of date (make test)
  python3 tools/gen_boss_table.py --import-pages DIR
                                           rebuild the TSV from questlog.gg's dungeon
                                           records saved in DIR (one <id>.json each,
                                           dungeon.get), the ones gen_map_table.py reads

No packet says which monster is a boss. questlog.gg's dungeon records do: each party
dungeon's and raid's tier lists its bosses (`dungeonHasBossNpcs`) by the npc code its
spawn carries, one code per tier. The meter takes a listed code for a boss, and on a
map with a list nothing else (game::map_lists_bosses); elsewhere it goes by max HP and
the spawn's own mark (plugins/combat_meter/AGENTS.md, Boss).

The import rewrites the rows above the TSV's "# By hand" line and keeps that line and
everything after it, and the rows of a map no record lists any more. It reads records
you downloaded yourself (see .claude/skills/after-game-patch): this script never
touches the network.
"""
import argparse
import datetime
import glob
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TSV = os.path.join(ROOT, "src", "game", "data", "bosses.tsv")
INC = os.path.join(ROOT, "src", "game", "src", "boss_table.inc")

HAND_MARKER = "# By hand"
HAND_SECTION = HAND_MARKER + ": bosses captures showed that no record lists. --import-pages keeps this section.\n"

# Every npc code is seven digits from 2,000,000 (proto::plausible_npc_code).
CODE_MIN, CODE_MAX = 2_000_000, 2_999_999


def read_rows(path, start_at_hand=False):
    """[(map id, code, name)] from the TSV, or from its "# By hand" section only."""
    rows, seen = [], {}
    in_hand = False
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if line.startswith(HAND_MARKER):
                in_hand = True
            if not line or line.startswith("#") or (start_at_hand and not in_hand):
                continue
            parts = line.split("\t")
            if len(parts) != 3 or not parts[0].isdigit() or not parts[1].isdigit() or not parts[2]:
                sys.exit(f"{path}:{n}: expected map id<TAB>npc code<TAB>name")
            map_id, code = int(parts[0]), int(parts[1])
            if not CODE_MIN <= code <= CODE_MAX:
                sys.exit(f"{path}:{n}: npc code {code} is not seven digits from 2,000,000")
            if code in seen:
                sys.exit(f"{path}:{n}: npc code {code} already listed, on line {seen[code]}")
            seen[code] = n
            rows.append((map_id, code, parts[2]))
    return rows


def hand_section(path):
    """The TSV from its "# By hand" line on, or a fresh one."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    at = text.find(HAND_MARKER)
    return text[at:] if at >= 0 else HAND_SECTION


def import_pages(folder):
    records = []
    for path in sorted(glob.glob(os.path.join(folder, "*.json"))):
        with open(path, encoding="utf-8") as f:
            try:
                d = json.load(f)["result"]["data"]
            except (ValueError, KeyError, TypeError):
                sys.exit(f"{path}: not a questlog.gg dungeon record")
        if d and "mapId" in d:
            records.append(d)
    if not records:
        sys.exit(f"no questlog.gg dungeon records (*.json) in {folder}")
    hand = read_rows(TSV, start_at_hand=True)
    hand_codes = {code for _, code, _ in hand}
    rows, listed_maps, seen = [], set(), {}
    for d in records:
        map_id = int(d["mapId"])
        for boss in d.get("dungeonHasBossNpcs") or []:
            code_text = str(boss.get("id", ""))
            name = " ".join(str(boss.get("name", "")).split())
            if not code_text.isdigit() or not CODE_MIN <= int(code_text) <= CODE_MAX or not name:
                print(f"questlog.gg map {map_id}: boss {code_text!r} ({name!r}) is no npc code; skipped",
                      file=sys.stderr)
                continue
            code = int(code_text)
            if code in hand_codes:
                continue
            if code in seen:
                print(f"questlog.gg: boss {code} ({name}) on map {map_id} and {seen[code]}; kept "
                      f"{seen[code]}", file=sys.stderr)
                continue
            seen[code] = map_id
            listed_maps.add(map_id)
            rows.append((map_id, code, name))
    if not rows:
        sys.exit(f"no record in {folder} lists a boss")
    # A map no record lists any more keeps its rows, as maps.tsv keeps a map's name:
    # whether the game still loads it is not known, and a list for a map no load
    # carries does no harm.
    kept = 0
    for map_id, code, name in read_rows(TSV):
        if map_id not in listed_maps and code not in seen and code not in hand_codes:
            rows.append((map_id, code, name))
            kept += 1
    if kept:
        print(f"kept the TSV's {kept} bosses of maps no record lists now")
    today = datetime.date.today().isoformat()
    section = hand_section(TSV)  # read before the TSV is truncated below
    with open(TSV, "w", encoding="utf-8", newline="\n") as f:
        f.write(
            "# AION 2 dungeon bosses: the map id, as the map load (21 36) carries it, and the\n"
            "# npc code of each of its bosses, as its spawn (41 36) carries it. The name is\n"
            "# there to read. A listed code is a boss, and on a listed map nothing else is\n"
            "# (game::map_lists_bosses); a map with no rows goes by max HP and the spawn's\n"
            "# own mark (plugins/combat_meter/AGENTS.md, Boss).\n"
            "#\n"
            f"# Source, retrieved {today}: questlog.gg's dungeon records\n"
            "# (questlog.gg/aion-2/en/db/dungeon/<id>), their bosses (dungeonHasBossNpcs).\n"
            "# Every party dungeon's and raid's tier lists them; the Awakening, matched, seal\n"
            "# and Ascension tiers list none. Regenerate with tools/gen_boss_table.py.\n"
        )
        for map_id, code, name in sorted(rows):
            f.write(f"{map_id}\t{code}\t{name}\n")
        f.write("\n" + section)
    print(f"wrote {len(rows)} bosses of {len({m for m, _, _ in rows})} maps to "
          f"{os.path.relpath(TSV, ROOT)}")


def render_inc(rows):
    lines = [
        "// Generated by tools/gen_boss_table.py from src/game/data/bosses.tsv.",
        "// Do not edit: change the TSV and run the script.",
        "// {npc code, map id}, sorted by code for a binary search. The names are in the TSV.",
    ]
    for map_id, code, _ in sorted(rows, key=lambda r: r[1]):
        lines.append(f"{{{code}u, {map_id}u}},")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--import-pages", metavar="DIR")
    args = ap.parse_args()
    if args.import_pages:
        import_pages(args.import_pages)
    text = render_inc(read_rows(TSV))
    if args.check:
        with open(INC, encoding="utf-8") as f:
            if f.read() != text:
                sys.exit("boss_table.inc is out of date: run python3 tools/gen_boss_table.py")
        return
    with open(INC, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(f"wrote {os.path.relpath(INC, ROOT)}")


if __name__ == "__main__":
    main()
