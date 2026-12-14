"""How the rifle sits on each body (task 225): needs `up --players 2 --races X Y`; run it twice to see all four.

Joe, 14 December: "Looks like it's inside the Orc's back when stowed, and the human hand isn't fully on the gun when
equipped". SpaceMMO.Rifle.FitsEveryBody measures both against the skin; this is the look, which a headless run
cannot give. Each player in turn is pictured from behind on their own screen and side-on on the other's, 2 m away,
first with the rifle on the back and then drawn.

What each step shows:
- `<p>-holstered-from-behind`, `<q>-sees-<p>-holstered`: the rifle across the back, clear of it, on any body;
- `<p>-drawn-from-behind`, `<q>-sees-<p>-drawn`: both hands closed on the rifle, the left under the fore-grip.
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

    # Terra beside its outpost, as rifle.py stands its pair, but 2 m apart rather than 4: the hands are small.
    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0001))
    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    up = r"Held weapon: (\S+)'s laser_rifle comes to the hands"

    for p, q in ((t.A, t.B), (t.B, t.A)):
        lo, hi = p.name.lower(), q.name.lower()
        p_name = players[p.name]["name"]

        # Side-on: p faces the outpost, which puts q straight ahead or behind, then turns until it is 90 degrees off.
        q.face(f"player:{p_name}")
        p.face("station")
        for _ in range(40):
            outpost = [n["turn"] for n in p.state()["near"] if n["kind"] == "station"]
            if not outpost or abs(outpost[0]) >= 88:
                break
            p.do("look", x=25.0)
        p.do("wait", seconds=1.5)
        q.face(f"player:{p_name}")
        q.do("wait", seconds=1.0)
        beside = [n["turn"] for n in p.state()["near"] if n["kind"] == "player"]
        t.check(f"{q.name} is beside {p.name}, to see the rifle side-on", bool(beside) and 60 <= abs(beside[0]) <= 120, beside)

        t.shot(p.name, f"{lo}-holstered-from-behind")
        t.shot(q.name, f"{hi}-sees-{lo}-holstered")

        since = len(p.logged(up))
        p.console("SpaceMMO.Fire")
        t.check(f"{p.name}'s rifle comes to the hands", bool(p.until(lambda s: len(p.logged(up)) > since or None, 3)),
                p.logged(up)[since:])
        p.do("wait", seconds=0.6)
        t.shot(p.name, f"{lo}-drawn-from-behind")
        t.shot(q.name, f"{hi}-sees-{lo}-drawn")
