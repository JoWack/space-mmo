"""Strafe legs with the rifle up (task 224 piece 1b): needs `up --players 2 --races X Y`.

With the rifle drawn the body faces the aim, so stepping sideways or back used to play the forward walk sliding that
way. SpaceMMO.Strafe.EachRaceStrafesOnItsFeet measures the feet; this is the look, which a headless run cannot give.
A fires to bring the rifle up, turns to face B 4 m away, and holds D (sidestep right) and then S (back), while B
watches head-on and A's own camera follows from behind. Each step is pictured three times, 0.3 s apart.

What each step shows:
- `b-sees-a-strafing-right-<n>`: A's legs stepping sideways across B's view, chest and rifle still toward B, feet not
  in a forward stride;
- `b-sees-a-backing-<n>`: A stepping backwards away from B, rifle still on B;
- `a-strafing-right-<n>`, `a-backing-<n>`: the same from A's own camera, from behind.

The key is a full stick, 6 m/s: A is some 8 m off by B's first picture, small on B's screen. A's own pictures are the
ones to judge the legs by; B's show the copy keeps stepping the same way.
"""

import pathlib
import sys

import playtest

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from rifle import arm  # noqa: E402


def run(t):
    players = playtest.session()["players"]
    for name in ("A", "B"):
        arm(players[name]["character"])

    # Terra beside its outpost, as rifle.py stands its pair 4 m apart.
    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0002))
    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    a_name = players["A"]["name"]
    b_name = players["B"]["name"]
    up = r"Held weapon: (\S+)'s laser_rifle comes to the hands"

    # The shot goes at the outpost, not at B; the rifle stays up 20 s after it, long enough for both steps.
    t.A.face("station")
    since = len(t.A.logged(up))
    t.A.console("SpaceMMO.Fire")
    t.check("A's rifle comes to the hands", bool(t.A.until(lambda s: len(t.A.logged(up)) > since or None, 3)),
            t.A.logged(up)[since:])

    t.A.face(f"player:{b_name}")
    t.B.face(f"player:{a_name}")
    t.A.do("wait", seconds=0.8)

    for key, step in (("D", "strafing-right"), ("S", "backing")):
        t.A.do("key", key=key, edge="down")
        t.A.do("wait", seconds=0.5)
        speed = t.A.me.get("speed_mps")
        for n in range(1, 4):
            # A sidestep at 6 m/s soon leaves a fixed view: B keeps turning to it.
            t.B.face(f"player:{a_name}")
            t.shot("B", f"b-sees-a-{step}-{n}")
            t.shot("A", f"a-{step}-{n}")
            t.A.do("wait", seconds=0.3)
        t.A.do("key", key=key, edge="up")
        t.check(f"A moves while {step}", (speed or 0) > 3.0, f"{speed} m/s")
        t.A.do("wait", seconds=0.6)
        t.A.face(f"player:{b_name}")
        t.B.face(f"player:{a_name}")
