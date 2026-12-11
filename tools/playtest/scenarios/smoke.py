"""The game comes up, and a new character can look, walk, open every screen and mine by hand.

The first thing to run after any build: if this fails nothing else is worth reading.
"""


def run(t):
    a = t.A
    me = a.me

    t.check("on foot", me["kind"] == "on foot", me["kind"])
    t.check("feet on the ground", a.until(lambda s: s["me"].get("on_ground"), 10))
    t.check("the server identified the character", me["health"] > 0 and me["health_max"] >= 1000,
            f"{me['health']} of {me['health_max']} health")
    t.check("not dead", not me["dead"])
    t.shot("A", "arrived")

    deposits = a.near("deposit")
    t.check("there is something to mine", deposits, f"{len(deposits)} deposits")

    # Walking, by the key, and measured by where the character is rather than by the key having been pressed.
    before = a.me["km"]
    a.key("W", 2.0)
    after = a.me["km"]
    walked = 1000.0 * sum((x - y) ** 2 for x, y in zip(before, after)) ** 0.5
    t.check("W walks", 2.0 < walked < 30.0, f"{walked:.1f} m in 2 s")

    spent = a.me
    a.press("LeftShift")
    a.key("W", 1.5)
    a.release("LeftShift")
    t.check("sprinting spends stamina", a.me["stamina"] < spent["stamina"], f"{spent['stamina']} to {a.me['stamina']}")

    # Each screen: the key opens it, something is on it that was not there before, and the same key puts it away.
    for key, name in (("I", "inventory"), ("K", "skills"), ("L", "equipment")):
        plain = set(a.words())
        a.key(key)
        opened = a.until(lambda s: {x["text"] for x in s["texts"]} - plain, 5)
        t.check(f"{key} opens the {name}", opened)
        t.shot("A", name)
        a.key(key)
        t.check(f"{key} closes the {name}", a.until(lambda s: not s["cursor"], 5))

    if not deposits:
        return

    reached = a.send("goto", 200, target="deposit:scrap", within=4.0, seconds=120, sprint=True)
    t.check("walks to the scrap", reached["ok"], reached.get("why", f"{reached.get('metres', 0):.1f} m away"))
    t.shot("A", "deposit")
    if not reached["ok"]:
        return

    # In the inventory and not merely on the screen: the prompt over the deposit says the same words.
    def carried():
        a.key("I")
        a.until(lambda s: s["cursor"], 5)
        found = a.words().count("Scrap Alloy")
        a.key("I")
        a.until(lambda s: not s["cursor"], 5)
        return found

    before = carried()
    a.key("E")
    a.do("wait", seconds=4)
    after = carried()
    t.check("E gathers scrap into the inventory", after > before, f"{before} mentions, then {after}")
    t.shot("A", "gathered")
