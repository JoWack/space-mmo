"""SpaceMMO.Creature.Where, and a Predator following without flickering (task 216, after Joe's first playtest).

From Borlash's landing spot the Predators are 600 m to -X. Facing the scrap deposit on +Y, a turn from +Y toward -X is a
turn right; facing the one on -Y, left; facing a creature, ahead. Then walk up to one, let it stand over the player, and
walk away: it should start running once, not swap Run and Idle every frame as it did on 12 December."""

import re


def where(t):
    """The command's lines, as the console answered and as the client logged them."""
    before = len(t.A.logged(r"Creature: Where: .*"))
    output = t.A.console("SpaceMMO.Creature.Where")
    lines = t.A.until(lambda s: t.A.logged(r"Creature: Where: .*")[before:] or None, 5) or []
    return output, lines


def run(t):
    t.A.rejoin([60.0, 0.0, 20.3])
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=3)

    t.A.face("deposit:node_capital_scrap_a")
    output, lines = where(t)
    t.check("the console answered", "Where" in str(output), output)
    t.check("one line for each of the two", len(lines) == 2, lines)
    t.check("both drawn, with a mesh", all("Drawn: shown, mesh set" in l for l in lines), lines)

    for line in lines:
        ground = re.search(r"is (\d+) m away along the ground", line)
        drawn = re.search(r"mesh set, (\d+) m from you", line)
        ok = ground and drawn and abs(int(ground[1]) - int(drawn[1])) < 0.05 * int(ground[1]) + 5
        t.check("drawn where the server puts it", ok, line)

    t.check("facing +Y, they are to the right", all(re.search(r"turn \d+ degrees right", l) for l in lines), lines)

    t.A.face("deposit:node_capital_scrap_b")
    _, lines = where(t)
    t.check("facing -Y, they are to the left", lines and all(re.search(r"turn \d+ degrees left", l) for l in lines), lines)

    t.A.face("creature:RooftopPredator")
    _, lines = where(t)
    t.check("facing one, it is ahead", any("ahead" in l for l in lines), lines)

    # Up to one, and let it stand over the player.
    t.A.goto("creature:RooftopPredator", within=12.0, limit=150)
    t.A.do("wait", seconds=6)
    _, lines = where(t)
    t.check("one stands at arm's length, still",
            any(re.search(r"is [2-4] m away along the ground, .*; standing", l) for l in lines), lines)

    # Walk away for eight seconds, as Joe did, and count what the client played.
    plays = r"Creature: RooftopPredator plays (\w+)"
    before = len(t.A.logged(plays))
    t.A.send("goto", 70, target="station:station_capital_hub", within=10.0, seconds=8, sprint=False)
    played = t.A.logged(plays)[before:]
    t.check("walked away from, it changed clip a few times, not every frame", 1 <= len(played) <= 4, played)

    _, lines = where(t)
    t.check("and it followed", any(re.search(r"is [2-6] m away along the ground", l) for l in lines), lines)
