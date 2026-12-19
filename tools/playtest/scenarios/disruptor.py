"""Disruptor bolt: the Laser Rifle's third active ability, which interrupts and slows (task 231, step 5).

Needs `up --players 3 --races 0 3 3`: A (human, Faction A) uses it on B (orc, Faction B), who has a rifle too, and C
(the same) stands off to one side watching both.

What it shows, which the headless tests cannot, being one machine:
- Q, by its own binding, fires it, and the game server does the same from the press's message;
- B's charge stops: on the server, on B's own machine, where the press is dropped with the button still held, and on C's,
  and the release after it fires nothing;
- every machine draws it: A's bolt from the press, the others' from the server's word; the charge bursting at B's muzzle,
  the arcs over B until the slow ends;
- B's screen says INTERRUPTED and SLOWED, and A's says INTERRUPTED under the damage;
- B, walking, goes at seven tenths of their speed for three seconds, the same on B's machine as on the server;
- a Vent stopped in its quarter second never blasts, on any machine;
- MARKED and SLOWED at once, one above the other;
- over a Rooftop Predator, whose body is another shape: the arcs, its run slowed, and, if one of two tries is in time, its
  blow stopped.
Its look is slowed with SpaceMMO.ShotEffects.Speed so that a picture catches it; the arcs over a body are timed by the
server's clock, and are not.
"""

import re
import threading

import playtest
from scenarios import beam, pinpoint

USED = r"Abilities: character (\d+) used Disruptor bolt with shot (\d+): (\d+) weapon damage, ([\d.]+) heat\."
DISRUPTED = r"Abilities: character (\d+) disrupted ([^\n]+?) with shot (\d+): interrupted (a charge|a Vent|a blow|nothing), slowed to (\d+)% for ([\d.]+) s\."


def run(t):
    players = playtest.session()["players"]
    a, b, c = (players[n]["character"] for n in ("A", "B", "C"))
    names = {n: players[n]["name"] for n in ("A", "B", "C")}

    beam.START = beam.mark()

    for who in (a, b, c):
        beam.finish_story(who)
    for who in (a, b):
        beam.arm(who)
        playtest.sql(f"delete from character_weapon_nodes where character_id = {who}")
        pinpoint.give_level(who, 21)

    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy, dz=0.0):
        d = (-1.0, 0.034 + dy, 0.01 + dz)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    # 0.0001 is two metres: B 5 m in front of A, C 4 m to the side of B, where every picture is close enough to read.
    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.00025))
    t.C.rejoin(on_terra(0.0002, 0.0002))

    everyone = (t.A, t.B, t.C)
    for p in everyone:
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)

    def log(p):
        return playtest.read_log(playtest.LOGS / f"Playtest{p.name}.log")

    def sizes():
        return {p.name: len(log(p)) for p in everyone}

    def said(p, pattern, since, seconds=5):
        return p.until(lambda s: re.findall(pattern, log(p)[since[p.name]:]) or None, seconds, every=0.1)

    def tree(p, command, seconds=8):
        since = {p.name: len(log(p))}
        p.console(f"SpaceMMO.WeaponTree{command}")
        got = said(p, r"Weapon tree: ([^\n]*)", since, seconds)
        return got[-1] if got else None

    def speed(to):
        for p in everyone:
            p.console(f"SpaceMMO.ShotEffects.Speed {to}")

    def left(p, slot):
        return p.me["abilities"][slot]["left"]

    def ready(p, slot, seconds=20):
        return p.until(lambda s: s["me"]["abilities"][slot]["left"] == 0 or None, seconds)

    for p in (t.A, t.B):
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 20)), p.me)

    bought = tree(t.A, ".Take pinpoint disruptor_bolt")
    t.check("A takes Disruptor bolt", bool(bought) and "disruptor_bolt" in bought and "refused" not in bought, bought)
    since = beam.mark()
    tree(t.A, ".Equip disruptor_bolt - pinpoint")
    got = t.A.until(lambda s: beam.lines(rf"Abilities: character {a} has ([^\n]*)\.", since) or None, 10)
    t.check("and has it on Q on the game server", bool(got) and "disruptor_bolt on Q" in got, got)
    tree(t.B, ".Take vent")
    tree(t.B, ".Equip - vent -")

    t.A.face(f"player:{names['B']}")
    t.B.face(f"player:{names['A']}")
    t.C.face(f"player:{names['B']}")
    t.A.do("wait", seconds=1)

    # Onto B with taps of the real button, as the beam scenario does it.
    taken = rf"Combat: character {a} (?:fired shot (\d+);|hit character (\d+) with shot (\d+))"

    def onto_b():
        for _ in range(24):
            since = beam.mark()
            t.A.key("LeftMouseButton", held=0.05)
            got = t.A.until(lambda s: beam.lines(taken, since) or None, 1.5, every=0.1)
            if got and got[-1][1] == str(b):
                return True
            t.A.do("look", x=-1.0)
            t.A.do("wait", seconds=0.3)
        return False

    if not t.check("A's crosshair is on B", onto_b()):
        t.shot("A", "no-b")
        return

    # ---- A charge, stopped.
    t.A.do("wait", seconds=3)
    speed(0.05)
    before, since = sizes(), beam.mark()
    t.B.console("SpaceMMO.HoldFire 9")
    charging = t.B.until(lambda s: s["me"].get("charge", -1) >= 0.5 or None, 4, every=0.05)
    t.check("B is charging", bool(charging), t.B.me.get("charge"))
    t.shot("C", "charging-seen-by-C")
    t.A.key("Q", held=0.05)

    shots = [threading.Thread(target=t.shot, args=(n, name)) for n, name in (
        ("C", "stopped-seen-by-C"), ("B", "stopped-seen-by-B"), ("A", "stopped-seen-by-A"))]
    for each in shots:
        each.start()
    for each in shots:
        each.join()
    t.shot("C", "burst-seen-by-C")
    t.shot("C", "slowed-seen-by-C")
    t.shot("B", "slowed-seen-by-B")

    used = t.A.until(lambda s: beam.lines(USED, since) or None, 4)
    t.check("Q fires it on the server as a bolt: 55 weapon damage, 8 heat", bool(used) and used[0][2:] == ("55", "8.0"), used)
    did = beam.lines(DISRUPTED, since)
    t.check("it stopped B's charge, and slows B to 70% for 3 s",
            bool(did) and did[0][1] == f"character {b}" and did[0][3:] == ("a charge", "70", "3.0"), did)
    t.check("the server did not refuse it", "the server refused Disruptor" not in log(t.A)[before["A"]:])
    t.check("B's machine drops the press, the button still down",
            bool(said(t.B, r"Combat: the press was dropped, interrupted\.", before)))
    t.check("B's screen says INTERRUPTED, the ring breaking",
            bool(said(t.B, r"Mark: INTERRUPTED is shown, the ring breaking\.", before)))
    t.check("and SLOWED", bool(said(t.B, r"Mark: SLOWED is shown\.", before)))
    t.check("A is told it stopped something", bool(said(t.A, r"Abilities: shot \d+ interrupted \S+, (\d+) ms after the press\.", before)))

    for p in everyone:
        burst = said(p, r"Shock: a charge (\d+)% full bursts at the muzzle, (\d+) arcs( and smoke)?\.", before)
        t.check(f"{p.name}'s machine bursts B's charge at the muzzle", bool(burst) and int(burst[0][0]) >= 45 and burst[0][1:] == ("5", " and smoke"), burst)
        arcs = said(p, r"Shock: \S+ is slowed, drawn with (\d+) arcs between (\d+) bones( and a pool of light)?\.", before)
        t.check(f"{p.name}'s machine draws the arcs over B, once", len(arcs or []) == 1 and int(arcs[0][0]) >= 3 and int(arcs[0][1]) >= 12, arcs)
        lands = said(p, r"Disruptor bolt: lands on (\w+)", before, 8)
        t.check(f"{p.name}'s machine lands the bolt on somebody", lands == ["somebody"], lands)

    t.check("SLOWED goes when the slow does", bool(said(t.B, r"Mark: SLOWED is no longer shown\.", before, 6)))
    t.B.do("wait", seconds=5)
    t.check("the held button, let go at last, fires nothing",
            not beam.lines(rf"Combat: character {b} (?:released|fired|hit)", since), beam.lines(rf"Combat: character {b} [^\n]*", since))
    speed(1)

    # ---- Walking, and the slow on their legs. B comes at A, so stays under the crosshair.
    t.B.rejoin(on_terra(0.0012))
    t.B.until(lambda s: s["me"].get("on_ground"), 40)
    t.B.face(f"player:{names['A']}")
    t.A.face(f"player:{names['B']}")
    t.A.do("wait", seconds=1)
    t.check("A's crosshair is on B, further off", onto_b())
    ready(t.A, 0)
    before, since = sizes(), beam.mark()
    t.B.press("W")
    t.B.do("wait", seconds=1.0)
    free = t.B.me["speed_mps"]
    t.A.key("Q", held=0.05)
    hit = t.A.until(lambda s: beam.lines(DISRUPTED, since) or None, 2, every=0.05)
    t.B.do("wait", seconds=0.8)
    slowed = [t.B.me["speed_mps"] for _ in range(4)]
    t.shot("A", "walking-seen-by-A")
    said(t.B, r"Mark: SLOWED is no longer shown\.", before, 6)
    t.B.do("wait", seconds=0.5)
    again = t.B.me["speed_mps"]
    t.B.release("W")
    t.check("the bolt reaches B as B walks", bool(hit), hit)
    t.check("B walks at seven tenths of their speed", free > 1 and all(abs(v / free - 0.7) < 0.03 for v in slowed), (free, slowed))
    t.check("and at all of it when it ends", abs(again / max(free, 0.01) - 1.0) < 0.03, (free, again))
    t.check("nothing under way, nothing stopped", bool(hit) and hit[0][3] == "nothing" and "INTERRUPTED" not in log(t.B)[before["B"]:], hit)

    # ---- The bolt on its way, a two-hundredth as fast: 3.75 m/s.
    t.B.rejoin(on_terra(0.00025))
    t.B.until(lambda s: s["me"].get("on_ground"), 40)
    t.B.face(f"player:{names['A']}")
    t.A.face(f"player:{names['B']}")
    t.A.do("wait", seconds=1)
    t.check("A's crosshair is on B, back where they were", onto_b())
    ready(t.A, 0)
    speed(0.005)
    t.A.key("Q", held=0.05)
    t.shot("C", "bolt-seen-by-C")
    t.shot("C", "bolt-seen-by-C-later")
    speed(1)

    # ---- A Vent, stopped before its blast: a quarter of a second to do it in, so several tries.
    stopped = None
    for _ in range(4):
        t.A.face(f"player:{names['B']}")
        ready(t.A, 0)
        ready(t.B, 1)
        for _ in range(3):
            t.B.key("LeftMouseButton", held=0.05)
            t.B.do("wait", seconds=0.35)
        if not onto_b():
            continue
        before, since = sizes(), beam.mark()
        press = threading.Thread(target=t.B.key, args=("R",), kwargs={"held": 0.05})
        press.start()
        t.A.key("Q", held=0.05)
        press.join()
        did = t.A.until(lambda s: beam.lines(DISRUPTED, since) or None, 3, every=0.1)
        if did and did[0][3] == "a Vent":
            stopped = did
            break
    if t.check("a Vent is stopped in its quarter second", bool(stopped), stopped or did):
        t.A.do("wait", seconds=1)
        t.check("the server never blasts it", not beam.lines(rf"Abilities: character {b}'s Vent blasts", since))
        for p in everyone:
            t.check(f"nor does {p.name}'s machine draw it", "'s blast at" not in log(p)[before[p.name]:]
                    and bool(said(p, r"Abilities: a Vent of [^\n]* was interrupted\.", before)))
        t.check("B's screen says INTERRUPTED, with no ring to break", bool(said(t.B, r"Mark: INTERRUPTED is shown\.", before)))

    # ---- Marked and slowed.
    ready(t.A, 0)
    ready(t.A, 2)
    t.A.face(f"player:{names['B']}")
    if onto_b():
        t.A.do("wait", seconds=3)
        t.A.key("F", held=0.05)
        t.A.do("wait", seconds=0.7)
        t.A.key("Q", held=0.05)
        t.B.until(lambda s: s["me"].get("slowed", 0) > 0 or None, 2, every=0.05)
        t.shot("B", "marked-and-slowed")
        both = t.B.me
        t.check("B is marked and slowed at once", both.get("marked", 0) > 0 and both.get("slowed", 0) > 0, (both.get("marked"), both.get("slowed")))

    # ---- A Rooftop Predator, at the edge of its zone on the Capital.
    zone = (-0.029986509105671005, 0.0, 0.9995503035223668)
    t.A.rejoin([60.0 + zone[0] * 20.3, 0.0, zone[2] * 20.3])
    t.A.until(lambda s: s["me"].get("on_ground"), 40)
    ready(t.A, 0)
    beast = r"Abilities: character \d+ disrupted Rooftop Predator with shot \d+: interrupted (a blow|nothing), slowed to 70%"
    before, since = sizes(), beam.mark()

    def nearest():
        found = sorted(n["metres"] for n in t.A.state()["near"] if n["kind"] == "creature")
        return found[0] if found else 999

    for _ in range(40):
        if t.A.me.get("dead"):
            break
        if nearest() > 15:
            t.A.send("goto", 30, target="creature:RooftopPredator", within=12.0, seconds=3)
            continue
        t.A.face("creature:RooftopPredator")
        t.A.key("Q", held=0.05)
        got = t.A.until(lambda s: beam.lines(beast, since) or None, 1, every=0.05)
        if got or t.A.me.get("dead"):
            break
        t.A.do("look", x=-1.5)
        ready(t.A, 0)
    t.shot("A", "predator-slowed")
    t.shot("A", "predator-slowed-later")
    t.check("a Predator is slowed", bool(beam.lines(beast, since)), beam.lines(r"Abilities: [^\n]*", since)[-3:])
    arcs = said(t.A, r"Shock: \S+ is slowed, drawn with (\d+) arcs between (\d+) bones", before)
    t.check("with arcs over its body", bool(arcs) and int(arcs[0][0]) >= 3 and int(arcs[0][1]) >= 12, arcs)

    # Its blows are due under half a second after it starts one; the headless test is the proof, this is a look at it.
    for _ in range(2):
        ready(t.A, 0)
        if t.A.me.get("dead") or not t.A.send("face", target="creature:RooftopPredator")["ok"]:
            print("  it killed A first", flush=True)
            break
        since = beam.mark()
        if t.A.until(lambda s: beam.lines(r"Creature: RooftopPredator #\d+ of \w+ attacks", since) or None, 6, every=0.02):
            t.A.key("Q", held=0.05)
            t.shot("A", "predator-swing")
            t.A.do("wait", seconds=0.5)
            print("  its blow:", beam.lines(beast, since), flush=True)
