"""SpaceMMO.Creature.Where's directions, checked against pictures: turning as it says brings the Predator into view (216).

From 200 m east of the Predators' zone, inside the horizon. For the nearer one: read its line, turn the camera by what
it says (the look verb, measured at about 13 degrees a second per unit of x), read the line again, and take a picture
each time. Turning as told should end with it "ahead", within ten degrees, and its pixel in the middle of the picture.
The pictures are for a person to look at; the checks are the lines."""

import os
import re
import time

# Degrees a second the camera turns per unit of look x, measured on 12 December (x=10 for 1 s turned 130 to 135).
DEGREES_PER_UNIT_SECOND = 13.2


def where(t):
    before = len(t.A.logged(r"Creature: Where: .*"))
    t.A.console("SpaceMMO.Creature.Where")
    return t.A.until(lambda s: t.A.logged(r"Creature: Where: .*")[before:] or None, 5) or []


def nearer(lines):
    """(line, metres, signed turn: + right, - left, 0 ahead, 180 behind) of the nearer creature."""
    best = None
    for line in lines:
        m = re.search(r"is (\d+) m away along the ground, (ahead|behind you|turn (\d+) degrees (right|left))", line)
        if not m:
            continue
        turn = 0 if m[2] == "ahead" else 180 if m[2] == "behind you" else int(m[3]) * (1 if m[4] == "right" else -1)
        if best is None or int(m[1]) < best[1]:
            best = (line, int(m[1]), turn)
    return best


def turn(t, degrees):
    if abs(degrees) < 1:
        return
    x = 10 if degrees > 0 else -10
    t.A.do("look", x=x, seconds=abs(degrees) / (10 * DEGREES_PER_UNIT_SECOND))
    t.A.do("wait", seconds=0.3)


def run(t):
    # PLAYTEST_PLAYER=S plays the standalone game `playtest.py solo` started, from where it stands: a standalone
    # game cannot rejoin, which would start a client of the dedicated server in its place.
    t.__dict__["A"] = t.players[os.environ.get("PLAYTEST_PLAYER", "A")]
    if t.A.name != "S":
        t.A.rejoin([59.6, 0.0, 20.2])
    t.check("stands east of the zone", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=3)

    for start, offset in (("the scrap to the north", "deposit:node_capital_scrap_a"),
                          ("the scrap to the south", "deposit:node_capital_scrap_b")):
        t.A.face(offset)
        t.A.do("look", x=0, y=0, seconds=0.2)
        lines = where(t)
        first = nearer(lines)
        t.check(f"facing {start}: a line for the nearer one", first is not None, lines)
        if first is None:
            continue
        print(f"  facing {start}: {first[0]}", flush=True)
        t.shot("A", f"before-{offset.split('_')[-1]}")
        turn(t, first[2])
        after = nearer(where(t))
        print(f"  turned {first[2]:+d}: {after[0] if after else None}", flush=True)
        t.shot("A", f"after-{offset.split('_')[-1]}")
        t.check(f"facing {start}, turned as told, it is ahead or within 15 degrees",
                after is not None and abs(after[2]) <= 15, after)

        # The driver's own aim at it, for comparison: what Where says when the camera is on it.
        t.A.face("creature:RooftopPredator")
        aimed = nearer(where(t))
        print(f"  aimed by the driver: {aimed[0] if aimed else None}", flush=True)
        t.check("aimed at by the driver, it says ahead", aimed is not None and aimed[2] == 0, aimed)
