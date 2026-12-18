"""E boards a ship and F steps out of it (task 231): needs `up` (one player is enough).

Joe, 17 December: E is the one interact key on foot, as is the standard, and boarding moved there from F, which is the
third ability key now. In the ship E rolls, so stepping out stays on F, as its own action (Disembark). The nearest thing
in reach is what E works; walked to within a few metres of a ship, with no deposit or crate nearer, that is the ship.

Checked by what the player is, not by the key having been pressed, and by the log line E's choice writes, so a press
that gathered instead of boarding cannot pass.

A new character owns no ship (ADR-0012; the starter ship is off since task 115), so A is given a shuttle in its hangar at
Terra Outpost, where it stands, and summons it from the Ships tab as a player would.
"""

import playtest


def summon(t, a):
    """Docks, puts a shuttle in A's hangar here, summons it from the Ships tab, and leaves."""
    c = playtest.session()["players"]["A"]["character"]

    docked = r"Server says docked station is \d+ \(was 0\)"
    before = len(a.logged(docked))
    a.key("G")
    t.check("docks at the station", a.until(lambda s: len(a.logged(docked)) > before or None, 10))

    # The hangar is made by docking; the hull goes in it.
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at) "
        "select d.id, i.id, 100, 0, now() from item_defs d, inventories i where d.key = 'hull_shuttle' "
        f"and i.kind = 'StationHangar' and i.character_id = {c} and i.station_id = "
        "(select docked_station_id from characters where id = " + str(c) + ") "
        "and not exists (select 1 from item_instances x join item_defs xd on xd.id = x.item_def_id "
        "where xd.key = 'hull_shuttle' and x.inventory_id = i.id)")

    # Docking opens the station screen, and it must come with the cursor: until 17 December it did not, and Summon
    # could not be clicked until Tab had closed and reopened it.
    t.check("docking opens the station screen", bool(a.until_seen("Ships", 5)), a.words())
    t.check("with the cursor to click it", bool(a.until(lambda s: s["cursor"] or None, 3)), "no cursor")
    a.key("Five")
    t.check("the Ships tab offers the shuttle", bool(a.until_seen("Summon", 10)), a.words())

    # Asked of the database, not the screen: a click that lands nowhere changes nothing on it. A summoned hull has a
    # deployed position.
    def deployed():
        return playtest.sql(
            "select count(*) from item_instances x join item_defs d on d.id = x.item_def_id join inventories i "
            f"on i.id = x.inventory_id where d.key = 'hull_shuttle' and i.character_id = {c} "
            "and x.deployed_system_x is not null")[0][0] != "0"

    a.click("Summon")
    t.check("one click on Summon reaches the API", bool(a.until(lambda s: deployed() or None, 10)))

    # G undocks with the screen still open, which closes it; the mouse must go back to steering.
    a.key("G")
    t.check("undocking takes the cursor back", bool(a.until(lambda s: not s["cursor"] or None, 5)), "cursor still free")
    t.check("the shuttle is outside", bool(a.until(lambda s: a.near("ship") or None, 15)), a.near("ship"))


def run(t):
    a = t.A

    t.check("on foot", a.me["kind"] == "on foot", a.me["kind"])
    if not a.near("ship"):
        summon(t, a)
    ships = a.near("ship")
    t.check("there is a ship to board", ships, f"{len(ships)} ships")
    if not ships:
        return

    reached = a.send("goto", 200, target="ship", within=6.0, seconds=120, sprint=True)
    t.check("walks to the ship", reached["ok"], reached.get("why", f"{reached.get('metres', 0):.1f} m away"))
    t.shot("A", "at-ship")
    if not reached["ok"]:
        return

    nearer = [n for n in a.near("deposit") + a.near("crate") if n["metres"] < reached.get("metres", 6.0)]
    t.check("nothing nearer than the ship to take E", not nearer, [f"{n['kind']} {n['metres']} m" for n in nearer])

    # Abilities live on the player state and lose their body while its player flies (task 233): said on the server and
    # on every client, so each is asked. Anybody else up sees A's change too.
    on = r"Abilities: \w+'s body is SpaceMMOCharacterPawn_\d+"
    off = r"Abilities: \w+'s body is none, not on foot"
    logs = {"the server": t.server_logged} | {f"{n}'s machine": getattr(t, n).logged for n in playtest.session()["players"]}

    for where, logged in logs.items():
        t.check(f"abilities have a body on foot, on {where}", bool(logged(on)), logged(r"Abilities: [^\n]*"))

    grounded = {where: len(logged(off)) for where, logged in logs.items()}

    chose = len(a.logged(r"Interact: a ship is the nearest thing in reach; boarding."))
    a.key("E")
    t.check("E boards it", a.until(lambda s: s["me"]["kind"] == "ship", 10), a.me["kind"])
    # Waited for: the client's log reaches the disk a moment after the line is written.
    t.check("because E chose the ship",
            bool(a.until(lambda s: len(a.logged(r"Interact: a ship is the nearest thing in reach")) > chose or None, 5)))
    t.shot("A", "boarded")

    for where, logged in logs.items():
        t.check(f"flying, they have none, on {where}",
                bool(a.until(lambda s: len(logged(off)) > grounded[where] or None, 5)), logged(r"Abilities: [^\n]*")[-3:])

    stood = {where: len(logged(on)) for where, logged in logs.items()}

    # F used to board as well; on foot it must do nothing now, and in the ship it steps out.
    a.key("F")
    t.check("F steps out of the landed ship", a.until(lambda s: s["me"]["kind"] == "on foot", 10), a.me["kind"])
    t.shot("A", "stepped-out")

    for where, logged in logs.items():
        t.check(f"stepped out, the new character is their body, on {where}",
                bool(a.until(lambda s: len(logged(on)) > stood[where] or None, 5)), logged(r"Abilities: [^\n]*")[-3:])

    a.key("F")
    a.do("wait", seconds=2)
    t.check("F on foot no longer boards", a.me["kind"] == "on foot", a.me["kind"])
