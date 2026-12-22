"""Verify one isolated TrainerStoryProbe + TrainerHomeWalkProbe log."""
import argparse
from pathlib import Path
import re


# Captured room keys, independent of the plugin's inside flag. In particular
# the Bayside corridor and dwelling share a single interior handle.
ROOMS = {
    "4D939C16": "23337FB1",
    "1BCF77B3": "709B882B",
    "DA92912C": "8747BB64",
    "043D579A": "347A8750",
    "457990F4": "0FA3DB00",
}
OUTSIDE = {"4D939C16": "00000000", "1BCF77B3": "EA5C7C26"}


def require(ok, message):
    if not ok:
        raise SystemExit(f"FAIL {message}")


def check(text, doors):
    markers = re.findall(r"map markers=(\d+)/5", text)
    require(markers and markers[0] == "5" and markers[-1] == "0", "map creation/removal")
    for error in ("reservation dropped", "room arrival not confirmed", "faulted", "activation failed",
                  "door crossing timed out", "door destination unavailable"):
        require(error not in text, error)
    if doors:
        require("room arrival requested" not in text, "unexpected quick travel into room")
    samples = [dict(re.findall(r"(\w+)=(\S+)", row)) for row in text.splitlines() if "QA walk hub=" in row]
    for hub in OUTSIDE if doors else ROOMS:
        room = ROOMS[hub]
        require(f"residence occupied hub={hub}" in text, f"{hub} not occupied")
        rows = [row for row in samples if row["hub"] == hub]
        live = [row for row in rows if int(row["active"]) and row["walking"] == "1"]
        inside = [row for row in live if row["room"] == room and row["inside"] == "1"]
        require(inside, f"{hub} no active script while walking in {room}")
        if doors:
            first = rows.index(inside[0])
            require(any(r["room"] == OUTSIDE[hub] for r in rows[:first]), f"{hub} start outside")
            require(any(r["room"] == OUTSIDE[hub] and r["returning"] == "1" and int(r["active"])
                        for r in rows[first+1:]), f"{hub} return outside")
        else:
            require(re.search(fr"room arrival verified hub={hub} .*detail={room}", text),
                    f"{hub} wrong landing")
            require(min(float(r["distance"]) for r in inside) < 1.0, f"{hub} interior walk")
        print(f"PASS {hub} room={room} active={inside[0]['active']} samples={len(inside)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--doors", action="store_true", help="check the motel and Bayside round trips")
    args = parser.parse_args()
    check(args.log.read_text(encoding="utf-8", errors="replace"), args.doors)
