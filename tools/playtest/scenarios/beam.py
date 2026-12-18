"""The Focused beam: the Laser Rifle's heavy attack, timed and decided on the game server (task 232, piece 2).

Needs `up --players 3 --races 0 3 3`: A (human, Faction A) shoots; B and C (orcs, Faction B) stand in line in front of
A, C a step and a half behind B, so a full charge through B goes on into C.

What it shows, with the fire key's own binding where it can (LeftMouseButton pressed and released through the driver's
`key`, which moves no cursor: the driver's `fire` moves the pointer to the screen's centre, and a captured mouse reads
that as a look -- the first run's camera ended under the body looking at the sky) and the console's SpaceMMO.HoldFire
where a picture has to be taken mid-charge:
- a tap is still a bolt, fired on the release;
- a part charge is timed by the server, and its damage and heat are a part of the way to the full charge's;
- the ring round the crosshair fills, and is full at 1.5 s;
- a full charge goes through B and hits C with the same shot;
- a press during the cooldown charges only from the cooldown's end;
- the beam's look, Joe's "ice at full" (17 December): slowed with SpaceMMO.ShotEffects.Speed so a picture catches it,
  ice at a full charge and orange at a part one, drawn so on B's and C's machines too, from the multicast;
- the charge seen coming (Joe, 18 December: "I'd like others to see a charge coming. Maybe the rifle glows"): on B's
  and C's machines A's shroud glows as A charges and turns ice at full, and stops when it is released; pictures from B;
- a dodge ends a charge: A rolls mid-charge, the press is dropped on A's machine and on the server, nothing fires, and
  B's machine stops showing the glow.
"""

import re

import playtest

SERVER_LOG = playtest.LOGS / "PlaytestServer.log"
CLIENT_LOG = playtest.LOGS / "PlaytestA.log"

START = 0

RELEASED = (r"Combat: character (\d+) released the heavy attack with shot (\d+), charged ([\d.]+) s \((\d+)%\): "
            r"(\d+) weapon damage, ([\d.]+) heat, pierces (\d+)\.")


def lines(pattern, since=None):
    return re.findall(pattern, playtest.read_log(SERVER_LOG)[START if since is None else since:])


def mark():
    return len(playtest.read_log(SERVER_LOG))


def finish_story(c):
    playtest.sql(
        "insert into character_quests(character_id, quest_def_id, state, step_ordinal, step_progress, started_at, completed_at) "
        f"select {c}, id, 'Completed', 1, 0, now(), now() from quest_defs where kind = 'MainStory' "
        f"and id not in (select quest_def_id from character_quests where character_id = {c})")
    playtest.sql(
        "update character_quests set state = 'Completed', completed_at = now() "
        f"where character_id = {c} and quest_def_id in (select id from quest_defs where kind = 'MainStory')")


def arm(c):
    playtest.sql(
        "insert into inventories(character_id, kind, capacity_m3) "
        f"select {c}, 'Equipped', 0 where not exists (select 1 from inventories where character_id = {c} and kind = 'Equipped')")
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at, equipped_slot) "
        "select d.id, i.id, 100, 0, now(), 'Weapon1' from item_defs d, inventories i "
        f"where d.key = 'laser_rifle' and i.kind = 'Equipped' and i.character_id = {c} "
        f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.equipped_slot = 'Weapon1')")


def run(t):
    global START
    START = mark()

    players = playtest.session()["players"]
    a, b, c = (players[n]["character"] for n in ("A", "B", "C"))

    # Nobody under new-player protection: B and C must be hurt, and C by a shot that went through B.
    for who in (a, b, c):
        finish_story(who)
    arm(a)

    # Terra beside its outpost, in Faction A's half (the fight scenario's spot): B 12 m out, C 1.4 m behind B.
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

    t.check("A holds a rifle", bool(t.A.until(lambda s: s["me"].get("weapon"), 15)), t.A.me)
    t.check("with a heavy attack", bool(t.A.until(lambda s: s["me"].get("hasHeavy") or None, 10)), t.A.me)

    b_name = players["B"]["name"]
    t.A.face(f"player:{b_name}")
    t.A.do("wait", seconds=1)

    # Taps with the real button, turning a little left after each miss until one reaches B (the fight scenario's way:
    # facing B puts them behind A's shoulder, and the crosshair over it).
    taken = rf"Combat: character {a} (?:fired shot (\d+);|hit character (\d+) with shot (\d+))"
    on_b = None
    for attempt in range(20):
        since = mark()
        t.A.key("LeftMouseButton", held=0.05)
        got = t.A.until(lambda s: lines(taken, since) or None, 1.5)
        if got and got[-1][1] == str(b):
            on_b = got[-1]
            break
        t.A.do("look", x=-1.0)
        t.A.do("wait", seconds=0.3)

    t.check("a tap of the real button fires a bolt that reaches B", bool(on_b), f"{attempt + 1} taps")
    t.check("and no tap was taken as a heavy attack", not lines(RELEASED), lines(RELEASED))

    if not on_b:
        t.shot("A", "no-b")
        return

    # A part charge: the button held 0.9 s, well after the last tap's cooldown.
    t.A.do("wait", seconds=1.0)
    since = mark()
    t.A.key("LeftMouseButton", held=0.9)
    part = t.A.until(lambda s: lines(RELEASED, since) or None, 3)
    t.check("a 0.9 s hold is the heavy attack, on the server", bool(part), lines(r"Combat: [^\n]*", since)[-3:])

    if part:
        _, shot, charged, percent, damage, heat, pierces = part[0]
        charged, percent, damage, heat, pierces = float(charged), int(percent), int(damage), float(heat), int(pierces)
        f = min(1.0, charged / 1.5)
        t.check(f"timed by the server near the hold: {charged:.2f} s", 0.7 <= charged <= 1.1, charged)
        # Within one: the log prints the time to a hundredth, and 0.92 s is 122.7 or 122.3 by the third decimal.
        t.check(f"{damage} weapon damage, a bolt's 55 rising to 165 with charge", abs(damage - 55 * (1 + 2 * f)) <= 1.0, part[0])
        t.check(f"{heat} heat, a bolt's 8 rising to 25", abs(heat - (8 + 17 * f)) < 0.2, part[0])
        t.check("no pierce short of full", pierces == 0, part[0])
        t.check("and it hit B", bool(lines(rf"Combat: character {a} hit character {b} with shot {shot},", since)),
                lines(rf"Combat: character {a} [^\n]*shot {shot}[^\n]*", since))

    # Waited for, not read once: the client's log reaches the disk after the server's lines can (18 December).
    held = t.A.until(lambda s: re.findall(r"Combat: heavy attack released after ([\d.]+) s held, (\d+)% charged\.",
                                          playtest.read_log(CLIENT_LOG)) or None, 3) or []
    t.check("the player's screen held it 0.9 s", bool(held) and abs(float(held[-1][0]) - 0.9) < 0.1, held[-1:])

    # A full charge, held long enough to take pictures of the ring on the way: through B and into C.
    pierced = None
    for attempt, nudge in enumerate((0.0, 0.15, -0.3)):
        if nudge:
            t.A.do("look", x=nudge)
        t.A.do("wait", seconds=1.2)
        since = mark()

        # Held 3.5 s, and the ring polled rather than slept on: each harness call and picture takes tenths of a
        # second, and the first run's "full" picture, slept for, came after a 2.2 s hold had already let go.
        t.A.console("SpaceMMO.HoldFire 3.5")

        if attempt == 0:
            part = t.A.until(lambda s: s["me"].get("charge", -1) >= 0.3 or None, 2)
            t.check(f"the ring fills ({t.A.me.get('charge', -1):.2f})", bool(part) and t.A.me.get("charge", -1) < 1.0,
                    t.A.me.get("charge"))
            t.shot("A", "charging")
            full = t.A.until(lambda s: s["me"].get("charge", -1) == 1.0 or None, 2.5)
            t.check("and is full by 1.5 s", bool(full), t.A.me.get("charge"))
            t.shot("A", "charged")

        released = t.A.until(lambda s: lines(RELEASED, since) or None, 5)
        if not released:
            continue
        shot = released[0][1]
        t.check(f"full charge {attempt + 1}: charged to 100% on the server, pierces 1",
                released[0][3] == "100" and released[0][6] == "1", released[0])
        t.A.until(lambda s: len(lines(rf"Combat: character {a} hit character \d+ with shot {shot},", since)) >= 2 or None, 2)
        hits = lines(rf"Combat: character {a} hit character (\d+) with shot {shot},([^\n]*)", since)
        if [h[0] for h in hits] == [str(b), str(c)]:
            pierced = hits
            break

    t.check("a full charge went through B into C, one shot", bool(pierced),
            lines(rf"Combat: character {a} [^\n]*", START)[-4:])
    if pierced:
        t.check("the second hit says it pierced", "pierced through 1 before" in pierced[1][1], pierced[1])
        t.check("and the game server decided both", len(lines(r"Combat: decided here, \d+ damage, character "
                                                              rf"(?:{b}|{c}) ", START)) >= 2, "")

    # Pressed inside the cooldown: a tap, then at once a 0.6 s hold. The charge counts from the cooldown's end.
    t.A.do("wait", seconds=1.5)
    since = mark()
    t.A.console("SpaceMMO.Fire")
    t.A.key("LeftMouseButton", held=0.6)
    early = t.A.until(lambda s: lines(RELEASED, since) or None, 3)
    t.check("a hold begun in the cooldown is still a heavy attack", bool(early), lines(r"Combat: [^\n]*", since)[-3:])
    if early:
        t.check(f"charged only from the cooldown's end: {early[0][2]} s of 0.6 held", float(early[0][2]) <= 0.4, early[0])

    # The look (task 232, plan 6), slowed twenty-five times on every machine so the pictures catch a beam that is bright
    # for 0.06 s. Each machine logs what it drew: the others' lines are the multicast carrying the charge.
    def client_log(p):
        return playtest.read_log(playtest.LOGS / f"Playtest{p.name}.log")

    for p in (t.A, t.B, t.C):
        p.console("SpaceMMO.ShotEffects.Speed 0.04")
    t.A.face(f"player:{b_name}")
    t.A.do("wait", seconds=3)

    for name, hold, colour in (("beam-full", 1.9, "in ice"), ("beam-half", 0.95, "in orange")):
        drew = {p.name: len(client_log(p)) for p in (t.A, t.B, t.C)}
        since = mark()
        t.A.console(f"SpaceMMO.HoldFire {hold}")
        released = t.A.until(lambda s: lines(RELEASED, since) or None, 4)
        t.shot("A", name)
        t.shot("C", f"{name}-seen-by-C")
        pattern = r"Beam: (\d+)% charged, (in \w+), [\d.]+ m to ([^,]+), out through (\d+)"
        for p in (t.A, t.B, t.C):
            seen = p.until(lambda s: re.findall(pattern, client_log(p)[drew[p.name]:]) or None, 3)
            t.check(f"{name}: {p.name}'s machine drew it {colour}", bool(seen) and seen[0][1] == colour, seen)
        if released and name == "beam-full":
            t.check("out through B on A's screen", re.findall(pattern, client_log(t.A)[drew["A"]:])[:1] != []
                    and re.findall(pattern, client_log(t.A)[drew["A"]:])[0][3] == "1",
                    re.findall(pattern, client_log(t.A)[drew["A"]:]))
        t.A.do("wait", seconds=2.5)

    for p in (t.A, t.B, t.C):
        p.console("SpaceMMO.ShotEffects.Speed 1")

    # The charge seen coming. Only A holds a rifle, so a shroud line in B's or C's log is A's, as their machine drew it.
    a_name = players["A"]["name"]
    t.B.face(f"player:{a_name}")
    t.A.face(f"player:{b_name}")
    t.A.do("wait", seconds=2)

    def shroud(p, since_len, what):
        return p.until(lambda s: (what in client_log(p)[since_len:]) or None, 4)

    drew = {p.name: len(client_log(p)) for p in (t.A, t.B, t.C)}
    since = mark()
    t.A.console("SpaceMMO.HoldFire 3.2")
    for p in (t.B, t.C):
        t.check(f"{p.name}'s machine shows A's shroud glowing as A charges", bool(shroud(p, drew[p.name], "shroud glows with a charge")),
                re.findall(r"Held weapon: [^\n]*", client_log(p)[drew[p.name]:])[-3:])
    # And at the muzzle, the end B faces: full on others' machines, dimmed on A's own.
    for p in (t.B, t.C):
        t.check(f"{p.name}'s machine lights A's muzzle as A charges",
                bool(p.until(lambda s: re.search(r"muzzle gathers a charge\.", client_log(p)[drew[p.name]:]) or None, 4)),
                re.findall(r"Held weapon: [^\n]*muzzle[^\n]*", client_log(p)[drew[p.name]:])[-3:])
    t.check("A's own machine lights it dimmed", bool(shroud(t.A, drew["A"], "muzzle gathers a charge, dimmed for its owner")),
            re.findall(r"Held weapon: [^\n]*muzzle[^\n]*", client_log(t.A)[drew["A"]:])[-3:])
    t.shot("B", "charge-rising-seen-by-B")
    for p in (t.A, t.B, t.C):
        t.check(f"{p.name}'s machine shows it full, in ice", bool(shroud(p, drew[p.name], "shows a full charge, in ice")),
                re.findall(r"Held weapon: [^\n]*", client_log(p)[drew[p.name]:])[-3:])
    t.shot("B", "charge-full-seen-by-B")
    t.shot("A", "charge-full-own")
    released = t.A.until(lambda s: lines(RELEASED, since) or None, 5)
    t.check("and it was released as a full charge", bool(released) and released[0][3] == "100", released)
    for p in (t.B, t.C):
        t.check(f"{p.name}'s machine stops showing it once it is released",
                bool(shroud(p, drew[p.name], "shroud shows no charge")),
                re.findall(r"Held weapon: [^\n]*", client_log(p)[drew[p.name]:])[-3:])
        t.check(f"and its muzzle goes dark on {p.name}'s machine", bool(shroud(p, drew[p.name], "muzzle shows no charge")),
                re.findall(r"Held weapon: [^\n]*muzzle[^\n]*", client_log(p)[drew[p.name]:])[-3:])

    # A dodge ends a charge: on A's machine at once, on the server from the dodge it steps itself, and so for B.
    t.A.do("wait", seconds=2)
    drew = {p.name: len(client_log(p)) for p in (t.A, t.B, t.C)}
    since = mark()
    t.A.console("SpaceMMO.HoldFire 3.0")
    t.check("B sees the next charge begin", bool(shroud(t.B, drew["B"], "shroud glows with a charge")),
            re.findall(r"Held weapon: [^\n]*", client_log(t.B)[drew["B"]:])[-3:])
    t.A.key("LeftControl", held=0.1)
    dropped = t.A.until(lambda s: ("the press was dropped, dodged" in client_log(t.A)[drew["A"]:]) or None, 3)
    t.check("A's dodge drops the press on A's machine", bool(dropped),
            re.findall(r"Combat: [^\n]*", client_log(t.A)[drew["A"]:])[-4:])
    ended = t.A.until(lambda s: lines(r"Combat: character \d+'s charge ended without a shot, ([^.\n]+)\.", since) or None, 3)
    t.check("and the server ends its charge", bool(ended), lines(r"Combat: [^\n]*", since)[-4:])
    t.check("B's machine stops showing it", bool(shroud(t.B, drew["B"], "shroud shows no charge"))
            and bool(shroud(t.B, drew["B"], "muzzle shows no charge")),
            re.findall(r"Held weapon: [^\n]*", client_log(t.B)[drew["B"]:])[-3:])
    t.A.do("wait", seconds=3.5)
    t.check("and nothing fired when the button came up", not lines(rf"Combat: character {a} (?:fired|hit) [^\n]*", since)
            and not lines(RELEASED, since), lines(rf"Combat: character {a} [^\n]*", since))
    t.check("the server stepped the dodge itself", bool(lines(r"dodges \((?:roll|hop)\) on the server", since)),
            lines(r"[^\n]*dodges[^\n]*", since)[-2:])
