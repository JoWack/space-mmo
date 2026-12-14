"""The health bar over a creature, and "Always show enemy health bars" (task 218): needs `up --players 1`.

As Joe approved on 13 December: no bar over a Predator that is only roaming; with the setting ticked, a bar over every
enemy within 60 m; and, setting or not, a bar over one that is hunting you. A bar is seen as its name on the screen,
which the state lists with everything else written there.

The setting is ticked on the real settings screen and applied, as a player would. Applying saves every setting to
client/Saved/Config/WindowsEditor/GameUserSettings.ini, which Joe's own game reads too, so the scenario unticks it
again at the end, and puts the file back byte for byte whatever happens. Check it after `down`: a client also saves
on the way out.
"""

import re
import time

import playtest


INI = playtest.ROOT / "client" / "Saved" / "Config" / "WindowsEditor" / "GameUserSettings.ini"
NAME = "Rooftop Predator"


def where(t):
    """The nearest Predator's Where line, and its distance in metres."""
    before = len(t.A.logged(r"Creature: Where: .*"))
    t.A.console("SpaceMMO.Creature.Where")
    lines = t.A.until(lambda s: t.A.logged(r"Creature: Where: .*")[before:] or None, 5) or []
    near = min(lines, key=lambda l: int(re.search(r"is (\d+) m away", l)[1]), default="")
    metres = re.search(r"is (\d+) m away", near)
    return near, int(metres[1]) if metres else None


def barred(t):
    """Whether a Predator's bar is on screen: its name, written over it."""
    return any(NAME.lower() == w.lower() for w in t.A.words())


def tick_setting(t, on):
    """Open Settings, set the box as asked, Apply, and close."""
    t.A.console("SpaceMMOShowMenu Settings")
    texts = t.A.until(lambda s: [x for x in s["texts"] if x["text"] == "Always show enemy health bars"] or None, 5)
    title = [x for x in t.A.state()["texts"] if x["text"] == "SETTINGS"]
    if not texts or not title:
        t.check("the settings screen shows the row", False, t.A.words())
        return False

    # The box sits at the row's right end: 257 px right of the screen's middle, where the title is centred, at
    # 1280 x 720, where Apply sits 332 px under the title. Scaled by that, since Apply resizes the window to the
    # saved resolution and the interface scales with it.
    apply_y = [x["y"] for x in t.A.state()["texts"] if x["text"] == "Apply"]
    scale = (apply_y[0] - title[0]["y"]) / 332.0 if apply_y else 1.0
    row = texts[0]
    saved_before = INI.read_text(encoding="utf-8-sig", errors="replace")
    already = "bAlwaysShowEnemyBars=True" in saved_before
    if already != on:
        t.A.do("click", x=title[0]["x"] + 257 * scale, y=row["y"])
    t.A.click("Apply")
    time.sleep(1.0)
    t.A.console("SpaceMMOShowMenu None")
    time.sleep(1.0)
    return True


def run(t):
    saved = INI.read_bytes()

    try:
        body(t)
    finally:
        INI.write_bytes(saved)
        print(f"  (put {INI.name} back as it was; check it again after down)")


def body(t):
    # The middle of zone_capital_predators_west, on the Capital.
    zone = (-0.029986509105671005, 0.0, 0.9995503035223668)
    t.A.rejoin([60.0 + zone[0] * 20.3, 0.0, zone[2] * 20.3])
    t.check("A stands among the Predators", bool(t.A.until(lambda s: s["me"].get("on_ground"), 40)), t.A.me)
    t.check("the setting starts off", "bAlwaysShowEnemyBars=True" not in INI.read_text(encoding="utf-8-sig"), "")

    # Within 60 m of one and short of the 20 m it notices at, facing it, in short steps so it is not walked into.
    line, metres = where(t)
    for _ in range(20):
        if metres is not None and 25 <= metres <= 50:
            break
        if metres is not None and metres < 25:
            t.A.send("goto", 30, target="station:station_capital_hub", within=5.0, seconds=2)
        else:
            t.A.send("goto", 30, target="creature:RooftopPredator", within=40.0, seconds=2)
        line, metres = where(t)
    t.A.face("creature:RooftopPredator")
    line, metres = where(t)
    t.check("a roaming Predator 25-50 m off, in front", metres is not None and 20 < metres <= 55 and "running" not in line, line)

    t.check("setting off: no bar over a Predator that is only roaming", not barred(t), t.A.words())
    t.shot("A", "roaming_setting_off")

    if not tick_setting(t, True):
        return
    applied = t.A.logged(r"Settings applied: [^\n]*")
    t.check("Apply ran, with the setting on", bool(applied) and "enemy bars always" in applied[-1], applied[-1:])
    t.check("Apply saved the setting", "bAlwaysShowEnemyBars=True" in INI.read_text(encoding="utf-8-sig"), "")

    t.A.face("creature:RooftopPredator")
    line, metres = where(t)
    shown = t.A.until(lambda s: barred(t), 3)
    t.check(f"setting on: a bar over the roaming Predator, {metres} m off", bool(shown) and metres <= 60, line)
    t.shot("A", "roaming_setting_on")

    # Off again, then walk in until it notices: a bar over one hunting you, setting or not.
    tick_setting(t, False)
    applied = t.A.logged(r"Settings applied: [^\n]*")
    t.check("Apply ran again, with it off", bool(applied) and "enemy bars when fighting" in applied[-1], applied[-1:])
    t.check("Apply saved it off", "bAlwaysShowEnemyBars=False" in INI.read_text(encoding="utf-8-sig"), "")
    t.A.face("creature:RooftopPredator")
    t.check("setting off again: the roaming Predator's bar is gone", not t.A.until(lambda s: barred(t), 2), t.A.words())

    t.A.send("goto", 40, target="creature:RooftopPredator", within=12.0, seconds=8)
    hunting = t.A.until(lambda s: t.A.logged(r"Creature: RooftopPredator (?:plays Run|plays Rake)") and barred(t), 10)
    t.A.face("creature:RooftopPredator")
    t.check("a Predator hunting A has its bar, the setting off", bool(hunting) or barred(t), t.A.words())
    t.shot("A", "hunted")
