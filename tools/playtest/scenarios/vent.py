"""Vent: the Laser Rifle's second active ability, all its heat let go along the ground (task 231, step 5).

Needs `up --players 3 --races 0 3 3`: A (human, Faction A) uses it; B (orc, Faction B) stands a few metres in front of
A, inside its five metres, and C (the same) stands off to one side, outside them, watching both.

What it shows, which the headless tests cannot, being one machine:
- R, by its own binding, uses it, and the game server does the same from the press's message;
- cold, the press does nothing and spends nothing;
- the server blasts a quarter of a second after the press, hurts B and not C, and throws B about three metres;
- B's own machine, B on A's and C's, and the server all end with B in the same place, B's without a jump;
- every machine draws it: A's from the press, the others' from the server's word;
- overheated, it may still be used, and ends the lock;
- its look, slowed with SpaceMMO.ShotEffects.Speed so that a picture catches it: hot and nearly cold, from the side, from
  A's own eyes, and as B has it coming.
"""

import re

import playtest
from scenarios import beam, pinpoint

USED = r"Abilities: character (\d+) used Vent with shot (\d+), letting go ([\d.]+) heat([^.\n]*)\."
BLASTS = r"Abilities: character (\d+)'s Vent blasts, shot (\d+): (\d+) weapon damage and a ([\d.]+) m shove\."
REACHED = r"Abilities: Vent's blast, shot (\d+), reached (\d+)\."
DRAWN = r"Vent: [^\n]*'s blast at (\d+) heat: ([^\n]*)\."


def run(t):
    players = playtest.session()["players"]
    a, b, c = (players[n]["character"] for n in ("A", "B", "C"))
    names = {n: players[n]["name"] for n in ("A", "B", "C")}

    beam.START = beam.mark()

    for who in (a, b, c):
        beam.finish_story(who)
    beam.arm(a)

    playtest.sql(f"delete from character_weapon_nodes where character_id = {a}")
    pinpoint.give_level(a, 21)

    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy, dz=0.0):
        d = (-1.0, 0.034 + dy, 0.01 + dz)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    # 0.0001 is two metres: B 3 m in front of A, C 8 m to the side of the middle of them.
    b_place = on_terra(0.00015)

    def stand():
        t.A.rejoin(on_terra(0.0))
        t.B.rejoin(b_place)
        t.C.rejoin(on_terra(0.00007, 0.0004))

    stand()

    for p in (t.A, t.B, t.C):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)

    def log(p):
        return playtest.read_log(playtest.LOGS / f"Playtest{p.name}.log")

    def sizes():
        return {p.name: len(log(p)) for p in (t.A, t.B, t.C)}

    def said(p, pattern, since, seconds=4):
        return p.until(lambda s: re.findall(pattern, log(p)[since[p.name]:]) or None, seconds)

    def tree(command, pattern=r"Weapon tree: ([^\n]*)", seconds=8):
        since = {"A": len(log(t.A))}
        t.A.console(f"SpaceMMO.WeaponTree{command}")
        got = said(t.A, pattern, since, seconds)
        return got[-1] if got else None

    def speed(to):
        for p in (t.A, t.B, t.C):
            p.console(f"SpaceMMO.ShotEffects.Speed {to}")

    t.check("A holds a rifle", bool(t.A.until(lambda s: s["me"].get("weapon"), 20)), t.A.me)
    bought = tree(".Take pinpoint vent")
    t.check("Vent is taken", bool(bought) and "vent" in bought and "refused" not in bought, bought)
    since = beam.mark()
    tree(".Equip pinpoint vent -")
    got = t.A.until(lambda s: beam.lines(rf"Abilities: character {a} has vent on (\w)\.", since) or None, 10)
    t.check("and equipped on R, the game server has it there", got == ["R"], got)

    def vent_left():
        return t.A.me["abilities"][1]["left"]

    # Cold: nothing, and nothing spent.
    cold, since = sizes(), beam.mark()
    t.A.key("R", held=0.05)
    t.check("cold, a press says there is nothing to let go", bool(said(t.A, r"Abilities: Vent cannot be used now, at 0 heat\.", cold)),
            re.findall(r"Abilities: [^\n]*", log(t.A)[cold["A"]:]))
    t.check("and spends nothing", vent_left() == 0 and not beam.lines(USED, since), vent_left())

    for p in (t.A, t.C):
        p.face(f"player:{names['B']}")
    t.B.face(f"player:{names['A']}")

    # Up, so what heats the rifle goes over B's head: a look of 40 is about two degrees, no more is taken at once, and
    # ten degrees is an orc's face from here. Down again before any picture of the ground.
    def look_up(turns=13):
        for _ in range(abs(turns)):
            t.A.do("look", y=40.0 if turns > 0 else -40.0)

    look_up()
    t.A.do("wait", seconds=1)
    t.shot("A", "before")
    t.shot("C", "before-seen-by-C")

    def heat(bolts):
        """Bolts over B's head as fast as the rifle allows, until it is overheated or they are spent."""
        for _ in range(bolts):
            t.A.key("LeftMouseButton", held=0.05)
            if t.A.until(lambda s: s["me"].get("overheated") or None, 0.45, every=0.1):
                return True
        return False

    def vent(shots, seconds=6):
        """The press, the pictures, and what everyone said about it."""
        before, began = sizes(), beam.mark()
        t.A.key("R", held=0.05)
        for player, name in shots:
            t.shot(player, name)
        used = t.A.until(lambda s: beam.lines(USED, began) or None, seconds)
        t.A.until(lambda s: beam.lines(REACHED, began) or None, seconds)
        return before, began, used

    def healed():
        t.A.until(lambda s: vent_left() == 0 or None, 20)

    # The first, at its own speed: what it does.
    since = beam.mark()
    heat(9)
    t.check("the bolts that heat it go over B's head", not beam.lines(rf"Combat: character {a} hit [^\n]*", since))
    was = t.B.me["km"]
    before, since, used = vent([])
    hot = float(used[0][2]) if used else 0.0
    t.check("R uses it on the server, with the heat the rifle held", bool(used) and used[0][0] == str(a) and hot > 40.0, used)
    blasts = beam.lines(BLASTS, since)
    t.check("the blast is a bolt's 55 doubled at a hundred heat, and in proportion",
            bool(blasts) and abs(int(blasts[0][2]) - 1.1 * hot) <= 1.0, (blasts, hot))
    t.check("and shoves in proportion", bool(blasts) and abs(float(blasts[0][3]) - 3 * (0.35 + 0.0065 * hot)) < 0.02, blasts)
    hits = beam.lines(rf"Combat: character {a} hit character (\d+) with shot {used[0][1] if used else 0},", since)
    t.check("it hits B and not C", hits == [str(b)], hits)
    t.check("the server did not refuse it", "the server refused Vent" not in log(t.A)[before["A"]:])
    own = said(t.A, r"Abilities: Vent, shot \d+, came back from the server (\d+) ms after the press\.", before)
    t.check("A drew it on the press, before the server's word came back", bool(own), own)

    for p in (t.A, t.B, t.C):
        drawn = said(p, DRAWN, before)
        t.check(f"{p.name}'s machine draws the blast, dust, jets, steam and ring",
                bool(drawn) and "no " not in drawn[0][1] and "a ring to 5.0 m" in drawn[0][1]
                and abs(int(drawn[0][0]) - hot) <= 4, drawn or re.findall(r"Vent: [^\n]*", log(p)[before[p.name]:]))

    # B, thrown. The server's distance, and B's own, and where each machine has B after.
    asked = float(blasts[0][3]) if blasts else 0.0
    server = t.A.until(lambda s: beam.lines(r"shoved ([\d.]+) m in all\.", since) or None, 4)
    t.check("the server throws B that far", bool(server) and abs(float(server[0]) - asked) < 0.25, (server, asked))
    felt = said(t.B, r"shoved (\w+), ([\d.]+) m over [\d.]+ s, playing (\w+)\.", before)
    t.check("B's machine staggers B backward, facing A", bool(felt) and felt[0][0] == "backward", felt)
    went = said(t.B, r"shoved ([\d.]+) m in all\.", before)
    t.check("and B's own steps carry B as far", bool(went) and abs(float(went[0]) - asked) < 0.4, (went, asked))
    for p in (t.A, t.C):
        t.check(f"{p.name} sees B stagger too", bool(said(p, r"shoved backward, [\d.]+ m over [\d.]+ s, playing \w+\.", before)),
                re.findall(r"[^\n]*shoved[^\n]*", log(p)[before[p.name]:]))
    t.B.do("wait", seconds=1)
    now = t.B.me["km"]
    moved = 1000 * sum((x - y) ** 2 for x, y in zip(now, was)) ** 0.5
    t.check("B stands that much further away a second later", abs(moved - asked) < 0.4, (moved, asked))
    left = t.A.me["abilities"][1]
    t.check("it waits out sixteen seconds", 0 < left["left"] <= 16.0 and left["cooldown"] == 16.0, left)
    mid = sizes()
    t.A.key("R", held=0.05)
    t.check("a press in them says how long is left", bool(said(t.A, r"Abilities: Vent is ([\d.]+) s from ready\.", mid)),
            re.findall(r"Abilities: [^\n]*", log(t.A)[mid["A"]:]))

    # Overheated, and slowed so the pictures catch it.
    def again():
        t.B.rejoin(b_place)
        t.B.until(lambda s: s["me"].get("on_ground"), 40)
        healed()
        for p in (t.A, t.C):
            p.face(f"player:{names['B']}")
        t.B.face(f"player:{names['A']}")
        look_up()
        t.A.do("wait", seconds=1)

    again()
    speed(0.05)
    t.check("A's rifle overheats", heat(20), t.A.me)
    look_up(-13)
    before, since, used = vent([("C", "flare-seen-by-C"), ("A", "flare-own"), ("B", "flare-seen-by-B")])
    t.check("overheated, it is used at a hundred, and ends the lock",
            bool(used) and float(used[0][2]) == 100.0 and "ends an overheat" in used[0][3], used)
    t.check("A's rifle is cold at once", not t.A.me.get("overheated") and t.A.me.get("heat", 100) == 0, t.A.me)

    # The blast is a quarter of a second in, five of these: from the line each machine says it with.
    said(t.C, DRAWN, before, 8)
    t.shot("C", "blast-seen-by-C")
    t.shot("A", "blast-own")
    t.shot("B", "blast-seen-by-B")
    t.shot("C", "ring-out-seen-by-C")
    t.A.do("wait", seconds=3)
    t.shot("C", "dust-seen-by-C")
    t.shot("A", "dust-own")
    t.A.do("wait", seconds=6)
    t.shot("C", "settling-seen-by-C")
    speed(1)

    # And with little in it.
    again()
    speed(0.05)
    heat(3)
    look_up(-13)
    before, since, used = vent([])
    t.check("with little heat it is used at little", bool(used) and 5.0 <= float(used[0][2]) < 40.0, used)
    said(t.C, DRAWN, before, 8)
    t.shot("C", "little-seen-by-C")
    t.shot("A", "little-own")
    speed(1)
    t.check("B lives through it all", not t.B.me.get("dead"), t.B.me)
