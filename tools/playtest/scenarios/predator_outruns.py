"""A Predator outruns a walking player and not a sprinting one, its Run played at the speed it moves (task 216, 13 December).

It runs at 8 m/s; a player walks at 6 and sprints at 10.8. Stand by one until it settles, sprint away for four seconds
and stop: the gap has grown, and while it closes the Where line should read about 8 m/s with the 6 m/s Run clip
played about a third faster. Then walk away for six seconds: it should be at arm's length at the end, not trailing at
the distance it set off from, which is what it did when it ran as fast as a player walks."""

import re


def where(t):
    """The nearest Predator's Where line, and its distance."""
    before = len(t.A.logged(r"Creature: Where: .*"))
    t.A.console("SpaceMMO.Creature.Where")
    lines = t.A.until(lambda s: t.A.logged(r"Creature: Where: .*")[before:] or None, 5) or []
    near = min(lines, key=lambda l: int(re.search(r"is (\d+) m away", l)[1]), default="")
    metres = re.search(r"is (\d+) m away", near)
    return near, int(metres[1]) if metres else None


def run(t):
    t.A.rejoin([60.0, 0.0, 20.3])
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=2)

    t.A.goto("creature:RooftopPredator", within=12.0, limit=150)
    t.A.do("wait", seconds=6)
    line, metres = where(t)
    t.check("one stands at arm's length", metres is not None and metres <= 4 and "standing" in line, line)

    # Sprint away and stop. 10.8 against 8 gains 2.8 m a second.
    t.A.send("goto", 70, target="station:station_capital_hub", within=10.0, seconds=4, sprint=True)
    samples = [where(t) for _ in range(3)]
    t.check("sprinting gained on it", samples[0][1] is not None and samples[0][1] >= 8, samples[0][0])

    running = [l for l, _ in samples if "; running." in l]
    pace = [(float(m[1]), float(m[2])) for m in (re.search(r"moving ([\d.]+) m/s, Run at ([\d.]+)x", l) for l in running) if m]
    t.check("closing, it is drawn at about 8 m/s", any(7.0 <= speed <= 8.6 for speed, _ in pace), running)
    t.check("with its Run played about a third faster",
            any(1.15 <= rate <= 1.45 for speed, rate in pace if speed >= 7.0), running)

    t.A.do("wait", seconds=3)
    line, metres = where(t)
    t.check("and it caught up and stood", metres is not None and metres <= 4 and "standing" in line, line)

    # Walk away for six seconds: it catches a walker rather than trailing at the distance it set off from.
    t.A.send("goto", 70, target="station:station_capital_hub", within=10.0, seconds=6, sprint=False)
    line, metres = where(t)
    t.check("a walking player does not lose it", metres is not None and metres <= 3, line)
    t.shot("A", "caught_walking")
