"""
The Rooftop Predator's clips (task 217), in a background Blender, on the body predator_rig.py made:

    blender.exe --background <dir>/rigged.blend --python tools/creatures/predator_animate.py -- <dir>

Writes <dir>/animated.blend, one Action per clip, keyed on every bone every frame, with nothing else in the file
moving them: what is exported is what was looked at.

Each clip is written as where the paws go and how the body leans, solved by Blender's IK onto the leg bones and
then read back off them: a paw on the ground stays on the ground because it is put there, not because a rotation
happened to land it there. All in metres and seconds, 30 frames a second; forward is -Y.

Gameplay times, from docs/worlds/capital.md, are kept here as numbers so the game can be checked against them:
"""

import math
import sys

import bpy
from mathutils import Euler, Matrix, Quaternion, Vector

DIR = sys.argv[sys.argv.index("--") + 1]
FPS = 30

# clip: (seconds, loops, speed in m/s the clip was made for, events in seconds)
CLIPS = {
    "Idle": (2.0, True, 0.0, {}),
    "Walk": (1.0, True, 0.8, {}),
    "Run": (0.6, True, 6.0, {}),
    "Rake": (1.0, False, 0.0, {"hit_left": 0.30, "hit_right": 0.55}),
    "Pounce": (1.9, False, 0.0, {"crouch_ends": 0.80, "lands": 1.53, "leap_metres": 10.0}),
    "Bite": (0.9, False, 0.0, {"hit": 0.35}),
    "Hurt": (0.5, False, 0.0, {}),
    "Die": (1.6, False, 0.0, {}),
}

arm = bpy.data.objects["Armature"]
bones = arm.data.bones
P = arm.pose.bones
REST = {b.name: b.matrix_local.copy() for b in bones}

# ---- controls: IK onto each lower leg, and paws and toes that hold a world orientation -----------------------
LEGS = {  # leg: (upper, lower, paw, toe, side)
    "fl": ("upperarm_l", "forearm_l", "hand_l", "finger_l", 1), "fr": ("upperarm_r", "forearm_r", "hand_r", "finger_r", -1),
    "hl": ("thigh_l", "calf_l", "foot_l", "toe_l", 1), "hr": ("thigh_r", "calf_r", "foot_r", "toe_r", -1),
}

# The pastern's direction from the ball of the paw up to the joint above it, the same on both sides.
CANON = {"f": Vector((0, 0.11, 0.09)).normalized(), "h": Vector((0, 0.08, 0.30)).normalized()}
NEUTRAL = {"fl": Vector((0.30, -0.55, 0.05)), "fr": Vector((-0.30, -0.55, 0.05)),
           "hl": Vector((0.29, 0.55, 0.08)), "hr": Vector((-0.29, 0.55, 0.08))}

controls = {}
for leg, (upper, lower, paw, toe, side) in LEGS.items():
    t = bpy.data.objects.new("T_" + leg, None)
    p = bpy.data.objects.new("P_" + leg, None)
    q = bpy.data.objects.new("Q_" + leg, None)
    for o in (t, p, q):
        bpy.context.scene.collection.objects.link(o)
    ik = P[lower].constraints.new("IK")
    ik.target, ik.chain_count, ik.iterations, ik.use_tail = t, 2, 200, True
    for name, target in ((paw, p), (toe, q)):
        c = P[name].constraints.new("COPY_ROTATION")
        c.target = target
    pastern = REST[paw].to_translation() - REST[paw].to_translation()  # placeholder for clarity
    head, tail = REST[paw].to_translation(), (REST[paw] @ Matrix.Translation((0, bones[paw].length, 0))).to_translation()
    rest_dir = (head - tail).normalized()  # from the ball up to the wrist or hock
    want = CANON[leg[0]]
    base = math.atan2(rest_dir.cross(want).x, rest_dir.dot(want))  # about X, taking the rest pastern to the canon
    controls[leg] = dict(t=t, p=p, q=q, paw=paw, toe=toe, base=base, length=bones[paw].length)


def rx(deg):
    return Matrix.Rotation(math.radians(deg), 4, "X")


def place_leg(leg, ball, lift=0.0, curl=0.0, yaw=0.0):
    """The ball of the paw at `ball`; `lift` raises the heel (degrees, + lifts), `curl` bends the toes down."""
    c = controls[leg]
    turn = Matrix.Rotation(math.radians(yaw), 4, "Z")
    paw_rot = turn @ rx(math.degrees(c["base"]) + lift) @ REST[c["paw"]].to_3x3().to_4x4()
    joint_above = ball - (paw_rot.to_3x3() @ Vector((0, c["length"], 0)))
    c["t"].matrix_world = Matrix.Translation(joint_above)
    c["p"].matrix_world = paw_rot
    c["q"].matrix_world = turn @ rx(curl) @ REST[c["toe"]].to_3x3().to_4x4()


def world_rot(name, pitch=0.0, yaw=0.0, roll=0.0):
    """Turns a bone about the armature's own axes, in degrees: pitch + is nose-up, yaw + is to its left, roll + is
    its left side up. Expressed in the bone's rest frame, so that it reads the same on every bone."""
    r = (Matrix.Rotation(math.radians(yaw), 3, "Z") @ Matrix.Rotation(math.radians(-pitch), 3, "X")
         @ Matrix.Rotation(math.radians(roll), 3, "Y"))
    rest = REST[name].to_3x3()
    P[name].rotation_mode = "QUATERNION"
    P[name].rotation_quaternion = (rest.transposed() @ r @ rest).to_quaternion()


def world_move(name, offset):
    P[name].location = REST[name].to_3x3().transposed() @ Vector(offset)


def reset():
    for pb in P:
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = Quaternion()
        pb.location = Vector()
    for leg in LEGS:
        place_leg(leg, NEUTRAL[leg])


def tail(wave=0.0, lift=0.0, phase=0.0, droop=0.0):
    """A wave travelling down the tail: `wave` degrees of sway per joint, `lift` raises it, `droop` lets it fall."""
    for i in range(1, 7):
        sway = wave * math.sin(phase - i * 0.6) * (0.5 + i * 0.12)
        # The tail points backwards, so turning it nose-up, as world_rot reads it, lowers it.
        world_rot("tail_%02d" % i, pitch=-(lift if i < 3 else lift * 0.3) + droop * (1.4 if i == 1 else 0.6), yaw=sway)


def ease(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


def between(t, a, b):
    return ease((t - a) / (b - a))


def key(t, frames):
    """Piecewise-smooth value at t from [(time, value)...]."""
    if t <= frames[0][0]:
        return frames[0][1]
    for (t0, v0), (t1, v1) in zip(frames, frames[1:]):
        if t <= t1:
            s = ease((t - t0) / (t1 - t0))
            return v0 + (v1 - v0) * s if not isinstance(v0, Vector) else v0.lerp(v1, s)
    return frames[-1][1]


def cycle(p, duty, sweep, height, home, lift_end=35.0, reach=-12.0, tuck=60.0, curl=40.0):
    """One foot over one stride, in place: on the ground and sliding back for `duty` of it, then swung forward."""
    p %= 1.0
    if p < duty:
        s = p / duty
        ball = home + Vector((0, -sweep / 2 + sweep * s, 0))
        heel = reach + (lift_end - reach) * max(0.0, (s - 0.55) / 0.45) ** 1.5 if s > 0.55 else reach * (1 - s / 0.55)
        return ball, heel, 0.0
    s = (p - duty) / (1 - duty)
    ball = home + Vector((0, sweep / 2 - sweep * ease(s), height * math.sin(math.pi * s) ** 0.8))
    heel = lift_end + (tuck - lift_end) * math.sin(math.pi * min(s * 1.6, 1.0)) if s < 0.6 else tuck + (reach - tuck) * ease((s - 0.6) / 0.4)
    return ball, heel, curl * math.sin(math.pi * s)


# ---- the clips -------------------------------------------------------------------------------------------------
def idle(t, d):
    w = 2 * math.pi * t / d
    world_move("pelvis", (0, 0, 0.008 * math.sin(w)))
    world_rot("chest", pitch=1.2 * math.sin(w))
    world_rot("neck", pitch=2 * math.sin(w + 0.6), yaw=10 * math.sin(w * 0.5) ** 3)
    world_rot("head", pitch=-2 * math.sin(w + 0.6), yaw=6 * math.sin(w * 0.5))
    tail(wave=5, lift=4, phase=w)


def walk(t, d):
    p = t / d
    w = 2 * math.pi * p
    for leg, off in (("hl", 0.0), ("fl", 0.25), ("hr", 0.5), ("fr", 0.75)):
        ball, heel, curl = cycle(p - off, 0.62, 0.8, 0.12 if leg[0] == "f" else 0.10, NEUTRAL[leg])
        place_leg(leg, ball, heel, curl)
    world_move("pelvis", (0.015 * math.sin(w), 0, -0.012 * math.cos(2 * w) - 0.02))
    world_rot("pelvis", roll=2 * math.sin(w), yaw=2 * math.sin(w))
    world_rot("chest", yaw=-3 * math.sin(w + 1.6), roll=-2 * math.sin(w + 1.6))
    world_rot("neck", pitch=-4 - 2 * math.cos(2 * w))
    world_rot("head", pitch=4 + 2 * math.cos(2 * w), yaw=2 * math.sin(w + 1.6))
    tail(wave=7, lift=-2, phase=w)


def run(t, d):
    p = t / d
    w = 2 * math.pi * p
    stretch = math.cos(2 * math.pi * (p - 0.37))  # +1 stretched out in the air, -1 gathered under itself
    for leg, off in (("hl", 0.0), ("hr", 0.08), ("fl", 0.42), ("fr", 0.50)):
        home = NEUTRAL[leg] + Vector((0, 0.05 if leg[0] == "h" else 0.0, 0))
        ball, heel, curl = cycle(p - off, 0.25, 0.9, 0.28 if leg[0] == "f" else 0.24, home,
                                 lift_end=40, reach=-18, tuck=75, curl=55)
        place_leg(leg, ball, heel, curl)
    world_move("pelvis", (0, 0.04 * stretch, 0.05 * math.cos(4 * math.pi * (p - 0.37)) - 0.06))
    world_rot("pelvis", pitch=-6 * stretch)
    world_rot("spine_01", pitch=5 * stretch)
    world_rot("spine_02", pitch=5 * stretch)
    world_rot("chest", pitch=3 * stretch)
    world_rot("neck", pitch=-6 - 4 * stretch)
    world_rot("head", pitch=4 + 6 * stretch)
    tail(wave=4, lift=6 * stretch - 4, phase=w)


def rake(t, d):
    back = key(t, [(0, 0.0), (0.18, 1.0), (0.7, 1.0), (1.0, 0.0)])
    world_move("pelvis", (0, 0.12 * back, -0.07 * back))
    world_rot("pelvis", pitch=12 * back)
    side = key(t, [(0.12, 0.0), (0.3, 1.0), (0.42, -1.0), (0.56, -1.0), (0.75, 0.0)])
    world_rot("chest", yaw=-10 * side, roll=6 * side)
    world_rot("neck", pitch=-14 * back, yaw=-8 * side)
    world_rot("head", pitch=6 * back, yaw=-6 * side)
    hl, fl, fr = NEUTRAL["fl"], NEUTRAL["fl"], NEUTRAL["fr"]
    # Each claw: up and out, then down and across where the target stands. Hits at 0.30 s and 0.55 s.
    left = [(0.05, (fl, -12, 0)), (0.2, (Vector((0.42, -0.62, 0.72)), 70, 30)), (0.30, (Vector((0.06, -1.05, 0.18)), -40, -10)),
            (0.38, (Vector((0.12, -0.95, 0.20)), -20, 10)), (0.52, (Vector((0.30, -0.62, 0.05)), -12, 0))]
    right = [(0.30, (fr, -12, 0)), (0.45, (Vector((-0.42, -0.62, 0.72)), 70, 30)), (0.55, (Vector((-0.06, -1.05, 0.18)), -40, -10)),
             (0.63, (Vector((-0.12, -0.95, 0.20)), -20, 10)), (0.80, (Vector((-0.30, -0.58, 0.05)), -12, 0))]
    for leg, track in (("fl", left), ("fr", right)):
        ball = key(t, [(a, v[0]) for a, v in track])
        place_leg(leg, ball, key(t, [(a, v[1]) for a, v in track]), key(t, [(a, v[2]) for a, v in track]))
    tail(wave=12, lift=8 * back, phase=t * 14)


LEAP = (0.80, 1.53)  # leaves the ground, lands


def pounce_root(t):
    a, b = LEAP
    if t < a:
        return Vector()
    s = min((t - a) / (b - a), 1.0)
    y = -9.6 * s - 0.4 * between(t, b, b + 0.3)
    return Vector((0, y, 1.1 * 4 * s * (1 - s)))


def pounce(t, d):
    a, b = LEAP
    root = pounce_root(t)
    world_move("root", root)
    crouch = key(t, [(0, 0.0), (0.3, 1.0), (0.8, 1.0), (0.9, 0.0)])
    land = key(t, [(b - 0.05, 0.0), (b + 0.12, 1.0), (d, 0.0)])
    stretch = key(t, [(a, 0.0), (a + 0.12, 1.0), (b - 0.25, 0.4), (b - 0.05, -0.3), (b + 0.1, -0.6), (d, 0.0)])
    shiver = 0.004 * math.sin(t * 90) * key(t, [(0.3, 0.0), (0.5, 1.0), (0.8, 1.0), (0.82, 0.0)])
    world_move("pelvis", (shiver, 0.08 * crouch, -0.24 * crouch - 0.15 * land))
    world_rot("pelvis", pitch=-4 * crouch + 14 * key(t, [(a, 0.0), (a + 0.1, 1.0), (b - 0.3, 0.0), (b - 0.05, -1.0), (b + 0.2, 0.0)]))
    world_rot("spine_01", pitch=4 * stretch)
    world_rot("spine_02", pitch=4 * stretch)
    world_rot("neck", pitch=-10 * crouch + 6 * stretch)
    world_rot("head", pitch=12 * crouch)
    for leg in LEGS:
        home = NEUTRAL[leg]
        front = leg[0] == "f"
        if t < a + (0.0 if front else 0.05):
            place_leg(leg, home + Vector((0, 0.04 * crouch if front else -0.06 * crouch, 0)), 20 * crouch if not front else -12, 0)
            continue
        if t < b + (0.0 if front else 0.1):
            s = (t - a) / (b - a)
            if front:
                air = key(s, [(0, Vector((0, 0.15, 0.30))), (0.5, Vector((0, -0.45, 0.35))), (1.0, Vector((0, -0.35, -0.05)))])
                ball = root + home + air
                place_leg(leg, ball, key(s, [(0, 70.0), (0.6, -20.0), (1.0, -12.0)]), key(s, [(0, 50.0), (0.6, -10.0), (1.0, 0.0)]))
            else:
                air = key(s, [(0, Vector((0, 0.35, 0.10))), (0.35, Vector((0, 0.45, 0.25))), (1.0, Vector((0, -0.2, 0.15)))])
                ball = root + home + air
                place_leg(leg, ball, key(s, [(0, 40.0), (0.4, 0.0), (1.0, 50.0)]), key(s, [(0, 30.0), (1.0, 20.0)]))
            continue
        # Landed: the paws stay where they came down while the body settles over them, then step home.
        end = pounce_root(d)
        down = pounce_root(b + (0.0 if front else 0.1)) + home + (Vector((0, -0.35, 0)) if front else Vector((0, -0.2, 0)))
        down.z = home.z
        step = between(t, b + (0.15 if front else 0.22), b + (0.32 if front else 0.37))
        ball = down.lerp(end + home, step) + Vector((0, 0, 0.12 * math.sin(math.pi * step)))
        place_leg(leg, ball, -12, 25 * math.sin(math.pi * step))
    tail(wave=6, lift=10 * stretch - 6 * crouch, phase=t * 9)
    # the tip twitches while it waits
    world_rot("tail_06", yaw=25 * math.sin(t * 22) * crouch)


def bite(t, d):
    load = key(t, [(0, 0.0), (0.2, 1.0), (0.28, 0.0)])
    lunge = key(t, [(0.2, 0.0), (0.35, 1.0), (0.5, 1.0), (0.85, 0.0)])
    world_move("pelvis", (0, 0.05 * load - 0.26 * lunge, -0.05 * load + 0.02 * lunge))
    # The hind paws stay put and the heels come up behind the lunge, which is what lets them stay put.
    for leg in ("hl", "hr"):
        place_leg(leg, NEUTRAL[leg], 32 * lunge, -20 * lunge)
    world_rot("pelvis", pitch=-3 * lunge)
    world_rot("neck", pitch=14 * load - 16 * lunge)
    world_rot("head", pitch=-6 * load - 10 * key(t, [(0.25, 0.0), (0.33, 1.0), (0.38, -0.6), (0.55, 0.0)]))
    step = between(t, 0.18, 0.34)
    back = between(t, 0.55, 0.8)
    stepped = NEUTRAL["fl"] + Vector((0, -0.32, 0))
    ball = NEUTRAL["fl"].lerp(stepped, step).lerp(NEUTRAL["fl"], back)
    place_leg("fl", ball + Vector((0, 0, 0.12 * (math.sin(math.pi * step) + math.sin(math.pi * back)))), -12,
              20 * (math.sin(math.pi * step) + math.sin(math.pi * back)))
    tail(wave=10, lift=-6 * lunge, phase=t * 12)


def hurt(t, d):
    hit = key(t, [(0, 0.0), (0.08, 1.0), (0.2, 0.7), (0.5, 0.0)])
    world_move("pelvis", (0.03 * hit, 0.08 * hit, -0.04 * hit))
    world_rot("pelvis", roll=-6 * hit)
    world_rot("chest", pitch=6 * hit, yaw=8 * hit)
    world_rot("neck", pitch=14 * hit, yaw=10 * hit)
    world_rot("head", pitch=6 * hit)
    tail(wave=18 * hit, lift=10 * hit, phase=t * 30)


HIND_DEAD = {"hl": (Vector((0.14, 0.40, 0.0)), 105.0, 165.0), "hr": (Vector((-0.06, 0.46, 0.0)), 105.0, 165.0)}


def die(t, d):
    rear = key(t, [(0, 0.0), (0.22, 1.0), (0.4, 0.0)])
    fall = key(t, [(0.25, 0.0), (0.95, 1.0)])
    head_down = key(t, [(0.6, 0.0), (1.15, 1.0)])
    world_move("pelvis", (-0.10 * fall, 0.05 * fall, 0.03 * rear - 0.50 * fall))
    world_rot("pelvis", roll=-24 * fall, pitch=6 * rear - 3 * fall)
    world_rot("chest", roll=-6 * fall)
    world_rot("neck", pitch=20 * rear - 26 * head_down, yaw=12 * head_down)
    world_rot("head", pitch=8 * rear - 8 * head_down, roll=-25 * head_down)
    spread = {"fl": Vector((0.12, -0.40, 0)), "fr": Vector((-0.02, -0.30, 0))}
    for leg in ("fl", "fr"):
        place_leg(leg, NEUTRAL[leg] + spread[leg] * fall + Vector((0, 0, 0.02 * fall)), -12 - 28 * fall, 20 * fall)
    # The hind legs go limp. They slide back as the hips come down, and each paw tips over until it lies flat with its
    # sole to the sky and its toes trailing, as a cat's do when it lies down. Kept in a standing pose under hips half a
    # metre lower, they folded into a crouch with one paw in the air and its toes up (Joe, 11 December).
    # HIND_DEAD: how far back and out each ball goes, how far the paw tips (pastern from pointing up to lying forward
    # along the ground), and how far the toes turn (from forward to trailing back). The paws leave the ground while
    # they tip, so the toes knuckle over as they drag rather than swinging through the floor.
    drag = math.sin(math.pi * fall)
    for leg, (reach, tip, toes) in HIND_DEAD.items():
        ball = NEUTRAL[leg] + reach * fall + Vector((0, 0, 0.09 * drag - 0.03 * fall))
        place_leg(leg, ball, -12 + (tip + 12) * fall, toes * fall)
    tail(wave=8 * (1 - fall), droop=26 * fall, phase=t * 10)


MAKERS = {"Idle": idle, "Walk": walk, "Run": run, "Rake": rake, "Pounce": pounce, "Bite": bite, "Hurt": hurt, "Die": die}

# ---- sample, then key ----------------------------------------------------------------------------------------
order = [b.name for b in bones]
parents = {b.name: (b.parent.name if b.parent else None) for b in bones}
local_rest = {n: (REST[parents[n]].inverted() @ REST[n] if parents[n] else REST[n]) for n in order}

samples = {}
for clip, (seconds, loops, speed, events) in CLIPS.items():
    # Every clip ends on a key at its full length; in a loop that key is the first one again, which is how
    # Unreal reads a loop.
    frames = round(seconds * FPS) + 1
    rows = []
    miss = {leg: (0.0, 0) for leg in LEGS}
    for f in range(frames):
        t = f / FPS
        reset()
        MAKERS[clip](t, seconds)
        bpy.context.view_layer.update()
        ev = arm.evaluated_get(bpy.context.evaluated_depsgraph_get())
        pose = {n: ev.pose.bones[n].matrix.copy() for n in order}
        # How far each leg fell short of where it was sent: a paw the IK could not reach slides.
        for leg, (upper, lower, paw, toe, side) in LEGS.items():
            reached = (ev.matrix_world @ ev.pose.bones[lower].tail)
            gap = (reached - controls[leg]["t"].matrix_world.to_translation()).length
            if gap > miss[leg][0]:
                miss[leg] = (gap, f)
        row = {}
        for n in order:
            rel = pose[parents[n]].inverted() @ pose[n] if parents[n] else pose[n]
            row[n] = local_rest[n].inverted() @ rel
        rows.append(row)
    samples[clip] = rows
    print("CLIP %s %d frames, worst IK miss by leg (cm, frame): %s" % (
        clip, frames, ", ".join("%s %.1f@%d" % (leg, g * 100, f) for leg, (g, f) in miss.items())))

# The controls only existed to be read back.
for pb in P:
    for c in list(pb.constraints):
        pb.constraints.remove(c)
    pb.location, pb.rotation_quaternion = Vector(), Quaternion()
for o in [o for o in bpy.data.objects if o.type == "EMPTY"]:
    bpy.data.objects.remove(o)

arm.animation_data_create()
for clip, rows in samples.items():
    act = bpy.data.actions.new(clip)
    act.use_fake_user = True
    slot = act.slots.new(id_type="OBJECT", name="Armature")
    strip = act.layers.new("Layer").strips.new(type="KEYFRAME")
    bag = strip.channelbag(slot, ensure=True)
    for n in order:
        group = bag.groups.new(n)
        series = {"location": [], "rotation_quaternion": []}
        prev = None
        for m in (row[n] for row in rows):
            loc, q, _ = m.decompose()
            if prev is not None and prev.dot(q) < 0:
                q.negate()
            prev = q
            series["location"].append(loc)
            series["rotation_quaternion"].append(q)
        for path, values in series.items():
            for i in range(len(values[0])):
                fc = bag.fcurves.new('pose.bones["%s"].%s' % (n, path), index=i)
                fc.group = group
                fc.keyframe_points.add(len(values))
                fc.keyframe_points.foreach_set("co", [c for f, v in enumerate(values) for c in (f, v[i])])
                fc.update()
    act.use_frame_range = True
    act.frame_start, act.frame_end = 0, len(rows) - 1
    act.use_cyclic = CLIPS[clip][1]
    act["seconds"], act["loops"], act["speed"] = CLIPS[clip][0], CLIPS[clip][1], CLIPS[clip][2]
    for k, v in CLIPS[clip][3].items():
        act["event_" + k] = v

arm.animation_data.action = bpy.data.actions["Idle"]
arm.animation_data.action_slot = bpy.data.actions["Idle"].slots[0]
bpy.context.scene.render.fps = FPS
bpy.ops.wm.save_as_mainfile(filepath=DIR + "/animated.blend")
print("SAVED", [a.name for a in bpy.data.actions])
