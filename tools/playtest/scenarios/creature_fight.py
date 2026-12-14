"""Fighting a Rooftop Predator (task 218): needs `up --players 2`.

Two players with rifles walk out from Borlash to the Predators' zone. A Predator notices them, runs at them and rakes
whoever it is after; both shoot the nearest one until it dies. They are in a pair, as capital.md places them, so a
player may die first: that is a death by a creature, and is checked as one.

What each step shows:
- a Predator attacks at arm's length, and its claws land on the game server, 50 a blow, and reach the victim's screen;
- shots meet it where it stands, and its health falls by what each took;
- it dies at 0, falls (Die on the clients), and its kill goes in the fight report at once;
- the kill pays its kind's 110 weapon XP to everyone who hurt it, once each, and to nobody else;
- a player it kills dies like any other, with the creature named as the killer, and can respawn.
"""

import re
import threading
import time

import playtest


SERVER_LOG = playtest.LOGS / "PlaytestServer.log"
START = 0


def log():
    return playtest.read_log(SERVER_LOG)[START:]


def lines(pattern):
    return re.findall(pattern, log())


def one(query):
    rows = playtest.sql(query)
    return rows[0][0] if rows and rows[0] else ""


def arm(c):
    """A laser rifle in Weapon 1, as fight.py arms its players."""
    playtest.sql(
        "insert into inventories(character_id, kind, capacity_m3) "
        f"select {c}, 'Equipped', 0 where not exists (select 1 from inventories where character_id = {c} and kind = 'Equipped')")
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at, equipped_slot) "
        "select d.id, i.id, 100, 0, now(), 'Weapon1' from item_defs d, inventories i "
        f"where d.key = 'laser_rifle' and i.kind = 'Equipped' and i.character_id = {c} "
        f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.equipped_slot = 'Weapon1')")


def rifle_xp(c):
    return int(one(f"select coalesce(sum(s.xp), 0) from character_skills s join skills k on k.id = s.skill_id "
                   f"where s.character_id = {c} and k.key = 'laser_rifle'") or 0)


def run(t):
    global START
    START = len(playtest.read_log(SERVER_LOG))

    players = playtest.session()["players"]
    ids = {name: players[name]["character"] for name in ("A", "B")}
    clients = {"A": t.A, "B": t.B}

    for c in ids.values():
        arm(c)

    xp_before = {name: rifle_xp(c) for name, c in ids.items()}
    deaths_query = ("select count(*) from death_records where character_id = {} "
                    "and killer_creature_key = 'creature_rooftop_predator' and killer_character_id is null")
    deaths_before = {name: int(one(deaths_query.format(c))) for name, c in ids.items()}

    # The Predators' zone, zone_capital_predators_west: its centre, on the Capital (centre [60, 0, 0], drawn 20 km);
    # B 4 m to one side, not behind A: a body a shot may not hurt still stops it, and on the first run B spent a
    # dozen shots on A's back. They wander up to 120 m from it.
    zone = (-0.029986509105671005, 0.0, 0.9995503035223668)
    t.A.rejoin([60.0 + zone[0] * 20.3, 0.0, zone[2] * 20.3])
    t.B.rejoin([60.0 + zone[0] * 20.3, 0.004, zone[2] * 20.3])

    for p in clients.values():
        t.check(f"{p.name} stands at Borlash", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    # Both shoot the nearest Predator until one dies, or both of them do; while none is within a rifle's easy reach,
    # a few seconds' walk toward it. A walk answers only when it ends, so the steps are short: on the first run
    # here a long walk out returned after the Predator had already killed A, who never fired. A missed shot turns a
    # little left, as fight.py's do: the camera sits behind the right shoulder. Each player on a thread of its own:
    # taking turns in one loop, each fired at half a player's rate, and the Predator won against whichever it chose.
    hit = r"Combat: character (\d+) hit Rooftop Predator with shot \d+, [\d.]+ m, for (\d+); left on (\d+)/(\d+)"
    killed = r"Creature: RooftopPredator #(\d+) of (\w+) killed; its kill pays (.*)\."
    missed = r"Combat: character {} fired shot \d+; it stopped"
    began = time.time()

    def fight(name, p):
        while not lines(killed) and time.time() - began < 150:
            state = p.state()

            if state["me"].get("dead"):
                return

            creatures = [n for n in state["near"] if n["kind"] == "creature"]

            if not creatures or creatures[0]["metres"] > 30:
                p.send("goto", 30, target="creature:RooftopPredator", within=25.0, seconds=2)
                continue

            p.face("creature:RooftopPredator")
            misses = len(lines(missed.format(ids[name])))
            p.console("SpaceMMO.Fire")
            p.do("wait", seconds=0.25)

            if len(lines(missed.format(ids[name]))) > misses:
                p.do("look", x=-1.5)

            if name == "A" and len(lines(hit)) in (4, 5) and not t.shots:
                t.shot("A", "fighting")

    fighters = [threading.Thread(target=fight, args=item) for item in clients.items()]
    for fighter in fighters:
        fighter.start()
    for fighter in fighters:
        fighter.join()

    fired = {name: len(lines(rf"Combat: character {c} (?:fired|hit)")) for name, c in ids.items()}
    t.check("both fired", all(fired.values()), fired)

    # A shot never stops at somebody it may not hurt: an ally in the way is passed through, and named.
    t.check("no shot was spent on an ally", not lines(r"Combat: refused here, not_allowed"),
            lines(r"Combat: character \d+ hit character \d+ with shot \d+[^\n]*")[:3])
    through = lines(r"Combat: character \d+ (?:hit Rooftop Predator with|fired) shot \d+[^\n]*whom it may not hurt")
    print(f"  ({len(through)} shots went through an ally{': ' + through[0] if through else ''})")

    attacked = lines(r"Creature: RooftopPredator #\d+ of \w+ attacks ([^,]+),")
    t.check("a Predator, hurt, attacks at arm's length", bool(attacked), attacked[:3])

    angered = lines(r"Creature: RooftopPredator #\d+ of \w+ (?:is angered by|notices) ([^,]+),")
    t.check("going for whoever hurt it, or noticed it", bool(angered), angered[:3])

    blow = r"Combat: Rooftop Predator's blow takes (\d+) from character (\d+), left on (\d+)/(\d+)"
    blows = lines(blow)
    t.check("its claws land on the game server, 50 a blow", bool(blows) and all(b[0] == "50" for b in blows), blows[:4])

    if blows:
        clawed = next(name for name, c in ids.items() if str(c) == blows[0][1])
        shown = clients[clawed].me.get("health")
        t.check(f"and reach {clawed}'s screen: their health is below full, or they are dead",
                shown is not None and (shown < 1000 or clients[clawed].me.get("dead")), shown)

    hits = lines(hit)
    t.check("shots meet it", bool(hits), f"{len(hits)} hits")
    t.check("its health falls by what each took",
            all(int(h[2]) == 900 - sum(int(x[1]) for x in hits[:i + 1]) for i, h in enumerate(hits[:5]))
            if len(set(h[3] for h in hits)) == 1 else True,
            hits[:5])

    kills = lines(killed)
    t.check("a Predator is killed", bool(kills), kills or f"{len(hits)} hits, none killing")

    if kills:
        t.shot("A", "killed")
        fell = t.A.until(lambda s: t.A.logged(r"Creature: RooftopPredator plays Die") or None, 5)
        t.check("it falls on A's screen", bool(fell), fell)

        reported = t.A.until(lambda s: lines(r"Fight: report \S+ sent, [^\n]*1 creatures killed") or None, 5)
        t.check("its kill goes in a report at once", bool(reported), reported)

        # Since it last went home whole: a Predator that loses whom it chased heals and forgets who hurt it, as it
        # did on the third run, where A hurt it, died, and B killed it alone and alone was paid.
        whole = log().rfind(f"RooftopPredator #{kills[0][0]} of {kills[0][1]} is whole again")
        since = re.findall(hit, log()[max(whole, 0):])
        paid = {int(c) for c in re.findall(r"character (\d+) with laser_rifle", kills[0][2])}
        hurters = {int(h[0]) for h in since}
        t.check("it pays everyone who hurt it since it last went home, once each", paid == hurters,
                f"pays {paid}, hurt by {hurters}")

        t.A.until(lambda s: lines(r"Fight: report \S+ applied") or None, 10)

        for name, c in ids.items():
            gained = rifle_xp(c) - xp_before[name]
            expected = 110 if c in paid else 0
            t.check(f"{name}'s rifle XP: the kill's 110 if it paid them, and nothing for the hits", gained == expected,
                    f"{gained} gained")

    # Anyone it killed: a death with the Predator for its killer, costed after the API has it, and a respawn.
    for name, c in ids.items():
        p = clients[name]

        if not p.me.get("dead"):
            continue

        deaths = int(one(deaths_query.format(c))) - deaths_before[name]
        t.check(f"{name}, killed by a Predator, is on record as killed by one", deaths == 1, f"{deaths} new")
        t.check(f"{name}'s death went to the API at once",
                bool(lines(rf"Fight: report \S+ sent, [^\n]*killed by creatures")), "no report with a creature's death")

        p.console("SpaceMMO.Respawn")
        back = p.until(lambda s: not s["me"].get("dead"), 15)
        t.check(f"{name} respawns", bool(back), p.me)

    t.check("the server logged no warnings in the fight",
            not re.findall(r"Warning: .*(Fight|Creature|Combat)", log()), re.findall(r"Warning: .*", log())[:5])
