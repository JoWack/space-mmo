"""Z draws and stows the rifle, and a sprint lowers it (task 230): needs `up --players 2 --races X Y`.

Joe, 15 December: "lower the rifle when sprinting. Can we also set the hotkey of 'z' for stowing/unstowing the equipped
weapon?" SpaceMMO.Rifle.DrawnByChoice and SpaceMMO.Strafe.EachRaceStrafesOnItsFeet hold the rules and the legs; this is
the key itself reaching the game, the server telling the other player, and the look. B stands 4 m off, watching A.

What each step shows:
- `a-drawn-with-z`, `b-sees-a-drawn-with-z`: A's rifle in the hands, aimed, after Z and no shot;
- `b-sees-a-sprinting-<n>`, `a-sprinting-<n>`: A sprinting across B's view, side-on to B, the rifle in the hands pointing
  at the ground ahead, the body facing where it runs (from behind, on A's own screen, a broad body hides the rifle);
- `a-stowed-with-z`, `b-sees-a-stowed-with-z`: the rifle back on A's back.
Checked from the logs: Z draws and stows on both machines, the rifle stays up past the 20 s a shot gives, and a shot
fired mid-sprint ends the sprint though Shift is still held.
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
    down = r"Held weapon: (\S+)'s laser_rifle goes on the back"

    def changed(p, pattern, since, seconds=3):
        return bool(p.until(lambda s: len(p.logged(pattern)) > since or None, seconds))

    t.A.face(f"player:{b_name}")
    t.B.face(f"player:{a_name}")
    t.A.do("wait", seconds=1.0)

    # Z, pressed as a player does: up on A's own screen, and on B's once the server has told it.
    a_up, b_up = len(t.A.logged(up)), len(t.B.logged(up))
    t.A.key("Z")
    t.check("Z draws A's rifle on A's screen", changed(t.A, up, a_up), t.A.logged(up)[a_up:])
    t.check("Z draws A's rifle on B's screen", changed(t.B, up, b_up), t.B.logged(up)[b_up:])
    t.A.do("wait", seconds=0.6)
    t.shot("A", "a-drawn-with-z")
    t.shot("B", "b-sees-a-drawn-with-z")

    # Past the 20 s a shot keeps it up: drawn by choice, it stays.
    a_down, b_down = len(t.A.logged(down)), len(t.B.logged(down))
    t.A.do("wait", seconds=22.0)
    t.check("Drawn with Z, it is still up 22 s on", len(t.A.logged(down)) == a_down and len(t.B.logged(down)) == b_down,
            t.A.logged(down)[a_down:] + t.B.logged(down)[b_down:])

    # Sprint across B's view, so B sees the lowered rifle side-on: A faces the outpost and turns until B is square to
    # its side, as rifle_fit.py stands them.
    t.A.face("station")
    for _ in range(40):
        beside = [n["turn"] for n in t.A.state()["near"] if n["kind"] == "player"]
        if not beside or 80 <= abs(beside[0]) <= 100:
            break
        t.A.do("look", x=25.0)
    beside = [n["turn"] for n in t.A.state()["near"] if n["kind"] == "player"]
    t.check("B is square to A's side, to see the sprint side-on", bool(beside) and 75 <= abs(beside[0]) <= 105, beside)
    t.A.do("key", key="W", edge="down")
    t.A.do("key", key="LeftShift", edge="down")
    t.A.do("wait", seconds=0.5)
    sprint = t.A.me.get("speed_mps") or 0
    t.check("A sprints", sprint > 9.0, f"{sprint} m/s")
    for n in range(1, 3):
        t.B.face(f"player:{a_name}")
        t.shot("B", f"b-sees-a-sprinting-{n}")
        t.shot("A", f"a-sprinting-{n}")

    # A shot mid-sprint ends it, with Shift still held.
    shots = r"Combat: shot (\d+) sent"
    since = len(t.A.logged(shots))
    t.A.console("SpaceMMO.Fire")
    t.check("A fires mid-sprint", changed(t.A, shots, since), t.A.logged(shots)[since:])
    t.A.do("wait", seconds=1.0)
    after = t.A.me.get("speed_mps") or 0
    t.check("The shot ended the sprint, Shift still held", 3.0 < after < 7.0, f"{after} m/s")
    t.A.do("key", key="LeftShift", edge="up")
    t.A.do("key", key="W", edge="up")
    t.A.do("wait", seconds=1.0)

    # Z again: back on the back on both screens, though A fired a moment ago.
    a_down, b_down = len(t.A.logged(down)), len(t.B.logged(down))
    t.A.face(f"player:{b_name}")
    t.B.face(f"player:{a_name}")
    t.A.key("Z")
    t.check("Z stows A's rifle on A's screen", changed(t.A, down, a_down), t.A.logged(down)[a_down:])
    t.check("Z stows A's rifle on B's screen", changed(t.B, down, b_down), t.B.logged(down)[b_down:])
    t.A.do("wait", seconds=0.6)
    t.shot("A", "a-stowed-with-z")
    t.shot("B", "b-sees-a-stowed-with-z")
