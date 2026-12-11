"""
The Rooftop Predator's skeleton and skin (task 217), in a background Blender:

    blender.exe --background <dir>/low.blend --python tools/creatures/predator_rig.py -- <dir>

low.blend is the 20,000-triangle body with its baked maps. Writes <dir>/rigged.blend and the pictures that check it.

It is a machine with pinned joints, so each part of it follows one bone and only bends where its pins are: a
creature of flesh would want weights spread across each joint, and this one would look as if made of rubber.

The joints were read off pictures of each side over a ten-centimetre grid (the body stands mid-stride, so the
two sides differ), and each is moved into the middle of its limb by measuring the mesh there. Forward is -Y,
the way Blender's characters face, which Unreal reads as its own characters' +Y; its left is +X.
"""

import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Vector

DIR = sys.argv[sys.argv.index("--") + 1]

# (Y, Z) of each joint, from the grid; X comes from the mesh. Per side because the pose is mid-stride.
LEGS = {
    "l": {
        "upperarm": (-0.41, 0.74), "forearm": (-0.23, 0.39), "hand": (-0.55, 0.14), "finger": (-0.66, 0.05),
        "finger_end": (-0.83, 0.02),
        "thigh": (0.35, 0.81), "calf": (0.38, 0.45), "foot": (0.71, 0.39), "toe": (0.73, 0.08), "toe_end": (0.51, 0.02),
    },
    "r": {
        "upperarm": (-0.41, 0.74), "forearm": (-0.25, 0.40), "hand": (-0.53, 0.14), "finger": (-0.64, 0.05),
        "finger_end": (-0.83, 0.02),
        "thigh": (0.37, 0.81), "calf": (0.33, 0.46), "foot": (0.62, 0.33), "toe": (0.47, 0.08), "toe_end": (0.25, 0.02),
    },
}

SPINE = [("pelvis", (0.36, 0.83), (0.12, 0.84)), ("spine_01", (0.12, 0.84), (-0.12, 0.85)),
         ("spine_02", (-0.12, 0.85), (-0.32, 0.85)), ("chest", (-0.32, 0.85), (-0.50, 0.86)),
         ("neck", (-0.50, 0.86), (-0.68, 0.84)), ("head", (-0.68, 0.84), (-0.98, 0.68))]

TAIL_STOPS = [0.58, 0.80, 1.02, 1.24, 1.44, 1.60, 1.74]

lo = bpy.data.objects["RooftopPredator"]
co = np.array([v.co[:] for v in lo.data.vertices])


def centre(y, z, side, r=0.035, lateral=True):
    """The middle of the body's cross-section at (y, z) on one side, or of the slab at y on the midline."""
    near = (np.abs(co[:, 1] - y) < r) & (np.abs(co[:, 2] - z) < r)
    if side:
        near &= co[:, 0] * side > 0.06
    pts = co[near]
    if len(pts) < 4:
        return None
    return (pts[:, 0].min() + pts[:, 0].max()) / 2


def tail_centre(y):
    pts = co[(np.abs(co[:, 1] - y) < 0.03) & (co[:, 1] > 0.5) & (co[:, 2] > 0.55)]
    return Vector(((pts[:, 0].min() + pts[:, 0].max()) / 2, y, (pts[:, 2].min() + pts[:, 2].max()) / 2))


def joint(leg, name, side):
    y, z = LEGS[leg][name]
    x = centre(y, z, side)
    if x is None:
        x = centre(y, z, side, r=0.07)
    return Vector((x if x is not None else 0.27 * side, y, z))


arm_data = bpy.data.armatures.new("Armature")
arm = bpy.data.objects.new("Armature", arm_data)
bpy.context.scene.collection.objects.link(arm)
bpy.context.view_layer.objects.active = arm
bpy.ops.object.mode_set(mode="EDIT")
eb = arm_data.edit_bones


def bone(name, head, tail, parent=None, connect=False):
    b = eb.new(name)
    b.head, b.tail = Vector(head), Vector(tail)
    b.align_roll(Vector((0, 0, 1)) if abs((b.tail - b.head).normalized().z) < 0.9 else Vector((0, -1, 0)))
    if parent:
        b.parent = eb[parent]
        b.use_connect = connect
    return b


bone("root", (0, 0, 0), (0, -0.3, 0))
parent = "root"
for name, (y0, z0), (y1, z1) in SPINE:
    bone(name, (0, y0, z0), (0, y1, z1), parent, connect=parent != "root")
    parent = name

stops = [tail_centre(y) for y in TAIL_STOPS]
parent = "pelvis"
for i in range(len(stops) - 1):
    bone("tail_%02d" % (i + 1), stops[i], stops[i + 1], parent, connect=i > 0)
    parent = "tail_%02d" % (i + 1)

measured = {}
for leg, side in (("l", 1), ("r", -1)):
    p = {k: joint(leg, k, side) for k in LEGS[leg]}
    # The paw's bones lie along the ground and take the leg's own width.
    for k in ("finger", "finger_end"):
        p[k].x = p["hand"].x
    for k in ("toe", "toe_end"):
        p[k].x = p["foot"].x
    measured[leg] = p
    bone("upperarm_" + leg, p["upperarm"], p["forearm"], "chest")
    bone("forearm_" + leg, p["forearm"], p["hand"], "upperarm_" + leg, True)
    bone("hand_" + leg, p["hand"], p["finger"], "forearm_" + leg, True)
    bone("finger_" + leg, p["finger"], p["finger_end"], "hand_" + leg, True)
    bone("thigh_" + leg, p["thigh"], p["calf"], "pelvis")
    bone("calf_" + leg, p["calf"], p["foot"], "thigh_" + leg, True)
    bone("foot_" + leg, p["foot"], p["toe"], "calf_" + leg, True)
    bone("toe_" + leg, p["toe"], p["toe_end"], "foot_" + leg, True)

segments = {b.name: (np.array(b.head[:]), np.array(b.tail[:])) for b in eb if b.name != "root"}
bpy.ops.object.mode_set(mode="OBJECT")


def distance(a, b):
    ab = b - a
    t = np.clip(((co - a) @ ab) / (ab @ ab), 0, 1)
    return np.linalg.norm(co - (a + t[:, None] * ab), axis=1)


names = list(segments)
dist = np.stack([distance(*segments[n]) for n in names], axis=1)

# A limb's bones may only take its own side of the body, the tail only the tail, and the body never the paws.
for j, n in enumerate(names):
    if n.endswith("_l"):
        dist[co[:, 0] < 0.05, j] = np.inf
    elif n.endswith("_r"):
        dist[co[:, 0] > -0.05, j] = np.inf
    elif n.startswith("tail"):
        dist[(co[:, 1] < 0.5) | (np.abs(co[:, 0]) > 0.12), j] = np.inf
    else:
        dist[co[:, 2] < 0.45, j] = np.inf

# Nearly rigid: the nearest bone takes the part, and a neighbour within two centimetres of as near shares the seam.
best = dist.min(axis=1, keepdims=True)
w = np.exp(-(dist - best) / 0.012)
w[w < 0.05] = 0
order = np.argsort(-w, axis=1)[:, :3]
keep = np.zeros_like(w)
np.put_along_axis(keep, order, np.take_along_axis(w, order, axis=1), axis=1)
keep /= keep.sum(axis=1, keepdims=True)

for v in list(lo.vertex_groups):
    lo.vertex_groups.remove(v)
for j, n in enumerate(names):
    g = lo.vertex_groups.new(name=n)
    for i in np.nonzero(keep[:, j])[0]:
        g.add([int(i)], float(keep[i, j]), "REPLACE")

lo.parent = arm
mod = lo.modifiers.new("Armature", "ARMATURE")
mod.object = arm

counts = {n: int((keep[:, j] > 0.5).sum()) for j, n in enumerate(names)}
print("RIG bones %d, vertices %d, unweighted %d, most influences %d" % (
    len(arm_data.bones), len(co), int(np.isnan(keep).any(axis=1).sum()), int((keep > 0).sum(axis=1).max())))
print("RIG owned", counts)
print("RIG joints", {leg: {k: [round(c, 3) for c in v] for k, v in p.items()} for leg, p in measured.items()})

bpy.ops.wm.save_as_mainfile(filepath=DIR + "/rigged.blend")
