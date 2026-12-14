"""Shots land under the crosshair in third person (Joe, 14 December): needs `up --players 2`, any races.

Joe: "the shots while in 3rd person don't match up with the crosshair, they drift off from where I'm pointing". Each
own shot logs where the crosshair's ray meets the ground or cover and how far from there the bolt ended
(CombatComponent's LogCrosshairMiss). A fires level at the horizon and at the sand at several distances; every shot
with the ground under the crosshair should end on it. People and creatures under the crosshair were already found by
the aim and are not what this measures. Before the fix: 0.7-3.2 m off, 2.4-6.2 degrees, worst when steepest.
"""

import pathlib
import sys

import playtest

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from rifle import arm  # noqa: E402

MISS = r"Aim: the crosshair is on (.+?) ([\d.]+) m from the camera; the bolt ended ([\d.]+) m from there, ([\d.]+) degrees off"
AIMED = r"Held weapon: \S+ fires, aimed (-?[\d.]+) degrees up \(its own view\)"


def run(t):
    players = playtest.session()["players"]
    for name in ("A", "B"):
        arm(players[name]["character"])

    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0004))  # about 8 m away, turned away from below
    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    # Turned away from B for the sand, so no shot meets B by chance.
    t.A.face(f"player:{players['B']['name']}")
    for _ in range(30):
        t.A.do("look", x=25.0)
    t.A.console("SpaceMMO.Fire")  # up from the back; its bolt leaves the body
    t.A.do("wait", seconds=0.8)

    results = []

    def shoot(label):
        before = len(t.A.logged(MISS))
        t.A.console("SpaceMMO.Fire")
        t.A.do("wait", seconds=0.7)
        got = t.A.logged(MISS)[before:]
        pitch = (t.A.logged(AIMED) or ["?"])[-1]
        if got:
            on, metres, miss, degrees = got[-1]
            results.append((label, pitch, on, float(metres), float(miss), float(degrees)))
            print(f"    {label}: aimed {pitch}, crosshair on {on} at {metres} m, bolt {miss} m off, {degrees} deg")
        else:
            results.append((label, pitch, "?", 0.0, 99.0, 99.0))

    # From level down to steep: one look of 40 turns the view about four degrees.
    shoot("level")
    for step in range(6):
        t.A.do("look", y=-40.0)
        t.A.do("look", y=-40.0)
        shoot(f"down {step + 1}")
    t.shot("A", "a-aiming-down")

    for label, pitch, on, metres, miss, degrees in results:
        if on.startswith("nothing"):
            continue
        t.check(f"{label}: the bolt ends under the crosshair ({on}, {metres:.1f} m)", miss <= max(0.3, metres * 0.02),
                f"{miss:.2f} m off, {degrees:.2f} degrees, aimed {pitch}")
