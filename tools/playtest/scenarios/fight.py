"""A fight the game server decides and reports behind (task 205): needs `up --players 2 --races 0 3`.

A (human, Faction A) and B (orc, Faction B) stand together on Terra, in A's half of faction space, where a local may
engage an intruder. Both are given a laser rifle. A has the main story done; B has not, so B is under new-player
protection, and A's first shot must be refused -- by the game server. Then B's story is finished behind its back, as a
quest handed in at a station finishes it, and B docks at Terra Outpost and leaves: the server reads B again on leaving,
and A shoots B to death.

What each step shows:
- protection is judged on the game server, and read again on leaving a station;
- a hit lands on B's screen at once, decided on the game server ("decided here"), not after an API round trip;
- the API hears of it within a report or two, and its health for B is the server's;
- the killing hit sends its report at once, and what dying costs is taken only after that report is answered;
- B can respawn, which the API would refuse if it did not yet know B was dead.
"""

import re
import time

import playtest


SERVER_LOG = playtest.LOGS / "PlaytestServer.log"

# Where this run's part of the server log starts, so a second run in one session does not pass on the first's lines.
START = 0


def log():
    return playtest.read_log(SERVER_LOG)[START:]


def lines(t, pattern):
    return re.findall(pattern, log())


def finish_story(c):
    playtest.sql(
        "insert into character_quests(character_id, quest_def_id, state, step_ordinal, step_progress, started_at, completed_at) "
        f"select {c}, id, 'Completed', 1, 0, now(), now() from quest_defs where kind = 'MainStory' "
        f"and id not in (select quest_def_id from character_quests where character_id = {c})")
    playtest.sql(
        "update character_quests set state = 'Completed', completed_at = now() "
        f"where character_id = {c} and quest_def_id in (select id from quest_defs where kind = 'MainStory')")


def one(query):
    """The first value a query answers, as text; empty for no row or a null."""
    rows = playtest.sql(query)
    return rows[0][0] if rows and rows[0] else ""


def run(t):
    global START
    START = len(playtest.read_log(SERVER_LOG))

    players = playtest.session()["players"]
    a, b = players["A"]["character"], players["B"]["character"]

    # What this run adds is measured from here: the session's database keeps an earlier run's deaths and XP.
    deaths_query = f"select count(*) from death_records where character_id = {b} and killer_character_id = {a}"
    xp_query = (f"select coalesce(sum(s.xp), 0) from character_skills s join skills k on k.id = s.skill_id "
                f"where s.character_id = {a} and k.key = 'laser_rifle'")
    attacks_query = f"select count(*) from attack_records where attacker_character_id = {a} and target_character_id = {b}"
    deaths_before, xp_before = int(one(deaths_query)), int(one(xp_query))

    # A out of new-player protection; B in it, as a fresh character is, until later. Both armed.
    finish_story(a)
    playtest.sql(f"delete from character_quests where character_id = {b}")

    for c in (a, b):
        # Worn, as EquipmentService.EquipAsync leaves it: in the character's Equipped inventory, slot Weapon1.
        playtest.sql(
            "insert into inventories(character_id, kind, capacity_m3) "
            f"select {c}, 'Equipped', 0 where not exists (select 1 from inventories where character_id = {c} and kind = 'Equipped')")
        playtest.sql(f"delete from item_instances where equipped_slot = 'Weapon1' and inventory_id in "
                     f"(select id from inventories where character_id = {c} and kind = 'CharacterCarried')")
        playtest.sql(
            "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at, equipped_slot) "
            "select d.id, i.id, 100, 0, now(), 'Weapon1' from item_defs d, inventories i "
            f"where d.key = 'laser_rifle' and i.kind = 'Equipped' and i.character_id = {c} "
            f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.equipped_slot = 'Weapon1')")

    # Terra's surface beside its outpost, about 80 m off it, and B a dozen metres further: Faction A's half.
    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0006))

    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)

    t.check("A holds a rifle", bool(t.A.until(lambda s: s["me"].get("weapon"), 15)), t.A.me)
    t.check("the server judges with the rules", bool(t.server_logged(r"Fight: judging hits here, by a faction space safe to 40 km")),  # at the server's start
            "no 'judging hits here' line")

    b_name = players["B"]["name"]
    t.A.face(f"player:{b_name}")
    t.A.do("wait", seconds=1)

    full = t.B.me.get("health")

    # B is protected: a shot that reaches them goes through, decided here. Since task 218 (13 December) the server
    # asks the rules before the trace and passes through anyone the shooter may not hurt, naming them; until then it
    # hit them and logged "refused here, not_allowed", which this waited for, and failed on, from that day. Facing B
    # puts them behind A's own shoulder, and the crosshair over it, so A turns left a little after each miss until a
    # shot reaches them.
    refused = rf"Combat: character {a} fired shot \d+;[^\n]*went through character ({b}), whom it may not hurt"
    reached = None
    for attempt in range(20):
        t.A.console("SpaceMMO.Fire")
        reached = t.A.until(lambda s: lines(t, refused) or None, 1.0)
        if reached:
            break
        t.A.do("look", x=-1.0)
        t.A.do("wait", seconds=0.3)
    t.check("found B in the crosshair", bool(reached), f"{attempt + 1} shots")
    t.check("a protected B is passed through, by the game server", bool(reached) and reached[-1] == str(b), reached)
    t.check("and B is untouched", t.B.me.get("health") == full, t.B.me.get("health"))

    # B's story finished, as handing in its last quest at a station would; B docks and leaves, on foot.
    finish_story(b)
    reads = rf"Combat: character {b} has [^\n]*faction B[^\n]*"
    read_before = len(lines(t, reads))
    # The server's word for docking: the state's docked_station is the client's copy, which does not follow it.
    t.B.key("G")
    docked = t.B.until(lambda s: lines(t, rf"Character {b} docked at station \d+") or None, 10)
    t.B.key("G")
    t.B.until(lambda s: lines(t, rf"Character {b} undocked") or None, 10)
    read_again = t.B.until(lambda s: lines(t, reads)[read_before:] or None, 5)
    t.check("B docked at Terra Outpost", bool(docked), docked)
    t.check("leaving, the server read B again: no longer protected",
            bool(read_again) and "protected" not in read_again[-1], read_again)

    # One shot: on B's screen at once, from the server's own decision.
    decided = r"Combat: decided here, (\d+) damage, character (\d+) left on (\d+)/(\d+)"
    t.A.console("SpaceMMO.Fire")
    hit = t.A.until(lambda s: lines(t, decided) or None, 2.0)
    t.check("the first shot is decided on the game server", bool(hit), lines(t, r"Combat: (?:refused|character \d+ fired).*")[-3:])

    if not hit:
        t.shot("A", "missed")
        return

    damage, target, left, _ = (int(x) for x in hit[0])
    t.check("it hits B", target == b, hit[0])
    seen = t.B.until(lambda s: s["me"].get("health") == left or None, 3)
    t.check(f"B sees {full} become {left} without waiting on the API", bool(seen), t.B.me.get("health"))

    # The API hears within a report: every 2 s while a fight is on.
    applied = r"Fight: report (\S+) applied"
    t.A.until(lambda s: len(lines(t, applied)) > 0 or None, 6)
    api_health = one(f"select health from characters where id = {b}")
    t.check("a report was applied", bool(lines(t, applied)), lines(t, r"Fight: .*")[-4:])
    t.check("the API's health for B is the server's", api_health == str(left), f"API {api_health!r}, server {left}")
    # One row a pair, moved forward by every attack: so this run's shows as a fresh time.
    attacks = one(attacks_query)
    fresh = one(f"select count(*) from attack_records where attacker_character_id = {a} and target_character_id = {b} "
                "and attacked_at > now() - interval '30 seconds'")
    t.check("the attack is on record, for B to answer", attacks == "1" and fresh == "1", f"{attacks} rows, {fresh} fresh")

    # Shoot until B falls.
    started = time.monotonic()
    while not t.B.me.get("dead") and time.monotonic() - started < 40:
        t.A.console("SpaceMMO.Fire")
        t.A.do("wait", seconds=0.6)

    t.check("B dies", bool(t.B.until(lambda s: s["me"].get("dead") or None, 5)), t.B.me)
    killed = rf"Combat: character {a} killed character {b}\."
    t.check("the server decided the kill", bool(lines(t, killed)), "")

    # The death reaches the API, and only then is it costed.
    deaths = r"Fight: report \S+ applied[^:]*: 1 deaths recorded"
    t.A.until(lambda s: lines(t, deaths) or None, 6)
    text = log()
    at_death = next((m.start() for m in re.finditer(deaths, text)), None)
    at_cost = next((m.start() for m in re.finditer(rf"Loot: costing the death of character {b}\b", text)), None)
    t.check("the killing report was applied", at_death is not None, lines(t, r"Fight: .*")[-4:])
    t.check("the death was costed after it, not before", at_death is not None and at_cost is not None and at_cost > at_death,
            f"applied at {at_death}, costed at {at_cost}")

    recorded = int(one(deaths_query)) - deaths_before
    t.check("the API has the death, and its killer: one", recorded == 1, recorded)
    # Paid hit by hit, as the API's own hits were (CombatXp.ForDamage, half up): a 55-damage hit at 12 a hundred is 6.6,
    # paid as 7, so 1,000 damage in body shots pays 127, not 120. Worked out from this run's own hits.
    rate = int(one("select xp_per_hundred_damage from skills where key = 'laser_rifle'"))
    expected = sum((int(d) * rate + 50) // 100 for d, *_ in lines(t, decided))
    xp = int(one(xp_query)) - xp_before
    t.check("A was paid rifle XP for it, hit by hit", xp == expected and xp > 0, f"{xp}, expected {expected}")
    t.shot("B", "dead")

    # Respawn, which the API refuses for somebody it does not know is dead.
    # By the button's own call: the harness's click does not reach a UMG button, which the first run of this found.
    t.B.console("SpaceMMO.Respawn")
    back = t.B.until(lambda s: (not s["me"].get("dead")) or None, 20)
    t.check("B respawns", bool(back), lines(t, r"Combat: .*respawn.*|Respawn.*")[-3:])
    t.shot("B", "respawned")
