"""The Laser Rifle's shot effects (task 224, piece 3): needs `up --players 2`, any races.

Joe chose the look on 14 December, the impact toned down from its concept: a muzzle flash and light, a white-hot core in
the bolt, and where it lands on the ground a flash, sparks, a puff of dust and a scorch that cools and fades. A and B
stand as rifle.py stands them, A side-on to B, and A shoots the sand a few metres ahead, so B's pictures show the whole
shot from the side and A's from behind.

B's effects play at a twentieth of their speed (SpaceMMO.ShotEffects.Speed) for the pictures that must catch a 0.06 s
flash, and at full speed for the rest; the speed is put back at the end. Visual only: the server's shots are untouched.

What each step shows:
- A's shots into the sand land on the ground on both screens: A's own bolt from its own trace, B's from the server's
  word, which only a re-cooked server sends;
- the flash, sparks and scorch, slowed, from the side; the scorch cooled and fading, at full speed, from behind;
- twenty shots in ten seconds each leave a scorch, about ten at a time. One shooter never reaches the cap of sixteen
  (two shots a second, five seconds each); SpaceMMO.ShotEffects.BoltLandings checks the cap.
"""

import pathlib
import sys
import time

import playtest

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from rifle import arm  # noqa: E402


def run(t):
    players = playtest.session()["players"]
    for name in ("A", "B"):
        arm(players[name]["character"])

    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    lands = r"Bolt: lands on the ground after ([\d.]+) m: a flash, sparks, dust and a scorch, (\d+) of (\d+) kept"
    aimed = r"Held weapon: \S+ fires, aimed (-?[\d.]+) degrees up \(its own view\)"
    speed = r"Shot effects: playing at ([\d.]+) of their speed"

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0002))
    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    # Side-on, as rifle.py turns A: one look turns at most about 6 degrees.
    t.B.face(f"player:{players['A']['name']}")
    t.A.face("station")
    for _ in range(40):
        outpost = [n["turn"] for n in t.A.state()["near"] if n["kind"] == "station"]
        if not outpost or abs(outpost[0]) >= 88:
            break
        t.A.do("look", x=25.0)
    t.A.do("wait", seconds=1.0)

    # Up first: a shot from the back leaves from the body and does not flash, so the pictures are of a raised rifle.
    t.A.console("SpaceMMO.Fire")
    t.A.do("wait", seconds=0.6)

    # Then down at the sand a few metres ahead: looked down until the rifle says it is aimed 12 to 25 degrees down. A
    # look of 8 turns the view 0.85 degrees (measured 14 December); one of 40, about four.
    pitch = None
    for _ in range(15):
        t.A.console("SpaceMMO.Fire")
        t.A.do("wait", seconds=0.6)
        said = t.A.logged(aimed)
        pitch = float(said[-1]) if said else None
        if pitch is not None and -25.0 <= pitch <= -12.0:
            break
        t.A.do("look", y=-40.0 if pitch is None or pitch > -12.0 else 20.0)
    t.check("A aims at the sand a few metres ahead", pitch is not None and -25.0 <= pitch <= -12.0, f"{pitch} degrees")

    # Every shot since then has landed on the ground, on both screens.
    marks = {p.name: len(p.logged(lands)) for p in (t.A, t.B)}

    # The muzzle first, while B faces A and A's rifle is clear of B's own shoulder: slowed twentyfold the 0.06 s flash
    # lasts 1.2 s.
    t.B.console("SpaceMMO.ShotEffects.Speed 0.05")
    t.A.console("SpaceMMO.Fire")
    t.shot("B", "b-sees-the-muzzle-flash-slowed")
    t.A.do("wait", seconds=1.5)

    # B turned right, toward where the shots land, until A is at the left of its screen: facing A put the landing
    # just past the right edge (measured 14 December). x=25 turns about 6 degrees.
    a_name = players["A"]["name"]
    for _ in range(10):
        seen = [n["turn"] for n in t.B.state()["near"] if n["kind"] == "player" and n["name"] == a_name]
        if not seen or seen[0] <= -25:
            break
        t.B.do("look", x=25.0)
    t.check("B looks past A toward where the shots land", bool(seen) and seen[0] <= -20, seen)

    t.check("B's effects are slowed for the pictures", bool(t.B.until(lambda s: t.B.logged(speed) and t.B.logged(speed)[-1] == "0.050", 5)),
            t.B.logged(speed))

    # Slowed twentyfold, the 0.06 s flash lasts 1.2 s and the landing's 0.12 s flash 2.4: a picture straight after the
    # shot catches the muzzle, one a second later the landing, and the scorch glows for twenty.
    t.A.console("SpaceMMO.Fire")
    t.shot("B", "b-sees-the-shot-slowed")
    time.sleep(1.0)
    t.shot("B", "b-sees-it-land-slowed")
    time.sleep(3.0)
    t.shot("B", "b-sees-sparks-and-scorch-slowed")

    t.B.console("SpaceMMO.ShotEffects.Speed 1")
    t.check("B's effects are back to full speed", bool(t.B.until(lambda s: t.B.logged(speed)[-1] == "1.000", 5)), t.B.logged(speed)[-2:])

    for p in (t.A, t.B):
        landed = p.until(lambda s: len(p.logged(lands)) > marks[p.name] or None, 10)
        t.check(f"A's shot lands on the ground on {p.name}'s screen, sparks, dust and a scorch", bool(landed),
                p.logged(lands)[marks[p.name]:][:2])

    # Full speed, from behind: the scorch a second after, cooling, and five seconds after, gone.
    t.A.console("SpaceMMO.Fire")
    time.sleep(0.25)
    t.shot("A", "a-scorch-cooling-from-behind")
    t.shot("B", "b-scorch-cooling")
    time.sleep(3.5)
    t.shot("A", "a-scorch-fading-from-behind")

    # Twenty in ten seconds: each lands with a scorch, the oldest fading as the newest come.
    before = {p.name: len(p.logged(lands)) for p in (t.A, t.B)}
    for _ in range(20):
        t.A.console("SpaceMMO.Fire")
        time.sleep(0.52)
    time.sleep(1.0)
    t.shot("A", "a-after-twenty-shots")
    t.shot("B", "b-after-twenty-shots")

    # B's come by unreliable multicast, and the server drops a click that beats its cooldown, so a few may be missing.
    for p in (t.A, t.B):
        kept = [int(k) for _, k, _ in p.logged(lands)[before[p.name]:]]
        t.check(f"twenty shots each scorch the ground on {p.name}'s screen, a few at a time",
                len(kept) >= 16 and all(k <= 16 for k in kept), kept)
