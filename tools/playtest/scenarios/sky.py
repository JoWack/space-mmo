"""The sky over the Capital through a day, and over a homeworld (task 212). Pictures for Joe; the checks are that it ran."""

import json
import pathlib

UNIVERSE = pathlib.Path(__file__).resolve().parents[3] / "data" / "universe" / "origin.json"
DRAWN_RADIUS = 20.3

HOURS = [5.5, 7, 9, 12, 15, 17.5, 18.5, 21]


def place_on(body):
    along = body.get("startDirection") or [0.0, 0.0, 1.0]
    return [c + DRAWN_RADIUS * d for c, d in zip(body["systemPosition"], along)]


def run(t):
    bodies = json.loads(UNIVERSE.read_text(encoding="utf-8"))["bodies"]
    capital = next(b for b in bodies if b["key"] == "body_capital")
    home = next(b for b in bodies if b.get("startDirection"))

    t.A.rejoin(place_on(capital))
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=5)
    # On by default: nobody has touched the switch yet.
    t.check("the sky is up by default", bool(t.A.logged(r"Sky: raised, clouds on")), "no 'Sky: raised, clouds on' before any console command")

    t.A.console("SpaceMMO.Sky 0")
    t.A.do("wait", seconds=2)
    t.shot("A", "capital_without_sky")

    t.A.console("SpaceMMO.Sky 1")
    t.A.do("wait", seconds=2)
    t.check("over the Capital", bool(t.A.logged(r"Sky: over '%s'" % capital["key"])), "no 'Sky: over' line for it")

    for hour in HOURS:
        t.A.console("SpaceMMO.Hour %s" % hour)
        t.A.do("wait", seconds=2)
        t.shot("A", "capital_%05.2f" % hour)

    # Up at the clouds, at mid-morning.
    t.A.console("SpaceMMO.Hour 10")
    t.A.do("look", y=-1.0, seconds=0.6)
    t.A.do("wait", seconds=2)
    t.shot("A", "capital_clouds")

    t.A.rejoin(place_on(home))
    t.check("stands on %s" % home["name"], bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.console("SpaceMMO.Sky 1")
    for hour in (10, 16):
        t.A.console("SpaceMMO.Hour %s" % hour)
        t.A.do("wait", seconds=4)
        t.shot("A", "%s_%02d" % (home["key"], hour))

    # Off again must put back exactly what was there before.
    t.A.console("SpaceMMO.Sky 0")
    t.A.do("wait", seconds=2)
    t.check("the sky came down", bool(t.A.logged(r"Sky: lowered")), "no 'Sky: lowered' in the log")
    t.shot("A", "%s_sky_off_again" % home["key"])
