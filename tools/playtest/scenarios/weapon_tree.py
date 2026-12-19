"""The weapon skill tree screen and the ability bar (task 231, step 4), worked as a player works them.

Needs `up --players 1` (or more; only A plays). A holds a Laser Rifle at weapon level 30, so eight points.

What it shows, which the headless tests cannot, having no screen, no mouse and no server to grant anything:
- K opens the skills screen with a cursor, and clicking the rifle's row opens its trees;
- points are planned by clicking and sent by Enter, and what the API keeps is what is shown after;
- an ability is dragged onto a key, and from one key to another, and the game server has it there each time;
- pressing an ability's key with the screen open fires nothing; Esc goes back to the skills, and again to the game;
- the bar shows it cooling down from twelve, and ready again;
- a reset asks twice; one at a price that has changed since is refused and shown again; a free one gives every point back
  and takes the ability off its key.

Pictures, to be looked at beside docs/wip/weapon-ui/mock.html: skills, tree, tree-pending, tree-learned, tree-equipped,
tree-tip, bar-ready, bar-cooling, bar-half, bar-ready-again.
"""

import re

import playtest
from scenarios import beam
from scenarios.pinpoint import give_level

ON_KEY = r"Abilities: character {} has pinpoint on (\w)\."


def run(t):
    a = playtest.session()["players"]["A"]["character"]
    beam.START = beam.mark()

    beam.finish_story(a)
    beam.arm(a)
    give_level(a, 30)

    centre = (-120.0, 60.0, 0.0)
    d = (-1.0, 0.034, 0.01)
    n = sum(x * x for x in d) ** 0.5
    t.A.rejoin([centre[i] + d[i] / n * 20.3 for i in range(3)])
    t.check("A stands on Terra with a rifle",
            bool(t.A.until(lambda s: s["me"].get("on_ground") and s["me"].get("weapon"), 40)), t.A.me)

    def abilities():
        return t.A.me.get("abilities", [])

    def has(text, seconds=8):
        return bool(t.A.until(lambda s: any(w["text"] == text for w in s["texts"]) or None, seconds))

    def about(name):
        return [w for w in t.A.words() if name in w]

    t.check("nothing is on Q, R or F", [k["node"] for k in abilities()] == ["", "", ""], abilities())
    t.shot("A", "bar-empty")

    # In.
    t.A.key("K")
    t.check("K opens the skills", bool(t.A.until_seen("Laser Rifle")))
    t.A.do("wait", seconds=0.5)
    t.shot("A", "skills")
    t.A.click("Laser Rifle")
    t.check("the rifle's row opens its trees", has("[node: Pinpoint, open]"), about("[node"))
    t.check("eight points to spend", has("8") and has("0 spent \u00b7 8 of 20 earned"), about("spent"))
    t.check("the level it is at", bool(about("Level 30")), about("Level"))
    t.check("upgrades wait for their ability", has("[node: Exposed, locked]"))
    t.shot("A", "tree")

    # Planned, taken back, planned again, and sent.
    t.A.click("[node: Pinpoint")
    t.check("a click plans it", has("[node: Pinpoint, pending]") and has("Apply 1 point"), about("Pinpoint"))
    t.A.click("[node: Exposed")
    t.check("and opens its upgrade", has("[node: Exposed, pending]") and has("Apply 2 points"), about("Exposed"))
    t.A.click("[node: Pinpoint")
    t.check("taken back, its upgrade goes too", has("[node: Exposed, locked]") and has("Apply"), about("Exposed"))
    for node in ("Pinpoint", "Exposed", "Long sight", "Sweep"):
        t.A.click(f"[node: {node}")
    t.check("four planned", has("Apply 4 points") and has("4 spent \u00b7 8 of 20 earned"), about("spent"))
    t.shot("A", "tree-pending")
    t.A.key("Enter")
    t.check("Enter learns them", has("[node: Pinpoint, learned]") and has("[node: Sweep, learned]"), about("[node: Pinpoint"))
    kept = playtest.sql(f"select count(*) from character_weapon_nodes where character_id = {a}")[0][0]
    t.check("and the API keeps all four", kept == "4", kept)
    t.A.do("wait", seconds=0.5)
    t.shot("A", "tree-learned")

    # Onto a key, and from it to another.
    def dragged(start, end, key):
        since = beam.mark()
        t.A.do("drag", text=start, to_text=end)
        return t.A.until(lambda s: beam.lines(ON_KEY.format(a), since) or None, 10) == [key]

    t.check("dragged onto R, the game server has it there", dragged("[node: Pinpoint", "[key: R", "R"), about("[key"))
    t.check("and the screen says so", has("[key: R, pinpoint]") and has("[node: Pinpoint, learned, R]"), about("[key"))
    t.check("dragged from R to Q, it moves", dragged("[key: R", "[key: Q", "Q"), about("[key"))
    t.check("and leaves R", has("[key: R, nothing]") and has("[key: Q, pinpoint]"), about("[key"))
    since = beam.mark()
    t.A.do("drag", text="[node: Long sight", to_text="[key: F")
    t.A.do("wait", seconds=1)
    t.check("a passive cannot be dragged", has("[key: F, nothing]", 1) and not beam.lines(r"Abilities: character \d+ has", since), about("[key"))
    t.shot("A", "tree-equipped")
    t.shot("A", "tree-tip", over="[node: Pinpoint")
    t.shot("A", "tree-tip-left", over="[node: Thermal shield")

    # Nothing of the game's is reached through it.
    since = beam.mark()
    t.A.key("Q")
    t.A.do("wait", seconds=1)
    t.check("Q fires nothing with the screen open", not beam.lines(r"Abilities: character \d+ used", since) and abilities()[0]["left"] == 0)

    t.A.key("Escape")
    t.check("Esc goes back to the skills", bool(t.A.until_seen("Laser Rifle")) and not about("[node"), about("[node"))
    t.A.key("Escape")
    t.A.do("wait", seconds=0.5)
    t.check("and again to the game", not about("Constitution"), about("Constitution"))

    # The bar.
    on_q = abilities()[0]
    t.check("the bar has it on Q, ready", on_q["node"] == "pinpoint" and on_q["granted"] and on_q["left"] == 0, on_q)
    t.shot("A", "bar-ready")
    t.A.key("Q", held=0.05)
    cooling = t.A.until(lambda s: s["me"]["abilities"][0]["left"] > 0 and s["me"]["abilities"][0], 3)
    t.shot("A", "bar-cooling")
    t.check("used, it cools from twelve", bool(cooling) and 9.0 < cooling["left"] <= 12.0 and cooling["cooldown"] == 12.0, cooling)
    t.A.until(lambda s: s["me"]["abilities"][0]["left"] < 6.0, 10)
    t.shot("A", "bar-half")
    t.check("and is ready again", bool(t.A.until(lambda s: s["me"]["abilities"][0]["left"] == 0 or None, 10)))
    t.shot("A", "bar-ready-again")
    t.check("the combat HUD said what is on it", bool(t.A.logged(r"Ability bar: Q pinpoint")), t.A.logged(r"Ability bar: [^\n]*")[-1:])

    # Taking it all back. The price shown is level 30's; by the time it is agreed to, the level is one where it is free.
    t.A.key("K")
    t.A.until_seen("Laser Rifle")
    t.A.click("Laser Rifle")
    t.check("its trees open as they were left", has("[node: Pinpoint, learned, Q]"), about("[node: Pinpoint"))
    t.A.key("X")
    t.check("X asks first, with the price", bool(t.A.until_seen("Press again to reset \u00b7 1,000 cr", 3)), about("reset"))
    t.shot("A", "tree-reset")
    t.A.click("[node: Sweep")
    t.check("any other click is a no", has("Reset all points", 3), about("eset"))
    give_level(a, 20)
    t.A.key("X")
    t.A.key("X")
    t.check("a price that has changed is refused", bool(t.A.until(lambda s: t.A.logged(r"Weapon tree: refused, (price_changed)") or None, 8)))
    t.check("and said so", bool(t.A.until_seen("price of a reset has changed", 3)))
    t.A.until_seen("of 20 earned")
    t.A.do("wait", seconds=1)
    t.A.key("X")
    t.check("now it is free", bool(t.A.until_seen("Press again to reset \u00b7 free", 5)), about("reset"))
    since = beam.mark()
    t.A.key("X")
    t.check("every point comes back", has("[node: Pinpoint, open]") and has("[key: Q, nothing]"), about("Pinpoint"))
    t.check("and the game server takes it off Q",
            bool(t.A.until(lambda s: s["me"]["abilities"][0]["node"] == "" or None, 10)), abilities())
    kept = playtest.sql(f"select count(*) from character_weapon_nodes where character_id = {a}")[0][0]
    t.check("the API keeps none", kept == "0", kept)

    # K from the trees closes both, and gives the mouse back.
    t.A.key("K")
    t.A.do("wait", seconds=0.5)
    t.check("K closes it all", not about("[node") and not about("Constitution"), about("["))
    t.check("nothing went wrong in the log", not t.A.logged(r"(?:Error: |Ensure condition)[^\n]*"), t.A.logged(r"(?:Error: |Ensure condition)[^\n]*")[:3])
