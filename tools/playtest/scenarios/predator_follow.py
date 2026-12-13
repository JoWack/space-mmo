"""A Predator at arm's length followed eight ways, counting the clips it plays and whether it stands (task 216).

Joe saw one swap Run and Idle every frame as he walked away from it. Each manoeuvre here is timed by the game's own
'plays' lines and traced by polling the state as fast as it answers, so a burst of clip changes milliseconds apart, a
creature that never stands, or a player who creeps while nobody presses anything all show up as numbers. Walk lines are
the other Predator strolling: the chaser only ever runs or stands. Every trace is appended to
client/Saved/Playtest/predator_follow-trace.jsonl.

On 12 December the stutter was gone, and a Predator ran on the spot beside a stopped player whenever the player crept away
from it -- after a walk the player moves 0.3 to 3 cm/s with no key held -- faster than 0.1 mm a creature tick.

PLAYTEST_PLAYER=S plays the standalone game from `playtest.py solo`; PLAYTEST_STEPS=4,5 plays only those manoeuvres."""

import datetime
import json
import pathlib
import os
import re
import time

PLAYS = r"\[(\d{4}\.\d\d\.\d\d-\d\d\.\d\d\.\d\d:\d{3})\]\[\s*\d+\]LogSpaceMMOBackend: Creature: RooftopPredator plays (\w+)"


def stamp(text):
    return datetime.datetime.strptime(text, "%Y.%m.%d-%H.%M.%S:%f")


def chaser(state):
    """The nearest creature: (metres, clip)."""
    found = sorted((n["metres"], n["name"]) for n in state["near"] if n["kind"] == "creature")
    return found[0] if found else (None, None)


def trace(t, seconds, label, rows):
    """Polls the state for this long: what the player and the nearest creature were doing, as fast as it answers."""
    began = time.time()
    while time.time() - began < seconds:
        s = t.A.state()
        metres, clip = chaser(s)
        rows.append((label, round(time.time() - began, 2), s["me"].get("km"), s["me"].get("speed_mps"), metres, clip))


def creep(rows):
    """Centimetres a second the player moved over the last two seconds of a trace, keys up."""
    # Times count from the start of each trace, so only the last one's rows.
    last = [r for r in rows if r[0] == rows[-1][0]]
    tail = [r for r in last if r[1] >= last[-1][1] - 2.0]
    if len(tail) < 2:
        return None
    a, b = tail[0], tail[-1]
    metres = sum((x - y) ** 2 for x, y in zip(a[2], b[2])) ** 0.5 * 1000
    return 100 * metres / max(b[1] - a[1], 1e-3)


def where(t):
    before = len(t.A.logged(r"Creature: Where: .*"))
    t.A.console("SpaceMMO.Creature.Where")
    return t.A.until(lambda s: t.A.logged(r"Creature: Where: .*")[before:] or None, 5) or []


def near_line(lines):
    return next((l for l in lines if re.search(r"is \d m away", l)), None)


def plays_since(t, before):
    return t.A.logged(PLAYS)[before:]


def summary(t, name, played, rows, stood_after, most=4):
    """Prints and checks one manoeuvre. played: (stamp, clip) of the client's lines in it."""
    chased = [(s, c) for s, c in played if c != "Walk"]  # Walk is the other one, strolling
    gaps = [(stamp(b[0]) - stamp(a[0])).total_seconds() for a, b in zip(chased, chased[1:])]
    # Only a change of clip can be a flicker: one creature never plays the same gait twice running, so two Idles close
    # together are the two creatures.
    fast = sum(g < 0.25 and a[1] != b[1] for g, a, b in zip(gaps, chased, chased[1:]))
    clips = [r[5] for r in rows]
    swaps = sum(a != b for a, b in zip(clips, clips[1:]))
    nearest = [r[4] for r in rows if r[4] is not None]
    print(f"  [{name}] plays: {[c for _, c in played]}; chaser's: {[c for _, c in chased]}; gaps {[round(g, 2) for g in gaps]}"
          f"; polled {len(rows)} states, nearest clip changed {swaps} times; distance {min(nearest):.1f}-{max(nearest):.1f} m"
          f"; creep at the end {creep(rows) or 0:.2f} cm/s", flush=True)
    t.check(f"{name}: no clip changes under 0.25 s apart", fast == 0, f"{fast} of {len(gaps)} gaps")
    t.check(f"{name}: a handful of the chaser's clip changes, not a stream", len(chased) <= most, [c for _, c in chased])
    if stood_after is not None:
        t.check(f"{name}: and it stood once the player stopped", stood_after, rows[-1][4:])


def play(t, name, steps, settle=5.0, most=4):
    """Runs steps (a function given rows) then traces settle seconds with the keys up."""
    rows = []
    before = len(t.A.logged(PLAYS))
    steps(rows)
    trace(t, settle, name + " after", rows)
    time.sleep(0.5)
    played = plays_since(t, before)
    line = near_line(where(t))
    print(f"  [{name}] Where at the end: {line}", flush=True)
    stood = rows[-1][5] == "Idle" and line is not None and "standing" in line
    summary(t, name, played, rows, stood, most)
    # The whole trace, for whoever has to read what happened between the checks.
    out = pathlib.Path(__file__).resolve().parents[3] / "client/Saved/Playtest" / "predator_follow-trace.jsonl"
    with open(out, "a", encoding="utf-8") as handle:
        handle.write(json.dumps({"manoeuvre": name, "played": played, "where": line, "rows": rows}) + "\n")
    return rows


def arrive(t):
    """Up to a Predator, and wait for it to stand over the player."""
    t.A.goto("creature:RooftopPredator", within=12.0, limit=150)
    got = t.A.until(lambda s: chaser(s)[0] is not None and chaser(s)[0] < 4.0 and chaser(s)[1] == "Idle" or None, 15)
    t.check("it came and stood at arm's length", bool(got), chaser(t.A.state()))
    rows = []
    trace(t, 3.0, "arrived", rows)
    print(f"  arrived: {rows[-1][4]:.2f} m, {rows[-1][5]}; the player creeping {creep(rows) or 0:.2f} cm/s", flush=True)


def run(t):
    # PLAYTEST_PLAYER=S plays the standalone game `playtest.py solo` started, from where it stands: a standalone
    # game cannot rejoin, which would start a client of the dedicated server in its place.
    t.__dict__["A"] = t.players[os.environ.get("PLAYTEST_PLAYER", "A")]
    if t.A.name != "S":
        t.A.rejoin([60.0, 0.0, 20.3])
    t.check("stands at Borlash", bool(t.A.until(lambda s: s["me"].get("on_ground"), 30)), "never landed")
    t.A.do("wait", seconds=3)
    arrive(t)

    # PLAYTEST_STEPS=4,5 plays only those: a standalone game cannot be moved back between them, and eight in a row walk
    # far enough from the zone for the Predator to reach its leash and go home.
    wanted = {int(n) for n in os.environ.get("PLAYTEST_STEPS", "1,2,3,4,5,6,7,8").split(",")}
    number = [0]

    def manoeuvre(t, name, steps, settle=5.0, most=4):
        number[0] += 1
        if number[0] not in wanted:
            return [("skipped", 0, None, None, None, None)]
        metres, clip = chaser(t.A.state())
        if number[0] > 1 and t.A.name != "S":
            # Every manoeuvre from the landing spot: in a row they walk the Predator to its leash, and it gives up as
            # it should (12 December: the third did it, 180.2 m from home with the player 3.6 m away; on the next run,
            # the fourth). Back, and up to one again.
            print(f"  {name}: rejoining and walking up to a Predator", flush=True)
            t.A.rejoin([60.0, 0.0, 20.3])
            t.A.until(lambda s: s["me"].get("on_ground"), 30)
            t.A.do("wait", seconds=3)
            arrive(t)
            metres, clip = chaser(t.A.state())
        if metres is None or metres > 8.0:
            t.check(f"{name}: a Predator still beside the player to start with", False, (metres, clip))
            return [("skipped", 0, None, None, None, None)]
        return play(t, name, steps, settle, most)

    # 1. Walk away, facing away, as Joe did: face it, turn round, walk eight seconds, stop.
    def away(rows):
        t.A.face("creature:RooftopPredator")
        t.A.do("look", x=10, seconds=1.35)
        t.A.press("W")
        trace(t, 4.0, "away", rows)
        t.shot("A", "away-mid")
        trace(t, 4.0, "away", rows)
        t.A.release("W")
    if manoeuvre(t, "walk away 8 s, then stop", away)[0][0] != "skipped":
        t.shot("A", "away-stopped")

    # 2. Backwards, facing it, so a picture has it following.
    def backwards(rows):
        t.A.face("creature:RooftopPredator")
        t.A.press("S")
        trace(t, 2.5, "back", rows)
        t.shot("A", "backwards-mid-1")
        trace(t, 0.4, "back", rows)
        t.shot("A", "backwards-mid-2")
        trace(t, 2.5, "back", rows)
        t.A.release("S")
    if manoeuvre(t, "walk backwards 5 s facing it, then stop", backwards)[0][0] != "skipped":
        t.shot("A", "backwards-stopped")

    # 3. Walk, stop, walk, stop.
    def stop_go(rows):
        t.A.face("creature:RooftopPredator")
        t.A.do("look", x=10, seconds=1.35)
        for _ in range(3):
            t.A.press("W")
            trace(t, 2.5, "go", rows)
            t.A.release("W")
            trace(t, 2.5, "stop", rows)
    # Run and Idle for each of the three, and room for the other Predator stopping on its stroll: its Idle lines read
    # the same as the chaser's.
    manoeuvre(t, "walk 2.5 s and stop 2.5 s, three times", stop_go, most=7)

    # 4. Circles: walking while turning about 65 degrees a second, some five metres across.
    def circles(rows):
        t.A.press("W")
        for i in range(3):
            t.A.do("look", x=5, seconds=0.1)
            began = time.time()
            while time.time() - began < 4.0:
                t.A.do("look", x=5, seconds=0.25)
                s = t.A.state()
                rows.append(("circle", round(time.time() - began, 2), s["me"].get("km"), s["me"].get("speed_mps"),
                             *chaser(s)))
            t.shot("A", f"circle-{i}")
        t.A.release("W")
    manoeuvre(t, "walk in circles 12 s", circles)

    # 5. At it and through it: it has no collision, so the player walks past and on.
    def through(rows):
        t.A.face("creature:RooftopPredator")
        t.A.press("W")
        trace(t, 1.0, "through", rows)
        t.shot("A", "through-passing")
        trace(t, 3.0, "through", rows)
        t.A.release("W")
    manoeuvre(t, "walk toward it and past it", through)

    # 6. A shuffle in place: short taps, toward it and back, and side to side. It should not set it running, since the
    # player never gets a metre beyond its reach. (Eight taps all toward it walk through it and out the other side.)
    def shuffle(rows):
        t.A.face("creature:RooftopPredator")
        for key in ["W", "S"] * 4 + ["A", "D"] * 3:
            t.A.key(key, 0.12)
            trace(t, 0.4, "shuffle", rows)
    rows = manoeuvre(t, "a shuffle in place, fourteen taps", shuffle)
    if rows[0][0] != "skipped":
        # Counted from when it first stands: it may still be running in place from the manoeuvre before (`creep`).
        stood = next((i for i, r in enumerate(rows) if r[5] == "Idle"), len(rows))
        t.check("once standing, the shuffle never set it running",
                stood < len(rows) and all(r[5] != "Run" for r in rows[stood:]),
                [(round(r[4], 2), r[5]) for r in rows[stood:] if r[5] == "Run"][:3] or f"never stood: {rows[-1][4:]}")

    # 7. Round it, close: strafing while facing it, so the player circles it at about its reach.
    def orbit(rows):
        t.A.face("creature:RooftopPredator")
        t.A.press("D")
        began = time.time()
        while time.time() - began < 8.0:
            t.A.send("face", 10, target="creature:RooftopPredator", seconds=0.3)
            s = t.A.state()
            rows.append(("orbit", round(time.time() - began, 2), s["me"].get("km"), s["me"].get("speed_mps"),
                         *chaser(s)))
        t.shot("A", "orbit")
        t.A.release("D")
    manoeuvre(t, "strafe round it 8 s, facing it", orbit)

    # 8. How long it runs beside a player who has stopped after a walk: the keys are up for thirty seconds.
    def long_stop(rows):
        t.A.face("creature:RooftopPredator")
        t.A.do("look", x=10, seconds=1.35)
        t.A.key("W", 6.0)
        trace(t, 30.0, "stopped", rows)
        t.A.face("creature:RooftopPredator")
        t.shot("A", "thirty-seconds-after-stopping")
    rows = manoeuvre(t, "walk 6 s, then stand 30 s", long_stop)
    if rows[0][0] != "skipped":
        running = [r for r in rows if r[0] == "stopped" and r[5] == "Run"]
        print(f"  ran beside a stopped player for {running[-1][1] if running else 0:.1f} s of 30", flush=True)
