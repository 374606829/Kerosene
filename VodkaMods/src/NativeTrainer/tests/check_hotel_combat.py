"""Read an isolated TRAINER_QA_LOBBY + TRAINER_QA_PARTNER run."""
import argparse
from pathlib import Path
import re


def check(log):
    def rows(marker):
        for line in log.splitlines():
            if marker in line:
                yield dict(re.findall(r"(\w+)=([^ ]+)", line))

    def require(ok, reason):
        if not ok:
            raise SystemExit("FAIL " + reason)

    samples = list(rows("QA lobby "))
    require(any(r["room"] == "00000000" and r["k"] == "0" for r in samples), "street control")
    lobby = [r for r in samples if r["room"] == "2AA5E1F0"]
    for step in ("1", "7"):
        off = [r for r in lobby if r["k"] == step and r["mode"] == "0"]
        require(any(int(r["flags"], 16) & 0x44 for r in off), f"input while disabled in phase {step}")
    enabled = [r for r in lobby if r["mode"] == "1" and "hp" in r]
    require(enabled, "inside lobby with a partner")
    frames = [r for r in rows("F5 anytime combat: ") if r["room"] == "2AA5E1F0"]
    totals = {k: sum(int(r.get(k, 0)) for r in frames)
              for k in ("areaBypass", "presses", "entries", "meleeStarts", "fireStarts")}
    require(totals["areaBypass"] and totals["presses"], "local policy and attack input")
    require(totals["meleeStarts"] and any(int(r["flags"], 16) & 1 for r in enabled), "melee task")
    hp = [int(r["hp"]) for r in enabled]
    # A drop can be caused by other NPCs when riot is enabled. Never infer
    # a player hit from the request, task, or health observation alone.
    print("Lobby task checks passed", totals, "partner HP", hp[0], "minimum", min(hp))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("log", type=Path)
    check(parser.parse_args().log.read_text(encoding="utf-8-sig", errors="replace"))
