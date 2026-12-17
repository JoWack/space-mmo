"""The Laser Rifle heats and overheats, decided on the game server (task 232): needs `up` (one player is enough).

A bolt adds 8 and nothing drains while the rifle keeps firing at its cooldown, so the thirteenth bolt, 6 s in, overheats
it: locked for 2 s, then 50, draining. Checked from both ends: the server's log says what it decided, and the player's own
state says what their screen draws. Pictures: part-way, overheated (the arc full and "OVERHEATED"), and cooling.

Fires with the console command the fight scenario uses, which goes through the same request as the mouse.
"""

import re

import playtest

SERVER_LOG = playtest.LOGS / "PlaytestServer.log"


def server_lines(start, pattern):
    return re.findall(pattern, playtest.read_log(SERVER_LOG)[start:])


def run(t):
    a = t.A
    c = playtest.session()["players"]["A"]["character"]

    # Worn, as EquipmentService.EquipAsync leaves it (the fight scenario's way).
    playtest.sql(
        "insert into inventories(character_id, kind, capacity_m3) "
        f"select {c}, 'Equipped', 0 where not exists (select 1 from inventories where character_id = {c} and kind = 'Equipped')")
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at, equipped_slot) "
        "select d.id, i.id, 100, 0, now(), 'Weapon1' from item_defs d, inventories i "
        f"where d.key = 'laser_rifle' and i.kind = 'Equipped' and i.character_id = {c} "
        f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.equipped_slot = 'Weapon1')")

    # Coming back in is what has the server read the weapon again.
    a.rejoin(a.me["km"])
    t.check("A holds a rifle", bool(a.until(lambda s: s["me"].get("weapon"), 30)), a.me.get("weapon"))
    t.check("that heats", bool(a.until(lambda s: s["me"].get("heats"), 10)), a.me)
    t.check("cold to begin with", a.me.get("heat") == 0, a.me.get("heat"))

    start = len(playtest.read_log(SERVER_LOG))
    taken = r"Combat: character \d+ (?:fired shot \d+;|hit [^\n]* with shot \d+)"

    def fire(count):
        """Bolts at the cooldown, a little over. Not waiting on the server's log between them: its lines reach the disk
        late, and waiting for each put more than the drain's second between shots (17 December's first run)."""
        for _ in range(count):
            a.console("SpaceMMO.Fire")
            a.do("wait", seconds=0.52)

    fire(6)
    a.until(lambda s: len(server_lines(start, taken)) >= 6 or None, 5)
    t.check("six bolts taken", len(server_lines(start, taken)) == 6, len(server_lines(start, taken)))
    middle = a.state()["me"].get("heat")
    t.check("about 48 on the player's screen", 40 <= middle <= 48, middle)
    t.shot("A", "warm")

    # Cold again: 48 drains in 3.4 s, from a second after the last bolt.
    t.check("it drains to nothing", bool(a.until(lambda s: s["me"].get("heat") == 0 or None, 6)), a.me.get("heat"))

    # Then thirteen without a pause: the picture above took long enough to drain some, which is the rule working.
    start = len(playtest.read_log(SERVER_LOG))
    fire(13)
    a.until(lambda s: server_lines(start, r"Combat: character \d+ overheated with shot (\d+)") or None, 5)

    over = server_lines(start, r"Combat: character \d+ overheated with shot (\d+)")
    t.check("the thirteenth bolt overheats it, on the server", len(over) == 1, over)
    t.check("the player's screen says so", bool(a.until(lambda s: s["me"].get("overheated") or None, 2)), a.me)
    t.shot("A", "overheated")

    # The screen's own check drops a click while it is overheated; a request sent anyway is the server's to refuse.
    sent_before = len(server_lines(start, taken))
    a.console("SpaceMMO.Fire")
    a.do("wait", seconds=0.5)
    t.check("a click while overheated fires nothing", len(server_lines(start, taken)) == sent_before,
            server_lines(start, taken)[sent_before:])

    # Two seconds after the thirteenth, it is free again at 50 and draining.
    free = a.until(lambda s: (not s["me"].get("overheated")) or None, 4)
    cooled = a.state()["me"].get("heat")
    t.check("free again after the lock", bool(free), a.me)
    t.check("at 50 or a little under, draining", 35 <= cooled <= 50, cooled)
    t.shot("A", "cooling")

    before = len(server_lines(start, taken))
    a.console("SpaceMMO.Fire")
    t.check("and it fires", bool(a.until(lambda s: len(server_lines(start, taken)) > before or None, 3)))
