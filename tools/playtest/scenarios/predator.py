"""The Rooftop Predator in the game (task 217): placed by Borlash's landing spot, every clip played and pictured.
Pictures for Joe; the checks are that it was placed, faced the right way, and took every clip."""

CLIPS = [  # clip, seconds into it to take the picture: mid-stride, mid-swipe, mid-leap
    ("Idle", 1.0), ("Walk", 0.4), ("Run", 0.3), ("Rake", 0.3), ("Pounce", 1.2), ("Bite", 0.35), ("Hurt", 0.25),
    ("Die", 2.2),
]


def run(t):
    t.A.rejoin([60.0, 0.0, 20.3])  # the Capital's +Z pole: Borlash's landing spot
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=3)

    t.check("the Predator was placed", bool(t.A.logged(r"Creature: RooftopPredator at")),
            "no 'Creature: RooftopPredator at' in the log")
    t.check("its mesh loaded and was turned to face forward", bool(t.A.logged(r"Creature: RooftopPredator's mesh faces")),
            "no 'mesh faces' line: SK_RooftopPredator did not load")
    t.check("it idles on its own", bool(t.A.logged(r"Creature: RooftopPredator plays Idle")), "it never played Idle")

    t.A.goto("creature:RooftopPredator", within=7.0)
    t.A.face("creature:RooftopPredator")
    t.A.do("wait", seconds=1)

    for clip, at in CLIPS:
        t.A.console("SpaceMMO.Creature.Play %s" % clip)
        t.A.do("wait", seconds=at)
        t.shot("A", "predator_%s" % clip.lower())
        t.check("it took %s" % clip, bool(t.A.logged(r"Creature: 1 took %s" % clip)), "no 'Creature: 1 took %s'" % clip)
