"""Pinpoint: the Laser Rifle's first active ability, through GAS (task 233, step 2; ADR-0019).

Needs `up --players 3 --races 0 3 3`: A (human, Faction A) shoots; B and C (orcs, Faction B) stand in line in front of
A, as in the beam scenario, so the beam goes through B, whom it marks, into C, whom it does not. It ends with B dead, so
`up` again before a second run.

A buys it first (task 231, step 3) with the console's SpaceMMO.WeaponTree commands; weapon_tree.py does it on the screen: a rifle alone gives nothing, a point is refused to somebody too new to the rifle, and what is equipped is on
its key as soon as the server has read it again, with no rejoining. Right after the fight nothing may be changed.

What it shows, which the headless tests cannot, being one machine:
- Q, by its own binding, fires a full charge's beam at once, and the game server does the same from the press's message;
- it marks the first it hits and no one else, and every machine shows it: a diamond over B on A's and C's, the brackets
  on A's alone, and MARKED on B's own;
- a bolt on somebody marked takes fifteen percent more, decided on the server;
- the mark runs out on every machine when its six seconds do;
- the cooldown is the server's and is shown to its owner: a second press says how long is left and fires nothing;
- it is ready again after twelve seconds;
- a mark ends with the one who carries it.
"""

import re

import playtest
from scenarios import beam

SHOWN = r"Mark: ([^\n]+?) is shown marked\."
GONE = r"Mark: ([^\n]+?) is no longer shown marked\."
MARKED = r"Abilities: character (\d+) marked character (\d+) with shot (\d+) for ([\d.]+) s; they take (\d+)%\."


def give_level(c, level):
    """The Laser Rifle's XP for that level, by SkillCurve's formula: more than anybody could shoot their way to here."""
    xp = sum(int(n + 300 * 2 ** (n / 7)) for n in range(1, level)) // 4 + 1
    playtest.sql(
        f"insert into character_skills(character_id, skill_id, xp) select {c}, id, {xp} from skills where key = 'laser_rifle' "
        f"on conflict (character_id, skill_id) do update set xp = {xp}")


def run(t):
    players = playtest.session()["players"]
    a, b, c = (players[n]["character"] for n in ("A", "B", "C"))
    names = {n: players[n]["name"] for n in ("A", "B", "C")}

    beam.START = beam.mark()
    start = beam.mark()

    for who in (a, b, c):
        beam.finish_story(who)
    beam.arm(a)

    # New to the rifle, whatever was played before this.
    playtest.sql(f"delete from character_weapon_nodes where character_id = {a}")
    playtest.sql(f"delete from character_skills where character_id = {a} and skill_id in (select id from skills where key = 'laser_rifle')")

    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0006))
    t.C.rejoin(on_terra(0.0006 + 0.00007))

    for p in (t.A, t.B, t.C):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)

    def log(p):
        return playtest.read_log(playtest.LOGS / f"Playtest{p.name}.log")

    def sizes():
        return {p.name: len(log(p)) for p in (t.A, t.B, t.C)}

    def said(p, pattern, since, seconds=4):
        return p.until(lambda s: re.findall(pattern, log(p)[since[p.name]:]) or None, seconds)

    # Bought and put on a key, which is how it is come by.
    def tree(command, pattern, seconds=8):
        since = {"A": len(log(t.A))}
        t.A.console(f"SpaceMMO.WeaponTree{command}")
        got = said(t.A, pattern, since, seconds)
        return got[-1] if got else None

    t.check("A holds a rifle", bool(t.A.until(lambda s: s["me"].get("weapon"), 20)), t.A.me)
    t.check("which alone gives A no Pinpoint", t.A.me.get("pinpoint", -1) < 0, t.A.me.get("pinpoint"))
    t.check("a point is refused to somebody new to the rifle",
            tree(".Take pinpoint", r"Weapon tree: refused, (\w+)") == "not_enough_points")

    give_level(a, 21)
    bought = tree(".Take pinpoint", r"Weapon tree: ([^\n]*)")
    t.check("at level 21 it is taken", bool(bought) and "taken: pinpoint;" in bought, bought)
    t.check("and is not on a key until put there", "Q nothing, R nothing, F nothing" in (bought or ""), bought)

    for keys, on in (("- pinpoint -", "R"), ("pinpoint - -", "Q")):
        since = beam.mark()
        tree(f".Equip {keys}", r"Weapon tree: ([^\n]*)")
        got = t.A.until(lambda s: beam.lines(rf"Abilities: character {a} has pinpoint on (\w)\.", since) or None, 10)
        t.check(f"equipped on {on}, the game server has it there", got == [on], got)

    t.check("and it is A's, ready", bool(t.A.until(lambda s: s["me"].get("pinpoint", -1) == 0 or None, 10)), t.A.me.get("pinpoint"))
    empty = sizes()
    t.A.key("R", held=0.05)
    t.check("R, which it was taken off, does nothing", bool(said(t.A, r"Abilities: R pressed with no ability on it\.", empty)))
    t.check("B, with no rifle, has none", t.B.me.get("pinpoint", -1) < 0, t.B.me.get("pinpoint"))

    # Onto B, as the beam scenario does it: taps of the real button, turning left until one reaches B.
    t.A.face(f"player:{names['B']}")
    t.C.face(f"player:{names['B']}")
    t.A.do("wait", seconds=1)
    taken = rf"Combat: character {a} (?:fired shot (\d+);|hit character (\d+) with shot (\d+))"
    on_b = None
    for _ in range(20):
        since = beam.mark()
        t.A.key("LeftMouseButton", held=0.05)
        got = t.A.until(lambda s: beam.lines(taken, since) or None, 1.5)
        if got and got[-1][1] == str(b):
            on_b = got[-1]
            break
        t.A.do("look", x=-1.0)
        t.A.do("wait", seconds=0.3)
    t.check("A's crosshair is on B", bool(on_b))
    if not on_b:
        t.shot("A", "no-b")
        return

    plain = beam.lines(rf"Combat: decided here, (\d+) damage, character {b} ", start)
    t.A.do("wait", seconds=1.5)

    # The press. C looks at B from close behind, so B's diamond on C's screen is the others' view.
    drew, since = sizes(), beam.mark()
    t.A.key("Q", held=0.05)
    got = t.A.until(lambda s: beam.lines(MARKED, since) or None, 5)
    t.shot("A", "pinpoint-hit")
    t.shot("A", "marked-seen-by-A")
    t.shot("B", "marked-seen-by-B")
    t.shot("C", "marked-seen-by-C")

    # The cooldown, on the owner's machine: a press now says so and does nothing. Before what is read from the logs, which
    # took the whole twelve seconds on a busy machine.
    # How much is left depends on how long the pictures took; what it is out of does not.
    on_q = t.A.until(lambda s: s["me"]["abilities"][0]["left"] > 0 and s["me"]["abilities"][0], 2)
    t.check("A's machine counts its cooldown down from twelve",
            bool(on_q) and on_q["left"] <= 12.0 and on_q["cooldown"] == 12.0, on_q)
    t.shot("A", "half-gone")
    mid, begun = sizes(), beam.mark()
    t.A.key("Q", held=0.05)
    early = said(t.A, r"Abilities: Pinpoint is ([\d.]+) s from ready\.", mid)
    t.shot("A", "cooling-down")
    t.check("a press during it says how long is left", bool(early), re.findall(r"Abilities: [^\n]*", log(t.A)[mid["A"]:]))

    used = beam.lines(rf"Abilities: character {a} used Pinpoint with shot (\d+): (\d+) weapon damage, ([\d.]+) heat, pierces (\d+)\.", since)
    t.check("Q fires it on the server as a full charge: 165 weapon damage, 25 heat, pierces 1",
            bool(used) and used[0][1:] == ("165", "25.0", "1"), used or beam.lines(r"(?:Abilities|Combat): [^\n]*", since)[-4:])
    t.check("it marked B, and only B", bool(got) and [m[1] for m in got] == [str(b)], got)
    t.check("for six seconds, taking 115%", bool(got) and abs(float(got[0][3]) - 6.0) < 0.1 and got[0][4] == "115", got)
    t.check("A's own machine drew it on the press", bool(said(t.A, r"Abilities: Pinpoint used, shot \d+\.", drew)))
    t.check("and the server did not refuse it", "the server refused Pinpoint" not in log(t.A)[drew["A"]:])

    hits = beam.lines(rf"Combat: character {a} hit character (\d+) with shot {used[0][0] if used else 0},", since)
    t.check("its beam went through B into C", hits == [str(b), str(c)], hits)

    for p in (t.A, t.C):
        t.check(f"{p.name}'s machine shows B marked", names["B"] in (said(p, SHOWN, drew) or []), re.findall(r"Mark: [^\n]*", log(p)[drew[p.name]:]))
    t.check("the brackets go on for A", "The brackets' target" in re.findall(SHOWN, log(t.A)[drew["A"]:]), "")
    t.check("and for nobody else", all("The brackets' target" not in log(p)[drew[p.name]:] for p in (t.B, t.C)), "")
    t.check("B's own machine says MARKED", "This player" in (said(t.B, SHOWN, drew) or []), re.findall(r"Mark: [^\n]*", log(t.B)[drew["B"]:]))
    t.check("C, hit by the same beam, is not marked", "This player" not in re.findall(SHOWN, log(t.C)[drew["C"]:]), "")

    # It runs out everywhere together: timed by each machine's own log against the server's mark.
    for p, who in ((t.A, names["B"]), (t.C, names["B"]), (t.B, "This player")):
        # By name: the brackets' own end comes first on A's, which the first run took for the mark's.
        t.check(f"the mark ends on {p.name}'s machine", bool(said(p, rf"Mark: {re.escape(who)} is no longer shown marked\.", drew, 9)),
                re.findall(r"Mark: [^\n]*", log(p)[drew[p.name]:]))
    t.check("and nothing was used in the cooldown", not beam.lines(rf"Abilities: character {a} used Pinpoint", begun), "")

    # Ready again, and what a mark is worth: the same tap before and after.
    ready = t.A.until(lambda s: s["me"].get("pinpoint", -1) == 0 or None, 14)
    t.check("after its twelve seconds it is ready again", bool(ready), t.A.me.get("pinpoint"))
    since = beam.mark()
    t.A.key("LeftMouseButton", held=0.05)
    t.A.until(lambda s: beam.lines(rf"Combat: character {a} hit character {b} ", since) or None, 2)
    t.A.do("wait", seconds=1)
    unmarked = beam.lines(rf"Combat: character {a} hit character {b} with shot \d+, (\w+) from the (\w+),[^\n]*\n[^\n]*decided here, (\d+) damage", since)

    since = beam.mark()
    t.A.key("Q", held=0.05)
    t.A.until(lambda s: beam.lines(MARKED, since) or None, 5)
    t.A.do("wait", seconds=0.7)
    since = beam.mark()
    t.A.key("LeftMouseButton", held=0.05)
    t.A.until(lambda s: beam.lines(rf"Combat: character {a} hit character {b} ", since) or None, 2)
    t.A.do("wait", seconds=0.5)
    marked = beam.lines(rf"Combat: character {a} hit character {b} with shot \d+, (\w+) from the (\w+),[^\n]*\n[^\n]*decided here, (\d+) damage", since)
    same = unmarked and marked and unmarked[0][:2] == marked[0][:2]
    t.check("a bolt on B marked does fifteen percent more than the same bolt before",
            bool(same) and abs(int(marked[0][2]) - int(unmarked[0][2]) * 1.15) <= 1.0,
            (unmarked, marked, beam.lines(r"Combat: [^\n]*", since)[-4:]))
    t.check("there were bolts on B before the mark to compare with", bool(plain or unmarked), plain)

    # Killed while marked: bolts until B falls.
    drew = sizes()
    for _ in range(25):
        if t.B.until(lambda s: s["me"].get("dead") or None, 0.1):
            break
        t.A.key("LeftMouseButton", held=0.05)
        t.A.do("wait", seconds=0.55)
    t.check("B is killed", bool(t.B.until(lambda s: s["me"].get("dead") or None, 2)), t.B.me)
    t.check("and is no longer marked", t.B.me.get("marked", 0) == 0, t.B.me.get("marked"))

    # Nothing is changed in a fight, and the last bolt was a moment ago.
    refused = None
    for _ in range(4):
        refused = tree(".Equip - - -", r"Weapon tree: (?:refused, )?(\w+)", 3)
        if refused == "in_combat":
            break
        t.A.do("wait", seconds=1)
    t.check("right after the fight the keys cannot be changed", refused == "in_combat", refused)
    t.A.do("wait", seconds=11)
    price = tree(".Reset", r"Weapon tree: (refused, \w+ \([^\n]*)")
    t.check("a reset past the free levels is not made without its price", "price_changed" in (price or ""), price)
