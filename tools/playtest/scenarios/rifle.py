"""The Laser Rifle, carried and fired (task 224): needs `up --players 2`, any races.

Joe, 14 December: "the rifle should sit on the character's back and come to the hands on the first shot, then go back
after about 20 seconds without firing". A and B stand four metres apart on Terra, both armed, A turned side-on to B
so that B's pictures show the rifle in profile. Each machine draws
everyone's rifle from what the server replicates, so each is checked on both screens: A's own, from behind, and B's,
looking at A.

What each step shows:
- each client draws both rifles, from the item key the API sends, on their backs;
- A's shot brings A's rifle to the hands on A's screen at once, and on B's;
- once it is up, A's bolts leave from its muzzle, on both screens;
- A's rifle is still up at 15 s, and back on the back on both screens a few seconds after 20.
"""

import re
import time

import playtest


def arm(c):
    """Weapon 1, worn, as EquipmentService.EquipAsync leaves it: fight.py's arrangement."""
    playtest.sql(
        "insert into inventories(character_id, kind, capacity_m3) "
        f"select {c}, 'Equipped', 0 where not exists (select 1 from inventories where character_id = {c} and kind = 'Equipped')")
    playtest.sql(
        "insert into item_instances(item_def_id, inventory_id, condition, acquisition_value, created_at, equipped_slot) "
        "select d.id, i.id, 100, 0, now(), 'Weapon1' from item_defs d, inventories i "
        f"where d.key = 'laser_rifle' and i.kind = 'Equipped' and i.character_id = {c} "
        f"and not exists (select 1 from item_instances x where x.inventory_id = i.id and x.equipped_slot = 'Weapon1')")


def count(p, pattern, since):
    return len(p.logged(pattern)) - since


def run(t):
    players = playtest.session()["players"]
    for name in ("A", "B"):
        arm(players[name]["character"])

    # Terra beside its outpost, as fight.py stands its pair.
    centre = (-120.0, 60.0, 0.0)

    def on_terra(dy):
        d = (-1.0, 0.034 + dy, 0.01)
        n = sum(x * x for x in d) ** 0.5
        return [centre[i] + d[i] / n * 20.3 for i in range(3)]

    carries = r"Held weapon: (\S+) carries laser_rifle \(SM_LaserRifle\)"
    up = r"Held weapon: (\S+)'s laser_rifle comes to the hands"
    down = r"Held weapon: (\S+)'s laser_rifle goes on the back"
    muzzle = r"Combat: (\S+)'s bolt drawn from the rifle's muzzle, (\d+) cm from where the server's starts"
    body = r"Combat: (\S+)'s bolt drawn from the body"

    t.A.rejoin(on_terra(0.0))
    t.B.rejoin(on_terra(0.0002))
    for p in (t.A, t.B):
        t.check(f"{p.name} stands on Terra", bool(p.until(lambda s: s["me"].get("on_ground"), 40)), p.me)
        t.check(f"{p.name} holds a rifle", bool(p.until(lambda s: s["me"].get("weapon"), 15)), p.me.get("weapon"))

    # Counted from here. Rejoining restarts each client, which starts its log afresh, so marks taken before it are
    # counts in a file that is gone. The rifles are drawn as the pawns arrive, while joining: "carries" is read over
    # the whole of this fresh log.
    marks = {p.name: {k: len(p.logged(v)) for k, v in (("up", up), ("down", down), ("muzzle", muzzle), ("body", body))}
             for p in (t.A, t.B)}
    for p in (t.A, t.B):
        marks[p.name]["carries"] = 0

    # Each screen draws two rifles: its own and the other player's.
    for p in (t.A, t.B):
        drawn = p.until(lambda s: count(p, carries, marks[p.name]["carries"]) >= 2 or None, 20)
        t.check(f"{p.name}'s screen draws both rifles", bool(drawn), p.logged(carries)[marks[p.name]["carries"]:])

    a_name = players["A"]["name"]
    # Side-on: A faces the outpost, which puts B straight behind it, then turns 90 degrees in steps; one look turns
    # at most about 6 degrees (measured 14 December), so it is turned until the outpost's bearing says so.
    t.B.face(f"player:{a_name}")
    t.A.face("station")
    for _ in range(40):
        outpost = [n["turn"] for n in t.A.state()["near"] if n["kind"] == "station"]
        if not outpost or abs(outpost[0]) >= 88:
            break
        t.A.do("look", x=25.0)
    t.A.do("wait", seconds=1.5)
    b_bearing = [n["turn"] for n in t.A.state()["near"] if n["kind"] == "player"]
    t.check("B is beside A, to see the rifle side-on", bool(b_bearing) and 60 <= abs(b_bearing[0]) <= 120, b_bearing)

    t.check("nobody's rifle is up before a shot", count(t.A, up, marks["A"]["up"]) == 0 and count(t.B, up, marks["B"]["up"]) == 0,
            (t.A.logged(up), t.B.logged(up)))
    t.shot("A", "a-holstered-from-behind")
    t.shot("B", "b-sees-a-holstered")

    # One shot: up at once on A's screen and, by the bolt and the replicated time, on B's.
    t.A.console("SpaceMMO.Fire")
    t.check("A's rifle comes to A's hands on the shot",
            bool(t.A.until(lambda s: count(t.A, up, marks["A"]["up"]) >= 1 or None, 2)), t.A.logged(up)[marks["A"]["up"]:])
    t.check("and to A's hands on B's screen",
            bool(t.B.until(lambda s: count(t.B, up, marks["B"]["up"]) >= 1 or None, 3)), t.B.logged(up)[marks["B"]["up"]:])

    # A's pawn by the name each screen gives it, from its rifle coming up: placing every rifle on its back when a
    # pawn first appears also says "goes on the back", and must not count as A's holstering.
    a_pawn = {p.name: (p.logged(up)[marks[p.name]["up"]:] or ["?"])[0] for p in (t.A, t.B)}
    down_a = {p.name: r"Held weapon: " + re.escape(a_pawn[p.name]) + r"'s laser_rifle goes on the back" for p in (t.A, t.B)}
    since_up = {p.name: len(p.logged(down_a[p.name])) for p in (t.A, t.B)}
    t.A.do("wait", seconds=0.4)
    t.shot("A", "a-drawn-from-behind")
    t.shot("B", "b-sees-a-drawn")

    # A few more, now it is up: each bolt leaves the muzzle, on both screens.
    for _ in range(4):
        t.A.console("SpaceMMO.Fire")
        last = time.time()
        time.sleep(0.6)
    time.sleep(0.1)
    t.shot("A", "a-firing-from-behind")
    t.shot("B", "b-sees-a-firing")

    for p in (t.A, t.B):
        from_muzzle = p.logged(muzzle)[marks[p.name]["muzzle"]:]
        from_body = p.logged(body)[marks[p.name]["body"]:]
        t.check(f"on {p.name}'s screen A's later bolts leave the muzzle", len(from_muzzle) >= 3,
                f"{len(from_muzzle)} from the muzzle ({[int(cm) for _, cm in from_muzzle]} cm from the server's start), "
                f"{len(from_body)} from the body")

    # Joe's 20 s from the last shot: up at 15, down soon after 20, on both screens.
    time.sleep(max(0.0, 15.0 - (time.time() - last)))
    t.check("A's rifle is still up 15 s after the last shot",
            all(count(p, down_a[p.name], since_up[p.name]) == 0 for p in (t.A, t.B)), a_pawn)
    t.shot("A", "a-still-drawn-at-15s")

    for p in (t.A, t.B):
        back = p.until(lambda s: count(p, down_a[p.name], since_up[p.name]) >= 1 or None, 10, every=0.1)
        after = time.time() - last
        t.check(f"A's rifle goes on the back on {p.name}'s screen about 20 s after the last shot", bool(back) and 19.0 <= after <= 23.0,
                f"{after:.1f} s after the last shot")
    t.A.do("wait", seconds=1.0)
    t.shot("A", "a-holstered-again")
    t.shot("B", "b-sees-a-holstered-again")
