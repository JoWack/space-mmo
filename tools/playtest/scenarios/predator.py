"""The Rooftop Predators, the game server's (tasks 216, 217).

Two in their zone 600 m west of Borlash's landing spot. Walk up to one: it should notice at 20 m, run at the player and
stand over them. Then sprint for Borlash: it should give up 180 m from home (its zone and its chase) and run back.
Pictures of every clip, taken while it stands over the player; the checks are what the server says it did."""

import re

CLIPS = [  # clip, seconds into it to take the picture: mid-stride, mid-swipe, mid-leap
    ("Idle", 1.0), ("Walk", 0.4), ("Run", 0.3), ("Rake", 0.3), ("Pounce", 1.2), ("Bite", 0.35), ("Hurt", 0.25),
    ("Die", 2.2),
]


def nearest(t, kind):
    found = t.A.near(kind)
    return min((n["metres"] for n in found), default=None)


def run(t):
    # The server outlives a run, and so does its log: only what is written after this counts, or a second run would
    # pass on the first one's lines.
    before = len(t.server_logged(r"Creature: .*"))

    def since(pattern):
        return re.findall(pattern, "\n".join(t.server_logged(r"Creature: .*")[before:]))

    t.A.rejoin([60.0, 0.0, 20.3])  # the Capital's +Z pole: Borlash's landing spot
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=3)

    spawned = t.server_logged(r"Creature: spawned (\d+) in (\d+) zone")  # once per server, so from the start
    t.check("the server spawned the zone's two", spawned and spawned[-1] == ("2", "1"), spawned or "no 'spawned' line")
    t.check("the client was sent them and drew them", bool(t.A.logged(r"Creature: RooftopPredator's mesh faces")),
            "no 'mesh faces' line: nothing replicated, or SK_RooftopPredator did not load")
    t.check("no client spawned its own", not t.A.logged(r"Creature: spawned"), "a client spawned creatures")

    seen = nearest(t, "creature")
    t.check("they are 500-750 m west, in their zone", seen is not None and 450 < seen < 760, seen)
    t.A.face("creature:RooftopPredator")
    t.shot("A", "predator_from_the_landing")

    # Walk at it; it notices at 20 m and comes the rest of the way.
    t.A.goto("creature:RooftopPredator", within=12.0, limit=150)
    noticed = t.A.until(lambda s: since(r"Creature: RooftopPredator #\d .* notices .*, them ([\d.]+) m away"), 10)
    t.check("one noticed the player, at 20 m or nearer", noticed and float(noticed[0]) <= 20.0, noticed)

    t.A.face("creature:RooftopPredator")
    t.A.do("wait", seconds=4)
    close = nearest(t, "creature")
    t.check("and stands over them, about arm's length", close is not None and close < 4.5, close)
    t.shot("A", "predator_over_the_player")

    for clip, at in CLIPS:
        t.A.console("SpaceMMO.Creature.Play %s" % clip)
        t.A.do("wait", seconds=at)
        t.shot("A", "predator_%s" % clip.lower())
        t.check("they took %s" % clip, bool(t.A.logged(r"Creature: [1-9] took %s" % clip)), "no 'Creature: n took %s'" % clip)
    t.A.console("SpaceMMO.Creature.Play Idle")

    # Run for the city. It chases at 8 m/s against a 10.8 m/s sprint, and gives up 180 m from home.
    t.A.goto("station:station_capital_hub", within=300.0, limit=150, sprint=True)
    gave_up = since(r"Creature: RooftopPredator #\d .* gives up on its chase and runs home, ([\d.]+) m from home")
    t.check("it gave up at its leash, 180 m from home", gave_up and 180.0 <= float(gave_up[0]) < 181.0, gave_up)

    home = t.A.until(lambda s: since(r"Creature: RooftopPredator #\d .* is home"), 60)
    t.check("and ran home", bool(home), "no 'is home' within a minute")
    t.check("nothing went wrong on the server", not t.server_logged(r"Creature: zone .* nothing spawned"),
            t.server_logged(r"Creature: zone .*"))
