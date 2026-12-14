"""A weapon equipped in a standalone game is drawn at once: needs `up --players 1` then `solo 60.0 0 20.3`.

Joe, 14 December: a crafted Laser Rifle went into its slot but did not appear on his back until he undocked. A standalone
game (`-game`, scripts/play.bat) is its own server, and the watch that asks the server to re-read the loadout after an
equip ran only on pawns without authority -- a client of a dedicated server -- so here it never ran, and nothing read
the loadout until the next possession.

S, standing at Borlash, is given a rifle in its pockets, opens the inventory (I) and the equipment screen (L), and drags
the rifle into Weapon 1, as a player does. It should be drawn on S's back within a few seconds, with no undock.
"""

import time

import playtest


def run(t):
    players = playtest.session()["players"]
    if "S" not in players:
        t.check("a standalone game is running (playtest.py solo)", False, list(players))
        return

    c = players["S"]["character"]
    playtest.sql(
        f"insert into inventories(character_id, kind, capacity_m3) select {c}, 'CharacterCarried', 6 "
        f"where not exists (select 1 from inventories where character_id = {c} and kind = 'CharacterCarried')")
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at) "
        f"select d.id, i.id, 100, 0, now() from item_defs d, inventories i where d.key = 'laser_rifle' "
        f"and i.kind = 'CharacterCarried' and i.character_id = {c} "
        f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.item_def_id = d.id)")

    S = t.S
    carries = r"Held weapon: \S+ carries laser_rifle"
    before = len(S.logged(carries))

    S.key("I")
    S.key("L")
    t.check("the inventory lists the rifle", bool(S.until_seen("Laser Rifle", 10)), S.words())

    S.do("drag", text="Laser Rifle", to_text="empty", to_nth=1)
    t.check("the game equips it into Weapon 1",
            bool(S.until(lambda s: S.logged(r"Equipment: equip \d+ into Weapon 1") or None, 10)),
            S.logged(r"Equipment: [^\n]*"))

    began = time.time()
    drawn = S.until(lambda s: len(S.logged(carries)) > before or None, 10)
    t.check("and draws it on S's back without an undock", bool(drawn), f"{time.time() - began:.1f} s; "
            f"{S.logged(r'Combat: character \d+ has [^\n]*holding [^;]*')[-1:]}")

    S.key("L")
    S.key("I")
    S.do("wait", seconds=1)
    t.shot("S", "s-equipped-rifle-on-the-back")
