"""Visits all five worlds and takes a picture of each, from where a new character starts."""

import json
import pathlib

UNIVERSE = pathlib.Path(__file__).resolve().parents[3] / "data" / "universe" / "origin.json"

# Kilometres: what every planet is drawn at, whatever its content says (task 123), and clear of the highest hill.
DRAWN_RADIUS = 20.3


def run(t):
    for body in json.loads(UNIVERSE.read_text(encoding="utf-8"))["bodies"]:
        # The Capital has no start of its own; this is half a kilometre from Borlash.
        along = body.get("startDirection") or [0.0, 0.0, 1.0]
        place = [c + DRAWN_RADIUS * d for c, d in zip(body["systemPosition"], along)]

        t.A.rejoin(place)

        grounded = t.A.until(lambda s: s["me"].get("on_ground"), 30)
        there = t.A.me["km"]
        away = sum((a - b) ** 2 for a, b in zip(there, place)) ** 0.5
        t.check(f"stands on {body['name']}", grounded and away < 1.0, f"{away:.2f} km from where it was put")

        # Terrain, its palette and the light all arrive after the pawn does.
        t.A.do("wait", seconds=5)
        t.shot("A", body["key"])
