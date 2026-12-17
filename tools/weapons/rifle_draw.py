"""
The rifle's draw from the back and holster to it (task 224 piece 2), authored in Blender's UI session through the MCP:

    exec(open("H:/Programming/SpaceMMO/tools/weapons/rifle_draw.py", encoding="utf-8").read())
    result = setup()                  # the Humanoid man and the rifle, from their FBXs, in an empty scene
    result = check_poses()            # the dumped poses on him, and the rifle on the back and in the hand

The poses come from the game, not from a clip: `SpaceMMODumpRiflePoses` stands a body in a test world with its own
animation blueprint and writes every bone's component-space transform with the rifle on the back (idle) and up (aim),
so the draw starts and ends where the game draws him. Written to client/Saved/RiflePoses/Race<n>.json.

Unreal's component space is left-handed, centimetres, +Y ahead and -X to the body's right; the Humanoid's FBX imports
into Blender as (x, -y, z) / 100 of it, fitted on 16 December to 5 micrometres over all 71 bones. A transform U in
Unreal is F U F^-1 in Blender, F = diag(1, -1, 1) / 100. A bone's posed world matrix is then
F U_pose U_ref^-1 F^-1 times its rest matrix, whatever axes the importer gave the bone.
"""

import json
import math

import bpy
from mathutils import Matrix, Quaternion, Vector

PROJECT = "H:/Programming/SpaceMMO/client/"
BODY_FBX = PROJECT + "RawContent/Characters/HumanoidMale/HumanoidMale.fbx"
RIFLE_FBX = PROJECT + "RawContent/Weapons/LaserRifle/LaserRifle.fbx"
POSES = PROJECT + "Saved/RiflePoses/Race%d.json"

F = Matrix.Diagonal((0.01, -0.01, 0.01, 1.0))
F_INV = Matrix.Diagonal((100.0, -100.0, 100.0, 1.0))


def _context():
    win = bpy.context.window_manager.windows[0]
    area = next(a for a in win.screen.areas if a.type == "VIEW_3D")
    return bpy.context.temp_override(window=win, area=area, scene=win.scene, view_layer=win.view_layer)


def load(race=0):
    with open(POSES % race, encoding="utf-8") as f:
        return json.load(f)


def ue(entry):
    """An Unreal transform from the dump, as a matrix in Unreal's own coordinates."""
    x, y, z, w = entry["q"]
    return Matrix.Translation(Vector(entry["t"])) @ Quaternion((w, x, y, z)).to_matrix().to_4x4()


def to_blender(u):
    return F @ u @ F_INV


def to_ue(b):
    return F_INV @ b @ F


def setup():
    """The Humanoid man and the rifle, imported from the FBXs the game was made from, into an empty scene."""
    if bpy.data.objects:
        raise RuntimeError("setup() wants an empty scene; it found %s" % [o.name for o in bpy.data.objects])
    with _context():
        bpy.ops.import_scene.fbx(filepath=BODY_FBX, use_anim=False, ignore_leaf_bones=False, automatic_bone_orientation=False)
        arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
        arm.name = "Body"
        bpy.ops.import_scene.fbx(filepath=RIFLE_FBX)
    return {"objects": sorted(o.name for o in bpy.data.objects), "bones": len(bpy.data.objects["Body"].data.bones)}


def _order(arm):
    out, todo = [], [b for b in arm.data.bones if b.parent is None]
    while todo:
        b = todo.pop(0)
        out.append(b.name)
        todo.extend(b.children)
    return out


def set_pose(pose, race=0):
    """Puts the body in a dumped pose ("idle", "aim") or a dict of bone -> Unreal component-space matrix."""
    d = load(race)
    arm = bpy.data.objects["Body"]
    bones = pose if isinstance(pose, dict) else {n: ue(e) for n, e in d["poses"][pose].items()}
    for name in _order(arm):
        if name not in bones:
            continue
        pb = arm.pose.bones[name]
        rest_world = arm.matrix_world @ pb.bone.matrix_local
        world = to_blender(bones[name] @ ue(d["reference"][name]).inverted()) @ rest_world
        pb.matrix = arm.matrix_world.inverted() @ world
        bpy.context.view_layer.update()


def bone_ue(name, race=0):
    """A bone's current posed transform, back in Unreal's component space."""
    d = load(race)
    arm = bpy.data.objects["Body"]
    pb = arm.pose.bones[name]
    rest_world = arm.matrix_world @ pb.bone.matrix_local
    world = arm.matrix_world @ pb.matrix
    return to_ue(world @ rest_world.inverted()) @ ue(d["reference"][name])


def place_rifle(where, race=0):
    """The rifle where the game hangs it: "back" on spine_05, "hand" in hand_r, from the body as posed now."""
    d = load(race)
    bone, rel = (d["back_bone"], d["rifle_on_back"]) if where == "back" else (d["hand_bone"], d["rifle_in_hand"])
    rifle = bpy.data.objects["LaserRifle"]
    rifle.matrix_world = to_blender(bone_ue(bone, race) @ ue(rel))
    bpy.context.view_layer.update()
    return rifle.matrix_world.copy()


def check_poses(race=0):
    """Each dumped pose put on the body and read back; and in the aim, the rifle's LeftHand socket against the IK'd
    left hand, which the game puts there: both say the conversion is right, or not."""
    d = load(race)
    out = {}
    for pose in ("idle", "aim"):
        set_pose(pose, race)
        worst = max((bone_ue(n, race).translation - ue(e).translation).length for n, e in d["poses"][pose].items()
                    if n in bpy.data.objects["Body"].pose.bones)
        out[pose + "_worst_cm"] = round(worst, 3)
    place_rifle("hand", race)
    socket = bpy.data.objects["SOCKET_LeftHand"].matrix_world.translation
    hand_l = (bpy.data.objects["Body"].matrix_world @ bpy.data.objects["Body"].pose.bones["hand_l"].head)
    out["aim_left_hand_to_socket_cm"] = round((socket - hand_l).length * 100, 2)
    return out


# ------------------------------------------------------------------------------------------------
# Posing, in Blender's world: the body stands at the origin facing -Y (Unreal's +Y), its right at -X, metres.

AHEAD, RIGHT, UP = Vector((0, -1, 0)), Vector((-1, 0, 0)), Vector((0, 0, 1))


def _degrees(q):
    """How far a quaternion turns, in degrees, 0 to 180. A quaternion and its negative are the same turn, and
    `.angle` reports one of them as 360 less the other: 93 degrees came back as 267 (16 December), which had every
    search that wanted the smallest turn wanting the wrong one."""
    a = math.degrees(q.angle) % 360.0
    return min(a, 360.0 - a)


def _turn(a, b):
    """Degrees between two orientations (quaternions), 0 to 180."""
    return _degrees(a.rotation_difference(b))


def _arm():
    return bpy.data.objects["Body"]


def world(name):
    arm = _arm()
    return arm.matrix_world @ arm.pose.bones[name].matrix


def head(name):
    return world(name).translation.copy()


def set_world(name, m):
    arm = _arm()
    arm.pose.bones[name].matrix = arm.matrix_world.inverted() @ m
    bpy.context.view_layer.update()


def turn(name, axis, degrees, pivot=None):
    """Turns a bone, and so everything under it, about a world axis through its head (or pivot)."""
    p = head(name) if pivot is None else Vector(pivot)
    r = Matrix.Rotation(math.radians(degrees), 4, Vector(axis).normalized())
    set_world(name, Matrix.Translation(p) @ r @ Matrix.Translation(-p) @ world(name))


def _aim(name, at_head, to):
    """Turns a bone about its head so the line from its head to at_head's head points at `to`."""
    a = head(at_head) - head(name)
    b = Vector(to) - head(name)
    p = head(name)
    r = a.rotation_difference(b).to_matrix().to_4x4()
    set_world(name, Matrix.Translation(p) @ r @ Matrix.Translation(-p) @ world(name))


def _rest_rel(child, parent):
    bones = _arm().data.bones
    return bones[parent].matrix_local.inverted() @ bones[child].matrix_local


def _rest_bend(side):
    """The elbow's bend in the skeleton's rest pose, degrees (29 on the Humanoid)."""
    bones = _arm().data.bones
    return math.degrees(bones["upperarm_" + side].matrix_local.to_3x3().col[1].angle(
        bones["lowerarm_" + side].matrix_local.to_3x3().col[1]))


def reach(side, wrist, pole, hand=None):
    """The arm put exactly on a wrist position, its elbow toward `pole` (a world direction), as an arm moves: the
    elbow a hinge about the forearm's own Z axis, bending only the way an elbow bends (the game's idle and aim poses
    bend about that axis alone, to 0.1 degrees); the upper arm rolled to put that hinge across the arm's plane; then
    the hand turned to `hand` (a world matrix whose translation is ignored) if given, half its roll about the forearm
    carried by lowerarm_twist_01 as a forearm carries it. Out of reach, it reaches as far as it can along the line and
    reports how short it fell, in cm.
    (Until 16 December this turned each bone by the smallest rotation that pointed it: the elbow landed in the right
    place but could fold any way, 139 degrees off its hinge and bent backward past straight. Joe: "looks like it's
    bending almost backward".)"""
    up, low, hd, tw = "upperarm_" + side, "lowerarm_" + side, "hand_" + side, "lowerarm_twist_01_" + side
    s = head(up)
    a = (head(low) - s).length
    b = (head(hd) - head(low)).length
    to = Vector(wrist) - s
    d = to.length
    short = max(0.0, d - (a + b - 1e-4))
    d = min(max(d, abs(a - b) + 1e-4), a + b - 1e-4)
    u = to.normalized()
    v = Vector(pole) - Vector(pole).dot(u) * u
    v.normalize()
    cos_s = max(-1.0, min(1.0, (a * a + d * d - b * b) / (2 * a * d)))
    elbow = s + a * (cos_s * u + math.sqrt(max(0.0, 1 - cos_s * cos_s)) * v)
    d1 = (elbow - s).normalized()
    d2 = (s + u * d - elbow).normalized()

    rel = _rest_rel(low, up)
    r3 = rel.to_3x3().normalized()
    # A bone's Y axis does not run along the limb in this skeleton (imported as Unreal has it: the child sits along
    # the parent's X), so the limb's line is taken from where the child is.
    y = rel.translation.normalized()                             # along the upper arm, its own axes
    f_rest = (r3 @ _rest_rel(hd, low).translation.normalized()).normalized()   # the forearm at rest, same axes
    h = r3 @ Vector((0, 0, 1))                                   # the hinge, in the upper arm's own axes
    h = (h - h.dot(y) * y).normalized()
    m_local = Matrix((y, h, y.cross(h))).transposed()
    sc = world(up).to_scale()
    rest_bend = _rest_bend(side)
    was = world(up).to_quaternion()
    best = None
    for n in (d1.cross(d2), -d1.cross(d2)):
        if n.length < 1e-6:
            n = d1.cross(v) if d1.cross(v).length > 1e-6 else d1.orthogonal()
        n = n.normalized()
        m_world = Matrix((d1, n, d1.cross(n))).transposed()
        r_u = m_world @ m_local.transposed()
        t_local = r_u.transposed() @ d2
        beta = math.degrees(math.atan2(h.dot(f_rest.cross(t_local)), f_rest.dot(t_local)))
        bend = rest_bend - beta                                  # flexion turns the forearm about -Z
        # An elbow bends from straight (a little past, at most) to some 150 degrees; of the two ways to roll the
        # upper arm, the one that bends it so -- and, for an arm near straight where both nearly do, the one
        # nearer the roll it had, so a straight arm does not flip over.
        bad = 0.0 if -5.0 <= bend <= 170.0 else 1000.0
        change = _turn(r_u.to_quaternion(), was)
        if best is None or bad + change < best[3]:
            best = (r_u, beta, bend, bad + change)
    r_u, beta, bend, _ = best
    up_w = r_u.to_4x4() @ Matrix.Diagonal((sc.x, sc.y, sc.z, 1.0))
    up_w.translation = s
    set_world(up, up_w)
    set_world(low, up_w @ rel @ Matrix.Rotation(math.radians(beta), 4, "Z"))
    if hand is not None:
        m = hand.to_3x3().normalized().to_4x4()
        m.translation = head(hd)
        hs = world(hd).to_scale()
        set_world(hd, m @ Matrix.Diagonal((hs.x, hs.y, hs.z, 1.0)))
    # half the forearm's roll into its twist bone: the roll is about the forearm's line, X in these bones
    q = _rest_rel(hd, low).to_quaternion().inverted() @ (world(low).inverted() @ world(hd)).to_quaternion()
    _, roll = q.to_swing_twist("X")
    hand_w = world(hd)
    set_world(tw, world(low) @ _rest_rel(tw, low) @ Matrix.Rotation(roll / 2, 4, "X"))
    set_world(hd, hand_w)
    return round(short * 100, 2)


def elbow_state(side="r"):
    """(bend, degrees off the hinge, the hand's roll about the forearm, the upper arm's roll about itself), degrees,
    each from the skeleton's rest: what an arm can and cannot do, read off the bones."""
    up, low, hd = "upperarm_" + side, "lowerarm_" + side, "hand_" + side
    q = _rest_rel(low, up).to_quaternion().inverted() @ (world(up).inverted() @ world(low)).to_quaternion()
    sw, tw = q.to_swing_twist("Z")
    qh = _rest_rel(hd, low).to_quaternion().inverted() @ (world(low).inverted() @ world(hd)).to_quaternion()
    _, ht = qh.to_swing_twist("X")
    qu = _rest_rel(up, "clavicle_" + side).to_quaternion().inverted() @ (world("clavicle_" + side).inverted() @ world(up)).to_quaternion()
    _, ut = qu.to_swing_twist("X")
    return (round(_rest_bend(side) - math.degrees(tw), 1), round(_degrees(sw), 1),
            round(math.degrees(ht), 1), round(math.degrees(ut), 1))


def hands_on_rifle(race=0):
    """Each hand's world matrix relative to the rifle's, as the game holds it up: read off the aim pose, in Blender's
    own bone axes, so `rifle_world @ it` is a hand's world matrix to give reach()."""
    keep = capture()
    rifle = bpy.data.objects["LaserRifle"]
    was = rifle.matrix_world.copy()
    set_pose("aim", race)
    r = place_rifle("hand", race).inverted()
    out = (r @ world("hand_r"), r @ world("hand_l"))
    apply(keep)
    rifle.matrix_world = was                    # this only reads: the rifle goes back where it was
    bpy.context.view_layer.update()
    return out


def rifle_grip_target(race=0):
    """Where hand_r must be, as a world matrix, to take the rifle off the back exactly where it hangs now."""
    right, _ = hands_on_rifle(race)
    return place_rifle("back", race) @ right


def turn_error(race=0):
    """Degrees between the rifle as it hangs on the back and as the right hand would hold it now: zero at the grab."""
    keep = bpy.data.objects["LaserRifle"].matrix_world.copy()
    back = place_rifle("back", race)
    held = place_rifle("hand", race)
    bpy.data.objects["LaserRifle"].matrix_world = keep
    return round(_turn(back.to_quaternion(), held.to_quaternion()), 3), round(
        (back.translation - held.translation).length * 100, 3)


VIEWS = {
    "behind": ((-1.6, 2.4, 1.55), (0.0, 0.0, 1.15)),
    "right": ((-3.0, 0.15, 1.3), (0.0, 0.0, 1.15)),
    "front": ((-1.4, -2.6, 1.5), (0.0, 0.0, 1.2)),
}


def picture(path, view):
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.display.shading.light = "STUDIO"
    sc.display.shading.color_type = "MATERIAL"
    sc.render.resolution_x, sc.render.resolution_y = 420, 480
    cd = bpy.data.cameras.get("DrawCam") or bpy.data.cameras.new("DrawCam")
    cam = bpy.data.objects.get("DrawCam") or bpy.data.objects.new("DrawCam", cd)
    if cam.name not in sc.collection.objects:
        sc.collection.objects.link(cam)
    sc.camera = cam
    loc, target = VIEWS[view]
    cam.location = loc
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    cd.lens = 50
    sc.render.filepath = path
    with _context():
        bpy.ops.render.render(write_still=True)
    return path


# ------------------------------------------------------------------------------------------------
# Keys, frames and measuring.

FPS = 30


def capture():
    """The body's pose now, as each bone's local basis."""
    return {pb.name: pb.matrix_basis.copy() for pb in _arm().pose.bones}


def apply(pose):
    for pb in _arm().pose.bones:
        if pb.name in pose:
            pb.matrix_basis = pose[pb.name]
    bpy.context.view_layer.update()


def _smooth(t):
    return t * t * (3 - 2 * t)


def blend(a, b, t):
    out = {}
    for n, ma in a.items():
        mb = b[n]
        la, ra, sa = ma.decompose()
        lb, rb, sb = mb.decompose()
        out[n] = Matrix.LocRotScale(la.lerp(lb, t), ra.slerp(rb, t), sa.lerp(sb, t))
    return out


def at(keys, f):
    """The pose at frame f between keyed poses {frame: pose}, eased in and out of each."""
    frames = sorted(keys)
    if f <= frames[0]:
        return keys[frames[0]]
    for f0, f1 in zip(frames, frames[1:]):
        if f0 <= f <= f1:
            return blend(keys[f0], keys[f1], _smooth((f - f0) / (f1 - f0)))
    return keys[frames[-1]]


_HANDS = ("hand_", "thumb_", "index_", "middle_", "ring_", "pinky_")
_RAYS = (Vector((0.31, 0.17, 0.93)), Vector((-0.6, 0.71, -0.36)), Vector((0.77, -0.55, 0.32)))


def _inside(tree, p):
    """Inside the skin by ray crossings, two of three directions agreeing: a nearest face's normal says nothing
    reliable near a joint, and the hands' holes spoil a single ray now and then."""
    votes = 0
    for d in _RAYS:
        crossings, o = 0, p.copy()
        while True:
            hit = tree.ray_cast(o, d)
            if hit[0] is None:
                break
            crossings += 1
            o = hit[0] + d * 1e-5
        votes += crossings % 2
    return votes >= 2


def clearance(stride=7, who=False):
    """How far the rifle keeps out of the body now, cm: the deepest a rifle vertex goes inside the skin (negative), or
    the nearest it comes (positive). The hands are left out; they hold it."""
    from mathutils.bvhtree import BVHTree
    import bmesh
    body = bpy.data.objects["HumanoidMale"]
    dg = bpy.context.evaluated_depsgraph_get()
    ev = body.evaluated_get(dg)
    me = ev.to_mesh()
    names = {g.index: g.name for g in body.vertex_groups}
    keep, owners = [], []
    for v in body.data.vertices:
        owner = names[max(v.groups, key=lambda g: g.weight).group] if v.groups else ""
        keep.append(not owner.startswith(_HANDS))
        if keep[-1]:
            owners.append(owner)
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.verts.ensure_lookup_table()
    gone = [bm.verts[i] for i, k in enumerate(keep) if not k]
    bmesh.ops.delete(bm, geom=gone, context="VERTS")
    bm.transform(body.matrix_world)
    bm.verts.index_update()
    bm.faces.ensure_lookup_table()
    tree = BVHTree.FromBMesh(bm)
    ev.to_mesh_clear()
    rifle = bpy.data.objects["LaserRifle"]
    m = rifle.matrix_world
    best, part, per = 1e9, "", {}
    verts = rifle.data.vertices
    for i in range(0, len(verts), stride):
        p = m @ verts[i].co
        hit = tree.find_nearest(p)
        if hit[0] is None:
            continue
        loc, normal, face, dist = hit
        signed = -dist if _inside(tree, p) else dist
        owner = owners[bm.faces[face].verts[0].index]
        if who == "all":
            per[owner] = min(per.get(owner, 1e9), signed)
        if signed < best:
            best = signed
            part = owner
    out = round(best * 100, 1)
    bm.free()
    if who == "all":
        return {k: round(v * 100, 1) for k, v in sorted(per.items(), key=lambda kv: kv[1]) if v < 0.03}
    return (out, part) if who else out


def rifle_at(grip, barrel, roll=0.0, sight=None):
    """A rifle world matrix with its pistol grip at `grip` and its barrel along `barrel`, sight toward `sight` (the sky
    by default) as far as the barrel allows, then rolled `roll` degrees about the barrel. The rifle's own axes in
    Blender are its import's: +X barrel, +Z sight."""
    x = Vector(barrel).normalized()
    s = UP if sight is None else Vector(sight)
    z = (s - s.dot(x) * x).normalized()
    z = Matrix.Rotation(math.radians(roll), 3, x) @ z
    y = z.cross(x)
    m = Matrix((x, y, z)).transposed().to_4x4()
    m.translation = Vector(grip)
    return m


def hold(rifle_world, pole_r, pole_l, left=True, race=0):
    """Both arms on a rifle placed at rifle_world, each hand as it holds the rifle up. Returns how short each fell, cm."""
    right, left_rel = hands_on_rifle(race)
    hr = rifle_world @ right
    out = [reach("r", hr.translation, pole_r, hr)]
    if left:
        hl = rifle_world @ left_rel
        out.append(reach("l", hl.translation, pole_l, hl))
    return out


# ------------------------------------------------------------------------------------------------
# The draw as the rifle's own path: the body's spine and head blend between keyed poses, and every frame from the
# grab on, both arms are solved onto the rifle where its path has it. Blending the arms instead let the rifle cut
# 13 cm through the back between keys (measured 16 December).


def _catmull(points, s):
    """A point on a Catmull-Rom curve through `points`, s in [0, len - 1]."""
    n = len(points) - 1
    i = min(int(s), n - 1)
    t = s - i
    p0, p1, p2, p3 = points[max(i - 1, 0)], points[i], points[i + 1], points[min(i + 2, n)]
    return 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t)


def rifle_path(keys, f):
    """The rifle's world matrix at frame f, through keyed rifle matrices {frame: matrix}: its grip on a smooth curve
    through the keyed grips, timed as the keys are, eased; its turn slerped between neighbouring keys."""
    frames = sorted(keys)
    if f <= frames[0]:
        return keys[frames[0]].copy()
    if f >= frames[-1]:
        return keys[frames[-1]].copy()
    i = max(j for j, k in enumerate(frames) if k <= f)
    f0, f1 = frames[i], frames[i + 1]
    t = _smooth((f - f0) / (f1 - f0))
    grips = [keys[k].translation.copy() for k in frames]
    at_ = _catmull(grips, i + t)
    q = keys[f0].to_quaternion().slerp(keys[f1].to_quaternion(), t)
    m = q.to_matrix().to_4x4()
    m.translation = at_
    return m


_LEFT_ARM = ("clavicle_l", "upperarm_l", "upperarm_twist_01_l", "lowerarm_l", "lowerarm_twist_01_l", "hand_l")


def build(body_keys, rifle_keys, poles_r, poles_l, grab, catch, held, race=0):
    """Every frame's pose: body from body_keys; from `grab` on the right arm on the rifle's path; the left arm going
    from its keyed pose at `catch` to on the fore-grip at `held`. Poles are {frame: world direction}, interpolated."""
    right, left_rel = hands_on_rifle(race)
    last = max(max(body_keys), max(rifle_keys))
    frames = {}
    for f in range(0, last + 1):
        apply(at(body_keys, f))
        if f >= grab:
            rw = rifle_path(rifle_keys, f)
            hr = rw @ right
            reach("r", hr.translation, _pole(poles_r, f), hr)
            if f > catch:
                free = capture()
                hl = rw @ left_rel
                reach("l", hl.translation, _pole(poles_l, f), hl)
                w = _smooth(min(1.0, (f - catch) / (held - catch)))
                if w < 1.0:
                    caught = capture()
                    mixed = blend({n: free[n] for n in _LEFT_ARM}, {n: caught[n] for n in _LEFT_ARM}, w)
                    apply(mixed)
        frames[f] = capture()
    return frames


def _pole(poles, f):
    ks = sorted(poles)
    if f <= ks[0]:
        return poles[ks[0]]
    for a, b in zip(ks, ks[1:]):
        if a <= f <= b:
            return poles[a].lerp(poles[b], _smooth((f - a) / (b - a)))
    return poles[ks[-1]]


def survey(frames, grab, stride=5):
    """Each frame's clearance, the rifle on the back before the grab and in the hand from it."""
    out = []
    for f in sorted(frames):
        apply(frames[f])
        place_rifle("back" if f < grab else "hand")
        out.append((f,) + clearance(stride=stride, who=True))
    return out


def elbow_pole(side):
    """The way the elbow bends now: from the shoulder-wrist line out to the elbow, a world direction. Solving with
    this as the pole gives back the same elbow, so keyed poses survive the per-frame solve unchanged."""
    s, e, w = head("upperarm_" + side), head("lowerarm_" + side), head("hand_" + side)
    u = (w - s).normalized()
    v = (e - s) - (e - s).dot(u) * u
    return v.normalized()


# ------------------------------------------------------------------------------------------------
# The seat. Holding the pistol grip in the firing grip as the rifle hangs would need the elbow below the hip (the
# grip hangs pointing up the back; measured 16 December, no elbow on the circle brings the wrist under 116 degrees).
# So the hand takes the rifle in the grip that is natural where it hangs, G, and turns it into the firing grip,
# InHand, as it swings: the rifle sits in the hand at slerp(G, InHand, seat), seat a curve in the clip. The game
# captures G as the hand closes (attach keeping the world transform), so no body pops at the grab, whatever its build.

def wrist(side="r"):
    """Degrees between the forearm and the hand (wrist to the middle knuckle): 3 at rest, 36 in the game's aim."""
    fa = (head("hand_" + side) - head("lowerarm_" + side)).normalized()
    hd = (head("middle_01_" + side) - head("hand_" + side)).normalized()
    return round(math.degrees(fa.angle(hd)), 1)


def in_hand(race=0):
    """The rifle relative to hand_r in Blender's world axes, as the game holds it: rifle_world = hand_world @ it."""
    right, _ = hands_on_rifle(race)
    return right.inverted()


def seated(grip, seat, race=0):
    """The rifle relative to the hand at a seat between the grab's grip G (0) and the firing grip (1)."""
    ih = in_hand(race)
    lg, rg, sg = grip.decompose()
    li, ri, si = ih.decompose()
    return Matrix.LocRotScale(lg.lerp(li, seat), rg.slerp(ri, seat), sg.lerp(si, seat))


def hand_path(keys, f):
    """The right hand's world matrix at frame f through keyed hand matrices: position on a smooth curve, turn slerped."""
    return rifle_path(keys, f)


def build_seated(body_keys, hand_keys, seat_keys, grip, poles_r, poles_l, grab, catch, held, race=0):
    """Every frame's pose with the right hand on its own keyed path, the rifle in it at the seat's grip, and the left
    hand going onto the fore-grip from `catch` to `held`. Returns ({frame: pose}, {frame: rifle world})."""
    _, left_rel = hands_on_rifle(race)
    last = max(body_keys)
    poses, rifles = {}, {}
    for f in range(0, last + 1):
        apply(at(body_keys, f))
        if f >= grab:
            h = hand_path(hand_keys, f)
            reach("r", h.translation, _pole(poles_r, f), h)
            rw = world("hand_r") @ seated(grip, _curve(seat_keys, f), race)
            rifles[f] = rw
            if f > catch:
                free = capture()
                hl = rw @ left_rel
                reach("l", hl.translation, _pole(poles_l, f), hl)
                w = _smooth(min(1.0, (f - catch) / (held - catch)))
                if w < 1.0:
                    caught = capture()
                    apply(blend({n: free[n] for n in _LEFT_ARM}, {n: caught[n] for n in _LEFT_ARM}, w))
        poses[f] = capture()
    return poses, rifles


def _curve(keys, f):
    ks = sorted(keys)
    if f <= ks[0]:
        return keys[ks[0]]
    for a, b in zip(ks, ks[1:]):
        if a <= f <= b:
            return keys[a] + (keys[b] - keys[a]) * _smooth((f - a) / (b - a))
    return keys[ks[-1]]


def show(poses, rifles, f, race=0):
    """Frame f on the body, the rifle where it is then: on the back before the grab."""
    apply(poses[f])
    if f in rifles:
        bpy.data.objects["LaserRifle"].matrix_world = rifles[f]
        bpy.context.view_layer.update()
    else:
        place_rifle("back", race)


def best_rifle(pose, grip, barrel, rolls=range(0, 360, 20), race=0, rel=None):
    """The rifle at `grip` along `barrel`, rolled about the barrel to whichever turn the right hand holds most easily
    from `pose` (in the grip `rel`, the firing grip by default): the least strained arm (strain_cost) over every elbow
    on its circle, with anything the rifle cuts into the body counted against it. Returns (rifle world, elbow pole,
    strain cost, clearance cm)."""
    ih = in_hand(race) if rel is None else rel
    best = None
    for roll in rolls:
        rw = rifle_at(grip, barrel, roll)
        h = rw @ ih.inverted()
        apply(pose)
        s = head("upperarm_r")
        u = (h.translation - s).normalized()
        a = u.orthogonal().normalized()
        b = u.cross(a)
        for k in range(0, 360, 30):
            pole = math.cos(math.radians(k)) * a + math.sin(math.radians(k)) * b
            apply(pose)
            if reach("r", h.translation, pole, h) > 0.5:
                continue
            w = strain_cost(arm_strain())
            if best is not None and w > best[2] + 25:
                continue
            bpy.data.objects["LaserRifle"].matrix_world = rw
            bpy.context.view_layer.update()
            c = clearance(stride=8)
            cost = w + max(0.0, -c) * 10
            if best is None or cost < best[4]:
                best = (rw, pole, w, c, cost)
    return best[:4]


# ------------------------------------------------------------------------------------------------
# The blocked draw, grip-up carry (proposed 16 December, awaiting Joe's word): the rifle hung with its pistol grip by
# the right shoulder blade, sight to the right so it lies flat, barrel down to the left hip. The hand goes over the
# shoulder and closes on the firing grip; the wrist is bent 9 degrees there, against 116 at best for the carry the
# game has now. Frames at 30 a second.

GRIP_UP_BACK = dict(grip=(-0.12, 0.14, 1.26), barrel=(0.45, 0.10, -1.0), sight=(-1.0, 0.0, 0.0))
_FINGERS = ("thumb_", "index_", "middle_", "ring_", "pinky_")


def grip_up_on_back(race=0):
    """The proposed carry relative to spine_05, from the idle pose; Blender world axes."""
    set_pose("idle", race)
    c = GRIP_UP_BACK
    return world("spine_05").inverted() @ rifle_at(Vector(c["grip"]), Vector(c["barrel"]), 0, Vector(c["sight"]))


def block_draw(race=0):
    """The draw, blocked: returns (poses, rifles, back) -- each frame's pose, the rifle's world matrix from the grab
    on, and the carry relative to spine_05 for the frames before it."""
    BACK, LEFT, DOWN = -AHEAD, -RIGHT, -UP
    back = grip_up_on_back(race)
    ih = in_hand(race)
    set_pose("idle", race)
    k_idle = capture()

    # The grab, frame 7: shoulders a little round to the right, head turned, hand over the shoulder on the grip.
    for b in ("spine_03", "spine_04", "spine_05"):
        turn(b, UP, -6)
    turn("head", UP, -20)
    r_grab = world("spine_05") @ back
    h = r_grab @ ih.inverted()
    s = head("upperarm_r")
    u = (h.translation - s).normalized()
    a = u.orthogonal().normalized()
    pole_grab = math.cos(math.radians(300)) * a + math.sin(math.radians(300)) * u.cross(a)
    reach("r", h.translation, pole_grab, h)
    k_grab = capture()
    pole_grab = elbow_pole("r")

    set_pose("aim", race)
    k_aim = capture()
    r_aim = place_rifle("hand", race)
    pa_r, pa_l = elbow_pole("r"), elbow_pole("l")
    fingers = [n for n in k_aim if n.endswith("_r") and n.startswith(_FINGERS)]
    closed = {n: k_aim[n] for n in fingers}

    port = blend(k_grab, k_aim, 0.6)
    port.update({n: k_grab[n] for n in _LEFT_ARM})
    body = {0: k_idle, 7: k_grab, 13: port, 18: k_aim}

    # Out of the carry and up (9), over the shoulder muzzle-forward (11), to the port (13); each rolled to the
    # turn the hand holds most easily.
    g = r_grab.translation
    lift = best_rifle(at(body, 9), g + UP * 0.16 + BACK * 0.10 + RIGHT * 0.10, LEFT * 0.2 + DOWN + BACK * 0.35)
    over = best_rifle(at(body, 11), Vector((-0.30, 0.0, 1.42)), AHEAD * 0.5 + DOWN * 0.6 + RIGHT * 0.15)
    portr = best_rifle(at(body, 13), Vector((-0.22, -0.24, 1.22)), AHEAD + UP * 0.25 + LEFT * 0.1, rolls=range(-30, 31, 10))
    # The mount: out ahead of the shoulder at 16, then back into it, so the stock never sweeps up the chest.
    mount = r_aim.copy()
    mount.translation = r_aim.translation + AHEAD * 0.14 + DOWN * 0.06
    rkeys = {7: r_grab, 9: lift[0], 11: over[0], 13: portr[0], 16: mount, 18: r_aim}
    poles_r = {7: pole_grab, 9: lift[1], 11: over[1], 13: portr[1], 16: pa_r, 18: pa_r}
    poles_l = {13: LEFT * 0.6 + DOWN, 16: pa_l, 18: pa_l}

    # The reach: elbow out to the side (3), the hand up past the stock (5), fingers starting to close.
    apply(k_idle)
    reach("r", Vector((-0.31, 0.0, 1.28)), RIGHT + DOWN * 0.6)
    body[3] = capture()
    apply(blend(k_idle, k_grab, 0.7))
    reach("r", Vector((-0.20, 0.10, 1.56)), RIGHT + UP * 0.6 + BACK * 0.3)
    k5 = capture()
    k5.update(blend({n: k_idle[n] for n in fingers}, closed, 0.35))
    body[5] = k5
    body[7] = {**k_grab, **closed}
    body[13] = {**port, **closed}

    poses = build(body, rkeys, poles_r, poles_l, grab=7, catch=12, held=16, race=race)
    rifles = {f: rifle_path(rkeys, f) for f in range(7, max(poses) + 1)}
    return poses, rifles, back


def show_draw(poses, rifles, back, f):
    apply(poses[f])
    bpy.data.objects["LaserRifle"].matrix_world = rifles[f] if f in rifles else world("spine_05") @ back
    bpy.context.view_layer.update()


def survey_draw(poses, rifles, back, stride=4):
    """Each frame: the right wrist's bend, and every body part the rifle cuts more than a centimetre into."""
    out = []
    for f in sorted(poses):
        show_draw(poses, rifles, back, f)
        c = clearance(stride=stride, who="all")
        out.append((f, wrist(), {k: v for k, v in c.items() if v < -1.0}))
    return out


def arm_strain(side="r"):
    """How contorted the arm is now, as the parts a reach over the shoulder goes wrong by (16 December: the first
    grip-up grab scored a 9-degree wrist and looked broken -- elbow 23 cm over the shoulder, hand behind the neck).
    elbow_rise: elbow above the shoulder joint, cm; hand_in: the hand inside the shoulder toward the neck, cm;
    elbow_back: the elbow behind the shoulder, cm; wrist: degrees."""
    sgn = -1.0 if side == "r" else 1.0          # the body's right is -X in Blender
    s, e, h = head("upperarm_" + side), head("lowerarm_" + side), head("hand_" + side)
    bend, off, twist, roll = elbow_state(side)
    return {
        "wrist": wrist(side),
        "elbow_rise": round((e.z - s.z) * 100, 1),
        "hand_in": round(max(0.0, (h.x - s.x) * sgn * -1) * 100, 1),
        "elbow_back": round(max(0.0, (e - s).dot(-AHEAD)) * 100, 1),
        # past what a forearm turns or an upper arm rolls: degrees outside a band round what the game's idle and aim
        # poses use (forearm -102 to +20 from the skeleton's rest, upper arm -6 to +31). The upper arm's is tight:
        # this skeleton's only upper-arm twist bone is half way down, so the shoulder's skin takes the arm's whole
        # roll, and 70 degrees past the idle's creased it deeply (16 December, port arms).
        "twist_over": round(max(0.0, -115 - twist, twist - 45), 1),
        "roll_over": round(max(0.0, -15 - roll, roll - 65), 1),
        "bend": bend,
    }


def strain_cost(m):
    return (m["wrist"] + 4 * max(0.0, m["elbow_rise"] - 10) + 4 * max(0.0, m["hand_in"] - 4)
            + 3 * max(0.0, m["elbow_back"] - 8) + 3 * m["twist_over"] + 3 * m["roll_over"])


def easiest_grab(pose, rw, race=0):
    """The elbow on its circle that holds the rifle at rw in the firing grip with the least strain, from `pose`.
    Returns (cost, strain, pole)."""
    h = rw @ in_hand(race).inverted()
    apply(pose)
    s = head("upperarm_r")
    u = (h.translation - s).normalized()
    a = u.orthogonal().normalized()
    b = u.cross(a)
    best = None
    for k in range(0, 360, 20):
        pole = math.cos(math.radians(k)) * a + math.sin(math.radians(k)) * b
        apply(pose)
        if reach("r", h.translation, pole, h) > 0.5:
            continue
        m = arm_strain()
        c = strain_cost(m)
        if best is None or c < best[0]:
            best = (c, m, pole)
    return best


# ------------------------------------------------------------------------------------------------
# The draw with a hand-off, on the carry the game has (16 December, after Joe: the grip-up grab "looking super
# contorted"; it held the firing grip with the elbow over the head and the hand behind the neck). As people draw a
# slung rifle: the right hand takes it at the hip in whatever grip is natural there, G, swings it round, the left hand
# catches the fore-grip, and the right hand re-grips onto the firing grip while the left holds it. In the clip that is
# the rifle sitting in the right hand at slerp(G, InHand, seat), `seat` a curve: 0 from the grab, 1 once re-gripped.

_IDLE_HAND = {}


def natural_hand(side="r", twist=0.0):
    """The hand's world matrix as it hangs off the forearm at rest, turned `twist` degrees about the forearm."""
    if side not in _IDLE_HAND:
        keep = capture()
        set_pose("idle")
        _IDLE_HAND[side] = world("lowerarm_" + side).inverted() @ world("hand_" + side)
        apply(keep)
    m = world("lowerarm_" + side) @ _IDLE_HAND[side]
    axis = (head("hand_" + side) - head("lowerarm_" + side)).normalized()
    p = m.translation.copy()
    return Matrix.Translation(p) @ Matrix.Rotation(math.radians(twist), 4, axis) @ Matrix.Translation(-p) @ m


def natural_grab(pose, rifle_world, race=0):
    """The right hand taking the rifle at rifle_world by its pistol grip in the least strained way: the grip in the
    palm where the firing grip has it, the hand turned as it hangs off the forearm (rolled about the forearm as far as
    a forearm rolls), over every elbow. Returns (G, pole, strain, regrip degrees): G the rifle relative to the hand."""
    ih = in_hand(race)
    palm = ih.translation.copy()                # the grip's centre from the wrist, in the hand's own axes
    grip = rifle_world.translation
    best = None
    apply(pose)
    s = head("upperarm_r")
    for k in range(0, 360, 20):
        for tw in range(-80, 81, 20):
            apply(pose)
            u = (grip - s).normalized()
            a = u.orthogonal().normalized()
            pole = math.cos(math.radians(k)) * a + math.sin(math.radians(k)) * u.cross(a)
            # two passes: the wrist goes where the palm puts the grip, then the hand turns as it hangs
            wrist_at = grip
            for _ in range(3):
                if reach("r", wrist_at, pole) > 0.5:
                    break
                h = natural_hand("r", tw)
                wrist_at = grip - h.to_3x3() @ palm
            else:
                h = natural_hand("r", tw)
                h.translation = wrist_at
                reach("r", wrist_at, pole, h)
                m = arm_strain()
                g = world("hand_r").inverted() @ rifle_world
                regrip = _turn(g.to_quaternion(), ih.to_quaternion())
                c = strain_cost(m) + 0.1 * regrip
                if best is None or c < best[0]:
                    best = (c, g, pole, m, round(regrip))
    return best[1:]


def build_handoff(body_keys, rifle_keys, grip, seat_keys, poles_r, poles_l, grab, catch, held, race=0):
    """Every frame: body from body_keys; from `grab` the right hand on the rifle's path at slerp(G, InHand, seat);
    the left hand onto the fore-grip from `catch` to `held`."""
    _, left_rel = hands_on_rifle(race)
    last = max(body_keys)
    poses = {}
    for f in range(0, last + 1):
        apply(at(body_keys, f))
        if f >= grab:
            rw = rifle_path(rifle_keys, f)
            h = rw @ seated(grip, _curve(seat_keys, f), race).inverted()
            reach("r", h.translation, _pole(poles_r, f), h)
            if f > catch:
                free = capture()
                hl = rw @ left_rel
                reach("l", hl.translation, _pole(poles_l, f), hl)
                w = _smooth(min(1.0, (f - catch) / (held - catch)))
                if w < 1.0:
                    caught = capture()
                    apply(blend({n: free[n] for n in _LEFT_ARM}, {n: caught[n] for n in _LEFT_ARM}, w))
        poses[f] = capture()
    return poses


def palm_turned(degrees, race=0):
    """The firing grip turned `degrees` about the palm's normal through the grip's centre: the pistol grip still
    across the palm, the barrel swung round with it; 180 holds the rifle running back up past the wrist. Returns the
    rifle relative to the hand, as in_hand()."""
    keep = capture()
    set_pose("aim", race)
    hand = world("hand_r")
    across = head("index_01_r") - head("pinky_01_r")
    along = head("middle_01_r") - head("hand_r")
    normal_w = across.cross(along).normalized()
    apply(keep)
    rot = hand.to_3x3().normalized()
    normal = rot.inverted() @ normal_w            # in the hand's own axes
    ih = in_hand(race)
    c = ih.translation
    turn_ = Matrix.Translation(c) @ Matrix.Rotation(math.radians(degrees), 4, normal) @ Matrix.Translation(-c)
    return turn_ @ ih


def best_hand(pose, wrist_at, want_barrel, grip, race=0, twists=range(-80, 81, 20), bends=(0.0, 0.3)):
    """The right hand at `wrist_at` holding the rifle in `grip`, turned as the forearm lets it (rolled, and bent a
    little toward the barrel's wish), the elbow anywhere on its circle: whichever has the least strain, the barrel
    nearest `want_barrel`, and the rifle cutting nothing. Returns (rifle world, pole, score, parts)."""
    want = Vector(want_barrel).normalized()
    best = None
    apply(pose)
    s = head("upperarm_r")
    u = (Vector(wrist_at) - s).normalized()
    a = u.orthogonal().normalized()
    b = u.cross(a)
    rifle = bpy.data.objects["LaserRifle"]
    for k in range(0, 360, 30):
        pole = math.cos(math.radians(k)) * a + math.sin(math.radians(k)) * b
        for tw in twists:
            apply(pose)
            if reach("r", Vector(wrist_at), pole) > 0.5:
                break
            nat = natural_hand("r", tw)
            for bend in bends:
                # the hand bent part way toward whatever turn points the barrel where it is wanted
                rw0 = nat @ grip
                fix = (rw0.to_3x3() @ Vector((1, 0, 0))).rotation_difference(want)
                q = Quaternion().slerp(fix, bend) @ nat.to_quaternion()
                h = q.to_matrix().to_4x4()
                h.translation = Vector(wrist_at)
                apply(pose)
                reach("r", Vector(wrist_at), pole, h)
                m = arm_strain()
                rw = world("hand_r") @ grip
                miss = math.degrees((rw.to_3x3() @ Vector((1, 0, 0))).angle(want))
                score = strain_cost(m) + 0.5 * miss
                if best is not None and score > best[2] + 30:
                    continue
                rifle.matrix_world = rw
                bpy.context.view_layer.update()
                c = clearance(stride=8)
                score += 10 * max(0.0, -c)
                if best is None or score < best[2]:
                    best = (rw, pole, score, dict(m, miss=round(miss), clear=c))
    return best


def _follow_pole(side, hand_world, prev, step=15):
    """Puts the arm on hand_world with the elbow wherever the arm is least strained, kept near the last frame's
    (`prev`, a world direction) so the arm does not jump between two equally easy ways from one frame to the next;
    the left arm going straight onto the fore-grip otherwise rolled its forearm 157 degrees in a frame. Returns the
    pole used."""
    pose = capture()
    s_ = head("upperarm_" + side)
    u_ = (hand_world.translation - s_).normalized()
    a_ = u_.orthogonal().normalized()
    best = None
    for k in range(0, 360, step):
        pole = math.cos(math.radians(k)) * a_ + math.sin(math.radians(k)) * u_.cross(a_)
        apply(pose)
        reach(side, hand_world.translation, pole, hand_world)
        m = arm_strain(side)
        c = strain_cost(m) if side == "r" else left_strain_cost(m)
        if prev is not None:
            c += 0.5 * math.degrees(pole.angle(prev - prev.dot(u_) * u_)) if (prev - prev.dot(u_) * u_).length > 1e-6 else 0.0
        if best is None or c < best[0]:
            best = (c, pole)
    apply(pose)
    reach(side, hand_world.translation, best[1], hand_world)
    return best[1]


_RIGHT_ARM = ("upperarm_r", "upperarm_twist_01_r", "lowerarm_r", "lowerarm_twist_01_r", "hand_r")


def build_regrip(body_keys, rifle_keys, grip, poles_r, poles_l, grab, catch, held, release, close, race=0):
    """The draw with its hand-off: the right hand holds the rifle in `grip` from `grab` to `release` and in the firing
    grip from `close`; the left hand goes onto the fore-grip from `catch` to `held` (held <= release: the left hand
    holds the rifle while the right lets go). Between release and close the right arm moves between its two holds by
    its own joints, the fingers opening and closing again, and the rifle goes on along its path in the left hand.
    In the game: back to hand_r at `grab`, to hand_l at `release`, to hand_r at `close`, each keeping the world."""
    _, left_rel = hands_on_rifle(race)
    ih = in_hand(race)
    last = max(body_keys)
    poses = {}
    prev_l = None
    for f in range(0, last + 1):
        apply(at(body_keys, f))
        if f >= grab:
            rw = rifle_path(rifle_keys, f)
            g = grip if f <= release else ih
            h = rw @ g.inverted()
            reach("r", h.translation, _pole(poles_r, f), h)
            if f > catch:
                free = capture()
                hl = rw @ left_rel
                prev_l = _follow_pole("l", hl, prev_l)
                w = _smooth(min(1.0, (f - catch) / (held - catch)))
                if w < 1.0:
                    caught = capture()
                    apply(blend({n: free[n] for n in _LEFT_ARM}, {n: caught[n] for n in _LEFT_ARM}, w))
        poses[f] = capture()
    fingers = [n for n in poses[close] if n.endswith("_r") and n.startswith(_FINGERS)]
    open_ = {n: Matrix() for n in fingers}               # the rest pose: fingers straight
    for f in range(release + 1, close):
        t = (f - release) / (close - release)
        arm = blend({n: poses[release][n] for n in _RIGHT_ARM}, {n: poses[close][n] for n in _RIGHT_ARM}, _smooth(t))
        o = math.sin(math.pi * t) * 0.6                   # open most half way
        fing = blend({n: poses[close][n] for n in fingers}, open_, o)
        poses[f] = {**poses[f], **arm, **fing}
    return poses


def left_palm_turned(degrees, race=0):
    """The left hand's hold on the fore-grip as the game aims it, turned `degrees` about the palm's normal through the
    point it holds: the left hand relative to the rifle, as hands_on_rifle()[1]."""
    keep = capture()
    rifle = bpy.data.objects["LaserRifle"]
    was = rifle.matrix_world.copy()
    set_pose("aim", race)
    across = head("index_01_l") - head("pinky_01_l")
    along = head("middle_01_l") - head("hand_l")
    normal_w = across.cross(along).normalized()
    rw = place_rifle("hand", race)
    rel = rw.inverted() @ world("hand_l")
    normal = rw.to_3x3().normalized().inverted() @ normal_w      # in the rifle's axes
    held = rel @ Vector((0, 0, 0))                               # the wrist, in the rifle's axes
    palm = rw.inverted() @ ((head("middle_01_l") + head("hand_l")) / 2)
    apply(keep)
    rifle.matrix_world = was
    bpy.context.view_layer.update()
    turn_ = Matrix.Translation(palm) @ Matrix.Rotation(math.radians(degrees), 4, normal) @ Matrix.Translation(-palm)
    return turn_ @ rel


def build_regrip2(body_keys, rifle_keys, grip, lgrip, poles_r, poles_l, grab, catch, held, release, close, seated_l,
                  race=0):
    """As build_regrip, with the left hand catching in its own hold `lgrip` (left hand relative to the rifle) and
    sliding into the aiming hold between `close` and `seated_l`."""
    _, left_rel = hands_on_rifle(race)
    ih = in_hand(race)
    last = max(body_keys)
    poses = {}
    for f in range(0, last + 1):
        apply(at(body_keys, f))
        if f >= grab:
            rw = rifle_path(rifle_keys, f)
            g = grip if f <= release else ih
            h = rw @ g.inverted()
            reach("r", h.translation, _pole(poles_r, f), h)
            if f > catch:
                free = capture()
                s = 0.0 if f <= close else _smooth(min(1.0, (f - close) / (seated_l - close)))
                lg, rg, sg = lgrip.decompose()
                la, ra, sa = left_rel.decompose()
                rel = Matrix.LocRotScale(lg.lerp(la, s), rg.slerp(ra, s), sg.lerp(sa, s))
                hl = rw @ rel
                reach("l", hl.translation, _pole(poles_l, f), hl)
                w = _smooth(min(1.0, (f - catch) / (held - catch)))
                if w < 1.0:
                    caught = capture()
                    apply(blend({n: free[n] for n in _LEFT_ARM}, {n: caught[n] for n in _LEFT_ARM}, w))
        poses[f] = capture()
    fingers = [n for n in poses[close] if n.endswith("_r") and n.startswith(_FINGERS)]
    open_ = {n: Matrix() for n in fingers}
    for f in range(release + 1, close):
        t = (f - release) / (close - release)
        arm = blend({n: poses[release][n] for n in _RIGHT_ARM}, {n: poses[close][n] for n in _RIGHT_ARM}, _smooth(t))
        fing = blend({n: poses[close][n] for n in fingers}, open_, math.sin(math.pi * t) * 0.6)
        poses[f] = {**poses[f], **arm, **fing}
    return poses


def left_round_grip(degrees, flip=False, race=0):
    """The left hand's aiming hold rolled `degrees` round the barrel's axis through the fore-grip (as a hand slides
    round a pole), and turned end for end on the palm if `flip`: the left hand relative to the rifle."""
    keep = capture()
    rifle = bpy.data.objects["LaserRifle"]
    was = rifle.matrix_world.copy()
    set_pose("aim", race)
    rw = place_rifle("hand", race)
    rel = rw.inverted() @ world("hand_l")
    palm = rw.inverted() @ ((head("middle_01_l") + head("hand_l")) / 2)
    across = head("index_01_l") - head("pinky_01_l")
    along = head("middle_01_l") - head("hand_l")
    normal = rw.to_3x3().normalized().inverted() @ across.cross(along).normalized()
    apply(keep)
    rifle.matrix_world = was
    bpy.context.view_layer.update()
    # the fore-grip's own axis under the palm, rifle axes (+X barrel): the LeftHand socket is on its underside and
    # the fore-grip is some 6 cm deep, so its axis runs 3 cm above the socket
    sock = bpy.data.objects["SOCKET_LeftHand"].matrix_local.translation
    axis_pt = Vector((palm.x, 0.0, sock.z + 0.03))
    out = rel
    if flip:
        out = Matrix.Translation(palm) @ Matrix.Rotation(math.pi, 4, normal) @ Matrix.Translation(-palm) @ out
    return Matrix.Translation(axis_pt) @ Matrix.Rotation(math.radians(degrees), 4, Vector((1, 0, 0))) @ \
        Matrix.Translation(-axis_pt) @ out


def left_strain_cost(m):
    """strain_cost for the left hand, which crosses the body to the fore-grip as a matter of course."""
    return (m["wrist"] + 4 * max(0.0, m["elbow_rise"] - 10) + 3 * max(0.0, m["elbow_back"] - 8)
            + 3 * m["twist_over"] + 3 * m["roll_over"])


def easiest_pole(side, pose, hand_world, step=10):
    """The elbow on its circle that puts the arm on hand_world from `pose` with the least strain: (pole, cost)."""
    apply(pose)
    s_ = head("upperarm_" + side)
    u_ = (hand_world.translation - s_).normalized()
    a_ = u_.orthogonal().normalized()
    best = None
    for k in range(0, 360, step):
        pole = math.cos(math.radians(k)) * a_ + math.sin(math.radians(k)) * u_.cross(a_)
        apply(pose)
        if reach(side, hand_world.translation, pole, hand_world) > 0.5:
            continue
        m = arm_strain(side)
        c = strain_cost(m) if side == "r" else left_strain_cost(m)
        if best is None or c < best[1]:
            best = (pole, c)
    return best


def block_draw_handoff(race=0, grab_turn=150):
    """The draw with the hand-off, blocked on the carry the game has (16 December). Returns (poses, rifles, spec):
    each frame's pose, the rifle's world matrix from the grab on (before it, on the back), and the frames the rifle
    changes hands at. 30 frames a second, 0.77 s:
      0-6   the right hand reaches back to the hip and takes the pistol grip turned round (palm_turned(150): wrist 5
            degrees, elbow at the side), as a hand takes something from a back pocket
      9, 11 pulls it out and down the right side, muzzle up
      13    tips it forward to low ready; the left hand comes across
      16    port arms, diagonal across the chest: the left hand holds the fore-grip, the right lets go
      19    the right hand closes in the firing grip
      20    pushed out ahead of the shoulder, 23 mounted: the game's aim pose."""
    BACK, LEFT, DOWN = -AHEAD, -RIGHT, -UP
    _IDLE_HAND.clear()
    set_pose("idle", race)
    k_idle = capture()
    set_pose("aim", race)
    k_aim = capture()
    r_aim = place_rifle("hand", race)
    pa_r, pa_l = elbow_pole("r"), elbow_pole("l")
    closed = {n: k_aim[n] for n in k_aim if n.endswith("_r") and n.startswith(_FINGERS)}

    set_pose("idle", race)
    for b in ("spine_02", "spine_03", "spine_04", "spine_05"):
        turn(b, UP, -8)
    turn("head", UP, -15)
    p_grab = capture()
    r_grab = place_rifle("back", race)
    g = palm_turned(grab_turn, race)
    h = r_grab @ g.inverted()
    pole_grab = easiest_pole("r", p_grab, h)[0]
    apply(p_grab)
    reach("r", h.translation, pole_grab, h)
    k_grab = {**capture(), **closed}

    port = blend(k_grab, k_aim, 0.6)
    port.update({n: k_grab[n] for n in _LEFT_ARM})
    first = {0: k_idle, 6: k_grab, 13: {**port, **closed}}
    pull = best_hand(at(first, 9), Vector((-0.30, 0.14, 1.00)), UP + LEFT * 0.1 + BACK * 0.2, g, race)
    side = best_hand(at(first, 11), Vector((-0.33, -0.04, 1.00)), UP + AHEAD * 0.3, g, race)
    front = best_hand(first[13], Vector((-0.20, -0.30, 1.14)), AHEAD + UP * 0.8, g, race,
                      twists=range(0, 81, 20), bends=(0.5, 0.75, 1.0))

    body = {0: k_idle, 6: k_grab, 13: first[13], 17: blend(first[13], k_aim, 0.45), 23: k_aim}
    up60 = Matrix.Rotation(math.radians(15), 3, UP) @ (AHEAD * math.cos(math.radians(60)) + UP * math.sin(math.radians(60)))
    r_port = rifle_at(Vector((-0.24, -0.30, 1.10)), up60, -60)
    mount = r_aim.copy()
    mount.translation = r_aim.translation + AHEAD * 0.14 + DOWN * 0.06
    rkeys = {6: r_grab, 9: pull[0], 11: side[0], 13: front[0], 16: r_port, 20: mount, 23: r_aim}
    k18 = rifle_path(rkeys, 18)                         # out from the chest on the way up, or the stock cuts it
    k18.translation = k18.translation + AHEAD * 0.09
    rkeys[18] = k18

    _, left_rel = hands_on_rifle(race)
    at_port = at(body, 16)

    def easiest(side_, rel):
        return easiest_pole(side_, at_port, r_port @ rel)[0]

    poles_r = {6: pole_grab, 9: pull[1], 11: side[1], 13: front[1], 16: easiest("r", g.inverted()), 20: pa_r, 23: pa_r}
    poles_l = {13: LEFT * 0.6 + DOWN, 16: easiest("l", left_rel), 23: pa_l}
    spec = dict(grab=6, catch=13, held=16, release=16, close=19)
    poses = build_regrip(body, rkeys, g, poles_r, poles_l, race=race, **spec)
    # The left arm ends in the game's own aim pose, or it would pop when the clip hands back to the aim: eased into
    # it over the last three frames (its elbow, chosen frame by frame, otherwise ends some 25 degrees round).
    end = max(poses)
    for f in range(end - 3, end + 1):
        w = _smooth((f - (end - 3)) / 3)
        poses[f] = {**poses[f], **blend({n: poses[f][n] for n in _LEFT_ARM}, {n: k_aim[n] for n in _LEFT_ARM}, w)}
    rifles = {f: rifle_path(rkeys, f) for f in range(spec["grab"], max(poses) + 1)}
    return poses, rifles, dict(spec, grip=g)


def show_handoff(poses, rifles, f, race=0):
    apply(poses[f])
    if f in rifles:
        bpy.data.objects["LaserRifle"].matrix_world = rifles[f]
        bpy.context.view_layer.update()
    else:
        place_rifle("back", race)


def survey_handoff(poses, rifles, stride=4, race=0):
    """Each frame: each arm's elbow_state (bend, off-hinge, forearm twist, upper-arm roll) and wrist bend, right then
    left, and every body part the rifle cuts more than a centimetre."""
    out = []
    for f in sorted(poses):
        show_handoff(poses, rifles, f, race)
        c = clearance(stride=stride, who="all")
        out.append((f, elbow_state("r"), wrist("r"), elbow_state("l"), wrist("l"),
                    {k: v for k, v in c.items() if v < -1.0}))
    return out


# ---------------------------------------------------------------------------------------------------------------
# Motion capture (16 December). Joe chose to work from a captured draw rather than keep keying by hand, and put a
# Mixamo clip, "Grab And Put Back Rifle" (226 frames at 30 fps, both halves), in D:/Documents/SpaceMMOAssets/Reference.
# Imported into its own scene, "Mocap", so the authoring scene is untouched.

MOCAP_FBX = "D:/Documents/SpaceMMOAssets/Reference/Grab And Put Back Rifle.fbx"

# Mixamo bone -> this skeleton's. Three Mixamo spine bones carry five of ours: two take each end one's turn.
_MIXAMO = {"Spine": ("spine_01", "spine_02"), "Spine1": ("spine_03",), "Spine2": ("spine_04", "spine_05"),
           "Neck": ("neck_01", "neck_02"), "Head": ("head",)}
for _s, _side in (("Right", "r"), ("Left", "l")):
    _MIXAMO[_s + "Shoulder"] = ("clavicle_" + _side,)
    _MIXAMO[_s + "Arm"] = ("upperarm_" + _side,)
    _MIXAMO[_s + "ForeArm"] = ("lowerarm_" + _side,)
    _MIXAMO[_s + "Hand"] = ("hand_" + _side,)
    for _f in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
        for _k in (1, 2, 3):
            _MIXAMO["%sHand%s%d" % (_s, _f, _k)] = ("%s_%02d_%s" % (_f.lower(), _k, _side),)


def mocap_armature():
    return next(o for o in bpy.data.scenes["Mocap"].objects if o.type == "ARMATURE")


def sample_mocap(frames):
    """{frame: {mixamo bone: world rotation}} -- read with the Mocap scene shown, so it evaluates."""
    win = bpy.context.window_manager.windows[0]
    main, ref = win.scene, bpy.data.scenes["Mocap"]
    src = mocap_armature()
    out = {}
    win.scene = ref
    try:
        for f in frames:
            ref.frame_set(f)
            out[f] = {n: (src.matrix_world @ src.pose.bones["mixamorig:" + n].matrix).to_quaternion()
                      for n in tuple(_MIXAMO) + ("Hips",)}
    finally:
        win.scene = main
    return out


def retarget(samples, base_frame=1, race=0, hinge=True, still_hips=True):
    """{frame: pose} on this skeleton from sampled mocap. Each mapped bone takes the turn its Mixamo bone made in the
    world since `base_frame`, on top of the game's own idle: the actor stands arms down at frame 1 as the idle does, so
    the idle comes back exactly there and every later frame is the actor's motion on this body's proportions. The
    pelvis and legs stay the idle's -- the clip plays in the upper-body slot over whatever the legs are doing. With
    `hinge`, each arm is then put back through `reach` on the same hand and the same elbow side, so no elbow leaves
    its hinge whatever the two skeletons' rest poses disagree on. With `still_hips`, the turn the actor's hips made
    is taken out of everything above them: the actor steps and turns 33 degrees into a bladed stance while drawing,
    and copied above legs that do not turn, that twisted the chest a third of the way round."""
    arm = _arm()
    set_pose("idle", race)
    idle = capture()
    idle_rot = {pb.name: (arm.matrix_world @ pb.matrix).to_quaternion() for pb in arm.pose.bones}
    target = {t: s for s, ts in _MIXAMO.items() for t in ts}
    base = samples[base_frame]
    bones = arm.data.bones
    poses = {}
    for f, rot in samples.items():
        if still_hips:
            undo = base["Hips"] @ rot["Hips"].inverted()
            rot = {n: undo @ q for n, q in rot.items()}
        P = {}
        pose = {}
        for name in _order(arm):
            b = bones[name]
            rel = (b.parent.matrix_local.inverted() @ b.matrix_local) if b.parent else b.matrix_local
            above = P[b.parent.name] if b.parent else Matrix.Identity(4)
            here = above @ rel @ idle[name]
            if name in target:
                s = target[name]
                want = (rot[s] @ base[s].inverted() @ idle_rot[name]).to_matrix().to_4x4()
                want.translation = here.translation
                pose[name] = (above @ rel).inverted() @ want
                P[name] = want
            else:
                pose[name] = idle[name].copy()
                P[name] = here
        poses[f] = pose
    if hinge:
        for f in poses:
            apply(poses[f])
            for side in ("r", "l"):
                h = world("hand_" + side)
                s_, e_ = head("upperarm_" + side), head("lowerarm_" + side)
                reach(side, h.translation, e_ - s_, h)
            poses[f] = capture()
    return poses


def barrel_line(race=0):
    """The barrel's line in the rifle's own axes: (a point on it at the fore-grip, its direction to the muzzle)."""
    rif = bpy.data.objects["LaserRifle"]
    inv = rif.matrix_world.inverted()
    a = inv @ bpy.data.objects["SOCKET_LeftHand"].matrix_world.translation
    b = inv @ bpy.data.objects["SOCKET_Muzzle"].matrix_world.translation
    return a, (b - a)


def barrel_grip(along, roll, race=0, muzzle_to_thumb=False):
    """The rifle relative to hand_r (as in_hand: rifle = hand @ it) held by the barrel in the fist: the barrel through
    where the pistol grip passes in the firing grip, along the fist's own axis (index knuckle to little finger's), the
    muzzle toward the little finger, as the actor in the clip takes it thumb down over the shoulder; `along` is the
    distance in metres from the fore-grip towards the muzzle, `roll` turns the rifle about the barrel, degrees."""
    keep = capture()
    rif = bpy.data.objects["LaserRifle"]
    was = rif.matrix_world.copy()
    set_pose("aim", race)
    hw = world("hand_r")
    rw = hw @ in_hand(race)
    axis = (head("pinky_01_r") - head("index_01_r")).normalized()
    along_ = (head("middle_01_r") - head("hand_r")).normalized()
    normal = axis.cross(along_).normalized()
    if muzzle_to_thumb:
        axis = -axis
    c = rw.translation
    p0, d = barrel_line(race)
    loc, rot, sc = rw.decompose()
    x = axis
    z = (Matrix.Rotation(math.radians(roll), 3, x) @ normal).normalized()
    y = z.cross(x)
    r3 = Matrix((x, y, z)).transposed()
    # the rifle's own barrel direction need not be its +X exactly: turn so it is the one along the fist
    dl = d.normalized()
    fix = dl.rotation_difference(Vector((1, 0, 0))).to_matrix()
    r3 = r3 @ fix
    on_barrel = p0 + dl * along / sc.x                          # rifle-local, where the fist closes
    m = r3.to_4x4() @ Matrix.Diagonal((sc.x, sc.y, sc.z, 1.0))
    m.translation = c - (m.to_3x3() @ on_barrel)
    apply(keep)
    rif.matrix_world = was
    bpy.context.view_layer.update()
    return hw.inverted() @ m


def _rigid(a, b, t):
    """Between two world matrices of one rigid thing: position along the line, turn along the arc, scale kept."""
    la, ra, sa = a.decompose()
    lb, rb, _ = b.decompose()
    return Matrix.LocRotScale(la.lerp(lb, t), ra.slerp(rb, t), sa)


def _ease(f, f0, f1):
    return _smooth(min(1.0, max(0.0, (f - f0) / float(f1 - f0))))


def _about_barrel(degrees, race=0):
    """A turn of the rifle about its own barrel line, in the rifle's axes: rifle @ it @ left_rel is the left hand
    rolled that far round the fore-grip."""
    p0, d = barrel_line(race)
    return Matrix.Translation(p0) @ Matrix.Rotation(math.radians(degrees), 4, d.normalized()) @ Matrix.Translation(-p0)


def build_mocap_draw(R, start=13, grab=31, catch=76, regrip=85, end=95, along=0.10, roll=240, race=0, carry=None,
                     to_thumb=False):
    """The draw on the captured motion R ({frame: pose} from retarget): the actor's body and arms throughout, with
    only what the rifle needs laid over them --
      start..grab   the right hand eased off the actor's path onto the barrel where the rifle hangs (the actor
                    reaches to the back of the head; the rifle hangs further back);
      grab..catch   the rifle in the fist by the barrel (barrel_grip), riding the actor's lift and swing;
      ..catch       the left hand eased onto the fore-grip, rolled round it to however the actor's hand arrives;
      catch..end    the rifle in the left hand along the actor's left hand, down to a low ready in front as the actor
                    brings it, the left hand rolling round the fore-grip to palm-under as it goes; the right hand
                    sliding from the barrel to the pistol grip by `regrip`, clear of the rifle on the way;
      regrip..end   the whole body and the rifle eased into the game's aim pose, so the clip hands over to it with no
                    pop. (Straight from the catch to the aim, the rifle went 8 cm through the head; taken palm-under
                    at the catch as the aim holds it, the left forearm twisted 168 degrees.)
    `carry` is the rifle on the back relative to spine_05 (mirrored_carry), or None for the game's own.
    Returns ({frame: pose}, {frame: rifle world}, spec): the rifle changes bones at grab (spine_05 -> hand_r), at
    catch (-> hand_l) and at end (-> hand_r, exactly InHand), each keeping its world transform."""
    G = barrel_grip(along, roll, race, muzzle_to_thumb=to_thumb)
    F = in_hand(race)
    _, left_rel = hands_on_rifle(race)
    rif = bpy.data.objects["LaserRifle"]

    def on_back():
        if carry is None:
            return place_rifle("back", race)
        m = world("spine_05") @ carry
        rif.matrix_world = m
        bpy.context.view_layer.update()
        return m

    set_pose("aim", race)
    aim = capture()
    aim_rifle = place_rifle("hand", race)
    aim_elbow = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}

    apply(R[grab])
    delta = world("hand_r").inverted() @ (on_back() @ G.inverted())

    # where the rifle is at the catch, and the left hand's roll round the fore-grip nearest the actor's hand then
    apply(R[catch])
    rifle_c = world("hand_r") @ delta @ G
    hl_c = world("hand_l")
    phi_c = min(range(-180, 180, 10), key=lambda p: (
        ((rifle_c @ _about_barrel(p, race) @ left_rel).translation - hl_c.translation).length * 100
        + 0.3 * _turn((rifle_c @ _about_barrel(p, race) @ left_rel).to_quaternion(), hl_c.to_quaternion())))
    left_c = _about_barrel(phi_c, race) @ left_rel
    left_fix = hl_c.inverted() @ (rifle_c @ left_c)

    # the right hand's place relative to the rifle while it slides back: the barrel hold to the firing grip, lifted
    # off the rifle half way (towards where the wrist sits in the firing grip) so it does not pass through it
    hold_b, hold_f = G.inverted(), F.inverted()
    off = hold_f.translation - hold_f.translation.dot(Vector((1, 0, 0))) * Vector((1, 0, 0))
    off = off.normalized() * (0.06 / rif.matrix_world.to_scale().x)

    poses, rifles = {}, {}
    for f in range(start, end + 1):
        w = _ease(f, regrip, end)
        src = R[min(f, max(R))]
        body = blend(src, aim, w) if w > 0 else src
        apply(body)
        pole = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
        pole = {s: pole[s].lerp(aim_elbow[s], w) for s in "rl"}
        hm, hl = world("hand_r"), world("hand_l")
        if f <= grab:
            rifle = on_back()
            want_r = _rigid(hm, hm @ delta, _ease(f, start, grab))
        elif f <= catch:
            want_r = hm @ delta
            rifle = want_r @ G
        else:
            rifle = _rigid(hl @ left_fix @ left_c.inverted(), aim_rifle, w)
            t = _ease(f, catch, regrip)
            h = _rigid(hold_b, hold_f, t)
            h.translation = h.translation + off * math.sin(math.pi * t)
            want_r = rifle @ h
        reach("r", want_r.translation, pole["r"], want_r)
        if f <= catch:
            k = _ease(f, catch - 9, catch)
            want_l = _rigid(hl, rifle @ left_c, k) if k > 0 else hl
        else:
            want_l = rifle @ _about_barrel(phi_c * (1.0 - _ease(f, catch, end)), race) @ left_rel
        reach("l", want_l.translation, pole["l"], want_l)
        # fingers: closed as the game's aim closes them once a hand holds the rifle
        keep = capture()
        for side, f0 in (("r", grab), ("l", catch)):
            kf = _ease(f, f0 - 3, f0)
            if kf > 0:
                names = [n for n in keep if n.endswith("_" + side) and n.startswith(_FINGERS)]
                keep.update(blend({n: keep[n] for n in names}, {n: aim[n] for n in names}, kf))
        apply(keep)
        poses[f] = capture()
        rifles[f] = rifle.copy()
    spec = dict(start=start, grab=grab, catch=catch, regrip=regrip, end=end, along=along, roll=roll, left_roll=phi_c)
    return poses, rifles, spec


def mirrored_carry(lean=25.0, fore_grip_x=-0.08, race=0, roll=0.0, back=0.0):
    """A carry for the captured draw, relative to spine_05's world matrix (carry world = world("spine_05") @ it):
    the game's carry mirrored across the spine -- the muzzle up behind the right shoulder, leaning `lean` degrees to
    the right, the stock across the back toward the left hip -- the same distance off the back and the same face
    toward it as the game's, then turned `roll` degrees about the barrel and moved `back` metres further off the
    back, the rifle not being symmetric. The actor in the clip reaches over the right shoulder for a barrel that is there; on the
    game's carry, muzzle behind the head and stock at the right hip, the stock end trailing below the hand went 13 cm
    into the back and shoulders through the lift."""
    keep = capture()
    rif = bpy.data.objects["LaserRifle"]
    was = rif.matrix_world.copy()
    set_pose("idle", race)
    now = place_rifle("back", race)
    p0, d = barrel_line(race)
    fg = now @ p0
    bd = (now.to_3x3() @ d).normalized()
    want = Vector((-math.sin(math.radians(lean)), bd.y, math.cos(math.radians(lean)))).normalized()
    # the sight faces as the game's does, mirrored: a reflection itself would make a left-handed rifle, so the rifle
    # is built from its barrel and its sight instead
    r3 = now.to_3x3().normalized()
    sight = r3 @ Vector((0, 0, 1))
    sight = Vector((-sight.x, sight.y, sight.z))
    dl = d.normalized()
    zl = (Vector((0, 0, 1)) - Vector((0, 0, 1)).dot(dl) * dl).normalized()
    zw = (sight - sight.dot(want) * want).normalized()
    local = Matrix((dl, zl.cross(dl), zl)).transposed()
    worldm = Matrix((want, zw.cross(want), zw)).transposed()
    mir = Matrix.Rotation(math.radians(roll), 3, want) @ worldm @ local.inverted()
    sc = now.to_scale()
    m = mir.to_4x4() @ Matrix.Diagonal((sc.x, sc.y, sc.z, 1.0))
    target_fg = Vector((fore_grip_x, fg.y + back, fg.z))     # `back` metres further off the back
    m.translation = target_fg - (m.to_3x3() @ p0)
    rel = world("spine_05").inverted() @ m
    apply(keep)
    rif.matrix_world = was
    bpy.context.view_layer.update()
    return rel


def _rifle_turned(barrel, sight, race=0):
    """A rifle rotation (3x3, world) with its barrel along `barrel` and its sight toward `sight` as far as the barrel
    allows."""
    p0, d = barrel_line(race)
    dl = d.normalized()
    zl = (Vector((0, 0, 1)) - Vector((0, 0, 1)).dot(dl) * dl).normalized()
    x = Vector(barrel).normalized()
    z = (Vector(sight) - Vector(sight).dot(x) * x).normalized()
    return Matrix((x, z.cross(x), z)).transposed() @ Matrix((dl, zl.cross(dl), zl)).transposed().inverted()


# The rifle's own turn through the draw, keyed as an animator keys a prop when the capture was shot without one: the
# actor's empty hand turned however it liked, and the rifle locked to it lay flat above the head like a barbell and
# came to the catch pointing across the body. Frames are the clip's; None is the carry's own turn at the grab.
MOCAP_RIFLE_KEYS = {31: None, 52: None,
                    64: ((0.10, -0.80, 0.60), (0.0, 0.6, 0.8)),     # tipped over the right shoulder, muzzle up ahead
                    76: ((0.30, -0.95, -0.05), (0.0, 0.0, 1.0))}    # level in front, a little left, sight up


def build_mocap_draw2(R, start=13, grab=31, catch=76, regrip=85, end=95, along=0.15, roll=240, race=0, carry=None,
                      keys=None, settle=58):
    """As build_mocap_draw, but the rifle is keyed (MOCAP_RIFLE_KEYS) and the hand follows it, rather than the rifle
    following the actor's hand: from the grab the fist travels the actor's path (the reach-back that puts it on the
    barrel fading out by `settle`), the rifle turns through its keys about where the fist holds it, and the right
    hand is turned to hold it there. The rest -- left hand on at the catch, the right sliding to the grip, the ease
    into the aim -- is build_mocap_draw's."""
    keys = MOCAP_RIFLE_KEYS if keys is None else keys
    G = barrel_grip(along, roll, race)
    F = in_hand(race)
    _, left_rel = hands_on_rifle(race)
    rif = bpy.data.objects["LaserRifle"]
    p0, d = barrel_line(race)

    def on_back():
        if carry is None:
            return place_rifle("back", race)
        m = world("spine_05") @ carry
        rif.matrix_world = m
        bpy.context.view_layer.update()
        return m

    set_pose("aim", race)
    aim = capture()
    aim_rifle = place_rifle("hand", race)
    aim_elbow = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
    sc = aim_rifle.to_scale()
    held_at = p0 + d.normalized() * along / sc.x               # rifle-local, where the fist closes

    apply(R[grab])
    back_g = on_back()
    delta = world("hand_r").inverted() @ (back_g @ G.inverted())
    turns = {f: (back_g.to_3x3().normalized() if v is None else _rifle_turned(v[0], v[1], race)).to_quaternion()
             for f, v in keys.items()}
    kf = sorted(turns)

    def turn_at(f):
        if f <= kf[0]:
            return turns[kf[0]]
        for a, b in zip(kf, kf[1:]):
            if a <= f <= b:
                return turns[a].slerp(turns[b], _smooth((f - a) / float(b - a)))
        return turns[kf[-1]]

    def rifle_with(q, at):
        m = q.to_matrix().to_4x4() @ Matrix.Diagonal((sc.x, sc.y, sc.z, 1.0))
        m.translation = at - m.to_3x3() @ held_at
        return m

    hold_b, hold_f = G.inverted(), F.inverted()
    off = hold_f.translation - hold_f.translation.dot(Vector((1, 0, 0))) * Vector((1, 0, 0))
    off = off.normalized() * (0.06 / sc.x)

    poses, rifles = {}, {}
    rifle_c = None
    for f in range(start, end + 1):
        w = _ease(f, regrip, end)
        src = R[min(f, max(R))]
        apply(blend(src, aim, w) if w > 0 else src)
        pole = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
        pole = {s: pole[s].lerp(aim_elbow[s], w) for s in "rl"}
        hm, hl = world("hand_r"), world("hand_l")
        if f <= grab:
            rifle = on_back()
            want_r = _rigid(hm, hm @ delta, _ease(f, start, grab))
        elif f <= catch:
            # the fist: the actor's, plus the reach back onto the barrel, that fading out by `settle`
            k = _ease(f, grab, settle)
            fist_at = (hm @ delta @ G @ Matrix.Translation(held_at)).translation.lerp(
                (hm @ G @ Matrix.Translation(held_at)).translation, k)
            rifle = rifle_with(turn_at(f), fist_at)
            want_r = rifle @ G.inverted()
            rifle_c = rifle
        else:
            rifle = _rigid(rifle_c, aim_rifle, _ease(f, catch, end))
            t = _ease(f, catch, regrip)
            h = _rigid(hold_b, hold_f, t)
            h.translation = h.translation + off * math.sin(math.pi * t)
            want_r = rifle @ h
        reach("r", want_r.translation, pole["r"], want_r)
        if f <= catch:
            k = _ease(f, catch - 9, catch)
            want_l = _rigid(hl, rifle @ left_rel, k) if k > 0 else hl
        else:
            want_l = rifle @ left_rel
        reach("l", want_l.translation, pole["l"], want_l)
        keep = capture()
        for side, f0 in (("r", grab), ("l", catch)):
            kk = _ease(f, f0 - 3, f0)
            if kk > 0:
                names = [n for n in keep if n.endswith("_" + side) and n.startswith(_FINGERS)]
                keep.update(blend({n: keep[n] for n in names}, {n: aim[n] for n in names}, kk))
        apply(keep)
        poses[f] = capture()
        rifles[f] = rifle.copy()
    spec = dict(start=start, grab=grab, catch=catch, regrip=regrip, end=end, along=along, roll=roll, settle=settle,
                keys={k: v for k, v in keys.items()})
    return poses, rifles, spec


# The pull, keyed (Joe's choice, 16 December: the actor's reach, then a quick pull of the animator's): where the fist
# holds the barrel, and the rifle's turn (barrel, sight), frames after the grab. The rifle comes up out of the carry,
# tips forward over the right shoulder, and goes into the aim; None for the turn keeps the carry's.
QUICK_PULL = {0: None,
              4: ((-0.06, 0.12, 0.20), None),                               # lifted out of the carry, a little out
              7: ((-0.24, -0.16, 1.62), ((0.05, -0.75, 0.65), (0.0, 0.65, 0.75))),  # tipped over the shoulder
              }


def _easiest_roll(side, hand_for, pole, prev, step=15, race=0, prev_pole=None, pole_step=None, keep_pole=0.4,
                  roll_band=True):
    """Puts the arm on hand_for(phi) -- a hand round a bar it holds, phi degrees about the bar -- at whichever phi
    strains the arm least, kept near `prev` so the hand does not spin about the bar from frame to frame. With
    `pole_step`, the elbow is searched round its circle too (kept near `prev_pole`) instead of placed toward `pole`:
    a hand can be rolled any way round a bar and still have its forearm folded back on it 170 degrees if the elbow
    is on the wrong side. Returns (phi, pole)."""
    pose = capture()
    best = None
    for phi in range(-180, 180, step):
        apply(pose)
        h = hand_for(phi)
        if pole_step:
            s_ = head("upperarm_" + side)
            u_ = (h.translation - s_).normalized()
            a_ = u_.orthogonal().normalized()
            poles = [math.cos(math.radians(k)) * a_ + math.sin(math.radians(k)) * u_.cross(a_)
                     for k in range(0, 360, pole_step)]
        else:
            poles = [pole]
        for pl in poles:
            apply(pose)
            reach(side, h.translation, pl, h)
            m = arm_strain(side)
            c = strain_cost(m) if side == "r" else left_strain_cost(m)
            if not roll_band:
                # the band was read off arms hanging and held level; an arm raised over the head measures far
                # outside it (the actor's own reach: -146), and scored against it the elbow jumped 150 degrees
                c -= 3 * m["roll_over"]
            if prev is not None:
                c += 0.6 * abs((phi - prev + 180) % 360 - 180)
            if pole_step and prev_pole is not None:
                pp = prev_pole - prev_pole.dot(u_) * u_
                if pp.length > 1e-6:
                    c += keep_pole * math.degrees(pl.angle(pp))
            if best is None or c < best[0]:
                best = (c, phi, pl)
    apply(pose)
    h = hand_for(best[1])
    reach(side, h.translation, best[2], h)
    return best[1], best[2]


def build_quick_draw(R, start=13, grab=31, pull=11, along=0.10, roll=75, race=0, keys=None, catch_at=7,
                     keep_pole=(0.4, 0.4)):
    """The draw on the captured reach and a keyed pull, about a second: the actor's own motion from `start` to the
    grab, the right hand eased onto the barrel where the game's rifle hangs (barrel_grip); then over `pull` frames
    the rifle drawn up out of the carry, tipped forward over the right shoulder and taken into the game's aim, the
    body easing from the actor's pose into the aim with it. The left hand comes up onto the fore-grip by `catch_at`
    frames after the grab, and the right slides from the barrel to the pistol grip after that.
    keys: {frames after the grab: (fist offset or position, turn)} -- the first non-None key after 0 gives the fist's
    lift relative to where it grabbed; later ones give the fist in the world. Returns (poses, rifles, spec) as
    build_mocap_draw; the rifle changes bones at the grab (-> hand_r), at the catch (-> hand_l) and at the end
    (-> hand_r, exactly InHand)."""
    keys = QUICK_PULL if keys is None else keys
    G = barrel_grip(along, roll, race)
    F = in_hand(race)
    _, left_rel = hands_on_rifle(race)
    rif = bpy.data.objects["LaserRifle"]
    p0, d = barrel_line(race)
    set_pose("aim", race)
    aim = capture()
    aim_rifle = place_rifle("hand", race)
    aim_elbow = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
    sc = aim_rifle.to_scale()
    held_at = p0 + d.normalized() * along / sc.x

    apply(R[grab])
    back_g = place_rifle("back", race)
    delta = world("hand_r").inverted() @ (back_g @ G.inverted())
    fist_g = back_g @ held_at
    end = grab + pull

    # the rifle's keyed path: fist positions and turns, then the aim
    pts, turns = {}, {}
    for k, v in sorted(keys.items()):
        if v is None:
            pts[k], turns[k] = fist_g, back_g.to_3x3().normalized().to_quaternion()
            continue
        at, tn = v
        at = Vector(at)
        pts[k] = fist_g + at if k == min(x for x in keys if x > 0) else at
        turns[k] = turns[max(x for x in turns)] if tn is None else _rifle_turned(tn[0], tn[1], race).to_quaternion()
    pts[pull] = aim_rifle @ held_at
    turns[pull] = aim_rifle.to_3x3().normalized().to_quaternion()
    kf = sorted(pts)

    def rifle_at_frame(t):
        # the fist along a smooth curve through the keys; the turn eased key to key
        s = 0.0
        for a, b in zip(kf, kf[1:]):
            if a <= t <= b:
                s = kf.index(a) + (t - a) / float(b - a)
                u = _smooth((t - a) / float(b - a))
                q = turns[a].slerp(turns[b], u)
                break
        else:
            s, q = len(kf) - 1, turns[kf[-1]]
        at = _catmull([pts[k] for k in kf], s)
        m = q.to_matrix().to_4x4() @ Matrix.Diagonal((sc.x, sc.y, sc.z, 1.0))
        m.translation = at - m.to_3x3() @ held_at
        return m

    hold_b, hold_f = G.inverted(), F.inverted()
    off = hold_f.translation - hold_f.translation.dot(Vector((1, 0, 0))) * Vector((1, 0, 0))
    off = off.normalized() * (0.05 / sc.x)
    catch = grab + catch_at

    poses, rifles = {}, {}
    phi_r, phi_l = 0, None                  # the fist closed at roll 0 at the grab
    pole_r = pole_l = None
    for f in range(start, end + 1):
        w = _ease(f, grab, end)
        src = R[min(f, grab)]
        apply(blend(src, aim, w) if w > 0 else src)
        pole = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
        pole = {s: pole[s].lerp(aim_elbow[s], w) for s in "rl"}
        if f <= grab:
            apply(R[f])
            pole = {s: head("lowerarm_" + s) - head("upperarm_" + s) for s in "rl"}
            hm = world("hand_r")
            rifle = place_rifle("back", race)
            want_r = _rigid(hm, hm @ delta, _ease(f, start, grab))
        else:
            rifle = rifle_at_frame(f - grab)
        hl = world("hand_l")
        if f <= grab:
            reach("r", want_r.translation, pole["r"], want_r)
            reach("l", hl.translation, pole["l"], hl)
            pole_r, pole_l = pole["r"], pole["l"]
        else:
            # each hand at the roll round what it holds that strains its arm least (the fist round the barrel, the
            # left hand round the fore-grip), coming back to the game's own hold by the end
            t = _ease(f, catch, end)
            fade = 1.0 - _ease(f, catch, end)

            def right_for(phi):
                h = _rigid(hold_b, hold_f, t)
                h.translation = h.translation + off * math.sin(math.pi * t)
                return rifle @ _about_barrel(phi * fade, race) @ h
            phi_r, pole_r = _easiest_roll("r", right_for, pole["r"], phi_r, race=race, prev_pole=pole_r,
                                          pole_step=30, step=30, keep_pole=keep_pole[0], roll_band=False)
            k = _ease(f, grab + 1, catch)

            def left_for(phi):
                return _rigid(hl, rifle @ _about_barrel(phi * fade, race) @ left_rel, k)
            phi_l, pole_l = _easiest_roll("l", left_for, pole["l"], phi_l, race=race, prev_pole=pole_l,
                                          pole_step=30, step=30, keep_pole=keep_pole[1])
        keep = capture()
        for side, f0 in (("r", grab), ("l", catch)):
            kk = _ease(f, f0 - 3, f0)
            if kk > 0:
                names = [n for n in keep if n.endswith("_" + side) and n.startswith(_FINGERS)]
                keep.update(blend({n: keep[n] for n in names}, {n: aim[n] for n in names}, kk))
        apply(keep)
        poses[f] = capture()
        rifles[f] = rifle.copy()
    # both arms end in the game's own aim pose, or they pop when the clip hands back to it: the elbows, chosen frame
    # by frame, otherwise end 13-23 cm round from where the aim has them
    arms = ("clavicle_r",) + _RIGHT_ARM + ("clavicle_l",) + _LEFT_ARM
    for f in range(end - 3, end + 1):
        k = _smooth((f - (end - 3)) / 3.0)
        poses[f] = {**poses[f], **blend({n: poses[f][n] for n in arms}, {n: aim[n] for n in arms}, k)}
    spec = dict(start=start, grab=grab, catch=catch, end=end, along=along, roll=roll, keys=dict(keys))
    return poses, rifles, spec


def arm_raised(side="r"):
    """How far the upper arm is raised from hanging straight down, degrees."""
    up = (head("lowerarm_" + side) - head("upperarm_" + side)).normalized()
    return math.degrees(up.angle(Vector((0, 0, -1))))


def shrug(side, idle_clavicle, share=1.0 / 3.0, start=30.0):
    """The collarbone carries its share of a raised arm, as a shoulder does: past `start` degrees of raise, a third of
    the rest comes from the shoulder blade riding up and round (this skeleton has no shoulder blade, so the clavicle
    takes it). Turned toward the arm about the clavicle's root, as far as the actor's own collarbone has not
    already gone, then the arm put back on the same hand. Without it Joe saw the shoulder "twists it up to a fine
    point": the arm raised 150 degrees with the collarbone 15, the upper arm turned 163-180 degrees against it, and
    the skin wrung thin where they meet (16 December). Returns the degrees added."""
    raised = arm_raised(side)
    want = max(0.0, raised - start) * share
    cl = (head("upperarm_" + side) - head("clavicle_" + side)).normalized()
    already = math.degrees(cl.angle(idle_clavicle))
    add = want - already
    if add <= 0.5:
        return 0.0
    hand = world("hand_" + side)
    elbow = head("lowerarm_" + side) - head("upperarm_" + side)
    arm_dir = (head("lowerarm_" + side) - head("upperarm_" + side)).normalized()
    axis = cl.cross(arm_dir)
    if axis.length < 1e-6:
        return 0.0
    turn("clavicle_" + side, axis.normalized(), add)
    reach(side, hand.translation, elbow, hand)
    return add


def with_shoulders(poses, rifles=None, sides="rl", race=0, fade=None, **kw):
    """Every frame given its shoulders' share of a raised arm (shrug, roll_collarbone); the hands stay where they
    were. `fade` = (f0, f1) eases back to the pose as given between them: the game's aim raises the left arm past 90
    degrees to the fore-grip, and without it the clip's last frame was 56 degrees off the aim."""
    set_pose("idle", race)
    idle_cl = {s: (head("upperarm_" + s) - head("clavicle_" + s)).normalized() for s in "rl"}
    out, added = {}, {}
    for f, p in poses.items():
        apply(p)
        added[f] = {s: (round(shrug(s, idle_cl[s], **kw), 1), round(roll_collarbone(s), 1)) for s in sides}
        out[f] = capture()
        if fade is not None:
            k = _ease(f, fade[0], fade[1])
            if k > 0:
                out[f] = blend(out[f], p, k)
    return out, added


def untwist_shoulder(side, share=0.5):
    """Sets upperarm_twist_01 against the upper arm's roll by `share` (the game's idle uses 0.80): the
    skin at the shoulder joint is weighted about half to the clavicle and half to this twist bone, barely to the upper
    arm itself, so left at rest relative to the upper arm it carried the arm's whole roll at the shoulder -- 146-170
    degrees overhead -- and wrung it to the "fine point" Joe saw (16 December). But the bone sits half way down the
    upper arm, so whatever it takes back is wrung into the middle of the arm instead: at 0.80 the shoulder came back to
    0.76 of its thickness and the mid upper arm fell from 0.96 to 0.41 -- the pinch Joe saw next. Half and half
    splits it evenly; with roll_collarbone taking the rest it holds. Returns the degrees set."""
    up, tw = "upperarm_" + side, "upperarm_twist_01_" + side
    roll = elbow_state(side)[3]
    set_world(tw, world(up) @ _rest_rel(tw, up) @ Matrix.Rotation(math.radians(-share * roll), 4, "X"))
    return -share * roll


def with_twist(poses, fade=None, share=0.5, sides="rl"):
    """Every frame's upper-arm twist bones set by untwist_shoulder; `fade` = (f0, f1) eases the rule out to the pose's
    own twist bone between them (the game's aim leaves it at rest, and the clip must end on the aim exactly)."""
    out = {}
    for f, p in poses.items():
        apply(p)
        own = capture()
        for s in sides:
            untwist_shoulder(s, share)
        new = capture()
        if fade is not None:
            k = _ease(f, fade[0], fade[1])
            if k > 0:
                names = ["upperarm_twist_01_" + s for s in sides]
                new.update(blend({n: new[n] for n in names}, {n: own[n] for n in names}, k))
        out[f] = new
    return out


def quick_draw(R, race=0, start=13):
    """The draw as shown to Joe (16 December): build_quick_draw on the capture with the keys he saw, then the
    shoulders made to move as shoulders do -- the collarbone taking its share of a raised arm (with_shoulders) and the
    upper-arm twist bone set against the arm's roll as the game's idle sets it (with_twist), eased out over the last
    three frames so the clip still ends on the game's aim exactly. Returns (poses, rifles, spec)."""
    keys = {0: None, 4: ((-0.06, 0.12, 0.20), None),
            7: ((-0.24, -0.16, 1.62), ((0.05, -0.75, 0.65), (0.0, 0.65, 0.75))),
            10: ((-0.12, -0.38, 1.32), ((0.25, -0.96, 0.10), (0.0, 0.0, 1.0)))}
    poses, rifles, spec = build_quick_draw(R, start=start, pull=13, keys=keys, catch_at=10, keep_pole=(0.4, 0.4),
                                           race=race)
    end = spec["end"]
    poses, _ = with_shoulders(poses, race=race, fade=(end - 3, end))
    poses = with_twist(poses, fade=(end - 3, end), share=0.5)
    return poses, rifles, dict(spec, shoulders=True, twist_share=0.5)


# Skin measurement (16 December). Joe, after the twist-bone fix: "the arm is still twisted unnaturally during the
# sequence, it gets pinched up in a small area". A render shows one frame from one side; this reads the skinned mesh
# itself, every frame.

_ARM_BANDS = (("shoulder", "upperarm", "lowerarm", -0.05, 0.10), ("upper arm 1/4", "upperarm", "lowerarm", 0.15, 0.35),
              ("upper arm 1/2", "upperarm", "lowerarm", 0.40, 0.60), ("upper arm 3/4", "upperarm", "lowerarm", 0.65, 0.85),
              ("elbow", "lowerarm", "hand", -0.08, 0.08), ("forearm 1/4", "lowerarm", "hand", 0.15, 0.35),
              ("forearm 1/2", "lowerarm", "hand", 0.40, 0.60), ("forearm 3/4", "lowerarm", "hand", 0.65, 0.85),
              ("wrist", "lowerarm", "hand", 0.90, 1.02))


def arm_bands(side="r", race=0):
    """The skin's rings along an arm, picked at rest: {name: (vertex indices, bone, child, rest radius m)}."""
    body = bpy.data.objects["HumanoidMale"]
    arm = _arm()
    mw = body.matrix_world
    out = {}
    for name, b, c, t0, t1 in _ARM_BANDS:
        a = arm.matrix_world @ arm.data.bones[b + "_" + side].head_local
        e = arm.matrix_world @ arm.data.bones[c + "_" + side].head_local
        ax = e - a
        L = ax.length
        ax = ax / L
        idx, radii = [], []
        for v in body.data.vertices:
            p = mw @ v.co
            t = (p - a).dot(ax) / L
            rv = (p - a) - (p - a).dot(ax) * ax
            # near the arm's own line only, and on this side of the body
            if t0 <= t <= t1 and rv.length < 0.07 and (p.x - a.x) * (1 if side == "l" else -1) > -0.04:
                idx.append(v.index)
                radii.append(rv.length)
        out[name] = (idx, b + "_" + side, c + "_" + side, sum(radii) / max(1, len(radii)))
    return out


def skin_rings(bands):
    """Each band's mean distance from its bone line in the posed mesh, over the same at rest (1 = as at rest; a
    pinch is well under 1)."""
    dg = bpy.context.evaluated_depsgraph_get()
    body = bpy.data.objects["HumanoidMale"]
    ev = body.evaluated_get(dg)
    me = ev.to_mesh()
    mw = body.matrix_world
    out = {}
    try:
        for name, (idx, b, c, r0) in bands.items():
            a, e = head(b), head(c)
            ax = (e - a).normalized()
            rs = []
            for i in idx:
                p = mw @ me.vertices[i].co
                rv = (p - a) - (p - a).dot(ax) * ax
                rs.append(rv.length)
            out[name] = round(sum(rs) / max(1, len(rs)) / r0, 2)
    finally:
        ev.to_mesh_clear()
    return out


def roll_collarbone(side, most=45.0, start=90.0, full=150.0):
    """The collarbone turned back about its own length as the arm goes overhead, as it does (it rolls back some 30-50
    degrees late in a full raise): none below `start` degrees of raise, `most` from `full` up, the arm put back on
    the same hand. It takes the roll the upper arm otherwise carries alone: at the grab the upper arm rolled -168
    degrees against the collarbone and one twist bone cannot spread that without wringing the skin; turned 45, the
    roll is -114 and every ring of the upper arm keeps 0.81 of its thickness or more. 60 and 75 measured thicker still
    but pulled the skin between chest and arm out into a fin (16 December). Returns degrees turned."""
    k = min(1.0, max(0.0, (arm_raised(side) - start) / (full - start)))
    c = most * _smooth(k)
    if c < 0.5:
        return 0.0
    hand = world("hand_" + side)
    elbow = head("lowerarm_" + side) - head("upperarm_" + side)
    ax = (head("upperarm_" + side) - head("clavicle_" + side)).normalized()
    turn("clavicle_" + side, ax, c if side == "r" else -c)
    reach(side, hand.translation, elbow, hand)
    return c


def quick_holster(R, draw=None, release_from=175, lower_to=202, let_go=5, settle=4, race=0):
    """The holster, matching the draw Joe accepted (16 December): the draw's keyed pull played backward -- the right
    hand sliding from the pistol grip up to the barrel, the left letting go, the rifle back over the right shoulder
    and down into the carry -- then the capture's own put-back from `release_from` (the actor's hand behind the head,
    after putting the rifle away) to `lower_to` (the arm down again): the hand eased off the barrel onto that over
    `let_go` frames, the body into the game's idle exactly over the last `settle`. The shoulders are given their share
    of the raised arm as in the draw (with_shoulders, with_twist). Returns (poses, rifles, spec) with frames from 0;
    rifles holds only the frames the rifle is in the hands -- after them it hangs on the back (spine_05)."""
    if draw is None:
        draw = quick_draw(R, race)
    dposes, drifles, dspec = draw
    grab, end = dspec["grab"], dspec["end"]
    poses, rifles = {}, {}
    n = 0
    for f in range(end, grab - 1, -1):                  # the pull, backward
        poses[n] = dposes[f]
        if f in drifles and f > grab:
            rifles[n] = drifles[f]
        n += 1
    put_away = n - 1                                    # the rifle is on the back from here
    held = dposes[grab]
    lowering = {j: R[f] for j, f in enumerate(range(release_from, lower_to + 1))}
    m = len(lowering) - 1
    lowering, _ = with_shoulders(lowering, race=race)
    lowering = with_twist(lowering, fade=(m - settle, m))
    set_pose("idle", race)
    idle = capture()
    for j in range(1, m + 1):
        p = blend(held, lowering[j], _ease(j, 0, let_go))
        k = _ease(j, m - settle, m)
        poses[n] = blend(p, idle, k) if k > 0 else p
        n += 1
    spec = dict(put_away=put_away, frames=n, release_from=release_from, lower_to=lower_to, let_go=let_go,
                from_draw={k: v for k, v in dspec.items() if k != "keys"})
    return poses, rifles, spec


# --- The weapon bone (224) ---------------------------------------------------------------------------------------------
# From the grab to the end the rifle is fixed to neither hand, so it is carried on ik_hand_gun, as Epic's clips carry a
# weapon: the bone is keyed every frame where the rifle is, and the game hangs the rifle on it with the same transform
# it uses in hand_r (rifle_in_hand). The bodies gained the bone on 16 December (rig_character.py's arp_ue_ik).

GUN = "ik_hand_gun"


def gun_for(rifle_world, race=0):
    """ik_hand_gun's Unreal component-space transform that hangs the rifle at `rifle_world` (Blender) as the game hangs
    it in the hand."""
    d = load(race)
    return to_ue(rifle_world) @ ue(d["rifle_in_hand"]).inverted()


def set_gun(gun_ue, race=0):
    d = load(race)
    arm = _arm()
    pb = arm.pose.bones[GUN]
    rest_world = arm.matrix_world @ pb.bone.matrix_local
    world = to_blender(gun_ue @ ue(d["reference"][GUN]).inverted()) @ rest_world
    pb.matrix = arm.matrix_world.inverted() @ world
    bpy.context.view_layer.update()


def with_gun(poses, rifles, race=0):
    """Every frame with ik_hand_gun where the rifle is: rifles[f] while in the hands, on the back (spine_05) otherwise.
    Returns (poses, worst cm and degrees between the rifle as placed and as hung on the bone)."""
    out, worst = {}, (0.0, 0.0)
    for f in sorted(poses):
        show_handoff(poses, rifles, f, race)
        rifle = bpy.data.objects["LaserRifle"].matrix_world.copy()
        set_gun(gun_for(rifle, race), race)
        out[f] = capture()
        hung = to_blender(bone_ue(GUN, race) @ ue(load(race)["rifle_in_hand"]))
        worst = (max(worst[0], (hung.translation - rifle.translation).length * 100),
                 max(worst[1], _turn(hung.to_quaternion(), rifle.to_quaternion())))
    return out, worst


CLIP_DIR = PROJECT + "RawContent/Characters/HumanoidMale/"


def key_clip(poses, name):
    """An action on the body with every bone keyed from `poses` ({frame: pose}), renumbered from 1. Returns it."""
    arm = _arm()
    if arm.animation_data is None:
        arm.animation_data_create()
    old = bpy.data.actions.get(name)
    if old is not None:
        bpy.data.actions.remove(old)
    act = bpy.data.actions.new(name)
    arm.animation_data.action = act
    for pb in arm.pose.bones:
        pb.rotation_mode = "QUATERNION"
    for i, f in enumerate(sorted(poses)):
        apply(poses[f])
        for pb in arm.pose.bones:
            for path in ("location", "rotation_quaternion", "scale"):
                pb.keyframe_insert(path, frame=i + 1, group=pb.name)
    return act


def export_clip(poses, name, path=None, scale_options="FBX_SCALE_ALL"):
    """The body's armature and the clip alone, for SpaceMMOImportClips: the armature exported as `root` (the clip's root
    track), every bone including the unskinned ik_* ones, every frame keyed. Returns the path."""
    path = path or CLIP_DIR + "HumanoidMale_%s.fbx" % name
    arm = _arm()
    act = key_clip(poses, name)
    scn = bpy.context.window_manager.windows[0].scene
    scn.frame_start, scn.frame_end = 1, len(poses)
    scn.render.fps, scn.render.fps_base = 30, 1.0
    arm.name = "root"
    try:
        with _context():
            for o in bpy.context.view_layer.objects:
                o.select_set(o is arm)
            bpy.context.view_layer.objects.active = arm
            bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={"ARMATURE"},
                                     use_armature_deform_only=False, add_leaf_bones=False, bake_anim=True,
                                     bake_anim_use_all_bones=True, bake_anim_use_nla_strips=False,
                                     bake_anim_use_all_actions=False, bake_anim_force_startend_keying=True,
                                     bake_anim_step=1.0, bake_anim_simplify_factor=0.0, apply_unit_scale=True,
                                     global_scale=1.0, apply_scale_options=scale_options, axis_forward="-Z",
                                     axis_up="Y", primary_bone_axis="Y", secondary_bone_axis="X")
    finally:
        arm.name = "Body"
        arm.animation_data.action = None
    return path
