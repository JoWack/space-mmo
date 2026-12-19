# Planned work

The backlog. This file is the authority on what is planned and what is known about it — not the
assistant's in-session task list, which is scratch and does not survive a cleared context. It was
written after exactly that happened: a terrain investigation spanning eight commits and several
playtests came back as "there should be tasks recorded, I believe the terrain work is #84", and
there was nothing to recover.

**Identifiers are permanent and never reused.** Numbers below 87 come from the list that was lost;
where a task has been reconstructed from commits and code rather than recovered, it says so, because
a plausible reconstruction presented as the original is worse than an admitted gap.

Status is one of **pending**, **in progress**, **blocked** (say on what), or **done** (say which
commit closed it, and move it to the bottom).

Milestones live in `README.md` under Roadmap. **M5 — an interface — and M7 — a world worth being in
— are the ones being worked, as of 31 August.** Tasks 91 to 95 are derived from M3's sentence rather
than recovered from any list; M3 closed and this line went on naming it as current for a fortnight,
which is the same drift the README records four times and is worth correcting here the moment it is
noticed rather than at the next reconciliation. Where a task asserts something is missing, it says
whether that was verified in code or inferred from the design bible, because the two are not the
same and only one of them is safe to act on without looking.

---

## 84 — Find why the terrain patch does not draw

**WORKAROUND TAKEN, MECHANISM UNKNOWN.** `SpaceMMO.PatchFlipWinding` now defaults to 1, so the patch
draws. Nobody knows why it has to. The switch is deliberately left in the planet actor rather than
folded into `FPlanetPatch::Build`, because the generator's output is geometrically correct and the
tests that assert so are correct — inverting them to match what renders would convert a known unknown
into a falsehood the next reader has to unpick. Set it to 0 to restore the fault.

This was a deliberate decision to stop, not a conclusion. The mesher is 263 lines against a height
function of 298 that the server, deposits, stations and both pawns depend on (ADR-0002), so the
throwaway part of this is small and the cost of continuing was mostly playtests.

Everything below is the record of what has been eliminated, written as it was found on 10 August.
Read it as a log rather than as current state: the eliminations hold, but the "next thing to do"
notes inside it were all subsequently done, and their outcomes appear further down.

**The patch reaches the renderer.** Every build after the first reports `has proxy 1`, `registered 1`,
`visible 1`, `actor hidden 0`, `render in main pass 1`, a real material, 32768 triangles, unit scale,
and a camera inside its bounds — so it cannot be frustum-culled. Bounds are geometrically correct
and were checked rather than assumed: a 4° patch on a 20 km planet is ~2.8 km across, and the
reported half-extents (~140,000 cm, diagonal ~205,000 cm) match; the 27.2° patch at startup gives
9.2 km half-extents with a 2 km radial depth, which is the right shape for a cap. `has proxy 0`
appears only on frame 1, before the component has ever rendered.

So everything upstream of drawing is now ruled out, and "the patch does not draw" — reached back when
it was a separate actor — cannot be restated as a fact about geometry reaching the scene.

**With `SpaceMMO.HideGlobeUnderPatch 1` the ground goes pitch black** rather than showing sky or
space through it, while the patch continues to report a proxy and a containing bounds. Wireframe over
the same view showed only a handful of large, sparse quads rather than a dense mesh, which is not yet
explained — though note the horizon on this planet is ~253 m at eye height, so only about a dozen
22 m cells lie between the viewer and it, and "sparse" may be correct rather than wrong.

**Unlit (`ShowFlag.Lighting 0`, globe hidden) did not turn the ground white.** The near ground stays
black while a white band sits at the horizon and changes shape as the viewer turns, and the black
region "follows" the viewer. The patch reports `has proxy 1` and a containing bounds throughout. In
unlit rendering the base colour is drawn with no lighting at all, so a surface carrying
BasicShapeMaterial cannot come out black — which means the black under the viewer's feet is either
not that surface, or not a surface at all. This also rules out lighting, exposure and normals as the
cause of the black, since none of them participate in unlit.

Note the earlier wireframe pass did show large quads in the near field, so geometry of some kind is
present there. Wireframe bypasses materials, unlit does not, and the two disagree.

**With the globe restored and still unlit, the ground turns grey/white.** Same spot, same camera,
same material, same unlit pass: the globe shades correctly where the patch is black. So the fault is
in the patch's own path to the renderer.

**The experiment that sent this investigation after the mesh is unsound.** `PatchIntoGlobe`
(`fc3ce0e`) concluded "the patch does not draw inside the globe's own component, so the fault is in
the mesh rather than in the component" — and it ran two commits before `bffb2ff`, which is the commit
that found these switches were silently not rebuilding and that three variants had been reported as
"did not draw" without ever having been built. That conclusion may rest on a run that never happened,
and everything after it — variants 1 to 4, the registration-timing hypothesis — inherited the
redirection from component to mesh.

`bRecipeChanged` now includes `bWantsGlobeComponent`, so the switch works.

**It was re-run, and stayed black** — confirmed by the log printing `in the globe's component` three
times with `has proxy 1` and the camera inside the bounds. So the pivot was sound after all and the
fault is in the mesh, which the completed 2x2 below then confirmed from the other direction.

Below this point the notes are from before the patch drew at all. At the time it had never appeared
on screen and the globe carried the ground at a vertex every 331 m; both are now false.

Known, from playtests and from source:

- It draws as neither its own actor, nor a second component on the planet actor, nor inside the
  globe's own component (`SpaceMMO.PatchIntoGlobe`). The globe — nearly identical code, same
  component type, same height function — always draws.
- Instrumentation once reported it visible, registered, holding ~32k triangles and a real material,
  with the camera inside its bounds, and never on screen.
- **No patch variant other than 0 has ever been built.** Across all twelve surviving logs that
  contain the line — 6 August 21:09 through 10 August, every one of them later than `bffb2ff`,
  which added per-build variant logging — there are 404 builds and every one reads `Patch variant
  0: as built`. There is no line for 1, 2, 3 or 4 anywhere.

  This contradicts `68511bd`, which states "the log confirms all three were actually built this
  time". No surviving log supports it. The machinery is sound — the variant is logged on every
  build, `AppliedPatchVariant` is assigned, and `PatchIntoGlobe` proved on 10 August that
  `bRecipeChanged` does fire — so the variants were simply never run.

  **The elimination of flat terrain, low resolution and radial normals is therefore void.** Those
  three are untested, not ruled out, as is variant 4. This is the third time in this investigation
  that an experiment reported as a result turned out never to have run.
- The mesh is valid by every measure available without a renderer: no rejected triangle, no
  degenerate face, unit normals, `FDynamicMesh3` validity passing.
- **Variant 4 ran on 10 August and changed nothing.** It built (`anchored at the planet's centre`),
  anchored at `(60.000, 0.000, 0.000) km` with its component 22 km out and its bounds landing on the
  viewer, so its vertices sat ~2,000,000 cm from the component origin exactly like the globe's. Still
  black. **Vertex magnitude and anchoring are eliminated**, properly this time.
- **Variant 1 ran and changed nothing.** Flat, anchored at the nominal radius 340 m below the
  viewer, camera inside bounds, still black. **Elevations are eliminated.**
- **Variants 2 and 3 ran on 10 August and changed nothing** (`low resolution`, `radial normals`),
  so triangle count and vertex normals are eliminated. With variants 1 and 4 that is the entire
  variant set, all four confirmed built by log line, none of them making the ground appear.
- **The globe's winding test uses the identical formula to the patch's** — `cross(B-A, C-A)` dotted
  with the centroid's direction from the planet centre — so both meshes are outward-wound by the
  same measure, and a winding difference in the *data* cannot be what separates them.
- **Visibility tracks slope, and this is the strongest clue yet.** At variant 0 a white band sits at
  the horizon where the ground is steep and distant; at variant 1, with the terrain flat, even that
  band disappears and nothing renders at all. A surface visible only where it is steep, and never
  where it faces the viewer, is what backface culling looks like. The winding tests pass against the
  mesh *data* (`SurvivesBeingWide`, at four widths), so if culling is the mechanism the inversion
  happens after that data and before the rasteriser — in the append into `FDynamicMesh3`, the normal
  overlay, or the component's own transform.

Ruled out on 2026-08-10, without spending a playtest:

- **"Updating a dynamic mesh after registration never reaches the renderer."** False.
  `NotifyMeshUpdated()` calls `ResetProxy()`, which calls `MarkRenderStateDirty()`
  (`Engine/Source/Runtime/GeometryFramework/.../DynamicMeshComponent.cpp`). `SpaceMMO.DirtyAfterMeshUpdate`
  was therefore a no-op asking for work the engine had just done, and has been removed. Had it run,
  "still no ground" would have read as evidence about registration timing rather than about nothing.
- **Winding.** `BuildTangentFrame` is right-handed — `B = Up × T` gives `T × B = Up` — and the globe
  uses an identical index pattern. Now pinned by `SpaceMMO.Patch.FacesOutward`.
- **Units.** `ToLocalCentimetres` does multiply by `CentimetresPerKilometre`.

`SpaceMMO.Patch.FlatPatchFacesOutward` (added 10 August) builds the exact variant 1 geometry — zero
elevation, every vertex on a sphere — and asserts that no triangle faces inward and none is
degenerate. It passes, in a 154-test green suite. So the one case that renders *nothing at all* has
provably correct winding and no zero-area faces, which makes backface culling harder to sustain
rather than easier, and rules out a collapsed flat cap.

**PARTLY RESOLVED, 10 August: reversing the patch's winding makes it draw. Why it needs that, when
the globe does not, is unexplained.**

The claim below that "the globe is wound backwards too" was **disproved by playtest**: with lighting
on, the globe alone (State A: `PatchFlipWinding 0`, `HideGlobeUnderPatch 0` — the patch is invisible
unflipped, so only the globe is on screen) and the patch alone (State B: flip 1, hide 1) both show
correctly lit ground. The globe renders correctly with outward winding. One reported difference worth
keeping: State A has some blue/grey under the pawn where State B is uniformly white.

An earlier attempt at this comparison was worthless and should not be repeated —
`HideGlobeUnderPatch` never hides the *patch*, and a flipped patch spans 1.4 km against a ~253 m
horizon, so it covers every ground pixel in both states.

Also ruled out from engine source: transform-driven reversal. `Mesh.ReverseCulling =
IsLocalToWorldDeterminantNegative()` is the only place the dynamic mesh proxy flips culling
(`BaseDynamicMeshSceneProxy.cpp:482`), and both components are pure translations at unit scale — and
`PatchIntoGlobe` ran the patch through the globe's own component anyway.

**Winding survives the append, for both meshes.** `SpaceMMO.Patch.WindingSurvivesTheAppend` builds a
globe and a patch, appends each into an `FDynamicMesh3` exactly as the actor does, reads the winding
back out of the mesh the renderer would see, and measures both against the planet's centre in the
same units so they are directly comparable rather than each checked against its own frame. Result:
**globe 0 of 1452 inward, patch 0 of 512 inward.** So the two meshes have identical handedness all
the way to the component, and winding is *not* what separates them — which leaves the flip working
for a reason nobody has identified.

**The running game builds the same thing, measured 10 August by a headless probe:**
`globe faces inward: 0 of 108300`, `patch faces inward: 0 of 32768` — full runtime resolution, real
viewer direction, real configuration. So the runtime meshes are identically outward-wound and
**winding is eliminated entirely**. Reversing the patch's indices makes it draw for a reason that is
not its winding relative to the planet, and nothing currently explains that.

Worth keeping for future sessions: this measurement cost no playtest. `UnrealEditor-Cmd.exe ... -game
-nullrhi -ShipStartX=38` runs the client headless, builds globe and patch, and logs whatever they
log — `-nullrhi` crashes the *automation* path on UE 5.8 but is fine here, and the arguments arrived
intact for once (check `LogInit: Command Line:` anyway).

`SpaceMMO.GlobeIntoPatch` fills that cell, added 10 August. It hands the globe's mesh to the patch's
component, hides the globe's own so whatever appears is unambiguously from the patch's, stands the
patch's component at the planet's centre (those vertices are centre-relative, and placing it at a
patch anchor would put the planet 20 km away and produce a black screen for the wrong reason), and
suppresses patch building while it is on so the next tick cannot overwrite the geometry being asked
about. Turning it off rebuilds the globe where it belongs and drops the patch state so the patch
builds again rather than leaving a stale globe underfoot for kilometres.

**The 2x2 is complete, and the component is exonerated.** Globe mesh in the globe's component draws;
globe mesh in the patch's component draws (confirmed by playtest, 10 August); patch mesh in the
globe's component is black; patch mesh in its own component is black. Both components render the
globe's geometry and neither renders the patch's, so `PatchIntoGlobe`'s pivot was right: **the fault
is in the patch's mesh.**

Which leaves the sharpest statement of the problem yet, and it is a contradiction:

- The patch's mesh fails in two components that both draw the globe's.
- Its winding measures correct at runtime — 0 of 32768 inward, against the planet's centre.
- Reversing its indices makes it draw.

The only way all three hold is if the patch's triangles face away from the *viewer* while facing away
from the *planet's centre* — which happens if the viewer sits on the inside of the patch surface.
The HUD reports `0.00 km ground` while the patch is built from the same height function, so the
viewer is on the surface to within the precision of that readout, and which side of it is not
something any measurement so far has recorded.

**That candidate is dead, measured 10 August.** The report now logs the signed distance from the
camera to the patch surface directly beneath it — exact rather than sampled, since the patch's centre
vertex sits on the anchor at zero offset along the viewer's own direction. A headless descent gives
seven readings from 1671 m down to 49 m, at touchdown:

    camera is 1671.17 m ABOVE the patch surface beneath it (height function says 1671.17 m).
    camera is  912.30 m ABOVE ... ( 912.30 m).   camera is 504.78 m ABOVE ... (504.78 m).
    camera is  281.35 m ABOVE ... ( 281.35 m).   camera is 157.44 m ABOVE ... (157.44 m).
    camera is   88.30 m ABOVE ... (  88.30 m).   camera is  49.58 m ABOVE ... ( 49.58 m).

**The viewer is above its own ground at every altitude**, so the surface is not being seen from
beneath. The same line also confirms, at every reading, that **the mesh and the height function agree
to the centimetre** — the invariant the terrain model may never violate, unverified since the patch
moved onto the planet actor, and intact.

So the contradiction stands with nothing attached to it:

- The patch's mesh fails in two components that both draw the globe's.
- Its winding measures correct at runtime, 0 of 32768 inward.
- The viewer is above it, and it agrees with the height function exactly.
- Reversing its indices makes it draw.

Every explanation offered so far has been eliminated by measurement.

**The engine's render-buffer conversion is faithful, read 10 August**
(`MeshRenderBufferSet.h:504`, `InitializeBuffersFromOverlays`). Vertices are unshared, three per
triangle, written in the order `Tri[0], Tri[1], Tri[2]`; the index buffer is filled sequentially,
`IndexBuffer[idx] = idx`; no triangle is skipped, reordered or reoriented. **Winding in equals
winding out.** Both meshes take the same single-buffer path — neither has material IDs, so
`InitializeByMaterial` never runs, and `Mesh.ReverseCulling` depends only on the transform
determinant, which is positive for both. The conversion cannot be flipping one mesh and not the
other, so it is eliminated as the asymmetry.

**Two leads came out of that read, both about attributes rather than winding:**

1. Per-vertex normals silently substitute for the overlay. The loop reads
   `TriNormal[j] != InvalidID ? NormalOverlay->GetElement(...) : Mesh->GetVertexNormal(Tri[j])`,
   and neither builder ever sets per-vertex normals — only overlay elements. Any triangle whose
   overlay triple is unset gets whatever `GetVertexNormal` returns, and a zero normal feeds
   `MakePerpVectors` into a degenerate tangent basis. Both builders appear to set the overlay for
   every triangle; that appearance has not been measured.
2. **Neither mesh sets UVs at all.** `EnableAttributes()` creates a UV layer, the converter asks it
   for each triangle, gets `InvalidID`, and writes `(0,0)` to every vertex — a degenerate UV
   triangle, which is what auto-calculated tangents are built from.

**Both leads are dead, measured 10 August.** The builders now log attribute state, and a headless run
gives:

    globe: 55296 verts, 108300 tris, 0 missing a normal triple, 0 with UVs across 1 layer,
           55296 normal elements, per-vertex normals 0, tangent space 0, material ids 0
    patch: 16641 verts,  32768 tris, 0 missing a normal triple, 0 with UVs across 1 layer,
           16641 normal elements, per-vertex normals 0, tangent space 0, material ids 0

Normal elements equal vertex count in both, no triangle is missing a normal triple, so the
`GetVertexNormal` fallback never fires for either. Neither has UVs, tangent space or material IDs, so
both take precisely the same path through the converter.

**The two meshes are now identical in geometry, winding, attributes, component, transform and
conversion path, and one draws.** Every difference anyone has proposed has been measured and found
absent.

**The bisect ran, and the fault is not in `FPlanetPatch::Build`.** `SpaceMMO.GlobeCrop 4` takes the
globe — known-good geometry that draws — deletes every triangle outside a 4° cap around the viewer,
leaving 134 of 108300, and changes nothing whatever about how those vertices were generated. **It
disappears too**, confirmed by playtest on 10 August with the patch switched off.

So this was never about the patch generator. The trigger is something about an **open, patch-sized
cap on a `UDynamicMeshComponent`**, whatever produced its vertices — which also reframes
`PatchFlipWinding` as a workaround for a general phenomenon rather than a patch-specific quirk.

Note what that does *not* fit: the cropped cap keeps exactly the triangles that were visible in the
whole globe, sitting directly under the viewer, and removing everything else should not change what
is on screen. It does. Nothing currently explains that either.

The obvious follow-up, for whoever picks this up: reverse the cropped globe's winding as well. If a
reversed cap draws, the phenomenon is general — any open cap needs the opposite winding to a closed
sphere, and that is a single coherent statement about this engine that could be taken to a repro
outside this project.

So the standing contradiction is: two meshes, identically wound by measurement, through the same
component with the same determinant, and only one needs reversing. One of those statements must be
false, and finding which is the next job — `SpaceMMO.GlobeFlipWinding` was added on
10 August to A/B the globe the same way the patch was. The globe is otherwise built once at
BeginPlay, so Tick watches the value and rebuilds when it changes — without that the switch would
have set a value nothing ever read, which is exactly how the earlier experiments produced results
from runs that never happened. It logs both the change and the winding it built with. Untested. **Do not "fix" this by flipping the patch and
shipping it**; that would bake in a mystery and leave the tests asserting the opposite of what
renders.

Superseded reasoning, kept because it was wrong in an instructive way:

With `SpaceMMO.PatchFlipWinding 1` the ground appears, bright white under unlit. Reversing the index
order changes no position, so this is facing and nothing else. Combined with the tests, it measures
Unreal's convention directly: the patch's `cross(B-A, C-A)` provably points outward, and in that
orientation it is culled — therefore **a front face in Unreal has `cross(B-A, C-A)` pointing away
from the viewer**, and every surface in this project is built the opposite way.

The globe uses the identical index pattern and the identical outward orientation, so it is wound
backwards too. A closed sphere conceals this: with the near surface culled the viewer sees the inside
of the far hemisphere, which still reads as a planet. An open cap has no far side, so it disappears
entirely — and where relief tilts some faces the other way, those show, which is the white band at
the horizon and its disappearance when the terrain is flattened.

This likely also explains the long-running **black ground**: back faces shade against vertex normals
that point away from the viewer, so the surface lights as if lit from beneath. That is the
"blown-out white ore sitting on black ground" observation, and probably the reason the ambient and
exposure values were tuned the way they were.

Still to do: flip the globe as well, restore lighting, and check whether the black ground and the
lighting workarounds go with it. The winding tests should then assert the convention that actually
renders rather than "outward" — with the reasoning written down, because the geometric statement is
correct and the rendering one is its opposite, and that is exactly the sort of thing that gets
"fixed" back the wrong way later.

`SpaceMMO.PatchFlipWinding` was added the same day to test facing directly rather than by inference:
it swaps the second and third index as the mesh is appended, touching no position, forces a rebuild
when changed, and logs `Patch winding: reversed.` so it cannot silently not run. Untested as of
writing — ground appearing under it means the patch is rasterised back to front despite outward-wound
data; ground staying black eliminates facing and sends this to `MeshRenderBufferSetConverter`.

Note the correction: the winding assertion referred to above is `SpaceMMO.Patch.FrameIsRightHanded`,
not `FacesOutward` — the latter was cut as a duplicate of `SurvivesBeingWide`.

## 85 — Lost

No record survived. Left as a gap rather than invented.

## 86 — Let the patch carry the ground once it draws

**Done**, 10 August. `SpaceMMO.HideGlobeUnderPatch` now defaults to 1, confirmed by playtest: the
patch carries the ground and the globe hides beneath it, so the two samplings of one height function
no longer fight over the same space.

Still unexercised, and worth a look next time somebody is in the game anyway: the **release** path,
where the viewer leaves the atmosphere, the patch is dropped and the globe comes back. That code has
never run with a visible patch, so "the globe reappears" has never actually been observed. Reconstructed, not recovered: this is the task most likely to be the one
described as "tied into" the terrain work, but its original content is gone.

`SpaceMMO.HideGlobeUnderPatch` defaults to 0, so the globe draws the ground and the patch refines
nothing. The two are samplings of one height function, so drawing both puts the globe's coarse hills
through the patch's fine ones — only one may ever be visible.

Once the patch draws, default the flag to 1 and confirm the handover in both directions: descending
into the atmosphere (globe hidden) and leaving it (patch released, globe shown). The release path in
`UpdateTerrainPatch` has never been exercised with a visible patch.

## 87 — Instrument the live patch path

**Done**, 10 August. The report fires, confirmed by playtest and by every headless probe since — it
produced the proxy state, the bounds, the camera containment, the inward-facing counts, the attribute
comparison and the signed distance to the surface, which between them carried the whole of 84's
progress that day.

`ASpaceMMOTerrainPatchActor` was never spawned — a leftover from before patch building moved onto
`ASpaceMMOPlanetActor` — and it carried all the useful instrumentation: component triangle count,
material, visibility, registration, `SceneProxy`, bounds, camera distance. The live path logged one
line, which is why recent logs cannot say whether the patch drew.

Done: the instrumentation ported into `ASpaceMMOPlanetActor::ReportPatchIfPending()`, deferred one
frame because `MarkRenderStateDirty()` destroys the proxy and queues a replacement for end of frame;
`SpaceMMO.DirtyAfterMeshUpdate` removed; `SpaceMMO.RebuildGlobe`'s comment corrected where it
asserted the disproven hypothesis; the dead actor deleted. Builds clean, 153/153 automation tests
pass.

`SpaceMMO.Patch.FrameIsRightHanded` added, and verified to fail for the right reason: swapping the
cross products in `BuildTangentFrame` turns it red at all four directions, along with
`SurvivesBeingWide` (512 and 1152 triangles inward), `NormalsPointOutward` and `NormalsMatchTheGround`.
It started larger and was cut back — `SurvivesBeingWide` already counted inward faces at 4, 20, 45
and 60 degrees, so the triangle loop was a duplicate. What survives is the handedness assertion,
which nothing covered, including the pole branch where the reference axis switches from Z to X.

Remaining: a playtest confirming the report actually fires. If `Terrain patch at …` appears with no
indented lines beneath it, the diagnostic is not running and must be fixed before anything is read
into its silence.

## 88 — Give the terrain collision from the height function

**Done** — it already was, verified 11 August by reading rather than assumed. The task was written
from the `NoCollision` on both mesh components, which is the design working rather than a gap.

- `FPlanetTerrain::ResolveContact` is the collision, and it is a function of position, not of any
  mesh.
- `ASpaceMMOShipPawn::SimulateStep` calls it after advancing, and `SimulateStep` runs under
  `HasAuthority()` — so **the dedicated server resolves contact itself**, from the same height
  function the client tessellates. That is the whole point of ADR-0002 and it holds.
- `ASpaceMMOCharacterPawn` resolves the same way while walking.
- Deposits and stations are placed against the height function too, on every machine.

One thing worth knowing, and not a gap: **the C# backend has no height function at all** — no noise,
no elevation, nothing. It stores terrain configuration and serves it, and evaluation happens only in
C++, shared by the client and the UE dedicated server. So "the server agrees about where the ground
is" is true of the UE server and silent about the API. That is fine while nothing in the API needs an
elevation, and it stops being fine the moment one does — gathering range being the obvious candidate,
since it currently trusts a position the client computed.

## 89 — Caves need a second representation

**Decided, 11 August: [ADR-0011](adr/0011-caves-are-authored-volumes.md) — caves are authored
volumes, not a density field.** The implementation is not started. The scoping below is kept because
it is the reasoning the ADR was drawn from; the ADR itself is the decision.

Implementation, when it starts: a cave lookup in C++ (floor and ceiling within a volume) used by
deposit placement, contact and the mesher; cave definitions in `data/`; a `cave` reference on
deposits so a cave deposit takes its height from the cave rather than from an authored altitude;
and a carry-through field on the C# side that is never evaluated. See 96 — a cave is a shape, and
authoring shapes by hand in JSON is the part that will hurt.

**The lookup this needs has a second customer, and it is not a cave.** Noted 19 August, from the
question of how a settlement gets built (see 97). A town needs level ground under it on a curved,
noisy planet, which means the height field being overridden inside an authored region — the same
sentence as a cave, with a different shape inside it. Both need the client and the dedicated server
to agree, because a player walks on both.

So the interface worth building is not `IsThereACaveHere` but something closer to **"what does the
ground do here"**: an authored region, a rule for how it modifies the height field, and one place
every consumer asks. ADR-0011's consequence that "whatever reads the cave lookup does not care how
the lookup answers" already points this way; this is the same argument for the shape of the *question*
rather than the answer.

Worth knowing before the interface is drawn rather than after. Two customers in mind is cheap;
retrofitting the second is not — and a settlement pad is a much simpler modifier than a cave, so it
is a good first implementation of a lookup that has to work for both.

**96 is built now, and it does not solve this yet.** The editor utility places deposits and stations
by dragging them, and it reads and writes `data/universe/origin.json` without disturbing a byte of
what it did not change — so the machinery for authoring graphically exists. What it cannot do is
author a cave, because a cave has no schema to write and no shape gizmo to drag. This task decides
the first, and gets the second cheaply once it has: the tool's document layer is agnostic about what
kind of thing an entry is.

A height field is a function of direction and cannot express an overhang, let alone a cave. Whatever
is added must keep the property that makes the current model work: the server and every client agree
about the ground without shipping any of it (ADR-0002). Three ways to do that, and they differ mostly
in where the difficulty is put.

**A. A density function — signed distance evaluated in both languages.** The natural extension: the
surface stops being a height and becomes a field, and caves fall out of it. Keeps every property of
ADR-0002. The difficulty is that C# and C++ must agree *bit for bit* on a noise function, which
ADR-0002 already names as the expensive thing to discover late — and today the backend has no noise
implementation at all, so that is a new shared component with a nasty failure mode.

**B. Authored cave volumes, as content.** A small number of hand-placed volumes in `data/`, read by
both sides, subtracted from the height field where they apply. No shared noise, no bit-exactness
problem, and caves become level design instead of mathematics. Loses procedural caves everywhere,
which nothing has asked for.

**C. Player-carved voxels, stored as deltas.** Fits ADR-0002's "database stores only player-caused
deltas" exactly, and is the largest build of the three.

**Recommendation: B first.** ADR-0007 has already made this trade once — it swapped a procedural
galaxy for one handcrafted system and removed an entire technical spine at a cost of a few hours of
authoring. The same reasoning applies here, and B does not foreclose A or C later, because the cave
lookup can be swapped underneath whatever reads it.

This is also the honest answer to "should we adopt a voxel plugin": that question is really this one,
and it is about what representation the server and client share rather than about which UE plugin
renders it. A plugin cannot run in the C# backend.

## 90 — Stop the landed state flapping

**Done**, 11 August, `7a206bb`. It was not a wrong state: every transition was honest arithmetic on a
rule with no memory.

Measured first. At 738 m/s and 60 Hz a ship crosses twelve metres of ground per frame, and this
terrain rises and falls by up to 0.33 m over that distance — more than the twenty centimetres that
decide contact, on 45 frames out of 60. A single threshold oscillates by construction.

`ResolveContact` now takes whether the caller was in contact last frame and releases on ten times the
band it captures on, which is the shape `ClassifyProximityAtAltitude` already uses. Deliberate
departures are unaffected because leaving is decided by separation speed, not distance. Both pawns
feed their previous state in; the character had the same fault while walking, less visibly.

`SpaceMMO.Terrain.ContactIsWiderToLeaveThanToArrive` was verified to fail with the multiplier set
back to 1, on the assertion that matters.

**The in-game confirmation ran on 11 August, and the premise was partly wrong.** The log still shows
66 transitions, some 13 ms apart — and they are honest.

**Orbital velocity on this planet is about 443 m/s**: `sqrt(9.81 m/s² × 20,000 m)`. The flight that
produced them was skimming at 650–870 m/s, which is 1.5 to 2 times orbital. At 868 m/s the
centripetal requirement is 37.7 m/s² against 9.81 available, so the ship is thrown off the ground by
its own speed and contact is genuinely intermittent. No contact rule should suppress that; doing so
would be lying about where the ship is.

At rest it is solid — 4.2 s quiet after the first landing, and nothing at all after the last one — so
the hysteresis is doing its job on the case it was built for, which is sub-metre threshold noise.

The lesson is about the diagnostic rather than the physics: honest skipping and a broken threshold
produced identical log lines, and the first response was to fix the threshold. The transition now
logs speed alongside orbital velocity so the two can never again be confused, and the reader is told
which one they are looking at.

**Worth deciding separately, and not a bug:** whether a ship at twice orbital velocity a few metres
above the ground should be possible at all. Decided, and fixed — see 98.

Note what actually closed this. The hysteresis was a real fix for a real defect and did nothing for
the symptom; **drag removed the symptom by making the condition unreachable**, since a ship can no
longer hold orbital speed in air. The lesson is the one the whole terrain investigation kept
teaching: the thing that looks broken and the thing that is broken are often two different things,
and only measurement tells them apart.

`ClientA.log`, 10 August, 15:05:33 — the ship alternates four times in 0.36 s while travelling about
600 m across the surface:

    15:05:33.237 Lifted off   (40.086, 3.584, -0.287) km
    15:05:33.253 Touched down (40.084, 3.575, -0.286) km
    15:05:33.516 Lifted off   (40.039, 3.390, -0.258) km
    15:05:33.520 Touched down (40.039, 3.387, -0.257) km

Two readings, and they want separating before anything is changed. It may be a missing hysteresis on
a threshold the ship is sitting exactly on — the same shape as the bug that had a landed ship
classified as flying because its altitude was measured from the sphere rather than the ground. Or it
may be honest: a ship genuinely skipping across terrain at speed, in which case the log is right and
only its noisiness is wrong.

Cheap to investigate without a playtest: the headless probe lands a ship on its own
(`-game -nullrhi -ShipStartX=38`), and the altitude and contact numbers can be logged either side of
the decision.

---

# M3 — closing the loop

Derived from the roadmap line in `README.md`, 11 August. The acceptance criterion for the whole
milestone is task 93: two players trading a player-made item. Everything else here exists to make
that possible or to prove it.

What is already built, verified by reading the code rather than assumed: `GatheringEndpoints`,
`IndustryEndpoints`, `MarketEndpoints`, `DockingEndpoints` and `QuestEndpoints` on the API;
`SpaceMMOGatheringComponent` and `SpaceMMODockingComponent` on the client; recipes covering
`refining`, `toolcrafting` and `shipcrafting` in `data/recipes/core.json`; and docking already
required before trading.

## 91 — Mine, as distinct from gathering

**Done**, 12 August, and the original premise was wrong. There is no missing verb.

Mining and gathering are the same action on different rocks. The client's
`SpaceMMOGatheringComponent` finds a deposit in range and sends its node id; the **server** decides
which skill is awarded from `node.SkillId`, and since the tool gate landed (94) it enforces the
difference too. A second component would duplicate the first and decide nothing.

What was actually missing is that a player cannot tell what a rock demands until it refuses them.
Half of that is now fixed: `ResourceNodeResponse` carries `requiredToolKey` and `requiredToolName`,
`FBackendResourceNode` parses them, and the protocol test uses the real response body — copied from
the running API, with a gated deposit and a bare-handed one, because a bare-handed deposit sends
`null` rather than omitting the field and a parser that read null as "some tool" would gate the very
deposit the onboarding chain starts with.

`BuildNearbyPanel` now says what the rock in front of you is, which skill works it, what level that
takes and where you are against it, and — since 100 landed and the client can see tools — which tool
it needs and whether you are carrying one.

It asks `USpaceMMOGatheringComponent::FindDepositInRange` rather than searching for itself, which is
why that method is now public: a panel with its own idea of "in reach" would eventually name one rock
while E worked another, and a player would be told they are standing at something they are not.

**A broken tool does not count as carried.** `GuardToolAsync` ignores condition zero, so a panel that
counted one would promise a gather the server then refuses — worse than saying nothing. Verified by
dropping the condition check and watching the test fail.

Pure and static like the other panels, so every case is testable without a running game: nothing in
reach, a tool carried, a tool missing, a tool broken, a level not yet reached, and silence about
level once it is. 161 client tests pass.

## 92 — Walk the loop once, on one machine

**Done** — validated by Joe, 11 August. The single-player loop runs end to end.

Gather → refine → craft → list → buy, by one player, start to finish, with the log showing each step
crediting the right inventory and awarding the right skill. Nobody has recorded doing this end to
end; the pieces have been built and tested separately, which is exactly the arrangement that hides a
seam.

Much of it can run headless — `-game -nullrhi` with the API up drives a client that gathers — so the
first pass need not cost a playtest. What it must not do is prove the loop with hand-built inputs on
either side of the wire; at least one step has to use what the other side actually sends.

## 93 — Two players trading a player-made item

**Done** — validated by Joe, 11 August. Two players have traded a player-made item, which is
the M3 acceptance criterion met.

Player A gathers, refines and crafts an item that did not exist before; docks; lists it. Player B
docks at the same station, buys it, and holds it. Both clients already exist as `ClientA` and
`ClientB` with separate logs and separate accounts, and the dedicated server flow is documented in
`scripts/host-dedicated.bat`.

Re-cook the server first — `check-staged-server.ps1` refuses to launch a stale one, and the staged
build was already three days behind the code on 10 August.

## 94 — Make the tool gate real

**Done**, 11 August. The inference in this task was wrong in an instructive way: the gate was fully
enforced and completely unreachable.

`GatheringService.GuardToolAsync` and `IndustryService.GuardToolAsync` both throw
`MissingToolException` when a character lacks a node's or recipe's required tool, both have had test
coverage all along, and the `required_tool_item_def_id` column has existed since the initial schema.
**`ResourceNodeContent` had no field for it**, so no authored deposit could ever set one, every
mining node was workable bare-handed, and every test still passed.

Fixed by adding `RequiredTool` to `ResourceNodeContent`, mapping it in `ContentLoader` the way a
recipe's tool is mapped, and gating all four mining deposits on `crude_mining_laser`. Gathering
deposits stay bare-handed, which the onboarding chain depends on — `craft_crude_mining_laser` takes
8 `scrap_alloy` and needs no tool itself, and its comment says why: "Deliberately needs no tool, or
the chain could never start."

The questline already taught the order — gather scrap, craft the tool, mine ore — so this is the
enforcement that makes its second step mean anything. Until now a player could skip the tool entirely.

**What the gate actually requires, checked on 11 August because it is easy to assume otherwise:**
possession, not equipment. `GuardToolAsync` asks for any instance of the tool that is not destroyed,
has `Condition > 0`, and sits in an inventory whose `CharacterId` is the character's. It does **not**
filter on `InventoryKind`, so a laser in a station hangar on the far side of the system satisfies it
while its owner mines bare-handed on a planet.

That is loose, and it cannot currently be tightened. Gathering and industry both deposit into a
station hangar via `GetOrCreateStationHangarAsync`, and `InventoryService` offers `Add`, `Remove`,
`QuantityOf` and `GetOrCreateStationHangar` — **no move, no transfer, and no endpoint for one**.
`CharacterCarried` is an enum value that nothing creates or fills. Restricting the check to items on
the character's person would therefore make mining impossible rather than stricter: the laser could
never get there. See 99.

Two tests, both verified to fail against the bug. One asserts a property of the shipped pack rather
than a count: every mining deposit requires a tool that exists, and no gathering deposit requires
one, so authoring more deposits cannot break it but violating the design rule will. The other checks
the count of gated nodes in the *database* against the pack after seeding, because the first proves
only that the JSON says the right thing — a mistyped line in the loader would leave it green while
every deposit stayed bare-handed.

## 95 — Award skills across the whole loop

**Done — it already was**, verified 11 August by reading rather than assumed. The inference in this
task was simply wrong.

Three call sites share one implementation: `GatheringService` awards `node.SkillId`,
`IndustryService` awards `recipe.SkillId` at **claim** rather than at start, and `QuestService`
awards on completion. `SkillAwards.AwardAsync` is deliberately the only implementation, because
three copies were once one bug written three times — a duplicate-key failure that appeared only when
two of them ran in the same unit of work.

And the content pays: all six shipped recipes carry a positive `xpPerRun`, covering `refining`,
`toolcrafting` and `shipcrafting`. Nothing was missing.

## 98 — Slow ships down in atmosphere

**Done 11 August, flown and confirmed by Joe the same day** — *"200 m/s feels right"*, and the number
stayed; see below. (This line read "the number wants flying" until 30 September, a month after it had
been flown.) Atmospheric drag, option A below.

`FPlanetPhysics::AtmosphericDensity` is 1 at the ground and **exactly** 0 at the top of the
atmosphere and above — exactly, because an exponential tail would leave a whisper of drag acting in
orbit forever, and that is only ever noticed as an orbit decaying weeks later.
`FPlanetPhysics::AtmosphericDrag` is quadratic in speed and expressed through a terminal speed rather
than a coefficient, so the number a designer chooses says what it does: drag cancels full thrust at
`FShipFlightConfig::AtmosphericTerminalSpeed` at sea level.

Shipped at 20,000 cm/s — **200 m/s, or 400 boosted, against circular orbit at 443 m/s**. Under the
bar deliberately and not by much, and the test reads those values from the shipped config rather than
from constants, so raising the config past orbital turns it red. Verified by doing exactly that: at
300 m/s the boosted 600 fails on "Even boosted, a ship cannot hold orbital speed in the air".

It lives in the caller rather than in `FShipFlightModel::Step`, because `Step` already separates
pilot intent from the world acting on the ship and drag is unambiguously the world — which also keeps
flight assist damping only what the pilot does. Altitude is measured above the *ground* rather than
the sphere, so a ship in a valley is deeper in the air than one over a mountain.

**Done** — flown and confirmed by Joe, 11 August: 200 m/s feels right. The number stays.

That number was the only part a test could not settle, and it is now the one thing here backed by
nothing but a person flying it — which is the right kind of evidence for the question and worth
saying plainly, since everything around it is backed by measurement.

The 11 August flight skimmed the surface at 650–870 m/s, which on this planet is 1.5 to 2 times
orbital velocity — `sqrt(9.81 m/s² × 20,000 m)` is only about 443 m/s. Nothing stops that today: the
flight model is pure 6DOF with thrust in the ship's frame and velocity in the system frame, and no
force opposes motion at any altitude. A 20 km world makes orbital speed a very low bar to clear by
accident, and clearing it means the ground cannot be flown along at all, only skipped across.

Three ways, and the first is the one to want:

**A. Atmospheric drag.** A force opposing velocity, scaled by a density that falls off with altitude.
The planet already carries `AtmosphereHeightKilometres` (12 km on the capital) and proximity is
already classified by altitude, so the inputs exist. Gives a terminal velocity for free, makes
re-entry mean something, and costs the pilot nothing they would not expect. `FShipFlightModel::Step`
already takes gravity, so drag arrives the same way — and it is a pure function, so it is testable
headlessly to the same standard as the rest of the flight model.

**B. A speed cap inside the atmosphere.** One clamp, trivially implemented, and it will feel like
one: a ship pinned at a number regardless of thrust reads as a bug to anyone who has not seen the
code.

**C. Weaker thrust in atmosphere.** Does not solve it. A ship that is already fast stays fast, which
is exactly the case that produced this task.

Tuning is the real question rather than the mechanism: terminal velocity at sea level wants to be
comfortably below 443 m/s or the skimming comes straight back, and high enough that crossing a
continent is not tedious.

**Both ends must agree.** Flight is simulated under `HasAuthority()` on the dedicated server and
predicted on the client, so drag belongs in the shared model, not in either caller. Putting it
anywhere else would make the client and the server disagree about where a ship is, which is the
class of bug `ReceivedBunch: FieldCache == nullptr` taught this project to fear.

## 99 — Move items between inventories

**Server and API done**, 11 August. Raised from 94; the client affordance remains.

`InventoryService.TransferAsync` moves a stackable quantity and `TransferInstanceAsync` moves a
single instance — a different operation rather than a special case, because an instance carries its
own condition and acquisition value and so moves as itself rather than being split and recreated.

Three rules are enforced in the service rather than at any caller, so no endpoint can forget them:
both inventories must exist, they must belong to the same character, and a destroyed instance cannot
be recovered by moving it. Crossing owners is refused deliberately — giving goods away is a trade,
and a trade is the market's job, with fees, an order book and a settlement path that a silent
transfer would route around.

**Cost basis travels with the goods**, which is the part that would have been silently wrong.
Insurance pays against acquisition value (ADR-0006), so material arriving as though it had cost
nothing is material that pays nothing when lost. `RemoveAsync` already returns the share that left
and the destination is handed exactly that, so a stack split across two containers still sums to what
it originally cost. Verified by handing `Credits.Zero` across instead and watching the test fail.

Volume is deliberately not checked. `CapacityM3` exists and hangars are created at 0, nothing
anywhere enforces it, and a transfer is the wrong place to invent that rule — it would apply to one
route into a hold and not to the others.

**Presence is enforced at the endpoint**, which answers the question this task left open. Goods do
not move in or out of a station hangar unless the character is docked at that station — the same rule
the market runs on, and for the same reason. Without it, hauling planet-locked materials (ADR-0008)
would be a request rather than a flight, and four worlds would collapse into one warehouse with no
error and no failing request. Ship holds and carried items travel with their owner, so only hangars
are checked.

`POST /characters/{id}/inventory/transfer` and `.../transfer-instance` — two routes rather than one
switching on which field was populated, because they are two operations. Ownership stays in the
service so no endpoint can forget it; the endpoints add only presence.

Five API tests, including the half-rule case: loading out while docked, undocking, and being refused
on the way back in. Verified by deleting the presence check and watching the three refusal tests go
red. 636 backend tests pass.

Remaining: a client affordance, and volume limits whenever `CapacityM3` starts meaning something.

Everything a character gathers or crafts lands in a **station hangar**, and nothing can leave it.
`InventoryService` has `Add`, `Remove`, `QuantityOf` and `GetOrCreateStationHangar`; there is no
move, no transfer, and no endpoint exposing one. `InventoryKind.CharacterCarried` and
`InventoryKind.ShipHold` both exist and are both documented in the enum — carried items go into
on-foot combat and death resolution, a ship's hold is "the thing that is inside the explosion when a
ship is destroyed" — but nothing routes anything into either.

This blocks more than it looks:

- **Equipping tools.** There is no point in an equip slot while the only inventory that can hold
  anything is a building. 94's tool gate is possession-anywhere for exactly this reason.
- **Hauling.** Four materials are planet-locked by ADR-0008 and the cross-faction recipe needs all
  four, which is the fact the whole trade economy rests on. If goods cannot enter a ship's hold, the
  only way materials cross the system is the market — and that is a different game from flying them.
- **Death and insurance.** ADR-0006 destroys loot by cause, and both enum comments describe what is
  lost where. Neither rule can bite while everything lives in a hangar.

Worth deciding before building: whether a transfer is free at a station and impossible elsewhere,
whether volume limits apply on the way in, and whether the client needs a real inventory screen or
whether the existing panel can carry it.

## 100 — Show players the things they own that do not stack

**Done**, 11 August. Found while reframing 91, and worse than what it was found during.

`GET /characters/{id}/inventory` read `InventoryItems`, which is stacks only, while every category
carrying condition — tools, modules, armour, weapons, hulls — lives as an `ItemInstance`. So a player
could follow the questline, craft a Crude Mining Laser, and see nothing anywhere: owned, usable, and
absent from their own inventory, which reads exactly like a craft that silently failed. That is the
entire reward of quest step two.

The response is now an envelope with `stacks` and `items` rather than a bare array. One response
rather than a second endpoint, deliberately: a client that fetched only stacks would show half a
player's possessions and believe it was finished, which is the bug being fixed one layer up. The two
lists use the same field names for the same ideas (`name`, `kind`) so nobody has to remember which
half they are reading.

Instances are kept apart from stacks rather than folded in with nullable fields, because two lasers
at different condition are two things and a quantity of 2 says they are one — and ADR-0006 insures
each instance against its own acquisition value, so the distinction is load-bearing.

Destroyed instances are excluded. Their rows survive so history does, and listing them would show a
player the wreck of something they lost and let them conclude they still had it.

Client side: `FBackendItemInstance`, a parser that tolerates a stacks-only response from an older
server (no tools rather than no inventory, the milder failure), and a Holdings panel that lists each
one with its condition, sorted by name then condition so two of the same tool can be told apart.

159 client tests and 637 backend tests pass. The API test asserts the laser appears with its
condition and that a destroyed one does not; the protocol test parses the envelope with one of each.

---

# M5 — an interface

Added 12 August. **There is no UMG or Slate anywhere in `client/`.** Every screen in the game is
`GEngine->AddOnScreenDebugMessage`, including the character panel, the market, industry, quests and
every notice. That was a reasonable way to get a vertical slice moving and it has now run out of
road twice in one day: a gather message vanished because debug messages are ordered by slot rather
than by key and the panel is redrawn every frame, and fixing it cost the message its colour, because
the panel had to become a single entry to have a stable order at all.

Two design documents already assume a UI that does not exist — `design-bible.md` §3 on item
categories that "drive UI grouping", and `economy-design.md` §7 on price history as "the price-history
source for market UI".

Combat (M6) sits behind this deliberately. Health, targeting, damage and being shot at cannot be
reported by text the engine reorders every frame.

**Nothing in this milestone gets built before Joe has seen it and said yes.** Every widget, screen,
layout and HUD arrangement is presented first — a sketch, a mock, a described layout, whatever
carries the idea — and confirmed or corrected before any of it is implemented.

**There are two unrelated binding systems in a Widget Blueprint, and they produce similar-looking
errors.** Learned 12 August, at the cost of two wrong answers.

- The **Details panel's `Bind` dropdown** is the classic UMG property binding
  (`FDelegateEditorBinding`, validated in `UMGEditor/Private/WidgetBlueprint.cpp:447`). This is the
  one this project uses.
- The **View Bindings panel** — a button in the widget editor's bottom status bar, or
  `Window → View Bindings` — belongs to the **Model-View-ViewModel plugin**, which is enabled and
  which nothing here uses. `+ Add Binding` there stamps out a row pre-filled with the selected
  widget as destination and no source, and that alone fails compilation with
  `Binding 'X <- <none>': A source path is required, but not set.`
  (`Plugins/Runtime/ModelViewViewModel/.../MVVMViewBlueprintCompiler.cpp:1147`).

The MVVM row lives in the blueprint's view extension keyed by widget *name*, so **deleting the
widget does not remove it** — re-adding a widget with the same name re-attaches the same broken row,
which is what makes it look unfixable. Delete the row in the View Bindings panel.

Worth grepping the engine for any UMG compiler message before theorising: the string above exists in
exactly one file, and it named the plugin responsible in one search.

This is not ceremony. Interface is taste, and taste cannot be derived from a specification: a panel
can satisfy every requirement written down and still be the wrong shape to look at, and the way that
surfaces is a day of work that has to be argued about instead of thrown away. Everything else in this
repository can be checked against a test or a log; this cannot, so it gets checked against the person
who has to look at it.

Applies to changes as much as to new screens. Moving something, re-ordering it, or deciding what a
row says is the same decision at a smaller scale.

## 106 — A real HUD

**Done.** Layout agreed with Joe, 12 August — Option A, contextual — and every context built and
confirmed on screen since: the flight readout, the on-foot identity block, the deposit prompt above
the reticle, skills on `K`, the station overlay with its four tabs, the inventory screen on `I`, and
transient messages. The debug panel it replaced is retired.

Two things it taught that outlived it, both now in `CLAUDE.md`: a widget cannot restore its own
visibility once it has dropped it, because Slate drives `NativeTick` from `Paint` — which is why
`UpdateHudContext` lives on the controller and not in the widgets. And `HitTestInvisible` means
"self *and all children*", which is how the inventory screen came to be undraggable while looking
entirely normal.

Done so far:

- `SpaceMMOBackend.Build.cs` depends on `UMG`.
- `USpaceMMOFlightReadout` words the readout in C++ as a pure static `Build()`, tested headlessly
  (`SpaceMMOFlightReadoutTests.cpp`) for the cases a screenshot cannot settle: metres versus
  kilometres either side of 1 km, ground altitude rather than sphere altitude in the pilot's line,
  and an omitted orbital speed where there is nothing to orbit.
- `WBP_FlightReadout` owns the layout, and **every label is the Blueprint's** — C++ emits bare
  values. This is the whole point of the split: Joe re-anchored the readout from top-left to
  top-right without a rebuild.
- `USpaceMMOHudSettings` names the Blueprint in `DefaultGame.ini` rather than hard-coding a path.
  Soft and unset by default, so the automated runs — which have no viewport — get no HUD rather
  than a failed load.
- The three `AddOnScreenDebugMessage` flight readouts it replaced are gone.

**A widget may not set its own visibility, and this is the second engine rule this task has run
into.** Found by playtest 12 August: the readout vanished on leaving the ship, as intended, and
never returned on getting back in.

`SWidget::Paint` is what calls `SWidget::Tick` (`SWidget.cpp:1505`), and a compound widget arranges
its children through an `EVisibility::Visible` filter (`SCompoundWidget.cpp:24`) — so a collapsed or
hidden widget is not painted, and a widget that is not painted does not tick. `USpaceMMOFlightReadout`
collapsed itself from `NativeTick`, which stopped the very tick that would have shown it again. A
one-way door.

`ASpaceMMOPlayerController::UpdateHudContext` owns the decision now, from an actor tick that runs
whatever is on screen. **Every context widget in this milestone must be shown and hidden from there**,
never from its own tick — which suits the contextual design anyway, since the controller is the thing
that knows which pawn the player is in.

Note what did *not* catch this: 164 green client tests, three of them on this widget. They cover
`Build()`, which was never wrong. Nothing headless can see a Slate visibility loop.

**Top-left is the engine's, so do not put a widget there.** `UnrealEngine.cpp:13619` fixes
on-screen debug messages at `x=40, y=45` in the editor (`100` in game) running downward, hardcoded
with no console variable. The flight readout was originally placed there and sat underneath the
character panel. It now lives top-right, confirmed by playtest 12 August. Every remaining widget in
this milestone has the same constraint until the debug-text panel itself is gone.

**The on-foot context is done — built, wired and QA'd by Joe, 13 August.** Three widgets, agreed as
sketches first:

- **`USpaceMMOOnFootReadout`** — name and credits, top right. Shares the flight readout's corner
  because the two are never on screen together.
- **`USpaceMMODepositPrompt`** — above the reticle, since it describes what you are looking at
  rather than what you are. Collapses entirely with nothing in reach. Carries the blockers as
  separate fields so the Blueprint can colour "you are lv 1" and "you have none" without colouring
  the rest — which is the whole reason this is a widget: as debug text those lines carried the same
  weight as everything else.
- **`USpaceMMOSkillsScreen`** + `USpaceMMOSkillRow` — every skill, opened with **K** (verified free
  against `DefaultInput.ini`). Trained first, alphabetical within each group.

Three decisions worth keeping:

1. **The key hint reads the actual binding.** `FindGatherKey` asks `UInputSettings` what is bound to
   `Gather` rather than the Blueprint printing "E". A hint that says E after somebody rebinds is
   confidently wrong and the player cannot tell.
2. **Every skill, not just trained ones** — a reversal of `BuildCharacterPanel`'s `Xp > 0` filter,
   which is right for an always-on panel and wrong for a screen somebody opens on purpose. M6's
   eight combat skills would otherwise be undiscoverable.
3. **Untrained skills read `lv 1`, not a dash.** The sketch said a dash; the skills endpoint says
   every character has every skill at level 1 from creation, so a dash would claim something the
   server does not.

**Progress figures are served, not derived.** `SkillResponse` gained `xpToNextLevel` and
`progressToNextLevel` from `SkillCurve.Describe`. A C++ copy of the curve would have to reproduce
`BuildThresholds`' order-sensitive flooring — its own comment says doing the division and the
accumulation the other way round changes some levels — or disagree silently. Same reasoning ADR-0002
applies to the height function. The client keeps a **negative sentinel** for "not sent", because zero
means "just started this level" and an older server would otherwise make every skill look freshly
begun.

**A Scale Box swallowed the deposit prompt, and the diagnosis is worth keeping.** The prompt never
appeared. Rather than guess, the tick was instrumented to log which of four things had gone wrong —
no pawn, no gathering component, nothing in range, or a node with no key — plus the widget's own
resolved visibility, and to say so on change rather than per frame. One playtest answered it:

    Deposit prompt: deposit found. bHasDeposit 1, item 'Ferrite Ore', own visibility 3.

Every flag the Blueprint binds against was correct and the widget was on screen (3 is
`HitTestInvisible`), which put the fault inside the Widget Blueprint and nowhere else. It was a
**Scale Box between the Canvas Panel and the content**; removing it fixed it. A Scale Box scales its
child to its own slot, so a canvas slot without a real size scales the content to nothing — no
error, no warning, and identical from the outside to a binding that never fires.

The instrumentation was removed once it had answered. What it proves is the approach: **silence from
that log would itself have been the answer**, meaning the tick was not running at all, and it was
written that way on purpose so a negative could not be ambiguous.

Also worth knowing, checked while diagnosing: `.uasset` files are compressed, so `strings` finds
nothing in them. A Widget Blueprint cannot be inspected from outside the editor.

**Once the debug text is gone, Joe moves the flight and on-foot blocks to top left** — his call,
13 August, done in the Blueprints without a rebuild. Recorded here because it only becomes
actionable after the docked overlay lands and removes the last of the on-screen messages.

**Transient messages are done — built, wired and QA'd by Joe, 13 August.**
`USpaceMMOTransientMessages` + `USpaceMMOTransientMessageRow`, floating above the pawn.

This is the piece the whole milestone was created for. `ShowTransientLine` had to be folded into the
debug panel to get a stable order at all, and the price was colour; the widget gets it back through
`ESpaceMMOMessageTone`, which says whether something was gained without saying what colour that is.

Three decisions:

1. **First person is handled explicitly.** Both pawns have a `FirstPersonCamera` on `C`, and in first
   person the camera is inside the pawn — there is nothing to float above, and the projection lands
   behind the viewer. `FollowPawn` falls back to a fixed spot under the reticle whenever
   `ProjectWorldLocationToWidgetPosition` fails, so a message can never be silently off screen.
2. **Three messages, not one.** Mining produces them faster than they can be read, and a yield
   followed immediately by "give it a moment" would erase the yield being looked for. Oldest out
   first, each on its own expiry.
3. **C++ owns when a message goes; the Blueprint owns how.** `OnMessageAdded` is a
   `BlueprintImplementableEvent` so a Widget Animation can fade or rise it.

Two details worth keeping. The message is offset along the **pawn's** up vector, not the world's —
on a sphere those differ everywhere but one point, and the world's would put it sideways — and by a
multiple of the pawn's own bounding radius, so a ship and a character both clear themselves with no
per-pawn tuning. And `ESpaceMMOMessageTone` lives in `SpaceMMOBackendTypes.h` rather than beside the
widget, because the player controller's public header names it and that header must not drag UMG in:
UMG is a private dependency of this module.

**Unset config is a supported state**, and degrades rather than fails: with no Widget Blueprint
configured, `ShowTransientMessage` falls back to `ShowTransientLine`. No colour and no position, but
visible — and the gather result is the only feedback a key press gives.

**The deposit prompt floats over the rock, not the reticle** — Joe, 13 August. It describes the
thing it names, so it goes on the thing it names, and it follows as you circle it.

The projection is shared with the transient messages in `SpaceMMOHudPlacement.h` rather than written
twice, because both answer "where on screen is the top of that actor" and both get it wrong the same
two ways separately: **up is the actor's up, not the world's** (on a sphere those agree at exactly
one point), and the height is a multiple of the actor's own bounding radius, so a rock, a character
and a ship all clear themselves untuned.

**A camera adds a 10 m box to its actor's bounds, and that cost three playtests.** After the fix
below, the deposit prompt landed correctly and the transient messages disappeared entirely. The
messages were being placed at `(960, -8238)` on a 1921x1080 viewport — horizontally perfect,
**8,238 pixels above the top of the screen**.

Three explanations were proposed and all three were wrong. What ended it was enumerating the pawn's
bounding-box contributors rather than proposing a fourth:

    Hull (StaticMeshComponent):   radius  122 cm
    CameraProxyMeshComponent_0:   radius   57 cm
    DrawFrustumComponent_0:       radius 1010 cm
    CameraProxyMeshComponent_1:   radius   57 cm
    DrawFrustumComponent_1:       radius 1010 cm

**Every `UCameraComponent` registers a `DrawFrustumComponent` and a `CameraProxyMeshComponent`
outside shipping builds.** Both pawns carry two cameras — first and third person — so four
visualisation primitives swamped a 0.4 x 0.9 m character and put its bounding radius at 19 m. The
label was faithfully placed 19 m above it. Deposits have no camera, which is why the same code
worked there and made the fault look widget-specific.

`SpaceMMO::Hud::VisibleBounds` now gathers the box itself, skipping anything `IsEditorOnly()`.

**Not `IsVisualizationComponent()`, which is the obvious name and does not compile for the dedicated
server** — it and its flag live inside `WITH_EDITORONLY_DATA` (`ActorComponent.h:346`), so the cook
failed after the editor build had been green for an hour. `IsEditorOnly()` is unguarded
(`ActorComponent.h:708`) and answers the same question, because `SetIsVisualizationComponent` sets
`bIsEditorOnly` too. This is the second time the server target has caught client-only code, which is
exactly what `docs/setup.md` keeps it around for — and the lesson is to **build `SpaceMMOServer`
before starting a cook**, since it takes two minutes against the cook's twenty. Measured through the shipping path afterwards: **visible radius 122 cm
against a whole-actor radius of 2242 cm.**

Two things worth carrying forward. **`GetActorBounds` is unusable for anything a player looks at** —
it cannot include non-colliding components and exclude visualisation ones at the same time, and both
are needed here. And **the probe belongs in the controller, not the widget**: a widget only ticks
while it is painted, so the first attempt at this diagnostic logged nothing at all in a headless
run, and moving it to the controller made the whole question answerable with `-game -nullrhi` at no
cost to anybody.

**Bounds must include non-colliding components, and this cost a playtest.** `GetActorBounds`'s
first argument is `bOnlyCollidingComponents`, and it was passed `true`. A deposit's marker mesh is
deliberately `NoCollision` (`SpaceMMODepositActor.cpp:40`), so no component qualified, and
`GetComponentsBoundingBox` returns an `FBox(ForceInit)` that nothing expands — a zero box at the
world origin (`Actor.cpp:2267`) rather than a failure. The prompt was projected at the origin, which
under render-origin rebasing lands somewhere arbitrary and usually still on screen, so it read as a
label with a mysterious offset rather than one pointing at nothing. The pawn has a collision capsule,
which is why the transient messages were unaffected and the fault looked deposit-specific.

A label goes over what a player can *see*, so it wants visual bounds, not collision bounds.

The two differ deliberately in what they do when the projection fails. **Messages fall back** to a
fixed spot under the reticle — they must be seen, and first person puts the camera inside the pawn.
**The prompt hides** — `FindDepositInRange` returns the nearest deposit in reach, not the one being
looked at, so it can be behind the player, and a label pinned at the screen edge naming something out
of view describes nothing. `bHasDeposit` therefore means "in reach *and* on screen".

**Three of the four contexts are done and QA'd**: flying, on foot, and transient messages in both.
The debug-text panel still draws Holdings, Quests, Market, Industry and Jobs top-left, and goes when
the docked overlay lands — at which point Joe moves the flight and on-foot blocks to top left.

**The docked overlay is done — built, wired and QA'd by Joe, 14 August.**
`USpaceMMOStationOverlay` + `USpaceMMOTextRow`, tabbed: Market, Industry, Quests.

- **Opens on docking and toggles with `Tab`**; does nothing when undocked, because the overlay is
  about a place and a refusal on every stray keypress gets old faster than it informs. Undocking
  closes it rather than leaving a station's market floating over open space.
- **Tabs on `1`, `2`, `3`**, and only while it is open, so those keys stay free and cannot change
  something the player cannot see.
- **It renders the existing panel builders' lines** rather than restructuring them.
  `BuildMarketPanel`, `BuildIndustryPanel` and `BuildQuestPanel` are the only automated coverage the
  HUD's wording has, and the market half is about to be rewritten by 109 anyway — restructuring it
  twice would be waste.
- **`Visible`, not `HitTestInvisible`**, unlike every other HUD widget: this is the one meant to be
  interacted with once it grows mouse support.

**`Tab` is shared with the debug panel on purpose, and that is scaffolding.** The overlay takes it
while docked; the debug panel keeps it otherwise, because that panel is the only way to reach
Holdings until 108's inventory overlay lands. When 108 ships, the guard in `ToggleCharacterPanel`
goes and `Tab` becomes the station overlay outright. This deviates from the agreed "does nothing when
undocked" — it does nothing *for the overlay*, and the old panel still answers, which is the lesser
evil against making Holdings unreachable.

**106 is complete.** All four contexts are built and QA'd: flying, on foot, transient messages in
both, and the docked station screen — plus skills on `K`. What remains on screen of the old debug
text is Holdings, which 108's `I` overlay takes; when that lands the panel goes entirely, the guard
in `ToggleCharacterPanel` goes with it, `Tab` becomes the station overlay outright, and Joe moves the
flight and on-foot blocks to top left.

The panel's own comments are the specification for why: on-screen messages are ordered by slot
rather than key, are deleted and re-added every frame at zero display time, and so land in an order
nothing can influence — "the ship's own readouts use keys 1, 3 and 2 and render as 2, 3, 1". A widget
has none of those problems, and gets back the colour that `ShowTransientLine` had to give up.

**Keep the panel builders.** `BuildCharacterPanel`, `BuildMarketPanel`, `BuildIndustryPanel`,
`BuildQuestPanel` and `BuildNearbyPanel` are pure static functions with headless tests, which is why
the HUD's logic is testable at all. A widget should render their output rather than replace them, or
that coverage goes with them.

### Agreed shape

**Contextual rather than everything at once.** Today one always-on block shows the market book in
deep space and industry recipes mid-flight.

- **Flying** — a compact nav readout: system position, speed against orbital speed, altitude,
  proximity band, rebase count.
- **On foot** — name and credits, and the nearby deposit with its skill, level and tool.
- **Docked** — a station screen as an **overlay**, opened deliberately rather than always on, with
  Market, Industry and Quests. Overlay rather than full-screen, so the world stays visible behind it.

  **Holdings was listed here and has since moved out**, to its own `I` overlay — see 108, which
  records why. What remains is the station's own services, which are place-bound by ADR-0008.

**Transient messages float above the character pawn** rather than sitting in a corner — a
world-space widget on the pawn, so a yield or a refusal appears where the player is looking.

While flying they float **above the ship**, for the same reason — agreed 12 August.

**Editor-tweakable by design.** C++ owns the data through a `UUserWidget` subclass with
`meta = (BindWidget)`; Widget Blueprints own layout, fonts, colours and anchoring, and can be edited
without a rebuild. A missing `BindWidget` name fails Blueprint compilation with a clear error, so the
contract cannot drift silently.

`.uasset` in the repository is accepted for this, and is not new: `client/Content` already holds 726
of them — the third-person template, its animation library, and the deposit meshes.

**Nothing here gets built before Joe has seen it**, per the rule at the top of this milestone. The
layout above is agreed; the individual widgets are not yet.

## 107 — Sign in from the game

**Done 19 August**, confirmed by playtest across every case: a wrong password, an unreachable
server, a successful sign-in, and a remembered session surviving a relaunch.

Credentials were read from `secrets/player-login.txt`, and `play.bat` explains why: command lines
mangle values here, and `-BackendEmail=someone@gmail.com` has arrived as `someone@gmail .com`,
producing a 401 that looks exactly like a wrong password. A fine developer affordance and not
something a player can be asked to do.

**An overlay, not a menu level.** It sits on top of whatever the world is doing and hides once there
is a session. A separate map is several times the work and is task 110's job; building one here
would be doing 110 badly in advance and unpicking it later.

**Decided: the credentials file wins over everything, including a remembered session.** It exists so
that two clients on one desktop can be two different players, and a remembered token would quietly
make both of them whoever signed in last — which is the one thing that arrangement is for. So the
order is: file or command line, then a remembered session, then the screen, then today's behaviour
if no screen is configured. That last case is what every automated run is in.

**Decided: a "remember me" tick, on by default, writing the session to `Saved/session.txt`.** A
bearer token in a plain file is a real cost, and it is why this is a choice rather than automatic:
anything that can read the file can act as the account until the token expires. The alternative was
retyping a password on every launch of a game played on one person's own machine. Worth revisiting
if there is ever a shipped build.

**Expiry is checked on restore rather than left to the first 401.** A silently restored dead token
gives a game that looks signed in and refuses everything, which is the least explicable state to be
in — and the screen exists precisely to be shown instead.

**Deferred to 110: character select.** Today's behaviour stands — `-CharacterId=` if given, otherwise
the first character on the account. A picker built here is the thing 110 would replace.

While the screen is up the mouse is released and every other HUD element is hidden: a HUD over a
world you have no character for is a set of readouts about nobody.

`SpaceMMO.HUD.LoginSaysWhichThingWentWrong` covers the wording, which is the part with decisions in
it: a 401 becomes "Wrong email or password", nothing at all becomes "Could not reach the server"
rather than a blank line, and anything else is shown as the server said it. The last matters here
specifically — an API refusing to start over an unapplied migration has already once read as "cannot
identify my character" and cost a session.

**Not covered by tests: the gate itself.** Precedence, the remembered-session round trip and the
screen coming down on success all need a world, a game instance and a filesystem, and are playtest
only. That showed: the playtest found three faults nothing else could have.

- **The screen subscribed to one delegate where the credentials path subscribes to three**, so
  signing in produced a session and then nothing — no identity, no inventory, no skills, and no error
  saying why. All three are bound once before either path chooses how the session arrives, which is
  the only arrangement where they cannot drift apart again.
- **The ship flew while somebody typed their email.** `FInputModeGameAndUI` still delivers to the
  pawn. The login screen is `UIOnly` — the only screen here that should be modal, because you can
  reasonably fly with an inventory open and cannot reasonably fly while typing a password.
- **The HUD was created after identity resolved**, so `BeginIdentifying` could not ask for a sign-in
  on a screen that did not exist yet. It logged "no login screen configured" and the screen was
  created 128 ms later.

And one that was not a playtest fault but wasted the same evening: the two text boxes were a bare
`UPROPERTY`, which is invisible to a Blueprint graph. `BindWidget` makes the pointer arrive and does
nothing about visibility, and neither produces an error — so it looks exactly like a name that does
not match.

## 108 — Inventory and transfer screen

**Done.** Blueprints wired and confirmed by playtest: reading holdings, dragging between containers,
and a quantity prompt on the drop. Distant hangars are listed and dimmed.

**Decided 13 August: its own overlay, opened with `I`** (verified free against
`DefaultInput.ini`), rather than a section inside the docked overlay.

**This changes what the docked overlay is, and the change is an improvement.** Two keyed overlays
now exist — `K` for skills, `I` for inventory — and they have something in common that the rest of
106's docked screen does not: they are about *you*, they mean the same thing everywhere, and there
is no reason to make somebody land to read them. What is left for the docked overlay is Market,
Industry and Quests, which are about *the station* and are place-bound by ADR-0008 anyway.

So the split is now:

- **Keyed, always available** — Skills (`K`), Inventory (`I`). About the character.
- **Docked overlay** — Market, Industry, Quests. About the station, and reachable only there.

Holdings therefore leaves the docked overlay entirely; 106's agreed shape listed it there and this
supersedes that.

**Written 14 August.** `USpaceMMOInventoryScreen` +
`USpaceMMOInventoryRow`, opened with `I` — which works in flight as well as on foot, since knowing
what is still sitting in a hangar is most useful while deciding where to fly. Opening refreshes from
the backend rather than polling: a screen opened to work out where something went is the worst
moment to be showing a stale copy.

Order is carried, ship hold, **the hangar being stood in**, then everywhere else alphabetically —
what is to hand at the top, which is the order the questions get asked in. Reachability mirrors what
the API enforces rather than guessing at it: a hangar counts as reachable only when docked there,
which is the same rule `RefuseIfNotPresentAsync` applies to a transfer.

A hangar whose station has not been fetched is named by id (`HANGAR — 41`) rather than left with an
empty heading, and an empty inventory says "Nothing yet" rather than rendering a blank rectangle
that reads as a screen which failed to load.

**Containers exist, 15 August.** `InventoryService.GetOrCreateCarriedAsync` mirrors the hangar
factory — keyed on the character alone, since there is exactly one and it travels with them. Created
at character creation, and `--seed` backfills anyone older, the same idempotent shape as the starting
stake. Twelve characters were given pockets on the first run.

The inventory response now carries **`inventoryId` on every stack and instance**, plus a
**`containers` list of every container owned whether or not anything is in it**. Both were required
before drag-to-transfer could exist at all: transfer is addressed by inventory id, contents cannot
describe an empty container, and the first haul anybody makes goes into a hold that is empty by
definition.

**Ship holds are not part of this** and cannot be until
[ADR-0012](adr/0012-a-ship-is-earned-and-carries-its-own-hold.md) lands — no character owns a ship
instance, so a hold has nothing to hang from. **Transfer is therefore carried ↔ hangar only**, which
is enough to build and exercise the drag interaction against.

**Docking creates the hangar, 16 August.** Found by Joe: docked at DeepDock, the inventory showed no
DeepDock entry, so there was nowhere to drop goods. Nothing was misreporting — a hangar was only ever
created when goods *arrived* (gathering, industry, a market fill), so a station nobody had traded at
had no container to list. Invisible while everything teleported to station 1 (111), and immediately
visible once a player could move goods by hand.

`DockAsync` now ensures one. Docking is the moment a character gains access to a station's storage,
and the factory's own comment says auto-creation exists so renting storage is not a step between a
player and trading.

**Read-only first, decided 13 August.** Moving goods needs a selection model and a quantity
affordance and roughly doubles the work; seeing what you own and where is a real screen on its own,
and it is the half that is missing today.

**Transfer is drag between groups** — Joe's preference, 13 August — and is written as of 15 August,
awaiting its Blueprint half.

**Every line carries its container, headings included.** That is what makes a whole group a drop
target without a widget per group to drop onto, and it fell out of building rather than out of the
sketch. Grouping is keyed on inventory id rather than kind and station, because two hangars at one
station would otherwise merge and leave a drop with nowhere unambiguous to land.

`CanDrop` is pure and static so all four rules are testable without a mouse: cargo must be
draggable, the destination reachable, and — the one easy to get wrong — a drop back into the
container the goods are already in is refused. That would send the server a move from a place to
itself and redraw identically, which reads as the drop being lost.

**The quantity prompt belongs to the Blueprint.** C++ fires `OnQuantityRequested(Name, Max)` and
waits for `ConfirmQuantity` or `CancelQuantity`; how you ask for a number is a look rather than a
rule. Always asked for a stack rather than behind a modifier key, because a modifier is invisible
until somebody tells you about it — and the prompt arrives pre-filled, so moving everything is still
one keystroke. Instances skip it entirely and move whole.

**Opening `I` releases the mouse**, since dragging needs a cursor and the game holds it. Closing
gives it back only if opening was what took it: somebody who pressed `M` for their own reasons
should not have it snatched back.

**Distant hangars are listed and greyed, not hidden.** The API refuses transfers when the character
is not docked there (`RefuseIfNotPresentAsync`), so they are genuinely unusable from elsewhere — but
knowing that 1,480 ferrite is sitting two planets away is exactly the thing a hauling game wants a
player to feel, and hiding it would make the goods simply vanish.

Grouped by container, because that is the fact the screen exists to convey. `InventoryItemResponse`
already carries `kind` and `stationId`, so the grouping needs no API change. Stacks show a quantity
and instances show condition, kept apart for the reason ADR-0006 makes load-bearing: two lasers at
different condition are two things, and a quantity of 2 says they are one.

Blocks the useful half of 99.

Moving goods between a hangar and a ship hold works over HTTP and has no way to be asked for in game.
Hauling is M4's premise and is currently reachable only with curl.

Wants: what is in each container, drag or a pick-quantity affordance, and the refusals surfaced —
`not_docked` and `insufficient_items` already come back with reasons a screen could act on.

## 109 — Market screen

**Done 16 August.** Supersedes the workaround half of 105, which is now closed.

The book could only be seen for an item the player already held, because the fetch was keyed to their
selected holding. `GET /market/listings?stationId=&search=` now answers with the **whole tradeable
catalogue** — `Raw`, `Refined`, `Component`, `Consumable` — not just items somebody happens to be
trading, and the screen lists all of it with best ask, best bid, quantity for sale and the faction
guaranteed price. Selecting a row fetches its book into the existing panel.

**The catalogue is the whole catalogue on purpose.** Listing only what has orders is the smaller
query and was the obvious build, but it makes the market unusable in exactly the case a new economy
is always in: nothing is for sale, so nothing is listed, so nobody can place the **buy order** that
would tell a producer the demand exists. An empty market that cannot be seeded is a dead one. Ruled
out 16 August.

Two suggestions are offered when placing an order, and both are suggestions rather than defaults —
the price field is always typeable:

- **match market** — the current best ask or bid, present only when somebody is trading it
- **guaranteed** — the faction price, present only for goods a faction stands behind, and only when
  selling, because standing orders buy and never sell

An item with neither is priced by hand, which is the normal case for anything new.

**Ruled out: `Min`/`Max` over `Price.MinorUnits` in the EF query.** It compiles — the property is
behind a value converter — and then 500s at runtime. Aggregation is done in memory over the
station's open orders instead. Anything similar over a converted property will fail the same way.

**Ruled out: showing a missing price as `0.00 cr`.** Free and zero are different claims, and a market
that says an unpriced good is free is worse than one that says nothing. Missing renders `—`, and
quantity renders blank rather than `0`. `SpaceMMO.HUD.MarketNoPriceIsNotAZeroPrice` fails if the dash
ever collapses back into a formatted zero — verified by collapsing it, 16 August.

`economy-design.md` §7 already names price history as the source for this; not used yet.

**`H`, `N` and `B` are retired**, with their handlers, their bindings and their `DefaultInput.ini`
mappings. They cycled a holding, listed ten of it at a guessed price and bought the best ask — the
only way to reach a market before there was a screen. The catalogue replaced all three, and
`SellableHoldings`, `TryGetSelectedHolding` and `ListingPriceFor` went with them. Those keys are free.

**The book panel follows the catalogue selection, and nothing else.** It was fed by both that and the
player's selected holding, and the holding won on every two-second poll — so clicking a row fetched
the right book and had its heading rewritten with the old item's name a frame later. On screen that
read as the prices flashing and reverting. It also now distinguishes *loading* from *nobody is
trading this*, because rendering the previous item's orders under a new name is a price for the
wrong thing.

**Prices are typed as credits.** `ConfirmOrderInCredits` parses "20.00" exactly, digit by digit
rather than through a float. The conversion was the Widget Blueprint's job for exactly one playtest,
and the first order placed through it went in at a hundredth of the intended price — no error, a
plausible figure, real money. That order is what produced 119.

**The book is rows, not text.** Quantity and price have their own columns, and each resting order
carries a button labelled with what the *player* would be doing — `Buy 4` under SELLING, `Sell 100`
under BUYING. Taking one places the opposite side at that order's price for its remaining quantity:
it buys the **price**, not the order, because matching is price-time priority and somebody resting at
the same price who got there first fills instead. Same goods, same price.

**Your own rows show but cannot be taken.** The book carries an `IsYours` bool — a flag rather than a
name, decided 17 August: who placed an order is nobody's business, and the only thing the client
needs is whether taking it would be a self-trade. It is ownership-checked, so it cannot be used to
work out who owns what one order at a time. Without it, clicking Buy on your own ask places a buy
that cannot cross and simply rests — which is how an ask at 0.01 cr and a bid at 20.00 cr came to sit
on one book looking like a broken market.

`BuildMarketPanel` and the old `MarketRows` text panel are gone with it. The `bLoaded` distinction it
carried moved into `BuildBookRows` rather than being deleted: an empty book and an unanswered one
look identical and mean opposites, and two frames of "no market exists" for an actively traded item
is a conclusion a player would act on.

Follow-on: 116 (drag a stack onto the market to sell it) is still open.

## 110 — Menus

**Built 1 October, Widget Blueprints included. Playtested by Joe the same day:** sign-in lands on
character select, and Esc opens the menu (after the fix below). Not yet reported on: settings
actually applying, sign out from the Esc menu, and creating a character from the new character screen. Designed and agreed with Joe
on 30 September: everything below was shown as ASCII sketches and then as Higgsfield renders, and each
decision was Joe's. The menus are named in `DefaultGame.ini`; commenting those four lines out gives the
pre-110 behaviour back, which is also what any run without them sees.

Before 110: no main menu, no character select, no settings. A character was chosen with `-CharacterId=10`
on a command line, or by taking the first one on the account — and an account with none logged
"nothing to play as" and stopped there, which account 8 did on 30 September.

### Agreed shape

**Overlays, not a menu level** — the same arrangement 107's sign-in screen uses, for the reason it gives.

1. **Character select**, after sign-in: one row per character — name; race · faction; credits; and a
   grey "Last seen: <world>, <on foot | in the Shuttle>" line. Buttons **Play**, **New character**,
   **Sign out**. Replaces "the first character on the account". `-CharacterId=` and the credentials
   file stay as developer overrides, and an automated run with no screen keeps today's behaviour.
2. **New character**, from select, or shown straight away for an account with none: a **Name** field
   (3–20 characters, the server's rule) and a **Race** list of four rows, each "Race — Faction — home
   world X" with a swatch of that world's palette. The server's refusal shown verbatim in red under the
   list ("That character name is taken."). **Back**, **Create**.
3. **Esc menu**, in game, over the world, which keeps running: **Resume**, **Settings**, **Sign out**,
   **Quit game**.
4. **Settings**: **Mouse sensitivity** (slider), **Invert look**, **Window mode**, **Resolution**,
   **Graphics quality** (one preset over Unreal's scalability groups). **Back**, **Apply**.

### Decided by Joe, 30 September

- **No character deletion.** The server has no endpoint, and what happens to a deleted character's
  ships, items and orders is its own question. A task of its own when wanted.
- **Faction names are final: Humanity United (A) and Tusk and Thorn (B)** — design bible §1. Display
  names; the stored values stay `A` / `B`.
- **Show the home world** on the creation screen, though new characters still start at the Capital
  until 145. It is what the race is, and the screen stays right when 145 lands.
- **Switch character deferred.** Sign out already gets there through the login and select screens;
  switching in place means tearing down and re-claiming a pawn on a dedicated server.
- **All four settings in.** No audio: there is no sound yet.

### The style: the new-character render, applied to all four

Joe picked it from four renders that disagreed with each other; this is the menu style guide until a
fuller one exists.

- **Text:** one plain, rounded sans-serif. Primary text white, secondary muted grey.
- **Panels:** dark translucent glass, thin hairline border, corner brackets.
- **Selection:** a white-to-ice-blue outline with a soft glow. Not a world colour.
- **Buttons:** one corner clipped. Back bottom-left, the primary action bottom-right.
- **Colour:** red for errors only. World colours appear as content — the race swatches — never as UI
  chrome.
- **Backdrop:** the live world, darkened and blurred.

### The renders, and where they were

`docs/wip/110-menus/` held the four Higgsfield renders and the prompt that made each, named by screen,
with the style reference as `2-new-character-STYLE-REFERENCE.png`. The folder was git-ignored
(`docs/wip/` is for working material a task is built against) and **was deleted on 1 October** at Joe's
request, once the Blueprints existed — so the renders are gone for good, and everything decided from
them is the text above. Made with Nano Banana Pro: GPT Image 2.5 needs a paid Higgsfield plan.

### Still open for the build

- **"Last seen"** — done on the server, 1 October. It did need an addition: the character list now
  carries `lastSeenWorld` (the body whose *surface* was nearest the last recorded position — measuring
  centres names a small moon over the planet a pilot was skimming, and a test pins that),
  `lastSeenFlying`, and `lastSeenShip` (the owned hull they were sitting in; null while flying the
  unowned prop ship, which is why the flag travels too). Worked out on each read, not stored.
- **Race and faction names come from the server** — `GET /world/races`, unauthenticated, from
  `Races.DisplayName` and `Factions.DisplayName`, with each race's home world by key and name. The
  client keeps no copy, so a renamed faction cannot go stale on one side.
- **Widget Blueprints are Joe's**, as with 107's sign-in screen and 160's `StationText`: each screen is a
  C++ class with named parts, and the layout is authored in the editor against that list.

### Decided by Joe, 1 October (asked while building)

- **Create plays the new character straight away**, rather than returning to select.
- **A character who has never played reads "Not played yet"** on its grey line.
- **Esc closes an open screen first** (inventory, station, skills), and opens the menu when none is.
- **Sign out reloads**: the session is forgotten and the map reopened (standalone) or the server
  reconnected (dedicated), which records where the character was on the way out, exactly as quitting
  does. Chosen over an in-place swap, which stays deferred.

### What was built, and the parts each Blueprint needs

Every part is optional and found by name; buttons are bound in C++, so no graph wiring is needed. Name
each Blueprint in `DefaultGame.ini` under `[/Script/SpaceMMOBackend.SpaceMMOHudSettings]` as
`CharacterSelectScreen=`, `NewCharacterScreen=`, `EscapeMenu=`, `SettingsScreen=`. Each screen logs
`Menus: showing <menu>` when shown, and the HUD log line says whether each widget was created.

| Screen (parent class) | Parts |
|---|---|
| Character select (`SpaceMMOCharacterSelectScreen`) | `CharacterRows` (panel), `PlayButton`, `NewCharacterButton`, `SignOutButton`; set `RowClass` in Class Defaults |
| Its row (`SpaceMMOCharacterRow`) | `NameText`, `LineageText`, `CreditsText`, `LastSeenText`, `SelectButton` (covers the row), `SelectionFrame` (the ice-blue outline; shown only when selected) |
| New character (`SpaceMMONewCharacterScreen`) | `NameBox` (editable text box), `RaceRows` (panel), `FailureText` (the red line), `BackButton`, `CreateButton`; set `RaceRowClass` |
| Its row (`SpaceMMORaceRow`) | `SummaryText` (the whole agreed line) or `RaceText` + `FactionText` + `HomeWorldText`; `LowSwatch`, `HighSwatch`, `RockSwatch` (images, tinted); `SelectButton`, `SelectionFrame` |
| Esc menu (`SpaceMMOEscapeMenu`) | `ResumeButton`, `SettingsButton`, `SignOutButton`, `QuitButton` |
| Settings (`SpaceMMOSettingsScreen`) | `SensitivitySlider`, `SensitivityText`, `InvertLookCheck`, `WindowModeCombo`, `ResolutionCombo`, `QualityCombo` (string combo boxes, filled in C++), `BackButton`, `ApplyButton` |

- **Settings live in Unreal's own `GameUserSettings.ini`**, through `USpaceMMOUserSettings`, a subclass
  named by `GameUserSettingsClassName` in `DefaultEngine.ini`. Sensitivity is a log slider, 0.25x–4x
  with 1x in the middle; invert is vertical only. Both apply in the four mouse handlers (walk turn and
  look, ship pitch and yaw), including the orbit camera. Apply logs `Settings applied: ...` with what
  was actually set; "Custom" quality is left alone rather than flattened.
- **Validation refusals now read as their message.** The client showed a 400's title, "One or more
  validation errors occurred.", for anything refused by a validation problem; it now reads the first
  field message, so a short name says "Name must be between 3 and 20 characters." That fix is
  everywhere, not only on this screen.
- **Esc in the editor's Play-in-Editor stops PIE** before the game hears it. Test the Esc menu in
  standalone, or rebind PIE's stop key.
- **Not done:** character deletion and in-place switching (deferred, above); audio settings (no sound).
- **`docs/wip/110-menus/` was deleted on 1 October** (see "The renders, and where they were").

### The Blueprints are built by code (Joe, 1 October)

Joe asked for the Blueprints to be made rather than authored by hand. The editor's MCP server exposed
only a skills toolset; the engine's `UMGToolSet` plugin can create and name widgets but cannot set a
single property (its own docs defer that to an `ObjectTools` toolset this engine does not have), so it
would have produced unstyled skeletons. Instead `USpaceMMOBuildMenusCommandlet`, in SpaceMMOAuthoring,
builds all six into `/Game/UI/Menus/` from the style guide above:

    UnrealEditor-Cmd.exe client\SpaceMMO.uproject -run=SpaceMMOAuthoring.SpaceMMOBuildMenus [-Force]

- **It never overwrites without `-Force`**, so edits Joe makes in the designer are safe from a rerun.
  The module prefix and running from PowerShell are both required; its header says why.
- **It checks what it built**: every `BindWidgetOptional` part the C++ declares must be in the tree with
  a compatible class (the race row leaves `SummaryText` out on purpose, for the two-colour line), and the
  row classes must be set. Its first run caught exactly that omission before it was listed.
- **Looked at, rendered, not just compiled.** `SpaceMMOShowMenu Select|New|Esc|Settings|None` is a console
  command that opens a menu without signing in. All four screens were captured in a rendered run, and New
  character again against the real API (races, faction names, home worlds and palette swatches all from
  the server). That pass found and fixed the engine-grey combo boxes and checkbox on Settings, and
  "home world Grimhold" running into its swatches.
- **Not yet seen: a populated character row.** Joe's remembered session had expired, and signing in
  through the credentials file claims a character — a write the look check was agreed not to make.
- **Esc did nothing in Joe's first playtest (1 October), and the menu was not the cause.**
  `WBP_InventoryScreen` and `WBP_StationOverlay` have Enter and Escape key events in their graphs, for
  their quantity and order prompts. A widget registers such events on construction and keeps them while
  collapsed, above the player controller, so those two screens held Escape (and Enter) for the whole
  game. Ruled out on the way, by probe rather than by reading: the key mapping (loaded, with Escape in
  it), Slate and the console (the viewport received both press and release), and Escape's key flags.
  The input stack logged when Escape arrived named the two widgets. `USpaceMMOPairedPanel` now registers
  its Blueprint's key events only while the panel shows with its prompt open, and logs `takes` /
  `releases its prompt's keys` when that changes; Esc logs `Menus: Esc pressed (...)` with the state it
  decides on. Checked by posting I, Esc, Esc to a game window: the first Esc saw the inventory open, the
  second saw it closed. **Any future widget with key events in its graph has the same problem** unless
  it derives from the paired panel or handles this itself.
- **Approximations of the render:** the cut corner on buttons is a rounded corner (Slate's rounded box
  rounds rather than chamfers), the font is the engine's Roboto until a rounded sans is chosen, and the
  selection glow is two outlines rather than a true blur.

## 105 — You can only see the book for something you already own

**Closed 16 August by 109.** Decided 13 August: a station's market screen shows everything for sale
there, and has a search. Both halves, not one or the other — browsing answers "what is there?",
search answers "who has the thing I came for?", and a market with only one of them fails whichever
question the player actually arrived with.

That rules out the third option below (listing only what the station has asks for) as the whole
answer. It did not survive as the browsing view either: 109 lists the whole tradeable catalogue,
because a station with no orders yet would otherwise show an empty screen nobody could seed a buy
order from.

Found by playtest, 12 August.

Player A listed ferrite ore; player B saw `asks: none  bids: none` until B docked at the trading hub
and cycled their holdings, at which point it appeared.

The station half of that is by design and worth keeping — a market is a place, and ADR-0008 makes
being at it what entitles you to use it. The **item** half is not designed, it is a side effect:
`RefreshBook` fetches for `(DockedStationId(), Selected.ItemDefId)`, and the selection comes from
`TryGetSelectedHolding` — the player's own inventory. So the only books reachable are for things
already held.

That is backwards for a buyer. Somebody who wants ferrite and has none cannot see that any is for
sale, cannot see the price, and has no way to discover the market exists for that item — in a game
whose entire premise is that every tradeable good was made by another player.

Not urgent, and deliberately not fixed on the spot: it needs a decision about what a station's market
screen actually is. Browsing the whole book at a station is one answer; searching by item is another;
listing what the station has any asks for at all is a third and probably the smallest.

---

# M6 — combat

Added 12 August, from `docs/design-bible.md` §2 and ADRs 0006, 0008 and 0009. **The roadmap had no
combat milestone at all**, while the design bible defines eight combat and pilot skills, explicitly
defers `constitution` and `stamina` XP "to the combat milestone", and three accepted ADRs describe
who may shoot whom, what a security zone means and what dying costs. Rules were decided; nothing to
shoot with was ever scheduled.

Nothing here is started. The tasks below are derived from those documents rather than recovered from
any list, and each says which document it comes from so the next reader can check rather than trust.

## 101 — Seed the combat and pilot skills

**Stamina built 25 October and passed Joe's playtest the same day (below), which is 195's stage 2. The pilot
skills and the rest of the crafting tree stay unseeded until something awards them**, as this task always said.

`data/skills/core.json` holds five skills — gathering, mining, refining, toolcrafting, shipcrafting
— and the design bible §2 defines eight more that do not exist anywhere: `guns`, `melee`,
`constitution`, `stamina`, `ship_handling`, `lasers`, `missiles`, `warp`. Also missing from the
crafting tree: `armorcrafting`, `weaponcrafting`, `electronics`, `construction`.

Cheap in itself — the skill system, XP curve and awarding all work — but blocked behind 102 for the
two that have no XP source, and pointless before there is an action that awards the rest.

**Changed 14 October:** Joe's combat notes replace `guns` and `melee` with a skill per weapon, on foot and
in ships (design-bible §2, "Weapon skills"; task 192). Which skills to seed now waits on 192's weapon
list; `constitution` and `stamina` still wait on 102.

**Changed 16 October:** 102 is decided ([ADR-0017](adr/0017-the-scale-of-health-damage-and-stamina.md)),
so nothing here waits on a decision any more. Seed with the first things that award them: the Laser Rifle's
skill, `weaponcrafting` and `constitution` with the first weapon (194), `stamina` with its pool (195).
**`laser_rifle`, `weaponcrafting` and `constitution` were seeded by 194 the same day.**

### Stamina, built 25 October
Joe chose 101 next on 24 October. What was left of it with anything to award it was `stamina`; `ship_handling`,
`warp`, the ship weapons (192), `armorcrafting` and `construction` have no action yet, and seeding them would put
skills on the skills screen that cannot move.
- **The rules** (`StaminaPool`, Domain): the pool is 100 at level 1 to 150 at 99, linear and rounded as health is
  (ADR-0017); XP is the points spent times the skill's rate per hundred, rounded half up.
- **The rate is content**: `pool.xpPerHundredSpent` on the `stamina` skill in `data/skills/core.json`, carried to a
  new `skills.xp_per_hundred_stamina_spent` column (migration `StaminaSkill`). **100, one XP a point, chosen by
  Claude** as ADR-0017 gives none: sprinting without a break earns 36,000 an hour, so ordinary play should reach 70
  in something like 70–100 hours, beside a weapon's 50 hours of fighting. Unmeasured; a content number to set
  against real play, as the sprint drain was. The validator holds only `stamina` to a pool block, in Combat, earning
  something.
- **The API**: `GET /combat/{id}` says `maxStamina`; `POST /combat/stamina` (service only, as hits are) takes whole
  points spent, awards the XP under the character's lock, and answers with the level and the pool. More than
  10,000 in one report is refused, as a counting bug rather than a cheat (the server is the only caller).
- **The game server**: the walk model counts every point that actually leaves the pool (`FWalkState::StaminaSpent`:
  sprint at empty adds nothing, a refused dodge nothing); the combat component reports the whole points every 30 s,
  one report at a time, counting them as reported once sent and taking them back if the report fails, and reports
  the rest when the pawn ends. The pool's size comes from the status on joining and from each report's answer, and
  travels to the clients in the net state, so the owner predicts with the server's size.
- **No new interface.** Stamina appears on the skills screen as content, as every skill does; combat XP shows no
  message, so neither does this. The bar's number reads "/ 101" and so on as the pool grows.

**Verified, and how** (25 October):
- Suites: Domain 580 (21 new: the pool's size at 1, 2, 50, 70 and 99 and clamped outside; XP rounding; the validator's
  five cases), Data 327 (7 new), API 126 (5 new), client 350 (4 new), against builds that said `Result: Succeeded`.
- **Against real values:** the loader test reads the rate from the authored pack, not a restated 100; the client
  parses the API's own answers, captured from `CombatEndpointTests` (which writes them to its test output), and its
  request body is pinned to what that test posts. A status from before this change still parses, as a pool of 0,
  which the pawn ignores.
- **Broken on purpose, each failing its own test and nothing else:** the character's lock taken out (10 to 20 of 101
  points lost, three runs of three); the loader not carrying the rate (null); the pool's size not set on the pawn
  (100 where 125, and a hop leaving 75); the report rounding rather than flooring (138 where 137). **Sprint counting
  the drain asked for rather than what left the pool passed the first version of its test**, because a full hundred
  empties in a whole number of frames, so the clamp never cut a frame short; the test now also sprints from 50.05,
  and fails that (50.17).
- **Seeded** into Joe's database on 25 October: migration `StaminaSkill` applied, `stamina` in Combat at 100.
- **Seen once and not explained:** a first full API run failed five tests in `AccountAndCharacterTests` (not touched
  here, `Health_reports_ok` among them) while an editor build was compiling beside it; the one rerun alone and the
  full rerun passed, and the messages were not kept. If it comes back, keep the output. **It came back with 196,
  was explained and fixed**: a consequence of 202's move, written up there.

**Joe's playtest, 25 October: passed.** "Tested, things look good." The staged server's log has the reports arriving
every 30 s while sprinting and rolling, and character 11 reaching level 2 and its pool 101 (`Stamina: character 11
spent 45, earning 45 XP: level 2, a pool of 101.`).

**Not verified by anything but a playtest:** the 30 s reports arriving (`Stamina: character N spent X, earning Y XP`
in the server log), the skills screen showing Stamina, the bar's maximum rising as it levels, and the owner's
prediction agreeing with the server about a pool bigger than 100 (a mismatch would show as the bar jumping back).

## 102 — Decide where `constitution` and `stamina` XP comes from

**Decided 16 October by Joe, in [ADR-0017](adr/0017-the-scale-of-health-damage-and-stamina.md).**
Constitution earns a third of every combat XP award, on top; it is even across weapons because weapon XP
already is, which answers the normalisation worry below. Stamina earns XP for stamina spent. Health runs
from 1,000 to 2,000, the stamina pool from 100 to 150. Building it is 101's seeding, 194 and 195.

Design bible §2 named this as open: they "are pools, not activities, so they need a defined XP source
before they're implemented — most likely awarded passively alongside combat actions, as RuneScape
does with Hitpoints."

That parenthetical is a proposal, not a decision, and it has consequences worth choosing
deliberately: passive award ties health progression to whichever combat skill a player uses, which
means a pure-melee character and a pure-guns character level constitution at different rates unless
the rate is normalised. Worth settling before 101 seeds the rows, because changing an XP source after
players have XP is a migration and an apology.

## 103 — Make death and insurance real

**Decided 16 October: [ADR-0016](adr/0016-death-costs-materials-and-gear-wears.md), superseding ADR-0006.
Done: built 19 October, merged into main 20 October (`16aa12f`) with the `DeathCosts` migration applied, and
passed Joe's two-client playtest** (reported 24 October as "Played, all passed", the whole checklist below). ADR-0006 was accepted and entirely inert; what is below was written before the decision and is
kept as its context.

Cause-based loot destruction and acquisition-value insurance are implemented in `SpaceMMO.Domain`
and covered by tests, and nothing can currently die. The rules also cannot bite while everything a
player owns lives in a station hangar — the enum comments describe what is lost from a ship's hold
and what is carried into on-foot combat, and neither container is reachable until 99 lands a client
affordance.

So this is blocked on M4 rather than on combat: the interesting half of dying is what it costs, and
that requires goods to be somewhere they can be lost.

### Joe is rethinking what death costs, 15 October

*"I'm also starting to re-think gear loss on death- maybe we restrict that to something like only
materials are lost, but weapons, ships, etc are kept. Something we should revisit as we keep building out
combat, insurance, death, etc."* **A direction to revisit, not a decision:** ADR-0006 stands until
something supersedes it. What it would touch, written down so the revisit starts from it:

- **Insurance has nothing to insure.** ADR-0006's insurance covers hulls only; if ships are kept, it goes,
  and with it the acquisition-value machinery built to stop insurance fraud (cost basis exists for it).
- **PvP keeps a stake through cargo.** Materials in a hold or a pack are still lost, so hauling stays
  risky and raiding stays worth it (ADR-0008); a raider just cannot take the ship.
- **Demand for crafted gear.** If weapons and ships are never lost, each player needs one of each and the
  crafters' market dries up; EconSim measured loss as the standing source of demand. Something else would
  have to consume gear: wear and repair, upgrades, or new tiers.
- **A middle already in the design**: ADR-0006's three outcomes include *damaged*. Gear could survive
  death damaged rather than destroyed, so dying costs a repair (design-bible §10, the repair loop) rather
  than the item, and materials are lost outright.

### Decided by Joe, 16 October

Recorded in ADR-0016, each offered against alternatives: **only materials are lost** (stackables carried,
and the hold's if the ship went down); **half drops** in a container anyone may loot for 10 minutes and
**half is destroyed**; what is kept — worn gear, weapons, the ship — **loses 10% condition**, and at 0 is
broken until repaired; **repairs restore condition but lower the maximum** (196); **you respawn at the
station you last docked at**, a ship that went down put away in its hangar; **dying at a station costs
nothing**; **insurance is retired**.

### What building it means

- A death on the server, from damage (194), with its cause and where it happened.
- The materials split: half of each stack destroyed, half into a lootable container in the world for 10
  minutes. The container is new: a world actor, its contents server-side, opened like a deposit.
- 10% condition off everything equipped (193's slots) and off the ship if it went down.
- Respawn at the last docked station, on foot; the ship put away in that station's hangar.
- Retiring `SpaceMMO.Domain.Loss`'s resolver and rule table, built to ADR-0006's cause table and never
  called, rather than leaving them to look like the rule; and revisiting the death record in
  `Entities/Ledger.cs`, whose seed was for that resolver's rolls.
- **Open (ADR-0016):** what a disabled ship gives up when it is not destroyed, and whether faction space
  keeps a defended player's drop from third parties.

### Decided by Joe, 19 October: how it looks

Each offered against alternatives, Claude's suggestion first:

- **The dropped container is a crate with a light beam**: a 0.6 m dark crate with an amber band, a metre
  beside the body, and a thin amber beam about 15 m tall so it can be found from a distance on a corpse run,
  fading over its last minute. Seen by everyone. Offered against the crate alone, and a satchel by the body.
- **E opens a loot window** beside the inventory, the way the station screen opens: who dropped it and the
  time left, a row per material, a **Take all** button, and a row double-clicked or dragged to take only that.
  A prompt over the crate says what it is and "[E] open". Offered against E taking everything that fits at once.
- **The death panel lists what was lost**: a table of each material, how many dropped and how many were
  destroyed, then each worn item's condition before and after. "You carried no materials." when there were
  none; "You died at a station: nothing was lost." when docked. Offered against a one-line total.
- **An odd stack's extra unit drops** rather than being destroyed: 5 ore is 3 dropped and 2 destroyed, and a
  single unit drops. Offered against rounding toward the sink, as money does.

```
DROPPED BY AYLA1204   9:12 |  INVENTORY
-------------------------- |  POCKETS   3.2 / 6 m³
Ferrite Ore            5   |  Scrap Alloy      10
Structural Plate       3   |  ...
      [ Take all ]         |

             KILLED BY ORENTHAL

LOST                       DROPPED  DESTROYED
Ferrite Ore                   5         5
Structural Plate              3         3
Dropped where you fell for 10 minutes.
Anyone can take it.

WORN GEAR  -10 condition
Laser Rifle               100 -> 90
Crude Mining Laser         70 -> 60

You'll come back at the station you last docked at.
                [ Respawn ]
```

### Built, 19 October: the server

- **The kill only records the death** (`DeathCostService.RecordDeath`, one call in `HitAsync`'s kill branch, added
  to the save the hit makes anyway): no round trip under the pair's lock, so a killing hit holds it as long as any
  other (198's `A_hit_holds_the_lock_for_one_read_its_save_and_its_commit` covers a kill and still counts three).
  Docked at the time, the cause is `PersonalCombatStation`, which costs nothing.
- **The costs are taken after the lock**, by `POST /combat/deaths` `{characterId, x, y, z}`: the game server says
  where the body fell, and `DeathCostService.ApplyAsync` locks the dead character's row (as gathering, industry and
  the market do), takes every carried material, puts the dropped half in a container at that position for ten
  minutes, records each material's dropped and destroyed counts (`death_losses`, the sink EconSim will want), and
  takes 10 condition off everything worn. It answers with the table the death panel shows and the container for
  the game server to place. A death is costed once (`death_records.costs_applied_at`).
- **No death goes free**: `/combat/respawn` costs any death still owed first, at the character's last recorded
  whereabouts, for a game server that crashed or whose call failed.
- **Looting**: `GET /combat/containers` (the live ones, for a game server starting up) and
  `POST /combat/containers/{id}/loot` `{characterId, items?}` -- the stacks named, or all, as much of each as fits
  in the pockets, the rest left lying. The container's row is locked, so two looters never take the same ore. A
  looter gets the goods at no cost; the owner taking their own back gets their cost basis back. Refusals: `gone`
  (expired, emptied), `dead`, `no_room`, `not_there`.
- Pure rules in `SpaceMMO.Domain.Loss.DeathCosts`: the split, the wear, the station rule, the share of cost basis.
- Migration `DeathCosts`: the three tables, `costs_applied_at`, and **every death before it marked settled** -- the
  dev database holds the deaths of 194's and 198's fights, and left owing, each character's next respawn would have
  taken their pockets for a fight long over.

**ADR-0006's code, removed**: `DeathResolver`, `DeathRuleTable`, `OutcomeWeights`, `LootOutcome`, `DeathItem`,
`ResolvedItem`, `Insurance` and `InsuranceTier`, their tests, the `InsurancePolicy` entity and its table, the
`InsurancePayout` and `InsurancePremium` ledger reasons (never written; 1 and 15 are not to be reused), and the death
record's resolution seed. **Kept**: `DeathCause`, which the record still carries; `StableHash` and `SplitMix64`,
which EconSim uses; `acquisition_value`, as ADR-0016 says.

**Not reachable yet:** a ship's hold lost with the ship, and a ship's wear, need a ship that can go down; nothing
can shoot one.

**Verified:** Domain 559, Data 320, API 121. **Broken on purpose, each failing its own test and nothing else**: the
kill settling its costs at once; an odd stack's extra unit sent to the sink; no wear; a docked death costed; a
looter given the owner's cost basis; the pockets' room ignored; expiry ignored; the dead allowed to loot; the
container's row lock dropped (two looters at once); the dropped half carrying no cost basis; the respawn's fallback
finding no position; the respawn endpoint not costing; the position's axes swapped on the wire; the loot endpoint
open to anyone. The first run of those plants was void and is not counted: a restored file kept its old timestamp,
the build skipped it, and one plant rode along into the next seven runs.

### Built, 19 October: the game server and client

- **Costing a death** (`USpaceMMOLootSubsystem::CostDeath`): when a hit kills, the dedicated server puts the crate a
  metre to the body's right, on the height function's ground (`ASpaceMMOLootCrateActor::BesideTheBody`), and asks
  `/combat/deaths`. The answer spawns the crate and goes to the dead player (`USpaceMMOLootComponent`'s
  `ClientDeathCosts`), whose inventory is refreshed; Weapon 1 is read again, since it may have broken.
- **A respawn waits for its death to be costed**: otherwise the API would cost it itself, at the last whereabouts,
  with no crate placed and nothing on the panel. After a respawn the server fetches the live crates again, so a crate
  the respawn's fallback made is put in the world. A server starting up fetches them too.
- **The crate** (`ASpaceMMOLootCrateActor`): spawned by the server and replicated -- unlike a deposit, it is a fact
  only the server learns -- with its system position, up, expiry on the server's clock, and contents; each machine
  places it from its own render origin, never from a replicated transform. Engine shapes: a 0.6 m dark cube, an
  amber glowing band, a 15 m amber beam that fades and thins over the last minute. The server destroys it when the
  API says it is empty or gone, or when its time is up.
- **E**: the nearer of a crate and a deposit in reach (5 m for a crate) takes it (`CrateTakesE`); on a crate it opens
  `WBP_LootScreen` beside the inventory, opening the inventory if it was closed and closing it again with the window.
  The deposit prompt stands aside while a crate takes E, and `WBP_LootPrompt` floats over the crate.
- **Taking**: Take all, a row double-clicked, or a row dragged onto the pockets (only the pockets light) go through
  the server (`ServerLoot`), which checks the crate is within reach of where it has the character before asking the
  API. "Took 3 Structural Plate", or "No room in your pockets", afterwards. The window redraws from the replicated
  crate, so stacks taken by somebody else leave it, and it closes when the crate is gone, out of reach, or its
  reader dies.
- **The death panel's table** is built at run time into the panel's existing box (`ShowDeathLines`), so
  `WBP_CombatHud.uasset` is unchanged: a binary asset changed on two branches cannot be merged. The three new
  Blueprints are built by `SpaceMMOBuildMenus`.
- `scripts/tests.ps1` runs the project beside it, not the main checkout's: from a worktree it tested whatever the
  main checkout last built.
- `SpaceMMOLookPanels Crate [far|fading] shot`, `Loot shot`, and `Dead shot` now with a sample of what a death cost.

### Two faults the first render found, neither of which any test could have

- **The glow ignored its colour, on the crate and on 194's bolt.** The crate's band and beam rendered a flat grey,
  measured off the capture at (151, 151, 150): not a washed-out amber, which would read yellow-white. The log said the
  colour was set on the material instance. Two experiments with the material's other parameter changed nothing;
  reading the asset with the editor's Python ended it: `M_SimpleGlow`'s `Color` and `Custom Prim Switch` are both
  **custom primitive data** (indices 1-4 and 0), so a material instance's `SetVectorParameterValue` is ignored
  without a word, and at the switch's 0 the emissive is the particle colour, white on a mesh. **The bolt (194) set its
  red-orange the same way and has drawn grey-white since 16 October.** Both now go through `SpaceMMOGlow`, which writes
  the part's custom primitive data; the beam measures (241, 201, 78), amber, and fading at 30 s left (139, 83, 14).
  `SpaceMMO.Glow.TheColourGoesWhereTheMaterialReadsIt` reads the parameters' indices out of the loaded asset and what a
  part holds once it glows.
- **No looting in a standalone game.** The loot component was attached only to pawns spawned after the world began
  play; a standalone game's pawn exists before that, so the first look had no prompt over the crate and no table on
  the death panel. The deposits' subsystem already covered both cases, with a comment saying so. On a dedicated server
  players join later, so a two-client playtest would not have shown it. `Loot: attached to ...` is logged now, and the
  look harness says when there is no component to report a death on.
- And the look harness's own second call (2.5 s in) dropped the `far` and `fading` words, so all three crate captures
  were the plain one until it passed them on.

### Verified, and how

- Suites: Domain 559, Data 320, API 121; client 336 (`scripts/tests.bat SpaceMMO 336`, from this worktree), against a
  build that said `Result: Succeeded`. **Then with main merged in** (195's stamina and dodge, which met this in the combat
  HUD; both sides kept): client 346, which is 195's 337 and these 9, against a build with every file in its unity blob
  (below). The death panel rendered again over 195's rebuilt `WBP_CombatHud`, the stamina bar under it.
- **A fault only a committed file shows.** The first build after the merge failed: committed files go into Unreal's unity
  blobs, and `SpaceMMODeathWire.cpp`'s file-local `ParseObject` and `ReadInt64` met the protocol file's in one
  translation unit. Every earlier build had compiled the new files alone, because uncommitted files sit in the
  adaptive build's working set outside the blobs -- so it would have failed first in the main checkout, after a merge.
  The new files' helpers have names of their own now (the crate's `MeshUnits` and `MakePart` were the bolt's too), and
  the check is a build with `-DisableAdaptiveUnity`, which puts every file in its blob as a later build will.
- **The client parses the API's own JSON**, captured from `DeathEndpointTests` (which writes each answer to its test
  output): a death costed, one already costed, the live crates, a stack taken with ore left, the last taken, and a
  crate gone. **The API test posts the client's exact bodies** (`MakeDeathBody`'s nine places, `MakeLootBody`'s stack
  and style number), which the client's own test pins to the same strings.
- **Broken on purpose, each failing its own test and nothing else** (client, each build checked for having compiled
  the planted file): E going to the farther of a crate and a rock; a stack sent by the style it shows rather than its
  stack's; a stack's style read from the shown style; the crate's note shown when nothing dropped; the crate not let
  down onto the height function's ground; every inventory line taking loot rather than the pockets; the beam fading
  over two minutes; the time rounding down; the glow's colour written at the wrong index; nothing written to the part,
  as the bolt did.
- **Rendered** (`SpaceMMOLookPanels`, rendered, `-BackendUrl=http://localhost:9`): the crate with its band, beam and
  prompt (`LookPanels_Crate.png`); from 22 m, beam in view and no prompt (`Crate_far`); at 0:30 with the beam dimmed
  (`Crate_fading`); the window beside the inventory (`Loot`); the death panel's table (`Dead`). Each matches the mock
  Joe approved, but for the worn gear's heading, which the panels' heading style sets in capitals ("−10 CONDITION").
- **The dedicated-server target was not compiled here.** From a fresh worktree it is a monolithic build of 1,013
  actions, engine included, and holds the build mutex every other session's build waits on for most of an hour; it
  was stopped at 136. It compiles incrementally in the main checkout after the merge, before the re-cook. The one
  editor-only call found by reading was taken out: the table's first version used `InsertChildAt`, which exists only
  in the editor.

**Not verified by anything but a two-client playtest:** a kill costing the death and the crate appearing on both
screens where the body fell; the panel's table arriving after the fall; E opening the crate, Take all, a double-click
and a drag onto the pockets; a crate emptying and vanishing on both screens; somebody else taking from it while the
window is open; respawning before the costs arrive; the crate fading and going at ten minutes; a crate surviving a
server restart; the bolt in its red-orange.

### Playtesting it

**Merged 20 October** on Joe's say-so, as a fast-forward to `16aa12f` (the playtest scripts run the main checkout's
staged server). `--seed` then applied the `DeathCosts` migration and marked the six earlier deaths settled; the
editor and the server were built and the dedicated server re-cooked. **The server target compiled** (all three
`SpaceMMOBackend` blobs and `SpaceMMOCore`, so the new files in their unity blobs), which the worktree never did;
the cook had 0 errors, `check-staged-server.ps1` passed, and the client suite in main passed 346. Restart the API with `scripts/api.bat` before
playing: one already running is the code from before the merge, which costs no death and drops no crate.

Two characters of different factions, one carrying materials (ore and plate), both with a rifle in Weapon 1, on the
local's homeworld, as in 194.

1. **Kill the carrier.** Look for: the body falls (201), and a crate with an amber band and beam appears a metre to its
   right on both screens. The dead player's panel lists each material with dropped and destroyed counts (an odd stack's
   extra unit dropped), then each worn item 100 → 90. *How it fails:* no crate on either screen -- read the server log
   for `Loot: costing the death` and `the death of character N cost`, and `Api.log` for `/combat/deaths`; no table --
   `Loot: this death cost` in the dead client's log.
2. **Inventory and equipment on the dead player**: the materials are gone from the pockets, the rifle and laser show
   ten less condition. A spare laser carried in the pockets is still there, unworn.
3. **The killer walks to the crate**: the prompt "DROPPED BY ..., 9:xx" over it, and E opens the window beside the
   inventory. **Double-click one stack**: only that is taken ("Took 3 Structural Plate"), and it leaves the window on
   both players' screens if the other has it open. **Drag a stack onto the pockets**: only the pockets light; dropping
   on the hold does nothing. **Take all with the pockets nearly full**: what fits is taken, the rest stays. *How it
   fails:* "Too far away to take from" standing at it means the server's position and the client's disagree -- read
   `Loot: character N asked for a crate X m away`.
4. **Respawn the dead player and run back** before ten minutes: their own goods come back to them.
5. **Leave one crate alone**: the beam dims over its last minute and the crate goes at 0:00 on both screens.
6. **Die docked at a station**: the panel says nothing was lost; nothing drops.
7. **A shot's bolt** is red-orange now, not grey-white.

## 104 — Pairwise aggression and security zones

**Faction space built 14 October; the attack record built 16 October by 194**, with the first weapon:
`attack_records`, one row a pair and direction, written on every attack the rules allow and read as "when did my
target last attack me". ADR-0008 and ADR-0009 are
accepted; the rule was built in August, and its numbers now fit the system (below).

ADR-0009 settles the rule — aggression is pairwise, faction space is defended rather than hunted —
and ADR-0008 sets what a security zone means for who may attack whom. `SecurityLevel` already exists
on systems and bodies and is seeded, so the data is there and nothing reads it for anything but
display.

Worth doing early in the milestone rather than late: it decides where combat may happen at all, and
building weapons first would mean tuning them in a world with no rules about where they may be
fired.

### What was already there, found 14 October

**The rule exists.** `Pvp.CanAttack` and `FactionSpace` (`SpaceMMO.Domain/Combat`) were built with
ADR-0009 in August (`f29d0aa`), with twelve tests: friendly fire, the anchorage, the contested ring,
locals against intruders, retaliation and its expiry, protection. "Unimplemented" above was wrong.

**Its numbers described no system that exists.** `FactionSpace` defaulted to a capital at the origin, a
500 km anchorage, a 2,000 km contested ring and a divide along +X. In `origin.json` the Capital is at
(60, 0, 0) and every body lies within 251 km of the origin, so the whole system was anchorage and nobody
could have attacked anybody anywhere. Shrinking the radii would not have saved it: the +X divide put
Terra in Faction B's half and Verdance in A's. Every test passed, because every test built its own
geometry. Found by measuring the authored positions against the defaults, not by any test.

### Decided by Joe, 14 October

- **Anchorage: 40 km** from the Capital's centre, covering it, its orbit and Deepdock (33 km out).
- **Contested ring out to 120 km.** A homeworld run is then about 45 km of the runner's own faction's
  space, 80 km contested, then the anchorage. Homeworlds sit 184–224 km from the Capital.
- **The divide fitted to the planets**: the plane through the Capital that leaves each homeworld
  furthest on its own side, at least 49 km, more than twice a planet's drawn 20 km radius. Authored in
  `origin.json`, and checked so a moved planet cannot quietly change sides.
- **The attack record waits for weapons.** ADR-0009's per-pair timestamp arrives with the first weapon
  that fires; 104 makes faction space real and checked.

### Built, 14 October

- **`factionSpace` in `data/universe/origin.json`**: the Capital body, 40 km, 120 km, the fitted divide
  `[-0.398, -0.37, -0.839]` and 300 s, with a comment saying where each number came from. Read into
  `ContentPack.FactionSpace`; **a second file authoring it is refused, naming the file**.
- **`FactionSpace` has no defaults left.** Every value is required, and `FactionSpace.FromContent`
  builds one centred on the Capital body's position. The rule itself (`Pvp.CanAttack`) is unchanged.
- **The validator** refuses a capital that is not a placed body, radii that do not rise outward, a zero
  divide or retaliation window, and **any homeworld outside its own faction's half or inside the ring**.
- **Not built:** the per-pair attack record, deliberately (above); and nothing serves the geometry yet,
  because nothing asks. Both arrive with the first weapon, which reads the pack or a served copy.

**Verified:** domain 510 (5 new validator tests over made-up planets), data 256
(`TheShippedFactionSpaceFitsTheSystemTests`: every homeworld wholly in its own half, clear of the divide
by more than its drawn 20 km and with its nearest ground beyond the ring; the Capital and Deepdock in
the anchorage; `CanAttack` over the real Terra: the local may fire first, the intruder may not, either
may halfway home, nobody at the Capital), API 102, and a seed through the real loader. **Broken on
purpose, each failing its test:** the old +X divide and the old radii put back in the file (the
validator also failed the shipped content both times), the validator's territory and ring checks, and
the loader's duplicate guard.

**Nothing to playtest**: nothing fires yet.

# Found while building, and not yet in a milestone

Everything below turned up while something else was being built, or was split out of a task that
had grown two halves. They are filed here rather than under M6 — which is where they had drifted,
combat tasks and gathering bugs and test tooling under one heading — because a milestone is a claim
about what the game will be able to do, and none of these are that yet.

Tasks 147 and 145 are the opening: where a returning character comes back, and where a new one
starts. Task 142 belongs to **M1**, where EconSim was built. Several belong to **M7 — a world worth being in**, added to the roadmap on 18 August: 121, 122, 124,
125, 126, 129, 130, 131, 132, 139, and the existing 89, 96 and 97. Tasks 133 to 138 belong to **M5 — an
interface**, which was widened on 29 August to name perspective and controls: `design-bible.md` §8
describes them and no milestone had ever hosted it. They are left in place here rather than moved, because a task's
number is how it is referred to months later and shuffling blocks around a file this size is how
content gets lost.

## 111 — Gathering and industry ignore where you are

**Done 16 August**, confirmed by playtest. Found by Joe, 14 August, refining at DeepDock and watching
the output appear at the capital.

`ASpaceMMOPlayerController::StationId` is a hardcoded `1` — its own comment says "Not yet chosen per
player" — and it is sent as the storage station for gathering *and* as the station for `StartJob`.
`IndustryService` then uses that one station for both halves: it consumes inputs from
`GetOrCreateStationHangarAsync(characterId, stationId)` and deposits outputs back into it. So a job
started anywhere in the system is really run at station 1, which is self-consistent and therefore
invisible until somebody docks elsewhere and looks.

**Done, 16 August**, once transfer existed to make it bearable. The recorded fix — "send
`DockedStationId()`" — turned out to be right for only half of it.

**Crafting** is a station service, so it uses where the player is docked and refuses locally with
"Dock at a station to start a job" when they are not.

**Gathering** happens at a rock, on foot, where `DockedStationId()` is always 0. There is no station
to choose, which is precisely why the client invented a fixed one — so gathered material now goes
into the character's own hands, which is ADR-0012's fifth point. The station left the whole gather
path: the request record, the service method, the client call and the JSON body. A parameter that is
ignored is a lie the next reader has to unpick.

**Crafting also draws on what the player is carrying**, decided 16 August. Choosing a recipe while
docked moves whatever is missing from their pockets into that hangar and then crafts, in one
transaction. That keeps the rule Joe settled in 112 — transfer, then craft — while removing the
chore. Only while docked at that station: without the check, starting a job somewhere a character is
nowhere near would haul goods out of their hands and across the system, which is 114's hole and
worse, because it would move things.

Two things worth keeping from building it:

- **131 data tests passed after the destination of every gathered item changed.** Nothing asserted
  where ore lands. `GatheredMaterial_GoesIntoTheCharactersHands` now pins the container's kind, its
  owner, and that it has no station.
- **`AddAsync` and `RemoveAsync` leave saving to the caller**, and the consumption below finds its
  stack with a database query. Topping up a hangar that already held some of an input works by
  accident — the query returns the very entity just changed — but topping up one that held none
  leaves the new row in the change tracker where the query cannot see it, and the job fails for want
  of material sitting in the same transaction. The top-up flushes before the consume reads.

## 112 — Goods are held, not teleported

**Done 31 August**, by [ADR-0014](adr/0014-capacity-is-volume-and-it-binds-everywhere.md). Belongs
to **M4 — goods that move and gear that matters**. Recorded as Joe's direction on 14 August, before
anything was built.

**Most of it turned out to be built already**, and the task had gone stale saying otherwise — which
is worth recording as much as the work is. Measured rather than assumed on 31 August: gathering was
already depositing into carried inventory, crafting already drew on carried stock while docked, and
transfers were already explicit and carrying their cost basis. Goods had stopped teleporting some
time ago and nobody had come back to say so.

What was left was the half that makes any of it matter, and the code said so itself in
`InventoryService.TransferAsync`: *"Volume is not checked. CapacityM3 exists on the row and hangars
are created at zero, and nothing anywhere enforces it yet."* Every inventory in the game was
infinite, so a ship's hold was decoration and nothing distinguished a shuttle from a freighter.

Today everything gathered or crafted appears in a station hangar wherever the player is, which is
what 111 is about at the mechanical level — but the deeper point is that **goods never travel**. What
Joe wants instead:

- Gathering and crafting deposit into **carried** inventory (or a ship's hold).
- Moving goods to a station is a deliberate transfer, not automatic.
- Crafting and refining, while docked, may draw on **both** carried and station inventory.

This is the direction 99 already pointed at without spelling out: `CharacterCarried` and `ShipHold`
both exist, are both documented in the enum, and nothing routes anything into either.

**It needed `CapacityM3` to start meaning something**, which is what ADR-0014 settles: capacity is
volume, no mass is added, and the rule binds in `AddAsync` because every route into a container goes
through it — gathering, crafting output, a market purchase, a quest reward, a transfer. On transfers
alone it would have given a hold you cannot fill by dragging and can fill by mining into, which looks
like a rule and is not one.

### Settled by Joe, 14 August

**A character on foot carries goods, limited by weight.** Default 50 kg, raised by the `stamina`
skill, and further by a backpack — an equippable, so M4's "equippable tools, weapons and armour".

**Death: a few safe slots, and everything else drops.** A player marks a limited number of items as
safe; those survive into their held inventory on respawn. Everything unmarked drops, armour and
weapons included — except that an item whose condition has reached 0% is destroyed rather than
dropped.

**Industry does not reach into two inventories.** Crafting while docked is a transfer followed by a
craft, which is simpler and honest about where the goods went.

### Three things those answers ran into

1. **There is no mass anywhere**, and ADR-0014 settled it as volume. The reading that decided it was
   of the authored pack rather than of the schema: a unit of ferrite ore is **0.4 m³** and a resource
   node holds two hundred of them. These are ship-scale numbers, so 50 kg was never going to survive
   contact with them whichever dimension won. Carried is **6 m³** — fifteen ore, chosen by Joe on 31
   August — and hulls carry an authored `HoldCapacityM3`: shuttle 80, freighter 360.
2. **`stamina` does not exist yet.** It is one of the eight skills 101 seeds, and 101 is blocked on
   102 deciding where its XP comes from — which the design bible explicitly leaves open. So
   capacity-from-stamina is blocked behind both; a flat 50 kg is not.
3. **The death rules extend ADR-0006 rather than implement it.** That ADR settles cause-based loot
   destruction and acquisition-value insurance; safe slots, dropping on death and destruction at 0%
   condition are new rules on top. They want an ADR of their own or an amendment, not a task comment
   — ADR-0006 going quietly inert once already is why the roadmap reconciliation rule exists.

### The case that was only visible from inside the work

ADR-0014 said a full container refuses the whole delivery: half a delivery arriving and the rest
evaporating is a silent loss of a player's property, and the same rule on a market purchase is a
silent partial refund.

**Then mining stopped working entirely.** A swing yields twenty ore, which is 8 m³ against a pack of
six, so the rule as written refused every swing — including the first one, into an empty pack. The
ADR was amended the same day it was accepted.

The distinction it had missed is whether refusing destroys anything. A purchase or a transfer moves
goods that already exist, and refusing part of one destroys the rest. **Ore that will not fit is
still in the ground.** So gathering takes what fits and leaves the remainder in the node — and the
node is drawn down by what was taken rather than by what was swung for, which is the assertion that
would catch a full pack quietly deleting a node's contents.

Two other tests had to be widened rather than corrected: the gathering and industry suites are about
yield and about what crafting reaches for, and a six cubic metre pack made capacity the constraint in
all of them. Failures there would have read as gathering bugs. They ask for room deliberately now,
and say why.

### A zero with three reasons

Found in the playtest after the rule started binding: mining stopped and the message read **"Nothing
yet - give it a moment"**, so the answer looked like patience when it was in the player's own
pockets. The only way to discover otherwise was to move something to a hangar and try again.

`FormatGatherMessage` already carried the comment *"Nothing yielded, and the reason matters. Too soon
is worth waiting out; spent is not"* — and capacity added a third reason it had never anticipated.
`GatherResult` says which now, and the full pack is checked **before** the deposit: being told a
deposit is worked out while the answer is in your own pockets sends somebody walking to another rock
to meet the same wall.

**A full pack behind a running cooldown still reads as "give it a moment"**, because at that instant
waiting genuinely is the next thing to do. The test says so rather than leaving it to be rediscovered
— it resets the clock before asking, or it would pass for the wrong reason.

### Not in this, deliberately

- **Capacity from `stamina`, and backpacks.** Both were in the 14 August direction. `stamina` does
  not exist — it is one of the eight skills task 101 seeds, and 101 is blocked on 102. A flat figure
  needs neither, and both are later changes to one number rather than to the rule around it.
- **The death rules.** Safe slots, dropping on death, and destruction at 0% condition extend ADR-0006
  rather than implement it and belong to **M6**. Folding them into a document about capacity is how
  ADR-0006 came to be quietly inert the first time.

## 113 — The automation run sometimes stops two tests early, and looks green doing it

**Understood and fixed, 18 August.** Observed twice on 14 August; the cause was in the engine and
took reading rather than reproducing, which is just as well because it never reproduced on demand.

**It was the flag that ends the run.** `-testexit` is a log watcher — `FOutputDeviceTestExit`,
`LaunchEngineLoop.cpp:397` — that substring-matches every line from any thread and then calls
`RequestExit(Force=true)` on the next engine tick. A forced exit means no clean shutdown and no
guaranteed log flush, so losing the last test results and the completion line is not an anomaly, it
is what that code does. The "log-flush artefact" it was written off as the first time was exactly
right about the mechanism and wrong to dismiss it.

**The worse half nobody had noticed: the exit code never meant anything.** Nothing on that path sets
`GIsCriticalError`, so the editor exits 0 with failing tests (`AutomationCommandline.cpp:491-504`).
Every "exit code 0" in this repository's history carried no information; the failure count came from
grepping the log by hand, which is the only reason failures were ever caught.

**Ruled out: `Automation SoftQuit` on its own.** It is the right command — the engine re-queues it
behind a pending run, sets `GIsCriticalError` from the reports, and shuts down gracefully, so the log
is complete and the completion line is written. It then hangs partway through editor shutdown and
never exits. Measured 18 August: 29 minutes on a two-test run, killed by hand.

**Ruled out: plain `Quit` in `-ExecCmds`**, which is what `setup.md` used to warn about. It is the
*engine's* quit console command rather than the automation one, which is why it exits before any
test runs — a naming collision, not a flaw in the approach, and the reason `-testexit` was reached
for in the first place.

So `scripts/tests.ps1` runs with `SoftQuit`, waits for the completion line, and supplies the
terminator itself. The log is the source of truth and the script's exit code is the contract; the
editor's is untrustworthy under either flag.

It also asserts things that have each cost time here:

- **The completion line**, never a count of `Result={Success}`. A count cannot tell "all passed"
  from "stopped early having passed everything it reached", and it over-counts anyway — 166 for a
  165-test suite, because cluster lines match too.
- **`LogInit: Command Line:` contains `RunTests`.** `Start-Process -ArgumentList` drops the quotes
  around `-ExecCmds`, the value arrives split on spaces, and the editor starts, reports "Ready to
  start automation", queues nothing and idles indefinitely. That reads as a slow suite; it cost
  twenty minutes before the check existed. This is the machine's argument-mangling hazard again.
- **The expected count**, when given.

The log is deleted before each run, so a run that dies early cannot be read as the previous one's
result, and a truncated run is copied aside with its last twelve lines printed — a forced exit
leaves no error to read, so that is the only evidence there would be.

**Verified by planting a failing test**: the runner reports `FAIL`, names it, and exits 1. The full
suite reports `PASS: 176 tests, 0 failures` and exits 0.

## 114 — Docking survives a restart but the ship does not

**Superseded in part on 7 September.** The repositioning this task added — putting the ship at the
station on sign-in — was removed by **151**: task 147 restores a player at the exact position they
left, so there was nothing for it to correct, and it fired on every possession rather than once,
which teleported a newly boarded ship into the station it was parked outside. What this task
established and keeps is the record travelling with identity, which every new pawn needs.

**Built 18 August, option 1.** Found by Joe, 14 August: docked at DeepDock, closed the game,
restarted. `G` correctly said nothing was in range — and `Tab` still opened DeepDock's overlay.

`Character.DockedStationId` is persisted, so the character really was still docked; the ship was
respawned at a default position. The record and the world disagreed, and because presence is
enforced against the record alone (`RefuseIfNotPresentAsync` asks `IsDockedAtAsync` and never asks
where the ship is), a restart was a free trip to that station's market and hangar.

**Chosen: spawn a docked character at their station.** It keeps the fiction, keeps the record true,
and is the only one of the two options that closes the presence hole rather than papering over it.
It also gives 107's login screen somewhere sensible to hand off to.

**Ruled out: undocking on login.** One line, and it discards state the player had — leaving somebody
who quit inside a station floating outside it.

The docked station rides along with **identity resolution** rather than being fetched separately:
`/accounts/resolve-character` is the one call the game server already makes at the moment a
connection becomes a character, and that is exactly when the answer is needed. `ResolvedCharacter`
gained `DockedStationId`, null for anyone in flight — null rather than a sentinel, because a zero
that meant a station would land every new character at whichever station held that id.

### What the implementation ran into

**The station may not exist in the world yet.** Station actors are spawned from backend data and
identity resolves on its own schedule, so `ResumeDockedAt` records the intent and the component's
tick carries it out once the actor appears. It logs when it does — moving somebody's ship without
being asked is not a thing to do silently — and gives up loudly after 30 seconds, because a resume
that waits forever leaves the player exactly where this task found them with nothing to tell that
from the original bug.

**The resume has to run above the existing range check**, which returns early while
`DockedStationId` is zero. That is precisely a freshly spawned ship's state, so a resume waiting on
it would have waited forever.

**Placed at the station's own position, not offset beside it.** Docked means at the station, and it
is the only placement guaranteed to sit inside that station's own docking range — a guessed offset
would fall outside the range of any station whose range is smaller than the guess, and the range
check would undock them again on the next pass.

### What is verified, and what is not

The API half has tests: `It_says_where_the_character_is_docked` and
`A_character_in_flight_is_docked_nowhere`.

**The resume itself has none.** It needs a world with station actors, a possessed ship and a
resolved identity, which the headless suite has none of. It is covered by playtest only, and the log
lines exist so that a playtest can tell "put back" from "gave up" from "never ran".

**The presence hole is closed only while the resume succeeds.** If it times out, the record is still
true and the ship is still elsewhere — the same hole, now loud instead of silent. Closing it
properly would mean the API knowing where the ship is, which it cannot; that is a bigger seam and
belongs with 115.

## 115 — A ship is a thing you earn, and its hold belongs to it

**Done 7 September**, closed by `6ded52a` retiring the prop ship, and confirmed by playtest the same
day: crafted, summoned, boarded and flown. Task 152 recorded the closure and this heading did not
follow it for a day — noticed on 8 September while handing over, which is the drift this file's own
rules are about. Decided 15 August:
[ADR-0012](adr/0012-a-ship-is-earned-and-carries-its-own-hold.md). The ADR is the decision; what
follows is the shape of the work and what it runs into.

### What was already true, and the ADR does not know it

Measured on 31 August before starting, and it makes this task much smaller than it reads:

- **The opening already changed.** ADR-0012 calls it "the largest cost" that "every connection
  currently spawns flying" — `SpaceMMOGameMode` sets `DefaultPawnClass = ASpaceMMOCharacterPawn`
  now. Task 120 did it a fortnight after the ADR was written, and nobody came back to strike the
  cost out.
- **Crafted hulls are already owned instances.** `IndustryService` creates an `ItemInstance` for any
  non-stackable output, so `hull_shuttle` off the questline is already a thing somebody owns.
- **What stands in for a ship is a prop.** The game mode spawns an unowned `ASpaceMMOShipPawn` 30 m
  from the player so boarding could be tested. It belongs to nobody and carries nothing.

### Done: a hull has a hold

`GetOrCreateShipHoldAsync` — keyed on the hull instance exactly as `Inventory.ShipItemInstanceId`
has described since the first migration, with the capacity read from the hull's own
`HoldCapacityM3` (ADR-0014). Before this, **`ShipHold` appeared exactly once in the whole service
layer, in a comment**: the schema said the game worked one way and the game worked another.

It is the first thing in this game that has ever told a shuttle from a freighter — 80 m³ against 360,
which is one resource node against four and a half.

Four rules the tests hold down, each of which would be silently wrong otherwise:

- **Keyed on the hull, not the owner.** Hanging it off the character is one line shorter and works
  until somebody owns a second ship, at which point a fleet shares one boot.
- **Re-rating a hull in content reaches the holds that already exist.** Assigning capacity only on
  creation is the mistake the carried inventories made, and it applied the rule to nobody who
  already had pockets.
- **A hull nobody owns gets no hold.** `ItemInstance.InventoryId` is null once destroyed, and a
  container addressed to nobody is the state ADR-0006 calls being inside the explosion.
- **An unrated hull carries nothing rather than everything.** Zero means unlimited on that column,
  which is right for a station hangar and wrong for a ship: an unlimited hold is a bank account you
  can fly, and ADR-0008's planet-locked materials become a shopping list rather than a journey.

Verified by making every hold unrated and watching four of the eight go red.

### Done: summoning, and an active ship

Settled by Joe on 31 August, against the four questions ADR-0012 left open: the opening stays as it
is, summoning is free and instant, a ship stays where it was left and summoning elsewhere moves it,
and no repair or fuel gate — **and summoning happens only at stations that handle ships.**

`StationKindExtensions.AllowsShipSummoning` reads that off what the kinds already document rather
than inventing it: a `Spaceport` is "ship docking, refitting, and industry facilities" and the
`Capital` is "everything". A rule about kinds rather than a flag per station, because a boolean on
the row lets two spaceports disagree about whether they are spaceports, and the first one authored
without it is a player standing at a shipyard that will not give them their ship.

**Where a ship is needs no column, which is the part worth keeping.** An owned hull is an
`ItemInstance` sitting in an inventory, and for a parked ship that inventory is the station hangar it
was left in. Summoning moves the instance into the hangar of the station the player is standing in —
so "summoning elsewhere moves it" is one assignment, and a ship is always somewhere by construction
rather than by a coordinate somebody has to maintain. `Character.ActiveShipItemInstanceId` is the
only new state, and it is the one the ADR named as a cost.

Reachability is the same shape of rule as station stock: the hold opens when the active hull is
parked where the player is docked, and nowhere else. Somebody who flew home and left their freighter
at the capital has an active ship they are nowhere near, and its hold is exactly as out of reach as
the hangar beside it — which is what keeps hauling a journey rather than a bank transfer.

Verified by mutation, one rule at a time: never refusing somebody else's hull, and making a hold
reachable wherever you stand, each turn exactly one test red.

### Done: the server offers it

`POST /ships/summon` and `GET /ships/{id}/hold`, registered beside docking.

**A player's own token, unlike docking, and the difference is the point.** Docking records where a
ship *is*, which only the simulation knows, so it takes the service credential. Every fact summoning
depends on — being docked, at what kind of station, owning the hull — is a row the server checks for
itself, so a client that lies gets a refusal rather than a ship. The service credential is still
accepted, because the dedicated server will eventually offer summoning as a station action.

**A refusal is a 409 rather than a 400**: nothing about the request is malformed, and every one of
them is a fact that could be different in a minute — walk to a spaceport, dock, craft a hull. The
messages are written to be shown to a player as they stand.

**"You have no ship here" is a 200 with a null**, not a 404. The client asks that question every time
an inventory screen opens and having no ship to hand is an ordinary state; a missing-resource error
would have callers treating it as a fault.

### Done: sitting in that ship, which is the other half of point 4

**6 September.** `Character.AboardShipItemInstanceId`, written by the game server when a pawn is
possessed and cleared when one is left. `ReachableHoldAsync` now answers both halves of the rule:
docked where your ship is parked, **or** sitting in it — and the second is the half hauling is
actually made of, because a ship in flight is docked nowhere at all.

**Not the same fact as task 147's `LastSeenFlying`.** That says somebody was in a ship pawn; this
says which owned hull. They differ while the unowned prop exists, and that difference is exactly the
case that must not open a hold: sitting in a ship nobody owns is not sitting in your ship.

**Aboard is compared against the active hull rather than believed on its own.** The active hull is
the one ownership was proved for, at summoning and again at boarding. That comparison is reachable
without doing anything strange — board the shuttle, walk back inside and summon the freighter, and
your body is in one ship while your active ship is the other. Loosening it to "aboard anything"
turns exactly one test red.

**Boarding is a service-credential write, unlike summoning**, and the line is the one docking draws.
Summoning is a request whose every fact the server checks from its own rows; being aboard is a fact
about where a body is in the world, and it opens a hold from anywhere in the game. A client that
could assert it could reach its cargo from a rock on a planet.

**Reported from possession rather than from the boarding code.** Every route into and out of a ship
comes through `OnPossess` — boarding, stepping out, and being restored into a ship on sign-in
(task 147) — including routes nobody has written yet.

### Done: the Ships tab's wording, as a pure function

`BuildShipRows` and `BuildShipsFooter` on the station overlay, following the panel-builder pattern:
the wording is a pure function of what the server said, testable without a widget, a world or a
backend.

Settled by Joe on 31 August: the tab lives on the station overlay rather than behind a key, because
summoning is a thing you do standing still at a station and it belongs where the rest of a station's
business is.

**Listed by category, never by key.** The inventory wire now carries `ItemCategory`, because
`hull_shuttle` and `shuttle_hull_section` are one prefix match away from listing a component as a
ship and both are already shipped. The client enum mirrors the server's numbering and is marked
append-only: the values cross as integers, so one inserted in the middle would silently reclassify
everything after it — a Hull becoming a Weapon reads as a ship you cannot summon and a gun you
cannot fire, with nothing in the payload looking wrong.

**Hulls elsewhere are still listed**, with where they are, because knowing you own a freighter at the
capital is the point of a fleet list. **And a refusal is a reason rather than a greyed button**:
"Summon" disabled with nothing beside it tells somebody they are wrong without saying about what, and
the two reasons are not equivalent — "Not a shipyard" sends a player walking and "Already here" means
there is nothing to do.

The empty tab says `No ships yet. Craft a hull to fly one.`, because owning none is the ordinary
state for most of the opening and is the state ADR-0012 deliberately creates.

Verified by mutation: filtering by name instead of category turns one test red.

### Done: the client can summon

`USpaceMMOBackendClient::SummonShip`, a `USpaceMMOShipRow` widget carrying the button, the tab on
the station overlay bound to **5**, and `ActiveShipItemInstanceId` travelling with the character so a
row can mark which ship is being flown — on the character rather than an endpoint of its own,
because every screen that cares already has the character and a second round trip to decorate a list
would be one request to answer one boolean.

**The fleet is built from what the character already owns**, not from a request of its own: the
inventory is fetched whenever anything moves, and every field a row needs is in that answer.

**`StationHandlesShips` is a copy of a server rule and knowingly so.** The station kind reaches the
client as a string, so this is the client's opinion; the server refuses regardless. The failure that
matters is asymmetric, which is why both allowed names are asserted rather than one: offering a
button that comes back refused costs a sentence, while greying one the server would have honoured
strands somebody at a shipyard with a ship they cannot call.

**The row checks `bCanSummon` before firing, and that is not redundant with the server.** The server's
refusal is the one that decides; this one stops a button already displaying "Not a shipyard" from
sending a request whose only possible answer is the sentence already on screen.

### Done: a summoned ship is a thing in the world

**6 September.** Pressing Summon now puts a ship pawn on the ground beside the station, about thirty
metres out, and says so: *"Shuttle summoned. It is waiting outside."* Placement and wording both
settled by Joe the same day, against sketches.

**The pawn carries the hull instance id**, which is the link between a row in a database and a thing
in the world. Zero is the prop, deliberately — boarding it makes somebody the pilot of nothing,
which is what it is.

**Asked, not told.** The client's summon is a request the backend accepted; what exists in the world
is the simulation's to decide, so the server asks `GET /ships/{id}/active` for which hull is actually
this character's and where it is parked before spawning anything. A client saying "I summoned a
freighter" is a client naming a ship it would like to have.

**Idempotent, and it has to be.** A pawn already carrying that hull id is the answer rather than a
reason to make a second one — summoning twice, and signing in beside a ship summoned last session,
both arrive at the same place.

**The sideways step is `FBoarding::StepOutPosition`, not new arithmetic.** Offsetting to the side of
something standing on a sphere is the same problem as stepping out of a parked ship, and the naive
version — add thirty metres of a world axis — buries the result in the hillside whenever the
station is not near the pole that axis points at. The ground is then asked where it is rather than
assumed to be at the station's height, because thirty metres away the terrain is somewhere else.

Placed five metres up rather than exactly on the surface: the server simulates every ship pawn
whether anybody is flying it or not, so it settles the way a landing ship does instead of spending
its first frame climbing out of ground it was already inside.

### What the ADR decides, for reference

- **Nobody starts with a ship.** A player crafts a hull and **summons** it — at a docking station or
  ship hangar — through the main questline.
- **A hold belongs to a ship**, not to a character. The schema already says so:
  `Inventory.ShipItemInstanceId` points at an `ItemInstance`, and shipcrafting already produces
  hulls as instances.
- **A hold is reachable only when the player is with it**: docked at a station with their active
  ship, or sitting in that ship with the inventory open.

### Still open

- ~~**The prop ship is still there.**~~ **Off on 7 September** (task 152), once Joe had walked the
  questline end to end and flown a shuttle he built. `bSpawnStarterShip = false`; the switch stays
  because it is still the cheapest route to flight while flight is being worked on.
- **The questline that hands over the first hull**, which is what makes the flag safe to turn off.
  **148 unblocked it on 6 September** — the chain is proved walkable from nothing by
  `TheOpeningCanBeWalkedTests`. What remains is somebody actually walking it in a playtest, which
  is what "verifiable end to end" meant.
- ~~**A restored pilot flies a generic pawn, not their hull.**~~ **Fixed on 7 September**
  (task 152): the pawn is stamped with its hull the moment the backend answers, which is also what
  stops a second copy being placed at the station. A character whose hull has since been sold or
  destroyed still wakes in a pawn rather than on foot, which is the remainder of this.

### What this changes that is not obvious

**The game currently starts you in a ship.** `SpaceMMOGameMode` sets
`DefaultPawnClass = ASpaceMMOShipPawn`, so every connection spawns flying. Under this design a new
player starts on foot with no ship at all, and the whole opening — where you appear, what the
questline asks first, what the flight tutorial is — follows from that. This is the largest
consequence and none of it is written down anywhere yet.

**The spawn half of that is now task 120**, split out on 18 August because it depends on nothing else
here and the terrain work depends on it: iterating on how the ground looks costs a 32 km descent
while every session starts in orbit. What stays in 115 is summoning, active-ship state, and the
questline that hands over the first hull.

**"Active ship" is new state.** A character may own several hulls; exactly one is the one they are
flying or would summon. Nothing models that today, and the hold's accessibility rule depends on it.

**Summoning is a new verb**, and it needs a place: which station kinds can do it, whether it costs
anything, and what happens to a summoned ship that is left somewhere.

### What it blocks and is blocked by

Blocks the ship-hold half of the container work (108/112): a hold cannot be created while no
character owns a ship instance, so **transfer is limited to carried ↔ hangar until this lands**.

Related to ADR-0006, which already assumes a ship's hold is what is inside the explosion when a ship
is destroyed — that rule only becomes real once holds belong to ships.

**Wants an ADR.** It settles how players get their first ship, which is an onboarding decision as
much as an inventory one, and the roadmap-reconciliation rule exists because exactly this kind of
decision went unwritten before.

## 116 — Drag goods onto the market to sell them

**Done 18 August.** Planned 15 August while building 108's transfer; the plumbing was deliberately
left general for it, and none of it needed changing: the drag operation carries a whole inventory line
rather than an id, and the pairing that makes the gesture possible — market left, inventory right —
was already there.

Dropping a stack anywhere on the market tab selects that item in the catalogue and opens the sell
prompt with the dragged quantity filled in.

**Decided: the whole tab is the target, not the catalogue list.** A big target is easier to hit and
nothing else on that tab could mean anything by a drop. Drops on Industry and Quests are ignored
rather than swallowed — a stack disappearing into a tab nobody was looking at is worse than nothing
happening.

**Decided: the drop reuses the by-hand path rather than getting its own.** It selects the item and
opens the same prompt the Sell button opens. A second listing route would be a second place for the
price to be wrong, and the price is the part a drop cannot express: it says *what* and *how many*,
never *at what*.

**Decided: the prompt opens on the dragged stack, capped at everything that could back the order.**
Dragging 120 out of a hangar while carrying 40 more offers 120 and allows raising it — the drag named
a stack, not a limit. `OnOrderRequested` gained a `DefaultQuantity` pin for this.

**Ruled out: dragging from the book to buy.** Flagged as the more dangerous gesture when this was
planned, and 119 gave every book row its own `Buy 4` button — so the gesture would add a way to spend
credits by accident and no capability at all.

**Every refusal says why.** A silent refusal is indistinguishable from a drop that missed the panel,
and each of these is something the player did on purpose: a container heading, an instance (a hull or
a laser — one object with its own condition, where the book moves quantities), goods at another
station, an empty stack, or something nobody trades here. `RefuseSellDrop` is pure and returns the
reason rather than a bool; removing the reachability check fails its test.

## 117 — A key bound to a dead input component says nothing at all

**Done, 16 August.** Found by Joe: docked at DeepDock, flew to the capital and docked, undocked,
flew back — and `G` did nothing, with no message of any kind.

`USpaceMMODockingComponent` bound the key once in `BeginPlay` and guarded with a bool. **Possession
builds a new `InputComponent`**, so boarding a ship, leaving it and boarding again left the binding
attached to a dead one, and the bool stopped it ever rebinding. Nothing ran, which is why nothing was
said — every branch of `ServerDock` reports something, including "Nothing in docking range".

It survives the first two docks because the ship a player spawns in is possessed at spawn. It is the
disembark-and-reboard cycle that swaps the component.

**The gathering component had already learned half of this.** Its comment reads "Missing this was why
the key did nothing at all" — it hooks `ReceiveRestartedDelegate`, but still guarded with a bool, so
it would have broken the same way on a re-possessed pawn. Both now record *which* input component
they are bound to and rebind when it is replaced. A flag cannot tell "already bound" from "bound to
something that is gone".

## 118 — Mining needs the tool on you, not merely owned

**Done, 16 August.** Found by Joe: mining worked with the laser sitting in a hangar.

`GatheringService.GuardToolAsync` asked only that the character own an undestroyed instance with
condition above zero, anywhere. Task 94 recorded exactly why it could not be tightened at the time:
nothing routed anything into a carried inventory and there was no way to move a laser onto a
character, so requiring it carried would have made mining impossible rather than stricter.

Both halves of that stopped being true this week — characters have pockets (108) and goods can be
dragged into them. The check now requires the tool in the character's carried inventory.

A laser already sitting in a hangar must be dragged into CARRIED before it can be used, which is a
real behaviour change rather than a silent fix. Equipment slots will narrow this further when they
exist; carried is the honest middle step.

## 119 — An order you placed cannot be found or withdrawn

**Done 17 August**, Blueprints wired and confirmed by playtest. Found by Joe the same day, holding an
order he could not get rid of.

Nothing lists a character's own orders, and nothing in the client calls cancel — so once an order is
placed it rests until it fills or expires, whatever it says. Joe placed a sell order at 0.01 cr
through the pre-credits-parsing prompt and had no way to withdraw it.

`MarketService.CancelOrderAsync` exists and works, and `POST /market/orders/cancel` is wired to it.
The missing pieces are: an endpoint answering "what have I got resting?", a client fetch, somewhere
to show them, and a cancel action.

**Not merely a convenience.** Sell orders reserve goods and buy orders lock credits, so an order
nobody can withdraw is inventory and money permanently out of a player's reach. Every wrong price is
permanent until expiry.

**Decided: every station's orders, with the far ones marked rather than hidden.** Orders are placed at
a place (ADR-0008) and the server already lets any owner cancel from anywhere — it checks ownership,
not docking. Scoping the list to where the player is standing would hide precisely the order they
opened it to find.

**Decided: cancel without confirmation.** Nothing is destroyed — escrow returns to the balance and
goods to the hangar — so a misclick costs queue position, and a prompt on every withdrawal would be
noise on the common case.

`GET /market/my-orders?characterId=` answers with every open order, the station named, what is left
resting rather than what was placed, and what each is holding. A fourth overlay tab on `4` lists them
with a cancel per row and a footer naming the total locked.

**Worth knowing: a `Select` projection over a `Credits` property translates fine.** Only `Min`/`Max`
aggregation over one does not (see 109). The endpoint was tested for a 200 specifically because that
distinction is invisible at compile time.

**The list latched, exactly as the catalogue had.** `bRequestedMyOrders` was set once and never
cleared, so a newly placed order did not appear. That is the second instance of one bug — a bool
standing in for "have I asked yet" cannot tell "asked" from "asked, and the answer is now stale".
Opening the tab clears it and placing an order refetches. Worth grepping for the pattern before
adding a third.

## 120 — Start on foot, on the planet

**Done 18 August**, confirmed by playtest. Split out of 115 the same day.

`SpaceMMOGameMode` set `DefaultPawnClass = ASpaceMMOShipPawn`, so every connection spawned flying.
ADR-0012 says nobody starts with a ship; this is that sentence and only that sentence. Summoning,
active-ship state and the questline stay in 115.

The default pawn is now the character, spawned **deferred** and placed against the height function —
deferred because `ASpaceMMOCharacterPawn::BeginPlay` resolves the ground and aligns to it, so a
position set after `FinishSpawning` arrives too late and the first frame is spent somewhere else.

Placed above the surface and left to fall the last few metres, so ground contact catches the
character rather than the spawn positioning it by hand — which is what actually demonstrates that the
mesh and the height function agree. The drop clears `MaxElevationKilometres` as well as the radius,
or a character starts inside a hill.

A **starter ship** spawns 30 m away, unpossessed, for somebody to walk over and board. Scaffolding
until 115: flight is the most-tested thing in the project and losing casual access to it would be a
poor trade for a change about where a character stands. `bSpawnStarterShip` off is how "nobody starts
with a ship" gets tested before the questline that grants one exists.

### Two things this cost, both about where a fact lives

**The planet's position was written down twice.** The first attempt configured a starting centre on
the game mode, copied from the old `-SpawnCharacter` scaffolding, which said 200 km while the planet
had since moved to 60. The character spawned 121 km above the surface, resolved "up" perfectly
correctly against a planet it was nowhere near, and fell through empty space with nothing on screen.

**Then asking the planet actor did not work either**, because a connection is given its pawn *before*
`USpaceMMOWorldSubsystem::OnWorldBeginPlay` has spawned the planet — 323 ms apart, measured from the
log. The lookup found nothing, fell back to the placed transform, and dropped the character near the
system origin instead.

The planet's numbers were hardcoded inside the subsystem's spawn block, so they moved to
`USpaceMMOWorldSubsystem::StartingPlanet()` and `StartingPlanetTerrain()`. The subsystem builds the
planet from them and the game mode places a character from them: one definition, two readers, no
ordering to get wrong. Waiting for the actor and correcting afterwards would also have worked and
would have been a second mechanism for something that is a constant.

**The log line was part of the problem.** It printed a distance from a centre it had been handed, so
it read as correct while measuring from the wrong place — a diagnostic that agreed with the bug. It
now names the planet and radius it measured against, which is what turned the second failure into a
one-line diagnosis.

### Also: you could not look up or down

Found in the same playtest and not a regression — `DefaultInput.ini` bound `WalkTurn` to `MouseX` and
nothing at all to `MouseY`. Looking up and down had never existed on foot; starting there is simply
what made it obvious.

`WalkLook` on `MouseY`, inverted, clamped to ±85°. It pitches the **camera, not the character**:
turning belongs to the walk model because the server simulates which way a body faces, while pitch
changes nothing about where somebody stands — putting it in `FWalkInput` would replicate a number the
simulation cannot use and add a field to a struct with headless tests over it.

Both cameras get the pitch. The first-person camera hangs off the character root rather than the
boom, so tilting only the boom works in third person and silently does nothing in first.

**No automated coverage**, and that is not fixable cheaply: it needs a world, a game mode and a
possessed pawn, none of which the headless suite has. The log line is the instrument.

## 121 — The ground is untextured

**Done 19 August**, confirmed by playtest: banding by height, rock on the slopes, hills that read as
hills. Textures themselves are deferred — the blend is colours, and UV0 is in place for whenever a
texture wants tiling.

Both terrain meshes were assigned `/Engine/BasicShapes/BasicShapeMaterial` and neither builder wrote
UVs at all. So this was never "the material is wrong", it was "there has never been one".

### Decided: generated UVs, not triplanar

**I recommended triplanar and was wrong.** The globe is a cube-sphere already computing a `U` and a
`V` per vertex to place it, and discarding both. And LOD subdivides *within* a face, so a refined
tile's UVs are a sub-rectangle of its parent's — the parameterisation survives 122 by construction.
The error was conflating a cube-sphere with equirectangular mapping, which is the projection that
pinches at the poles. This project has never used that.

Triplanar keeps a narrow place on near-vertical ground, blended from the steepness channel rather
than replacing the base. Not built.

### What the meshes carry

`FPlanetTerrain::SurfaceUV(Direction)` gives cube-face coordinates in 0..1, and the globe and patch
both call it with the same direction — so the patch rim, where one hands over to the other, has no
seam. `MeshesCarryTheirUVs` fails if either builder invents its own.

Height and steepness go in the **vertex colour**, R and G. `ColorSpaceMode` defaults to `NoTransform`,
so 0..1 data passes through without an sRGB conversion mangling it.

**They were in UV1 first, and that did not work.** The mesh carried them correctly — 32768 triangles
across two layers, confirmed by the patch report — and the scene proxy forwards every layer it finds,
confirmed by reading `DynamicMeshSceneProxy.h`. A material reading `TexCoord[1]` still got a constant.
Rather than keep chasing where an index stops matching, vertex colour is the channel the engine and
every terrain material already agree on for blend weights, and it has no index to get wrong.

### The terrain had no slopes to shade

**The steepest ground on the planet was 5.9 degrees.** Relief was always half a kilometre and that was
never the problem: spread over `BaseFrequency = 2` it made broad swells. A material blending rock onto
cliffs had no cliffs, and one banding on height saw 0.31..0.37 across everything visible from the
ground. Both drew a flat colour, and neither was wrong.

Found by sweeping the parameter and measuring the built mesh — nothing about it was visible from the
configuration. `BaseFrequency = 12` gives 31.8 degrees and lifts the local height range to 0.37..0.78.
24 gives 47 degrees and 48 gives 70 if it ever reads too gentle. `HasSlopesToShade` fails if the
planet is flattened again.

### Two encodings that were correct and invisible

**Steepness was `1 - dot(normal, up)`.** A 32 degree hillside reads 0.15 that way, which is
indistinguishable from flat on screen. It is the sine of the slope angle now: the same hillside reads
0.53.

**Neither channel spans its range**, so the material remaps. Height occupies 0.37..0.78 and steepness
0..0.53, and a `SmoothStep` — 0.35..0.80 for height, 0.15..0.45 for steepness — is what turns a
correct-but-flat blend into visible ground. That belongs in the material rather than the mesh: the
ranges are per planet, and clamping them in C++ would throw away what a different world needs.

### Every planet looks different, and the data already says which

`data/universe/origin.json` holds five bodies and each has concept art with an explicit palette. **The
material belongs in `data/` per body**, on the same authority chain as everything else. Not built: the
first pass is one hardcoded look, agreed with Joe, so the shader could be got right without a seed
cycle on every tweak.

`TerrainMaterial` is a `Config` property on `ASpaceMMOPlanetActor`, so swapping a material needs no
rebuild — set it in `DefaultGame.ini`. It logs what it configured and what it loaded, on every path
including the one that does nothing, because a material that failed to arrive and code that never ran
otherwise leave identical evidence.

### The gap that made this expensive, now closed

**Nothing asserted that the ground kinds reached the mesh.** The builders were tested and correct
throughout; the step carrying their output onto the mesh was not tested at all, and it wrote height
and steepness into a channel materials read as a constant. Every measurement passed at every stage
and the ground was one flat colour.

The conversion is `FPlanetMeshAttributes::Write` now — its own class, because an `FDynamicMesh3`
needs no renderer and a test can therefore call it. `SpaceMMO.Terrain.GroundKindsReachTheMesh`
asserts height lands in red, steepness in green, and the surface coordinate in UV0, per corner, with
values chosen so a channel swap or a vertex mix-up cannot pass by coincidence. Verified by swapping
the two channels.

`PartialGroundKindsAreRefused` covers the other half: given fewer values than the mesh has vertices,
nothing is written. A partly filled overlay would blend toward whatever the missing elements
defaulted to and look deliberate.

### What textures and flora will actually cost, sketched 19 August

**Reasoning rather than a decision**, written down because it was asked after 96 landed — how do
textures, grass and flora reach the game, and is that this tool or something else? Neither, mostly,
and one rule decides it.

**The rule: does the server need to know it exists?** ADR-0002's line, not a new one. If it does, it
is content in `data/`, and 96's tool places it. If it is only ever looked at, it is client-side and
no content, no serving and no tool is involved at all.

**Textures are the cheap half, and this task already did the expensive part.** The material reads
height and steepness per vertex and blends three authored colours from a body's `appearance`.
Texturing means swapping those flat colours for samples driven by the *same two channels* — the
plumbing exists, is tested, and does not move. What might reasonably become content later is a
texture set per body, the way the colours already are: authored beside `appearance`, so what a world
is made of is stated where its palette is rather than compiled in. That is the whole change, and 96's
tool is not part of it, because it edits placement rather than appearance.

**Flora should never be content.** Nothing collides with grass, nothing gathers it, and the server
never adjudicates anything about it — so scatter it from the terrain function, seeded by direction,
and every client derives an identical field for free. That is exactly the argument ADR-0002 makes
about the ground itself. The hook already exists: the patch mesher rebuilds the ground under the
viewer as they walk, and scattering instanced meshes from the same directions at the same moment
gives stable flora with nothing replicated and nothing authored. UE's landscape grass system is not
available here and never will be — there is no landscape, the ground is a dynamic mesh.

**The exception is the whole point.** The moment a plant can be picked it stops being decoration and
becomes a deposit: content, in `data/`, placed with 96's tool, which is a thing that already works.
`verdant_amber` is gathered rather than mined precisely so one world plays differently from another.

**And the trap to refuse:** "gatherable plants everywhere, procedurally" needs C# and C++ to agree
bit for bit on where they are. ADR-0002 names that as the expensive thing to discover late, and
ADR-0011 already declined it once for caves. The cheap answer, and the one consistent with both, is
**authored gatherable points with procedural decoration scattered around them** — the player sees a
meadow, the server knows about four plants in it.

## 122 — One patch is not a planet

**Its conclusion was wrong where it mattered, 30 September — see 164.** The table below measured the
right thing and read it the wrong way: half a metre "where a player stands" is a buried pair of
boots, because the character's own body is the ruler. And the first reopen condition below was met
by content the day Grimhold was authored at a base frequency of 16. 164 grades the patch toward the
viewer and caps terrain detail at what it can draw; full LOD is still this task, and still deferred.

**Premise corrected and deferred, 19 August, on measurement.** Raised 18 August from prose in 84, 86
and `setup.md`; most of what that prose said had stopped being true.

### What was believed, and is not

**"One 1.4 km patch, with its rim a visible cliff."** The patch has not been a fixed size for some
time: `PatchDegreesForAltitude` sizes it to the viewer's horizon with a 1.2× margin, clamped between
4 and 60 degrees. At walking altitude it is about 1.4 km across; at the top of the atmosphere it is a
60 degree cap.

**"A small square on an otherwise featureless world."** The globe is hidden whenever a patch exists,
and the patch always reaches past the horizon — so in the atmosphere the globe is never visible, and
above it the patch is released and only the globe draws. **The two are never on screen together**, so
there is no rim to see and no seam to hide.

Both of those were true when written. Neither survived the patch becoming adaptive and
`SpaceMMO.HideGlobeUnderPatch` defaulting to 1.

### What is actually true, measured

The patch keeps a fixed 129×129 resolution while its area grows, so vertex spacing grows with
altitude — and the question that matters is how far the drawn mesh strays from the height function
the server resolves contact against:

| patch | vertex spacing | mean error | worst error |
|-------|---------------|------------|-------------|
| 4° (walking) | 21.8 m | 0.5 m | 2.7 m |
| 9° | 48.9 m | 1.1 m | 6.4 m |
| 20° | 106.9 m | 2.5 m | 14.7 m |
| 40° | 200.9 m | 4.8 m | 28.2 m |
| 60° (top of atmosphere) | 270.6 m | 6.7 m | 54.8 m |

**Half a metre where a player stands.** The error only grows where the viewer is kilometres away and
cannot resolve it, and it shrinks continuously on the way down — so a ship descending is never shown
smooth ground it then collides with. The patch at 60° (270 m spacing) also hands over to the globe
(327 m) at a similar resolution, so leaving the atmosphere should not pop.

### So this is deferred rather than built

Cube-sphere LOD remains the right long-term answer and is a large build. Nothing measured here
justifies it yet: the mesh is faithful where fidelity is perceivable, and the failure modes the task
was written about do not occur.

**Reopen it when one of these is true**, which are the things that would actually change the numbers:

- Terrain gains detail finer than about 20 m, which is where the 4° patch stops resolving it. Raising
  `BaseFrequency` past 12 or adding octaves does exactly that.
- A planet is authored much larger than 20 km, since spacing scales with radius.
- Somebody needs to see terrain detail from orbit — the globe samples every 327 m and always will.
- Caves (89) land, since an overhang cannot be expressed by either mesh at any resolution.

**Ruled out, and still ruled out:** tapering the patch rim down to the sphere. The mesh would then
disagree with the height function the server resolves contact against, and players would stand on
ground the server believes is elsewhere. `SpaceMMO.Patch.SitsOnTheTerrain` exists to catch that.

### Both belong to M7, which did not exist until this was written

**Agreed 18 August: M7 is "a world worth being in"** — 121, 122, 89 (caves), 96 (authoring) and 97
(settlements) — and careers, repeatable quest content and the repair loop moved to M8.

The roadmap went M6 combat, M7 depth, with caves and settlements filed under "depth" — which had
quietly made that milestone half about the world without saying so, while nothing anywhere named how
the world *looks*. M2 records terrain as done, true in the sense that it exists and false in every
sense a player would mean.

That is the same shape as the reconciliation failures already recorded in `README.md`, and it is now
the fourth one listed there.

## 123 — A planet's look and shape are content

**Done 19 August.** Split out of 121, which had deliberately hardcoded one planet's look to get the
shader right without a seed cycle on every tweak. This is that decision being paid back.

A body now carries both **what it is made of** and **what shape its ground is**, authored in
`data/universe/origin.json` and travelling the same path as everything else: `data/` → seed →
Postgres → API → client. Five worlds, five palettes, five silhouettes, and changing any of them is a
JSON edit and a re-seed rather than a rebuild.

**Palette and terrain are separate blocks on purpose.** A body may reasonably be painted before
anybody has decided how rugged it is, or shaped before anybody has chosen its colours, and either
alone is a working state. Both are optional; a body with neither keeps whatever the client was
configured with, which is what every planet did before this existed.

`ASpaceMMOPlanetActor::BodyKey` names which body a planet draws — config, so switching worlds is one
ini line. `USpaceMMOTerrainPaintSubsystem` does the applying, in the backend module, because Core
knows nothing about HTTP or content and keeping it that way is the same boundary the game mode holds
for its player controller.

### What this ran into

**Changing terrain has to drop the ground patch.** `SetTerrainConfig` rebuilt the globe and left the
patch alone, so the ground underfoot kept its old shape while the world beneath it changed — two
samplings of one height function disagreeing, which is the fault 86 exists to prevent. It now
forgets the patch so the next tick rebuilds it, and says so.

**Thresholds are coupled to terrain and the coupling is invisible.** The remap ranges that make
height and steepness usable were measured against Ares and copied to all five. Every body's terrain
puts those channels somewhere different: the Capital reaches 12 degrees at its steepest and Grimhold
46, so one shared slope range gave the Capital almost no rock and Grimhold nothing but.

Measured per body and set from measurement. `SpaceMMO.Terrain.BodyPalettesSuitTheirTerrain` reads the
authored JSON, builds real patches from each body's terrain, and fails when a body's thresholds fall
outside the ground it actually has — verified by flattening Grimhold and watching it fail on a
`heightTo` the ground no longer reaches.

**Contrast is a palette decision, not a threshold one.** Four of the five worlds were first authored
as tight tonal pairs, which is uniform by construction however well the blend works. They keep their
hue identity and gained value range; Ares was left alone, being the one that already read.

### Still hardcoded

**Radius.** Ares is 339 km in content and the planet drawn is 20 km. Making that real changes
approach times, orbital speeds and the horizon, and turns 0.5 km of relief from rugged into
Earth-scale subtlety — a flight change worth making deliberately rather than inheriting.

**Only one planet is spawned.** Five bodies are authored and one is drawn.

**Which body that is was two settings until 19 August, and they disagreed.** The planet actor took
`BodyKey` from `DefaultGame.ini` and drew `body_ares`; `USpaceMMODepositSubsystem` had a second
`BodyKey`, hard-coded to `body_capital` and not config at all, and placed that body's deposits and
stations. So the playtest world was Ares' terrain populated from the Capital, and neither setting
looked wrong from where it was written — the only evidence was `Placed 4 deposit(s) on body_capital`
in a client log next to a planet shaped like Ares.

Nothing about it was visible in play, either: the deposits stood on the ground correctly, because
placement asks the terrain function where the ground is and it answers for whatever planet it is
given. Content authored on the drawn body simply never appeared, and content authored on the
populated one appeared on terrain it was never placed against.

Found by building 96 and asking the obvious question — *which body do I author on to see it in a
playtest?* — which needed two files and a log to answer honestly.

**Now one key.** `USpaceMMODepositSubsystem::SceneBodyKey()` asks the planet in the world what it
is drawing and falls back to the configured default when it runs first. `DefaultGame.ini` names
`body_capital`, because that is where the onboarding chain lives: scrap to gather bare-handed, then
ferrite to mine once the laser is crafted. Ares has one level-15 ore behind a tool and nothing to
start on, which `SpaceMMO.Authoring.ConfiguredBodyIsPlayable` now asserts against whatever the key
names — verified by flipping it back to Ares and watching it go red.

The cost, accepted: the ground looks gentler. The Capital is frequency 6.0 against Ares' 12.0 and
0.35 km of relief against 0.5, and the terrain material was tuned against Ares' ruggedness (task
121). If it reads flat, the frequency is content and can be raised — 121 recorded 12 giving 31.8
degrees of slope and 24 giving 47.

## 96 — Author world content graphically

**Options 1 and 2 built, 19 August. Option 3 stays rejected.** Raised 11 August; ADR-0011 makes it
pressing, because a cave is a shape rather than a point and typing a shape into JSON by hand is
worse than typing a position — and shapes are the part option 2 does *not* yet answer, because
caves have no schema to author against until 89 starts.

**The constraint, and it is not negotiable:** `data/*.json` stays the source of truth. Content
reaches the game as `data/` → `--seed` → Postgres → C# API → HTTP → client, and the API is the
authority. It cannot read `.uasset` or `.umap`, so authoring *in* a UE level and leaving it there is
not an option — anything graphical has to write the JSON back out. Editing content in the editor and
forgetting the export would produce a world that looks right in the editor and does not exist in the
game, which is the worst failure mode available.

Three approaches, cheapest first:

1. **Capture in game. Built 19 August.** `P` prints the normalised direction from the nearest body's
   centre at the player's position, in the array shape `origin.json` uses, with the body key beside
   it — a direction means nothing without knowing which world it is on, and the key is what the
   content file wants next to it anyway. On screen as well as in the log, so the key visibly does
   something without alt-tabbing to find out.

   **It does not write to `data/`, deliberately.** A tool editing content while the game ran would be
   a second writer racing the seeder, and the export is the part that has to be right; copying one
   line out of a log is a smaller thing to get wrong.

   Confirmed the same day by authoring a ferrite deposit at the character's spawn point, which is
   the loop this replaces guessing unit vectors for. It does not help with shape, which is what 89
   will need.
2. **An editor utility that reads and writes `data/`. Built 19 August.** A new editor-only module,
   `client/Source/SpaceMMOAuthoring`, opened from **Tools → World Authoring**. It reads
   `origin.json`, draws the chosen body, stands a marker on every deposit and station on it, and
   writes back what moved. Deposits and stations only: a cave has no schema to author against until
   89 starts, and inventing one here would have been deciding 89 by accident.

   **It writes by splicing text, not by serialising.** This is the decision the rest of it hangs
   off. Nearly half of `origin.json` is `$comment` keys carrying the reasoning behind every
   placement, and `FJsonSerializer` would reorder keys, restyle every number and put all 324 lines
   into one diff — destroying the reasoning while looking like it worked. So a moved deposit
   rewrites the six numbers of its own direction and leaves every other byte alone.
   `MovingRewritesOnlyTheDirection` asserts exactly one line differs, which is the only version of
   that check that would notice.

   **The preview is a scale model at 500 m, not the planet.** Directions are scale-free, so any
   radius places identically — but not every radius *shows* the same thing. Half a kilometre of
   relief on Ares' authored 339 km is 0.15% of the radius: a smooth ball with nothing to place
   anything against. The game draws 20 km, where the same relief is 2.5%, so the preview shrinks
   both together and keeps the silhouette a player actually sees.
   `PreviewIsTheDrawnPlanetToScale` measures the ground in both models rather than trusting the
   settings, and fails if relief is ever scaled against the authored radius instead.

   **What it does:** move existing entries; add new deposits and stations, placed where the
   viewport camera is looking, with their fields edited in the marker's ordinary Details panel;
   and remove entries. Nothing reaches disk until *Write*, so *Discard* is simply rebuilding the
   preview from the file, and a session that ends in a crash has changed no content.

   **What it refuses to write**, naming the row: an empty or duplicated key, a deposit with no item
   or skill, an item or skill key that is not in `data/items/core.json` or `data/skills/core.json`,
   a planet-locked material that would end up on a second body (ADR-0008), a non-positive quantity,
   respawn, level or docking range, and a direction of zero. It also refuses if the file changed on
   disk since it was read, or if the result would not parse.

   **Two things found while building it, both worth keeping:**

   - **Unreal's JSON reader accepts a trailing comma and .NET's does not.** Removing the last entry
     of an array leaves the entry before it ending in one, and a test asserting "the result still
     parses" went green against that bug — the editor reads the file it wrote quite happily, and
     the C# seeder is the machine that matters. `HasDanglingComma` is now checked by the tests and
     by the panel before it saves. Found by deliberately introducing the bug and watching the test
     stay green, which is the only reason it was found at all.
   - **The labels rendered mirrored.** The text component's facing axis was pointed away from the
     camera rather than at it, and the default text material is two-sided — so a label facing away
     is not invisible, it is legible and backwards, which reads as a broken font rather than as a
     rotation. Settled by reading `TextRenderComponent.cpp:1118-1126`, which builds the glyph quads
     in the local YZ plane with the surface normal at +X: the component's +X must point at the eye.
     Found by playtest, because no headless run draws anything.
   - **Deleting a marker with the Delete key is not the same as removing an entry.** The actor goes
     away, so the write simply does not mention it and the deposit stays in the file — a deletion
     that silently does nothing. The panel now refuses to write when it finds a marker was deleted,
     and says to use *Remove selected* instead.
3. **Author in a level and export.** Rejected on the same grounds as above: two sources of truth,
   and the export is required regardless, so the level buys nothing.

Whatever is built, **re-seed after editing** — `dotnet run --project services/SpaceMMO.Api -- --seed`
is the only thing that applies changes under `data/`, and restarting the API does not. The panel
prints that line after every write for the same reason.

**Not verified by a headless run, and cannot be:** that the globe and the markers actually draw,
that dragging a marker snaps it to the ground, that the labels face the camera, and that the menu
entry appears. Everything the tool decides is tested — the parse, the splice, the removal, the
insertion, the comment preservation, the scale of the preview — but the editor half is looked at,
not asserted. See the checklist in the segment report.

**Renaming or removing an entry leaves an orphan in every database that already seeded it.** Found
20 August, on the first key this tool ever generated. `ContentLoader.UpsertResourceNodesAsync`
upserts by key and never deletes: a node whose key has changed is simply a *new* node, and the old
row stays, still servable, forever. The same is true of an entry removed entirely.

That is not new behaviour, and it is defensible — a seeder that deleted whatever was missing from
content would be one mis-pathed file away from emptying a production world. What is new is that this
tool makes renaming and removing one click each, so a trap that used to need a deliberate hand-edit
is now easy to spring. `node_ares_new_1` was authored, seeded, then renamed to
`node_ares_regolith_b`, and the database has both.

Consequences, in order of how much they matter:

- **A key is permanent the moment it is seeded, not the moment it is written.** Choose the real name
  before the first `--seed`, not after. The tool's generated `node_<body>_new_<n>` is a placeholder
  and should never survive to a seed.
- **Removing an entry hides it from nothing.** The row is still there and the API will still serve
  it. Removal is a content decision that needs a database change to finish, and neither this tool nor
  the seeder makes that change.
- Cleaning one up is a hand-written `delete from resource_nodes where key = '...'`, and
  `resource_node_states` restricts on delete, so any node a player has actually gathered from needs
  its state rows dealt with first.

**Not fixed here, deliberately**, because the options all have teeth: a prune step in the seeder is
the destructive one; a `retired` flag in content is a schema change; and a warning at seed time
naming rows that content no longer mentions is the cheap one and is probably right. That is worth its
own task when somebody has an opinion, and it belongs to whoever owns the seeder rather than to 96.

**It found a real bug in its first hour**, which is the argument for having built it: asking which
body to author against to see the result in a playtest turned out to need two files and a client log
to answer, because the drawn body and the populated body were separate settings that disagreed. See
123 — there is one key now.

**What 89 will need on top of this:** a cave is a volume, so it needs a shape gizmo rather than a
point marker, and a schema to write. The document layer is deliberately kind-agnostic — a third
`ESpaceMMOPlaceableKind` and a `FormatEntry` branch is most of what a cave entry would take — but
what a cave *is* in `data/` is 89's decision and is not pre-empted here.

## 97 — Settlements

**Pending. Decided 11 August: a settlement is a cluster of existing station kinds — no new kind.**

A town is several stations placed close together: `Housing` for the homes, `Social` for the square,
`TradingHub` or `Spaceport` where it earns its keep. That needs no enum value, no migration and no
serving change — it is entirely content, authored the way stations already are, and it gives a
settlement a footprint rather than a point for free.

What it does need is a way to say *these stations are one place*: a name a player can be told to go
to, and something that stops a cluster reading as four unrelated cubes in a field. Whether that is a
`settlement` key grouping station entries, or purely a naming convention with no schema at all, is
the next decision — and the second costs nothing, so it is worth trying first and only adding the key
when something actually needs to query by it.

The reasoning below was written when the plan was a new `StationKind`. It is kept because the second
half of it still applies with more force: whatever a settlement is made of, it will render as
identical engine cubes until somebody gives stations a look.

`StationKind` in `services/SpaceMMO.Domain/Universe/UniverseEnums.cs` already carries `TradingHub`,
`Spaceport`, `Housing`, `Social` and `Capital`, so adding a value is a one-line change plus content.
Two things found while checking that, both worth knowing before starting:

**Do not call it `Settlement`.** That word is already taken, and not loosely: `Domain/Market/
Settlement.cs`, `SettlementTests`, `SettlementIntegrationTests` and `MarketService` all use it for
the settling of trades. A `StationKind.Settlement` would collide with the market domain in every
search anyone ever runs. `Outpost`, `Colony` or `Town` are all free.

**Adding the kind is nearly free; making it look like one is not.** The client treats `kind` as an
opaque `FString` — parsed by `TryGetStringField` and, as far as the code shows, used only in a log
line at `SpaceMMOStationActor.cpp:122`. Every station is the same engine cube scaled and lifted onto
the terrain, whatever its kind. So the enum value, the JSON and the serving cost almost nothing, and
the entire visible difference between a trading hub and a town is work that does not exist yet.

Also worth deciding rather than drifting into: whether a settlement is one station with a bigger
footprint, or several stations of existing kinds placed close together — `Housing` and `Social`
already describe parts of what a town is, and a cluster might get there with no new kind at all.

### How a town is likely to be built, sketched 19 August

**Not a decision — reasoning, written down so it is not re-derived.** It came out of a question Joe
asked after 96 was built: how do custom assets, walls, fountains and crafting stations get into a
city? Three layers, and the split follows the rule ADR-0002 already set — *does the server need to
know it exists?*

1. **What the server must know is content**, in `data/`, placed with 96's tool: the station entries.
   Key, kind, direction, docking range. Crafting, storage and the market are station-scoped
   interactions and the spine already exists — `InventoryKind.StationHangar` is a per-station
   inventory carrying a `StationId`, and market orders are per station. A "bank" is close to free.
   `Housing` is an enum value with no behaviour behind it.
2. **What the server must never know is assets**: walls, a fountain, what the place looks like.
3. **The join is one anchor.** Five separately placed cubes will not read as a town. The likely shape
   is a prefab — one Blueprint or level instance holding the props — anchored to a *single* authored
   direction, with its interactive parts referencing station keys. `data/` owns where it is and what
   can be done there; the `.uasset` owns what it looks like. That stays one source of truth only as
   long as there is exactly one authored anchor: **the prefab must never carry a second opinion about
   position**, which is the same failure 96 exists to prevent, one level up.

**The hard part, and it is not the assets.** A prefab is flat and a planet is not. A town on a
hillside needs the ground levelled where it sits, which means the height field has to be overridden
inside an authored region — and the client and the dedicated server must agree about it, because a
player walks on it. That is ADR-0011's machinery pointed at a different problem, and it is why 89
should know this exists before it designs its lookup. See the note there.

**The cheap first step is 124**, which gives a station a mesh per kind and needs none of the above.

## 124 — A station is an engine cube, whatever kind it is

**Done 23 August.** Raised 19 August, out of the same question as the sketch in 97. Belongs to
**M7 — a world worth being in**, which already names settlements.

`USpaceMMOStationSettings` maps station kind to mesh and to size, with a per-key override, in
`DefaultGame.ini` — the deposit settings class copied deliberately rather than reinvented, down to
keying by the authored key rather than the database id and holding soft references.

**Sizes are per kind now**, which the single compiled constant could not express: Capital 40 m,
Spaceport 35, TradingHub 25, Social 12, Housing 8. The old value was 25 for everything, judged
against the horizon — on a 20 km planet that is about 260 m from eye height, so a 60 m building
subtends thirteen degrees and reads as the size of the visible world. Twenty-five metres of house
was the absurdity that came with one value for all five.

**Engine primitives as placeholders**, agreed with Joe: a cone for the Capital, a cylinder for the
Spaceport, a cube for the TradingHub, a sphere for Social, a small cube for Housing. Five
distinguishable silhouettes beat one cube five times, nothing needed authoring, and swapping in a
real building later is one line each. Housing and TradingHub share the cube and differ threefold in
size, which is honest rather than ideal.

**The scale is fitted to the mesh** rather than divided by the engine cube's known hundred
centimetres, which was right exactly as long as every station was that cube. `ScaleFitsTheMesh`
asserts the new arithmetic reproduces the old number for that case, so nothing changed size the day
it landed.

**Two things worth keeping:**

- **`EveryAuthoredKindHasALook` earned itself on its first run.** It reads the station kinds out of
  `origin.json` and asserts each has a mesh and a size configured, and it immediately failed —
  because the ini syntax was invented rather than copied. A `TMap` is written as one assignment with
  quoted values, exactly as `USpaceMMODepositSettings.Meshes` two sections above it had been doing
  all along; the `+Key=(("A", B))` form per line is for arrays and quietly does not populate the
  map. The proven example was ten lines up the same file.
- **A config class loads the ini into every instance it constructs**, not only into the class
  default. A test that built a fresh settings object and asserted "an unmapped kind resolves to
  nothing" was really asserting against whatever content happened to be shipped that week. The
  resolution-order tests empty the maps first, and say why.

**A kind may name a Blueprint instead of a mesh**, added 24 August when Joe bought a modular hangar
kit and asked how real art should reach the game. `BlueprintsByKind` and `BlueprintsByKey` hold a
`TSoftClassPtr<AActor>`, resolved before the mesh — where a kind has both, the mesh is the
placeholder somebody has now replaced.

**Why a Blueprint rather than a merged mesh.** A bought kit arrives as dozens of pieces with their
own materials, collision and LODs, and arranging them in a Blueprint keeps all of it while letting
the arrangement be edited without re-baking. It is also what 97 needs: a settlement is a prefab
holding props, and later a door or a vendor marker, none of which a static mesh can carry. Merging
into one mesh stays available as an optimisation for whichever stations turn out to be expensive to
draw.

**Carried on a `UChildActorComponent`**, not a hand-spawned actor, because it already solves the
three things doing it by hand gets wrong — spawning the class, attaching it, and destroying it with
the station. `Configure` runs before `FinishSpawning`, which is the worst possible moment to be
spawning something else.

**A Blueprint is drawn at the size it was authored** and never fitted. The component uses absolute
scale so the mesh path's fitting multiplier cannot reach it: a building should be the size it was
built, and multiplying that by a number chosen to fit an engine cube into twenty-five metres would
be a second opinion about how big a hangar is. `SizeMetresByKind` therefore applies only to the mesh
path, where it exists because engine primitives have no natural size at all.

**The path must end in `_C`.** That is the generated class rather than the asset, and without it the
load fails and the station quietly keeps its cube — the same trap as `CharacterAnimClass` in 125.
The warning names it explicitly for that reason.

**And the rule that matters more than any of it: the Blueprint must not know where it is.** Where a
station stands is content — a direction in `origin.json`, seeded, served over HTTP — and the class
only ever describes local geometry. A prefab that also remembered a world position would be a second
answer to "where is it", which is the failure 96 exists to prevent, one level up.

**What this does not do**, said plainly so it is not mistaken for the town: it puts a distinguishable
building where each station is. It does not lay out a settlement, does not place props, and does not
level the ground under one. Those are 97 and 89. Stations also still have no collision — contact is
`FPlanetTerrain` and docking is measured — so a hangar is scenery you walk through until somebody
decides interiors are real.

**What was true before this, verified and not inferred:** the client treated `kind` as an opaque
`FString` and used it in exactly one place — a log line at `SpaceMMOStationActor.cpp:122`. Every station in the game is the same
engine cube, scaled and lifted onto the terrain, whether it is a trading hub, a spaceport or
somebody's house. 97 already said this and it is still true: the enum, the JSON and the serving cost
almost nothing, and the entire visible difference is work that does not exist.

**This is a solved shape in this codebase, so solve it the same way.** Deposits had the identical
problem — one hard-coded engine cylinder for every material — and `USpaceMMODepositSettings` fixed
it: item key to soft mesh reference, in `DefaultGame.ini`, so a new ore is a settings entry rather
than a recompile and the mapping lands somewhere a diff will show it. Two details from that class are
worth copying rather than rediscovering:

- **Key by the authored key, never by the database id.** Ids are assigned by whichever database
  seeded last; a mapping keyed by id points at the wrong building the first time the database is
  rebuilt in a different order.
- **Soft references**, so a world with one station does not pay to load every model in the
  catalogue.

Keyed by `StationKind` first — there are five and they are what a look would follow — with an
optional per-key override, so one named station can differ without inventing a kind for it. That
override is also what a settlement's anchor would use later.

`FDepositPlacement::UniformScale` and `BaseLift` already absorb the two things that differ between
any two models somebody exports — how large it was authored, and where its pivot sits — as pure
statics with tests. A station wants exactly the same arithmetic at a different target size, so this
is a reuse rather than a rewrite.

**What this does not do**, said plainly so it is not mistaken for the town: it puts a distinguishable
building where each station is. It does not lay out a settlement, does not place props, and does not
level the ground under one.

## 125 — The character is a tube

**Done 22 August**, confirmed by playtest: a rigged human runs, jumps and falls on the planet, turns
to face where it is going, and is hidden in first person. Raised 20 August by Joe, wanting the game
to look like a game. Belongs to **M7 — a world worth being in**.

**Built so far: the pawn can wear a model.** A `USkeletalMeshComponent` on
`ASpaceMMOCharacterPawn`, with the model, the animation blueprint and how the mesh sits on the pawn
all read from `DefaultGame.ini` — the same reasoning as the terrain material and the deposit meshes:
deciding how something looks means trying a value and looking at it, and a rebuild in the middle of
that loop is how people stop iterating. The placeholder cylinder stays as a fallback when nothing is
configured or the model fails to load, for the reason the deposit settings give: an invisible
character reads as the player not existing, which is far worse than an ugly one.

**Two things that made this much cheaper than expected, both verified rather than assumed:**

- **The rig uses UE5 mannequin bone names** — `pelvis`, `spine_01`..`spine_05`, `thigh_/calf_/foot_`,
  five spine bones and not four. Read out of the imported skeleton asset rather than guessed. So the
  mesh could simply be bound to the skeleton the animation library already uses, and no retargeting
  was needed at all. Confirmed working by Joe the same day: the library's animations preview on the
  character.
- **There are two `SK_Mannequin` skeletons in the project**, one under `Characters/Mannequins` and
  one under `FreeAnimationLibrary/Demo`, and the animations are bound to the second. Binding to the
  wrong twin would have left everything looking correct with no animation playable. Found by reading
  which skeleton `anim_Jog_Loop_Fwd` actually references.

Assigning the skeleton added the rig's face bones (`c_eye_*`, `eyelid_*`, `c_jawbone_x`) to the
library's `SK_Mannequin`, which is a tracked vendor asset. Nothing animates them, so they hold their
bind pose; re-importing that library would drop them and need the dialog answering again.

**What the animation blueprint has to read, and it is all published now:**
`GetGroundSpeedMetresPerSecond`, `GetMoveDirectionDegrees`, `GetVerticalSpeedMetresPerSecond` and
`IsOnGround`, all `BlueprintPure` on the pawn and all backed by pure statics on
`FCharacterWalkModel` with headless tests. Three details in there are the ones worth not
rediscovering:

- **Ground speed is not speed.** A character stepping off a ledge is moving fast and walking
  nowhere; a blend space driven by total speed sprints harder the further it falls.
- **Direction is measured against the surface normal, never world Z.** The same lesson the walk
  model, the camera and the terrain material each learned separately. `MoveDirectionIsLocal` checks
  all four headings twice — once at a pole where up happens to be world Z, once on the equator where
  it is not — and was verified by substituting world up and watching only the equator case fail.
- **Vertical speed keeps its sign**, because that is what tells a jump from a fall, and they are
  different animations.

Animation is drawn, never simulated: the server owns where a person is, and no pose may argue with
it. Nothing here uses root motion, and every value an animation blueprint reads is filled on remote
pawns too — `FollowServerState` writes the same walk state from what the server replicated, so other
players animate rather than sliding about in a bind pose. Checked by reading it, before it could
become a playtest.

**How it was finished:**

1. The animation blueprint. **Specified 20 August**, below, and built 22 August.

   Create it on the **FreeAnimationLibrary `SK_Mannequin`** — the skeleton the mesh was bound to,
   not the `Characters/Mannequins` twin — at `/Game/Characters/Human/ABP_Human`. Set **Root Motion
   Mode to Ignore Root Motion** in its class defaults: the server owns where a character is, and
   root motion is how a pose gets to argue with it.

   **It is `Ignore Root Motion`, not `No Root Motion Extraction`**, and this spec said the wrong one
   for a day. The engine's own comments settle it — `NoRootMotionExtraction` is "leave root motion in
   animation", which keeps the root translation in the pose and walks the mesh away from the actor;
   `IgnoreRootMotion` is "extract root motion but do not apply it", which is the one that holds the
   mesh on the character. The symptom of getting it wrong is a character that drifts off the middle
   of the screen while moving, and a backward animation that strikes its pose and then slides.

   **`BS_Human_Locomotion`**, a blend space on the same skeleton. Horizontal axis `Direction`,
   -180..180, 4 divisions. Vertical axis `Speed`, 0..6, 3 divisions — metres per second, matching
   what the pawn publishes, with the jog row at the 6 m/s the walk config caps at.

   | Speed | -180 | -90 | 0 | +90 | +180 |
   |---|---|---|---|---|---|
   | 0 | `anim_Idle` | `anim_Idle` | `anim_Idle` | `anim_Idle` | `anim_Idle` |
   | 2 | `anim_Walk_Bwd_Loop_L` | `anim_Walk_Left_Loop` | `anim_Walk_Fwd_Loop_L` | `anim_Walk_Right_Loop` | `anim_Walk_Bwd_Loop_L` |
   | 6 | `anim_Jog_Loop_Bwd` | `anim_Jog_Loop_Left_L` | `anim_Jog_Loop_Fwd` | `anim_Jog_Loop_Right_L` | `anim_Jog_Loop_Bwd` |

   Both ±180 columns hold the same backward asset so the blend has somewhere to go when direction
   wraps. Every sample is an `_L` variant where there is a choice: those suffixes are which foot
   leads, and mixing them inside one blend space is foot sliding wherever the blend crosses between
   them.

   **Event graph**, on Event Blueprint Update Animation: `Try Get Pawn Owner`, cast to
   `SpaceMMOCharacterPawn`, and read `Speed` from `GetGroundSpeedMetresPerSecond`, `Direction` from
   `GetMoveDirectionDegrees`, `VerticalSpeed` from `GetVerticalSpeedMetresPerSecond` and
   `IsGrounded` from `IsOnGround`. A failed cast leaves them zero and the character idles, rather
   than erroring every frame.

   **State machine**: `Grounded` playing the blend space, `JumpStart` playing
   `anim_InPlace_Jump_L` once, `Falling` looping `anim_FallLoop_01_L`.

   | From → To | Condition | Blend |
   |---|---|---|
   | Grounded → JumpStart | `NOT IsGrounded AND VerticalSpeed > 0.1` | 0.05 |
   | Grounded → Falling | `NOT IsGrounded AND VerticalSpeed <= 0.1` | 0.20 |
   | JumpStart → Falling | `VerticalSpeed <= 0.0` | 0.15 |
   | JumpStart → Grounded | `IsGrounded` | 0.10 |
   | Falling → Grounded | `IsGrounded` | 0.15 |

   The sign of vertical speed is what separates jumping from walking off a ledge, which is why it is
   published with its sign rather than as a magnitude. `JumpStart → Grounded` looks redundant and is
   not: a jump that lands before its takeoff animation finishes has nowhere else to go, and stays
   stuck in the pose.

   `anim_LandRoll_R` is deliberately unused. It is a full roll and reads as absurd after a small
   hop; it is worth a fourth state later, gated on how hard the landing was, which is vertical speed
   at the moment `IsOnGround` becomes true.

   Then `CharacterAnimClass=/Game/Characters/Human/ABP_Human.ABP_Human_C` in `DefaultGame.ini`.
   **The `_C` matters** — that is the generated class rather than the asset, and without it the load
   fails and the character stands in its bind pose, which the log says out loud.

   **What was built differs from that spec in one way**, and the reason is worth keeping: the blend
   space is one-dimensional, on speed alone — `anim_Idle`, `anim_Walk_Fwd_Loop_L`,
   `anim_Jog_Loop_Fwd` — because the body now turns to face travel, and a character who faces where
   they are going only ever runs forward. See below.
2. Judge the model on the planet: whether `CharacterMeshRotation` is right, whether it stands on the
   ground rather than in it, and whether the third-person boom still frames a person rather than a
   cylinder. All three are config or a number, not a rebuild. **All three passed 20 August**, after
   the height fix below.

   **Done 20 August, and it found one.** Facing and footing were right first time; the character was
   half size. It read on screen as the ore deposit being enormous, and the log settled it in one
   line rather than by argument — the standing-gap diagnostic, changed the same day to measure
   whichever body is drawn, reported the model spanning 0..98 cm. A deposit is fitted to a 300 cm
   box, and 300 ÷ 98 is exactly the ratio on screen.

   Fixed the way deposits already solve it: `CharacterHeightCentimetres`, default 180, with the mesh
   uniformly scaled to stand that tall and the log naming the authored height as well as the applied
   scale — so a model exported at the wrong size stays visible as a fact rather than being silently
   corrected forever. 180 because everything else on the pawn was built around it: the placeholder
   tube was 180, and the two cameras sit at 160 and 165, eye height on a person that tall.

   **The cheap fix, not the correct one**, and it is worth saying which. Anything later attached to a
   socket — a mining laser in a hand — inherits the multiplier and has to remember it. Re-exporting
   the model at human scale and setting the height to zero is the version with one authority instead
   of two.
3. **First person hides the whole body**, agreed with Joe rather than hiding only the head.
   Confirmed by playtest, 20 August.

**Left undone deliberately:** `anim_LandRoll_R` is still unused, because a full roll after a small
hop reads as absurd; it wants a fourth state gated on how hard the landing was, which is vertical
speed at the moment `IsOnGround` becomes true. The lateral and backward jog clips are unused for the
reason below. And the model is still scaled 1.836 at runtime rather than exported at human scale,
which is fine until something is attached to a hand socket and inherits the multiplier.

### The clips are angled runs, not strafes, so the body turns instead

The library's `Jog_Loop_Left_L` and its siblings are not what their names suggest: previewing one
shows the whole upper body rotated away and the head turned, rather than a torso square to the
camera with the feet crossing over. In game that read as *running left while facing right*, which is
neither a strafe nor a turn.

Decided with Joe, 22 August: **the drawn body turns to face the direction of travel**, and the
lateral clips are not used at all.

**Mesh only. Nothing the server simulates changed.** The pawn still faces the mouse and still
strafes; `bCharacterFacesTravel` swings the skeletal mesh yaw toward the travel direction and does
nothing else. The walk model stays pure, tested, and identical on the dedicated server — which is
the reason it was done this way rather than by making the character genuinely rotate. That version
needs a rotate-toward-heading behaviour inside the replicated simulation and a camera decoupled from
the pawn, and it changes how the game plays rather than how it looks.

It also collapsed two problems rather than solving them. With the body facing travel the blend space
needs one dimension and three samples, so the misnamed lateral clips and the backward clip that
would not animate are simply never played.

`TurnTowards` is a pure static with tests, and the wrap is the test that matters: turning from 170
degrees to -170 is a twenty degree step, not a three hundred and forty degree spin, and running
backwards flips that sign on numerical noise every frame. Verified by substituting the naive
difference and watching it go red. The same discontinuity had already frozen the blend space earlier
the same day, which is how it earned a test here.

Turn rate, threshold and the behaviour itself are config, because 720 degrees per second is a feel
value and feel is judged by looking.

### Root motion reached the pose, and only `Force Root Lock` stopped it

**Four wrong answers before the right one**, all recorded because each looked correct at the time.

The symptom: the drawn body ran ahead of the actor by up to seven metres, snapped back, and did it
again. `SpaceMMO.LogCharacterDraw` measured it as a clean sawtooth once it was pointed at the right
object.

- **`No Root Motion Extraction` was wrong**, and this task's own spec had said it. The engine
  comment is "leave root motion in animation", which is the opposite of what was wanted.
- **`Ignore Root Motion` did not fix it**, though the mode was confirmed applied by reading it off
  the running instance rather than the saved asset.
- **`Root Motion From Everything` did not fix it either.**
- **`Enable Root Motion` was unchecked on every clip**, which is what made all three irrelevant.
  `AnimationDecompression.cpp:274` locks the root only when
  `(bExtractRootMotion && bEnableRootMotion) || bForceRootLock`. With the middle term false no
  instance mode can satisfy the left half, and `bForceRootLock` is the only term left — its own
  engine comment reads "Force Root Bone Lock even if Root Motion is not enabled".

**The fix is `Force Root Lock` ticked on every clip**, done in one pass through Asset Actions → Edit
Selection in Property Matrix. `Enable Root Motion` stays off: it means "this clip drives the
character", and movement here belongs to the server.

An earlier reading claimed root motion *was* enabled on those clips. That was wrong and worth
naming: the asset binaries were grepped for the property name and its presence reported as the value
being true. A name in an asset table is not a value. It was an inference presented as a measurement,
which is the same mistake as the one below.

### "The character is not centred while moving" — measured, 20 August

Reported from a screenshot with the character hard against the left edge of the screen. **Three
causes were proposed and all three were wrong**, which is the point at which this project's own rule
says to stop arguing and print numbers.

Wrong guess one: the root motion mode, which was genuinely wrong in the spec — `IgnoreRootMotion`
rather than `NoRootMotionExtraction` — but changing it did not fix the symptom. Wrong guess two:
that the running session had never picked the change up, which was true of that session and still
did not fix it on a clean one. Wrong guess three: an instrument that measured the angle from the
camera to the *actor origin*, which is the character's feet, and duly reported a constant 20 degrees
off centre. That is `atan(160/430)` — the geometry of a camera at neck height looking level — and it
was a number the diagnostic invented rather than found.

`SpaceMMO.LogCharacterDraw` is what settled it, once it measured the character's middle, split the
offset into the camera's own sideways and vertical axes, and sampled every frame rather than once a
second. Across 47 seconds of deliberately hard turns:

- **Sideways: 0.0 to 1.6 degrees, never more.** The character is horizontally centred at all times.
- **Vertical: 9.7 degrees, steady**, which is the middle of a 180 cm character seen from a camera
  400 cm back and 160 cm up. Expected.
- **Vertical spikes to 38 degrees**, which are mouse-look: `LookUp` pitches the camera boom, so
  looking up and down swings the character in frame. Also expected.

So the original screenshot was the root motion leak — a pose dragging the mesh in the direction of
travel — and it is fixed. What remains is the framing: the character sits slightly low because the
camera looks level from neck height, which is a tuning preference rather than a fault.

**Two things kept from this**, both about the diagnostic rather than the bug:

- A once-a-second sample cannot see a transient. The first version reported the same steady number
  for a character that swung wide and came back as for one that never moved.
- **A console variable resets every run**, so a run where nobody set it writes no lines at all — and
  a log with no diagnostic in it looks exactly like a run where nothing was wrong. That cost a whole
  round trip. The switch now says whether it is on or off at startup, so "off" is a fact in the log
  rather than an absence from it.
- **It measured the actor, which is bolted to the camera boom**, and so reported zero degrees off
  centre whatever was on screen. It proved the actor was centred, which was never the question: a
  player looks at the skinned mesh, and a pose can walk that seven metres away while the actor it
  hangs from does not move at all. It reads the pelvis bone in world space now. Two rounds were
  spent on a number that could not have detected the fault.

**Not fixed, and worth knowing:** the rig carries Auto-Rig Pro controller bones (`c_` prefix) and a
stray `OBroot`, which are Blender-side scaffolding rather than anything the game needs to evaluate.
Re-exporting with deform bones only would make the skeleton leaner. It costs nothing today, so it is
recorded rather than done.

## 126 — The starter world was a quarter of a planet away from the spawn

**Done 24 August**, found while trying to look at a station up close and measured rather than
argued about. Belongs to **M7 — a world worth being in**.

`station_capital_hub` and all four starter deposits sat at direction `[-1, 0, 0]` while a character
spawns at `[0, 0, 1]` — **exactly 90 degrees apart, which on the drawn 20 km planet is 31.4 km of
walking**. The only thing at the spawn was `node_test_player_spawn_ferrite_a`, the deposit authored
with the capture key when 96's first option was built.

So the onboarding chain read: arrive, find one ferrite deposit you cannot mine without a laser you
have not crafted, and walk 31 km to reach the scrap that step one actually asks for.

**Nobody moved the content. The spawn moved.** Task 120 put players on the ground at `+Z` on 18
August, and the placement it landed next to was never revisited. Every comment in `origin.json` went
on describing the old arrangement, including one that said in as many words:

> A new player should not have to circumnavigate a planet to find step one, and a deposit they
> cannot find is indistinguishable from one that does not exist.

That sentence was an intention that had quietly become false, which is the specific failure this
file's own rules keep warning about — a note that describes what somebody meant rather than what is
true, sitting next to content nobody re-measured.

**Fixed by rotating the cluster, not by re-placing it.** A quarter turn about Y — `(x, y, z)` to
`(z, y, -x)` — maps `-X` onto `+Z` and preserves every deposit's position relative to its
neighbours, so the layout somebody chose is intact and only the face changed. Then the whole cluster
is nudged 1.5 degrees, about 520 m, so a 25 m building is not standing on the arrival point.

| | Was | Now |
|---|---|---|
| `station_capital_hub` | 31.4 km | 0.52 km |
| `node_capital_ferrite_a` | 31.4 km | 0.66 km |
| `node_capital_ferrite_b` | 30.9 km | 1.06 km |
| `node_capital_scrap_a` | 31.7 km | 0.85 km |
| `node_capital_scrap_b` | 31.8 km | 0.65 km |

Five changed lines, all `direction`, every comment intact — the same property 96's tool guarantees,
because it is the same operation. The stale comments were rewritten to say where things are now and
to record that the old claim had been false for weeks. Verified in Postgres after seeding rather
than assumed from the file.

**Done by arithmetic rather than with 96's tool, deliberately.** Dragging is for "put it where it
looks good"; rotating a cluster 90 degrees while preserving its internal layout is a computation,
and doing it by hand would have lost the relative spacing that was authored on purpose.

**A test failed on the comment rewrite, and it was right to.**
`SpaceMMO.Authoring.MovingRewritesOnlyTheDirection` proved the splice does not eat comments by
asserting a literal sentence from `origin.json` — so rewording the content turned it red. The
property was right and the check was brittle in the same way asserting counts of shipped content is.
It now reads the entry's comment out of the file first and asserts *that* survives, whatever it
says. Verified by making the splice eat sixty characters of the line above and watching it, and
`CommentsSurviveEveryEdit`, both go red.

**What this does not settle:** whether `+Z` is the right place to arrive at all. The deposits'
original comments talked about the face a ship approaching from the system origin reaches, which is
a real consideration once landing somewhere other than the spawn is a thing anybody does. This moved
the content to the players rather than deciding where players should be.

## 127 — A-02 Capital Hub, greyboxed from the plan set

**Done 25 August.** Belongs to **M7 — a world worth being in**, alongside 97 and 124. Nothing in
the game references it yet; this is the drawing turned into geometry so it can be argued with.

`tools/greybox/a02_capital_hub.py` builds sheet A-02 in Blender headless, writing a `.blend`, an
FBX and six preview renders into whatever `--out` names. Rerunning it is the only way any of them
should ever change — the numbers live in the script, not in the artefacts.

**Only the FBX is kept here**, in `client/RawContent/Stations/A02_CapitalHub/`, because it is what
the engine consumes. The `.blend` and the renders live in Joe's Blender directory outside this
repository, on the same reasoning as a83ed80: a bought kit and a modelling scratch file are raw
material, not a dependency of the build. Nothing is lost by that as long as the script is here,
which is the point of the script being here.

**The scale came off the sheet's own dimension line**, not off a guess: A-02's 40 m dimension spans
SVG x=30..430, so 10 SVG units = 1 metre, and every wall centreline, door gap and service rectangle
in the file is read from the drawn paths at that scale. The 6 m main entrance and the 8.0 x 2.5 m
supply counter both fall out of it exactly, which is what says the scale is right.

**The script asserts the model against the sheet's printed room schedule** before it builds
anything — trade floor 552, offices 320, hangar 184, departures 184, cores 216, arrival hall 144,
gross 1600, eight terminals, six alcoves. A mis-transcribed coordinate fails the run rather than
turning up in a screenshot days later. This is the same discipline as
`SpaceMMO.Terrain.HasSlopesToShade`: measure the artefact, not the thing that configures it.

**The plan gives widths and areas, and no heights at all.** Door heads (3 m, 3.5 m at the two
entrances, 4 m at the arrival opening) and every service element's height are the greybox's
invention, flagged in the script. So is the Level 01 floor at 4.5 m, which is the only reading that
makes note 6's "9 m over the trade floor, 4 m elsewhere" close.

**Two things the plan does not settle, both left as drawn and noted:**

- **The alcove fronts.** The sheet draws a partition clean across each of the six alcoves with no
  door gap, which would seal them. Built as a 1.1 m counter, because an alcove you cannot enter is
  not an alcove and a career giver stands behind a counter. One constant to change.
- **The Level 01 south core wall is 0.8 m south of the Level 00 wall below it** (y=31.8 against
  y=31.0). Drawn that way, kept that way. It reads as a drafting tolerance rather than intent, but
  the greybox shows the offset rather than quietly correcting it.

**Superseded before it was built, on purpose.** A-02 note 5 and the plan set's build order both say
A-07 Borlash City replaces this on `body_capital` and that A-02 is deferred indefinitely. It was
greyboxed anyway as the pattern for a large hub, and because a 40 m two-level shell is the thing
R2 is about — see below.

**Blocked-on, and what it does not touch:** nothing here changes `origin.json`, `DefaultGame.ini`
or any Blueprint. It was blocked on R2 of the plan set — the capital was authored as a
`TradingHub`, so the 40 m footprint this sheet is drawn to was not the one the game used. **Fixed
the same day in 128**, which is what makes this sheet's dimensions and the game's agree.

**Amended 26 August: it flickered, and the reason was that every junction met exactly.** Joe opened
the `.blend` and reported meshes fighting, worst around Level 01. The first build put wall tops on
the slab top at 4.5, cut slab edges to the wall faces they abutted, and stood everything on the
surface it sat on. All of that is correct, and all of it is unrenderable: two coplanar faces facing
the same way at the same depth have nothing to break the tie.

**Measured rather than argued.** `report_coincident_faces` walks every pair of solids and reports
same-facing coplanar faces with overlapping area. It found **155 pairs**, the worst 20 m², and the
top of the list was `GB_L00_Walls vs GB_L01_Slab` at `z=4.5` — which is exactly the floor Joe named.
Reasoning about it from the source would have been guessing; the numbers named the plane.

**The rule now is that solids overlap rather than touch**, by a `KNIT` of 0.1 m. Wall tops die
inside the slab, slab edges die inside the walls, the roof soffit dips below every wall top, and
anything standing on a floor starts below its surface. Nothing looks different, because a face
buried in another solid was never visible.

**Two of the 155 were not knitting problems but modelling ones**, and both are worth keeping:

- **The 8 m opening had a lintel that could not exist.** Its head is at 4.0 m, which *is* the slab
  soffit, so the lintel was a 0.3 m sliver whose underside lay in the ceiling plane. The slab is
  the head. Deleted.
- **25 treads, not 26.** The stair drew a final tread whose top face was the Level 01 floor it
  landed on. The slab is the twenty-sixth tread, and the last riser is the step onto it.

**The check now grades by material, which is the honest measure.** 172 coincidences remain and are
deliberate: same-facing coplanar faces where *both* solids carry the same material shade
identically, so the depth test ties without flickering — butt joints between two wall segments are
the common case. 132 more are sealed inside a third solid and cannot be seen at all. What the run
now asserts is **zero coincidences across two materials**, which is the set that actually shows.

**The roof was briefly given a 0.3 m oversail** to dodge a coincidence with the perimeter face,
which quietly grew the envelope to 41.1 m. Reverted to an inset edge: fixing a rendering fault is
not licence to change the building, and the sheet says 40.5 m over the walls.

---

## 128 — StationKind.Capital was configured and authored on nothing

**Done 25 August**, from R2 of the Origin Station Plans, which 127 named as the item blocking any
of that greybox reaching a station. Belongs to **M7 — a world worth being in**.

`DefaultGame.ini` has given `Capital` a cone at 40 m since 124. `origin.json` authored
`station_capital_hub` as `kind: TradingHub`, so **the Capital entry had never once been exercised**
and the capital drew the same 25 m cube as every outpost on every homeworld. It had looked
different for a while, which is what hid this: `BlueprintsByKey` pointed that one key at the bought
kit's example building. a83ed80 commented that line out for being a dangling reference in a fresh
clone, and the capital went back to being a cube with nothing anywhere saying it should not be.

**One word, as R2 said**: `"kind": "Capital"`, plus a re-seed. Verified in Postgres rather than
inferred from the seed's success line — `stations` now reads `station_capital_hub | Capital`, and
with no `MeshesByKey` entry and `BlueprintsByKey` commented out it resolves to the cone at 40 m.

**Why the existing test could not catch it, and why the obvious new test would be wrong.**
`EveryAuthoredKindHasALook` reads the kinds out of `origin.json` and asserts each has a mesh and a
size configured. It checks that *authored* kinds have a look, not that *configured* kinds are
authored, so a kind sitting in the ini with nothing pointing at it is invisible to it. Inverting it
— assert every configured kind is authored — was considered and rejected: `Social` and `Housing`
are configured today and authored by nothing on purpose, ahead of the content that will use them,
and a test that went red for them would be reporting the config working as intended. The actual
fault was narrower and is not generically testable: a station called "Capital Trading Hub", sitting
on `body_capital`, was not of kind `Capital`. Nothing but reading it catches that.

**Nothing branches on kind**, which is R9 of the same plan set and is why this is a content change
and not a behavioural one. Every `StationKind` reference outside the enum is a test fixture
building its own station. Quest 7 targets the capital by key in `main-story.json`, not by kind, so
`intro_fly_to_capital` is untouched.

**The direction comment was stale in the same edit.** It justified the placement as "far enough
that a 25 m building is not standing on top of the arrival point"; the building is 40 m now. The
500 m still holds, and 40 m is visible from further away than 25 m was, so the placement did not
need to move — only the sentence explaining it.

## 129 — A station stood on the wrong ground, about half the time

**Done 26 August**, found by playtest: the same build put the A-02 capital hub on the ground one
run and roughly a hundred metres above it the next, with nothing changed between them. Belongs to
**M7 — a world worth being in**.

**A race, and the log timings prove which one.** `FetchBodies()` and `FetchStations()` go out in
parallel at world begin play. Two world subsystems then subscribe to the *same* `OnBodiesLoaded`
broadcast:

- `USpaceMMOTerrainPaintSubsystem` reshapes the planet from that body's authored terrain — the
  capital is seed 20260805, relief 0.35 km, frequency 6.0.
- `USpaceMMODepositSubsystem` places stations, reading `PlanetActor->GetTerrainConfig()` at that
  instant.

When the stations response lands first, placement happens *inside* the bodies broadcast and races
the reshape. Lose it and the station is positioned against the compiled-in default terrain — seed
20260801, relief 0.5, frequency 12, from `USpaceMMOWorldSubsystem::StartingPlanetTerrain` — and
then the ground is reshaped underneath it and never re-derived. The difference between two height
fields at one direction is the hundred metres. Win it and everything lines up. Nothing in between,
which is why it flipped cleanly rather than drifting.

**The gate had two of its three inputs.** `PlaceStationsWhenReady` already existed and its comment
reasons carefully about stations and bodies arriving in either order — that ordering had bitten
before and been fixed. Nobody added the third thing placement depends on: the shape of the ground it
is placing against.

`USpaceMMOTerrainPaintSubsystem` now broadcasts `OnPlanetsPainted` once the planets have the shape
they will keep, and the gate waits for it. Two details carry their own comments because both are
ways this fix could have been written wrong:

- **The signal fires even when a body has no authored terrain to apply.** A body nobody has shaped
  is a working state, and a gate waiting for a signal that only fires on the interesting path
  deadlocks into a world with no stations in it and nothing in the log about why.
- **The speculative paint at world begin play does not count as settled.** It runs before anything
  has arrived, and treating "nothing to do yet" as "settled" reopens exactly the race being closed.

**Verified by the thing that found it**, because a race cannot be reproduced headlessly. Across
restarts the log now shows the settle line before placement every time, and two different gaps —
1763 ms on the ordering where the ground settled first and stations arrived later, 3 ms on the
ordering where they were already waiting and the paint released them. Both orderings, both correct.

**Deposits were never affected, but only by accident.** `FetchDeposits` is issued *from* the bodies
handler, so its response cannot arrive until that broadcast has finished and the terrain is settled.
That is safety by ordering rather than by statement, and it breaks silently if anyone ever moves
that fetch earlier.

### The diagnostic that could not see it, which is the part worth keeping

A station's placement was already logged as "placed 0.0 m above the ground at its direction", added
the day before to settle whether a floating building was a pivot bug or terrain. It read zero on
every run, including the broken ones.

It compared the station's position against **the terrain config the station itself was holding** —
the same stale one it had been placed with. Perfectly self-consistent, and structurally incapable of
detecting this fault: the station and its own copy of the ground agreed exactly, while both
disagreed with the planet everybody could see.

That was the third instrument in two days to measure a thing against itself rather than against what
it is supposed to agree with. The others were an off-centre check that measured the actor — which is
bolted to the camera boom and therefore always centred — rather than the skinned mesh a player looks
at, and a standing-gap check that measured the character's feet, which are below the camera's aim by
construction. Each read a confident number that could not have been wrong, and each sent somebody
looking in the wrong place.

**So placement now names the terrain seed it used.** If a station is ever placed against 20260801
while the capital is 20260805, that line says so outright, and no reasoning about pivots is needed.

## 130 — Things you cannot walk through

**Done 30 August**, bar the roof — see task 133 for why that one asset is a re-import nobody needs to
do today. Belongs to **M7 — a world worth being in**, and implements
[ADR-0013](adr/0013-terrain-is-a-function-everything-else-collides.md), accepted 26 August: terrain
stays a pure height function with no collision geometry at all, and everything standing on it —
ships, deposits, buildings — gets ordinary Unreal collision, queried rather than simulated.

**Query-only, never simulated,** for the same reason the planet has none: where a ship is comes from
the flight model and the server, and a physics body would be a second opinion about that. The pawn
owns no body either. It sweeps a capsule from where it was to where the walk model wants it and
resolves the hit itself, so there is no accumulated solver state for a render-origin rebase to
disturb (ADR-0001).

The seam is deliberate. Whether something is in the way is a question about the world and lives in
the pawn; what happens once the answer is yes is movement and lives in `FCharacterWalkModel`, where
it is tested with no world at all.

### Done

Ships and deposits are `QueryOnly`, `ECC_Pawn` blocked and everything else ignored, and the
character sweeps against them.

### Deposits are not solid, and the mesh is the reason, not the code

**Fixed by authoring, not by code.** `Ferrite_Ore` and `Scrap_Deposits` carried no simple collision,
so nothing could hit them. Convex hulls added in the Static Mesh editor; both assets now hold
`KConvexElem` data, and a playtest confirms a character stops against a deposit and slides off it.

The sweep leaves `bTraceComplex` false, and the engine reads that flag as a choice of exactly one
kind of geometry rather than a preference —
`Engine/Private/PhysicsEngine/PhysicsInterfaceUtils.cpp`:

    Chaos::EFilterFlags FlagsToSet = bTraceComplex
        ? Chaos::EFilterFlags::ComplexCollision
        : Chaos::EFilterFlags::SimpleCollision;

Simple or complex, never both. Both deposit meshes were imported with `"bCollision": false` and
`"bForceCollisionPrimitiveGeneration": false` — those are values in the import settings stored inside
the uasset, not names in its table — so they carry no simple primitives and a simple query cannot
see them however solid they look.

**The observation that discriminated** was already in the log and cost nothing: 1794 blocking hits in
one session, every single one of them the ship, none of them a deposit, while the player spawned 55 m
from `node_test_player_spawn_ferrite_a` and walked around it. The ship draws an engine basic shape,
which ships with simple collision. That rules out the sweep, the channel, the responses and the
character all at once, and leaves only the asset.

- **The fix was content**, in the Static Mesh editor: *Collision → Add Simplified Collision*, or a
  `UCX_` mesh alongside the model in the FBX, or a re-import with *Generate Missing Collision* on.
  A K-DOP wraps the whole mesh in one hull, so an asset holding several separate lumps wants *Auto
  Convex Collision* instead or the air between them becomes solid.
- `SpaceMMOSolidity::ReportIfIntangible` now warns at placement, naming both the deposit and the
  asset, because this is exactly the accepted cost ADR-0013 wrote down: a mesh without collision is
  silently intangible and looks precisely like a bug in the movement code. It measures the built
  mesh's primitive count rather than the import settings that produced it, since the two disagree the
  moment anyone edits collision by hand.
- **Rejected: sweeping with `bTraceComplex` true.** It would make every mesh solid by its render
  geometry with no authoring at all, which is the opposite of what ADR-0013 decided, and it puts a
  per-triangle query in the walk step of every character on the server.

### A character could be pinned against a ship and press forward for five seconds

**Measured rather than theorised, and the number is the whole diagnosis.** 638 consecutive blocked
frames covering 34 cm: about 6 cm/s against a walk speed of 600.

The resolve clamped the character to the contact point and discarded the rest of the step. In
continuous contact the sweep hits at once every frame, so the entire step was thrown away and the
only motion left was the separation push — 0.1 cm a frame, at 120 fps, times the 0.44 of the contact
normal that lay horizontal, is 5.3 cm/s. That is the figure the log shows. Nothing else produces it.

- `FCharacterWalkModel::SlideDeltaCentimetres` spends what is left of a step along the contact plane
  instead of nowhere, and the pawn sweeps up to three times so a corner resolves rather than pinning.
- **A sweep that begins inside something is handled apart from one that crosses a surface.** It
  reports the shortest way out, not a surface it met, and its impact normal describes nothing; worse,
  its `Hit.Location` is the sweep's own start, so resolving to it put the character back exactly
  where the frame began. The MTD normal is used to push clear and the step is retried.

### The diagnostic that could not see it, which is the fourth of these

`Blocked by %s at %s, normal %s, depth %.1f` printed every frame, and it was right every time. A
character leaning on a wall and a character who cannot walk print the identical line — an actor, a
normal, a depth of zero — and the only thing that separates them is how far the contact let the
character travel while it lasted. Finding that out took piping 1794 lines into a script.

Task 129 records three instruments that measured a thing against itself. This is a different failure
in the same family: an instrument that measured the event rather than the harm. Contacts are now
reported at their edges — one line when one begins, one when it ends carrying the distance covered
and the rate — and a contact lasting over a second at under 30 cm/s logs a warning that says it is
stuck rather than sliding, in words.

### Verified by playtest, 28 August

A character stops against a deposit and against a parked ship, slides along both rather than
sticking, and no longer pins under a hull. That is the only coverage this can have: every automated
run is `-nullrhi` and the pure half of it passes either way.

### The roof imported under a different name, and its collision matched nothing

Measured off the imported assets rather than taken from a successful import: eleven of the twelve
meshes hold `KConvexElem` data and `GB_Roof1` holds none.

**`GB_Roof` was both a material and a mesh group**, and Unreal imports meshes and materials into one
namespace. The material took the name, the mesh arrived second and was silently renamed `GB_Roof1`,
and `UCX_GB_Roof_01` then matched a mesh that no longer existed under that name. An intangible roof
looks exactly like a roof. It was the only name that collided, and nothing about the failure said so.

Materials are prefixed `MAT_` now, and `check_names_are_distinct` fails the run rather than trusting
anybody to remember — the rule is what matters, not the instance. Regenerated; the FBX carries
`GB_Roof` with its hull.

**Content chore, not urgent**: the roof is unreachable from inside and only matters to someone
landing on the building. Next re-import, delete the stale `GB_Roof` material asset and `GB_Roof1`
first, or the mesh will be renamed again and look exactly as it does now, then re-point the
Blueprint's roof component at `GB_Roof`.

### Station interiors

- The greybox generator emits collision — 87 `UCX_` hulls over 11 meshes, one per solid, since every
  solid in the building is an axis-aligned box and a box is already a convex hull. Re-run,
  re-imported, and playtested: walls stop a character and the floors hold one up.

  The two stair flights get **one ramp hull each rather than 25 tread hulls**, and that is a
  decision about how it plays rather than a saving. The character has no step-up, so a sweep into a
  17.3 cm riser slides sideways along it and an honest flight of stairs is a wall. One convex wedge
  through the tread nosings is a 26.6° incline, which the walk model already handles. It meets the
  ground slab flush at the foot and lands exactly on the Level 01 slab at the top — measured, not
  assumed: 0.000 m to 4.500 m over 9 m.

### Standing on geometry, which is what makes "inside" mean anything

`ResolveSurface` asked planets and nothing else, and it *snaps* the character to
`FPlanetTerrain::ResolveContact`. A floor slab is not terrain, so it held nobody up: walls stopped a
character the moment the hulls landed, and the Level 01 gallery could not be stood on at all.

`ResolveStanding` probes downward for geometry and stands on what it finds.

**Only ever a lift, never a drop**, and that one restriction is what makes "whichever support is
higher" fall out instead of having to be arbitrated. Terrain has already placed the character on its
own floor by the time this runs, so a surface found *below* the feet is one the height field is
already standing on top of, and is ignored. Walk into the building and the slab lifts you; walk into
it where the ground swells above the slab and the ground keeps you, with nothing deciding between
them.

**The rules for what counts as a floor are the ones ground contact already uses**, because a floor
that behaved differently from the ground would be two rules for one idea — a capture band widened
once already standing, so walking down a step does not go airborne at every one, and a separation
speed that always wins, so a jump leaves rather than being dragged back. `FCharacterWalkModel::
StandsOn` holds all three and is tested with no world.

The third rule is new, because a sphere has no walls: **a limit on how steep a surface may be**. A
downward probe run alongside a wall finds the wall, and standing on one would let a character walk
up the outside of the building. Fifty degrees, so the 26.6° stair ramp passes and the wall does not
— and the ramp angle is a case in the test rather than a number in a comment, so the stairs stop
being climbable loudly rather than quietly.

Two details that would each have been a bug:

- **The probe starts above the feet, not at them.** A character resting exactly on a floor otherwise
  begins its sweep inside it, and a sweep that begins inside something reports the way out rather
  than what is underfoot.
- **Standing is resolved along the character's own up, not along the surface normal.** Up on a
  planet is the direction away from its centre; that substitution is the whole walk model. Using the
  ramp's normal would tilt a body 26° while everything else in the building stood square.

**A character could jump onto a metre-high counter and sink into it.** Found by playtest, and the
mechanism is arithmetic rather than a guess.

Ground contact holds on out to *ten times* its tolerance once it has somebody — two metres, sized in
task 84's era for a ship crossing twelve metres of ground per frame — and when it holds on it
teleports the character onto the height field. A service counter is 1.1 m (`H_COUNTER`), so a
character standing on one was still inside that band: the ground claimed them and moved them down
1.1 m, which is to say into the middle of the counter. The floor probe then began inside the
geometry, reported the way out rather than what was underfoot, and correctly declined to answer.
Waist deep, on the floor, in a box.

The gallery worked throughout, and that is the discriminating half: 4.5 m is outside the band, so
the ground let go and the geometry answer stood unopposed. Everything under two metres failed and
everything over it worked.

**Nothing is applied now until both answers are in.** The planet loop records what the height field
decided instead of acting on it, the probe runs from where the character actually is, and the higher
of the two is applied once. Correcting afterwards was always going to work only while the ground
disagreed by a lot.

No test covers the arbitration, and one would be near-tautological: the comparison is a dot product.
What was wrong was the *order*, in a function that needs a world, so it is a playtest or nothing —
which is the same shape as the fault in task 129 and worth saying twice.

**The diagnostic was useless in the same way, again.** `Standing on …` was meant to log where
standing began and asked `bOnGround`, which `ResolveSurface` clears at the top of every call — so it
fired on nearly every call, twice a frame, **8622 times in one session**, and said nothing by saying
it constantly. It tracks what is underfoot now, and prints one line per floor.

**Unverified, and cannot be verified headlessly:** whether the dedicated server agrees. The client
predicts and reconciles softly toward the server, so if the server's world has no station in it the
server will think a character on the gallery is falling and drag them down. The deposit subsystem is
not gated by net mode, so a server world should place the same stations — but whether a dedicated
server signs in to the backend and therefore receives them has not been checked. It does not arise
in a standalone session, which is how this is played today.

## 131 — Ships fly through buildings

**Implemented, awaiting a playtest.** Belongs to **M7 — a world worth being in**, and finishes
[ADR-0013](adr/0013-terrain-is-a-function-everything-else-collides.md), which names "stations,
ships and deposits" and has so far been implemented for characters only.

Noticed in the playtest of task 130: a ship passes straight through the A-02 hull. **The ship is
solid to other things and asks nothing of the world itself.** `ASpaceMMOShipPawn::Hull` is
`QueryOnly` and blocks `ECC_Pawn`, so a walking character is stopped by a parked ship — but flight
sets position from `FShipFlightModel` and nothing sweeps, so nothing can stop the ship.

**Probably small, and deliberately not begun on the same playtest as 130.** A ship is already a
two-metre sphere to ground contact — `HullRadiusKilometres = 0.002` passed to
`FPlanetTerrain::ResolveContact` — so the shape exists and the seam is the same one the character
uses: sweep from the previous position to the wanted one, resolve the hit with the arithmetic that
is already pure and already tested.

**No design decision is needed to start**, and that is worth stating because it looks as though one
is. Ground contact cancels the motion into the surface and does nothing else — no damage, no
bounce — so a hull doing the same is consistent with what a planet already does, and hitting a
building at speed is a matter for the combat milestone rather than for this.

One thing to check rather than assume: the ship's sweep must not be blocked by its own docking or
by the character it carries, and it must not fight `ASpaceMMOShipPawn`'s own terrain contact the way
the character's floor probe fought the ground before task 130's second fix.

### What was built

`ResolveBlocking` sweeps between `Advance` and `ResolveGroundContact`, in the same three passes the
character uses: one to stop, one to spend the rest of the step along the surface so a glancing
approach scrapes rather than pins, one for the corner. A sweep beginning inside something is handled
apart, because it reports the way out rather than a surface it crossed.

**The sphere is the one ground contact already uses.** A ship has been two metres to the terrain
since it could land, and being a different size to a wall than to a hillside is the disagreement
nobody finds until they are wedged in a doorway. That also means the drawn hull and the collided
hull are separate numbers on purpose — see 132.

**The ground still resolves after, unchanged, and that is the risk worth naming.** The character's
floor probe fought terrain hysteresis until task 130 stopped applying either answer early; the ship
has the same shape of problem and has not hit it, because blocking acts horizontally against a wall
while terrain acts along the surface normal. If a ship ever wedges where a building meets the ground,
this is the first place to look.

### One arithmetic instead of three

The character, the ship and ground contact were each about to answer "how much of this motion
survives" in their own words. `SpaceMMO::Surfaces::SlideAlong` and `SeparationCentimetres` hold it
once; the walk model delegates and keeps its API and its tests.

What is deliberately *not* shared is the degenerate case, because the callers genuinely differ: a
velocity can be left alone and retried next frame, and a position is spent the moment it is applied
and must not be spent in a direction nobody measured. Both policies are pinned by tests, and the
mutation run shows they are — zeroing the ship's velocity resolve and handing back the unmeasured
delta each turn exactly one test red, and neither touches the character's.

`FPlanetTerrain::ResolveContact` keeps its own copy: it computes an impact speed in the same
expression, so the projection is not separable without splitting that too.

Also found on the way: `SpaceMMOFlightModelTests.cpp` closed its `WITH_DEV_AUTOMATION_TESTS` guard
two thirds of the way down, so 148 lines of reconciliation tests were compiling unconditionally
rather than only in automation builds. Moved to the end of the file.

---

## 132 — The starter ship is an engine cone

**Done 28 August.** The same move task 124 made for stations, one milestone later: the hull is named
in `DefaultGame.ini` rather than compiled in, so swapping the ship somebody flies is a line in a file
and not a rebuild. Points at `/Game/Ships/StarterShip`.

Scaled uniformly off the mesh's own bounds to `HullLengthMetres`, measured along whichever axis it is
longest on — a ship is longer than it is wide, so that is its length whatever orientation it was
authored in, which means the fit does not depend on the rotation being right first. The authored size
is logged beside the multiplier, because a model needing a large one is a model exported in the wrong
units and that is worth being told rather than silently living with.

**`HullRadiusKilometres` is deliberately not touched by any of this**, and the ini says so where
somebody changing the mesh will read it. That two-metre sphere is what ground contact has used since
a ship could land and what task 131's sweep uses now. A hull drawn twelve metres long that collides
like a two-metre ball is a disagreement nobody finds until they are wedged in a doorway, so both
numbers are set by hand and the log prints them together.

`SpaceMMOSolidity` moved from Backend to Core to be reachable from the ship, which is its third
caller. `StarterShip` carries convex collision, checked in the asset rather than assumed, so a
character can still walk into a parked ship.

## 133 — The ship cannot be seen from inside it

**Done 30 August.** Found in the task 131 playtest; belongs to **M5 — an
interface**, widened on 29 August to name perspective and controls (`design-bible.md` §8).

Board a ship and the third-person view shows no ship.

**The hull is drawn 77 metres from the ship**, and the camera boom hangs off the ship. Measured
rather than inferred: `SpaceMMO.Ship.HullIsDrawnWhereTheShipIs` loads the configured mesh and reads
its bounds off it —

    'StarterShip': extent V(X=358.22, Y=527.77, Z=163.40) cm,
                   bounds origin V(X=-1687.33, Y=-7499.78, Z=-0.00) cm

That origin is the FBX object's own scene position, (-16.873, 74.998, 0) metres, baked into the
vertices at import. Scaled by the 1.137 fit it puts the hull 87 m from the pawn — out of frame from
inside, and from outside a parked ship sitting 87 m from its own boarding prompt, which was easy to
miss while boarding reached 90 m.

**Ruled out already, without a playtest.** The ship defaults to third person —
`FirstPersonCamera->SetActive(false)` in the constructor — so it is not a camera-toggle state
carried over from the character. The boom is 1200 cm and the hull is fitted to 12 m, so the camera
is not inside the hull. And the mesh's own pivot is centred: importing `StarterShip.fbx` into
Blender and reading the vertices gives x -3.6..3.6, y -5.3..5.3, z -1.6..1.6, centre (0, 0, 0), so
the hull is not authored off to one side of its origin.

**The leading candidate, and the one measurement that settles it.** In the FBX the *object* sits at
(-16.9, 75.0, 0) in its scene — about 77 m from the scene origin. If the import baked that transform
into the vertices, the hull is drawn ~87 m from the pawn once scaled, the camera boom hangs off the
pawn, and the ship is simply not in frame. From outside, a parked ship would sit 87 m from its own
boarding prompt, which is easy not to notice: the last boarding in the log happened from 21 m away.

### Fixed by a re-import, not by code

**Re-imported with *Bake Meshes* off**, and the test that found it read
`extent V(X=3.58, Y=5.28, Z=1.63) cm, bounds origin V(0) cm`.

**That setting was reverted the same evening** — see task 139. Turning it off moved the render mesh
and not its collision, which traded a ship you could not see for one you could walk through. The
pivot is corrected at load instead, so the importer is back at its defaults. The suite was red on that one test in
between, deliberately: it is a real defect in shipped content and the test's job is to say so rather
than to be softened into a warning.

*Bake Meshes* is Interchange's name for it. *Transform Vertex to Absolute* is the legacy FBX
importer's name for the same setting and does not appear in UE 5.8's dialog, which is worth knowing
before somebody goes looking for it.

**The re-import also dropped the object's 100x scale**, which had been baked in alongside the
translation: the mesh is 10.56 cm on its longest axis now rather than 1055 cm. Nothing is wrong with
how it draws, because `HullLengthMetres` fits it and the fit exists for exactly this — but it is
scaled 113.6 at runtime, and the asset now misstates its own size to anything that reasons from
bounds, which is LOD screen sizes and lightmap resolution. Setting *Build Scale* to 100 in the mesh's
build settings, or *Import Uniform Scale* to 100 on a future re-import, would put that right.

**The proportions are unchanged** — 3.58 : 5.28 : 1.63 against the old 358 : 528 : 163 — so the axes
did not move and the yaw of -90 derived from them still holds.

Two alternatives were considered and rejected.

- **Rewriting the FBX** so its object sits at its scene origin. Tried, and reverted: it is a bought
  mesh, a Blender round-trip rewrites its normals and smoothing, and there is no way to check the
  shading of a ship headlessly. The raw file is byte-identical to the vendor's again.
- **An equal and opposite `HullMeshOffset`.** It would work today and become wrong the moment
  anybody re-imports the asset properly — a compensating lie in a config file, waiting.

The hazard with a checkbox is that missing it looks exactly like doing it, which is the shape of
fault this project has paid for repeatedly. It is covered here: the test fails until the bounds
origin is inside the hull, so the re-import either worked or the suite says it did not.

**Also measured: the hull is authored nose-along-Y, and +X is forward.** Its extent is 358 cm across
X and 528 across Y, and bucketing the vertices along Y puts the narrow end — the nose — at Blender
-Y, which UE's axis conversion lands on +Y. `HullMeshRotation` is a yaw of -90 now, to turn +Y onto
+X. If it flies tail first it is +90, which is one value in the ini and no rebuild. `ApplyHullMesh`
logs the bounds origin, the extent and which axis is longest, so none of this has to be re-derived.

---

## 134 — Stepping out of a ship puts you thirty metres away, facing nowhere

**Done 30 August**, awaiting a playtest. Belongs to **M5**.

`FBoarding::DefaultStepOutOffsetKilometres` is **0.03 km**, so a character steps out thirty metres
to the ship's right. That was chosen when a ship was an engine cone of no particular size and
nothing was near it; beside a 12 m hull it reads as being teleported into a field.

Wanted: **at the side of the hull, facing the way the ship faces.** The offset should come from the
hull rather than being a constant — half its width plus a step — which also stops it going wrong
again the next time the ship changes size. Nothing sets the character's rotation on step-out at all
today, so it faces wherever the freshly spawned pawn happens to.

Worth doing at the same time, because it is the same constant's twin: `DefaultBoardingRangeKilometres`
was **0.1 km**, and the log shows a boarding from 90 m away. Reaching a ship from the length of a
football pitch is the same fault at the other end of the trip.

### What was done

The offset is measured off the hull — the largest horizontal half-extent plus a metre of clearance —
so a bigger ship steps you out further and this cannot go stale the next time the drawn ship changes
size. The largest half-extent rather than the width specifically, because which of a mesh's axes is
its width depends on how somebody authored it, and landing inside the hull is worse than landing a
metre further out than was needed.

Taken from the mesh's extent rather than from the component's world bounds, deliberately: task 133's
hull has bounds 77 m from the pawn, and this must not inherit that fault.

`FBoarding::StepOutRotation` faces the character along the ship's nose, flattened into the tangent
plane. Nothing set a rotation at all before. The degenerate case is why it is a function rather than
two lines at the call site — a ship parked nose-straight-up leaves nothing to flatten, and the naive
version produces a NaN, which does not face the wrong way but makes the character vanish.

Boarding range is 0.015 km. `SpaceMMO.Boarding.Range` asserted 0.09 and 0.11 against a range of 0.1
and so failed the day the range was tuned — not because anything was wrong, but because it asserted
the number instead of the rule. It derives both from the constant now, and adds the rule that was
actually wanted: a ship is boarded from beside it, not from across a field.

---

## 135 — A ship may move when you step out of it

**Done 30 August**, confirmed by playtest: no drift after the stick is centred. Belongs to **M5**.

Which of the three candidates below it actually was stays unproven — stepping out thirty metres away
was fixed in the same build, so "the ship moved" and "I was looking at it from somewhere unexpected"
were both removed at once. The step-out line logs both positions now, so if it ever returns the log
answers it rather than another round of reasoning.

Reported in the task 131 playtest: the ship appears to shift when the character disembarks.
`ServerDisembark` deliberately does not touch the ship — "the ship stays exactly where it is,
unpossessed, waiting to be climbed back into" — so if it moves, something else moves it.

Candidates, none of them checked:

- **The ship keeps simulating after it is unpossessed.** `Tick` still runs `SimulateStep` on the
  authority, so `PendingInput` frozen at whatever was last held would keep thrusting.
- **Task 131's blocking sweep**, which is new and runs every frame the ship moves at all.
- **It may not be moving.** Thirty metres of step-out (134) puts the camera somewhere unexpected,
  and a ship seen from a new angle looks displaced. Fix 134 first and look again — it may take this
  with it.

**Do not guess between these.** `PendingInput` and the ship's position across the disembark are two
numbers and one log line, and this is the third time in this file that reasoning stood in for one.

### What was done

`UnPossessed` is overridden and centres the stick. **A ship nobody is flying must not keep flying**,
and nothing cleared `PendingInput`, so a ship left with thrust held kept thrusting after its pilot
stepped out. That is a fault on its own terms whether or not it is this one, and every route out of
a ship comes through that override — including ones nobody has written yet. It logs when it had
something to clear, so "the stick was held" is a fact next time rather than a candidate.

Stepping out logs the ship's position alongside the character's now, because "the ship moved when I
got out" and "the ship is where it was and I am looking at it from somewhere new" produce the same
impression and different numbers. With 134 fixed the second is the more likely of the two, and the
log line settles it either way without another round of reasoning.

---

## 136 — Sprint

**Done 31 August**, awaiting a playtest. Belongs to **M5** for the key, and to **M6** for the pool
behind it.

Hold Shift to run. The design bible already names it: §2 gives `stamina` as "Sprint, jump, exertion
pool", and defers the skill to the combat milestone because a pool needs an XP source first.

**Jump is the precedent.** It is on the same skill and it works today without any stamina existing,
so sprint is a multiplier on `FWalkConfig::WalkSpeed` now and gains a pool later without the movement
code changing shape. `bSprint` travels in `FWalkInput` alongside `bJump`, because the server
integrates this model — a client that simply moved faster would be a client disagreeing with the
server about where it is.

**A ceiling, not a shove.** Sprint raises the speed the model accelerates toward and changes nothing
else. Adding a push would make tapping the key a lunge; multiplying the acceleration would make a
sprinting character turn sharper than a walking one, which reads as the controls changing under you.
The test pins both ends: the settled speed differs, and the first step off the mark does not.

It applies in the air too. A character who loses their run the instant they leave the ground
decelerates mid-jump, and a jump that travels less far the faster you were going feels broken without
being explicable. Air control is already a quarter of ground acceleration, so it changes little.

Shift is free on foot — `ShipBoost` already has it, and that is a different pawn with different
bindings. The animation needs nothing: the blend space is one-dimensional on ground speed, so a
faster character plays its fastest clip.

---

## 137 — The mouse wheel zooms the third-person camera

**Done 31 August**, awaiting a playtest. Belongs to **M5**. Both on foot and in the ship.

The booms are already there — `CameraBoom->TargetArmLength`, 400 cm on the character and 1200 on the
ship — so this is a bound axis, a clamp and a rate.

**Client-only, and that is a rule rather than an implementation note.** `design-bible.md` §8: "the
camera is a client concern only — it must never affect server-side validation, which is why
interaction range is checked against the pawn, never the camera." Zoom does not travel in
`FWalkInput`, is not replicated, and is applied outside the simulated step in both pawns.

**Proportional, not a fixed step.** A notch is worth a fraction of the current distance, so it feels
the same close in and far out — a fixed number of centimetres is either unusably coarse near or
unusably slow far, because what anybody perceives is how much the view changed by. 150 to 900 cm on
foot, 600 to 3000 in the ship, eased over 0.15 s so a fast scroll glides.

**Remembered off the pawn.** A character does not survive being boarded — stepping into a ship
destroys it and stepping out spawns another — so a zoom kept on the pawn would reset on every trip.
`USpaceMMOViewSubsystem` holds both distances on the game instance, which is per client and outlives
everything.

### The test that passed for the wrong reason

`ZoomStepsByProportion` was green against a mutation that replaced the whole thing with "subtract 60
centimetres". Fifteen per cent of the four hundred it was started from *is* sixty, and a fixed step
reverses exactly as cleanly as a proportional one — so every assertion in it held, including the one
about going in and back out landing where it started.

It asserts the property that actually separates them now: a notch from twice as far out moves twice
as far. **The mutation run is the only reason anybody knew**, which is the whole argument for doing
one rather than reading the test and nodding at it.

---

## 138 — Holding Alt orbits the camera without turning the pawn

**Done 31 August**, awaiting a playtest. Belongs to **M5**. Both on foot and in the ship.

Hold Alt and the mouse swings the view around the character or ship; release it and the view returns
to sitting behind them. The pawn does not turn while Alt is held.

**The awkward part is not the orbit, it is what the pawn is doing meanwhile.** On foot, mouse X
turns the character through `FWalkInput::Turn`, which the server simulates; the orbit has to
suppress that without suppressing movement, so a character can keep walking forward while the camera
swings around to look at them. Same in the ship for yaw.

**And the same §8 rule applies**: the orbit is a client concern and must not reach the simulation. A
camera that turned the pawn would be a camera that changed what the server sees. So the input is
stopped before it reaches `PendingInput` rather than undone afterwards — a turn sent and then
cancelled is a turn the server performed.

**Returning is where the arithmetic is.** `FViewOrbit::Recentred` eases the swing back by the short
way round: a camera at 190 degrees comes home through 180, not the other 170, or looking behind
yourself spins the view most of a full turn on release. Exponential rather than linear, so it arrives
without a stop.

**The first version did not arrive.** Three time constants left five per cent of the swing
outstanding when its time was up — four and a half degrees off a ninety degree orbit, a camera that
visibly settles late and then creeps. The test asked whether it was home when it said it would be and
it was not; it is five time constants and a degree of slack now, with a second assertion that it is
*still on its way* at the halfway mark, so "eases" cannot quietly become "snaps".

**The state is shared with the ship** rather than written twice. From the camera's side a hull and a
body are one problem and only the suppressed input differs, and two copies would be two places for
the feel to drift apart.

## 139 — A character walks through the ship, which has collision a hundred times too big

**Done 31 August**, verified by playtest and by measurement. Belongs to **M7 — a world worth being in**, with
[ADR-0013](adr/0013-terrain-is-a-function-everything-else-collides.md); found in the task 133
playtest, and caused by the re-import that closed it.

Measured, headlessly, by `SpaceMMO.Ship.HullCanBeBumpedInto`:

    'StarterShip': 1 simple primitive(s), collision trace flag 0.
    collision extent V(X=358.32, Y=527.87, Z=163.50) cm
         against render extent V(X=3.58, Y=5.28, Z=1.63) cm.

**Exactly a hundred to one.** Task 133's re-import dropped the object's 100x scale along with the
baked translation; the render geometry shrank and the convex hull did not. Multiplied by the runtime
fit of 113.7 the collision is some four hundred metres across, around a ship drawn twelve metres
long.

**Build Scale was the wrong advice, and it was given confidently.** The engine's mesh builder
applies `BuildScale3D` through `ScaleStaticMeshVertex` to vertex positions and never mentions
`AggGeom`, which reads as "scales the render mesh, leaves collision alone". Setting it to 100 did the
opposite: collision went 358 to 35832 and the render extent did not move. The ratio went from a
hundred to one to ten thousand to one.

Reading the engine is still the right instinct — it is what killed two console-variable theories in
one sitting once — but a function that is *not* mentioned in a file is much weaker evidence than a
value read off the built artefact, and this was treated as though the two were the same. **Set Build
Scale back to 1.**

### The code stopped caring instead

`ApplyHullMesh` measures the mesh's bounds origin and subtracts it, rotated into the parent frame.
Three import round trips went into trying to make a pivot be zero; measuring it and cancelling it is
one line and works for every hull anyone exports in future.

That retires the class. **Where** the geometry sits relative to its pivot no longer matters, and
**how big** the mesh claims to be never did, because `HullLengthMetres` fits it off its own bounds.
`SpaceMMO.Ship.HullIsDrawnWhereTheShipIs` was deleted with it: the thing it insisted on is handled
now, and a test that demands a particular import setting is a test that sends somebody back to a
dialog.

What is left is the one property of an asset that code cannot compensate for — **the mesh and its
collision disagreeing with each other**. `HullCanBeBumpedInto` asserts that ratio and says nothing
about the size, which is allowed to be anything.

### The complete picture, once collision was measured for position and not only size

    collision  extent (358.32, 527.87, 163.50) cm  at (-1687.33, -7499.78, 0)
    render     extent (  3.58,   5.28,   1.63) cm  at (0, 0, 0)

**The import applied the FBX object's transform to the collision and not to the mesh.** With *Bake
Meshes* off the render geometry got neither the 100x scale nor the 77 m translation, and the
collision got both. Every measurement taken before this one was of extents, which cannot see half of
it.

**That also explains the part that was filed as unexplained.** The sweep reported nothing not because
a sweep beginning inside a hull is mishandled, but because the character was never inside it: 7499.78
cm of offset multiplied by the runtime fit of 113.7 puts the collision **8.5 km** from the ship. It
was not near anybody. No second theory was needed, and the note that said "measure again rather than
layering a second theory on the first" was right.

**And it explains why the automatic centring did not save it.** The pawn subtracts the *render*
bounds origin, which is (0, 0, 0) here, so it correctly did nothing — while the collision sat
somewhere else entirely. Centring can move the two together; it cannot fix them disagreeing, which is
the one thing the test is for.

**Re-imported with *Bake Meshes* on** — the original default. Collision is unaffected by that
setting, so it stayed at 358 @ (-1687, -7500) and the render mesh joined it there instead of sitting
at the origin:

    collision  extent (358.32, 527.87, 163.50) cm  at (-1687.33, -7499.78, 0)
    render     extent (358.22, 527.77, 163.40) cm  at (-1687.33, -7499.78, 0)

Same size to within a millimetre, and the same place. The pawn's centring subtracts that shared
origin and puts both on the ship. A character walks into a parked ship again.

**The 77 m pivot is still in the asset and no longer matters**, which is the point of having moved
the correction into code: the import setting that was fought over for four rounds is back at its
default, and the thing it was being fought about is measured and cancelled at load.

### What was ruled out first, and what was unexplained until the position was measured

The character's sweep is fine: the same session logged 23 `Blocked by BP_Station_A02_CapitalHub_C_0`
and not one against the ship, which clears the channel, the responses, the capsule and the walk code
in one reading. And the ship stopping at the station says nothing about its hull — that is the ship's
own two-metre sphere from task 131, not the mesh.

`CTF_UseComplexAsSimple` was the other candidate and the flag says 0, so the hulls are reachable in
principle.

**Why the sweep reported nothing at all** was carried as unexplained for two rounds, with a note not
to theorise about it until the numbers underneath it were sound. That was the right call: the answer
fell out of the position measurement above and needed no theory.

### The check that should have caught it

`SpaceMMOSolidity::ReportIfIntangible` counted collision primitives and stopped, so it passed a mesh
whose collision was a hundred times the wrong size. That is its own version of the mistake the
testing rules warn about: asserting that a value exists rather than asserting the value.

It now also warns when the collision has drifted from the mesh by more than a factor of two, and when
the collision complexity is *Use Complex Collision As Simple* — which leaves hulls present, drawn in
the editor, counted correctly, and unreachable to every sweep this project runs.

**And the test measures where the collision is, not only how big it is.** Four measurements of this
asset were taken before anybody asked that question, and the answer was the whole fault. Size was
only ever half of "they agree".

## 140 — A failing UDP transport failed a different innocent test every run

**Done 31 August.** Environment rather than code.

Two consecutive suite runs failed two entirely unrelated tests —
`SpaceMMO.Patch.AssemblesLikeTheGlobe`, then `SpaceMMO.Planet.SurfaceGravityMatchesConfig` — and
neither had been touched in weeks. The cause was in the log just above them:

    LogUdpMessaging: Error: Sender FUdpMessageProcessor.Sender:
    SendTo failed (destination: 230.0.0.1:6666) (SE_EINVAL)

**An Error-level log during a test fails that test, whatever wrote it.** The automation framework's
own multicast transport started failing on this machine — ten occurrences in one run, and *zero* in
every archived log before that day — so the error landed on whichever test happened to be in flight.

**A red suite that names a different innocent test each run is worse than a red suite**, because the
first thing anybody does is go and read that test. Two runs went that way before the pattern showed,
and the only reason it showed at all is that the second failure was somewhere else entirely.

The transport is off in `DefaultEngine.ini`. The message bus the automation runner uses works
in-process; UDP is one transport for it and nothing here needs one. Off rather than silenced, because
suppressing the log would leave it failing quietly instead.

**`EnableTransport` is the switch and `EnabledByDefault` is not.** The first attempt set the latter,
one run passed, and the next failed — which is exactly what a setting that did not take looks like
from outside, and the same trap as a diagnostic that can silently not run. Reading the property list
in `UdpMessagingSettings.h` settled it in a minute.

## 141 — There is no crosshair

**Done 31 August**, awaiting a playtest and one Widget Blueprint. Belongs to **M5 — an interface**.

Nothing marked the middle of the screen, on foot or in a ship. Sketched before it was built, per the
rule that interface gets a yes first, and all three defaults were taken.

**Screen centre rather than the pawn's forward.** It is what people expect, and when combat arrives
in M6 aiming will almost certainly be camera-relative. Projecting the character's own forward is more
honest about the pawn but wanders off-centre whenever the camera lags, which reads as a bug rather
than as precision.

**Faded while Alt is held.** Mid-orbit the camera points somewhere the pawn has no opinion about, so
a reticle there is actively lying. Hidden outright whenever a screen is open, which is a different
question and answered in the controller: one is about whether the view still means anything, the
other about whether the player is looking at the world at all.

**And a velocity marker in the ship**, which is the half that earns its place. This flight model has
real inertia, so pointing one way and travelling another is ordinary, and nothing on screen said so.
The reticle says where the nose is; the ring says where the ship will end up. When they coincide it
is flying straight.

### Where the arithmetic is, and the two ways it goes wrong

`FCrosshairMarker::ScreenOffset` is handed a direction already in the camera's frame, so both awkward
cases can be pinned down without a viewport.

- **Screen Y runs down and a camera's up runs up.** Getting that negation backwards looks perfectly
  correct in every still frame — centred flying straight, right when drifting right — and is wrong
  only while climbing. The test asserts the sign.
- **A direction behind the camera projects to the mirror of where it belongs.** A ship here routinely
  travels backwards; turning to face a station while still carrying the velocity that got you there
  is the ordinary way to arrive. Projected, the marker would sit on the wrong side and a pilot
  following it would turn away from where they were going. It is pinned to the side the direction
  actually lies on instead, and a direction straight out of the back is not drawn at all — there is
  no side to choose, and choosing one sends somebody turning in a direction nothing picked.

Both were verified by mutation: dropping the negation and pinning to the far side each turn exactly
one test red.

### Drawn, not assembled

Every other element of this HUD is a Widget Blueprint of rows and text. This one is four ticks and a
ring whose position is recomputed every frame, so it is drawn in `NativePaint` — laying it out in
UMG would put half the reasoning in an asset nobody can diff and the other half in code reaching into
it by name.

The Widget Blueprint still exists and is still named in `DefaultGame.ini`, for the same reason as the
others: it is how the thing gets a class to instantiate and a place to hold its style. **It is empty
of widgets**, and creating it is the one editor step — a Widget Blueprint parented to
`SpaceMMOCrosshair`, saved as `/Game/UI/WBP_Crosshair`.

Two passes on every line, a thicker dark one under a lighter one, because no single colour is legible
everywhere: white vanishes against the ore deposits and against sunlit terrain, black vanishes against
space.

**It says nothing the simulation reads**, which is `design-bible.md` §8 and worth stating because a
crosshair is the most tempting thing on a HUD to quietly promote into an aiming rule.

### And then the character was standing in it

The first playtest put the reticle over the character's head, which is what a centred camera and a
centred crosshair do.

**The camera steps aside, and the pawn never does.** Sliding a character sideways to make room would
put its real position somewhere other than where it is drawn -- the same fault as a hull 77 m from
its pivot, differing only in scale. `USpringArmComponent::SocketOffset` carries it, and that one
rather than `TargetOffset` because it is applied in the arm's rotated frame: the shoulder stays over
the shoulder through a pitch or an orbit, where a world-space offset would slide across the character
as the view came round.

**Over the right shoulder on foot; straight up in the ship.** A hull framed over one shoulder reads
as flying from beside your own ship, so the camera lifts instead and the hull sits low with clear sky
ahead of the nose — which is also where the velocity marker needs room to roam.

**Scaled with the zoom**, or the framing holds at exactly one distance: an offset that composes well
at four metres is proportionally three times as wide wound in to one and a half, and puts the
character half off screen. Verified by mutation — replacing the scaling with the authored offset
turns the framing test red.

**The ship's lift was picked by eye and was half of what it needed.** 90 cm against a hull 186 cm
tall left the reticle squarely on the engine glow; the shift was real, about 72 px, and swallowed by
a hull some 300 px tall.

The arithmetic says it should never have been a distance at all. **Whether the reticle clears the
hull does not depend on how far back the camera is**: the hull's on-screen half-height and the
camera's lift both fall off with distance in the same proportion, so it is a ratio of two centimetre
figures and nothing else. Anything above one clears it; the rest is how much sky sits between.

So it is a multiple of the hull's own drawn half-height now, measured when the mesh is applied, and
logged — which also means it stays right if the ship is ever swapped, where a hand-tuned figure
would quietly stop being. The character keeps a written offset, because there the goal is a
composition rather than a clearance and no measurement of the body tells you where a shoulder
belongs.

## 142 — EconSim hand-copies the recipe numbers it simulates

**Done 31 August.** Belongs to **M1 — backend economy core**, which is where EconSim was built, and matters
to **M4** because that is where the recipes get tuned.

Found on 31 August while answering "is the ore-to-plate ratio load-bearing for EconSim". It is, and
not in the way expected: the sim does not read the ratio, it **repeats** it.

`Bots.cs:66` runs refining as `Sim.Ore, 20, Sim.Plate, 4`, and `data/recipes/core.json` says
`refine_ferrite_plate` takes 20 ore and yields 4 plates. They agree today. Nothing makes them agree
tomorrow.

The same shape appears at least three more times:

| EconSim | Authored content |
|---|---|
| `Bots.cs:66` refining 20 → 4 | `refine_ferrite_plate` |
| `Bots.cs:72` shipcrafting 4 → 1 | `build_shuttle_hull_section` |
| `Sim.OrePerFrame = 10` | `build_alloy_frame`, ten of each |
| `SimWorld.SeedPrice` | the item pack's own prices |

**The comments already know.** `Sim.OrePerFrame` says "Ten of each, from `build_alloy_frame` in
`data/recipes/core.json`", and `Sim` itself says "Keys match `data/items/core.json`". Somebody wrote
down where the numbers came from, which is exactly right, and nothing checks they still match.

**Why it matters more than an ordinary duplication.** EconSim's output is used to justify decisions
— ADR-0008 rests on frames staying worth building, and the freighter exists because a five-year run
found composite frames piling up unsold. A sim that quietly models the old recipe answers the
question anyway, confidently, about a game that no longer exists. That is the same failure as a
diagnostic that reports on an experiment which never ran, and it costs more here because nobody is
watching for it: the sim always produces plausible numbers.

### The better fix is ruled out, and by an ADR rather than by taste

Having EconSim read the pack would remove the duplication instead of policing it, and that was the
preferred option until the constraint turned up. `ContentLoader.ReadAsync` is static and touches no
database — but it lives in `SpaceMMO.Data`, and EconSim's project file says outright: *"References
SpaceMMO.Domain only — no database, no HTTP. If this ever needs SpaceMMO.Data, something has leaked
out of Domain that belonged in it."*

Moving the reader into Domain is the obvious response and
**[ADR-0003](adr/0003-topology.md) forbids it** — its module-boundary decision is that "`Domain` has
no I/O", and the project file spells that out as "no database, no HTTP, **no file I/O**, no clock, no
randomness". So the choices were a second JSON reader living inside the tool — trading a
duplication of numbers for a duplication of the reader that parses them — or leaving the numbers and
guarding them.

The numbers are what change; the file format almost never does. And a drifting reader fails loudly
where drifting numbers fail silently, which is the whole complaint here.

### What was built

The literals are named constants on `Sim` now, each citing its recipe key, and
`EconSimMatchesTheContentPackTests` reads the real `data/` directory and checks all four against it:
refining, shipcrafting, the frame's ten-of-each, and that every item the sim trades is actually
shipped. `SpaceMMO.Data.Tests` gained a project reference to the tool to do it, which is unusual and
explained in the project file.

**Verified by tuning the content rather than the code**, which is the drift this exists to catch:
changing `refine_ferrite_plate` from four plates to three turns exactly one test red, and the message
names the recipe.

The frame test carries the reason it matters in its own body — ADR-0008 rests on a frame being the
point where material crosses the faction line, so a frame that stops needing four ores stops being
the reason anybody trades across it, and the contested zone becomes scenery.

**Seed prices are deliberately not covered.** `SimWorld.SeedPrice` opens markets that have never
traded, and the pack's `factionBuyPrice` is a standing order on raw materials. They are different
numbers answering different questions, and asserting one against the other would invent a
relationship nobody decided on.

## 143 — The greybox method is a skill, not one build script

**Done 31 August.** Belongs to **M7 — a world worth being in**. Nothing in the game references any
of it; this is tooling and one more unbuilt shell.

A-02 cost a playtest, a flicker report and an impassable corridor to get right (127, 144), and every
one of those faults was invisible in the drawing and invisible in the source numbers. All of that
knowledge lived in one build script for one building, which is the same failure this file exists to
prevent, one level up.

`.claude/skills/blender-greybox/` now carries it. `SKILL.md` has the workflow and the reasoning;
`references/` has what is only worth reading when relevant — how each check works and what it
becomes for a ship or a character, headless Blender, and Unreal's naming and collision rules.

**`scripts/greybox_lib.py` is the payload, not the prose.** Geometry primitives, all four checks,
collision hulls, the render setup and the FBX export. A future run spends its effort on the
transcription instead of rediscovering that an area light in frame blows out the shot, or that
Workbench renders every ceiling black from below, or that a stair tread level with its landing
fights the floor it lands on.

**The four checks are the method**: derive the scale from the source and prove it against a second
dimension; assert the model against the numbers the source publishes; drive cross-material
coincident faces to zero; measure every gap against the character that walks through it.

**Tested by building A-01 Trading Hub from the skill alone**, a sheet nobody had greyboxed, and it
earned itself on the first run. The derived scale proved itself on three independent numbers — the
6 m workshop dimension, the airlock at exactly the parts schedule's 6.0 x 3.5 m, and both room
areas — and the schedule check then confirmed 454, 150, 21 and 625 m² against the sheet. It went on
to find **two impassable gaps** (0.15 m beside the quest stand and 0.45 m behind it, both from
putting furniture exactly where the drawing's rectangles sit), three 0.95 m slots behind the
industry bays, and ten coincident faces over two rounds — the last four being 0.04 m² slivers where
the roof seam landed on a wall junction.

**`greybox_lib.py` is committed twice on purpose.** Once in the skill, so the skill is portable and
self-contained; once in `tools/greybox/`, so a build script imports it from beside itself rather
than depending on where skills happen to live. If they drift, the skill's copy is the original. The
alternative — build scripts importing out of `.claude/skills/` — couples content to a tooling path,
which is worse than a duplicate file that is regenerated rather than edited.

**What it has not been tested on is anything but an architectural plan.** A-01 is the closest
possible case to the one the skill was written from: same artifact, same conventions, same
draughtsman. The ship and character guidance in it is reasoned rather than exercised and should be
read as a hypothesis until somebody builds one. That is worth knowing before trusting it on a hull.

**A-01 is a greybox and nothing points at it.** It sits in `client/RawContent/Stations/` beside
A-02, wired to no station key and no Blueprint, exactly as A-02 is. The plan set's build order puts
collision on station meshes and R4's decision ahead of either being walked into for real.

## 144 — A plan drawn to centrelines does not say whether a person fits

**Done 31 August**, from a playtest: Joe walked the A-02 greybox and could not get through parts of
it, worst on Level 01. Belongs to **M7 — a world worth being in**, and it is a rule for every sheet
in the plan set, not a fix to one of them.

`ASpaceMMOCharacterPawn` sweeps a capsule of `CollisionRadiusCentimetres = 34` and stands
`CharacterHeightCentimetres = 180`, so **a character is 0.68 m across**. Every dimension on the
Origin Station Plans is to wall centrelines, which is not the space anybody walks in: two walls a
metre apart on the drawing leave 0.50 m of air once each takes its 0.25 m, and 0.50 m stops the
pawn dead. **Nothing about the drawing looks wrong when a corridor is impassable.**

**Measured, not eyeballed.** `report_tight_gaps` takes every pair of solids that obstruct walking,
finds those facing each other across a gap within the band a standing character occupies, and
reports the clear width. Eleven failures, and the split matters:

- **One impassable route.** The Level 01 south gallery walk, 0.50 m clear over 4.1 m — and it is the
  *only* way from the landing to the six career alcoves. The sheet draws the core wall at `y=31.8`,
  0.8 m off the void edge; wall and parapet eat 0.75 m of that. Moved to 32.6 for 1.30 m clear,
  which is the most the drawn stair at `y=33` allows without moving the stair too.
- **Ten dead slots**, all 0.25 m: eight market terminals and the hangar racking standing a quarter
  metre off the wall behind them, because that is where the plan's rectangles sit. Not routes, but
  a gap a pawn cannot enter and cannot see the back of. Seated flush.

**The threshold is 1.20 m, not 0.68 m.** The pawn plus a hand either side. Under 0.68 is a wall with
a gap in it; between the two is somewhere a player scrapes along and the camera fights the geometry.
Furniture goes flush to its wall or 1.2 m off it, never a quarter metre.

**Recorded where the next sheet will be read, not only here.** Constraint 3 on the plan set now
states the pawn's width, shows why a centreline dimension hides it, and gives the 1.2 m rule; A-02's
notes carry the specific change. The set has seven sheets and six are unbuilt, so the cheap moment
to write this down was before any of them are.

**No siblings to fix yet, and that is worth saying plainly.** A-01 and A-03 to A-07 have the same
trap in them, because they are drawn the same way — but none is greyboxed, so there is nothing built
to measure. The check runs on whatever is built next, which is where it will catch them.

**Numbered 142 until 31 August.** Two sessions took the next free number in the same hour.
The other 142 was committed first and is cited from the milestone list above, so this one
moved rather than that one. Nothing outside this file referred to the old number.

---

## 145 — A new character starts on their race's homeworld

**Done 10 October; confirmed by Joe's playtest the same day** (*"all works great"*). Its parts 184, 185 and 186 landed 9 and 10 October.
Picked up and split on 9 October. Belongs to **M7 — a world worth being in** for the zone, and to **M5**
for the opening.

**The rule is already written down and nothing implements it.** `design-bible.md` §1 gives every race
a starting body — `body_terra`, `body_ares`, `body_verdance`, `body_grimhold` — and says "the player
begins on their race's starting planet and ends flying a ship they built". `Character.HomeBodyId`
carries it: "the starting planet, set from `Races.HomeBodyKeyFor` at creation".

What the game does is spawn everybody at `StartingDirection` on `USpaceMMOWorldSubsystem::
StartingPlanet()`, which is compiled in and the same for all four races.

### ~~The constraint this runs into, and it is not small~~ Gone since 157

~~**The client renders one body, chosen by `BodyKey` in `DefaultGame.ini`**~~ — true when this was
written, and **not true since 8 September**. Task 157 builds a planet for every body content places,
and 158 places every body's deposits, so all five worlds, their stations and their ore exist in every
world from the start. Nothing has to follow the character: the homeworld is already there. What is
left of "the scene following the character" is moving one pawn, and that is small (below).

The ordering point survives in a smaller form: a connection gets its pawn before anybody knows its
race, so the pawn spawns at the Capital and has to be moved once identity arrives. Task 147 already
does exactly that for a returning character.

### What it runs into instead: the questline cannot be walked at home

Found 9 October, reading the content rather than the code. **A new character placed on their homeworld
today could not finish quest 1.** `intro_gather_scrap` wants 10 `scrap_alloy` and `intro_mine_ore` 20
`ferrite_ore`, and every deposit of both is on the Capital. Each homeworld carries one deposit, of its
level-15 planet-locked material (`terran_ferrite`, `ares_regolith`, `verdant_amber`,
`grimhold_slag`), which a new character can neither mine nor use.

Everything else in the chain already works at a homeworld outpost, checked rather than assumed:
- **Quests have no station requirement.** `QuestService` accepts anywhere.
- **Industry runs at any station you are docked at.** `IndustryService` checks
  `DockedStationId == stationId` and nothing about the station's kind.
- **A shuttle crafted at an outpost can be summoned there.** Outposts are `TradingHub`s, which
  `AllowsShipSummoning` refuses, but `ShipService.SummonAsync` exempts a hull already in that
  station's hangar, and `IndustryService.ClaimJobAsync` delivers a job's output to the hangar of the
  station the job ran at.
- **The last quest already assumes this task.** `intro_fly_to_capital` says "Fly to the capital world
  and dock. Everything begins there." A character who starts at the Capital finishes it standing
  still.

### Decided by Joe, 9 October

- **Per-planet materials first, then the spawn.** Offered shared ore at every homeworld as a stopgap
  and declined it. ADR-0008's planet-locked raw materials come before anybody is moved.
- **`scrap_alloy` is common to every world.** *"I think the scrap_alloy can be a common material
  that all planets share. Other specific ores, however, should be planet specific."* This replaces
  design-bible §4's per-planet scrap, and the bible now says so.
- **Terra keeps `ferrite_ore`; Ares, Verdance and Grimhold get one new ore each.** Task 184.
- **Any homeworld's ore counts for "Mine 20 ore".** One questline for everyone, with a step that
  accepts a family of items. Task 186.
- **The style tag comes after this task and before armour.** Task 187.
- **Claude proposes the three ore names, and Joe approves them.** The proposal is in 184.

### The spawn, as designed on 9 October and built on the 10th

Small, because 147 built the route. Built as designed, with what differed recorded in the next section:

1. **`/accounts/resolve-character` carries `HomeBodyId`.** It is already on the character row. The
   client uses it only when there is no last position, which is what "new" means here.
2. **Each race's home body gets a `startDirection` in `origin.json`**, travelling the path
   `systemPosition` did (data → seed → `Body` → `/world/bodies` → `FBackendBody`). The validator
   requires one on every `Races.HomeBodyKeyFor` body, beside the rule that the body exists. It is a
   direction, never a position or an altitude, for the reason every station and deposit gives.
3. **On identity with no last position, the controller waits, then places.** It waits for the
   bodies to load and the planets to settle (the `IsGroundReady` gate stations and deposits wait
   on), the way docking's resume waits for its station. It then finds the home body's planet by id
   and stands the pawn on it through the height function. The pawn call sits beside `ResumeAt` and
   sets the same sticky flag, so 146's first-ground placement cannot fire afterwards and move them.
4. **Whereabouts are not recorded until that has happened.** Today `AdoptIdentity` opens the
   recording gate at once for a character with no position. Left so, a session that ended before
   the placement would record the Capital, and that character would start there forever.
5. **A home body with no planet or no start direction is said out loud.** A warning naming the body;
   the character stays at the Capital and recording starts, so the fault is visible without
   stranding anybody.
6. **The log says it ran:** `Started on 'body_ares' at ... km, facing ... km.` from the pawn, after the
   controller's `Character N has never been anywhere; waiting to stand them on home body M.` A new
   character with the second line and not the first is a placement that never ran — which is
   otherwise indistinguishable from one that ran with the Capital's coordinates.

Connections with no identity (automated runs, `-BackendUrl=http://localhost:9`) keep spawning at the
Capital. **Facing is not decided**: a new character arrives pointing wherever a fresh pawn points.
~~Facing their outpost is one line and a feel decision, so show Joe before choosing.~~ **Decided by Joe,
10 October: a new character arrives facing their outpost.**

### What was built, 10 October

- **Each homeworld's start is 35 m from its outpost**, at the bearing 184's starter field is laid out
  around, between its two scrap deposits and 37 m from the nearest of them. Authored as `startDirection`
  on the four race bodies; the Capital has none, being nobody's home. Migration `BodyStartDirection`.
- **`ASpaceMMOCharacterPawn::StartAt`** stands the character on the height function at the start, against
  the terrain the planet wears, sets 147's sticky flag so the first-ground placement cannot move them
  afterwards, and turns them toward the outpost's ground position. A zero direction is refused, having
  moved nothing.
- **`ASpaceMMOPlayerController::TryStartAtHome`**, on a quarter-second timer from `AdoptIdentity`, waits for
  the pawn and for `IsGroundReady`, then finds the home planet through `PlanetsByBody` and the outpost from
  the stations data. Both deposit-subsystem helpers became public for it rather than being copied: a
  second answer to "which planet" is task 157's whole subject. Anything it cannot do -- no such body, no
  start, no planet, not on foot -- is a warning naming it, and the character stays at the spawn.

### Found while building: a server's turn never reached the player

**The facing would have worked in standalone and silently not on a dedicated server.** Since 165 the
owning client takes the server's facing once, when the pawn begins, and from then on sends its own every
frame for the server to adopt. A new character is stood at home seconds after the pawn begins, so the
client had already taken the spawn's facing; its next input would have turned the character back, and
it would never have seen the turn at all.

**A facing epoch** now rides in the net state and in the input. The server bumps it when it turns a
character on purpose; the client takes the server's facing again when it sees a new one; and the server
ignores a facing sent from an older one, which is the client's facing from before it saw the turn. Any
later server-side turn gets the same treatment without further work.

### What was verified, and how

Server: Domain 479, Data 222, Api 99. Client: 297 tests, `PASS`, after a build reporting `Result:
Succeeded` from `UnrealEngineSource`.

- **`SpaceMMO.HomeStart.StandsOnTheGroundFacingTheOutpost`** stands a pawn on the test world's planet at an
  off-axis start with an outpost 35 m away: on the start, within 3 m of the height function's ground, and
  facing the outpost along the ground. **Red with the facing switched off** (cosine -0.52).
- **`ServerFacingSurvivesTheClient`**: a client facing sent from the old epoch is ignored and one from the
  new epoch taken. **Red with the epoch check removed.**
- **`RefusesNoDirection`** and **`FacingToward`**, the pure edges.
- **`StartsArriveFromTheWire`** parses a `/world/bodies` payload captured after seeding on 10 October: four
  homeworlds with starts, each component its own value, and the Capital's nulls read as no start.
  **`HomeBodyArrivesWithIdentity`** reads `homeBodyId`, and reads its absence as no home.
- **Server:** the validator refuses a home body without a start (**red** with Ares' removed from the
  shipped content: `TheShippedContent_IsValid` and the loader test both failed naming it), and a zero one;
  the loader stores each start's components; resolve-character returns the row's home body.
- **Seeded and read back** from a scratch API: migration `BodyStartDirection` applied, and
  `/world/bodies` serves the four starts.

**Not verified by anything automated:** the whole thing in play. Nothing here creates a character and
watches them arrive; the controller's wait has no test of its own, and its log lines are the evidence.

### What a playtest has to say

**Restart the API first**: one started before this change sends no home body, and new characters then
stay at the Capital, as before. A **dedicated server needs a re-cook**; standalone does not.

- **Create a character of each race.** Each arrives on their own world, standing 35 m from the outpost
  and facing it, with the starter field's scrap to either side: Terra, Ares, Verdance, Grimhold for Humanoid,
  Martian, Space Elf and Space Orc. The log says `waiting to stand them on home body N`, then
  `Started on 'body_...' ... facing ...`.
- **Quit and come back.** They return where they quit (147), not to the start again.
- **The opening, end to end from home**, when Joe next walks it: scrap, the laser, the world's own ore
  (186), plate (185), the hull, the shuttle, and the flight to the Capital that quest 7 asks for.

How it would fail:
- **A new character at the Capital, with no `waiting to stand them` line.** The API sent no home body:
  it predates this change.
- **The `waiting` line and no `Started on` line.** The ground never became ready, or one of the named
  warnings says why: no such body, no start, no planet.
- **Arriving facing away from the outpost on a dedicated server, then snapping round, or not.** The
  epoch: the client is older than the server, or the other way round.

### Ruled out

- **Writing a start position into `last_system_*` at creation.** The server cannot know the ground's
  height (the height function is C++, ADR-0002), and a restored character is never stood on the
  ground (147's sticky flag), so they would arrive at whatever altitude was written.
- **Letting 146's first-ground placement do it.** It places onto the first planet to appear, which is
  the compiled-in Capital, and it re-arms only while there is no planet at all.
- **Moving the spawn before 184.** Joe declined it: a homeworld start with no scrap or ore at home
  strands every new character at quest 1.

### And a starter zone, which is content rather than code

Joe, 1 September: each homeworld wants a zone where new players arrive and can walk the intro
questline to their first hull. ~~Four of them, and today only `body_capital` has anything on it at
all — the A-02 hub, five deposits. The other three are terrain with nothing standing on them.~~ Since
157 each homeworld has an outpost and one level-15 deposit. 184 adds what the questline actually
needs: scrap and the world's own ore beside each outpost, and the start direction among them. That
is a working zone. A designed one, with debris, dressing and a city, is 172's, once Joe has drawn
each world's city.

---

## 146 — A character is dropped into the world from fifty metres up

**Done 1 September**, awaiting a playtest. Belongs to **M5 — an interface**, as part of what the
opening feels like.

Spawning fell. `SpaceMMOGameMode` places a character above where the ground will be and lets contact
catch them, and the comment says why: *"so ground contact catches the character rather than the spawn
positioning it onto the ground by hand — which is what proves the height function and the mesh agree
about where the ground is."*

**The deeper reason is not that, and it is why this could not simply be deleted.** A connection is
given its pawn 323 ms before the world has a planet in it — measured, and recorded in the game mode.
At the moment of spawning there is nothing to ask where the surface is. Dropping is robust to that,
and robust to the planet arriving wearing terrain the spawn had never heard of, which is task 129's
whole subject.

So the character is placed **the first time a planet appears** rather than at spawn: same height
function contact uses, applied at once instead of after a fall, and answered against whatever terrain
the actor is wearing by then. Not the spawn positioning somebody by hand — the ground being met
immediately.

It logs `Stood on the ground at ... rather than falling to it.`, so a spawn that still falls is a
spawn where no planet was ever found, which is a different fault with a different fix.

**Numbered 143 until 2 September**, when the collision was noticed: 143 was already the greybox
skill, done the day before. Nothing outside this file referred to the old number.

---

## 147 — You come back where you left off

**Done 2 September**, and **confirmed in a playtest on 6 September** once the crash below was
fixed. Decided by Joe, 1 September. Belongs to **M5 — an interface**, as part of what the opening
feels like.

**The flying restore has not been walked through yet** — quitting airborne and coming back in the
ship is the half nobody has watched, and it is the half with a pawn swap in it.

Quit and reopen the game and your character was back at the configured starting point, falling.
Being docked when you quit did not survive either — boarding a ship afterwards teleported you to
the hub the database still thought you were docked at, which was the database being right and the
world having forgotten.

**Wherever a player is, and whatever they are doing, is where they come back.** Joe's words: on foot
on a planet, docked at a station, or flying — all three restore as they were.

**Quitting in a ship restores you flying that ship, where it was.** Raised as a teleport risk and it
is not one: you resume exactly where you stopped, so there is nothing to gain. It is the version that
needs no special case, and a special case here — "you wake at the last station" — is the one that
would let somebody park badly and log out to escape it.

### The three questions, answered

1. **When position is written.** Both, with the periodic write as the floor: every fifteen seconds
   while playing, and once more when the connection goes. Fifteen seconds of travel is what a hard
   crash costs.
2. **What is stored.** `last_system_x/y/z` and `last_seen_flying` on `characters`. Three nullable
   columns rather than a type, because null has to mean something: a character who has never been
   anywhere is not at the origin, and the origin is a real place at the centre of the star system.
   The flag is separate from `ActiveShipItemInstanceId`, which says which hull is yours to fly and
   stays true while you are stood on a planet beside it.
3. **A migration**: `20260902203518_Whereabouts`. **`--seed` is the only thing that applies one**,
   and the API refuses to start until it has been.

### Where the exact write lives, which the engine decided

The write on disconnect started in `EndPlay` and would have done nothing at all.
`APlayerController::Destroyed` unpossesses or destroys the pawn *before* calling up to
`AActor::Destroyed`, and it is `AActor::Destroyed` that routes EndPlay (`Actor.cpp:3311`). So a
position read in EndPlay is read from a controller with no pawn to read it from — no error, no
warning, and a result indistinguishable from a player who never moved.

It is in `Destroyed`, before `Super`, where the pawn is still there. `EndPlay` keeps a call for
server shutdown, which destroys nothing and routes EndPlay across every actor while the pawns are
still standing. `RecordWhereabouts` logs the no-pawn branch rather than returning quietly, because
that is the branch that would make the whole feature stop working silently.

### No free teleports, enforced rather than intended

`POST /whereabouts` takes the service credential and refuses a player's own token, exactly as
docking does. That refusal is what makes restoring a position safe: somebody who could write this
column could quit, name a place across the system, and sign back in there.
`WhereaboutsEndpointTests.A_player_cannot_write_their_own_position` is the test that says so, and it
checks the column as well as the status code.

### What is deliberately not restored

- **Facing and velocity.** You come back at rest, pointing wherever a fresh pawn points. Position
  was the ask; a heading is a second decision and a moving restore is a third.
- **The hull you were flying.** A restored pilot gets a plain ship pawn, because nothing yet builds
  a pawn from an owned hull — the unfinished half of **115**. When that lands, this is the call site
  that changes, and a character whose hull has since been sold or destroyed should wake on foot
  rather than in a ship that does not exist.
- **Geometry.** A character restored before the planet actor exists is placed at the recorded
  position and left to ordinary ground contact. Somebody who logs out standing on a station roof
  comes back at that position, not projected onto the terrain under it — which is why
  `bResumedFromRecord` is sticky: the first-planet placement from **146** re-arms itself every frame
  there is no planet, and would otherwise fire later and move them.

### It crashed the game on the first write, and the guard was already there

**Found in a playtest, 3 September.** Fifteen seconds after launch, every time: `Assertion failed:
Callable [Function.cpp:9] Attempting to call an unbound TFunction!`, from
`SpaceMMOBackendClient.cpp:442` by way of `FCurlHttpRequest::FinishRequest` — the callstack is in
`SpaceMMO.log:2244` and names the line.

The whereabouts write is fire and forget, so it passed `nullptr` for the success handler, and
`Send` called it unconditionally. **Its twin was already guarded**: `if (OnFailure)` sits eleven
lines above the crash. One branch had been checked and the other had not, and passing a null into
the unchecked one without looking is the whole of the fault.

Fixed in `Send` rather than at the call site, because "succeeded, and nobody needs the answer" is a
shape any later caller will reach for. Those two are the only `TFunction` call sites in the module;
everything else uses `ExecuteIfBound`, which is safe by construction.

**The request had already returned 2xx**, so the migration, the service credential and the write
were all working — the crash was on the way back, after the work was done.

### How it would fail

- A returning player standing at the configured start point, falling. Look for
  `Put back at ... where the world last saw this character.` in `ClientA.log`; its absence means
  either nothing was recorded or `bHasLastPosition` came back false.
- A returning player at the centre of the star system, 640 km below the ground. That is a missing
  position read as `(0, 0, 0)`, which is what the flag and its four tests exist to prevent.
- A brief moment at the start point before being put back, which is expected: the pawn is spawned
  before the backend has said who this connection is, and the restore happens when the answer
  arrives.
- A second ship parked at the world's starting point after a flying restore. That is
  `bSpawnStarterShip` scaffolding, not this — **115** retires it.

---

## 148 — The questline cannot be finished, and it breaks in two places

**Done 6 September**, awaiting a playtest. Found in a playtest on 6 September: Joe opened the industry panel to craft a hull and
asked where Crude Thruster comes from. It comes from nowhere — and measuring that turned up a
second break, one step earlier, which is the one he would have hit first.

**Retitled the same day.** It was written as "nothing sells a thruster" before the skill gate was
measured. Same task, fuller diagnosis: the subject is the chain, not the item.

### Break one: shipcrafting cannot be levelled at all

`build_shuttle_hull_section` requires **shipcrafting 5**, which is 388 XP on
`SkillCurve` — and every source of shipcrafting XP in shipped content sits behind that gate or
higher:

| Source | Needs | Grants |
| --- | --- | --- |
| `build_shuttle_hull_section` | shipcrafting 5 | 900 |
| `assemble_hull_shuttle` | shipcrafting 10 | 1200 |
| `build_alloy_frame` | shipcrafting 20 | 4000 |
| `assemble_hull_freighter` | shipcrafting 25 | 9000 |
| quest `intro_build_hull` | crafting a hull section | 900 |
| quest `intro_assemble_ship` | crafting a shuttle | 1200 |

A new character has 0. **The only way to earn shipcrafting XP is to do something that needs
shipcrafting 5**, including the quest, whose objective is that very craft. `IndustryService` enforces
it (`level < recipe.RequiredLevel` throws `SkillTooLowException`), so this is not a display fault —
the job cannot start.

Every other skill in the chain starts at a recipe requiring level 1: toolcrafting has
`craft_crude_mining_laser`, refining has `refine_ferrite_plate`, and gathering and mining are earned
by doing them. Shipcrafting is the only one with no ground floor.

### Break two: nothing sells a Crude Thruster

`assemble_hull_shuttle` needs one `crude_thruster`, and there is no way to obtain one.

- No recipe produces it. It is the only input in `data/recipes/core.json` with no recipe of its own.
- No quest grants it. The whole of `main-story.json` grants credits and skill XP, never an item.
- The faction does not sell it. `FactionOrderService` has `SellAsync` and nothing else — it is
  documented as "the faction standing orders that **buy** raw material for credits", the faucet of
  last resort, and there is no purchase path in the service at all.
- The player market cannot supply it, because no player can make one either.

**The content already says what the answer is.** `data/items/core.json` on `crude_thruster`: *"The
one intentional exception to everything being player-made. Bought from a faction supply order so the
onboarding chain can complete before the electronics skill exists. Remove once players can
manufacture thrusters."*

The decision was made and written down; the supply order was never built. That is the same shape as
the combat milestone that lived in three ADRs and no roadmap — a comment describing a mechanism
nothing implements reads exactly like one describing a mechanism that does.

### Why it matters more than two rows of content

**It is what blocks retiring the prop ship**, task 115's last open item. Joe's instruction on 31
August was to keep `bSpawnStarterShip` until the questline is verifiable end to end, and the
questline cannot be walked at all. 115 cannot close, and neither can the opening ADR-0012 describes.

It also means **nobody has ever flown a hull they crafted**. Summoning, holds, boarding and the
Ships tab are all built and tested against hulls inserted by hand, and the first end-to-end run of
the thing they exist for has never happened.

### Break one is fixed, 6 September

`build_shuttle_hull_section` now requires **shipcrafting 1**, and the recipe carries why. The
alternative — a level-1 shipcrafting recipe below it — is a new item nobody has designed, and it
would exist only to be a stepping stone.

The chain past it works out, and tightly: crafting the section pays 900 XP and the quest pays 900
more, which is 1800 against the 1154 that shipcrafting 10 needs for the shuttle. The materials are
just as tight — *Salvage Rights* gathers 10 scrap alloy, the mining laser eats 8, and the hull
section needs exactly the 2 that are left.

**`TheOpeningCanBeWalkedTests` is the test this leaves behind**, and it fails on both breaks: put
the level back to 5 and it reports *"By this point the questline has paid out 0 shipcrafting XP,
which is level 1"*; empty its `KnownUnobtainable` set and it reports the thruster. That set is the
remaining half of this task written down where a build can see it.

### Break two is fixed too, and not the way it was sketched

**Joe, 6 September, on being offered a faction supply order: *"Every item in the game should be
craftable."*** The rule was already written down — design bible §5 called the thruster "the one
intentional exception to 'everything is player-made'" — so this removed the exception rather than
building the shop that existed to serve it.

`craft_crude_thruster`: **electronics 1**, 120 s, 2 × `ferrite_plate` + 4 × `scrap_alloy`.

**The `electronics` skill arrives one milestone early**, which is the whole cost. It was always the
skill that owned thrusters — the bible's own note said the exception was "flagged for removal once
`electronics` exists" — and bringing it forward with a single level-1 recipe is a smaller thing than
a shop selling goods no player made. Its first recipe is level 1 for the same reason the hull
section's now is: a skill's own recipes are the only source of its XP.

**Inputs are what the player already has**, deliberately: no third gathering loop to introduce one
component. It is cheaper than the hull section it is fitted to, because a thruster is the smaller
half of a shuttle.

**What the supply order would have been for is lost, and worth naming.** The bible said it "gives
the market something to do on day one". Players crafting thrusters and selling them to each other is
that, and better — but nothing now sells anything to a player, so a character who spends to zero
still has only the faction buy order to climb back out with. That was already true.

`KnownUnobtainable` in `TheOpeningCanBeWalkedTests` is now **empty**, which is the whole chain
proved walkable from nothing.

### How this was missed### How this was missed

Every part of it is individually tested and correct. The recipes load, the skill curve is right, the
gate is enforced, the quests chain in the right order, and EconSim runs five simulated years over
the same pack. **Nothing anywhere asks whether a new character can actually walk the chain**, and
that is the test this task should leave behind: start from nothing, follow `main-story.json` in
order, and assert each step is reachable with what the previous ones give you.

---

## 149 — A quest you have looks exactly like a quest you could take

**Done 7 September**, awaiting a playtest. Belongs to **M5 — an interface**.

**Reported as "the quest system seems to be broken."** Joe, docked, pressed the accept key on
Salvage Rights and was told *"Nothing to accept"*.

**Nothing was wrong with the quest system.** The database:

```
character 10 (Prospector5752)
  intro_gather_scrap  "Salvage Rights"  InProgress  step 1  progress 0/10
  started 2026-08-14
```

The quest had been accepted three weeks earlier. The chain hands out one at a time, so nothing was
available *because* one was already held, and the refusal was literally true.

### What the panel actually said

```
-- Quests --  J accepts the next one
   Salvage Rights  0/10
      Gather 10 scrap alloy from the debris scattered across the surface.
```

Three faults in four lines:

- **Nothing said which section was which.** A quest you hold and a quest you could take rendered as
  the same bare indented line. The distinction — the only one that matters here — was left to be
  inferred.
- **The header advertised a key with nothing to do.** It named the accept key unconditionally, which
  is what invited pressing it.
- **The refusal named no reason**, when the reason was one sentence away and already in the client's
  own journal.

Now: `ACTIVE` and `AVAILABLE` headings, each shown only with something under it; the hint only when
something is on offer; and a refusal that names the quest in the way and the step that would move it
— *"Salvage Rights is already active - Gather 10 scrap alloy..."*. A quest waiting to be handed in
says that instead, because sending somebody back to a deposit for nothing is worse than saying
nothing.

### Why the progress was zero, which is not a fault

`step_progress` counts **gathering events, not holdings**. The character had 11 scrap alloy in a
station hangar and 150 gathering XP, all of it from before the quest was accepted, and none of it
counts. That is the design working — a quest completable from the market teaches nothing — but the
panel offers no hint of it, and "0/10 while holding 11" is a fair thing to be confused by.

**Deliberately not changed**, and Joe chose it: showing what you already hold beside the count was
offered and declined, as was counting holdings toward the step. Worth revisiting if it catches
anybody else.

### What this is really an instance of

The panel builders are pure functions with headless tests, and all four existing ones passed — they
assert that the quest is named, that progress renders, that finished quests are dropped. **None
asserted that two different kinds of thing were distinguishable**, because each was checked on its
own. `PanelSeparatesHeldFromOffered` now checks the pair, including the ordering, and
`AcceptRefusalNamesTheReason` checks the sentence.

### How it would fail

- The Quests tab showing an active quest with no `ACTIVE` above it, or `AVAILABLE` with nothing
  under it.
- The accept key still saying "Nothing to accept" while a quest is running — that would mean the
  journal reached the panel but not the refusal, which are two different calls on the same client.

---

## 150 — Quests pay themselves out, because nothing could ever hand one in

**Done 7 September**, awaiting a playtest. Found in a playtest the same day: Joe gathered the scrap
for Salvage Rights, and instead of the quest reading READY TO HAND IN it paid out and closed on the
last unit. *"That shouldn't happen."*

**The hand-in mechanism was entirely built and unreachable at three separate levels.**

1. **Content could not ask for it.** `QuestDef.RequiresTurnIn` existed on the entity with a
   paragraph explaining itself, and `RecordProgressAsync` branched on it — but `QuestContent` had no
   such field, the loader never wrote one, and the seeder never set it. All seven shipped quests
   were `false`, so the service set `ReadyToTurnIn` and paid out two lines later in the same call.
2. **No endpoint exposed it.** `QuestService.TurnInAsync` was written on 5 August, documented, and
   covered by four tests. `QuestEndpoints` mapped `accept`, `journal` and `available`.
3. **No client path.** The panel could render `READY TO HAND IN` — there was even a test for that
   wording — and nothing anywhere could act on it.

So the state was displayable and unreachable, and every quest in the game finished itself.

### Settled by Joe, 7 September

**Handing in is the norm, not the exception.** `requiresTurnIn` defaults to **true** when content
says nothing; a quest opts out by authoring `false`. Nothing had to be added to
`main-story.json` — the default is the decision.

**One key does the obvious next thing.** J hands in finished work if there is any, and otherwise
accepts what is on offer, and the panel header always names which: *"J hands in Salvage Rights"* or
*"J accepts the next one"*. The chain grants one quest at a time, so the two are never both waiting
— and finished work comes first, because a player standing on a completed quest wants paying before
being offered more of it.

### A nullable in content, and why it is not a plain bool

`QuestContent.RequiresTurnIn` is `bool?`, resolved by `TurnInRequired => RequiresTurnIn ?? true`.
Whether System.Text.Json honours an optional constructor parameter's default for an *absent* JSON
property has changed between versions, and a silent `false` there is precisely the bug being fixed.
Null cannot be mistaken for an authored value, and the seeder resolves it in one place.

### The tests that were missing, which is the interesting part

Every existing test passed throughout, including `AQuestRequiringTurnIn_FinishesUnpaid` — a service
test that proves exactly the behaviour players never saw, because it seeded `RequiresTurnIn = true`
by hand. **A service nobody can call still behaves correctly when called.**

Two new ones cross the boundaries nothing was watching:

- `QuestsAreHandedIn_RatherThanPayingOutWhereThePlayerStands` loads the shipped pack into a database
  and asserts the column matches what content asked for, and that the shipped quests really do
  require it. Deleting the loader's one assignment turns it red.
- `QuestEndpointTests` posts to `/quests/turn-in` over HTTP. A missing route is invisible everywhere
  else: the client gets a 404 and quietly does nothing, which looks exactly like an unbound key.

### How it would fail

- Gathering the tenth scrap and being paid immediately — that is the seeder still writing `false`,
  so check `select key, requires_turn_in from quest_defs`.
- `READY TO HAND IN` showing but J saying nothing happened: the route or the token, and the API log
  will say which.
- Being paid twice for one quest. `TurnInAsync` refuses the second and the endpoint answers 409, and
  there is a test for it, but it is the failure worth watching for.

## 151 — Boarding your ship teleports it into the station

**Done 7 September**, awaiting a playtest. Found the moment it could be: Joe finished the questline,
crafted the first shuttle anybody has ever built, summoned it, boarded it — and was teleported inside
the Capital Trading Hub.

**Task 114's docking resume, firing on every possession instead of once at sign-in.** From the log,
one line after the other:

```
Character 10 is aboard hull 5; its hold travels with them.
Character 10 was left docked at station 1; waiting for it to exist to put the ship back there.
```

`ResumeAtStationId` is set when identity resolves and never cleared, and `RefreshPossessedPawn`
hands it to whichever docking component is on the current pawn. A freshly boarded ship's component
has `DockedStationId == 0`, so the guard against repeating did not catch it, and the resume put the
ship at the station's own coordinate — which is the middle of the greybox.

### It was also redundant, which is the better reason to remove it

Task 114 moved the ship because a restart left it at a default position while the record said
docked. **Task 147 answers that properly**: a player comes back at the exact position they left,
docked or not. There is nothing left for the reposition to correct, so it is gone rather than merely
made one-shot — two mechanisms answering one question, where the older one is coarser and fires more
often, is how a ship ends up inside a building.

What remains is the record, which every new pawn genuinely needs: the range check does nothing while
`DockedStationId` is zero, and the station has to exist in the world before it is set or the first
check undocks somebody standing next to it. That is why the wait stayed and only the move went.

### A behaviour change worth knowing

A character whose stored docking says one thing and whose restored position says another is now
**undocked by the range check** rather than teleported to agree with the record. The world wins,
which is the right way round — and with 147 recording position every fifteen seconds, the two can
only disagree for a character who has never been anywhere since the migration landed.

### How it would fail

- Boarding a summoned ship and ending up inside the station: the reposition is back.
- Signing in docked and immediately being told "Left docking range": the record is being set before
  the station exists, which is what the wait prevents.

---

## 152 — Coming back in your ship left a copy of it at the station

**Done 7 September**, awaiting a playtest. Reported alongside the prop ship being retired: quitting
while flying and signing back in left **three** ships — the prop at the spawn point, one at the dock,
and the one the player was sitting in.

**Two of the three were the same hull.** Task 147 restores a player into a ship pawn at the position
they left. Task 115 asks the backend which hull is theirs and where it is parked, and the hull is
still recorded in the hangar it was summoned to — nothing moves it out when somebody climbs in — so
a second pawn was placed at the station.

**The duplicate guard could not see it.** `PlaceSummonedShip` skips a hull already in the world by
comparing `HullItemInstanceId`, and 147's restored pawn had none: the restore runs off a position
and a flag, before anything has asked the backend anything, so it spawned a plain ship pawn with an
id of zero.

Both halves are answered by the same three lines. `ActiveShipAsync` already reports whether the
character is aboard, so **a hull somebody is sitting in is never placed** — and that branch is also
the first moment the hull's identity is known, so it stamps the id onto the restored pawn on the way
past. `ReportedAboardHullId` is set with it, because the server already has them aboard and the
alternative is a board request for a state that is already true.

### The prop ship is off, which closes 115

`bSpawnStarterShip = false`. ADR-0012 says nobody starts with a ship, and the prop existed only so
that flight was reachable before a questline that grants a hull existed. Joe walked that questline
end to end on 7 September — crafted a shuttle, summoned it, boarded it, flew it — so the scaffolding
has nothing left to hold up.

Kept as a switch rather than deleted: it is still the cheapest way to reach flight without spending
a questline on it, which is worth having while flight is being worked on.

### Still open, and it is the next one of these

**A ship left anywhere that is not a station does not come back where you left it.** Pawns do not
survive a restart, and `PlaceSummonedShip` puts a hull at the station its instance is recorded in —
so stepping out on a planet, quitting, and signing back in leaves the player on foot beside nothing,
with their shuttle back at the hangar it was summoned to.

ADR-0012's "where a ship is needs no column" is true exactly while ships live in hangars. Being
aboard is now a second answer to where a hull is; being parked on a hillside is a third, and nothing
records it. That wants deciding before somebody loses a freighter to it — the honest options are a
position on the hull instance, or a rule that a ship left outside a station is recovered to one.

---

## 153 — A docked ship should leave the world until it is summoned again

**Done and confirmed by playtest, 7 September.** Joe: *"Docking and undocking, summoning, and
gathering are all working as expected now."* Decided by him after flying the first player-built
shuttle.

**Docking a ship should remove its pawn from the world.** It comes back by being summoned, which is
the verb that already exists for exactly that (ADR-0012).

### It is the rule the data model has been describing all along

`ShipService.SummonAsync` moves the hull instance into the hangar of the station the player is
standing at, and ADR-0012 says *"where a ship is needs no column: an owned hull is an `ItemInstance`
sitting in an inventory, and for a parked ship that inventory is the station hangar it was left
in."* A ship inside a hangar is not a ship standing on the apron, and until now the pawn stayed
anyway — so the world and the record disagreed for every ship anybody docked.

Summoning already reads as "fetch it out of the hangar". This makes docking the other half of the
same sentence.

### What it settles, and what it does not

**It answers half of 152's open question.** A ship left *at a station* now has one unambiguous
place: inside it, invisible, until summoned. What still has no answer is a ship left **on a
hillside** — landed, stepped out of, and logged off beside. Pawns do not survive a restart and
nothing records a position for a hull, so that one still reappears at the hangar it was summoned to.

Worth settling both at once, because they are the same question asked twice: **the states a hull can
be in are "in a hangar", "being flown", and "parked somewhere that is neither"**, and only the first
two are modelled. Being aboard became a real answer on 7 September
(`AboardShipItemInstanceId`); the third is still nothing.

### What was decided in the building

**The pilot arrives at the station rather than stepping out where the ship was**, chosen by Joe
against two alternatives on 7 September. Stepping out where the ship was is the smallest change and
the most literal reuse of the swap, but docking range reached five kilometres — so docking while
airborne would have dropped a pilot from five kilometres up, and docking at Deepdock would have left
one floating in space. Requiring the ship to be landed first was the other option, and it takes away
opening the market from the pilot's seat.

**Docking range went with it: a hundred metres, and five hundred at Deepdock.** The range is how far
a ship can be teleported now that docking removes it, so five kilometres stopped being a tolerance
and became a distance. It was also reaching from the capital's spawn point five hundred metres away,
which meant a new character was docked at the capital before walking anywhere. Deepdock keeps a wider
ring because finding a 25 m cube in empty space is a different task from flying up to a building
standing on a hillside.

1. **The pawn being destroyed is the one the player possesses.** `ASpaceMMOShipPawn::StepPilotOut`
   is the swap stepping out already performed, lifted out of `ServerDisembark` so there is exactly
   one of it — spawn a character where they belong, possess it, leave the ship behind. Docking calls
   it with a patch of ground beside the station and then destroys the ship; stepping out calls it
   with a patch of ground beside the hull and does not.
2. **The hold stays reachable, and that is the assertion the test makes.**
   `Docking_a_ship_parks_it_where_you_docked_and_its_hold_opens_there` flies a loaded shuttle from
   the spaceport to the market and asks for the hold there. Before the stow it answers null, because
   `ReachableHoldAsync` asks which station the hull is parked at and the answer was still the
   spaceport — so a ship docked anywhere it was not summoned to had an unreachable hold, which was a
   second, quieter half of this bug nobody had noticed.
3. **What another player sees is still open**, and still only matters once two people share a
   station.

### Two things the building turned up

**A ship docked at a trading hub would have been stranded.** `SummonAsync` refuses a station whose
kind does not take ships, so docking at Terra Outpost would have put a hull in Terra's hangar and
then refused to hand it back — leaving a player on foot on Terra with their only ship locked in the
building in front of them. Joe's decision: **fetching back what you parked here is not the same act
as having one brought.** A hull already in the hangar of the station you are standing at comes out
wherever that station is; the kind gate still applies to a hull that would have to travel. That is
one condition in `SummonAsync` and it is what stops docking behaving two ways.

**The stow names the hull rather than reading what you are aboard.** `StepPilotOut` possesses a
character pawn, and possession is what reports boarding — so the same keypress sends a disembark, and
a stow keyed off `AboardShipItemInstanceId` would race it and find nothing, leaving the hull in
whichever hangar it was last summoned to while its pawn had gone from the world. Both orders are
tested; `A_ship_is_parked_even_if_the_disembark_landed_first` runs the one that loses.

### A sibling fixed the same day

`ResumeAtStationId` held whatever was true when identity resolved and was never updated, so the
station it pushed onto each newly possessed pawn could be one the player had long since left — and
the range check would then undock them from the station they were standing at. It needed a pawn
change to be reachable, which used to mean landing and stepping out; docking a ship changes the pawn
in one keypress, so this task made it ordinary. `NoteDockedStation` now keeps it current from all
three routes: the key, flying out of range, and docking a ship.

### How it would fail

- **Pressing G in a ship and nothing vanishing.** Either the range is not tight enough to be in it
  (the log says `Nothing in docking range.`) or the stow found no ground — the message says which,
  and `Docked at %s, which has no ground beside it` is in the log for the second.
- **Docking and then not being able to summon.** The relaxed gate did not land, or the hull went
  into a hangar at a different station than the one docked at. `select id, inventory_id from
  item_instances` against `select id, station_id from inventories` says which.
- **The ship vanishing but the market not opening.** The docked record went to the ship's component
  and not the character's — `AdoptDocking` is what carries it, and the overlay reads the backend's
  copy rather than the pawn's, so the two disagreeing points at the stow request having failed.
- **Being told "Left docking range" a second after docking.** A hundred metres is now the whole
  tolerance, and the pilot is set down fifteen metres out; if the arrival lands outside the ring the
  range check undocks immediately.
- **Somebody else's ship moving.** The refusals are tested, but this is the one worth watching for.

---

## 154 - Borlash City is an exterior blockout in five editable districts

**Superseded 2 October by 167**, which rebuilt the city round from the concept art. What follows is
the square blockout's record, kept for its measurements and reasoning.

**Renumbered from 151 on 7 September, and the number it had is gone.** It was written into the
working tree while task 151 -- boarding your ship teleports it into the station -- was being
written, and commit bffce83 swept both in under the same identifier. Two things cannot share one,
so the newer stream of work took the next free number; 151 keeps the meaning the commit message
that closed it already gave it. Anything written before this date referring to "151" for the city
means this task.

**Built 7 September; awaiting Unreal import and walk-through.** Belongs to M7,
continuing 97, 127, 143 and 144. The input was the Origin Station Plans PDF,
CapitalGrandDistrict concept image and current design bible.

`tools/greybox/a07_borlash_city.py` creates all 17 A-07 sites, four gates,
four corner posterns, external docks, avenues, ring road and fountain square.
The assembled project and five previews are outside the repo, in
`D:/Documents/SpaceMMOAssets/Blender/Stations/BorlashCity/`. Five district FBXs
and a manifest of local anchors are in `client/RawContent/Stations/A07_BorlashCity/`.

**The PDF controls the plan and the concept supplies silhouettes.** The 400m
wall, 584m dock span and 72 x 44m market independently agree at one SVG unit
per metre. The clipped-square outer wall is retained. Domes, roof bands,
buttresses and HQ spires interpret the image; the other heights are assumptions
except the specified 12m wall, 20m gates and 45m HQ. The hotel follows the
schedule's 40m rather than the drawing's 38m. A-07 has no interior plans, so
building masses remain closed; entry panels mark future doors. Old supply and
finance labels do not introduce gameplay mechanics. No runtime data changed.

**Clearance comes from generated collision, not the schedule.** A conservative
1m grid inflated by 0.60m plus its cell diagonal caught blocked southern dock
exits and gate towers interrupting the ring. Open dock passages and inward
ring bypasses fix both. All 17 frontages, four gates and the ring connect with
at least 1.20m route width for the current 0.68m pawn. A point inside the market
is the negative control. This covers exterior ground routes, not interiors or
Unreal's actual sweep. Grid distances are not proof of the PDF's 85-second walk.

**Same material did not make overlap harmless.** Overlapping paving produced
black Cycles patches. Convex polygon subtraction now partitions the road and
ground surfaces without overlap, and the arrival render is clean. Workbench's
large-scene cast-shadow bands were disabled in review drawings; Cycles retains
physical shadows for the street-level views. Exact duplicate polygon checks
are still limited for partial intersections; renders were inspected as well.

**Verified after export:** 129 render meshes and 603 matching convex UCX hulls
re-import from five FBXs with under 0.05mm bounds/anchor error. Built scheduled
footprints/heights agree, overall bounds 584 x 560m and Z -2 to 45m. Run
`--check-only` or `--verify-exports-only` to reproduce the checks. FBX roundtrip
is Blender coverage, not an Unreal import/playtest. Import at authored scale,
place districts from the manifest once, then walk dock/postern/gate/square routes.
Do not fit the city to the Capital placeholder's 40m size. Terrain flattening
and gameplay station placement remain task 97 integration work.

---

## 155 — A ship left on a hillside should be there when you come back

**Done and confirmed by playtest, 7 September**, on the second attempt — see the correction below.
Decided by Joe alongside 153; **brought forward the same evening because task 153 made it
load-bearing rather than a nice-to-have.**

**Not yet exercised: a ship left away from a station across a restart.** Docking, summoning and the
Ships tab were all walked; landing on a hillside, quitting and signing back in was not, and it is the
half of this task with no playtest behind it.

### Three reports, one missing state

Joe, after playtesting 153: the ship disappears on docking as it should, but

1. **Summon does nothing and the row says "Already here".**
2. **`bCanSummon` is false** after docking, so a button bound to it is dead exactly when it is needed.
3. **Quitting and signing back in puts the ship outside the station** rather than leaving it in the
   hangar.

All three are one fault, and it is the one 153 opened. `SummonAsync` moves a hull into a station's
hangar and `StowAsync` moves it into the same place — so **"in this station's hangar" became true of
a ship you can walk up to and of one that has been put away**, and nothing told them apart.
`BuildShipRows` read the station alone and refused the only control that could bring the ship back;
`PlaceSummonedShip` read the station alone and spawned a pawn for a ship somebody had deliberately
docked.

**No client-side fix could reach report 3.** After a restart the database is all there is, and the
two states were the same row.

### A hull carries a position, and null means "in a hangar"

`ItemInstance.DeployedSystemX/Y/Z`, nullable, mirroring `Character.LastSystemX` and for the same
reason: a hull that is nowhere is not a hull at the origin, and a struct of three doubles would have
to invent a sentinel to say so. On every item instance rather than a hulls-only table, which is the
trade ADR-0006 already settled — "adding a column to a table full of live player items is far worse
than carrying an unused one".

So the three states a hull can be in are all modelled at last: the inventory says **which hangar owns
it**, `AboardShipItemInstanceId` says **who is sitting in it**, and the position says **where it
stands**, null when it stands nowhere.

**The record follows the world, both ways.** `PlaceSummonedShip` writes the position when it puts a
pawn down; `RecordWhereabouts` keeps it current every fifteen seconds and on disconnect while the
ship is flown, which is the half of task 147 a ship never had; `StowAsync` clears it. Summoning
deliberately does **not** set it — the simulation places the pawn and then says where it went, so a
crash between the two leaves a ship stowed, which is the safe way to be wrong.

**ADR-0012 is amended, not quietly contradicted** — point 6, and its open question "what happens to a
summoned ship when its owner logs out" is struck through and answered. That was this task's own
instruction and it is the part that would have been easiest to skip.

### What the Ships tab says now

Wording approved by Joe before it was built.

| Where | Action |
|---|---|
| `In the hangar` | **Summon** — at any station, including a market |
| `Outside` | `Already out` |
| `At another station` | **Summon**, at a shipyard or the capital only |
| `Parked away` | **Summon** — at any station, and this is how a forgotten ship is recovered |
| `You are flying it` | `Already yours` |

"In the hangar" is summonable even at a trading hub, which is the anti-stranding rule 153 settled:
fetching back what you parked here is not the same act as having one brought.

**The `Parked away` row and the code disagreed until 9 September, and the table was the one that was
right.** The code gated it by station kind, so a shuttle left on a hillside on Terra — which has no
spaceport — could only be walked back to, and one left behind by a player who flew home in another
ship could never be recovered at all. Joe settled it when task 161 surfaced it: **a ship standing in
the world is recoverable from anywhere.**

The rule now has two exemptions saying the same thing from different sides: you may always fetch
what is already in the hangar you are standing in, and you may always recover what you left
outside. Having a hull *brought* out of another station's hangar is the act that still needs a
shipyard, which is what `At another station` keeps.

### Verification

Six new tests. `A_ship_in_a_hangar_and_a_ship_standing_outside_it_are_different_states` fails against
**both** halves of the old behaviour, checked separately: inferring "deployed" from having a hangar,
and stowing without clearing the position. The panel test now covers all five rows.

### The fix was circular on its first attempt, and a playtest found it

**Reported by Joe the same evening: summon says the ship is waiting outside, and no ship appears;
the Ships tab still reads "In the hangar".** The log said it in one line, nine times —
`Shuttle (hull 5) is in a hangar; it stays there until it is summoned.`

The two rules above contradict each other. **Summoning deliberately does not record a position**,
because the record follows the world and the position is written once a pawn exists — and
`PlaceSummonedShip` then **refused to place anything that had no position**. Nothing could ever be
placed, and the summon reported success the whole time, because the message is sent by the client
before the server is even asked.

So placement now takes the intent, which is the one thing the row genuinely cannot carry: a hull
sitting in a hangar is **left alone on a sign-in and fetched out on a summon**, and the record is
identical in both. `EnsureActiveShipInWorld(bBecauseSummoned)` carries it from the two call sites.

`SummonAsync` also clears the position now. Recalling a ship left on a hillside moves which hangar
owns it, and a stale position would have put it back on that hillside at the next sign-in — the same
class of disagreement, one restart later.

**`DecideShipPlacement` is pure, public and tested**, and that is the actual lesson. The decision is
four branches over a struct; placement needs a world, a station actor and terrain, so it cannot run
headless — but the part that was wrong never needed one.
`SpaceMMO.Ships.PlacementSummonBringsItOut` fails against the circular rule, checked by restoring it.

### How it would fail

- **Summon still dead after docking.** The row will say which it thinks it is; `In the hangar` with a
  dead button means `bCanSummon`, `Outside` means the stow did not clear the position.
- **The ship reappearing outside after a restart.** `PlaceSummonedShip` logs `is in a hangar; it
  stays there until it is summoned` when it correctly declines — if that line is absent, the hull
  still has a position.
- **A ship left on a hillside coming back at the station.** The periodic write is not reaching the
  hull; the log line naming the position on placement is the first thing to check.
- **A ship appearing at the centre of the system.** A position read without the flag. The parser only
  reads coordinates when `deployed` is true, precisely because (0,0,0) is a real place.
- **Two ships after summoning.** The duplicate guard still compares `HullItemInstanceId`, and 152's
  fix is what stops the restored pawn racing it.

---

## 156 — G does nothing in a ship that has been boarded twice

**Done and confirmed by playtest, 7 September.** Docking and undocking work from the pilot's seat,
and gathering — the sibling that was fixed blind — works too. Reported by Joe immediately after 153
landed: *"Nothing happens pressing G while in my ship at the capital."*

**Which of the two re-bind routes originally dropped the key is still not pinned**, and now probably
never will be: the self-healing rebind makes the question unobservable. That is an acceptable place
to leave it, but it is a gap rather than an answer.

### What the log ruled out, before anything was changed

`client/Saved/Logs/SpaceMMO.log`, the run ending 21:25:14, answers most of it without a playtest:

- **Not range**, which was the obvious suspect the day 153 cut it from 5 km to 100 m. Joe stepped
  out at `(60.493, 0.021, 20.160)` km and the capital is at `(60.524, 0.000, 20.155)` km — **38 m
  apart**, comfortably inside the ring.
- **Not identity, not the station, not the server path.** Three seconds later, standing in the same
  place on foot, G worked both ways: `Character 10 docked at station 1` at 21:25:03 and
  `Character 10 undocked` at 21:25:04.
- **Not the key mapping.** `Config/DefaultInput.ini` has Dock on G and Board on F; they do not
  collide.
- **Not the new code failing to load.** The same log carries `docking range 0.1 km`, so the build
  under test is the one 153 produced.

**The discriminating line is the binding.** `Dock key bound on SpaceMMOShipPawn_0` appears exactly
**once**, at the first boarding. The two later boardings log `SpaceMMOShipPawn_0 will dock as
character 10` and no bind at all — while every character pawn, being a fresh actor each time, binds
on every possession.

### The mechanism, read out of the engine rather than guessed

`APawn::UnPossessed()` calls `DestroyPlayerInputComponent()` (`Pawn.cpp:727`), which is
`InputComponent->DestroyComponent(); InputComponent = nullptr;` (`Pawn.cpp:800`). **Stepping out of
a ship destroys that ship's input component.** Re-boarding builds a new one in
`APawn::PawnClientRestart` (`Pawn.cpp:510`), which calls `SetupPlayerInputComponent` on it — which
is why thrust and the Board key come back and only the dock key stays dead. The docking component's
binding was on the destroyed one.

This is the same fault the component already carried a comment about, and the comment was right
about the symptom — *"the key does nothing, silently, because no handler runs to say anything"* —
and wrong about being fixed. `BoundInput` was introduced so a flag could not mistake "already bound"
for "bound to something that is gone", and something still lost the re-bind.

**What is not yet pinned is which of the two re-bind routes dropped it.** Both
`HandlePawnRestarted` (off `ReceiveRestartedDelegate`) and the controller's `RefreshPossessedPawn`
call `BindInput`, and on paper both should have fired with the new component in hand:
`APlayerController::OnPossess` skips `DispatchRestart(false)` for a local controller and reaches
`ClientRestart` → `DispatchRestart(true)` → `PawnClientRestart` → `NotifyRestarted`, so the
delegate broadcasts *after* the component exists (`PlayerController.cpp:858, 914`). Reading further
stopped paying, which is where this file's own rule applies: stop proposing causes and print
numbers.

### What was done about it

**Binding is now self-healing rather than event-ordered.** `TickComponent` compares the pawn's
current `InputComponent` against the one actually bound, every tick, above the authority guard —
because on a dedicated server the machine that needs the key bound is the one without authority.
Comparing against the live component cannot double-bind and cannot go stale, so no ordering between
possession, restart and component registration can lose the key again.

**Three silent things now speak**, which is the rule 153 broke and this re-learns:

- `RequestToggleDock` logs that the key ran. "G does nothing" covered a dead binding, a station out
  of range and an unidentified character equally, and nothing in the log separated them.
- `BindInput` names the input component and says **bound** or **re-bound**. Two possessions of one
  ship pawn produced one line, and a dead key looked exactly like a working one.
- The out-of-range refusal logs the nearest station, how far it is, and what its ring is. It reached
  the player as an on-screen message and nothing else, and an on-screen message is the first thing
  lost behind a panel.

### How the next run tells the three apart

- **No `Dock key pressed` line on G in a ship** — input never reaches the component, and the
  self-healing rebind did not fix it. Look for `Dock key re-bound on SpaceMMOShipPawn_0 (input
  PawnInputComponent1)` on the second boarding; if that line is present and the press is still
  silent, the binding is live and something upstream is eating the key.
- **`Dock key pressed` and nothing after it** — the server path, not input.
- **`Nothing in docking range: nearest is …`** — range after all, with the numbers to say so.

### The sibling, fixed the same day

**`USpaceMMOGatheringComponent` binds input exactly the same way** — `BeginPlay` binds, hooks
`ReceiveRestartedDelegate`, and guards on `BoundInput.Get() == InputComponent`. It has never been
seen to fail, and that is luck rather than design: a character pawn is spawned fresh every time
somebody steps out of a ship, so its component is new and `BeginPlay` binds. The first thing that
re-possesses an *existing* character pawn kills the gather key silently, in exactly the way this
task's own comment already warned about — *"Missing this was why the key did nothing at all."*

It now carries the same self-healing rebind. Its tick was deliberately off and is now on, for one
weak-pointer compare a frame, which is the price of the only check that cannot be lost by an
ordering nobody has thought of.

Two components binding input the same way are two instances of one bug, and the second one is cheap
today and a playtest later.

### Blocked on nothing, but it is what 153's playtest is waiting behind

153 is written and tested and cannot be confirmed in a playtest until the key works from the pilot's
seat. Treat them as one sitting.

---

## 157 — Only two of the six stations exist in the world

**Done 8 September. Confirmed by playtest 9 September** — see below. The automated checks are
headless and cannot see what five worlds look like from a cockpit; Joe flew to one.

`Placed 2 station(s), 2 drawable; skipped 4 on bodies this scene does not have.` Only
`station_capital_hub` and `station_deepdock` became actors. Noticed by Joe on 7 September — *"the
Terra station doesn't exist yet"* — and confirmed in the log rather than assumed.

### The cause was one field that had never existed

Not station placement, and not scale or streaming, which is what this task predicted it would be.
**A body carried no position at all.** Not in `data/universe/origin.json`, not on the `Body` entity,
not in `BodyResponse`. Nothing anywhere could say where Terra was, so the client drew the one planet
it had compiled in and skipped every station belonging to a world it had never heard of.

The precedent for the fix was already in the same file: `station_deepdock` carries
`"systemPosition": [30.0, 12.0, 4.0]`, because a deep-space station has always needed one. A body
now carries the same field, travelling the path 123 established — `data/` → seed → Postgres → API →
client — and the client builds a planet for each body content places.

**`systemPosition` is authored at the radius bodies are DRAWN at, not at `radiusKm`.** This is the
load-bearing fact and it is written into `BodyContent`, the `Body` entity and the JSON itself. Every
body is drawn at the 20 km the client compiles in; `radiusKm` is the 1:10 figure (637 to 780 km) and
**drives nothing at runtime** — `USpaceMMOTerrainPaintSubsystem` applies a body's seed, relief and
frequency and has never touched its radius. So the five positions are spaced for 20 km worlds and a
ship that does 2 km/s, and they are 182 to 417 km apart: one to three and a half minutes of flight,
with at least 142 km of clear space between any two surfaces. Making `radiusKm` drive the drawn size
is 123's leftover, and it would move every one of these positions.

**The Capital did not move, and must not.** It is authored at `[60, 0, 0]`, where
`USpaceMMOWorldSubsystem::StartingPlanet()` compiles it in, because a character is given a pawn
*before* any of this arrives over HTTP — 323 ms before, measured in task 120 — and is positioned
against that compiled-in planet. `EnsurePlanet` therefore never moves a planet that already exists:
it warns, names both positions, and leaves it. `SpaceMMO.Bodies.AuthoredBodiesAreAllPlaced` asserts
the two agree, which is what stops the disagreement being authored in the first place.

### The expensive half was not the field. It was what "the planet" meant

**Ten lookups took the first planet the actor iterator returned and called it "the planet".** With
one planet in the scene that is correct; with five it is a bug that reads as physics. This is the
class-of-bug rule: found once, fixed everywhere the same day.

- `SpaceMMOShipPawn::GetAltitudeKilometres` and `GetOrbitalSpeedHere` — **and the comment above them
  claimed they shared "the same nearest-planet rule", which did not exist anywhere in the project.**
  It was true by accident, and would have gone on reading as a design decision.
- The ship's proximity classification, which decides landed, atmospheric or orbital, and so drives
  drag, the readout and task 90's landed state. A ship on the ground at Ares would have reported
  orbit.
- `ASpaceMMOCharacterPawn::ResolveSurface` — gravity is correctly summed over every body, but the
  surface normal was assigned once per planet and the *last* one won, and the first-ground placement
  took the first, so a character spawning at the Capital could be stood on Grimhold.
- `ASpaceMMOStationActor::GroundPositionBeside`, which is where a pilot is put down when they leave a
  station: it would have stepped somebody out of Terra Outpost onto the Capital's terrain.
- `USpaceMMODepositSubsystem::SceneBodyKey`, whose comment argued *for* asking the world rather than
  the configuration — sound with one planet, and with five it made "which body's deposits do we
  fetch" depend on spawn order.
- Deposit placement, and station placement, both of which now match a planet to a body by key.

Exactly **one** site already did it properly: `SpaceMMOPlayerController.cpp:857`, the authoring
bearing, which picks the nearest and says why. The rule is now `FSpaceMMOBodySelection` — a pure
function with tests — and `ASpaceMMOPlanetActor::NearestTo` on top of it.

**Nearest is by surface, not by centre**, and the test that proves it uses bodies of different sizes,
because every body is drawn at one radius today and a test written against equal bodies would pass
against either rule and constrain nothing.

### What was verified, and how

Headless, all of it. Client 234 tests, server 750 (Domain 461, Data 199, Api 90), 0 failures, after
a build reporting `Result: Succeeded`.

**The strongest evidence is not a test, it is the log.** A `-nullrhi` run of the game says what was
actually built rather than what the code intends:

```
Built a planet for body 'body_capital'  at (60.000, 0.000, 0.000) km, radius 20.0 km.
Built a planet for body 'body_ares'     at (40.000, -180.000, 30.000) km, radius 20.0 km.
Built a planet for body 'body_grimhold' at (-60.000, -100.000, 160.000) km, radius 20.0 km.
Built a planet for body 'body_terra'    at (-120.000, 60.000, 0.000) km, radius 20.0 km.
Built a planet for body 'body_verdance' at (200.000, 140.000, -60.000) km, radius 20.0 km.
5 of 5 body(ies) have a planet; 0 are authored nowhere; 5 planet(s) in the world.
Station station_ares_hub     placed on 'body_ares'     against terrain seed 20260802 ... frequency 12.0.
Station station_capital_hub  placed on 'body_capital'  against terrain seed 20260805 ... frequency 6.0.
Station station_grimhold_hub placed on 'body_grimhold' against terrain seed 20260804 ... frequency 16.0.
Station station_terra_hub    placed on 'body_terra'    against terrain seed 20260801 ... frequency 9.0.
Station station_verdance_hub placed on 'body_verdance' against terrain seed 20260803 ... frequency 7.0.
Placed 6 station(s), 6 drawable; skipped 0 on bodies content has not placed.
```

**The discriminating line is the seed, not the count.** Six stations placed would look the same
whether or not each was measured against its own world; five *different* seeds is what says they
were. Under the old first-planet lookup all five would have named one.

`5 planet(s) in the world` is counted off the actor iterator rather than off the loop that spawned
them, for the reason this project keeps relearning: the loop reports what it asked for. Two
subsystems build planets now — `USpaceMMOWorldSubsystem::BuildScenery` and the paint subsystem — and
their `OnWorldBeginPlay` order is not guaranteed, so the starting planet goes through `EnsurePlanet`
as well and a second Capital cannot be built. Without that count a duplicate would still have read
as "5 of 5".

- **The loader test was verified to fail against the bug**: making `SystemY` read `p2[0]` turns
  `AuthoredBodyPositions_ReachTheDatabase` red. So does swapping Y and Z in `BodyResponse`, against
  the API test.
- **The parse test uses a real payload**, captured verbatim from `GET /world/bodies` on 8 September
  rather than typed by hand — including the fact that the server sends `"systemY":60` and not
  `60.0`. That is the rule task 116's market panel earned.
- **Content is checked against the drawn radius on the client**, not on the server. The content
  validator deliberately cannot make an overlap claim: it knows only `radiusKm`, and an overlap rule
  there would reject every position in the shipped pack. It checks the thing that is wrong at any
  scale — two bodies at one point — and the client asserts the separation.
- `SpaceMMO.Bodies.StationsStandOnPlacedBodies` is the direct guard against this task returning: a
  station on an unplaced body is served, real, and drawn by nothing. **Verified by reproducing the
  fault**: deleting Terra's `systemPosition` from the shipped content turns it and
  `AuthoredBodiesAreAllPlaced` red together, which is precisely the state that produced this task.
- **And the wire test was inverted too.** A parser building `FVector(X, X, X)` fails
  `PositionArrivesFromTheWire`, which is the mistake a symmetric fixture would have let through.

### Confirmed by playtest, 9 September

Joe flew from the Capital to Terra and landed on it. Log `2026.09.09-01.15` to `01.25`.

**A body other than the Capital exists, is drawn, and is where content puts it.** That is the whole
claim of this task and it had never been seen. Three things corroborate rather than one:

- **It was the right planet, established from the track rather than from the picture.** Rebases 4 to
  6 give a heading of `(-0.896, +0.303, -0.325)`; the direction to Terra is `(-0.891, +0.291,
  -0.349)`, a dot product of 0.999. Every other body was behind him. Terra is the only body he could
  have been pointed at.
- **It was the right size at the right range.** A 20 km body at ~110 km subtends about 20°, which
  matches the disc in the screenshot to within a few percent — so it was a 20 km world at that
  distance, not the Capital seen from further off.
- **It wore its own palette.** Dark green lows blending to pale grey highs, which is Terra's
  authored *"green where it is low, weathered grey stone up high"* and visibly not Verdance's
  saturated canopy green. The paint pass reached a planet it had never painted before.

Landing worked, the patch built on Terra's terrain, and `station_terra_hub` was there — 423 m from
where he touched down, which is the whole of task 160.

### What is still open, stated rather than hidden

- ~~Three of the five worlds are still unseen.~~ **All five flown to, landed on, docked at and
  summoned from, 13 September.** Joe: *"I've flown to every planet and docked/summoned my ship,
  everything there is working as expected now."* Deepdock too.
- ~~**Deposits exist on one body only** — task 158.~~ **Done 13 September, headless**; every
  world places its own ore, and three of them had it authored inside the outpost.
- **`radiusKm` still drives nothing.** Grimhold and Ares are the same size on screen. 123's leftover.
- **Bodies do not orbit.** They are static points, which is what the authored field says and all that
  anything reads.
- **Four more bodies now pull on everything, and the number is 1.35%.** Gravity has always been
  summed over every planet on purpose — the ship pawn carries a comment saying that with a planet
  and its moon it is the difference between orbital mechanics working and not — and with one planet
  that sum had one term. Measured at a character standing on the Capital: Terra 10.8, Ares 11.9,
  Verdance 8.6 and Grimhold 8.9 cm/s², which largely cancel because they lie in different
  directions, for a net stray pull of **13.2 cm/s² against the Capital's 981**. On the ground that
  is nothing, and orientation is unaffected because the surface normal comes from the terrain rather
  than from gravity. Coasting in space it is 0.13 m/s², or about 240 m of drift in an unopposed
  minute, against a ship that thrusts at 200 m/s². **Expected, not a defect** — written down so that
  a slow drift noticed in a playtest is recognised rather than investigated.
- **153's anti-stranding rule and 155's "Parked away" row are now reachable** and still untested.
  That was the whole reason this task was chosen; it removes the obstacle rather than doing the
  walking.

---

## 158 — Deposits exist on one body only

**Done 13 September, headless. Confirmed on Ares by playtest, 30 September** — Joe: *"I see Ferric
Regolith outside the station"*, and the log shows him working `node_ares_regolith` for three units.
The other three worlds are still unwalked. The same playtest found 164, which is why some of these
rocks sat sunk into the ground.

Split out of 157 on 8 September rather than folded into it, because it is a different question and
157 was already about where bodies are.

`USpaceMMODepositSubsystem` fetched deposits for exactly one body — `SceneBodyId`, resolved from the
`BodyKey` in `DefaultGame.ini` — and `/world/bodies/{id}/nodes` was per body by design. So once a
player could fly to Terra, Ares, Verdance or Grimhold, they arrived at a world with a station on it
and no ore anywhere.

**This was true before 157 and invisible**, because the other four bodies could not be reached. It is
the same shape as the predictions this file keeps: a limitation that costs nothing until the thing it
limits becomes reachable.

### The three decisions, settled

- **Every deposit is fetched at world start, in one request.** `GET /world/nodes` replaces
  `/world/bodies/{id}/nodes`, exactly as `/world/stations` already serves "all of them at once
  rather than per body". The dedicated server hosts every player on every body, so it needs all of
  them regardless; the pack has ten; and one response cannot race itself the way five filling one
  `TArray` would — `FetchDeposits` does `Deposits.Reset()` before each send, so per-body calls would
  have kept only whichever answered last. "On approach" was streaming machinery for a problem the
  server could never have, and was not built. The old route's only caller was this one, so it went
  rather than staying as a route nobody asks.
- **There is no scene body.** `SceneBodyKey()` and `SceneBodyId` are gone from the subsystem. After
  157 they gated nothing but "bodies have loaded" — and gated it badly: a world seeded without the
  configured body never placed a station and said nothing. Every deposit names its body on the wire
  (`bodyId`, already parsed, already tested), and `PlaceDeposits` looks its planet up through the
  same `PlanetsByBody` map stations use, now one shared helper rather than the two answers to "which
  planet" it was.
- **The gather range needs no change.** `FindDepositInRange` is an 8 m nearest-deposit test in system
  kilometres, and the deposit prompt reuses it. The closest two bodies are Ares and Grimhold at
  183 km centre to centre, so ~143 km of empty space between their drawn surfaces. Verified by
  reading the component, not assumed — the task asked because 111 found gathering ignoring where you
  are, but that was the storage station, not the rock.

### What the building turned up

**Deposits now need the gate stations got in 157.** Fetched behind the bodies they could not arrive
first: a second round trip lands after the first, and the planets are shaped inside the first's
broadcast. Asked for up front they can, and did — the headless run below logged
`Loaded 10 deposit(s)` one line *before* `Loaded 5 body/bodies`. Placing on arrival would have found
no planet for any of them and warned ten times about content that was fine. `PlaceDepositsWhenReady`
waits on the same three things `PlaceStationsWhenReady` does, through one `IsGroundReady()`.

**Three of the five worlds had their ore authored inside the building.** The task's handover said the
other four bodies needed deposits authored; they did not — `node_terra_ferrite`, `node_ares_regolith`,
`node_verdance_amber`, `node_grimhold_slag` and `node_ares_regolith_b` were all in the pack. Measured
at the drawn radius, though, Terra's, Verdance's and Grimhold's one deposit each was **0.0 m** from
that world's station: the same direction to the digit, under a comment reading *"near that world's
own locked deposit"*. A rock at the centre of a 25 m cube with an 8 m gather range is one the playtest
would have reported as "no ore on Terra" a second time. Ares' two were already ~148 m out, evidently
nudged by hand. The three are moved to 150 m to match, each with a `$directionComment` saying why.

`SpaceMMO.Bodies.DepositsStandClearOfTheirStations` measures this against the pack: arc distance at
`StartingPlanet().RadiusKilometres`, cleared by half the station's configured `SizeMetresByKind` plus
the gathering component's `RangeMetres`, both read from where the game reads them. **It was run red
first**: against the unmoved content it named all three at `0.0 m ... clearing its 20.5 m`, and
nothing else.

### What was verified, and how

Headless. Client 244 (`scripts/tests.bat`, `PASS`), server 752 — Domain 461, Data 202, Api 89 — after
a build reporting `Result: Succeeded` from the source engine. Api is one fewer than 90 because the
four per-body route tests became three; Data was run in place, since a relocated build cannot find
`data/` and fails 26 content tests for that reason alone, which was checked before being believed.

- **The API test was verified to fail against the bug.** A one-body `.Where` on the query turns
  `Deposits_on_every_body_are_returned_together_each_naming_its_own` red, 1 of 7. And the scratch
  binary still carrying that filter was what first answered `GET /world/nodes` with one node — caught
  because the payload was read rather than the build trusted, and rebuilt.
- **The wire test is a real payload**, captured from `GET /world/nodes` on 13 September: one deposit
  per body of the ten served, asserting five distinct `bodyId`s and none of them zero.
- **`SpaceMMO.Bodies.DepositsStandOnPlacedBodies`** is 157's station guard for deposits, plus the claim
  of this task made against the pack rather than as a count: every placed body has at least one.

**The discriminating evidence is the log**, from a `-nullrhi` run against the new API. The seed is
what says each world got its own ore; ten deposits on one seed would be this task back again:

```
Loaded 10 deposit(s) across 5 body/bodies.
Loaded 5 body/bodies.
5 of 5 body(ies) have a planet; 0 are authored nowhere; 5 planet(s) in the world.
Planets have the shape they will keep; anything placed on the ground may go down now.
Deposit node_ares_regolith      placed on 'body_ares'     against terrain seed 20260802 ... frequency 12.0.
Deposit node_capital_ferrite_a  placed on 'body_capital'  against terrain seed 20260805 ... frequency 6.0.
Deposit node_grimhold_slag      placed on 'body_grimhold' against terrain seed 20260804 ... frequency 16.0.
Deposit node_terra_ferrite      placed on 'body_terra'    against terrain seed 20260801 ... frequency 9.0.
Deposit node_verdance_amber     placed on 'body_verdance' against terrain seed 20260803 ... frequency 7.0.
Placed 10 deposit(s) across 5 body/bodies; skipped 0 on bodies content has not placed.
```

And the positions, read off the actors rather than the labels: `node_terra_ferrite` at
`(-140.220, 60.607, 0.354) km`, twenty kilometres from Terra's centre at `(-120, 60, 0)`; Ares',
Grimhold's and Verdance's likewise, each on the `-X` face of its own world. The first run read
`0.202` there — the old direction, because the database had not been re-seeded — which is the
sort of thing a label cannot show and a coordinate does.

### How it would fail

- **`GET /world/nodes failed (404)` in the log, and `Placed 0 deposit(s)`.** The API serving the
  game is older than this change. Restart it; the route did not exist before 13 September.
- **`Placed 10 deposit(s) across 1 body/bodies`.** The one-body fetch is back, or every node's
  `bodyId` parsed as the same value. The wire test should have caught the second.
- **A deposit on Terra that is buried or floating while the station beside it is not.** It was
  measured against the wrong planet. The `placed on '...' against terrain seed` line for that deposit
  names the world it was measured against; it should be Terra's seed, `20260801`.
- **`Deposit ... is on body N, which has no planet in the world`** — a body content stopped placing,
  and `DepositsStandOnPlacedBodies` should already be red.
- **Ten warnings about missing planets on a run where the planets are fine.** Deposits were placed
  before the ground settled: the gate is not being waited on.
- **A rock inside Terra Outpost.** The database still holds the old directions; re-seed.

### What a playtest has to say

Standalone (`-game`) is what the last week's playtests used, and the client has authority there, so no
server re-cook is needed for this. Land at Terra, Ares, Verdance or Grimhold and walk out of the
outpost: there should be one rock about 150 m from it (two on Ares), with the deposit prompt naming
the world's locked material — Terran Ferrite, Ferric Regolith, Luminous Amber, Grimhold Slag. All of
them are **level 15** and, bar the amber, want the laser; the prompt will say so in the blocker
colour for a character below that, and that is content doing what ADR-0008 asked, not a fault.
---

## 159 — The project's engine pin was reverted by an unrelated commit

**Done 30 September, on Joe's say-so, and guarded.** `EngineAssociation` is the source build's GUID
again, `{76471CDA-4509-21F4-9199-24965F66CD1C}`, which the registry still maps to
`D:/Programming/UnrealEngineSource`. `SpaceMMO.Project.PinnedToASourceBuild` now fails if the field is
ever a version number again — checked both ways: it passes pinned and fails with "5.8", naming the
value and the setup.md section that explains it. It asserts the form, not this machine's GUID, so a
fresh clone with its own registration still passes. Client 251 tests, 0 failures.

The guard matters more than the edit: the pin was lost once by being swept into an unrelated commit,
and a revert that fails a test is one somebody sees the same day instead of a month later.

**It cost a build on 8 September.** Found while doing 157.

`SpaceMMO.uproject` says `"EngineAssociation": "5.8"`. `docs/setup.md` has a section titled *"The
project is pinned to the source build by GUID"* which describes it as
`{76471CDA-4509-21F4-9199-24965F66CD1C}`, explains why a version string is wrong, and records the
ping-pong it caused: a version resolves to whichever 5.8 engine is registered, the Epic launcher
registers itself as one, and each engine then finds the other's binaries foreign and offers to
rebuild them.

**So the documentation describes a state the repository does not have.**

### It was not a decision

- `c565359` — *"Pin the project to the source engine build, not just to 5.8"* — set the GUID
  deliberately and wrote the setup.md section explaining it.
- `1fe6d1a` — *"Log how a deposit mesh was fitted, so a sunken rock has a cause"* — set it back to
  `"5.8"`. That commit message is entirely about deposit placement and does not mention the engine.

Almost certainly the editor rewriting `.uproject` on open and being swept in. Nothing was decided;
something was lost.

### The cost, measured rather than predicted

Building 157 used `UE_5.8/Engine/Build/BatchFiles/Build.bat` — the command in setup.md **§2**, which
is the first build command in the file and is superseded a hundred lines later without saying so. It
reported `Result: Succeeded` and wrote binaries the source engine then would not load, so
`scripts/tests.bat` ran, queued nothing, and reported `FAIL: no completion line` with no test output
at all. That is a failure indistinguishable from a truncated run, which is the exact fault task 113
exists about — reached by a different road.

### What is verified

The GUID still resolves: `HKCU\Software\Epic Games\Unreal Engine\Builds` has
`{76471CDA-4509-21F4-9199-24965F66CD1C}` → `D:/Programming/UnrealEngineSource`. So restoring it is a
one-line edit that works on this machine today.

**Left for Joe rather than done**, because it changes how every tool resolves the project and the
GUID is machine-specific — a fresh clone or a reinstalled source build needs a different one, which
setup.md already warns about. It is his toolchain, and a wrong value means the project will not open
at all.

setup.md §2 now points forward to the section that supersedes it, which is the half of this that is
safe to fix without asking.

---

## 160 — Nothing on screen says where a station is

**Done. Joe added both `StationText` blocks and confirmed the line on the playtest that found 161
(`ae5c55f`), and the chevrons on every body on the 13 September flight to all five worlds
(`d3a428d`).** This line read "two Widget Blueprint blocks outstanding, and not yet playtested" until
30 September; the sections below are the record of building it. Found by Joe in the first playtest of a
second body, log `2026.09.09-01.24`.

He flew to Terra, landed beside what he took to be the outpost, pressed G, and got *"Nothing in
docking range"*. The refusal was correct in every particular:

```
Station station_terra_hub (TradingHub) at (-140.242, 60.607, 0.202) km,
  docking range 0.1 km, drawn as Cube at 25 m.
Touched down at (-140.241, 60.972, 0.388) km
Nothing in docking range: nearest is Terra Outpost at 266 m, and it docks within 100 m.
```

**Everything worked. He simply could not find a 25 metre cube on a planet.** The thing filling his
screen was terrain; the station was 423 m away at touchdown, 266 m at his closest, and behind a
ridge — Terra authors 0.5 km of relief at frequency 9.0.

### The geometry, because it is why this is not a small problem

- A ship's eye height at rest is about 2 m. On a 20.27 km world the horizon is `sqrt(2Rh)` ≈
  **285 m**, so from the ship itself a station at docking range plus a little is already over the
  edge of the world. This is the fact [[tiny-planet-horizon-is-283m]] records, met from a new angle.
- Curvature is not the obstacle: over 423 m the surface drops `d²/2R` ≈ 4.4 m, so 25 m of cube still
  clears it. Terrain is the obstacle, and on a rugged body it always will be.

### It is a consequence of 153, and 153 was right

Task 153 cut docking range from 5 km to 100 m, because range stopped being a tolerance and became
how far a ship may be teleported. That is correct and should stay. But **5 km was also, accidentally,
the discovery mechanism**: a pilot approaching a planet blundered into range. At 100 m nothing
blunders into anything, and the only body anybody had flown to was the Capital, where you spawn — so
the gap could not show until 157 made a second station reachable. A prediction re-read, in the shape
this file keeps describing.

### What exists, checked rather than assumed

- `USpaceMMOStationOverlay` is the **docked** UI — market, order book, ships tabs. It appears after
  docking and so cannot help anybody get there.
- `FCrosshairMarker` / `USpaceMMOCrosshair` is the **velocity** marker: "where will I end up". Not a
  station.
- Nothing else draws a station bearing. The only place the game states a station's distance is the
  refusal message, which means **the failure text is currently the game's only rangefinder**.

### Decided: both a readout line and an off-screen bearing marker

Joe, asked which: *"Both"*. The layout still needs drawing and agreeing before anything is built.

**The cost order is the opposite of what it looks like**, and it is worth knowing before choosing a
shape:

- **The bearing marker is the cheap half.** `USpaceMMOCrosshair` is drawn in `NativePaint` rather
  than assembled from Blueprint widgets, and already carries `MarkerOffset`, `bMarkerVisible` and
  `MarkerMaxRadiusFraction` for pinning to the screen edge. `FCrosshairMarker::ScreenOffset` already
  handles the sign trap where a direction behind the camera projects to the wrong side. So a second
  marker is C++ only — no editor work.
- **The readout line is the expensive half**, because the flight readout's layout lives in a Widget
  Blueprint and its text blocks are bound by name. A new line needs a `StationText` block added in
  the editor. It is `BindWidgetOptional`, so **a missing block means the feature silently does
  nothing** — no error, no line, and C++ that looks correct. That is exactly the failure this
  project's rule about diagnostics is about: it has to be obvious when it did not run.

`FSpaceMMOFlightReadoutText::Build` is already a pure function from inputs to finished strings, so
the wording is testable headless.

**Decided by Joe, 9 September**, and these were the open questions:

- **It persists on foot.** The crosshair widget was already shown for both pawns, and the docking
  component already exists on both, so this cost nothing.
- **How many stations depends on how close you are.** In orbit, every station on the near side of
  the body below — you are choosing where to go. In atmosphere, on the surface and on foot, the
  closest station *on the body you are on* and nothing else: a chevron pointing 190 km at Terra
  while somebody stands on the Capital is noise, because they cannot walk to it.
- **It hides while docked.** The overlay has the screen and the answer to "where is the station" is
  "you are in it".

**One thing that mode does not do yet, stated because it looks like a bug and is not.** Every body
has exactly one station, so in orbit the near-side rule has at most one thing to show and looks
identical to the close-in rule. Including deep-space docks is what makes it show two — Deepdock and
the capital hub, from Capital orbit — and it will not really earn its keep until task 97 puts
clusters of stations in one place.

---

### Built 9 September. Two Widget Blueprint blocks outstanding, and no playtest

Both halves, to the spec agreed above: persists on foot, proximity-dependent selection, hidden while
docked.

- `FSpaceMMOStationMarkers` — pure, in `SpaceMMOStationMarkers.h`. `FacesViewer` is the exact limb
  test; `IsHiddenBehind` is a clamped segment-versus-sphere for deep-space docks; `Select` is the
  two modes.
- `FSpaceMMOStationLine` — the wording, in the same header because it is the same feature. Both
  readouts call it, so stepping out of a ship cannot change what the line says.
- `USpaceMMODockingComponent::BuildStationMarkers` — gathers the actors and hands the rule values.
  One selection, read by the crosshair and by both readouts.
- `USpaceMMOCrosshair` draws the chevrons; `USpaceMMOFlightReadout` and `USpaceMMOOnFootReadout`
  each gained a `Station` line.

**`NearestStation` was rerouted through the same rule.** It was a loop of its own, and writing the
marker beside it would have made two definitions of "the nearest station" — one answering the HUD
and one answering *"nearest is Terra Outpost at 266 m"*. A pair like that is only ever found by
somebody standing in the wrong place wondering why two numbers disagree.

**Two judgements made while building, either of which Joe may reverse:**

- **Chevrons do not fade when the camera is swung; the reticle still does.** The fade exists because
  mid-orbit the velocity marker is lying about where the ship will end up. A station is where it is
  whatever the camera does, and swinging the camera to look for one is exactly when the mark must
  not vanish.
- **The far form names the world, not the body key.** `Terra Outpost 118 km · at Terra`, and
  `Deepdock 33 km · deep space`. The sketch said `on body_terra`; a key is a content identifier and
  a player is choosing which planet to fly to. A deep-space dock is worth calling out, because the
  answer to "which planet do I land on" is "none".

### Verified, and one check that turned out not to be one

Client 241 tests, 0 failures, after a build reporting `Result: Succeeded`.

**The near-side rule was verified to fail against the bug it exists to prevent.** Replacing
`FacesViewer` with the obvious hemisphere test — `dot(Out, Viewer - Centre)` rather than
`dot(Out, Viewer - Station)` — turns `NearSideIsTheLimbNotTheHemisphere` red and nothing else.

**Two of the seven tests exist because a test caught the author's arithmetic rather than the code's.**
The planet-and-moon case had its geometry backwards and both rules agreed on it; the occlusion case
asserted a dock at `(-60, 40, 0)` was visible when its sight line passes **18.97 km** from the centre
of a 20 km world. Both times the implementation was right. That case is now asserted the other way,
because "looks clear of the limb and is not" is exactly what a sloppier rule gets wrong.

**The headless end-to-end check does not work, and the reason is worth keeping.** The intention was
to run `-nullrhi` and look for the missing-`StationText` warning: if the widget said it had a
station to name, the whole chain from docking component through selection to wording had
demonstrably run. It never appears — **Slate drives `NativeTick` from `Paint` (SWidget.cpp:1505),
and a run with no renderer never paints**, so no widget ticks and the absence of the warning means
nothing at all. The run is otherwise healthy: it signs in, claims character 10, and resumes flying
at `(-140.222, 60.748, 0.483)` km, which is 315 m from Terra Outpost — the exact case the feature
is for, sitting there untested.

So **the wiring is unverified by anything except playing it.** The rule is tested, the wording is
tested, the selection is tested; that a widget tick reaches them is not, and cannot be here.

### What Joe has to do before the line appears

Add a text block named **`StationText`** to **two** Widget Blueprints: `WBP_FlightReadout` and
`WBP_OnFootReadout`. The chevrons need no editor work.

Both bindings are `BindWidgetOptional`, so a missing block shows nothing and errors nothing — which
is indistinguishable from a broken feature and would be looked for in the wrong file. Each widget
therefore says once, in the log, that it had a station to name and nowhere to put it, quoting the
line it would have drawn.

---


## 161 — Docking at a station for the first time returned 500 and left the ship nowhere

**Fixed 9 September; confirmed by playtest 13 September at every station it could have bitten** —
Terra first, then Ares, Verdance, Grimhold and Deepdock, each a first-time hangar creation and each
a latent instance of the same race. All stuck. Found by Joe playtesting, log `2026.09.09-03.01.06`. The fix is
server-side and needs the API restarted; no re-seed, no migration.

Joe docked his shuttle at Terra Outpost, was put ashore, opened the Ships tab and found **`Parked
away`** with **Summon** disabled and `Not a shipyard`. His ship's pawn was gone from the world and
he could not call it back.

### It was not the anti-stranding rule failing. It never got the chance

153's rule is exactly right for this: a hull **in the hangar of the station you are standing at** is
summonable whatever kind that station is. Had the dock completed, the row would have read `In the
hangar` and the button would have worked at a trading hub.

The stow never happened:

```
Hull ... is in station 2's hangar; its pawn has left the world ...   <- client, optimistically
Character 10 docked at station 2.
Warning: Request failed (500): An error occurred while processing your request.
```

`GET /ships/10/active` afterwards said it plainly — **`"stationId":1, "deployed":true`**, the
Capital's hangar, with a position on Terra. The client had taken the pawn out of the world and the
server had not recorded any of it.

### The cause: two requests reaching for the same new hangar at once

Docking sends `DockingService.DockAsync` and `ShipService.StowAsync` in the same frame, and **both
call `GetOrCreateStationHangarAsync`**. Where the character has never had a hangar at that station,
both read nothing, both insert, and the unique index on `(character, station, kind)` rejects the
loser with `23505 duplicate key`. Nothing caught it, so it left the endpoint as a 500.

**The index comment predicted this exact race** — *"two concurrent get-or-create calls would each
create a hangar"* — and the index is right and stays. It is what stops a character's goods being
split across two containers, one of which nothing would ever look in. What was missing is the other
half: the loser reads back what the winner made.

**It can only ever happen once per station**, which is why a month of docking at the Capital never
showed it and Terra Outpost did on the first visit. Task 157 made the second station reachable; this
is the first fault that arrival exposed.

### Why every existing test was blind to it

Three reproductions were written before the right one:

1. Stowing a hull at a trading hub — already covered, passes.
2. Stowing a hull that has been **flown**, so `DeployedSystemX/Y/Z` are set rather than null as they
   are after a summon. Passes. Kept, because it is a real gap in what the suite covered.
3. The same with the disembark landing first, matching the live `"aboard":false`. Passes.

None of them fail, because **all three are sequential and the fault is a race**.
`Two_things_reaching_for_the_same_new_hangar_at_once_both_get_it` runs the two calls together and
fails against the old code with the Npgsql duplicate-key exception, which is the only version that
proves anything.

### Two diagnostics that made this slower than it needed to be, both fixed

- **`Request failed (500)` named nothing.** Docking fires three requests in one frame and the log
  said only that one of them had failed. Working out which took reading the client, the endpoints
  and a database index. It now logs the verb and path, which were both already in hand at the call
  site.
- **The stow log line printed the station's name where the ship's belonged**, so it read *"Terra
  Outpost is in station 2's hangar"* — a true sentence about the wrong subject, read for a while as
  evidence about the ship. It names the hull now.

### And a rule Joe settled while it was open

Finding this exposed a second question: **a ship left on a world with no spaceport could not be
recalled at all.** `Parked away` was gated by station kind, so a shuttle forgotten on a hillside on
Terra could only be walked back to — and one left behind by a player who flew home in another ship
was gone for good.

Joe asked whether every dockable station should have a shipyard instead. Rejected in favour of the
narrower change, because it would make `Spaceport` a meaningless station kind and remove a reason to
travel. **Decided: a hull standing in the world is recoverable from any station**; one sitting in
another station's hangar still needs a shipyard.

The discriminator is a position, which is the same fact task 155 made load-bearing: a hull with one
is outside, a hull without one is in a building. Both sides changed together —
`ShipService.SummonAsync` and `USpaceMMOStationOverlay::BuildShipRows` — because a button that
offers what the server refuses is worse than one greyed out.

**Tested as a pair, deliberately.** `A_ship_left_standing_in_the_world_is_recovered_at_a_market` and
`A_ship_is_not_brought_to_a_market` differ in exactly one thing — whether the hull has a position —
and must disagree. Removing the exemption turns the first red and leaves the second green, which is
what says the gate was narrowed rather than deleted.

---

## 162 — Summoning a ship that is already standing somewhere else does nothing

**Fixed and confirmed by playtest, 13 September** — *"docking + summon is working as expected
now."* That one summon exercised three changes at once: the hangar race from 161, the rule that a
ship standing in the world is recallable from a trading hub, and the recall of a pawn standing
elsewhere. Found by Joe on the first playtest after 161, log `2026.09.13-12.48`.

He signed in on Terra. The resume stood his shuttle where it was last recorded — `(-140.387,
60.734, 0.852)`, 665 m from Terra Outpost, which is where the whereabouts writer had last caught it
before 161's failed stow. He walked to the outpost, docked on foot, and pressed **Summon**. The row
changed to `In the hangar`, the transient said *"Shuttle summoned. It is waiting outside."*, and no
ship appeared. Four presses, four times.

```
12:45:54  Shuttle (hull 5) is in the world at (-140.387, 60.734, 0.852) km.     <- the resume
12:48:43  Shuttle (hull 5) is already in the world; not spawning another.      <- every Summon
```

### The server did its half. The client mistook a summon for a sign-in

`SummonAsync` moved the hull into Terra's hangar and cleared its position, which is why the row read
`In the hangar` — correct, and the exact state 153's anti-stranding rule makes summonable at a
trading hub. `PlaceSummonedShip` then found a pawn for that hull already in the world and returned.

That check exists for task 152: signing in beside a ship you summoned earlier must not make a second
copy. It was applied before the placement branched, so a **summon** with the pawn standing elsewhere
was treated identically — and a summon means the opposite. The record said "in the hangar" while the
world showed a ship on a hillside 665 m away, which is the disagreement task 155 exists to remove,
reached from the other side.

**Fixed by recalling the pawn on a summon.** When placement is `BesideStation` and a pawn for the
hull already exists, it is removed and a fresh one is stood beside the station by the placement code
every other summon uses. Removed rather than teleported: the pawn is unpossessed — a possessed one
answers `AdoptFlyingPawn` first and never reaches this branch — and a fresh spawn reuses the ground
resolution, lift and offset that already work rather than adding a teleport with physics state to get
wrong. Nothing writes the old pawn's position afterwards, because `RecordWhereabouts` reads only the
possessed pawn. Signing in beside an existing pawn keeps the early return.

**Not covered by a test**, and stated: `PlaceSummonedShip` needs a world and actors. The decision
that could be made pure — "does this placement replace an existing pawn" — is one comparison, and
extracting it would be testing that `==` works. The playtest is the test: summon with the ship
visibly elsewhere, watch it vanish there and appear here.

### Also seen, and resolved by looking: Terra Outpost was drawn all along

Standing "43 m" from it with the chevron pointing at it, nothing was on screen. Joe, 13 September:
*"the station actually appears, I was just 'inside' it so it wasn't showing."* Back-face culling —
from inside a closed box there is nothing to see, and the first "stuck" screenshot's dark panels
with straight seams were its interior faces, not terrain.

**One number did not add up, and it was the cube.** The readout said 43 m and a 25 m cube's faces
are 12.5 m from its centre, so you cannot be inside it from 43 m. Joe then said the cube was
*"muuuuuuch larger than 25m"*, and task 163 measured it: **625 m**. At 43 m you are deep inside.

Everything below was written before Joe looked, and is kept because the diagnostic it produced is
what will answer the size question.

Every line that could hide it has been read and does not: the fallback keeps the constructor's Cube
with `BasicShapeMaterial`, nothing calls `SetVisibility(false)` on that path, the hull is scaled
×25, and the actor repositions on every rebase. **The Capital is drawn as
`BP_Station_A02_CapitalHub_C`, and has been since task 127** — so the placeholder-cube path has not
been looked at in the world since, and Terra, Ares and Deepdock are all on it.

That is the point CLAUDE.md says to stop theorising, so two things instead of a seventh guess:

- **`ShowFlag.Lighting 0` in the running game** separates unlit from not drawn. Terra's sky is
  black and the ground is authored near-black, so a dark grey cube whose near face is unlit has no
  silhouette at all — "black on black" is a live candidate, not a defect in the cube.
- **Each station now logs its draw state once the renderer has it** — visible, hidden, registered,
  proxy, building, mesh, material, scale, world position, bounds — the same measurement the patch
  has carried since task 84. The next run answers this from the log, whatever Joe sees.

---

## 163 — Every placeholder station was twenty-five times too big, and the log said "25 m"

**Fixed 13 September, measured before and after, and confirmed by playtest the same day** — *"the
station is 25m now, deepdock is all good too."*** Found by Joe, who had to
walk *"200-300 meters out of the center"* of Terra Outpost to see it from outside — a station whose
every log line said it was drawn at 25 m.

### Measured, not reasoned

`Station %s finished spawning at actor scale %s`, read off the actor after `FinishSpawning`:

| Station | Before | After | Intended |
|---|---|---|---|
| `station_terra_hub`, Ares, Verdance, Grimhold | **625** | 25 | 25 m — 625 is 25² |
| `station_deepdock` | **1225** | 35 | 35 m — 1225 is 35². A 1.2 km cube in space |
| `station_capital_hub` | 1 | 1 | Blueprint, absolute scale — unaffected |

**The Capital escaped, and that is why nobody saw it.** Its Hull is hidden under
`BP_Station_A02_CapitalHub_C` since task 127, and the Blueprint has absolute scale. The one station
anybody looked at for months was the one that could not show the fault.

### The cause is in the engine, and it is documented there

`AActor::FinishSpawning` compares the transform it is handed with the one `SpawnActorDeferred` was
given. When they differ it assumes the caller wants both — *"caller passed a different
transform!"* — and composes them (Actor.cpp:4394–4403):

```cpp
FTransform const TemplateTransform = RootComponent->GetComponentTransform() * OriginalSpawnTransform.Inverse();
FinalRootComponentTransform = TemplateTransform * UserTransform;
```

Stations were deferred-spawned at Identity, `Configure` set the root to scale 25, and the spawn
then called `FinishSpawning(Placed->GetActorTransform())` — handing back a transform that already
carried the 25. Different from Identity, so composed: 25 × 25.

Position was mangled by the same composition and **self-corrected on the first rebase**, because
`ApplyRenderTransform` resets location and rotation and nothing ever resets scale. So docking
ranges were exactly right around a building twenty-five times too large — two things that should
have disagreed loudly agreed by accident, for as long as stations have existed.

**The fix is one word**: `FinishSpawning(FTransform::Identity)`, the transform the actor was spawned
at, so the engine sees no difference and keeps what `Configure` set. It is what the planet actor and
the ship pawn already did.

### A sibling that turned out not to be one — kept because the measurement is the point

Deposits looked identical: same deferred spawn, same scaled root, same transform handed back.
**They read 2.04 before the fix and 2.04 after it.** A deposit scales itself in
`ApplyRenderTransform` from `BeginPlay` — *after* `FinishSpawning` — so its root was still at
Identity when the engine compared, and nothing was composed. The station scales in `Configure`,
before. One line of timing was the whole difference.

The deposit spawn was changed to Identity anyway, because it would have become the same 625 m fault
the day somebody moved that scale into `Configure` for a good reason. But the first draft of its
comment said every rock had been forty per cent too big, reasoned from the pattern — and the
measurement said no. **That comment was false for about six minutes and is the reason this task
has a before-and-after table rather than a paragraph of reasoning.**

### What this changes about earlier conclusions

- **Task 162's "inside it at 43 m" now adds up.** A 625 m cube has faces 312 m from its centre; at
  43 m you are deep inside it, seeing terrain through culled back-faces and nothing else. The first
  "stuck" screenshot's dark panels with straight seams were its interior.
- **Task 160's 266 m refusal was from inside the building it refused.** The docking range was
  measured to the station's centre, correctly, while the player stood inside a cube that was
  supposed to be 25 m across.

The per-station `finished spawning at actor scale` line stays, so this is a grep next time rather
than a walk.

---

## 164 — The ground a player sees was a metre from the ground everything stands on

**Done 30 September. Confirmed by playtest the same evening** — Joe: *"working as expected"*, and the
`FEET:` lines from his walk on Ares say the same in centimetres; see below.

Found by Joe on Ares, 30 September: *"my player doesn't always stand perfectly on the surface. At
times, he sinks into it, and same with some of the ore deposits … Sometimes he walks perfectly fine
… but as the terrain changes, he sinks in at times. This happens on all planets, but is most notable
on planets with more hills."* The screenshot has him chest-deep, the HUD reading `On foot (19.911,
-180.340, 30.613) km … GROUNDED` and `Up V(X=-0.98, Y=0.21, Z=0.05)`.

### The frame, rebuilt from the log rather than reasoned about

The log recorded the patch he walked on — `Terrain patch at (19.904, -180.278, 30.744) km: 32768
triangles across 5.0 degrees`, built during the descent and never rebuilt after — and the HUD
recorded where he stood. Rebuilding that patch in a test and reading the drawn triangle along his
direction put **the drawn ground 1.11 m above his feet** (0.87 to 1.30 m allowing for both numbers
being rounded to a metre).

**The check that it was the right place on the right function**, rather than a plausible number
from somewhere nearby: the height function's normal at the rebuilt position came out `(-0.98, 0.21,
0.06)`. The HUD printed `(-0.98, 0.21, 0.05)`. The character's up is that normal, so the
reconstruction and the running game agree about where he was standing.

### The cause

Everything that stands — the character, every deposit, every station, a landed ship — is placed on
`FPlanetTerrain`'s height function; that is ADR-0002 and task 88, and it is right. What a player
sees is `FPlanetPatch`'s triangles, whose vertices are on the function and whose faces are flat
between them. Nine octaves at the base frequencies content authors (6 to 16) put features 4.9 to 13
m across on every world, while the walking patch had a vertex every 21.8 m (4°) to 27 m (5°). So the
character walked over bumps a metre high that the mesh drew straight lines across.

Measured on every world, everywhere a walker can stand while one patch is up:

| body | base frequency | mean gap | p95 | worst (5° patch) |
|------|---------------|----------|-----|------------------|
| Capital | 6 | 0.18 m | 0.46 m | 1.38 m |
| Verdance | 7 | 0.24 m | 0.63 m | 1.48 m |
| Terra | 9 | 0.39 m | 1.02 m | 2.54 m |
| Ares | 12 | 0.53 m | 1.38 m | 4.02 m |
| Grimhold | 16 | 1.00 m | 2.61 m | 7.07 m |

**It was never only sinking.** On Ares a third of the ground had the drawn surface more than 25 cm
above the feet and another third more than 25 cm below them; sinking is simply the one that reads.
The ordering is exactly Joe's "more hills".

**"As the terrain changes" is the same fault whichever way it was meant.** Walking onto different
ground changes the gap, which the table measures. And the ground itself changes shape when the patch
is rebuilt around the viewer: the new grid samples the fine detail at different places, and two
independent samplings differ by about 1.4 times the gap, so drawn hills would move by up to a metre
where the function never moved. That second part is inferred from the measured spread, not observed.

### Why nothing caught it, which is the part worth keeping

- **`SpaceMMO.Patch.SitsOnTheTerrain` checks the vertices**, and the vertices are on the function by
  construction. It could not fail. The faces are what a character stands beside.
- **The patch report's `camera is 6.31 m ABOVE the patch surface beneath it (height function says
  6.31 m)` read the patch's centre vertex** — the same sample twice — under a comment calling it
  "the one thing the terrain model may never violate". It now reads the triangle.
- **Task 122 measured this on 19 August** — 0.5 m mean, 2.7 m worst at the walking patch — and
  concluded *"Half a metre where a player stands … the mesh is faithful where fidelity is
  perceivable."* Half a metre where a player stands is a buried pair of boots: the character's own
  body is the ruler, so the error is perceivable exactly there. And 122's first reopen condition,
  *"Raising `BaseFrequency` past 12"*, was met by content the day Grimhold was authored at 16.

### What each remedy buys, measured before anything was built

On Grimhold, the worst world, 4° patch:

- **Fewer octaves alone** needed four to get the mean under 15 cm, which flattens the planet.
- **More vertices alone**: 513 squared still left a 1 m worst case, and rebuilding costs 240 to 280
  ms on the game thread against 15 to 17 ms for today's 129 (257 is 58 to 69).
- **Both, spent where the player is**: a graded grid at today's 129 squared with the octaves nothing
  can draw removed. p95 within 80 m of the viewer went from 2.25 m to 6 cm.

The cap was then chosen the same way, by sweeping it under the patch the game builds, everywhere a
walker can stand (p95 / worst of the gap, underfoot):

| cap | Capital | Verdance | Terra | Ares | Grimhold |
|-----|---------|----------|-------|------|----------|
| none (graded grid alone) | 4.3 / 12 cm | 6.4 / 15 | 13 / 32 | 21 / 50 | 43 / 98 |
| 512 | 1.2 / 2.7 | 1.6 / 3.9 | 1.6 / 4.1 | 3.3 / 8.0 | 7.8 / 18 |
| **400** | 1.2 / 2.7 | 0.9 / 1.9 | 1.6 / 4.1 | 3.3 / 8.0 | **4.6 / 10** |
| 256 | 0.6 / 1.3 | 0.9 / 1.9 | 0.7 / 1.5 | 1.4 / 3.1 | 4.6 / 10 |

The grading alone is worth a factor of ten and is not enough on its own; 256 would buy two
centimetres on Ares at the cost of an octave on three worlds.

### What was done

- **`FPlanetTerrainConfig::MaxFrequency`, default 400.** Octaves stop before passing that many
  features per radius, which leaves no detail finer than 50 m on any world — nine times the 5.5 m a
  walker's patch draws. In features per radius rather than an octave count because the bodies do not
  share a base frequency: nine octaves was 13 m on the Capital and 4.9 m on Grimhold. Octaves per
  world now: the Capital seven, Verdance, Terra and Ares six, Grimhold five.
- **A graded patch grid** (`FPlanetPatchConfig::CentreSpacing`, `FineExtent`,
  `FPlanetPatch::GridCoordinate`). Even steps of a quarter out to 40% of the grid, then widening to
  the rim: a vertex every 5.5 m under a walker, 2.75× the even spacing a kilometre and a half away.
  `ASpaceMMOPlanetActor::PatchFor` grades by the square root of altitude over rim distance, bottoming
  out at a quarter underfoot and nearly even at the top of the atmosphere, where the patch hands over
  to the globe's even sampling.
- **Rebuilt before a walker leaves the fine ground.** Near the ground the drift allowance is half
  the fine radius — 76 m on foot, where the fine ground reaches 153 m — instead of 0.4 of the patch
  (560 m). Higher up it is still 0.4, or a pilot at 200 m/s would rebuild every second.
- **`FPlanetPatch::DrawnRadiusKilometres`** — where the drawn ground is along a direction, read
  through the triangle from the same four corners `Build` places. Everything below measures with it.

### What the game says about it now

Two new lines, both as a headless run printed them on 30 September:

- `FEET: drawn ground 0.04 m above the feet now, worst +0.04 m over 363 frame(s); feet 0.00 m above
  the height function, GROUNDED.` — once a second while `SpaceMMO.LogCharacterDraw` is on, which is
  the default. Silent with no patch underfoot rather than printing zeros.
- `  patch grading: centre spacing 0.250 of even, fine for 153 m; rebuilt in 22.5 ms on the game
  thread, before the render proxy.` — on every rebuild, so what one costs in the game is read rather
  than assumed. **22 to 33 ms** in those runs, with another game using four cores; 15 to 17 ms for
  the build and assembly alone on an idle machine.

### Verified, and how

Headless. **The fix is not yet seen by anybody** — every number here is the mesh read back through
`DrawnRadiusKilometres`, which is itself held to the built triangles, and nothing about how the
smoother ground looks has been judged.

**`SpaceMMO.Terrain.DrawnGroundMeetsTheFeet`**, on every authored world, sampled around its outpost,
its rocks and five spread-out places, everywhere a walker can stand before a rebuild (p95 / worst):

| body | underfoot | out to 150 m |
|------|-----------|--------------|
| Capital | 1.6 / 3.3 cm | 1.3 / 3.5 cm |
| Verdance | 1.7 / 3.8 cm | 1.1 / 2.7 cm |
| Terra | 2.2 / 4.8 cm | 2.4 / 5.9 cm |
| Ares | 4.4 / 12 cm | 3.7 / 10 cm |
| Grimhold | 5.0 / 15 cm | 5.2 / 13 cm |

against a bar of 6 / 20 cm underfoot and 10 / 30 cm out to 150 m, where it was 0.5 to 2.6 m before.

**Each new test was run against the fault it exists for, and went red for that reason**:

- The detail cap removed from the guard's terrain: Terra p95 13 cm, Ares 22 cm with a 52 cm worst.
- The grid made even again, cap kept: Terra p95 32 cm, Ares 60 cm with a 1.4 m worst. So the guard
  needs both halves of the fix, which is the claim.
- `DrawnRadiusKilometres` given the other diagonal: `DrawnGroundIsTheBuiltMesh` off by 2.2 m on an
  even patch and 4.0 m on a graded one.

All three restored, the full suite passed, and no injected line was left in the tree. The rest:

- **`SpaceMMO.Patch.DrawnGroundIsTheBuiltMesh`** reads a point inside every triangle of a built
  patch, graded and even, back through the query: identical to within a millimetre.
- **`SpaceMMO.Patch.EvenGridIsTheOldGrid`** — an even patch is the old grid exactly, compared with a
  tolerance of zero, so every existing patch test still measures what it measured.
- **`SpaceMMO.Patch.GradedGridIsFineAtItsCentre`** — the walker's patch, from `PatchFor`, lands on its
  rims, is symmetric, never narrows outward, and pays for its centre at the rim.
- **The palette and slope tests pass unchanged**, now judged on the patch the game builds:
  `BodyPalettesSuitTheirTerrain`'s `MeasureBody` used an even 4° patch and uses `PatchFor` now. The
  steepest ground per world still reaches its authored rock threshold — Capital 0.186 against 0.19,
  Verdance 0.256 against 0.26, both close to the edge — and `HasSlopesToShade` still finds 30.9°.

**The running game says the same.** A `-nullrhi` run with the backend pointed at a dead port — so
nobody is signed in and nothing is written anywhere — dropped a character onto the compiled-in
starting world and logged it all the way down:

```
Terrain patch at (59.996, 0.000, 20.384) km: 32768 triangles across 8.9 degrees ...
  patch grading: centre spacing 0.250 of even, fine for 341 m; rebuilt in 33.4 ms ...
FEET: drawn ground 160.36 m below the feet now, ... feet 160.47 m above the height function, AIRBORNE.
...
FEET: drawn ground 0.04 m above the feet now, worst +0.04 m over 363 frame(s); feet 0.00 m above the height function, GROUNDED.
```

`feet 0.00 m above the height function` is contact placing the feet exactly on the function, which it
was always designed to (`ResolveContact` has no hover bias); so the 4 cm is the mesh and nothing else.

**The first headless run was signed in as Joe's character**, because the dev sign-in file is picked
up by any standalone run: it claimed character 10, resumed him flying on Ares and settled his ship
two metres onto the new ground. Whereabouts are written only when the controller is destroyed or the
game shuts down cleanly, and the run was stopped by force, so the positions on file are still the
ones Joe left. Worth knowing before the next headless run against the real API:
`-BackendUrl=http://localhost:9` signs nobody in.

**Client 248 tests, 0 failures** (`scripts/tests.bat`, `PASS`), after a source-engine build reporting
`Result: Succeeded`, on the tree as committed. No server code changed and the server suite was not
re-run.

### Confirmed by playtest, 30 September

Joe flew to Ares, skimmed the ground in the Shuttle, stepped out and walked. Log `2026.09.30-21.50` to
`21.51`, with no other game running this time.

**Every grounded second, the drawn ground was within 3 cm of his feet** — 26 `FEET:` lines at about 210
frames a second, the worst of each second between −0.03 and +0.03 m, and `feet 0.00 m above the height
function` throughout. Where the frame at the top of this task had 1.11 m. The two exceptions are not
the mesh: one second reads `0.94 m below the feet … AIRBORNE` with the feet 0.96 m above the function,
which is a jump; and the first second's worst of −2.31 m is the frame he was stepped out of the ship,
before his feet first met the ground.

**The rebuilds cost what they were predicted to, and were not remarked on.** 17.6 to 22.0 ms each on an
idle machine, 22 in the session. Seven of them came in five seconds while he skimmed the ground at 70
to 90 m/s: a ship that low has the walker's patch, so it is rebuilt every 76 m, which at that speed is
about once a second (0.4 to 1.4 s apart in the log). At 210 frames a second each one is a frame four
times the usual length. Nobody said
it was felt; if it is, the remedy is building the patch off the game thread, or relaxing the drift
rule for anything moving faster than a person runs.

### The far field, which is worse past 900 m

The patch pays for the fine centre at its rim, and beyond about 900 m it pays in visible terms (p95
of the gap, before → after):

| body | 150–400 m | 400–900 m | 900–1350 m |
|------|-----------|-----------|------------|
| Capital | 0.34 → 0.10 | 0.35 → 0.31 | 0.36 → 0.54 |
| Terra | 0.80 → 0.17 | 0.80 → 0.55 | 0.80 → 0.97 |
| Ares | 1.05 → 0.28 | 1.11 → 0.92 | 1.09 → 1.58 |
| Grimhold | 2.10 → 0.39 | 2.07 → 1.29 | 2.07 → 2.31 |

At a kilometre a metre subtends under a tenth of a degree, so ground is not the concern — a station
seen from that far off standing a metre and a half wrong at its base might be. Cube-sphere LOD (122)
is what fixes the far field; this does not claim to.

### What it changes that is visible

- **The ground is smoother up close.** Detail finer than 50 to 90 m, depending on the world, is gone
  from the function. It was never drawn, only aliased, so the mesh loses noise rather than shape —
  and the ground near the player is now drawn at a tenth of the size of the finest detail left.
- **Everything placed on the ground moved with it.** Stations and deposits are placed on the
  function, so they stayed on it: `node_ares_regolith` is 3.0 m lower than it was (118.2 m above the
  nominal radius on 13 September, 115.2 m now).
- **Rebuilds are more frequent on foot**, every 76 m walked rather than every 560 m. Each is logged
  with its cost.
- **The far rim is coarser**: 2.75× the old spacing at 1.4 km.

### Ruled out

- **Standing things on the drawn mesh instead.** The dedicated server has no mesh (task 88); the two
  machines would stand on different surfaces.
- **Nudging visuals onto the drawn ground.** Hides the gap while the camera, the body's tilt and the
  walking speed still follow bumps nobody can see.
- **Full cube-sphere LOD** (122) is still the long-term answer and would let the lost octaves back. It
  is a large build; this is the proportionate one.

### Also found, and not this task's

**A parked ship was "blocked" by a rock 42 m away**, 444 times in one headless minute, with the
reported normal swinging steadily from sideways to straight up — logged by
`ASpaceMMOShipPawn::ReportBlocking`, the ship at rest, the rock `node_ares_regolith_b`. Investigated as
task 166, which also corrects what this paragraph first said: the Shuttle is *not* a different mesh.

**The staged dedicated server is from 13 August** and does not have this. The height function is
shared C++, so a server not re-cooked would stand every player on the old nine-octave ground while
every client drew the new — this task again, in multiplayer. Re-cook before the next two-client run.
**Re-cooked 30 September**, and the first attempt failed on this task's own code: the server build
compiles the backend tests as one unity file, where `SpaceMMODrawnGroundTests.cpp`'s anonymous
`ReadAuthoredUniverse` collided with `SpaceMMOBodyPlacementTests.cpp`'s. The editor build compiled
the new file on its own and never saw it, so main was pushed with a server build that could not
compile. The helpers are in a named namespace now; `BUILD SUCCESSFUL`, `check-staged-server.ps1`
passes, client 248 still green. A second editor-only green is not evidence a server build works.

**The test runner deleted this playtest's log.** `scripts/tests.ps1` removed `SpaceMMO.log` before
every run so that it could never read a stale result — and a standalone playtest writes that same
file. The first probe run erased Joe's log a quarter of an hour after he wrote it, with no backup.
Everything this task quotes from it had already been read, which is luck rather than process. The
runner writes `Tests.log` now, and `docs/setup.md` says so.

### How it would fail

- **A `FEET:` line reading more than a few centimetres while walking.** The number is the drawn
  ground minus the feet, so its sign says sunk or floating; `feet … above the height function`
  separates a mesh fault from a contact fault.
- **No `FEET:` lines at all while on foot.** No patch under the character, or the cvar is off.
- **A hitch every ten seconds or so while walking.** Rebuilds; the `rebuilt in` figure on the patch
  lines says how long each took, and asynchronous building is the remedy.
- **Rocks or outposts sunk or floating by more than a boot sole within ~150 m.** Guarded by
  `SpaceMMO.Terrain.DrawnGroundMeetsTheFeet` on every authored world.
- **Distant hills shifting slightly every ten seconds or so of walking.** Each rebuild resamples the
  coarse rim, and rebuilds are seven times as frequent on foot. Small at that distance, but motion is
  what an eye catches.
- **A pop or a lumpy horizon when climbing out of the atmosphere.** The rim is coarser and the grading
  fades with altitude; the handover to the globe is where to look.

---

## 165 — On a dedicated server the character walked where the server faced, not where you did

**Done 30 September. Confirmed by playtest on the dedicated server the same evening** — Joe:
*"working as expected"*. Comparing the two logs second by second over 84 seconds of moving, the
client's and the server's move directions differed by 9.9 degrees on average, 64 of those seconds
within 15, where before the fix they were 40 to 170 apart. Single seconds still reach 162: the
client's velocity is the server's from a round trip ago, so a sharp reversal disagrees briefly. That
is lag, not drift, and it does not accumulate.

Found by Joe joining the re-cooked dedicated server: *"the character isn't moving as expected, the
animations are stuttery and the character doesn't move where it's supposed to move."* Nothing to do
with 164 — the feet were 2 cm from the drawn ground throughout — and almost certainly never seen
before: the last dedicated-server session was 13 August, before characters walked.

### What the two logs said, read side by side

The server's `DRAW:` lines for the walk had a speed of exactly 6.00 or 0.00 m/s and a move direction
in clean 45-degree steps — 0, −45, −90, −135 — which is WASD measured against the server's own idea of
the character's facing. The client's, in the same seconds, measured against *its* facing, read 81,
49, 88, −5, 69, 165: at 59.33 the server had −90 where the client had +83. Both sides were measuring
the same velocity against two different facings.

### The cause

`FWalkInput::Turn` is the mouse's movement in one frame. The client applied it every frame, about
two hundred a second; the server applied whichever frame's value had arrived last, thirty times a
second, and cleared it between messages. A mouse reports at its own rate — a 125 Hz mouse lands in
some 200 Hz frames and not others — so the per-frame axis is a burst or a zero, and sampling one frame
in seven of that is a random walk. Nothing ever corrected it: `ReconcileWithServer` takes the
server's position and velocity, never its facing. So the two copies faced further apart the longer
anyone played, the server walked the character along its own facing, and every update dragged the
client towards it. That is both symptoms: the stutter, and going somewhere other than where it was
pointed.

**The ship had exactly the same shape**: mouse torque per frame, sampled by the server, attitude
never reconciled. Not reported, because nobody has flown on the dedicated server since August; fixed
the same day as its sibling.

### What was done

- **The client's facing travels with its input, and the server adopts it** —
  `FWalkInput::Facing`, `FCharacterWalkModel::ForServer` / `AdoptClientFacing`, and for the ship
  `FShipFlightInput::Rotation` and `AngularVelocity` with `FShipFlightModel::ForServer` /
  `AdoptClientAttitude`. The turn is no longer re-simulated anywhere. This is what Unreal's own
  character movement does with the control rotation, and it costs the server nothing it relied on:
  position is still the server's and still reconciled.
- **The client takes the server's facing once, first**, so one the server chose — stepping out of a
  ship towards its nose — is where the client starts turning from. Until then it sends none.
- **The server holds a remote player's input until the next message** instead of clearing it every
  tick. Clearing is for the local key-handler path, which only reports a held key; on the server it
  made the character stand still on any tick no message landed in.

### Verified, and how

Headless. `SpaceMMO.Walk.ServerFacesWhereTheClientFaces` and
`SpaceMMO.Flight.ServerPointsWhereThePilotPoints` run the real arrangement: a client stepping the
model two hundred times a second with a 125 Hz mouse, a server stepping it thirty times a second on
whatever arrived last, for a minute.

| | turn re-simulated (before) | facing sent (after) |
|---|---|---|
| character | 146° and 15 m apart | 0.00° and 0.11 m |
| ship | 180° apart | 0.9° |

The before column is asserted too, as a control, so the test cannot pass against an arrangement that
never diverged. **The first version of this test used a smooth mouse signal and its control failed —
0.8° apart** — because sampling a smooth signal is unbiased and averages out. That is worth keeping:
the fault needs the burst-or-zero shape real mouse input has, and a test with idealised input would
have called the old code correct.

**Each test fails with its adoption switched off**: the character 173° and 361 m from where the
client put it, the ship 19° off. Client 250 tests, 0 failures, after a source-engine build reporting `Result: Succeeded`; the dedicated
server re-cooked with this in it (`BUILD SUCCESSFUL`, `check-staged-server.ps1` passes).

### How it would fail

- **Stutter or drift while walking on the dedicated server.** Compare `DRAW:` lines in `ClientA.log`
  and the server's `SpaceMMO.log` for the same second: the move directions should now agree.
- **A character facing somewhere odd on joining or stepping out.** The client takes the server's
  facing on its first update; if that is wrong, so is the starting direction.
- **A ship that will not hold its heading when flown on the server** — the attitude half.
- **Anything that turns a character or ship server-side after the first update is now overridden by
  the client's facing.** Nothing does today; a future knockback or a forced turn would need to tell
  the client rather than set it on the server.

---

## 166 — A parked ship reported touching a rock 42 m away, and only without a renderer

**Closed 30 September as not reproducing in play, and instrumented** — the line below is what makes
it a grep rather than an investigation if it ever does.

Seen in the 164 headless run: the Shuttle, resumed flying on Ares and touched down, logged `Ship
blocked by SpaceMMODepositActor_1` 444 times in a minute, the rock 42 m away by both system positions,
the reported normal swinging steadily from sideways to straight up.

### Ruled out, and how

- **A different, unmeasured hull mesh** — what 164 first guessed. Every hull draws
  `/Game/Ships/StarterShip` (`DefaultGame.ini`); "Shuttle" is only the item's name, and that mesh's
  collision is the one 139 fixed and `SpaceMMO.Ship.HullCanBeBumpedInto` still checks.
- **The ship's collision being large.** The blocking sweep does not use the mesh at all: it is a
  sphere of `HullRadiusKilometres`, two metres. It cannot reach a rock 42 m off unless one of the two
  is drawn somewhere other than its system position says.
- **A deposit stranded by a render-origin change.** A deposit re-places itself whenever the origin's
  revision moves, and `SetRenderOrigin` bumps the revision on every change; the run logged no
  rebase at all.

### The observation that put it out of reach of play

Joe's rendered session the same evening went through the same path — his character resumed flying
on Ares — and then touched down eight times, including skimming the ground at 70 to 90 m/s near the
same rocks. **It logged no `Ship blocked by` line at all.** The 444 came from the one run with no
renderer.

So it is something about a headless world, or about that run's exact start, and not something a
player meets today. Reproducing it means signing a headless run in as Joe's character, which a
remembered session for another account now gets in the way of; not worth it while play never shows
it.

### What was done

`ReportBlocking` now prints, with every `Ship blocked by` line, where the ship and what it touched
actually are in render space, the touched thing's bounds, and the distance from the ship to them. If
a ship ever reports a contact in play, that line says at once which of the two is misplaced. Client
250 tests, 0 failures.

**And a headless run against the real API is not anonymous just because the login file is
missing**: one restored a remembered session for account 8 instead. It found no characters and
played as nobody, but the memory that says to point the backend at a dead port is the only reliable
way.

---

## 167 — Borlash, rebuilt round from the concept art

**Done 2 October; confirmed in Joe's playtest the same day.** Belongs to **M7 — a world worth being in**. Supersedes 154's
square blockout. Joe asked, 2 October, for "Borlash city as close to the design bible, any other design
docs/details, and the following images" — the CapitalGrandDistrict map and isometric sheet and the
Capital's visual board — and for it to be built through the Blender MCP.

`tools/greybox/a07_borlash_city.py` is rewritten in place; 154's version is commit 509b9c1. It runs
headless or inside a live Blender (the MCP session execs it), writes `BorlashCity.blend` and seven
renders to `D:/Documents/SpaceMMOAssets/Blender/Stations/BorlashCity/` (154's files moved to
`superseded_task154/` there), and `Borlash.fbx` with `Borlash_manifest.json` to
`client/RawContent/Stations/A07_BorlashCity/`. 154's five district FBXs are deleted: one city, one
anchor (see 168).

**Which source won, and where.** Joe's own sketch and the concept art agree on a round wall; the plan
set had squared it, and 154 kept the square. Round now. The plan set still sets every dimension it
states — 400 m wall to wall, 584 m across the docks, 16 m avenues, 12 m ring road, 12 m walls — and
the twelve footprints of its station schedule, which the build asserts. The concept sets the look: a
city in water reached by bridges, blue glass domes with brass ribs, gothic HQ spires, warm stone.
Every deviation is listed in the manifest; the large ones:

- **The city is an island in a square lagoon**, on a platform with a skirt, reached by four gate
  bridges and four causeways from the corner docks; a perimeter road joins the docks and drops to the
  countryside by a ramp at each axis. The concept's sea, at city scale. The Capital has no ocean.
- **The HQ spire reaches 62 m** against the plan's 45; the concept's spires own the skyline, and the
  plan's own visibility arithmetic (261 m + 200 √H) only improves with height.
- **The town square is round, ringed by a canal**, and the Centre Administration moved 18 m north to
  fit round it. Eight other buildings moved inward where the round wall cuts a corner the square one
  did not; each move is written on its schedule row.
- **Every building has a walk-in ground-floor hall** with the plan set's kit of parts — six market
  terminals, four industry bays per hall, bank racking and counters, quest stand, career counters,
  bar. A-07 drew no interiors. Upper floors are closed.

**Measured on the built mesh, and the build refuses otherwise:** the twelve footprints against the
A-07 table; the wall centreline at 200.00 m and the docks at 584.00 m read off the vertices; counts of
docks, gates, terminals and bays; the HQ at least 45 m. **No coincident faces across two materials**
— 2,094 on the first run, nearly all internal faces whose probe sat exactly on the boundary between
two sectors; the check now probes just outside each patch at several points, and also tests exact
coplanarity, because rounding a normal grouped radial planes 8 cm apart. The real ones were door
frames in the plane of the wall's cut end, a plinth in the jamb's plane, railing caps flush with their
bodies, and a ring-road strip at the avenue's height.

**Walkability is proven on the generated collision, not the drawing.** A 0.5 m grid rasterised from
the 1,600 hulls, obstacles grown by 0.6 m plus half a cell's diagonal, reaches all 121 named targets —
every door inside and out, every counter, gate, dock pad and ramp foot, the whole ring road — and none
of 16 negative controls. Those include the lagoon and the canal, which is what proves the railings
seal the water: 1.1 m, above the character's 0.90 m jump. Getting there needed every railing run to
end inside what it meets — bridge railings start inside the gate towers — because the first layout
left three slots into the lagoon at junctions. FBX round trip: 23 meshes and their hulls back, bounds
within 0.05 mm.

**Not verified by anything automated:** how it looks in Unreal, and whether 400 m of city on a 20 km
world feels right on foot. Dock to square is about 510–560 m by the grid, 85–95 s at walking speed —
the plan set's own estimate, and the number most likely to be wrong in play.

**Density, decided by Joe on 2 October: "scenery we can't enter for now".** The concept is denser than
twelve buildings in 400 m, so the districts are now filled with 41 closed buildings -- solid blocks with
plinths, cornices, lit windows, and slate hip roofs, small glass domes, corner spires or roof lanterns
in turn. Each is one collision hull and has no door. They take what the schedule, parks, avenues,
forecourts and posterns leave, placed by a fixed scan so a rebuild is the same city: five metres from
any building or forecourt, three from a park, six and a half from an avenue's edge (its lamps and trees
stand in the first five), nine either side of a postern's line, eight from the canal. The route check
still reaches all 121 targets through them. Lamps and trees now keep clear of them as of every other
building. Listed in the manifest under `scenery`.

**The canal's water was under the ground, and the build now refuses that.** One water sheet at 0.70 m
under the paving served the lagoon and the canal alike. The levelled ground is a sphere: 200 m out it
has fallen a metre below the city's plane, so the lagoon was fine, but at the canal, 36 m out, it is
3 cm below it -- 36 cm above the canal's water, which the terrain therefore covered. Nobody had looked
into the canal in the game; found while reading the heights for 175. The canal has its own surface now,
0.20 m under the paving and 13 cm clear of the ground, and `check_water_over_ground` stops the build
if any visible water is within 5 cm of the ground under its nearest edge.
`SpaceMMO.Terrain.CityWaterStandsAboveTheGround` checks the same against the game's own terrain.

## 168 — Borlash stands on the Capital

**Done 2 October; confirmed in Joe's playtest the same day.** Belongs to **M7**.

1. **A pad in the height field.** The city is flat and the Capital is not: within 420 m of the site
   the ground runs 145 to 171 m (measured with an exact Python port of `FPlanetTerrain`, checked
   against the logged station position). Now a flat cap with a smoothstep blend ring, inside
   `FPlanetTerrain::ElevationKilometres` itself (`FPlanetTerrainPad`), so the mesh, the ship, the
   character and a dedicated server all ask the same function -- not a mesh, and not a second answer
   about where the ground is. Authored on the station as `pad` in `origin.json` (flat 0.42 km, blend
   0.15 km, at 0.172 km -- just above the highest natural ground under it, 171.2 m), validated
   (`ValidateStationPad`: on a body, positive, within the body's relief), stored in three nullable
   columns (migration `StationGroundPad`), served with its body as `terrainPads` on `/world/bodies`,
   and applied by the paint pass. This is R5 of the plan set and the first customer for ADR-0011's
   override machinery, which task 97 predicted. The platform's skirt is 6.5 m deep because the
   levelled sphere falls 4.0 m below the city's plane at its farthest corner.
2. **The FBX into Unreal from code**, as task 110 built its menus: the commandlet
   `SpaceMMOAuthoring.SpaceMMOImportSettlements` (run line in its header) makes
   `/Game/Stations/Shared/M_Settlement_Base`, one instance per manifest material, the 23 meshes with
   their UCX hulls, and `BP_Station_Borlash` with 4 berth and 37 service-point components read from
   the manifest. Regenerable, like the Blender side.
3. **`station_capital_hub` drawn as Borlash** -- `BlueprintsByKey` in `DefaultGame.ini` -- keeping its
   key (plan set R11: quest 7 docks there), and renamed Borlash in content.

**Two import faults, both found by the importer's own checks rather than by looking:**

- **The legacy FBX importer names multi-mesh files `<file>_<mesh>`**, so every manifest lookup missed
  until the names were mapped back (`ManifestName`).
- **Then the whole city arrived at a hundredth of its size**, every hull present. The FBX holds metres
  and says so (`UnitScaleFactor` 100); `FbxMainImport.cpp:1573` converts only when
  `bConvertSceneUnit` is set, and it defaults off. Every bounds check was off by 99% -- a dock's far
  edge at 2.92 m instead of 292. The greybox skill's Unreal notes claimed `FBX_SCALE_UNITS` alone was
  enough; they now say otherwise.

**Verified, and how:**

- Importer: 23 of 23 meshes, every hull count equal to the manifest, render bounds within 0.00 cm,
  and -- added after the scale fault, because hulls import by a different path from triangles and
  the render bounds say nothing about them -- every hull set spanning its mesh at full size (a dock
  64 m across, the wall 417 m). `Result: OK`.
- `SpaceMMO.Terrain.PadIsLevelInside`, `PadLeavesTheLandAlone`, `PadBlendsWithoutACliff`,
  `PadSizeIsAlongTheSurface`; `SpaceMMO.Terrain.AuthoredPadsFitTheirCities` (reads `origin.json` and
  the manifest: flat far enough for the city, above the highest ground under it, blend no steeper
  than 25 degrees); `PadsArriveFromTheWire` (a captured `/world/bodies` payload). Server side: four
  validator tests, one loader test, one endpoint test, each made to fail against its bug first.
- Seeded and read back from Postgres: `station_capital_hub | Borlash | 0.42 | 0.15 | 0.172`.

**Not verified by anything automated:** how it looks; whether the blend ring reads as land or as a
plinth; whether anything natural pokes through the paving between the 24 sampled bearings.

## 169 — Ships dock only at Borlash's four docks

**Done 2 October; confirmed in Joe's second playtest the same day** -- readout, pad sentence and all.
Joe, 2 October: "The docking stations in the corners of
the city are the locations where you can dock your ship. You should not be able to fly or disembark
your ship directly above or inside the confines of the city, only outside and at the docking
stations."

**Decided by Joe the same day: Borlash is one station.** One hangar, one book, one industry queue; the
four docks are its only berths. Seventeen stations, as the plan set's schedule had it, would have put
a ship's cargo in a different hangar from the refinery, a few walks away at 6 m³ a trip.

- **Berths come from the building**, as `USpaceMMOBerthComponent`s the importer places from the
  manifest: where a ship may dock is local geometry, like a door, and the Blueprint still never knows
  where it is. The station reads them off the built components, so a berth is where it is drawn.
- **A ship docks only on a pad** (`FSpaceMMOAirspace::IsAtBerth`: within the pad plus its 8 m rim, up
  to 60 m above it). Elsewhere within range, G answers with the approved sentence below.
- **Docking sets the pilot down beside that pad**, inboard, on the dock's floor, and **a summoned ship
  comes to the pad nearest whoever summoned it** -- never into the city. The on-foot docking range is
  now 0.42 km, the whole platform: a pilot set down 368 m out must still be docked on arrival.
- **The no-fly zone is a cylinder over the city**, 215 m (the wall and its towers reach 210), **3 km
  high, Joe's choice** of three offered on 2 October. Resolved like ground contact, as a pure function
  of position (`FSpaceMMOAirspace::ResolveNoFly`), so a dedicated server agrees: out the way it came
  in, only the inward part of the velocity removed, so a ship skimming the edge slides round it.
- **Stepping out is refused anywhere on the platform, docks included** -- see the open question.
- **Wording approved by Joe, 2 October** -- the full-sentence option of three. Shown as the orange
  on-screen notice the ship already uses:

  | When | Message |
  |---|---|
  | Flying into the city's airspace | "Borlash's airspace is closed. Dock at one of its four corner docking stations." |
  | Pressing G anywhere but a dock | "Ships dock at Borlash's four corner docking stations, not over the city." |
  | Stepping out over the city | "You can't step out here. Land at a docking station and press G to dock." |

**Stepping out at a dock: still refused, now said properly.** Joe's words allow disembarking "at the
docking stations"; the build reads that as docking, because a ship left on a pad would hold one of
only four berths, and the ground rule only knows terrain (a ship on a pad rests 0.3 m above it). On a
pad the refusal used to tell a pilot to "land at a docking station" while they were on one. Joe
approved a sentence for the pad on 2 October, and it is what a pilot on a pad now sees:

  "Ships can't be left on a landing pad. Press G to dock."

The airspace zone carries its pads (`FSpaceMMOAirspaceZone::Berths`), so `StepOutRefusal` picks the
sentence. The manifest's `no_disembark` has no exception at the docks either.

**The flight readout said READY over the city; now it measures to the nearest pad.** It said READY
anywhere within the station's 420 m docking range, the square included, where G then refused -- the
sibling `FindStationInRange`'s comment had warned about. Joe chose option A on 2 October: within 10 km
of a settlement a ship's line names its nearest landing pad, "Borlash NE dock  140 m  ·  dock at 20 m",
and says READY only within the pad and its rim, which is exactly how far `IsAtBerth` reaches across.
Far off it still names the city and its world. On foot nothing changed: the city's range is the
station's. The berths carry `ShortName` ("NE dock") from the manifest's `short_name`.
`SpaceMMO.Settlement.BorlashStandsAsBuilt` samples 6,936 points round the four pads (17 by 17 across, six heights up to 80 m), builds the line
exactly as the readout does, and checks that wherever it says READY, docking would succeed.

**Ruled out:** resolving a ship to exactly the cylinder's edge. The trip back through the city's frame
lands it a nanometre inside as often as outside, so a ship hovering at the edge would have been told
the airspace was closed every few seconds without moving. It is put a millimetre past the edge, with
the skin ground contact uses (`SpaceMMO::Surfaces::SeparationCentimetres`). Found by the first run of
the airspace tests, not in play.

**Verified, and how:**

- `SpaceMMO.Airspace.*`, six tests on a deliberately tilted zone (Borlash's own up is within two
  degrees of world Z, where a dropped rotation would pass): the cylinder, coming out the way it went
  in, the platform square, berths, where a pilot is set down, and the approved wording verbatim.
  Each rule broken on purpose and the suite watched going red: the top/side choice, the velocity
  filter, the step-out rule, the berth's height check, the pilot's side of the pad.
- `SpaceMMO.Settlement.BorlashStandsAsBuilt` spawns the Capital's station in a game world from a
  captured `/world/stations` and `/world/bodies` payload, the way the deposit subsystem spawns
  stations, and checks against the manifest: it wears `BP_Station_Borlash`; every hulled mesh blocks
  the pawn channel; the airspace it declares matches the manifest; every pad is where the build
  script put it, read in the airspace's own frame (Unreal's -Y is Blender's north); and at each dock a
  ship can fly to the pad, is at a berth there, may not step out, sets its pilot down inboard of that
  pad within docking range, and is summoned onto it -- while the square is closed and not a berth.
  Broken on purpose twice: an unrotated airspace moves all four pads, and a reversed "outward" sets
  pilots down off the corners.
- Client suite 274 tests, server suites 468 + 203 + 97, all passing on 2 October.
- The dedicated server, re-cooked the same day and run against a scratch API, says what the client
  test says: the Capital shaped with one levelled pad, `station_capital_hub` drawn as
  `BP_Station_Borlash_C`, the airspace declared, and four berths at the same four positions, 382 m
  out. Docking and the airspace are decided there, so a server that had not cooked the Blueprint
  would have let ships dock anywhere within 420 m and fought the client over the no-fly zone.

**Not verified by anything automated:** flying it -- the feel of the wall of air, whether the notice is
noticed, landing on a 24 m pad, and a client and the server agreeing frame by frame at the edge.

## 170 — Each Borlash building opens its own service

**Pending, blocked on Joe approving the interface first** (169 was built 2 October). The manifest
lists 37 service points, each with a building, a service, a place to stand and a facing, and since 168
each is a `USpaceMMOServicePointComponent` on `BP_Station_Borlash`, so the client can already find
them. The market terminals, industry bays, bank counters and quest stand map to services that run
today. What does not exist is the client deciding that the Market Hall's terminal opens the market
and only the market: until then Borlash's services behave as any station's do, open to anyone docked
there, and on foot the whole platform is within its 0.42 km docking range. Show Joe the panels and
prompts before building any of them.

## 171 — The buildings whose services do not exist yet

**Pending; needs design, not code.** Joe expects these to be built. Each is in the manifest as a
service point marked unavailable, with the reason:

| Building | What the art or the plan set says | State |
|---|---|---|
| Bank / Finance (×2) | "currency exchange, loans, investments" (concept); storage only (plan set R10) | Storage runs; finance is undesigned |
| Hotel | "accommodations for travellers" | Nothing |
| Apartments | player housing "when it means something" | Nothing; `construction` skill names it |
| Pub | social hall | Nothing, by definition of `Social` |
| Capital HQ | faction supply counter | Retired 6 Sept (task 148) |
| Crafting / Refining career buildings | career givers | Career chains are M8 and undesigned |
| Centre Administration | registry and insurance | ADR-0006 payouts are M6 |

None of these has a milestone except careers (M8) and the registry (M6). That has to be settled, per
CLAUDE.md, before any of them is scheduled.

## 172 — A capital city on every home world

**Pending, blocked on a name and concept art for each world.** It was blocked on Joe's playtest of 167
to 169, which make Borlash the template; all three were confirmed in play on 2 October, and that line
was not updated until 16 October. Belongs to
**M7** (settlements). Joe, 2 October: "I'd like to populate each world with their capital city. Let's
start with the Capital planet and the city/settlement called Borlash."

The four race worlds of `design-bible.md` -- Terra, Ares, Verdance, Grimhold -- each have one station
today, an outpost. Each wants, in order: a name and concept art from Joe (Borlash had a plan set and
two boards; nothing comparable exists for the others yet); a build script beside
`a07_borlash_city.py`; a `pad` on its station in `origin.json`; a row in the importer's
`Settlements[]`; and a `BlueprintsByKey` line. The outpost's station key stays, as
`station_capital_hub` did, so quests and characters docked there keep working.

What carries over without work: the height-field pad, berths and service points read from a
manifest, the airspace, docking only on pads, and `SpaceMMO.Terrain.AuthoredPadsFitTheirCities` --
which already fails for a second levelled station until it is given its own manifest to measure.
What does not, noticed while building the first:

- The importer strips `SM_Borlash_` from component names by literal (`BuildBlueprint`); a second city
  would keep its prefix. Should be `SM_<name>_`.
- `SpaceMMO.Settlement.BorlashStandsAsBuilt` is Borlash's alone; each city wants the same test against
  its own captured payload and manifest.
- The step-out and READY questions in 169 were settled on 2 October, and both answers carry over.

## 173 — The game's panels in the menus' style

**First round built and validated by Joe in play, 3 October: the inventory, the skills screen and the
station overlay with all five tabs ("Validated and everything looks great"). The three differences from
the mock below stand as built. Second round built 3 October (below) and, after the playtest fixes
recorded with it, validated by Joe in play the same day ("Working great now").** Belongs to **M5**.
Joe, 2 October: "update the inventory, skills, and other panels to match the same styling of our menus
that were recently added."

The style is task 110's, which Joe picked from four renders: one rounded sans-serif, white and muted
grey; panels of dark translucent glass with a hairline border and corner brackets; selection as a
white-to-ice-blue outline with a soft glow; buttons with one corner clipped, back bottom-left and the
primary action bottom-right; red for errors only, and world colours only as content. The renders
themselves were deleted on 1 October, so that text is all that is left of them.

**Approved by Joe on 2 October**, from an HTML mock over a frame of the game (`docs/wip/173-panels/`,
git-ignored):
- Backdrop "clear everything": no panel blurs; each keeps the world visible behind a light dim.
- Tighter rows.
- The market's columns read **Selling at · Buying at · For sale**.
- Build the three panels, then mock the rest as a second round before building it.

**What was built.**
- `SpaceMMOCore/Public/SpaceMMOStyle.h`: the style as code -- colours, brushes, row looks, button styles
  and a text role for everything a panel says (title, group, column, body, figure, note, prompt, key).
  `USpaceMMOBuildMenusCommandlet` now takes its constants from it, so the menus and the panels cannot
  drift apart.
- `USpaceMMOStylePanelsCommandlet` (`-run=SpaceMMOAuthoring.SpaceMMOStylePanels`) restyles the ten
  Blueprints **in place**:
  - The panels are Joe's: hand-made, with the move and order prompts living in their graphs. So unlike
    110's menus they are restyled rather than regenerated.
  - It changes fonts, colours, the glass and brackets, buttons, fields, column widths, the station's tab
    strip (now `1 Market` … `5 Ships`, key and word), the skill row's layout and a `WorldDim` image.
  - It removes only the colour bindings, with their functions. Every graph with logic is left as it was,
    checked by node count in a dump before and after.
  - It refuses to save a Blueprint that lost a bound part, does not compile, or lacks a part the look
    needs. It is safe to run again.
  - It edits Joe's Blueprints without `-Force`. That is the point of it, and why it checks rather than
    overwrites.
- `USpaceMMOPanelRow`, the base class of every row. Each row now chooses its own look from flags it
  already had (selected, heading, drop target, untrained, not traded, hovered). A Blueprint binding can
  choose a tint but not an outline or the absence of a box, and the approved selection is an ice outline.
- `USpaceMMODumpWidgetsCommandlet` (`-run=SpaceMMOAuthoring.SpaceMMODumpWidgets`, read only) prints
  every Widget Blueprint's tree, bindings and graph nodes to `Saved/Logs/DumpWidgets.log`. It is how the
  Blueprints were read before anything was changed, and how to check them after.
- `SpaceMMOLookPanels <Inventory|Station|Skills|Pair> [tab] [prompt] [shot]`, a dev-build console
  command. It opens the panels over sample data, with no server needed. With `shot` it captures
  `Saved/Screenshots/WindowsEditor/LookPanels_*.png` and quits. Run it rendered, with
  `-BackendUrl=http://localhost:9 -unattended`, so it neither signs in as Joe nor waits on a crash dialog.

**Learned, each at a cost.**
- **A row's slot cannot be styled in `NativeConstruct`.** The row is constructed while the list is still
  building the slot it goes in, and setting that slot's padding asserts in Slate ("Slot Attributes has to
  be registered after the FSlot is constructed"). The first rendered look ended there, with a crash dialog
  on Joe's desktop for a minute. Rows restyle on their first tick instead.
- **An exec function silently drops words past its last parameter.** `Pair Market prompt shot` ran without
  its `shot` and waited for a capture that never came, which looked like a hang. Now one parameter per
  word, and the log line says whether a shot was asked for.
- **Columns left to fill run into each other.** "4" and "20.00 cr" read as "420.00 cr". Figures are now
  fixed-width and right-aligned, and the my-orders heading is laid out the way its rows are. The
  heading's last column keeps clear of the rows' Cancel Order button by a width measured off a
  1920×1080 capture (`CancelButtonWidth`); a different label needs measuring again.
- **A 0.94 fill shows bright text through it.** The prompts are now at 0.98.

**Differences from the mock, for Joe to rule on:**
- The prompts keep their words, "[enter] Confirm" and "[esc] Cancel", where the mock had Back and Move.
- The paired panels keep the code's sides: the station on the left, the inventory on the right. The mock
  showed the reverse.
- (Superseded by round two, which made them rows.) The Industry and Quests tabs are restyled text, still drawn as "-- Industry --" lines. Turning them into
  rows like the market's is new interface, so it belongs in the second round's mock.

**Verified, and how:**
- `SpaceMMO.Panels.RowsStyleThemselves` and `SpaceMMO.Panels.CarryTheirLook` read the saved Blueprints.
  The first checks every row is a `USpaceMMOPanelRow`, has its `RowFrame` and binds no colour. The second
  checks the panels have their `WorldDim` and the overlay its five tab frames, with no colour bindings.
  - Both were run against an unrestyled row (`WBP_TransientMessageRow`) and went red for both reasons.
- The client suite has 281 tests, all passing on 3 October.
- Rendered captures were checked view by view: the paired market with and without the order prompt, my
  orders, ships, industry, quests, skills, and the inventory alone and with its move prompt.

**Not verified by anything automated:**
- Hover and drop-target looks: a capture cannot hover.
- Sell-drop from the inventory onto the market.
- The panels at resolutions other than 1920×1080.
- Anything with a real server's data. The sample data stands in for it.
- The dedicated server has not been re-cooked: nothing it runs changed, but per CLAUDE.md, re-cook it
  before a multiplayer test anyway.

**How it would fail:**
- A row stays the old flat grey, or its selection is a tint rather than an outline: the Blueprint was not
  restyled, or a colour binding came back.
- Figures run together.
- A tab's list spills past the panel's bottom edge.
- The game stops on opening the station with the Slate slot assertion above.

**Second round.** Mocked 3 October (`docs/wip/173-panels/round2-mock.html`, git-ignored). It shows the
flight and on-foot readouts as one small glass card each, messages as glass strips with an ice or red
edge, the deposit prompt with a keycap, sign-in in the menus' look, and Industry and Quests as rows.
Joe's answers, 3 October:
- Dock results, notices and airspace warnings go **into the message stack** above the player. Today
  they are engine debug text, top left.
- The flight readout's debug line goes **behind a debug toggle**, off the card.
- Deposit-prompt blockers turn **red**, per the style. Today they are amber.
- Joe's change: **Industry and Quests are worked with the mouse, not keys.** Click a recipe to select
  it, then Start; a ready job has Claim; a finished quest has Hand in, an offered one Accept.
- **The R, X, Z and J keys are removed**, not kept as shortcuts. The consequence is accepted: claiming a
  job and handing in a quest now happen only while docked, because the panel opens only there. Today Z
  and J work anywhere.
- **Start gets a count stepper** (− n +), capped by the inputs held at this station. The inputs line and
  the total time follow the count. The server already takes `Runs` (`POST /industry/jobs`, and
  `IndustryServiceTests.StartingAJob_ScalesInputsAndDurationWithRuns`); the client has always sent 1.
- **Round two approved to build, 3 October**, with the stepper mocked as a separate step.

**What round two built.**
- **Industry and Quests as rows, worked with the mouse.**
  - `FSpaceMMOStationWork` (`SpaceMMOStationWork.h`) builds the rows, purely and testably, and the new
    `WBP_RecipeRow`, `WBP_JobRow` and `WBP_QuestRow` are generated by `SpaceMMOBuildMenus`.
  - The Start bar (note, − count +, Start) is added to Joe's overlay by `SpaceMMOStylePanels`, which also
    sets the overlay's three new row classes.
  - The controller's `SelectRecipe`, `StepRuns`, `StartSelectedJob`, `ClaimJob`, `HandInQuest` and
    `AcceptQuest` replace the four keys. Their mappings are gone from `DefaultInput.ini`, and
    `docs/setup.md`'s key table was rewritten from the real bindings (it also still listed `H` `N` `B`,
    long gone).
  - The old line builders `BuildIndustryPanel` and `BuildQuestPanel` are deleted, along with
    `AcceptRefusal` and the test helper only they used. A button names its quest, so "why the J key did
    nothing" no longer has a question to answer.
- **What was wrong underneath, found by the stepper.** The panel counted an input as held wherever it
  was -- carried, in the ship, at other stations. A job takes its inputs from the hangar where it starts,
  so the panel showed numbers the server would refuse. "Held" is now this station's hangar only
  (`SpaceMMO.Industry.HeldMeansThisHangar`, red against the old count: 1530 where 30 were there).
- **Quantities, still never verdicts.** Start stays pressable when short -- the bar says what it is short
  of, in red, and the server answers -- because the skill, tool, material and fee gates are the
  server's. The mock's legend said Start would grey out; it does not, for that reason. Level and tool
  are not checked client-side at all.
- **Offers say what they ask and pay.** `/quests/available` now carries the first step's description
  and the reward, and `/quests/journal` the reward. Both are additive fields: an older client ignores
  them and an older server leaves them empty. `QuestEndpointTests` pins the JSON names the client reads
  (red with the description dropped).
- **Notices into the message stack.** Dock results, airspace and step-out refusals, and industry and
  quest answers now show as strips above the player, ice-edged for success and red otherwise. The ship
  reaches the controller through `ISpaceMMONoticeSink` (`SpaceMMOCore`), since Core cannot see the
  Backend. The debug text survives only as a fallback when there is no sink. Older strips fade to 55%.
- **Readouts as glass cards**, top right:
  - Column-capital labels, right-aligned figures, the proximity as a chip, and the station line under a
    rule. The rule and the line hide together when there is no station.
  - The debug and system-position lines show only with the ship's flight debug on.
  - On foot, credits are a labelled line that hides with the balance.
- **Deposit prompt.** It is a glass card inside `PromptRoot`, because that root's visibility is bound and
  a card outside it would stay on screen empty. Blockers are red, the key is a keycap, and the gather
  line dims when the deposit cannot be gathered. It still floats above the deposit, as before; the
  mock drew it under the crosshair.
- **Sign-in.** Joe's backdrop art stays, under a light dim. The form is a glass panel: spaced-capital
  title, labels above the fields, Remember me on the left and Sign in (primary) on the right, the refusal
  in red. Its graph is untouched (14 nodes before and after); the checkbox keeps the engine's look.

**Joe's playtest of round two, 3 October, and what it changed.**
- **Composite Frame's four inputs ran out of the row, and the shortfall note out of the panel's left
  edge.** The inputs line is a wrap box now. The note wraps within its share of the bar, and names the
  inputs only when one or two are short; with more it counts them ("short of 4 inputs in this
  hangar"), since the row above names each in red.
  - The recipe row was rebuilt with `SpaceMMOBuildMenus -Rebuild=WBP_RecipeRow`, a new option that
    rebuilds only the named assets; `-Force` would have rebuilt Joe's menus too.
- **The email and password text was black on the glass.** `SEditableTextBox` gives its foreground colour
  to its border and takes the typed text's colour from the text style, which was still the engine's
  default. The field helper sets both now. That one helper styles every text box, so the market search
  and the order prompt's price and amount boxes are fixed by the same change.
- Captured with `SpaceMMOLookPanels Station Industry short shot` (the sample recipe with four inputs held
  nowhere) and `SignIn shot` (sample text in both boxes; nothing is sent).

**Learned, each at a cost.**
- **A widget taken out of its parent is still the tree's.** The restyler removed the sign-in screen's
  emptied boxes; the compiler found them again, logged "added but did not get a GUID" errors, called the
  Blueprint good -- and the restyler saved it with "Result: OK". `FEdit::Remove` now moves a removed
  widget into the transient package as the designer does. The restyler also counts every error logged
  while a Blueprint is edited and compiled, and refuses to save on any; that guard is what caught the
  second attempt.
- **Renaming a widget from a commandlet needs an open editor.** The flight readout hides its station line
  through `StationText`'s parent instead.

**Verified, and how:**
- Client suite 282, all passing on 3 October.
- Server suites 98 (Api) + 203 (Data) + 468 (Domain), all passing.
- Mutations: the hangar-only count, the quest description on the wire, and the panel-look test
  against an unrestyled row each went red, and were restored.
- Graph node counts are unchanged in every restyled Blueprint, except the deleted colour-binding
  functions.
- Rendered captures (`SpaceMMOLookPanels Flight|SignIn|Station Industry|Station Quests|Inventory shot`):
  - Messages in both tones.
  - The flight card with a station line.
  - The on-foot card with none, closing up.
  - The new tabs.
  - The sign-in over Joe's art.

**Not verified by anything automated:**
- Clicking: selecting a recipe, the stepper's limits, Start, Claim, Hand in, Accept, all against a
  real server.
- The deposit prompt on screen. It only appears beside a deposit, so the look command cannot show it.
- A real dock's message: the docking component finds the controller after the ship may be gone.
- The airspace refusal arriving as a strip while flying.
- Typing into the restyled sign-in fields.

**How it would fail:**
- A tab is empty with a log line about row classes: SpaceMMOStylePanels did not run after
  SpaceMMOBuildMenus.
- Start makes one when the label says six: the bar's clamp and the controller disagree.
- A dock or airspace message appears top left in orange: the notice found no sink.
- The sign-in button does nothing: its click lost its graph, which the node counts say it did not.

## 174 — The four races, drawn for 3D modelling

**In progress: the 32 final views were made, checked and copied to Joe's asset folder on 3 October, and
wait on his Tripo pass.** Joe picked Humanoid A, Martian B, Space Elf A and Space Orc A, and put all
eight in a plain skin-tight space suit instead of their clothes. Belongs to **M7**. Joe, 3 October:
*"Can you have Higgsfield help me generate character models that I can later upload to a tool like
Tripo to generate the 3d model (myself manually) for all 4 races in my game? … Each race should have a
male model and a female model. They should be wearing plain clothes that fit the space theme. No armor.
Plain backgrounds"* — and *"I would like to be able to choose between a few examples for each race
before generating the final sheets/models."*

Every character in the game today is 125's rigged human, whatever their race (177).

**Where each race's details came from**, so the next round reads these rather than re-deriving them:
- `design-bible.md` §1: race, faction, home world.
- The *Origin System — Visual Bible* artifact (https://claude.ai/artifact/DeDk1CUhhiUHHffmuQFCDz),
  "The four peoples": build, what each race reads through, dress; and each world's palette, materials
  and silhouette. Its central idea carries the whole brief: **the planets justify the archetypes.**
  Martians are tall and slight because Ares is a third of a gravity; orcs are dense because Grimhold is
  the largest world.
- Joe's race boards, `D:/Documents/SpaceMMOAssets/{Human,Martian,SpaceElf,SpaceOrc}VisualBoard.png`
  (4–5 August): heights, faces, hair, palettes, clothing layers.

**Where those sources disagree.** Each is left to Joe's pick, with a candidate on either side:
- **Martian skin.** The board draws them hairless and copper-skinned; the Visual Bible says pallor,
  "translucent skin over visible vasculature". Martian A is the board, B the bible.
- **Orc stature.** The board makes the man 2.35 m and the woman 2.10 m; the Visual Bible says "broad,
  dense, low-slung", and argues all of Grimhold from gravity pressing things down. Orc A is the board;
  B is low-slung, about 1.95 m and twice as wide.
- **Every board dresses its race in gear**: the human's shoulder and knee pads and harness, the
  Martian's ceramic arm plates, the elf's leaf pauldrons, the orc's spiked armour. The brief is plain
  clothes, so the candidates keep each culture's materials and palette and drop the plates. Armour is
  178.
- **The orc board's header is wrong and should not be copied anywhere**: "Gor'thak homeworld ·
  faction_c" under a skull. Orcs are Grimhold and `faction_b`, Tusk and Thorn, and the Visual Bible
  gives heraldry to factions, not races.
- The boards make the elves as tall as the Martians, 2.15 and 2.05 m. Not a conflict, but it leaves
  build alone to tell them apart in silhouette: slender and athletic against stretched.

**What an image-to-3D tool needs, and why each is in every prompt** (the shared blocks in
`generate.py`):
- **The whole body with margin, in an A-pose, arms clear of the torso.** An arm touching the body fuses
  into it, and an auto-rig then weights it to the ribs.
- **Soft, shadowless, frontal light.** The generator bakes shading into the texture, and the engine
  lights it a second time.
- **A plain light-grey background**, no floor line, no props.
- **Nothing loose below the hips**: no coats, tabards, capes or loose long hair. Loose cloth does not
  separate from the legs or back; it becomes one surface bent by the wrong bone. The elf board's long
  front and back panels are exactly this.
- **No insignia or lettering.** Generators garble it, and heraldry goes on later as a decal.
- **The Visual Bible's stylised-realism anchor, without its atmosphere.** Fog, golden hour and a warm
  key against cool fill all bake into a texture. The anchor matches the boards and the September orc
  and human images.

**Model: Nano Banana Pro**, chosen by running one prompt (humanoid A) on three. GPT Image 2.5 came back
near-photographic, though asked not to be, with the woman's hands against her thighs; it does run on
the starter plan, which 110 recorded as needing a paid one. Nano Banana Pro kept the arms clear and
looked like the boards. Seedream 5.0 Pro was refused with `not_enough_credits` while over 260 credits
remained, so it is evidently not on the starter plan. 2 credits an image at 2k and 16:9; this round
cost 39 of 272.

**Five of the first twelve missed a defining trait** and were made again before Joe saw any. The misses
are in `candidates/rejected/`:
- **Martian B and C came back as ordinary humans in Martian clothes**, the Visual Bible's own warning:
  "proportion is the thing generators skip". The second pass states the proportions bluntly and passes
  Martian A as a reference *for proportion only*. A reference with no sentence saying what it is for is
  taken as the design to copy, and even with one, C picked up A's painted look.
- **Elf B had no pointed ears.** Fixed by saying so first. The second pass then read "overlapping
  leaf-like layers hardened with resin" as leaf armour, with shoulder caps, bracers and greaves, and the
  third had to say soft cloth and list what it is not.
- **Elf C was all teal and cyan**, the trap the Visual Bible names: "Cyan alone is Pandora; cyan
  against amber is Verdance." The second pass makes amber a third of the outfit.
- **Orc B's woman had no tusks** and read as a grey-skinned human.

**The candidates** are in `docs/wip/174-race-characters/` (git-ignored): `candidates/<race>-<A|B|C>.png`
at 2752×1536, one comparison sheet per race in `sheets/`, the exact prompt behind each candidate in
`prompts.md`, and every job's model, references and result URL in `log.jsonl`. `generate.py` assembles
the prompts and re-runs any candidate; `sheets.py` rebuilds the sheets.

| Race | A | B | C |
|---|---|---|---|
| Humanoid | Dockhand layers: henley, canvas vest, patched trousers; nearest the board | Ship-crew coverall | Colonist field jacket over knitwear |
| Martian | The board: hairless, copper skin, bone-white undersuit, rust piping | The bible: pallor, visible veins, oxide-rust undersuit | Indoor suit-shaped wear: quilted thermal vest |
| Space Elf | The board, simplified: ivory, forest green, gold | Amber and resin, soft grown cloth | Membrane bodysuit, teal against amber |
| Space Orc | The board's build, out of armour: riveted leather jerkin | Low-slung build, foundry overalls | Off duty: quilted refractory jacket, clan markings |

**Flaws in the candidates as shown.** The suit edit below cleared every one that applied to a pick:
- Humanoid B's and Orc A's women wear a braid over one shoulder.
- Martian B has dust blowing off one side as a cloud, and particles in the air become geometry.
- Elf A's tunic panels reach mid-thigh, both stand a little turned, and their eyes glow.
- Orc A's burn marks glow as if still alight.
- Martian A and C and Orc A are painted, the rest rendered.

### Joe's picks, and the suit

**Humanoid A, Martian B, Space Elf A, Space Orc A** (3 October). Two of those settle the conflicts
above: the Martians take the Visual Bible's pallor rather than the board's copper skin, and the orcs
keep the board's 2.35 m and 2.10 m, which makes 177's clearance question real rather than hypothetical.
Every height in 175 stands as the boards give it.

Then Joe, the same day: *"for the clothing, can each just wear a skin-tight, plain space suit?"*
- **Each pick was edited rather than described again**, so the people stay exactly as chosen and only
  the clothes change: `suits/<race>.png`, made by `generate.py suits`.
- **One colour per world, from its palette**, so a race still reads at a glance in an otherwise
  identical suit: Terra deep navy, Ares oxide rust, Verdance forest green, Grimhold dark iron grey. A
  thin neck seal, boots that are part of the suit, hands and head bare, and nothing else.
- **The suits replace the four dress cultures** the Visual Bible distinguishes (layered and repaired,
  pressure garments, grown cloth, cast and forged). From here, colour carries a race's world, and the
  cultures move to the armour (178).
- **The suit is the better base for armour.** 178's pieces now fit over what is nearly the body's own
  surface rather than over four kinds of clothing.
- **The edit also cleared the picks' flaws**: Martian B's dust cloud is gone, Orc A is rendered rather
  than painted, and the elves' eyes no longer glow.
- **Two edits held on to faults the prompt had already named.** The elves stayed turned to one side,
  and the orc woman kept her braid over the shoulder. An edit keeps pose and hair unless it is told
  outright that the reference is wrong. The second passes say so, and edit the first suit image so that
  nothing else moves; the first attempts are in `suits/rejected/`.

Credits at that point: 51 spent, 221 left.

### The final views

Joe approved the suits on 3 October: *"They look great now, please go ahead!"*
1. **Four images of each of the eight characters, alone**: front, left, back, right, at 1792×2400 (3:4).
   The front is drawn from that race's `suits/` image, and the other three from that front, so the
   design carries over (`generate.py finals-front`, then `finals-views`). Same A-pose, light and
   background throughout. Tripo's multiview mode takes exactly these four; its single-image mode takes
   the front.
2. **"Left" is the character's own left side, so `left.png` faces the image's LEFT edge.** Tripo's
   documentation gives only the order: front, left, back, right. Scenario's documentation of the same
   model defines left as "90 deg — character's left arm side". Someone crossing your view from right to
   left shows you their left side, so in `left.png` the figure faces left. Swapping left and right gives
   Tripo a body that disagrees with itself.
3. **Check each set for drift between views** before Tripo sees it: a seam that changes side, a neck
   seal that changes shape, a hairline that moves. Tripo trusts every view equally.
4. **Copied to `D:/Documents/SpaceMMOAssets/CharacterImages/<Race>-<Sex>/`**, beside Joe's other
   character art. Each folder holds four files named `<race>-<sex>-<view>.png`, so each Tripo upload is
   one folder.
5. Joe makes the models in Tripo; 175 picks them up. **The Humanoid man was instead modelled in Blender
   from these views on 3 October (180)**, at Joe's request. On 4 October Joe set that aside for a Tripo
   model made from the same views in the right order (180), and the other seven wait on Tripo too.
   `tools/characters/tripo_to_blend.py` takes each export from there.

**Made 3 October, and what went wrong on the way.** Each of these was caught by looking at the result,
and none of them would have shown in a log:
- **The side-view prompt contradicted itself.** It said "left arm nearest the camera" and "faces the
  right edge", which cannot both be true. This record said the same thing until the images were
  checked.
  - The generator mostly obeyed the edge, so seven of eight `left` files showed the right side. They
    were renamed by which way the figure faces, which is the only check that works: a plain suit has
    nothing else to tell one side from the other.
  - The humanoid man's views had both come back facing right, so he got a fresh left view from the
    corrected wording.
  - `sheets/sides-check.jpg` lays every side view out in two rows; every figure in the top row faces
    left.
- **The Martian woman's back view was stopped by Higgsfield's filter**: status `nsfw`, three times, in
  two wordings, a false positive on a tight suit seen from behind. GPT Image 2.5 made it from the same
  front reference. Filtered jobs cost nothing.
- **The runner saved a filtered job's echoed reference as if it were the result.** That put a copy of
  her front where her back should be, under the right name. It now saves only a job whose status is
  `completed`.
- **The humanoid man's first right view was a three-quarter view**, chest and both arms in sight, where
  Tripo assumes a true profile. It was made again with stricter wording.
- **Two jobs came back empty**, exit code 3 and no job created. They worked on a plain retry.

All 32 copies were compared byte for byte with the checked originals. Credits: 120 spent in all, 152
left.

**What is not verified:** whether the views make good models. Tripo is the only test of that. If a
model comes out twisted, check the left/right slots first. If a part comes out wrong, the view that
shows it is the one to redo, with `generate.py finals-one <race-sex> <view>`. **Joe's two multiview
runs of the Humanoid man on 4 October were not that test**: their views were in the wrong slots
(180's route section).

Higgsfield also lists *Tripo H3.1 Multiview to 3D*, so that step could happen in the same tool. Joe chose
to do it by hand at first. On 4 October the Humanoid man's runs went through Higgsfield instead (180).

**How it would fail:**
- **A Martian that is an ordinary human with a long head.** Check the limbs and the neck, not the face.
- **Arms touching the torso, or fingers splayed into fans.** Both fuse in the mesh.
- **A floor shadow**, which Tripo can read as a plate under the feet.
- **Views that disagree**, which Tripo averages into something no view showed.
- **Left and right swapped in Tripo's slots.** The result comes out twisted or mirrored, with nothing in
  any single image looking wrong.
- **The four files in filename order.** Every folder sorts as back, front, left, right, which is not
  Tripo's front, left, back, right. A run fed them that way came out twisted at the waist (180, 4
  October). Fill the slots by name, never by the order a folder lists them in.

## 175 — Rig the race models for Unreal, through the Blender MCP

**In progress: the four men are rigged on the Unreal mannequin's skeleton and exported -- the Humanoid man
on 4 October (the last section below), the Martian, elf and orc men on 4-5 October by
`tools/characters/rig_character.py` (182). The four women are pending, blocked on their Tripo models.**
Belongs to **M7**. Joe asked for walk, run and jump through the Blender MCP
once the models exist (176); those are keyed on a rig, so the rig comes first.

**The Humanoid man is the ordered Tripo run** (180, 4 October). Joe set 180's Blender-built mesh aside
for it.
- `tools/characters/tripo_to_blend.py` did steps 1, 3 and 4 into
  `D:/Documents/SpaceMMOAssets/Blender/Characters/HumanoidMale.blend`: 1.80 m, soles at z=0, facing -Y,
  origin under the pelvis, scale 1.
- Step 2: 94,610 triangles, against 49,826 for the human the game draws today. Joe chose to keep the
  whole mesh as LOD0, with Unreal building the LODs (180).
- Step 5 is the last section below. Auto-Rig Pro and its rig tools were checked enabled in Joe's
  Blender 5.2.2 on 4 October.

**Inherited from 125:**
- **The human's rig uses UE5 mannequin bone names**, which is why it bound to the animation library's
  skeleton with no retargeting. Its face bones (`c_eye_*`, `eyelid_*`, `c_jawbone_x`) are Auto-Rig
  Pro's naming and the file is `HumanCharacterRiggedARP.blend`, so it was evidently rigged with Auto-Rig
  Pro, whose UE5-mannequin export gives exactly those names. First check: is it enabled in the Blender
  the MCP drives (`bpy.context.preferences.addons`)?
- **The human still runs at a scale of 1.836**, because it was exported at the wrong size. Export these
  at real height, read back from the exported file rather than from the scene.

**For each of the eight models:**
1. Import the Tripo export into `D:/Documents/SpaceMMOAssets/Blender/Characters/<Race><Sex>.blend`,
   beside the human's. `tools/characters/tripo_to_blend.py` does this with steps 3 and 4 in one run,
   and scores the result against the race's sheets. Fill Tripo's slots by name first (174).
2. **Measure before changing anything**: triangles, bounds, height, how many meshes. The two full-body
   exports already in `SpaceMMOAssets/FBX/Characters`, `HumanMale_Full.fbx` and `OrcMale_Full.fbx`, are
   131 MB and 124 MB, far past a player character in an MMO with many on screen. Settle the triangle
   budget and the route — Tripo's own low-poly output, a decimate, or Higgsfield's *Meshy 5 Remesh* —
   on the first model, with its numbers in front of you.
3. Apply transforms; feet at the origin, facing the way the human does, so one `CharacterMeshRotation`
   serves every race.
4. Scale to height: human 1.80 / 1.68 m, Martian 2.15 / 2.05, elf 2.15 / 2.05, orc 2.35 / 2.10. These
   are the boards' figures, and Joe's picks in 174 kept all of them.
5. Rig with UE5 mannequin bone names, weight, export FBX. Record here the export settings that worked.

**Checks, each a measurement:**
- **No vertex without a weight, and none with more influences than the import keeps.** Both are counts
  read off the mesh.
- **Pose it through the MCP and render each pose**: arms overhead, a deep squat, a full stride.
  Shoulders and hips are where a generated mesh collapses, and the bind pose shows none of it.
- **The exported height, read back from the FBX.**

**Undecided: one skeleton per body, or every race on the human's `SK_Mannequin`.** Settled for the
Humanoid man on 4 October, `SK_Mannequin` (the last section below); still open for the others. Matching bone names
let a mesh bind to a skeleton; they do not stop a clip authored on one body from distorting another,
and bodies as different as a 2.15 m Martian's and an orc's will. 176 authors clips per body anyway,
which makes a skeleton each the natural choice, at the cost of the animation-blueprint question 176
records.

### The Humanoid man, rigged and skinned 4 October

**Done in Blender, not exported.** The rig is in `D:/Documents/SpaceMMOAssets/Blender/Characters/HumanoidMale.blend`,
saved in rest pose with every limb in IK, and checked by reopening the saved file. It was built in Joe's
open Blender through the MCP, with Auto-Rig Pro 3.78.35, after the eyes were cleaned (180). The copy he
had open predated the cleanup, so his session was saved aside and the file reloaded from disk first.

**How it was built, so the next body can follow it:**
1. **Smart, driven from code.** `id.get_selected_objects` and `id.add_marker` run with `EXEC_DEFAULT`
   inside a `temp_override` of the 3D view; each marker is the empty `<part>_loc`, placed by setting its
   location. Paired markers go on his left, +X, and Auto-Rig Pro mirrors them.
2. **Every marker is measured off the mesh**, facing -Y, heights in metres:
   - neck (0, 1.470), the bottom of the collar seal; chin (0, 1.535), the chin's underside;
   - shoulder (0.175, 1.430), inside the deltoid's round; root (0, 0.920), the hip joints, about 10 cm
     above the crotch, which is what detection takes the root for;
   - wrist (0.453, 1.004), the arm's narrowest section sliced along its own axis (shoulder to
     fingertip), because his arms slant and horizontal slices cut them on the diagonal;
   - ankle (0.170, 0.090).
3. **Auto-Rig Pro's AI files are not installed** (`C:/Users/Joe/Documents/AutoRigPro/AI` is empty), so
   fingers use the legacy voxel-centroid engine. Detection made 66 reference bones, five fingers of three
   joints each, with no errors. Matching made 344 bones, 68 of them deforming.
4. **Bound with pseudo-voxels.** Heat maps gave the same result where it mattered, below.

**The weights needed two corrections, both found by posing.**
- **Both engines put upper-arm weight on the torso below the armpit**, which is at 1.245 m. His arms
  hang close to his sides in this A-pose. Arms overhead, the flanks ballooned from the waist up.
  - Most arm weight on a flank vertex: 0.16 at 1.15 m, 0.29 at 1.20 m, 0.49 at 1.25 m.
  - **Fix 1:** on torso vertices (|x| < 0.18 m) the arm's weight fades from full at 5 cm above the armpit
    to none at 3 cm below it, and the collarbone's from 2 cm above to 8 cm below. The weight goes to
    `spine_03`. 2,156 vertices.
- **Chest and back just inside the shoulder joint carried 0.6 of the arm's weight.**
  - **Fix 2:** from 2 cm to 9 cm inward of the joint at (0.175, 1.43) m, the arm's weight fades out. It
    goes to the collarbone above 1.38 m and to `spine_03` below.
  - Then four passes of weight smoothing over the shoulder region, weights under 0.01 pruned, at most
    eight influences kept, and everything normalised. 12,338 vertices touched.

**Checks, on the saved file reopened:** no vertex without a weight; at most 7 influences; every vertex's
weights sum to 1.0000. Auto-Rig Pro's own bind left most sums between 0.85 and 1.0, which Blender
and Unreal both normalise at runtime, but the file now says what it means.

**Pose tests**, judged from screenshots of Joe's Blender:
- **T-pose, deep squat, full stride: pass.**
  - The squat lowered the root 0.42 m and leaned the chest 20°: the knees stay round and the hips crease
    rather than collapse.
  - The stride put the feet 0.40 m forward and 0.35 m back, with toe-off: the groin, buttocks and back
    knee stretch smoothly.
- **Arms overhead: a known limit, not fixed.** The flank below the armpit now holds (mean 0.2 cm), but
  the band at and just inside the shoulder joint swings outward. How far it moves:

| Arm pose | Mean movement | Worst |
|---|---|---|
| Raised 30°, a jog's swing | 2.7 cm | 7 cm |
| T-pose | 5.3 cm | 14 cm |
| Raised 90° | 7.9 cm | 21 cm |
| Overhead: collarbone 30°, arm 110° | 12.6 cm | 29 cm |

  - Only the overhead pose shows a visible bulge. That is linear blend skinning, which Unreal uses: a
    vertex weighted half to a 140°-swung arm lands halfway along the chord, outside the body.
  - Walk, run and jump stay below it. **If an overhead move is ever added**, the fix is corrective bones
    driven by the arm (Unreal's Pose Driver) or corrective shape keys, not more weight painting.

**The skeleton question, settled for him: the Unreal mannequin's.** Joe, 4 October: *"It should use
the unreal skeleton."* That means `/Game/FreeAnimationLibrary/Demo/Characters/Mannequins/Meshes/SK_Mannequin`,
the skeleton `ABP_Human` and every library clip are on (125), so the game's existing clips play on him
unchanged.
- **That needed a different rig.** The skeleton has five spine bones and two neck bones, and Auto-Rig
  Pro will only match it with six spine bones (its root plus five) and two neck bones; this rig had four
  and one.
- The counts are set with `arp.show_limb_params` (`limb_type` `spine`, `spine_count` 6; `neck`,
  `neck_count` 2). Its poll wants Edit Mode on the rig with a reference bone selected, which
  `arp.edit_ref` gives.
- Then it was re-matched (355 bones, 71 deforming) and re-skinned with pseudo-voxels, and both weight
  corrections run again. The moved weight now goes to the nearest spine bone measured along each bone's
  length, since `spine_03` is no longer the chest.
- The checks came out as before: every vertex weighted, at most 8 influences, sums exactly 1, and the
  same pose numbers (T-pose band 5.3 / 14.1 cm, overhead 12.6 / 29.1 cm, flank under 0.2 cm).

**Exported 4 October**, to `client/RawContent/Characters/HumanoidMale/HumanoidMale.fbx`: mesh, skeleton and
the jump start (176). 180's old export was moved out of that folder first. The Auto-Rig Pro settings that
worked, as scene properties:

| Setting | Value |
|---|---|
| `arp_engine_type`, `arp_export_rig_type` | `UNREAL`, `HUMANOID` |
| `arp_ue4` (the UE4 legacy skeleton) | off |
| `arp_rename_for_ue`, `arp_mannequin_axes` | on, on |
| `arp_export_twist`, `arp_ge_export_metacarp` | on, on |
| `arp_ue_root_motion`, `arp_ue_ik` | off, off |
| `arp_bake_anim`, `arp_bake_only_active` | on, on |
| `arp_units_x100`, `arp_global_scale` | on, 1.0 |
| `arp_ge_force_rest_pose_export` | on |

Exported with `arp.arp_export_fbx_panel` (`EXEC_DEFAULT`, a `filepath`). **Read back in a clean Blender:**
- All 71 bones carry names `SK_Mannequin` has, and none it does not, so importing adds nothing to the
  shared skeleton the way 125's face bones did.
- What it lacks is the second twist bones and the IK and helper bones, which the mesh does not need.
- The height is 1.8000 m, and every weight group is a bone.
- The clip has 16 frames, and its root moves 0.0000 m.

**His mesh went into Unreal on 4 October, and every character draws him (177).** His jump start went
in first (176).

## 176 — Walk, run and jump for every race, through the Blender MCP

**In progress: the jump start is made, imported, playing in `ABP_Human`, and passed Joe's playtest on 4
October (the last section below; *"Playtest looks great"*). The Martian, elf and orc men have it too, rebuilt
on their rigs (182), but nothing plays theirs. Joe, 5 October: *"I think the same jump looks fine for each
race, I don't think we need unique jumps per race at the moment"*, so every race keeps the Humanoid man's,
and no blueprint per race is built for it. Their own clips stay imported in case that changes. The other
clips are pending, and the women's jump starts are blocked on 175.** Belongs to **M7**. Joe, 3 October: *"record tasks for using Blender MCP to
generate walking, jumping, and running animations once I have the 3D models created."*

**Why the human's clips are not simply reused.** They work on the human today and would not elsewhere:
arm swing made for a mannequin's chest passes through an orc's, which is twice as deep, and a 2.15 m
Martian striding at mannequin timing reads as a human on stilts. The Visual Bible's argument, that the
archetypes are adaptation and not costume, holds for motion as much as for build. Retargeting the
library clips with Unreal's IK Retargeter takes minutes: do it once, as the baseline the custom clips
must beat. For the elves it may be enough.

**What the game plays**, read from 125's animation blueprint and `SpaceMMOWalkModel.h`:

| Clip | Plays | Planted foot must slide at |
|---|---|---|
| Idle | standing | — |
| Walk, forward loop | 2 m/s, the blend space's walk sample (125's spec) | 2 m/s |
| Run, forward loop | 6 m/s, `WalkSpeed` | 6 m/s |
| Sprint, forward loop | holding Shift: `WalkSpeed` × `SprintMultiplier` | 10.8 m/s |
| Jump start, once | leaving the ground moving up | — |
| Falling, loop | in the air | — |
| Land, once | touching down; the fourth state 125 left for later | — |

- **Idle was not asked for and is needed.** The blend space's 0 m/s sample is idle; without one a
  standing character holds its bind pose.
- **Forward only.** The drawn body turns to face travel (125, decided with Joe 22 August), so there are
  no strafes or backpedals.
- **In place, no root motion.** The server owns where a character is. Every imported clip needs **Force
  Root Lock** ticked and **Enable Root Motion** off; 125 lost four attempts to that pair.
- **A jump is three clips, never one.** Height and airtime come from the walk model (`JumpSpeed`,
  4.2 m/s up), not the clip. Every world has Earth's gravity today — the compiled-in planet config sets
  981 and `origin.json` has no gravity field — but the bible gives Ares light gravity and Grimhold
  heavy, and a falling loop survives that where a fixed-length jump would not.
- **Sprint had no clip of its own, for the human either, until 191 gave every race one.** The blend space tops out at the 6 m/s
  run (125's spec, not measured in game), so a sprinting character plays the run at run cadence while
  moving 1.8 times as fast, and its feet slide. 136 recorded that "the animation needs nothing", which
  is true of what plays and not of how it looks. A sprint sample at 10.8 m/s fixes it for every race.

**The check that matters is a number, not a preview.** In an in-place cycle the planted foot slides
backward at exactly the speed the clip is played at. Read the foot bone's world-space velocity off the
baked action in Blender over the frames it is planted, and compare with the table: within 5%. A cycle
can look perfect in the viewport and slide in game, and this is the one check that catches it. Also:
each loop's first and last frames equal within a tolerance, no foot below the ground at contact, and no
translation on the root.

**Gait, for Joe to judge rather than the numbers:** the human is the baseline; the Martian a long,
light stride with little bob; the elf upright and light-footed; the orc heavy and wide, arms swinging
round the body rather than past it.

**Into Unreal:** clips named `anim_<Race><Sex>_<Clip>` under `/Game/Characters/<Race>/`. A clip made on a
body plays scaled twice unless that body is its retarget source, which stretched the Humanoid man's hips
in the jump (177): list each one in `ue_import_character.py`'s `AUTHORED_ON` and run that after the clip
importer. The script fails on one that is not listed. One state
machine for every race, `ABP_Human`'s, with a per-race variant that swaps only the clips. If each body
has its own skeleton (175), a child of `ABP_Human` cannot do that, since it is bound to the library's
`SK_Mannequin`; Unreal 5's skeleton-agnostic template animation blueprints look like the answer. Read
the engine source to confirm before building on it, which is cheaper than learning it from a character
standing in its bind pose.

**Not this task:** a character wearing their race's body in game (177).

### The jump start, made 4 October

Joe, 4 October: *"Right now, when you press “jump” the animation kinda squats before jumping even though
the character moves vertically instantly. I would like the animation to match that."*

- **Why it squatted:** `ABP_Human`'s `JumpStart` played the library's `anim_InPlace_Jump_L`, which
  crouches before it leaves the ground. The walk model sets the upward speed to `JumpSpeed`, 420 cm/s,
  on the frame jump is pressed, so the capsule was rising while the body was still going down.
- **What the clip has to cover:** from take-off to the apex, where `JumpStart` hands to `Falling`
  (vertical speed reaching 0, 125's table). With 981 of gravity that is 0.43 s and 0.90 m up; landing
  on flat ground comes at 0.86 s.

**The clip**, `JumpStart` in `HumanoidMale.blend`, keyed on Auto-Rig Pro's controls at 30 fps, in place:

| Frame | Time | Pose |
|---|---|---|
| 0 | 0 s | Take-off: legs pushing straight, heels up about the ball of the foot, arms swinging forward 50° |
| 3 | 0.10 s | Full extension: toes pointed 45°, chest up, arms forward 85° |
| 7 | 0.23 s | Knees tucking, feet 13-15 cm up, arms easing out |
| 13 | 0.43 s | The apex: compact, feet 23-28 cm up, arms out for balance |
| 15 | 0.50 s | Held, in case the hand-over comes a frame late |

- **No crouch anywhere.** The first frame is already pushing off; the state machine blends into it in
  0.05 s.
- **The arms' forward swing stops at 85°.** The first version reached 105°, which is into the range
  where the shoulders bulge (175's known limit).
- **The arms are FK for this clip** (`ik_fk_switch` 1, keyed); the legs stay IK, so the feet tuck by
  moving their IK controls. The root never moves.
- **Previewed lifted along the game's own curve** (`HumanoidMale_renders/HumanoidMale_jumpstart_preview.mp4`
  and `_keyposes.png`), using a temporary parent of `char_grp` that is removed afterwards, so nothing of
  it reaches the clip. Joe saw it before it went into Unreal.

**Into Unreal: `USpaceMMOImportClipsCommandlet`**, in SpaceMMOAuthoring, because the editor's MCP server
still offers only the skills toolset (110):

    UnrealEditor-Cmd.exe client\SpaceMMO.uproject "-run=SpaceMMOAuthoring.SpaceMMOImportClips"

- **Quote the `-run` argument in PowerShell.** Unquoted, Windows PowerShell split it at the dot, the
  engine got `-run=SpaceMMOAuthoring .SpaceMMOImportClips` (read off `LogInit: Command Line:`), and it
  could not find `SpaceMMOAuthoringCommandlet`. The other commandlets' run lines have the same trap;
  `USpaceMMOBuildMenusCommandlet`'s header now says so.
- It imports each clip in its table onto `SK_Mannequin` through the legacy FBX importer (168), as
  `/Game/Characters/Humanoid/anim_HumanoidMale_JumpStart`.
- It sets Force Root Lock and turns root motion off (125).
- It repoints every sequence player in `ABP_Human` that played `anim_InPlace_Jump_L` to the new clip,
  compiles and saves.
- It then measures: the key count and rate, that the root stays put, the pelvis's height against
  Blender's 92 to 96 cm (the scale check), and that the blueprint plays the new clip and nothing still
  plays the old one.
- The library's clip is left where it was.

**Run 4 October, with Joe's editor closed: OK, no problems.**
- The clip has 16 keys at 30 a second, 0.500 s, 72 bone tracks.
- The root moves 0.000 cm. The pelvis is 92.0 to 96.0 cm, exactly Blender's, so the scale and the
  vertical axis came through.
- `ABP_Human` played `anim_InPlace_Jump_L` in one place, the `JumpStart` state; that player now plays
  `anim_HumanoidMale_JumpStart`, and nothing plays the old clip.
- The log has 0 errors. Its two warnings are an existing Python name clash between `EBackendRace` and
  `BackendRace`, unrelated.
- Building the editor for it took 19 minutes. A stray `find` of mine, left running for two and a half
  hours by a stopped background task, was eating the disk at the same time; it was stopped by its PID.

**Playtested by Joe on 4 October: passed**, on 125's human, which the game still drew then. The checklist
it was given:
- **Jump standing:** no crouch. He leaves the ground on the press with his arms swinging forward and
  his toes pointed, and tucks his knees on the way up.
- **At the top:** the hand-over to the falling loop, a 0.15 s blend, should not pop.
- **Jump while running:** the 0.05 s blend from the run into take-off.
- **How it would fail:**
  - **Arms or legs that stretch or shrink during the jump.** The clip carries the Humanoid man's bone
    lengths and the game still draws 125's human; the fix is the skeleton's translation retargeting,
    set to Skeleton below the pelvis.
    **This was wrong both ways round.** The stretch came on the Humanoid man himself, once he was in the
    game, and the fix was the clip's own retarget source; the skeleton's modes would have moved every
    library clip. See 177, *Joe's first playtest of him*.
  - **A twisted pose.** The bone axes did not match the mannequin's, despite Mannequin Axes.
  - **The old crouch still playing.** The editor was not restarted, or the client is running stale
    content.

## 177 — A character wears their race's body

**In progress: every character draws the Humanoid man as of 4 October. Joe's playtests that evening
found the jump stretching his hips, and a ragged hairline, scratched cuffs and a blotchy face, which were
his normal map. Both are fixed and checked in game (the last two sections below). How dark he read at
night was the light's (181). Since 5 October each character draws their race's man, at his true height
(182), which passed Joe's two-client retest. Since 5 October each race also collides and sees at its own
height (the last section below), which Joe confirmed in game on 9 October: *"the character changes are
working as expected"*. Still open: the women's bodies, which Joe has put off. No blueprint per race is wanted (176).** Belongs to **M7**. Noticed while
recording 174 to 176.

Every character draws the same human: the pawn reads one `CharacterMesh`, one `CharacterAnimClass` and
one `CharacterHeightCentimetres` from `DefaultGame.ini`, and nothing in it knows a race (verified in the
config and in `SpaceMMOCharacterPawn`). Each becomes per race and sex, chosen from the character's race,
which character select already receives.

Three of those numbers are not cosmetic:
- **Eye height.** The cameras sit at 160 and 165 cm, for a body 180 cm tall. A 2.15 m Martian seeing
  from there is a person kneeling.
- **The capsule** is 34 cm in radius and 180 cm tall, and the dedicated server sweeps it (144). A
  2.35 m orc in it puts its head through ceilings, and Joe picked the 2.35 m orc (174). A wider capsule
  stops at door frames a human walks through. Whether the capsule follows the body is a gameplay decision with server consequences, not a
  config line.
- **Clearance.** 144's 1.20 m rule is about width, the greybox gap check measures the band the human's
  capsule occupies, and nothing sets a height rule. A 2.35 m race needs both re-run against its own
  capsule.

### The Humanoid man in game, 4 October

Joe asked for it after the jump passed his playtest (176): *"please continue"*. At 1.80 m he needed none of
the gameplay numbers above changed, so he replaced 125's human for every character, as a config line.

**Imported by `tools/characters/ue_import_character.py`**, through the editor's own `pythonscript`
commandlet, which needed no C++ build. It ran beside Joe's open editor the first time, when every asset
it saved was new. A re-run needs the editor closed (the last section below):

    UnrealEditor-Cmd.exe client\SpaceMMO.uproject "-run=pythonscript" "-script=D:/Programming/SpaceMMO/tools/characters/ue_import_character.py"

- **Textures:** Tripo's four maps, exported from `HumanoidMale.blend` (the colour map with 180's eye
  cleanup) to `client/RawContent/Characters/HumanoidMale/`, under `/Game/Characters/Humanoid/Textures/`.
  - Colour is sRGB; the rest are linear.
  - The normal map's green is flipped, OpenGL to DirectX. That convention barely matters here: the map
    is nearly flat (red and green average 0.498), with the detail in the colour map.
  - Roughness averages 0.70 and metallic 0.02, which is fabric.
- **`/Game/Characters/Shared/M_Character_Textured`**, made once and shared by every Tripo body: four
  texture parameters wired straight to colour, normal, roughness and metallic, flagged for skeletal
  meshes. Then `MI_HumanoidMale`, his instance of it.
- **`SK_HumanoidMale`**, from `HumanoidMale.fbx`, on the library's `SK_Mannequin`, with a physics asset
  and four LODs Unreal generated: 61,601, 21,350, 12,286 and 6,799 vertices. LOD0 has more than Blender's
  47,307 because Unreal splits vertices along UV seams.
- **Read back after saving:** on `SK_Mannequin`, 180.0 cm tall by the bounds the pawn measures, wearing
  `MI_HumanoidMale`, the four LODs each lighter than the last, and the physics asset present.
- **Two mistakes in the first run, both fixed in the script:**
  - Unreal's Python hands back copies of the material-slot structs, so the material was set on copies
    and the mesh saved bare. The read-back caught it.
  - Saving the whole folder re-saved the jump start beside it.
- **The run's exit code is 1 whenever the editor is open**, because the commandlet's MCP server cannot
  bind port 8000, which the open editor holds. The script's own `CHAR: ... Result:` line is the result.
  Its other warnings were the FBX bind pose (recreated by the importer, as Blender exports often need)
  and no smoothing groups (the FBX carries its normals instead).

**Switched in `DefaultGame.ini`:** `CharacterMesh=/Game/Characters/Humanoid/SK_HumanoidMale.SK_HumanoidMale`,
with 125's line kept beside it as a comment. Rotation (yaw -90), offset (0) and `ABP_Human` are unchanged.

**Checked headless**, `-game -nullrhi -SpawnCharacter` with `-BackendUrl=http://localhost:9`, so nothing
signed in:
- The log reads: *"Character drawing as 'SK_HumanoidMale': authored 180.0 cm, scaled 1.000 to stand 180.0
  cm; rotated R(Y=-90.00), offset V(0)."* 125's human needed 1.836.
- No animation, skeleton, mesh or material warning about him.

**Not verified: how he looks.** Nothing headless renders. Joe's playtest:
- He faces where he walks, stands on the ground rather than in it, and wears his textures, with the
  cleaned eyes.
- Idle, walk, run, sprint, jump and fall all play on him without stretched limbs. The library's clips
  carry the mannequin's bone lengths onto a body with its own.
- **How it would fail:**
  - **Grey or checkered:** the material did not load, or lost its textures.
  - **Facing sideways:** the yaw.
  - **Limbs stretched or shrunk in the library's clips:** the skeleton's translation retargeting.
  - **The old human:** a PIE session in an editor started before the config changed, which still holds
    the old value until restarted.

### Joe's first playtest of him, 4 October

*"Animations looks mostly good except when jumping, the hips stretch oddly. Also, why does the texture
look so weird? Is this just a lighting issue?"* His screenshot was at the Capital at night. It showed:
- the face dark and blotchy brown;
- the whites of the eyes bright, with a light line under them;
- the hands pale.

**The hips: the jump start was scaled twice.**
- `SK_Mannequin` retargets some bones' translations with AnimationScaled, `spine_01` and the thigh twist
  bones among them. Such a translation is scaled by the playing body's proportions over those of the
  clip's retarget source.
- The source defaults to the skeleton's reference pose, which has the mannequin's proportions. That is
  right for the library's clips, which were made on the mannequin.
- The jump start was made on the Humanoid man, at his proportions, so it was scaled a second time:
  - `spine_01` rode 23.1 cm above the pelvis instead of 9.2;
  - the thigh twist bones sat 30.2 cm down the thigh instead of 20.9.

  That is the waist and hips pulled long.
- **Found by measuring, not from the screenshot.** The clip and the library's idle were evaluated on his
  mesh through Unreal's AnimPose API, bone by bone, and compared.
- **The fix is the clip's Retarget Source Asset, `SK_HumanoidMale`.**
  - On his own body the scale is then 1.
  - On any other body the clip scales from his proportions, which is right. 125's human, evaluated the
    same way, keeps its own 6.5 cm twist offset in the jump.
  - Changing the skeleton's retargeting modes instead would have moved every library clip.

**The first fix never reached the disk.**
- It was set from a commandlet beside Joe's open editor. The save failed on the editor's lock on the file
  (`MoveFile ... Error Code 32`).
- The read-back, of the commandlet's own memory, said the fix had worked.
- It was caught by the file's timestamp, older than the save, before anyone playtested it.

Three things in `ue_import_character.py` now:
- **It sets the source on every clip in `AUTHORED_ON`**, on every run.
- **`check_clips`**: every bone's offset from its parent, at every key, retargeted and not. A clip
  authored on this body must not move when retargeted onto it. The first version checked only the thigh
  twist and would have missed the waist.
- **`save()`**: each file must have been written during the run, or the run fails and names the editor.

Both checks were run against the failures they exist for, writing nothing, beside the open editor:
- `check_clips` on the clip as it is on disk went red: `spine_01` at 23.1 cm against 9.2.
- `check_clips` with the source set in memory went green: 72 bones moved 0.00 cm.
- `save()` on a file the editor holds reported that it did not reach the disk. The file's time did not
  move.

**Re-imported the same evening, with Joe's editor closed:**
- With `SPACEMMO_PROVE_CLIP_CHECK=1`, which clears the source: every save reached the disk, and the run
  failed on exactly one problem, the stretch (`spine_01` at 23.1 cm against 9.2, over all 16 keys).
- Then normally: `Result: OK`, 0 problems. 72 bones over 16 keys move 0.00 cm, and every file was written
  in that run.
- A fresh process read the clip back: retarget source `SK_HumanoidMale`, Force Root Lock on, root motion
  off.
- **Re-running the clip importer (176) keeps the source.** It re-imports onto the same object; the file was
  rewritten, and the clip still plays as authored (0.00 cm). Re-running it changes nothing in `ABP_Human`,
  whose player was already repointed.
- **The next clip made on a body** (176's walk and run) has to be in `AUTHORED_ON` too. The script now
  fails on any `anim_<body>_*` clip in the body's folder that the table does not list. That was run both
  ways, as the file lists it (green) and with the table emptied (red), and the clip importer's table says
  so where the next clip will be added.

**For Joe's playtest:** restart the editor first, since it was closed for the import.
- Jump standing and while running: the waist and hips keep their proportions all the way up and into the
  falling loop.
- **How it would fail:**
  - **Still stretched:** the editor or client was started before the import; the clip was last written
    at 7:54 PM.
  - **Stretched on the old human instead,** if `DefaultGame.ini` is switched back: the clip now scales
    from the Humanoid man's proportions to the old human's, which measured right (6.5 cm twist offset,
    its own), but nobody has looked at it.

**Playtested by Joe on 4 October: passed.** *"Jump looks fixed now."*

**The texture: the light, as `ShowFlag.Lighting 0` showed (below), with two weaknesses of its own.**
- Unreal's import was checked first. Colour is sRGB and the other maps are linear; the normal map's green
  is flipped; the instance wears all four maps. Nothing in the material changes the colour.
- **His textures in Cycles, by an overcast day and by a night set up to look like the screenshot**
  (`HumanoidMale_renders/HumanoidMale_day_night.png`). The night was a dark blue sky, a warm lamp behind
  and above him, and a bright floor; it was set up by eye, not measured from the Capital.
  - By day he looks as the sheets drew him.
  - By night the same textures give every feature of the screenshot: the face dark brown with its
    mottling exaggerated, the whites bright against it, and the hands pale where the floor lights them
    from below.
- **The texture's own weaknesses:**
  - Tripo bakes some shading and mottling into the skin colour.
  - One 2048 map covers the whole body: about 1.2 texels a millimetre on the face, roughly 175 across it.
    That is enough at the usual camera distance and soft in a close-up.
  - The whites are paint on the face, not eyeballs the lids can shade, so in a dark face they read as lit
    from inside. Darker whites were tried and dropped (180).
- **The discriminating test is one console command in the game: `ShowFlag.Lighting 0`.** It draws the
  colour map with no light at all.
  - If his face then looks like the daytime render, the fault is the Capital's light.
  - If it stays dark and blotchy, the fault is the texture.
- **Joe ran it the same evening:** *"it looks fine with ShowFlag.Lighting 0, so it must be the light."*
  The lighting is 181. The face needs nothing for this.

### The face, the hairline and the cuffs: his normal map, 4 October

With the ambient raised to 8 (181), Joe: *"That looks much much better, but I'm still not happy with the
texture on the face"*, then *"The hairline in particular is very weird, and also where the space suit
meets the hands seems weird."* His screenshot showed the face greyer and darker than his hands in the
same light, a ragged light strip under the hair, and a hard line at each cuff.

- **Measured on the texels each region covers, regions by skin weights.**
  - Face skin and hands have nearly the same colour, (0.75, 0.54, 0.46) and (0.78, 0.58, 0.51), the same
    metallic (0.017, 0.016) and the same roughness (0.60, 0.60).
  - The normal map is the difference: its mean deviation from flat is 0.077 on the face, 0.019 on the
    hands and 0.005 on the suit.
  - `ShowFlag.Lighting 0` draws the colour map alone, so it could not show this; that is why the face
    read "fine" under it.
- **Rendered three ways under one hard side light**
  (`HumanoidMale_renders/HumanoidMale_normal_map_off_on_flipped.png`):
  - Without the normal map, the face, the hairline and the cuffs are clean.
  - As imported, the map draws a ragged light strip along the hairline, scratches under each cuff, harsh
    dark creases round the eyes and lips, and a black mark at the collar.
  - Flipped, it adds blocky steps at every texture seam. So the import's convention (OpenGL, flipped to
    DirectX) was right; the map itself is the fault.
- **The check in the game: `ShowFlag.MaterialNormal 0`.** It replaces every material's normal with a
  flat one. Read in the engine first: `GameViewportClient.cpp` sets the view's normal override, and
  `MaterialTemplate.ush` applies it in development shaders, so it works in PIE. Joe, the same evening:
  *"Looks right with MaterialNormal 0."*
- **The fix, made that evening:** his material instance wears the engine's
  `/Engine/EngineMaterials/FlatNormal` instead of his map.
  - It is set per body, by `FLAT_NORMAL_FOR` in `ue_import_character.py`, so a later body with a good map
    keeps its own. His map is still imported, so he can go back to it by leaving that set.
  - `FlatNormal` is a normal-map texture (`TC_NORMALMAP`, linear), which is what the material's normal
    sampler needs.
  - The script's new `check_normal` reads back which normal the instance wears. Run against the instance
    before the fix, it went red on his own map.
  - Then the import: `Result: OK`, 0 problems, the instance wearing `FlatNormal`, every file written in
    that run. A fresh process read it back the same.
  - Not changed: the Blender material still uses the map, so a render from `HumanoidMale.blend` shows
    what the game no longer does. Disconnect its Normal Map node before judging one.
- **Playtested by Joe on 4 October, after the import, with the ambient at 6 (181): passed.** *"Looks
  great now."*

**If a close-up ever needs a better face**, which nobody has asked for, the face needs texels of its own,
not more paint on these. Two ways:
- project the approved sheet's face onto the head, which is free and scriptable, with seams to blend at
  the sides;
- or a paid Tripo texture pass, priced before it is run.

### A capsule and cameras per race, 5 October

**Joe's decisions, 5 October**, after the two-client retest passed (182):
- **The capsule's height follows the body; its radius stays 34 cm for every race.** Width was the riskier
  half: 144's 1.20 m rule and the door frames are about width, and nothing built has a head height under
  2.35 m. Borlash's gates are 9 m, its posterns 7 m and its halls 7 m clear; the trading hub's door heads
  are 3 m and more. So no greybox is re-run for this.
- **Both cameras scale with the body's height** from the human's framing, which Joe approved as a table
  before it was built:

| Race | Body | Collides as | Third-person pivot | First-person eyes |
|---|---|---|---|---|
| Humanoid | 180 cm | 180 cm | 160 cm | 165 cm |
| Martian | 215 cm | 215 cm | 191 cm | 197 cm |
| Space Elf | 215 cm | 215 cm | 191 cm | 197 cm |
| Space Orc | 235 cm | 235 cm | 209 cm | 215 cm |

  The camera's distance and shoulder offset are unchanged, so a taller race fills a little more of the
  frame. The first-person camera stays 20 cm forward of the feet.
- **The women wait.** Each draws as her race's man. Their four views exist in `CharacterImages`; making
  them is four Tripo runs (about 66 credits), then 175's rigging. Drawing her own body also needs a sex on
  the backend's character, which it does not have, and a choice at character creation, to be mocked for
  Joe first.
- **No jump per race** (176): every race keeps the Humanoid man's.

**How it is built:**
- `GetBodyHeightCentimetres` is the race's `HeightCentimetres` from `RaceBodies`, or
  `CharacterHeightCentimetres` before a race arrives. The three capsule sweeps read it: footing, climbing
  out of a floor, and blocking. The race is replicated and the server applies it (182), so the server
  sweeps the same capsule the client predicts with.
- `ApplyCharacterMesh`, which runs on every machine when the race changes, puts the cameras at
  `ViewHeightsFor(height, CharacterHeightCentimetres)`. It does that before anything that can return
  early, so a body that fails to load still sees from its race's height.
- The drawing log line now ends "collides as 235.0 cm; sees from 208.9 cm, 215.4 in first person".

**Verified, 5 October:**
- **`SpaceMMO.Character.EachRaceSeesFromItsOwnEyes`** spawns a pawn per race in `DefaultGame.ini`, gives it the
  race the way the server takes it, and reads the built camera components: 160/165 cm for the human,
  191.1/197.1 for the Martian and elf, 208.9/215.4 for the orc. Each also collides as its body's height.
- **`SpaceMMO.Character.ATallRaceStopsAtALowBeamAHumanWalksUnder`** is the server consequence as behaviour.
  Each race walks at a beam 1.5 m ahead, its underside 2 m above the height field under it, walked by the
  server's input RPC through the sweeps the server runs. The human walked 8.45 m, under it. The Martian,
  elf and orc stopped at 1.02-1.08 m, which is the beam's near face less the 34 cm radius.
- **Seen red against the old behaviour:** with the sweeps put back on `CharacterHeightCentimetres`, every
  race walked 8.45 m through the beam, and the test failed on the three tall races and on "some race stops
  at it".
- **Client suite:** 288 tests, 0 failures.
- **One build failure on the way,** not a code fault: the new test file moved the unity-build grouping, and
  `RemotePlayerRunsAndFacesAsTheyDo`'s local `FrameSeconds` then shadowed the flight tests' global one
  (C4459, an error here). Renamed to `TickSeconds`.
- **The dedicated server is re-cooked**, since the server sweeps a different capsule now.

**Joe's playtest** (restart the editor; the re-cooked dedicated server for two players):
- **Each race's camera sits at its own eyes.** Switch with `SpaceMMO.ForceBodyRace 1`, 2, 3 and 0. The orc
  sees over things the human cannot; the human looks exactly as before.
- **First person** (the view toggle) is at eye height for each race, not at the chest.
- **Tall races fit everywhere built:** walk the orc through Borlash's gates, posterns and halls, and the
  trading hub's doors. Nothing built has a head height under 2.35 m, so none should stop him.
- **How it would fail:**
  - **The camera unchanged after switching race:** the log's drawing line should end "sees from 208.9 cm"
    for the orc. If it does and the view has not moved, the boom's position is being overridden somewhere
    this did not find.
  - **The orc stops in a doorway or under a ceiling:** a real head-height clash. The log's "Blocked by X"
    line names what stopped him.
  - **Another player's orc stops where yours walks:** the server's sweep and yours disagree, which means
    the staged server is stale (`check-staged-server.ps1`).

**Joe's first try, 7 October: "no characters are being identified, even after successful sign in and
character selection".** Not this task's code, and not reproduced:
- **What the logs say:** `ClientA.log` signed in as account 8 at 15:12:07.687 and claimed character 11
  200 ms later. The dedicated server's `SpaceMMO.log` then has "POST /accounts/resolve-character failed
  (401): Unauthorized", so the claim was refused and the character stayed "no race yet".
- **That endpoint answers a bare 401 for two different reasons:** a wrong service credential, or a player
  token it does not accept.
- **Ruled out, the credential:** `secrets/service-secret.txt` (unchanged since 2 August) and the API's user
  secret have the same fingerprint as the server's, `8e4f0b7f1d6b1fd4`.
- **Ruled out, the API's rules:** with a fresh sign-in as player A, the server's exact call returned 200
  for character 11. A bogus token, or no service header, returned 401.
- **Ruled out, the game:** the staged server and a headless client signing in from `player-a.txt`, against
  an API started fresh, identified the character end to end ("Put back at ...", race 0's body on both).
- **Left:** the API process Joe was running at the time, started 10:09. Its console would have said which.
## 178 — Armour concepts in each world's design language, through Higgsfield

**Pending, blocked on 174**, the bodies the armour is drawn on. Belongs to **M4**, whose line names
"equippable tools, weapons and armour"; M6 gives armour a reason to exist. Joe, 3 October: *"record
tasks to use Higgsfield to create armor using the same design principles that can later be created in
the game and equipped to characters."*

**The principles already written down, and what each means for armour:**
- **Recognisable by colour and silhouette alone**, the Visual Bible's one rule. Each style must read at
  thumbnail size, before a texture resolves.
- **Each world's buildings are its armour's language** (Visual Bible, per world):
  - **Terran**: horizontal, maintained, repaired. Painted steel worn to bare metal at the edges,
    standard modular parts, mismatched repairs; the board says "standardized parts for easy repair".
  - **Martian**: vertical, slender, sealed and dusted. Light ceramic and composite plates on a pressure
    suit, gaskets and seal rings, ribbed inflatable padding, long narrow plates that stretch the line.
  - **Verdant**: grown, not built. No right angles, no fasteners; hardened heartwood-amber resin,
    bark-like layers, mother-of-pearl, light from within; amber first, cyan second. 174's second Elf B
    came back as exactly this by accident (`candidates/rejected/elf-B-try2.png` in 174's folder, while
    it exists).
  - **Grimhold**: braced against its own weight. Cast and riveted, thicker than it needs to be, squat,
    wide, worn by impact. The board adds spikes and clan glyphs; the Visual Bible says play the weight,
    not the dirt. For Joe to weigh.
- **Style follows the materials, not the wearer.** A finished item inherits its style from its
  components (design bible §5), and a crafted good is one `item_def` with a style tag, made by four
  per-race recipes (ADR-0008). So every piece comes in four styles and any race can wear any of them: a
  Martian in Grimhold plate is a legitimate thing to own. **Every style has to fit all eight bodies**,
  and that, not the drawing, is the hard part.
- **Heraldry is the faction's, not the race's** (Visual Bible): one mark and one colour, worn by both
  its races. The human and Martian boards carry a Humanity United mark; Tusk and Thorn has none, since
  the elf board's stag and the orc board's skull both predate the name.
- **Everything is player-made** (design bible §5). Every piece needs a recipe, and early tiers have to
  be makeable from one world's materials (ADR-0008).

**Proposed rounds**, reusing `generate.py`'s style and pose blocks so the armour matches the bodies:
1. **One full tier-1 set per style on the baseline human**, front view: four images. Joe picks and
   iterates.
2. **Each chosen style on all eight bodies**, with 174's final front views as references: thirty-two
   images, about 64 credits. This is the fit test, and the Martian and the orc are where it fails. Every
   body wears the same plain skin-tight suit (174), so the armour is drawn over that.
3. **Each piece alone**, front, side and back, on a plain background: what Tripo needs to make a
   separate mesh, for 179 to fit to each body.

**Open, for Joe before round 1:**
- **The slots**: head, torso, arms, hands, legs, feet? Nothing defines them. Round 1 can draw full sets
  and be cut into pieces once slots exist.
- **The tiers**: how many, and their names.
- **The style of a high-tier piece**, whose recipe needs all four worlds. ADR-0008 says per-race recipe
  variants; the Capital's architecture, four traditions solving one building together, suggests a
  fusion style. Neither is decided.
- **Whether `condition` shows.** An item at 30% could look it.

## 179 — Armour a character can craft and wear

**Pending, blocked on 178 and 177.** Belongs to **M4**. The equipment design it was also blocked on is
193, built 16 October: armour goes in Head, Body and Legs slots, one per hit zone.
Recorded so 178 is drawn against what armour has to become, not as a plan.

Known, from documents already written:
- **The category exists and nothing else does.** `armor` is in the design bible's taxonomy (not
  stackable, carries `condition`) and `armorcrafting` is a named skill, not seeded (101). There are no
  armour items or recipes (verified: nothing under `data/`).
- **Death drops it.** Unmarked items drop, armour included; at 0% condition an item is destroyed
  instead (112).
- **Thirty-two fits per piece**: four styles across eight bodies. Authoring each by hand is the honest
  cost; refitting one mesh per style to each body in Blender through the MCP, scripted with surface
  deform or shrinkwrap, is the version a solo project can afford. Either way the body must hide where
  armour covers it, or it pokes through.
- **Armour goes over the suit.** Since Joe's change on 3 October, every body wears the same plain
  skin-tight suit (174). That is nearly the body's own surface, which is the easiest thing there is to
  fit over.

## 180 — The Humanoid man, modelled in Blender from the sheets

**Set aside 4 October, at Joe's word, for a Tripo model of the same man; that model's route is the last
section below.** Joe: *"What I was making in HumanoidMale.blend was something I wanted to scratch and
start over with using the new skills you are running now - what exists in that blend is pretty awful. I
would rather go with the new tripo results."* This mesh's files are retired under Joe's `_Old` names, and
its generator now writes under them. The method and lessons below stay as the record of what was tried.
Belongs to **M7**. Joe, 3
October: *"Using Blender, can you create a 3D model of the human male character using the sheets you
helped generate? It should represent the character as close to the images as possible, and be created
in a way that fits the standard for video games, and make it ready to rig and animate in future
tasks."* Higgsfield also offers Tripo and Meshy image-to-3D; neither was used, because the brief was
Blender.

**Regenerate it** (about 50 seconds):

```
blender --factory-startup --background --python-exit-code 1 --python tools/characters/humanoid_male.py -- [--stage cage|fit|texture|full] [--check-only]
```

Since 4 October it writes `HumanoidMale_Old` everywhere the list below says `HumanoidMale`, so it cannot
overwrite the Tripo model. The list is where it wrote on 3 October:
- `client/RawContent/Characters/HumanoidMale/`: `HumanoidMale.fbx`, `T_HumanoidMale_BaseColor.png`
  (2048², sRGB) and `HumanoidMale_joints.json`. These are still there, read by nothing, until 175 exports
  the Tripo model to the same folder.
- `D:/Documents/SpaceMMOAssets/Blender/Characters/`: `HumanoidMale.blend` and `HumanoidMale_renders/`,
  renamed `HumanoidMale_Old.blend`, `HumanoidMale_Old.blend1` and `HumanoidMale_Old_renders/` on 4
  October. The `.blend1` is the build's own save. The `.blend` holds Joe's work in it from the morning of
  the 4th, saved at 10:46, which he set aside with it.
  - The renders show the model beside each sheet from that sheet's own camera
    (`HumanoidMale_vs_sheets.png`), plus two three-quarter views, the head, and a silhouette diff per
    sheet.
- The four sheets in `CharacterImages/Humanoid-Male/` are the source. Every cross-section is measured
  off them at build time; the script holds only the choices the images cannot make.

**What it is:** one closed quad mesh of 5,532 faces (11,064 triangles in engine), exactly symmetric and
1.793 m tall. Its soles are at z=0, it faces -Y, and it has one material (`MAT_HumanoidMale`) and one
texture.

**The method**, in `tools/characters/`: `sheet_measure.py`, `character_build.py`,
`character_texture.py` and `character_finish.py`, with `humanoid_male.py` as this character's config.
The other seven characters need only their own config.
1. **Measure.**
   - Each sheet is segmented: a pixel is figure if it is far from the background's colour, or clearly
     warmer (skin is as bright as the grey, but warm).
   - Each sheet is registered by its own figure: soles at 0, head at 1.80 m. The four agree within
     0.3%.
   - Landmarks come off the silhouettes: crotch 0.786, armpit 1.264, shoulder 1.418 and neck 1.560,
     plus the arm axes, the leg centrelines, and the wrist where the skin starts.
2. **A designed quad cage**, with rings either side of every joint:
   - a 24-sided tube for torso, neck and head, closed by a 6×6 grid on the crown;
   - a 12-sided tube per arm, let into a 2×4 hole in the torso's side;
   - a palm with four 4-sided fingers off the knuckle ring, and a thumb out of mid-palm;
   - a 14-sided tube per leg, split off the bottom ring at the crotch and closed by a 4×3 grid sole.
3. **One level of Catmull-Clark subdivision, then every vertex fitted** onto its part's measured
   cross-section (a superellipse per height). Parts blend at junctions by per-vertex weights, which the
   subdivision interpolates.
4. **A silhouette snap.**
   - The model's outline is rendered from each sheet's camera.
   - The vertices on the outline move by the measured error at their row.
   - Three passes converge (17, then 11, then 6 mm), and the result is mirrored exactly.
5. **Seams marked on the cage**, which survive the subdivision. Then an angle-based unwrap: 20
   islands, with the head at 1.6 times the texel density and the hands at 1.3.
6. **The texture projected from the four sheets.** Each texel is weighted by whether that sheet could
   see it, baked as the direct light of one sun lamp per sheet direction.

**Checks.** The build refuses to save on any failure (`character_finish.run_checks`):

| Check | Built | Limit |
|---|---|---|
| one piece / closed / manifold / genus 0 | 1 / 0 / 0 / 2 | 1 / 0 / 0 / 2 |
| triangles and n-gons | 0 | 0 |
| triangles in engine | 11,064 | ≤ 16,000 |
| height | 1.793 m | 1.788–1.802 |
| worst mirror partner | 0.000 mm | ≤ 0.1 |
| UV corners outside the square / coverage | 0 / 0.61 | 0 / ≥ 0.5 |
| texels no sheet saw well | 17% | ≤ 25% |
| silhouette IoU, front / back / left / right | 0.917 / 0.948 / 0.959 / 0.958 | 0.90 / 0.93 / 0.94 / 0.94 |

The exported FBX was re-imported into a fresh Blender and gave back the same mesh: 5,534 vertices,
5,532 faces, the UV map, the material, the texture by relative path, and the same bounds at scale 1.

**Where it departs from the sheets, deliberately:**
- **The feet point straight ahead.** The sheets splay them about 12°, which is most of the front
  IoU's shortfall, and a rig wants them forward.
- **The two side sheets disagree about the head.** The right sheet's head sits 2.3 cm further back over
  the hips than the left's.
  - The geometry takes the average, so each side view is about 1.1 cm off.
  - Each sheet's projection is shifted by its own offset; otherwise the ears land 2.3 cm apart.
- **The hands are designed, not traced**: a palm, four fingers and a thumb, sized off the measured
  hand. Their outline in the front sheet matches within about a centimetre, and the palms face the
  thighs, as the side sheets show.
- **The hair is a smooth shell** that carries the sheets' tufts in its texture. The tallest tuft is
  why the height is 1.793 and not 1.80.
- **The arms are as drawn.** Shoulder to wrist is 0.44 m, short against anatomy, but the sheets are
  the brief.

**Learned, each at a cost:**
- **Blender 5.2's POSITION bake sums its samples**, where every other bake averages them.
  - At 4 samples every position came back four times too far out. Every texel then projected off the
    sheets, and the texture silently fell back to flat colour (99% fallback).
  - Measured on a unit cube at x=2: 1 sample gives x 1.5..2.5, 2 gives 3..5, 4 gives 6..10.
  - It is baked at one sample now, and a guard refuses to continue if the baked positions do not fit
    the mesh's bounds.
- **`node is tex` is False for the same node.** Blender hands back a fresh Python wrapper each time
  (objects happen to be cached, nodes are not), so "select only this node" deselected everything and
  the bake found no target. Compare Blender structs with `==`.
- **Snapping every vertex that faces a sheet onto that sheet's outline builds the visual hull**, which
  is a box. The snap moves only the outline, by the measured error.
- **One ellipse round both hips is wrong in the crotch's notch.** It threw inner-thigh vertices out to
  the hip's outline. The torso lets go of the surface over the last 6 cm above the crotch.
- **At the neck's height, the side views' front edge is the chin.** Modelling that edge as neck made a
  slab; pushing it back too far cut the chin off and made the mouth read as a muzzle.

**Not verified by anything automated:**
- **Importing into Unreal.** The FBX needs Convert Scene Unit on import (the greybox skill's
  `unreal.md`), or it arrives at a hundredth of its size.
- **Deformation under a rig**, which waits on 175.
- **The look under the game's lighting**, and the face at close range: it has about 160 by 200 texels.
- **No LODs and no normal map.** All the detail is in the base colour.

**How it would fail:**
- **It arrives at 1/100th or 100 times its size**: Convert Scene Unit was off on import.
- **It faces the wrong way in game**: the pawn's `CharacterMeshRotation`. A mesh facing -Y in Blender
  wants yaw -90.
- **It is untextured in Unreal**: the texture lost its relative path. It sits beside the FBX.
- **A line round the collar or down the back of the head**: those are UV seams.
- **A sheet's colour where it does not belong** (a hand's on the hip, a face on a cheek): one of the
  texture's region rules is off.

### The route from the four views, set 4 October

Joe brought the four views to `/3d-production-routing` on 4 October. What they have to become is this
man rigged, animated and worn in game (175, 176, 177); the open question was which mesh carries him
there. Live that day: Blender 5.2.2 with the MCP connected and Auto-Rig Pro enabled; the Higgsfield CLI
1.1.26, signed in on the starter plan with 121 credits; no fal key; the Unreal MCP refused to connect
because the editor was not running.

**Joe had already run Tripo through Higgsfield that morning, three times, and neither multiview run was
the test 174 asks for.** Tripo reads its four slots as front, left, back, right:

| Job, 4 October | Mode | What went in each slot | Credits |
|---|---|---|---|
| `3a812313` 10:48 | multiview | back, front, left, right: filename order, three slots wrong | 10.5 |
| `66015934` 10:51 | multiview | front, left, **right**, **front**: no back, and the front twice | 10.5 |
| `06f6a85f` 11:11 | single image | front | 10.5 |

- Every input was identified by matching it against the four sheets. Each matches its own view about
  ten times more closely than any other, and the 11:11 input is byte-identical to the 10:51 front.
- The results are in `docs/wip/180-humanoid-male/tripo-2026-10-04/` (git-ignored), named as Higgsfield
  serves them.
- **They are FBX, not glTF.** Tripo returns FBX when asked for quads; Higgsfield still names the file
  `.glb` and serves it as `model/gltf-binary`. Blender's glTF importer then fails with "Bad glTF: json
  error: utf-8", which reads like a corrupt download and is not one.

**Measured against the sheets** with `tools/characters/compare_to_sheets.py`. It calls the build's own
silhouette function, and gives 180 exactly the IoU its checks recorded:

| | IoU front / left / back / right | Triangles | Pieces | Non-manifold edges |
|---|---|---|---|---|
| 180 | 0.917 / 0.959 / 0.948 / 0.958 | 11,064 | 1 | 0 |
| Tripo, single image | 0.883 / 0.822 / 0.901 / 0.812 | 93,940 | 9 | 115 |
| Tripo, front twice | 0.909 / 0.319 / 0.891 / 0.309 | 93,051 | 7 | 49 |
| Tripo, filename order | 0.531 / 0.247 / 0.547 / 0.243 | 93,330 | 6 | 16 |

- The filename-order run is twisted at the waist, and the front-twice run has a forearm floating behind
  its back. Both are what 174 predicted for views in the wrong slots.
- **180 wins everything a rig needs**: one closed, symmetric piece within budget, built round its
  joints. Each Tripo export is about 47,000 quads with no flow round any joint, nearly six times 180's
  16,000-triangle limit. Of the two silhouette scores, 180's comes partly from being fitted to these
  outlines.
- **Tripo wins the head, and only the head.** In clay (`compare-2026-10-04/heads_grid.png`), 180's head
  is a smooth blob: no nose, brow or ears, with every feature painted on. Tripo's heads have all three,
  plus the collar and real volume in the hair.
  - The single-image face is somebody younger and rounder.
  - The front-twice run, which did see the front and the left, is the nearest of the three to the
    sheet's man.
- Also visible in 180's three-quarter renders: a dark smear down the right cheek and jaw, and a light
  patch inside one boot. Those are the 17% of texels no sheet saw well.

**The route as first set**, before Joe's choice below: keep 180's topology, and take only the head's
shape and the sheets' missing detail from Tripo. Its step 1 was one multiview run with the slots in
order, done when `compare_to_sheets.py` gave every view IoU 0.90 or more, the body was one piece with no
loose limb, and Joe liked the face.

- **The four uploads are still on the account**, so a re-run needs nothing uploaded, and
  `higgsfield generate cost` prices it from these IDs:
  - front `59327ae2-9226-4ad5-a0fc-e38175354653`, left `0fc180c0-9acc-446c-bbe7-cd51ef8492c8`;
  - back `8ebdc709-0f51-47d4-8e05-33c6fe2ae244`, right `be8400b5-b8fd-4ed8-8b72-b1eb5a3e6865`.
  - Quads at standard quality cost 10.5 credits, detailed geometry 16.5, and detailed geometry and
    texture 19.5.
- **If a run fails, the faulty view is what to redo (174)**, not the Tripo settings.

**Step 1, made 4 October with detailed geometry at Joe's choice: job `0667a6a5`, 16.5 credits billed as
estimated, 104.5 left.** The job's record shows its slots as front, left, back, right. The result is
`tripo-2026-10-04/hf_20261004_172142_0667a6a5-7403-4702-9630-642379e92e51.glb`, an FBX again, and it is
scored in `compare-2026-10-04-ordered/`:

| | IoU front / left / back / right | Triangles | Pieces |
|---|---|---|---|
| 180 | 0.917 / 0.959 / 0.948 / 0.958 | 11,064 | 1 |
| Tripo, slots in order, detailed | 0.918 / 0.888 / 0.938 / 0.882 | 94,628 | 1, and two specks |

Against the bar set before it ran:
- **Front and back pass; both sides miss 0.90, by one and two points.** The model sits evenly outside
  the sheets' outline, with no lean and nothing missing.
  - Measured as area outside, then area inside, per unit of the sheet's perimeter: front 5.9 / 1.4 mm,
    left 7.9 / 2.5, back 4.5 / 0.9, right 7.6 / 3.6.
  - 180, the same way: 3.0 / 4.1, 2.1 / 1.5, 1.2 / 3.2, 1.5 / 2.3.
- **One body, plus two specks of 7 and 17 vertices** a few millimetres across, beside the right hand at
  about 1 m. All 32 of its non-manifold edges are there, and nothing else is loose.
- **The face is Joe's to judge**, in `compare-2026-10-04-ordered/heads_grid.png`, second row.
  - In clay it has the nose, brow, lips and ears 180's head lacks.
  - Its texture gives him blue eyes ringed in orange-red, far stronger than the sheet's, and hair darker
    and smoother than the sheet's tufts. Both came with the model Joe chose next.

### Joe's choice: the Tripo model, 4 October

Joe, shown the run above, chose it over 180's mesh outright (his words are at the top of this task). The
first route's head transplant and its bake onto 180's UVs went with that.

**The new source file**, made by `tools/characters/tripo_to_blend.py`, which is 175's steps 1, 3 and 4:

```
blender --factory-startup --background --python-exit-code 1 --python tools/characters/tripo_to_blend.py -- --model D:/Documents/SpaceMMOAssets/FBX/Characters/HumanoidMale_Tripo.fbx --name HumanoidMale --height 1.80 --yaw -90 --sheets "D:/Documents/SpaceMMOAssets/CharacterImages/Humanoid-Male/humanoid-male-%s.png" [--force]
```

- `D:/Documents/SpaceMMOAssets/FBX/Characters/HumanoidMale_Tripo.fbx`: the run byte for byte, under its
  real extension.
- `D:/Documents/SpaceMMOAssets/Blender/Characters/HumanoidMale.blend` holds:
  - `HumanoidMale`: one closed piece, 47,307 vertices and 94,610 triangles, 1.80 m tall with its soles
    at z=0, facing -Y, origin under the pelvis, scale 1. Its IoU is the run's, above.
  - `HumanoidMale_TripoSource`: the import as it came, in a `Source` collection the view layer excludes.
  - `MAT_HumanoidMale`, with Tripo's four 2048² maps packed: `T_HumanoidMale_BaseColor` (sRGB), and
    `_Metallic`, `_Roughness` and `_Normal` (Non-Color).
- The script deleted the two specks and closed the three holes they left, of 3, 4 and 5 edges.
  - It refuses to save over an existing file without `--force`; that was checked by running it without.
  - It refuses to save at all if the mean IoU is under 0.8, which is what a wrong `--yaw` or a scrambled
    run scores.
- Reopened and checked: the collections, the packed textures, the transform, and renders in
  `HumanoidMale_renders/` (a three-quarter view, and the right hand where the holes were).
- **The fingers are separate along most of their length**, webbed near the knuckles, and the thumb is
  free, so finger bones can work.

**The route now:**

| Step | Task | Skill | Done when |
|---|---|---|---|
| 1. Ordered multiview run | 180 | `higgsfield-workflow` | Done 4 October |
| 2. Source .blend from the export | 175, steps 1, 3, 4 | — | Done 4 October |
| 3. Game mesh budget | 175, step 2 | `materials-to-game` | Done 4 October: the whole mesh |
| 4. Rig and skin, UE5 mannequin names | 175, step 5 | `blender-game-animation` | Rigged and skinned 4 October; export pending (175) |
| 5. Clips | 176 | `blender-game-animation` | Jump start done and playtested 4 October; the rest pending |
| 6. Into Unreal | 177 | `game-animation-integration` | Done 4 October: drawn at scale 1.000, on `ABP_Human` |
| 7. In game | 177 | `gameplay-visual-review` | Joe's playtest of the body, pending |

- **Step 3: Tripo's mesh whole is LOD0, and Unreal builds the LODs.** Joe chose it on 4 October. The
  human the game draws today (`human` in `HumanCharacterRiggedARP_Old.blend`) is 49,826 triangles; this
  one is 94,610, so LOD1 at half lands on today's budget.
  - Tripo's even quads deform better than what a decimation leaves.
  - Weights move to a lighter mesh later with a Data Transfer modifier, so the choice closes nothing off.
- **The eyes were cleaned up on 4 October, at Joe's request**, by `tools/characters/clean_eyes.py`:
  - **Tripo's texture had an orange-red ring round both eyes, and two different irises**: a dark grey
    wedge sitting off-centre in his right eye, blue in his left, so he looked walleyed. The sheet's man
    has matching grey irises and plain skin round them.
  - The ring is pulled back to the skin just outside it, keeping a soft shadow. Both irises are
    repainted the same grey (pupil, darker rim, one catchlight), centred in the almond-shaped openings
    the texture had: 23.2 × 7.1 mm and 20.5 × 6.8 mm, an iris radius of 4.5 mm.
  - 6,351 texels changed, 0.15% of the texture: 174 and 148 painted in the two eyes, 1,843 and 1,754 of
    ring pulled back, 2,488 carried into the gutters. Tripo's original is kept as
    `T_HumanoidMale_BaseColor_Tripo` on the hidden source object, and the script always starts from it.
    Re-run on a copy of the .blend, it reproduces the shipped PNG to the texel.
  - **The face has about one texel per square millimetre**, since Tripo spreads one 2048 texture over
    the whole body. An eye is about 200 texels, and every painted edge is at least a texel wide, or it
    comes out as saw-teeth.
  - **Its first run painted from a black copy and saved it.** A new Blender image packs what it was
    generated as unless told its pixels changed. The file was restored from a copy taken before the run.
    The script now refuses to save if the copy differs from the source, if the texture reads as black, or
    if an opening measures like no eye, and those refusals were checked against a blackened texture.
  - Two thin light slivers remain where texture islands meet, at one inner corner and one upper lid,
    about a millimetre each.
  - **Tripo's white runs a little past the openings**, and shows as a light line under the eyes in a
    close-up. In Joe's first playtest at the Capital's night the whites also read as lit from inside
    (177); with the lighting off they look fine, so that part was the light (181). Four more versions
    were tried that day, each compared up close against this one, and all four were dropped:
    - stopping the paint short of the lower lid uncovered more of Tripo's white;
    - recolouring the bright texels outside the opening left a dotted ring;
    - fading into a lid tone past the edge drew a dark outline with the white inside it;
    - darker whites, 0.76 against 0.86, with shadow from both lids, left Tripo's own white as a bright
      rim round them (`HumanoidMale_eyes_kept_vs_darker.png`, kept above, darker below).

    At a texel a millimetre, any edge painted near the opening shows. What would fix it is more texels on
    the face, not more paint (177 lists the ways).
- **Into Unreal, check the normal map's green channel** before trusting its shading. Unreal expects
  DirectX's convention, green down; glTF tools write OpenGL's, green up. The texture's Flip Green Channel
  setting converts one to the other.
- **This man is the one body 177's gameplay questions do not block.** At 1.80 m, the human's capsule
  and eye height already fit him. He can replace `HumanCharacterRigged`, which still runs at a scale of
  1.836 (175), with a config change and no new capsule.

**How the route would fail:**
- **A multiview run that is twisted, mirrored or has a spare limb**: check the slot order before
  anything else. All three faults came from the slot order on 4 October.
- **A Tripo file that will not import**: it is FBX named `.glb`. `compare_to_sheets.py` reads the
  bytes, not the name.
- **A Tripo score far below the morning's**: check the front render in `views_grid.png` shows a face.
  The harness assumes Tripo exports face +X (yaw -90), and that held for both runs that saw the front.
- **Renders missing from the output folder while the scores look right**: an output path that was
  relative. Blender writes a relative image path under the root of C:, not the working directory, and
  reads it back from there. `compare_to_sheets.py`, `tripo_to_blend.py` and `humanoid_male.py` all make
  their paths absolute; it cost the first comparison run all its images.
- **Bumps that shade inside out in Unreal**: the normal map's green channel convention, above.

## 181 — Characters read dark and brown at night

**Done, 4 October: the ambient light is 6 lux, Joe's choice (the end of this task).** Belongs to **M7**.
Found in Joe's first playtest of the Humanoid man at the Capital at night, 4 October (177): his face dark
and blotchy brown, the whites of his eyes bright against it, his hands pale.

**The darkness is the light.** What was ruled out, and how:
- **The colour map.** `ShowFlag.Lighting 0` draws it with no light at all. Joe: *"it looks fine with
  ShowFlag.Lighting 0, so it must be the light."* That flag shows the colour map alone, though: the ragged
  hairline, the cuffs and the blotches in side light were his normal map, which it hides (177).
- **The import.** Colour is sRGB, the other maps linear, the normal map's green flipped, and the material
  instance wears all four maps (177).
- **The same textures reproduce the look under the wrong light.** A Cycles render with a dark sky, a warm
  lamp behind and above him and a bright floor gives every feature of the screenshot
  (`HumanoidMale_renders/HumanoidMale_day_night.png`, in the assets folder). That night was set up by
  eye, not from the Capital's numbers.

**What lights a character today**, all spawned by `USpaceMMOWorldSubsystem` and all live console
variables, read from its source:

| Light | Value | Console variable |
|---|---|---|
| Key, directional | 25 lux, with shadows | `SpaceMMO.KeyLight`, `SpaceMMO.KeyShadows` |
| Fill, directional, lighting the side facing away from the key | 6 lux | `SpaceMMO.FillLight` |
| Sky light, from everywhere | 2 lux in the source; 6 from `DefaultEngine.ini` since 4 October | `SpaceMMO.Ambient` |
| Exposure, manual (auto-exposure is off in `DefaultEngine.ini`) | 8 stops | `SpaceMMO.Exposure` |

How much of each reaches a face at the Capital at night, and what Borlash's own lamps add, has not been
measured.

**First, an experiment that costs one playtest and no code.** At the Capital at night, beside the
character, raise `SpaceMMO.Ambient` from 2 in steps (4, then 8), then `SpaceMMO.FillLight`, and watch the
face, the ground and the buildings together. These lights are shared with the world, so the question is
whether any value fixes the face before the night stops looking like night.

**Then Joe chooses:**
- **More of the world's light:** one number in the source, and the night gets brighter for everything.
- **A light for characters only:** each character carries a dim fill on a lighting channel of its own,
  as many third-person games do, so the world is unchanged. It changes how every character looks, so Joe
  sees it before it is settled.

**Joe ran it on 4 October.** The log has `SpaceMMO.Ambient 4`, then `8`; the fill stayed 6. *"That looks
much much better"* at 8, and then *"I like the ambient light at 6 better than at 8."*

**Done: the ambient is 6**, as `SpaceMMO.Ambient=6` under `[ConsoleVariables]` in `DefaultEngine.ini`.
That needed no code change, and so no server re-cook.
- The source still starts it at 2, and the ini wins. Read in the engine first: a variable a module
  registers after the ini has set it takes the ini's value (`ConsoleManager.cpp`, `ECVF_CreatedFromIni`),
  unless it is a cheat variable, which this is not.
- A commandlet read it back as 6.0.
- The light for characters only was not needed.
- Joe's playtest after the editor restarted, with the Humanoid man's flat normal (177): *"Looks great
  now."*

## 182 — The Martian, elf and orc men, the Humanoid man's way

**In progress: all three bodies are modelled, rigged and drawn in game as their races, and other players
run and face as they do: Joe's two-client retest, 5 October, "it's working perfect now". Left: a blueprint
per race for each race's own jump (176), and 177's capsule and women's bodies.** Belongs to **M7**. Joe,
4 October: *"proceed to
get characters for the other races modelled, animated, and imported into the game in the same fashion we
just did for the human male (utilize the higgsfield connection and our skills). For now, let's just do the
male for each race."* This is 175, 176 and 177 for three more bodies, by the route 180 recorded for the
Humanoid man, so each step's details live there; this task holds what is particular to these three.

**"The same fashion"** is taken to mean every body on `SK_Mannequin`, as Joe chose for the Humanoid man.
That settles 175's open question, one skeleton per body or one for all, for these three.

| Body | Race (`EBackendRace`) | Height (175) | Views |
|---|---|---|---|
| `MartianMale` | `Martian` | 2.15 m | `CharacterImages/Martian-Male/martian-male-*.png` |
| `SpaceElfMale` | `SpaceElf` | 2.15 m | `CharacterImages/SpaceElf-Male/elf-male-*.png` |
| `SpaceOrcMale` | `SpaceOrc` | 2.35 m | `CharacterImages/SpaceOrc-Male/orc-male-*.png` |

### The Tripo runs, 4 October

- **The views were checked first**, in a contact sheet in Tripo's slot order: every `left` view faces the
  image's left edge (174), and each set agrees with itself. The orc's arms hang close to his torso, which
  Tripo can fuse.
- **Uploaded and run through Higgsfield**, `tripo_h3_1_multiview_to_3d` with `--quad true
  --geometry_quality detailed`, the Humanoid man's settings, slots filled by name: front, left, back,
  right. The upload IDs are in `D:/Documents/SpaceMMOAssets/Tripo/2026-10-04/uploads.tsv`.
- 16.5 credits each, priced first and billed as priced: 104.5 before, 55 after.

| Body | Job |
|---|---|
| `MartianMale` | `cc84205a-3ffd-4c9e-852c-e56c79da4185` |
| `SpaceElfMale` | `abe555cb-c60e-4e6b-8700-f0a528a34268` |
| `SpaceOrcMale` | `18d27265-045d-40c7-b263-82e0f736c915` |

- **The CLI waits on its input if the input is left open.** The first submissions, from a background shell,
  sat for six minutes with no job created and nothing billed, and were stopped. Run with `< /dev/null`,
  each returned its job ID in two seconds.
- Each result was FBX named `.glb`, as before, and is kept as `FBX/Characters/<body>_Tripo.fbx`.

### Against the sheets, and into Blender

Scored by `compare_to_sheets.py` into `Tripo/2026-10-04/compare-<body>/`:

| Body | IoU front / left / back / right | Triangles |
|---|---|---|
| `SpaceElfMale` | 0.910 / 0.861 / 0.918 / 0.853 | 95,008 |
| `SpaceOrcMale` | 0.942 / 0.918 / 0.933 / **0.731** | 93,580 |
| `MartianMale` | **0.828 / 0.765 / 0.802 / 0.768** | 92,344 |

- **The orc's right view is the sheet's fault, not the model's.** In his right sheet the figure is drawn
  larger and lower than in the other three, about 90 px at the feet; the model fits all four the same.
- **The Martian's numbers are the measurer's.** The sheets' figure mask finds the figure by colour against
  a pale background, and his pale skin and white hair are lost from it (red in
  `compare-MartianMale/MartianMale_Tripo_silhouette_front.png`), so his model is marked down for having a
  head and hands. By eye every view matches.
- **It also crashed on him first.** `sheet_measure` calls any warm colour skin, so his terracotta suit read
  as skin from shoulder to fingertip and left nothing to fit an arm through. The arm fit now falls back to
  the whole arm and says so (`wrist_from_skin`).
- The faces, in each `heads_grid.png`, are Joe's to judge. The Martian's eyes are rimmed red, as the
  Humanoid man's were before 180's cleanup; that may be the Visual Bible's pallor, and is left alone.

**Into Blender with `tripo_to_blend.py`**, as `Blender/Characters/<body>.blend`, the elf and the orc through
its IoU gate and the Martian without it, for the reason above.
- Each is one piece: the elf's 13 were specks round his head, the orc's round his waist seam, the Martian's
  at his boots.
- **Closing the holes left two faults, both fixed in the script.**
  - A closed hole's new faces had no UVs, so each sampled the texture's corner: an off-colour speck. Their
    corners now take UVs from the faces round them, and no corner on any of the three is left at (0, 0).
  - Openings wider than 16 edges were left open: behind the elf's ear, the orc's ear and his waist seam,
    the Martian's boot. `--max-hole 48` closes them. Where specks had overlapped, a fill only closes part:
    the orc's waist seam keeps two nicks a centimetre or so across, which read as part of the seam at 45 cm.

### Rigged, skinned and given the jump start, 4-5 October

In Joe's Blender through the MCP, by `tools/characters/rig_character.py`, which is 175's hand-run steps
written down: Smart, six spine and two neck bones, match, pseudo-voxel bind, 175's two weight corrections,
checks, pose tests, the jump start, export. His own session was saved aside first.

**The markers are measured, by `tools/characters/measure_landmarks.py`**, from exact cross-sections of the
mesh, not bands of vertices: Tripo's edges are 5-8 mm, so a thin band shows false gaps inside the torso at
nearly every height. What is judgement in it was set on the Humanoid man, whose markers were placed by hand
and proved by posing: measured the same way he comes back within 1.5 cm of every one of them.
- **The wrist took three tries, and the record of why matters.**
  - The slice's middle fell just outside the Martian's thin wrist in the front view, and detection stopped
    with "marker out of mesh". The marker is now centred in the arm's section.
  - Slices beside the elf's hips took in his thighs and put his wrist in his palm, and finger detection
    failed. Only points near the arm's axis count now.
  - The orc's forearm is wider than his elbow, so the arm's narrowest point was his elbow. **The wrist is
    now found by colour**: the cuff's edge, where the sleeve's colour gives way to the hand's. On the
    Humanoid man that is within 1.2 cm of his hand-placed wrist.
- Every marker was drawn on its body and looked at before rigging (`Tripo/2026-10-04/markers/`).
- **Auto-Rig Pro's detection reports FINISHED when it fails**, leaving a half-made rig; only its log says
  `Error during detection? True`, and `smart()` now returns that as `failed`.
- **The bone positions it leaves are in the rig's space.** It appends its 1.84 m rig and scales the object
  to the body (1.1689 for the Martian); matching applies that scale, so the weight corrections, run after
  it, read world positions. Checked: rig and body at identity.

| Body | Bones (deforming) | Armpit, torso edge | Weights moved: flank / medial | Checks |
|---|---|---|---|---|
| `MartianMale` | 355 (71) | 1.588, 0.186 m | 221.6 / 86.2 | all weighted, ≤ 8, sums 1 |
| `SpaceElfMale` | 355 (71) | 1.536, 0.203 m | 200.7 / 112.1 | all weighted, ≤ 8, sums 1 |
| `SpaceOrcMale` | 355 (71) | 1.540, 0.369 m | 259.2 / 193.8 | all weighted, ≤ 8, sums 1 |

- **Posed** (`Blender/Characters/<body>_renders/<body>_pose_tests.png`): T-pose, deep squat, stride and arms
  overhead, front and three-quarter. All three deform cleanly but overhead, which bulges at the shoulder as
  the Humanoid man's does (175's known limit). The flank below the armpit does not move with the arms in
  any of them. The orc's arms, close to his torso in the views, came free of it with nothing fused.
- **The jump start** is 176's, rebuilt on each rig: the same angles, with the hip and foot lifts scaled by
  root height over the Humanoid man's 0.92 m (1.326 Martian, 1.252 elf, 1.178 orc). Key poses in
  `<body>_jumpstart_keyposes.png`; the orc's arm swing clears his chest and belly.
- **Exported** with 175's settings to `client/RawContent/Characters/<body>/`, with the four maps, and **read
  back by `tools/characters/verify_export.py`**: 71 bones, all of them `SK_Mannequin`'s; the height exact;
  16 keys at 30 a second; the root still. Pelvis ranges, for the clip importer: Martian 122.0-127.3 cm, elf
  115.2-120.2, orc 108.4-113.1.
  - **The Martian's first export was at 24 frames a second**, Blender's default in a new file, which plays
    the jump a third slower; the Humanoid man's file had been set to 30 by hand. `jump_start()` sets 30 now
    and `verify_export.py` fails anything else.
  - **The Martian was rigged twice.** His first rig used the wrist the second try found, 3.8 cm from where
    the cuff's colour puts it, so his file was made again from the Tripo export and rigged like the others.

**Their normal maps are not worn either, by their own evidence, not by the Humanoid man's.** By number they
are gentler on the face: mean deviation from flat 0.023-0.033 against his 0.077, measured on the texels each
region covers. Rendered under one hard side light without the map, with it and with its green flipped
(`<body>_renders/<body>_normal_map_off_on_flipped.png`), each draws his faults in a milder form all the
same: a scratched line under each cuff, a mark at the collar on the Martian, a seam along the orc's mohawk,
harsh creases at the eyes and lips. Without them all three are clean. So `ue_import_character.py` gives them
the engine's `FlatNormal` too (`FLAT_NORMAL_FOR`).

### Into Unreal, 5 October

With Joe's editor closed:
- **`SpaceMMOImportClips` takes rows that repoint nothing.** The three new jump starts are rows with no
  blueprint: which blueprint plays a body is the open question below. Rebuilt with the source engine,
  `Result: Succeeded`.
- **It imported all four jump starts**, `Result: OK`: each 16 keys at 30 a second and 72 bone tracks, the
  root still, the pelvis exactly as Blender read it. The Humanoid man's re-import came back byte for byte;
  `ABP_Human`, recompiled and re-saved with nothing repointed, was restored from git rather than committed
  as new bytes.
- **`ue_import_character.py` brought in the three bodies**, `Result: OK`. `SPACEMMO_CHARACTERS` limits a
  run to the bodies named, so the Humanoid man's assets were not re-saved.
  - Each is on `SK_Mannequin`, at its height by the bounds the pawn measures: 215.0, 215.0 and 235.0 cm.
  - Each has four LODs, from 59,690, 63,491 and 61,759 vertices down to 6,506, 6,943 and 6,835.
  - Each wears its own `MI_<body>`, with the flat normal, and has a physics asset.
  - Each jump start has its body as retarget source, and plays on it as authored: 72 bones over 16 keys
    move 0.00 cm.
  - Every save was checked on disk.

**Not done: drawing them in the game.** The pawn draws one `CharacterMesh` for everyone, and nothing tells it
a character's race. The client knows its own characters' races; the dedicated server knows each player's
character ID but not the race. So a body per race needs a race on the pawn, replicated to every client, a
body per race in config, and a server re-cook. It also needs Joe's decision on 177's questions. A 2.35 m orc
in today's 1.80 m capsule puts his head through ceilings and draws him taller than he collides. Making the
capsule and the camera follow the body changes the server's sweeps and 144's clearance rules.

**Joe's decisions, 5 October:**
- **Each race at its true height, with today's capsule and camera.** Collision, the server's sweeps and
  doorway clearance stay as they are; the orc's head may pass through low ceilings. A capsule and camera per
  race is left to 177.
- **A woman draws as her race's man** until her own body exists, so every character shows their race. The
  backend's character has no sex today (`FBackendCharacter` is an ID, a name and a race), so a body chosen
  by race is all the game can do anyway; a body per race and sex needs that field first.
- Commit and push this stage before the game's code.

### A body per race in the game, 5 October

- **The pawn draws its race's body.** `RaceBodies` in `DefaultGame.ini` gives a mesh and a drawn height per
  `EBackendRace` value. `BodyRace` is a replicated property on the pawn; until it is set, and for a race with
  no line, the pawn draws `CharacterMesh` as before. The drawn height scales the mesh only, and
  `CharacterHeightCentimetres` still sizes the capsule, so collision and the cameras are unchanged, as Joe
  chose. The log line now ends "collides as 180.0 cm".
- **The owning client says the race.** `ASpaceMMOPlayerController::ReportBodyRace`, every frame on the
  local controller, finds this character in the backend's list and calls `SetBodyRace`. The pawn ignores a
  race it already has or has already asked for; otherwise it sends `ServerSetBodyRace`, or sets it
  directly when it is the server. Every frame, because the list, the pawn and possession arrive in any
  order, and stepping out of a ship possesses a new pawn: the pattern that cost a playtest when input
  bindings were tied to one possession (CLAUDE.md, "When a fix is a class of bug").
- **The server takes the client's word.** A race is only how a body looks today. Anything a race decides in
  play must ask the backend, which knows; this does not.
- **Every race plays `ABP_Human`**, since every body is on `SK_Mannequin`. That includes the Humanoid man's
  jump start, which scales to each body through its retarget source. Each race's own jump start is
  imported but waits on a blueprint per race (176): a child of `ABP_Human` overriding the clip.
- **`SpaceMMO.ForceBodyRace N` draws every character on this machine as race N's body**, and -1 gives the
  real races back. It is the switch for seeing all four bodies without a character of each race. It
  changes only the drawing on the machine that sets it, never what the server replicates.

**Verified, 5 October:**
- **Two tests, `SpaceMMO.Character.*`.**
  - `EveryRaceTheServerSendsHasABody` takes the API's own `GET /world/races` capture, not a hand-written
    list. For each race it finds the body, loads it, checks it is on `SK_Mannequin`, and checks its bounds
    are the height config draws it at.
  - `ARaceWithoutABodyDrawsTheDefault` covers no race yet, an unknown race, and lookup by race rather than
    position.
- **Seen red for the right reasons.** With the elf's line commented out and the orc drawn at 230: "Space
  Elf has a body in DefaultGame.ini" and "Space Orc's body measures 235.0 cm and config draws it at 230.0"
  both failed. Restored, both green.
- **The full suite: 284 tests, 0 failures** (282 before, plus these two).
- **Headless**, `-game -nullrhi -SpawnCharacter`, with the backend at a dead port so nothing signs in as
  Joe, and `-ExecCmds="SpaceMMO.ForceBodyRace 3"`:
  - "configured as `SK_HumanoidMale` (no race yet)" at spawn, drawn at 180 cm;
  - then "configured as `SK_SpaceOrcMale` (race 3's body, forced by SpaceMMO.ForceBodyRace)" and "drawing
    as 'SK_SpaceOrcMale': authored 235.0 cm, scaled 1.000 to stand 235.0 cm; ... collides as 180.0 cm";
  - no animation, skeleton or mesh warning.
- **The dedicated server is re-cooked**, as `BodyRace` and its RPC change what client and server send
  each other. All four targets reported `Result: Succeeded` before the cook. The cook made 627 packages,
  `ExitCode=0`. The bodies are in the server's IoStore container (`UnrealPak <utoc> -List`), and
  `check-staged-server.ps1` passes. The server staged on 3 October predated even the Humanoid man; that
  went unnoticed only because a body was cosmetic then.
- **Not verified headless: replication.** A real race reaching the server and coming back to every client
  needs a signed-in character and two clients, which is Joe's playtest below.

**Joe's playtest** (restart the editor; for two players, the re-cooked dedicated server and `join.bat a`/`b`):
- **His own character draws as its race's body** a moment after it appears; the log says "race N's body".
- **`SpaceMMO.ForceBodyRace 1`, 2, 3 and 0** show the Martian, the elf, the orc and the Humanoid man in
  turn; -1 gives the real race back. Each walks, runs, sprints and jumps on `ABP_Human` without stretching.
- **Two players, different races:** each sees the other's race, not their own.
- **How it would fail:**
  - **Everyone still the Humanoid man:** the race never left the client. Look for "race N's body" in
    the log, and for "no race yet" staying put.
  - **The other player wrong, your own right:** the server never got it, or the staged server is the
    old one (`check-staged-server.ps1`).
  - **A body sunk into the ground or floating:** that body's origin is not at its feet. Each was exported
    with soles at zero, so this would be new.
  - **The orc's head through a doorway's top:** expected. Joe chose today's capsule for every race; 177
    holds the capsule-per-race question.

### Joe's two-client playtest, 5 October, and what it found

*"Each race looks great on it's own and works as expected when running one client"*, then, with two
clients on the dedicated server: *"Each client displays both characters as whatever race they have
selected"*, and *"Movement of the other player ... has a bit of a stutter and doesn't reflect the
character's position very accurately"*.

**1. The races: replication worked; the switch did not mean what it was used for.**
- **`ClientB.log` shows real races arriving.** B's own character drew as the Martian it is ("race 1's
  body"); when A's character appeared, B drew it with A's real race, 0.
- **Each client then set `SpaceMMO.ForceBodyRace`, which this task had built to redraw every character on
  the machine.** So each showed both players as its own choice, which looks exactly like a race that
  never replicated.
- **Now the switch plays your own character as the race, and sends it the way the real race goes.** It is
  read in `SetBodyRace` before anything is sent.
- **It also works with nobody signed in**: the controller reports "no race yet" rather than nothing, and
  the switch stands in for it.
- **Verified with three headless clients** (`scripts/rig-remote-drawing.ps1`). A was set to the orc and B
  to the Martian; C was left alone. A drew B as the Martian, B drew A as the orc, and C drew both as theirs.

**2. Other players' movement: the drawing trailed them, and caught up in lurches.**
- **How a client drew another player:** the newest state carried forward along its velocity, then
  `ReconcilePosition` blending toward that at 5 a second. Those are the ship's rules, with a 1 km snap.
  An exponential blend trails a moving target by its speed over the rate: 1.2 m behind a runner and 2.2 m
  behind a sprinter, and it slides on after every stop to catch up.
- **Measured, not argued.** Each client now logs a REMOTE: line a second for every other player: updates
  and their gaps, how far each moved the projection, how far the drawing was from it, how evenly it moved
  against the speed the server sent, and the biggest turn in a frame. `SpaceMMO.AutoWalk` walks a client's
  character by itself, and the rig runs three headless clients on the staged server, on port 7788.
- **What the server sends:** 21-25 states a second, not the 30 its tick suggests, 42-50 ms apart on average
  and up to 75 ms. Each moves the projection 2-4 cm on average and up to 27 cm.
- **The old blend, over 55 seconds of the walk:** the drawing was 244.9 cm from where the player was
  heading on average: 119 cm while running and 215 cm while sprinting, exactly speed over 5. After every
  stop its speed ran 1.5 m/s off the server's on average and 4.3 at worst. Its facing stepped with each
  update.
- **The fix, `FRemoteFollower`:** draw the newest state's projection exactly, and ease out only the jump each
  update makes against the last one's, at 10 a second. Facing eases toward the server's at 15 a second.
  `SpaceMMO.RemoteSmoothing 0` brings the old blend back for comparison.
- **Measured the same way:** 4.3 cm from the projection on average, 7.5 cm in the worst second; speed 0.15 m/s
  off the server's on average; facing at most 1.0 degree in a frame. Both ways show two single-frame spikes,
  and both are real jumps on the server: the first state moving the pawn onto the planet, and the walker
  landing.
- **The test, `SpaceMMO.Walk.RemotePlayerIsDrawnWhereTheyAre`,** streams the measured arrival pattern (30 a
  second, 40-75 ms late, a fixed seed) of a walker who stops a second in eight.
  - The old blend must trail by most of a metre. That is the control, 104 cm.
  - The follower must stay within 5 cm, 3.9, with no frame over 8 m/s off and 0.6 m/s on average, 1.70 and
    0.40.
  - **Its first version sent states perfectly evenly and passed with the follower's continuity removed.**
    Even arrival makes 0.15 cm jumps, so there was nothing to hide. Uneven arrival is what makes the jumps.
  - **Its second version failed the correct follower.** In the frame a stop arrives, the drawing rightly
    moved at the old speed, and was measured against the new one. A frame is now measured against the
    closer of the two speeds.
  - With continuity removed it fails as it should: 24 m/s in the worst frame, 1.24 on average.
- **Client suite: 285 tests, 0 failures.**

**Re-cooked the same day** (627 packages; `check-staged-server.ps1` passes), and the rig re-run on it: A as the
orc and B as the Martian each drew the other's race, and C drew both. The walker was drawn about 3 cm from the
projection on average, 5.9 cm in the worst second.

### Joe's second two-client playtest, 5 October: the glide and the facing

*"Characters display properly now in terms of race in multiple clients, and the animations are a bit less
laggy. They still seem to glide rather than show the full animations to the other player, and don't always
face the correct direction for the other player."*

**What the logs said.** Every client logs a DRAW: line a second for every character it draws, with the values
the animation blueprint reads and the body's facing. Paired by the second, B's own lines against A's lines for
B's copy (`ClientA.log`, `ClientB.log`):
- **Running:** B's own client read 6.00 m/s across the ground and 0.09 vertical. A's copy of him, the same
  seconds, read 0.92 across and ±5.93 vertical. The velocity was right, since 0.92² + 5.93² = 6.0², and it was
  measured against the wrong up. A walk played under a 6 m/s slide is the glide.
- **Standing:** B read 0.00 across and 0.08 vertical; A's copy read 0.08 across and 0.00 vertical. The same
  swap at rest.
- **Sideways:** B moved at -45 and -90 degrees from his facing; A's copy read 169 and 167. The body turns toward
  that direction, and it was measured in the wrong plane. That is the facing.
- **The up itself:** when B's character appeared, A logged "Character ready at (0.000, 0.000, 0.000) km, up
  V(X=-1.00, Y=-0.01, Z=-0.00)". At Borlash the ground's up is about (0.02, 0, 1), 89 degrees away.

**The cause.** Another player's copy draws and never simulates, and only simulating (`ResolveSurface`) works
out the ground. So the copy kept the up `BeginPlay` found where it began play: the system origin, before any
state had arrived. Ground speed, vertical speed and travel direction are all measured against that up, and so
is the body's turn toward travel.

**Ruled out:**
- **The replicated state.** Velocity, facing and on-the-ground arrived right; only the arithmetic on them was
  wrong.
- **Anything else the animation reads.** `ABP_Human` calls four functions on the pawn, read out of the asset:
  ground speed, move direction, vertical speed and `IsOnGround`. Three use the up; `IsOnGround` is the server's.
- **Ships.** Another player's ship draws its replicated position, rotation and velocity and nothing derived, so
  this fault has no sibling there. A different one does: 183.

**The fix.** `FollowServerState` sets the up each frame from where it draws the player, through `GroundNormalAt`:
`FPlanetTerrain::ResolveContact`'s normal on the nearest body, which is the call `ResolveSurface` takes it from.
Nothing new crosses the wire. The header's claim that all four values were "readable on a remote player's pawn
as well" was true of the velocity and not of the up it is read against; it now says how.

**DRAW lines** now name another player's copy, as "<no view target: SpaceMMOCharacterPawn_1>", since with two on
a client their lines could not be told apart. They also print the up, after GROUNDED or AIRBORNE.

**The test, `SpaceMMO.Walk.RemotePlayerRunsAndFacesAsTheyDo`,** drives the pawn rather than a function, because
inputs built by hand would have come with an up already in them:
- **The arrangement:** a game world whose planet is the Capital. The walker is the server's copy, walked by
  `ServerSendWalkInput` itself. The copy is a simulated proxy, begun at the origin as Joe's was, and is handed
  the walker's `NetState` each frame through the property, as replication writes it.
- **The legs:** at Borlash and a quarter of the way round, the walker runs forward, right and back, sprints,
  jumps and stands.
- **The assertions,** from half a second into each leg: the copy's ground and vertical speed are the walker's
  within 0.05 m/s, and its body is drawn within 2 degrees of the walker's. The walker must really move and
  really leave the ground, or every comparison is two people standing still agreeing.
- **With the fix:** every leg agrees within 0.001 m/s and 0.2 degrees.
- **With the one line removed, it fails 28 assertions, none of them the walker's.** At Borlash, running right,
  the copy read 2.07 m/s across and -5.63 vertical, and its body was drawn 133.9 degrees from the walker's. A
  quarter of the way round, sprinting read 4.74 across and 9.71 vertical.
- **Its first run passed in a different arrangement from Joe's.** A world with no game mode begins play for no
  actor, so neither pawn ran `BeginPlay`, and the copy kept the class default up, (0, 0, 1), rather than the
  origin's. Wrong by 17 degrees at Borlash, so it would still have failed, but not as Joe's did. The test now
  begins play for both by hand, and the copy logs Joe's line: "Character ready at (0.000, 0.000, 0.000) km, up
  V(X=-1.00, ...)".

**Verified:**
- **Client suite:** 286 tests, 0 failures.
- **Re-cooked:** all four targets `Result: Succeeded`, then 618 of 627 packages cooked, `ExitCode=0`.
  `check-staged-server.ps1` passes.
- **The rig on it** (`scripts/rig-remote-drawing.ps1 -Seconds 90`), with `scripts/compare-remote-draw.py` pairing
  the walker's own DRAW lines against each copy's, 34 seconds:
  - **The up:** B's copy was within 0.81 degrees of the walker's own, and C's within 0.57. Each client logs at
    its own moment in the second, so the walker has moved between them.
  - **Running:** both copies read 6.00-10.80 m/s across the ground and at most 0.48 and 0.50 vertical. The
    walker's own read the same 6.00-10.80 and 0.49.
  - **Falling onto the planet at the start:** the walker read 3.73 across and -48.37 vertical; the copies read
    3.80 and 3.70 across, -48.25 and -48.26 vertical.
  - **The same was true either way of smoothing:** B draws by the old blend and C by the follower, and the up
    is worked out after both.
- **The fault was in the rig's logs before Joe saw it.** In the run before the fix, while the characters fell
  onto the planet, a client read another's 42 m/s fall as 41.7 m/s across the ground. Only the REMOTE: lines
  had been read, and those measure where a player is drawn, not what their animation is handed. Pairing the
  DRAW lines is now a script; the rig's header points at it.

**Joe's retest** (restart the editor; the re-cooked dedicated server and `join.bat a`/`b`):
- **The other player runs on their legs.** Walk, run and sprint play at the speed they move, with no slide.
- **They face where they go,** sideways and backwards included.
- **A jump rises and falls** rather than running in mid-air. A jump's speed was read as running too.
- **How it would fail:**
  - **Still gliding:** `python scripts/compare-remote-draw.py ClientB.log ClientA.log` pairs B's own DRAW lines
    with A's lines for B's copy. The ups should agree within a degree and the running speeds should match. If
    they do and the legs still slide, the fault is in the blend space, not its inputs.
  - **The body turns a tenth of a second after the player does:** expected. That is the network's delay and
    the facing's easing, not this fault.
  - **The server will not start:** the guard has found code newer than the staged server, so the cook did
    not finish.

## 183 — Other players' ships trail them by a fifth of a second

*Found 5 October while fixing the same shape for characters (182); not yet seen in play.*

A client draws another player's ship the way it drew other characters until 182. It takes the newest state
carried forward along its velocity, then has `ReconcilePosition` blend toward that at `FShipReconciliation`'s 5
a second, with a 1 km snap. An exponential blend trails a moving target by its speed over the rate:
- **2 m behind** a ship at 10 m/s, at a dock or a pad;
- **148 m behind** one at 738 m/s, the speed the ground-contact code is sized for.

Its rotation is taken whole from each state, 21-25 times a second, so a turning ship steps. A character's
facing did the same until 182 eased it.

**Why 182's `FRemoteFollower` does not drop straight in.** It draws the newest state's projection exactly, eases
out only the jump each update makes, and snaps past 2 m. A jump is the speed times how unevenly states arrive,
so it scales with speed. The rig measured a 6 m/s walker's jumps at 2-4 cm on average and 27 cm at worst (182).
At 738 m/s the same arrivals make jumps of 2.5-5 m on average and 33 m at worst. The 2 m snap would fire on
most updates, which is a teleport each time. The follower needs a snap that scales with speed, or the ship's
1 km.

**What it needs first:** a measurement with two clients flying. The rig cannot do that yet: `SpaceMMO.AutoWalk`
only walks.

**Blocked on:** nothing.

## 184 — Each homeworld yields its own ore

**Done 9 October; confirmed by Joe's playtest the same day** (*"Testing passed!"*). Split out of 145 the same day. Belongs to **M4**,
whose line names planet-locked materials. **Unblocks 185 and 186**; 145 still waits on both. The names
below were **approved by Joe on 9 October**, together with 185's plate name and 186's quest wording.

Joe, 9 October: *"Terra should keep ferrite. I think the scrap_alloy can be a common material that all
planets share. Other specific ores, however, should be planet specific."* So the intro questline's scrap
is found everywhere, and its ore is found on one world each: three new items, not the eight design-bible §4
proposed.

### The names, approved by Joe on 9 October

| World | Key | Name | Why not design-bible §4's |
|---|---|---|---|
| Terra | `ferrite_ore` | Ferrite Ore | Unchanged. Already authored, and every stack and order holding it stays valid. |
| Ares | `oxide_salt` | Oxide Salt | It is §4's, and nothing clashes with it. |
| Verdance | `rootstone` | Rootstone | §4's `heartwood_amber` would sit beside the level-15 `verdant_amber`, "Luminous Amber": two ambers on one world. |
| Grimhold | `blackiron_ore` | Blackiron Ore | §4's `blackslag` would sit beside the level-15 `grimhold_slag`, "Grimhold Slag": two slags. |

All three are ferrite in everything but name: `Raw`, 0.4 m³, faction buy price 2, mined with the crude laser
at level 1, 200 a deposit, a 20-minute respawn. §4 calls this "mechanically equivalent, materially distinct",
so no race's first hour is easier than another's. Volume is held equal on purpose: the level-15 materials
vary from 0.15 to 0.6 m³, and a starter ore that hauled lighter would be an advantage at creation.

### What was done, 9 October

- **Three new items and one changed.** `oxide_salt`, `rootstone` and `blackiron_ore` in
  `data/items/core.json`, and `ferrite_ore` is now `planetLocked`. Nothing consumes the three yet:
  refining them is 185, and counting them toward quest 3 is 186. Until both land, a character on Ares,
  Verdance or Grimhold can mine their ore and do nothing else with it.
- **Each homeworld has a starter field**: two scrap and two of its ore, laid out identically around its
  outpost at the drawn 20 km radius. Scrap is 60 m out at bearings -35° and +35°; ore is 110 m out at -15°
  and 125 m out at +20°. Bearing 0 points away from the world's level-15 deposit, so the two fields are on
  opposite sides of the building. Every deposit is at least 57 m from its nearest neighbour and 190 m from
  the level-15 rock. The scrap sits inside the outpost's 100 m on-foot docking range; the ore is a short
  walk past it.
- **The Capital lost its three ferrite deposits** (`node_test_player_spawn_ferrite_a`,
  `node_capital_ferrite_a`, `node_capital_ferrite_b`) and kept its two scrap deposits. Terra's two
  ferrite deposits are new keys rather than moved ones, so Terra is provisioned like the other three; a
  third would have made the Humanoid start richer. The spawn node was a leftover from 96's capture tool
  (task 126).
- **145's start direction is not authored here.** It belongs to the spawn's own change. The starter
  fields are laid out so it can go at bearing 0, between the two scrap deposits, a few tens of metres
  from the outpost.

### Found while building: `--seed` never removed a deposit

`ContentLoader` upserts deposits by key and never deleted one. So the Capital's ferrite, deleted from
`origin.json`, would have gone on being served from the database: still on the Capital, still minable,
breaking the planet-lock where the validator, which reads the file, could not see it.

**`--seed` now removes a deposit the pack no longer authors**, together with its pools
(`ResourceNodeState`). The pools go first and are saved first, because the foreign key restricts the
delete. Removal happens only when the pack authors deposits at all, by the early return that was already
there. Deposits are the one kind of content where deletion is safe; the rest is **188**.

### Ruled out

- **Unwalkable ground under a deposit.** The walk model refuses slopes over 50°
  (`SteepestWalkableSlopeDegrees`), and the steepest ground measured on any world, across five patches
  each, is Grimhold's 46° (`$appearanceRanges` in `origin.json`). A sample rather than a proof, so a
  deposit nobody can reach would still be worth a look before blaming anything else.
- **A wire test for the new ores.** It was planned here and not added. The client's deposit parser is
  item-agnostic: a payload with new item keys passes against any parser that passed before, so it would
  constrain nothing. The served payload was read back instead (below).
- **Deposit art.** `Meshes` in `DefaultGame.ini` is keyed by item. An unmapped ore draws as the placeholder
  cylinder and is still minable (`ASpaceMMODepositActor::ApplyConfiguredMesh`), exactly as the four
  level-15 materials already do. What each world's ore looks like is Joe's to decide.
- **The level-15 `terran_ferrite` stays as it is.** It is a different item from Terra's starter ferrite.
  Both have "Ferrite" in the name, which Joe may want to revisit; nothing here depends on it.

### What was verified, and how

Server, after a build: Domain 468, Data 206 and Api 98, all passing. Three new Data tests, and one
rewritten.

- **`EveryHomeworldStartsAlikeTests`** reads the shipped pack. Every race's homeworld has each common
  material the main story gathers (read from the quests, so scrap today), and exactly one planet-locked
  ore worked at level 1. Then every homeworld's start is compared with the others, not with numbers
  written in the test: deposit count, skill, level, tool, size, respawn, the ore's volume and its price.
  **Made red three ways:** Ares' scrap moved to the Capital fails both tests while the validator stays
  green, which is the gap this fills. Verdance's second rootstone deposit at 300 fails the comparison and
  prints all four worlds side by side. Ares' oxide salt at level 15 leaves Ares "0 starter ores".
- **`ADepositContentNoLongerAuthors_IsRemovedWithItsPool`** loads the shipped pack, gives one scrap deposit a
  pool, re-applies the pack without it, and checks the deposit and pool are gone and every other deposit
  is still there. **Red with the prune switched off** ("node_capital_scrap_a is no longer authored and is
  still in the database"), and **red with the pools left in place** (EF refuses the delete).
- **`TheShippedContentReallyLocksTheFourMaterials` became `...ReallyLocksItsPlanetMaterials`.** It asserted
  that the locked items were exactly the frame's four, which this task makes false by design. It now
  asserts that every frame input is locked and that they come one from each race's homeworld.
  **Red with `grimhold_slag` unlocked.**
- **The dev database was re-seeded and read back** through a scratch API on :5081: 23 deposits, matching
  content. Four on each homeworld plus its level-15 ones, two scrap on the Capital, and no ferrite there.
  `node_ares_oxide_salt_a` arrives as "Oxide Salt", mining 1, crude laser, 200. The re-seed removed the
  Capital's three ferrite deposits from Joe's dev database, with any pools they had.
- **Client: 288 tests, `PASS`** (`scripts/tests.bat`), after a build reporting `Result: Succeeded` from
  `UnrealEngineSource`. `SpaceMMO.Bodies.DepositsStandClearOfTheirStations` and `DepositsStandOnPlacedBodies`
  read the new content and passed. The two authoring tests that used `node_capital_ferrite_a` as their
  example now use `node_terra_ferrite_a`, which keeps the `$comment` after its key that the move test
  needs.

**Not verified by anything automated:** how the fields look and walk. No test sees a cylinder standing
in for oxide salt, or whether 110 m is a comfortable walk on each world's ground.

### What a playtest has to say

Standalone, like the last month's playtests, so the server needs no re-cook. **Start the API after this
change**: the prune lives in `--seed`, which has already run against the dev database.

- **Land at Ares Outpost and walk out of it.** Two scrap rocks about 60 m out, and two oxide salt deposits
  110–125 m out, drawn as placeholder cylinders, on the side away from the two regolith rocks. The
  deposit prompt names Oxide Salt and asks for the crude laser at level 1. Verdance (Rootstone),
  Grimhold (Blackiron Ore) and Terra (Ferrite Ore) are laid out the same way.
- **The Capital has no ferrite** near Borlash or the spawn any more, only its two scrap deposits.

How it would fail:
- **Ferrite still on the Capital.** The database was seeded by an API older than this change, which never
  removed a deposit. Re-seed.
- **A world with no starter field.** Its deposits were measured against another world, or never placed:
  the `Deposit ... placed on '...' against terrain seed` line names the world each was measured against.
  The client should log `Placed 23 deposit(s) across 5 body/bodies`.
- **Mining oxide salt works and quest 3 does not count it, or the refinery will not take it.** Expected
  until 186 and 185 land; that is their work, not a fault here.

## 185 — Plate refines from any homeworld's ore

**Done 9 October; confirmed by Joe's playtest** (*"Tested and working as expected"*). Split out of 145 the same day. Belongs to **M4**.
**Blocks 145**, which now waits on 186 alone.

ADR-0008: a crafted good is one item made by four per-race recipes that consume different raw inputs. With
scrap common, **only one intro recipe consumes a world's own material**: `refine_ferrite_plate`, 20
`ferrite_ore` into 4 `ferrite_plate`. The thruster, the hull section and the shuttle take plate and scrap,
which are both shared, and need no variants until style exists (187).

### What was done, 9 October

- **Three refining recipes beside it**: `refine_oxide_salt_plate`, `refine_rootstone_plate` and
  `refine_blackiron_plate`, each refining 1, 60 s, 600 XP, 20 in and 4 out, like ferrite's. The ferrite
  recipe keeps its key, because industry jobs refer to it and the seeder would leave the old row (188).
- **The plate is Structural Plate**, approved by Joe on 9 October. The key stays `ferrite_plate`, because
  renaming a content key orphans every stack and order that holds it. Quest 4 now reads "Refine your ore
  into 4 structural plates."; quest 3's wording is 186's.
- **Quest 4 needed no engine change.** `IndustryService` credits a refine by the output's key and the
  refining skill, so all four recipes count toward it. Checked in the code, not assumed.
- **The industry tab names the ore on the plate rows**, approved by Joe on 9 October from three mocks.
  `FSpaceMMOStationWork::BuildRecipeRows` counts recipes per output item key, and a row whose output
  another recipe also makes gets ` · <its inputs>` after the title: "Structural Plate ×4 · Oxide Salt".
  Every other row is unchanged. Rows whose recipe arrived with no output key are never merged.

### The one-recipe-per-output assumptions, found by grepping the pattern

- **`TheOpeningCanBeWalkedTests.RecipeFor`** took the single recipe for an output and would have thrown.
  It now picks the recipe a character on that world could feed, and the easiest to reach of those.
- **The walk test skipped every refine step**, so quest 4 had never been walked. It walks `Craft` and
  `Refine` now, **once per race, with only that race's homeworld deposits available**: ADR-0008's
  "self-sufficient within a race", made a check. Gather steps are not walked yet, because quest 3 still
  names ferrite (186).
- **EconSim modelled one starter ore, mined at the capital.** It has four now, one per world
  (`Sim.StarterOres`, `StarterOreOf`, `RefiningRecipeKeyFor`). Miners work their world's starter ore on
  the days they used to mine ferrite at the capital, so the effort split between starter and level-15 ore
  is unchanged, and list it at home, where the refiners now buy it.
- **Nothing on the server assumed it.** The validator's dependency graph already merges every recipe's
  inputs per output, and industry jobs are started by recipe id.

### Found while building: EconSim's deposits had drifted from the pack, twice

`SimulationConfig.Deposits` is transcribed from `origin.json`, and nothing compared the two. **Ares has had
two regolith deposits since 158 while the sim said one**, and the Capital had three ferrite deposits
while it said two. `EconSimMatchesTheContentPackTests.Deposits_match_the_shipped_universe` compares count,
size and respawn for every ore the sim mines, and the Ares figure is corrected to two.

### What EconSim says now, and what is not explained

Default run, 3,650 days, 99 bots, before and after:

| | Before | After |
|---|---|---|
| Plates made | 9,996 | 4,708 |
| Best refiner level | 65 | 40 |
| Money retained | 29.8% | 11.4% |
| Broker fees | 867,400 cr | 1,110,297 cr |
| Conservation invariants | held | held |
| Cross-faction demand | one violation, last 100 days | the same violation |

The violation predates this task. Starter ore is on the floor in both runs, which ADR-0010 explains.
**The drop in plates and the extra broker fees are not explained.** The likeliest place is the starter ore
moving from one capital book to four home books, with roughly a quarter of the refiners and miners
behind each, but nothing was instrumented to show it. Anyone basing a decision on EconSim's plate or
money numbers should look there first.

### What was verified, and how

Server, after a build: Domain 468, Data 214, Api 98, all passing. The Api tests were built to a scratch
output folder, since Joe's API was running from the usual one. Client: 289 tests, `PASS`
(`scripts/tests.bat`), after a build reporting `Result: Succeeded` from `UnrealEngineSource`.

- **The per-race walk was run red first**, against content with only the ferrite recipe: Martian, Space Elf
  and Space Orc each failed at quest 4 ("none of the 1 recipe(s) that make one can be fed from
  body_ares: refine_ferrite_plate takes ferrite_ore"), and the Humanoid passed. It is green with the
  three recipes.
- **`Deposits_match_the_shipped_universe` was made red** by putting Ares' regolith back to one deposit.
- **`Refining_matches_the_shipped_recipes`** checks all four recipes against the sim's numbers, and that the
  sim refines exactly the set of plate recipes the pack ships.
- **`Each_homeworld_has_the_ores_the_simulation_mines_there`** checks both of each world's ores, starter and
  level 15, against the pack.
- **Seeded and read back** through a scratch API on :5081: `GET /industry/recipes` serves ten recipes,
  four of them Structural Plate, each naming its own ore.

- **`SpaceMMO.Industry.RecipesSharingAnOutputNameTheirInputs`** runs the industry tab's rows over that
  captured catalogue, verbatim: every plate row names its own ore, no two plate rows read alike, and every
  other row is unchanged. **Made red with the rule switched off**: each plate row failed to name its ore,
  and "Every plate row reads differently" expected 4 titles and got 1.

**Not verified by anything automated:** how the longer title sits in the tab's row at the game's
resolution, whether it truncates, and refining on a homeworld end to end in play.

### What a playtest has to say

- **Dock at an outpost and open Industry.** Four Structural Plate rows, each ending in its ore: Ferrite Ore,
  Oxide Salt, Rootstone, Blackiron Ore. Every other row looks as it did.
- **On Ares, mine 20 oxide salt, dock and refine it**: four Structural Plate in the hangar, and quest 4
  advances if it is the active quest. Quest 3 will not count the oxide salt yet; that is 186.

How it would fail:
- **Four identical plate rows.** The client is older than this change, or the catalogue arrived without
  `outputItemKey`, which the rule counts by.
- **Only one plate recipe listed.** The database has not been seeded since this change.
- **The plate still called Ferrite Plate.** The same: re-seed.

## 186 — A quest step can ask for any homeworld's ore

**Done 10 October; confirmed by Joe's playtest the same day**, with a new character walking the opening
from their homeworld after 145 landed. Split out of 145 on
9 October. Belongs to **M4**. **Unblocks 145.**

Joe, 9 October: any homeworld's ore counts toward "Mine 20 ore". A step matched an event by one target
key (`QuestProgress.Matches`), and `intro_mine_ore` targeted `ferrite_ore`, which since 184 only Terra has.

### What was done

- **An item may name a `family`, and a step may name a `targetFamily` instead of a `target`.** The four
  starter ores are `starter_ore`, and quest 3 asks for it. A fifth world's ore joins the quest by being
  authored, without the quest being edited. Stored as the step's key plus `TargetIsFamily`, and
  `item_defs.family`: migration `ItemFamilies`.
- **The quest service finds the family, not the gatherer.** `RecordProgressAsync` looks up the event
  item's family once, so gathering and industry still report only what happened. A dock or travel event
  names a station or body, finds no item, and carries no family.
- **A family step compares against the event's family and never its key**, so an item that happened to be
  named like a family could not satisfy it. An item step ignores the family entirely.
- **Quest 3 reads "Mine 20 ore from your home world. Your new laser will cut where bare hands cannot."**,
  the wording Joe approved on 9 October.
- **The validator** refuses a step naming both a target and a family, or neither, a family no item belongs
  to, and a gathered family no deposit yields.
- **No client change.** The journal sends the family key as `stepTargetKey` for a family step, and the
  client parses it and shows nothing from it. Checked again before building, as this task asked.

### What was verified, and how

Domain 477, Data 221, Api 98, all passing; the Api tests built to a scratch folder because Joe's API was
running from the usual one.

- **The opening is now walked in full from every world.** `Every_gather_in_the_opening_can_be_done_at_home`
  asks, for each race, whether a deposit on its homeworld satisfies every gather step. **Run red first**,
  against quest 3 still naming ferrite: the Martian, Space Elf and Space Orc each stopped at "Into the
  Rock", and the Humanoid passed. With 185's craft and refine walk, every step of the opening but the last
  flight is now checked from each world.
- **`Gathering_an_ore_of_the_asked_family_advances_a_family_step`** mines through the real
  `GatheringService`, so the event is the one gathering raises, with the item's key and no family. **Red
  with the quest service's family lookup switched off**: the step stayed at zero.
  `An_item_outside_the_family_does_not_advance_a_family_step` is its other side.
- **`AFamilyStepArrivesAsOne_WithEveryHomeworldsOreInIt`** seeds the shipped content and reads it back: the
  mining quest's step is stored as a family, and a member of it is mined on every race's homeworld.
- **Domain:** four matching tests (any member, nothing outside it, not by the key, item steps ignore it)
  and five validator tests.
- **Seeded** the dev database from a scratch build, which applied `ItemFamilies`.

**Not verified by anything automated:** a character on Ares finishing quest 3 in play.

### What a playtest has to say

**Restart the API first.** One started before this change does not know families, and quest 3 will not
advance for anyone, Terra included, because its step now names `starter_ore`.

- **On any homeworld, with quest 3 active, mine that world's ore.** It counts toward "Mine 20 ore from
  your home world". On Ares it is Oxide Salt.
- **Scrap does not count toward it.**

How it would fail:
- **Quest 3 never advances, on any world.** The API predates this change. Restart it.
- **The API will not start, naming `ItemFamilies`.** The database has not been seeded since; `--seed`
  applies it.

## 187 — A style tag on crafted goods

**Built 10 October; waiting on Joe's playtest.** Asked for after 145 and before 178 and 179 (Joe, 9 October). Belongs to **M4**, which names
"gear that matters".

ADR-0008: crafted goods are one `item_def` with a style tag, and "`inventory_items` is currently keyed by
`(inventory_id, item_def_id)`; it becomes `(inventory_id, item_def_id, style)`. That is a migration, and it
touches `InventoryService` stacking and cost-basis tracking. Cheap now, expensive after players own things."
178 already assumes it: every armour piece "comes in four styles".

**Open, for whoever designs it:**
- **What a good made only from common materials is.** Joe made scrap common on 9 October, and design-bible
  §4's reason for per-planet scrap was this exact case: "a Terran crude tool can only look Terran if the
  scrap it was built from remembers where it came from". The crude mining laser is 8 scrap and nothing
  else, so it has no world to inherit from. Unstyled, the crafter's race, or the station it was made at —
  undecided. **This is a consequence of the decision, not an argument against it.**
- **Which input decides** when a recipe's inputs disagree, such as a thruster built from one Terran plate
  and one Martian plate.
- **The market.** One book across styles (ADR-0008) means an order fills with whatever style the seller
  holds. Whether a buyer can ask for a particular style is undecided.
- **Non-stacking goods** — tools, hulls — carry style on the instance, not on a stack.
- **Anything that shows style is interface**, and is shown to Joe before it is built.

### Decided by Joe, 10 October

Asked as the four questions above plus the interface, with the code read first. What the code said going
in: **industry is the only thing that creates a crafted good** (quests reward no items), so style is
decided in one place, at claim; **raw ores already belong to one world** by being distinct items, so a
raw item's world is a property of its content, not of a stack; and **a sell order holds its goods out
of the seller's stack**, so an order has to remember their style or a cancel hands back the wrong one.

- **Five styles: Common, Terran, Martian, Verdant, Grimhold.** Named for the worlds, as the Visual Bible
  and 178 name them. *"Goods made from common materials should all have the same style - only good
  manufactured from racial-specific materials have that racial style."* So the crude mining laser,
  made of scrap alone, is Common.
- **The main input decides, and the player picks.** Each recipe names one main input (the plate, for the
  thruster) and the output takes its style. The whole of the main input is drawn from one style; the
  player picks which when starting the job if they hold more than one. The other inputs are any style.
- **A recipe with no main input makes Common goods.** That is the alloy frame, built from all four
  worlds' level-15 ores, and so the freighter whose main input it is. 178's fusion style for high tiers
  can replace it later. *Claude's reading of Joe's rule, said to him on the 10th.*
- **Crafted stacks that exist before this are Common.** Nothing recorded what they were made from.
- **The market: a seller names the style, a buyer takes any.** One book, as ADR-0008 says. A buyer
  asking for a style is left for later.
- **Interface, approved as mocked:**
  - **A coloured tag after the name**, `[TER]` `[MAR]` `[VER]` `[GRM]`, on inventory, hangar, industry
    and market rows. **Ores carry their world's tag**; **Common shows none**, like scrap.
  - **Colours:** TER `#7FB8D8` (Terra's sky blue), MAR `#D0583A` (oxide pushed red), VER `#8FF0D0`
    (bioluminescent jade), GRM `#D2691E` (ember). Ares' oxide and Grimhold's ember are both orange in the
    Visual Bible, so Verdance gives up amber for jade to keep four hues apart.
  - **Industry:** the main input's line carries `◂ ▸` when more than one style of it is held, and
    the held count and "most you can make" follow the pick. The Start bar and the job row show the
    output's tag.

    ```
    RECIPES
      ▸ Crude Thruster
          Structural Plate [TER] ◂ ▸    12 / 2
          Scrap Alloy                     40 / 4
      [ Start Crude Thruster [TER] ×1 ]
    JOBS
      Crude Thruster [TER] ×1     1m 20s  ███░░
    ```
  - **Market:** dragging a stack sells that stack's style; the Sell button with several styles held
    shows `◂ ▸` in the prompt. Sell orders show their tag, buy orders "any style".

### The server, built 10 October

**`ItemStyle`** (`SpaceMMO.Domain/Items/ItemStyle.cs`): Common 0, Terran 1, Martian 2, Verdant 3,
Grimhold 4, crossing the wire as the number. `ItemStyles` holds the pure rules: a race's style, a body's,
an output's (`ForOutput`: the main input's, or Common), and `DrawOrder`, which stacks a draw takes from
first (a preferred style, then the largest stack, ties in style order so a hangar always draws the same way).

**Content.** The eight planet-locked materials author `"style"`; scrap does not. Recipes author
`"mainInput"`: the four refines name their ore, the thruster and the hull section the plate, the shuttle
the section, the freighter the frame. The laser and the alloy frame name none, so they are Common. The
validator refuses a style on anything but a raw material, a styled material that is not locked to the
homeworld its style names, **a material locked to a homeworld that does not carry that world's style**
(the forgotten fifth ore), a main input that is not an input, and **a recipe whose only style-carrying
input is not named as its main one** (Terran plate in, Common thrusters out). Two or more may go unnamed,
deliberately: that is the frame.

**Where style lives** (migration `ItemStyles`; every new column defaults to `'Common'`, not EF's `''`):
- `item_defs.style`: a raw material's world. **A raw material's stacks are always Common**, normalised
  inside `InventoryService`, so a client naming ferrite ore "Terran" finds the one stack, and re-authoring
  an ore's style strands nothing.
- `inventory_items.style`, **in the primary key** with inventory and item, as ADR-0008 said.
- `item_instances.style`, `industry_jobs.output_style` (decided at start), `industry_job_inputs.style` (in
  its key, so a cancel refunds each input to the stack it came from), `market_orders.style` (a sell order's
  goods; null for a buy, enforced by `ck_market_orders_style_matches_side`), `trades.style`, and
  `recipes.main_input_item_def_id`.

**Industry** decides at start, from the hangar and the pockets together: a raw main input's world, or the
player's pick, or the style held most of. The main input is drawn from that one style only; **a pick held
none of is refused, not corrected**, and so is a main input that only adds up across two styles. Other
inputs are drawn in `DrawOrder` with the output's style first. **Market:** a sell order takes the style
picked (or held most of), the buyer receives it, the trade records it, and a cancel returns it.

**API:** `style` on inventory stacks (the item's world for a raw material) and instances, on
`/industry/jobs` (`outputStyle`), on `/market/my-orders` (null for a buy); `mainInputKey` on recipes; and
`style` / `mainInputStyle` accepted by transfer, sell and job start.

**Verified:** domain 505, data 242, API 100, all passing. Every rule was **broken on purpose and seen to
fail its test**: output ignoring the job's style, cancel ignoring the input's, other inputs ignoring the
output's, the pick ignored, a buyer or a cancelled seller getting Common, raw stacks not normalised, the
validator's homeworld and single-input rules, and the API reporting a raw stack's own Common. The
integration tests (`SpaceMMO.Data.Tests/Industry/ItemStyleTests.cs`) load the shipped pack and walk
each race from its own ore to a shuttle in its own style.

### The client, built 10 October

- **Wire.** `EBackendItemStyle` mirrors the server's numbers (pinned by `WireContractTests`). Stacks,
  instances, jobs (`outputStyle`), my orders, recipes (`mainInputKey`) and recipe inputs (`style`, a raw
  material's world, so a refine is tagged before any ore is held: one more field on
  `/industry/recipes`) are read; transfers, sells and job starts send it. A sell or job start with no
  style chosen sends none and the server takes the style held most of; taking a bid off the book does that.
- **The tag** (`SpaceMMOItemStyleTag`): `[TER]` `[MAR]` `[VER]` `[GRM]` in the approved colours, nothing
  for Common. Inventory rows show it in a column before the amount; job rows read "Crude Thruster [TER] ×1";
  my orders show it before the quantity, or "any style" on a buy; the Start button's label carries it
  as plain text, because a button's label is one text.
- **Industry picker.** The selected recipe's main input reads "Structural Plate [MAR] ◂ ▸ 6/2" when
  more than one style is in this hangar; its count and "most you can make" are of that style only. The pick
  lives on the controller, is reset by choosing another recipe, and falls back to the style held most of
  when it is no longer held. Start sends the style the bar resolved.
- **Market picker.** A dragged stack opens the sell prompt on its own style; the Sell button opens on the
  style held most of here and in the pockets. `◂ ▸` beside the title step through what is held and ask
  the prompt again with that style's amount, which also resets the typed price.
- **Widget parts** come from the commandlets, as the rest of the panels do: `SpaceMMOStylePanels` adds
  `StyleTagText` to `WBP_InventoryRow` and `WBP_MyOrderRow` and the prompt's `PromptStyleBox`;
  `SpaceMMOBuildMenus -Rebuild=WBP_JobRow` rebuilds the job row with `StyleTagText` and `CountText`.

**Shown to no one yet, so not built:** a tag on the Ships tab's hulls, and the style of each ask on the
book. A buyer cannot see which style an ask holds before taking it, which is what "a buyer takes any"
means today; whether the book should say is Joe's call.

### What was verified, and how

- **Client: 305 tests, `PASS`**, after a build reporting `Result: Succeeded` from `UnrealEngineSource`.
  Eight new in `SpaceMMOItemStyleTests.cpp`, built on `/industry/recipes` **as the seeded API answered it**.
  Three were seen red against three planted faults (the stack's style not parsed, the pick ignored, the
  dragged style ignored), each failing only its own test.
- **The first "restored" run lied.** The faults were planted by copying files aside and moved back with
  `mv`, which kept the copies' older timestamps, so the next build said `Target is up to date`, compiled
  nothing, and the old faulty binary failed the same three tests. Touching the files fixed it. A build's
  `Succeeded` says nothing about *what* it built; read the compile lines.
- **Widgets:** `SpaceMMOBuildMenus -Rebuild=WBP_JobRow` (7 bound parts, 0 problems) and
  `SpaceMMOStylePanels` (0 problems), checked by each asset's timestamp moving. `SpaceMMOStylePanels` also
  re-saved four unrelated assets with changes (deposit prompt, both readouts, login screen); they were
  reverted, not committed, and are not explained.
- **API 100, data 242, domain 505**, unchanged since the server commit apart from the recipe input's
  style. **The dev database is migrated and seeded** (`ItemStyles`). **The dedicated server was rebuilt and
  re-cooked**: `SpaceMMOServer`, `UnrealPak` and `ShaderCompileWorker` each `Result: Succeeded`, then
  `BuildCookRun` `BUILD SUCCESSFUL`.

**Not verified by anything automated:** anything drawn. No test renders a row, so every look below is
for the playtest.

### What a playtest has to say

**Restart the API first**; one started before today knows no styles. Existing crafted goods are Common.

- **Inventory (`I`)**: ores carry their world's tag ("Ferrite Ore [TER]"); scrap, the laser and any plate
  made before today carry none. Refine plate at home: it arrives tagged with your world.
- **Industry**: select the thruster holding two styles of plate in this hangar. The plate line reads
  "Structural Plate [TER] ◂ ▸ 2/2"; ◂ ▸ change the tag and the count, Start's label follows
  ("Start Crude Thruster [MAR] ×1"), and the job row reads "Crude Thruster [MAR] ×1". The thruster that
  comes out is that style, and only that style of plate was used.
- **Market**: drag a Martian stack onto the market: the prompt's title line shows [MAR]. Sell with the
  button holding two styles: ◂ ▸ beside the title step between them and the amount follows. My Orders
  shows the sell's tag, and "any style" on a buy.

How it would fail:
- **The arrows draw as empty boxes.** The font lacks ◂ ▸; swap the glyphs.
- **No tags anywhere, and two identical "Structural Plate" rows.** The API predates today, or the client
  binary does. Restart the API; check the build.
- **Tags on rows, but no ◂ ▸ on the sell prompt.** `PromptStyleBox` did not land where the title is; the
  commandlet logged where it looked.
- **Picking a style in the sell prompt clears the typed price.** Expected: the prompt is asked again.

### Joe's first look, 11 October

**Inventory tags: "look great".** **My Orders: the tag sat over long names**: "any style" across
"Ferric Regolith", "[TER]" across "Ferrite Ore", at the same x on every row. The tag had gone after a
name that filled the spare width, and the name's share of the row came out narrower than its words.
Now the name takes its own width, the tag follows it, and a spacer after the tag takes the rest, so
quantity, price and Cancel keep their columns (`SpaceMMOStylePanels`, `MyOrderRow`). Checked only as far
as the saved asset holding the new `ItemGap` spacer: nothing headless can measure a laid-out row, so the
look is the playtest's. **Still to say:** the industry picker and the sell prompt.

## 188 — Content removed from the pack lives on in the database

**Built 11 October for stations, recipes, quests and items; bodies and systems are not covered (below).**
*Found 9 October while building 184; not yet seen in play.* Belongs to **M7**, whose line names authoring
world content graphically, because the authoring panel is what removes things.

`ContentLoader` upserts by key and never deletes. So anything taken out of `data/`, or renamed in it, stays
in the database exactly as it was, and is served, used and invisible to the validator, which reads the
files. 184 met this with deposits. When ferrite became Terra's, the Capital's three ferrite deposits would
have gone on being served from the database after the file stopped naming them, breaking the planet-lock
with nothing looking wrong.

**Deposits are fixed** (184): `--seed` removes a deposit the pack no longer authors, with its pools.
That was safe because nothing else refers to a deposit.

**Nothing else can simply be deleted**, which is why this is its own task:

| Removed from content | Still in the database, and what hangs off it |
|---|---|
| A station | Hangars and their contents, docked characters, open orders, industry jobs, quests that dock there |
| A recipe | Industry jobs, running and finished. A removed recipe is still listed and can still be started: `GET /industry/recipes` and `IndustryService`'s job start both read the table, not the pack |
| A quest | Characters' journals and their progress |
| An item | Every stack, instance, order and ledger line that holds it |
| A body or system | Characters' home bodies, stations and deposits on it |

**The authoring panel makes the station case reachable today.** `FSpaceMMOWorldDocument::RemoveEntry`
cuts a station or a deposit out of `origin.json`, and the panel says to re-seed after every write. A
station removed that way comes back on the next sign-in, from the database.

What it needs is a retire rule rather than a delete: a column saying content no longer authors the row,
which `/world/*` stops serving and the services refuse, leaving everything that refers to it valid. Which
rows want it, and what a player holding a retired item sees, are design questions to settle first.

**Blocked on:** nothing.

### Decided by Joe, 11 October

- **Retire, never delete.** `--seed` marks a station, recipe, quest or item the pack no longer names as
  retired. Nothing new starts from it (no docking, no job start, no accepting, and it is not served), and
  everything that already refers to it stays valid: stacks, jobs, journals, orders. Authoring the key
  again brings it back. Offered against refusing to seed and making the author fix it by hand.
- **Goods already held of a retired item keep working**: moved, sold to players, used as inputs. Only new
  supply stops. Offered against freezing them, which would have needed a "retired" marker on rows.

### Built, 11 October

**`retired_at`** on `stations`, `recipes`, `quest_defs` and `item_defs` (migration `RetiredContent`),
through `IRetirableContent`. `ContentLoader.ApplyRetirement` sets it on every row of a kind the pack no
longer names, keeps the first time on a second seed, and clears it when the key is authored again. **Only
for a kind the pack authors at all**, as deposits already were: a pack silent about stations is not a pack
saying there are none.

What retiring stops, by kind:

| Kind | Stops | Still works |
|---|---|---|
| Station | Docking (refused as unplaced), summoning a ship there, its ground pad. `/world/stations` lists it **with no position**, so nothing draws or spawns it and a hangar there keeps its name | Its hangars and their goods, a character already docked there, orders, jobs, stowing a ship |
| Recipe | Listing in `/industry/recipes`; starting a job (409, `retired`) | Running jobs: claim and cancel |
| Quest | Being offered; accepting (409, `retired`) | One under way: its journal row, steps and progress |
| Item | Nothing: there is no supply left to stop, since the pack can name nothing that makes it | Every stack and instance: moved, sold, used. Still in the market catalogue, so holders can sell |

**Serving a retired station without a position is Claude's reading** of "not served": it is gone from the
world, but "HANGAR — 12" is what the inventory would otherwise call goods still sitting there.

**Not covered: bodies and systems**, the last row of the table above. Retiring a body would strand
characters whose home it is, and the validator already refuses a pack missing any homeworld; it wants
its own decision if a non-home body is ever removed.

**Verified:** data 249 (7 new in `Content/RetiredContentTests.cs`, seeding the shipped pack and then
re-seeding it with a station, a recipe, an item and a quest taken out), API 102 (2 new: the station
served without a position or a pad, the recipe not offered), domain 505. Every rule was broken on
purpose and failed its own test: nothing retired, silence retiring everything, a second seed
re-stamping, docking, job start and accepting ignoring retirement, the recipe still listed, the station
keeping its position, its pad still levelling. **The dev database is migrated and seeded**; nothing in
it was stale, so nothing was retired.

**Not verified in play.** To see it: with the editor's authoring panel, remove Deepdock and re-seed.
It should be gone from the sky and refuse docking, while any hangar there still shows in the inventory
under its name. Put it back and re-seed, and it returns.


## 189 — Each world's deposits look like that world's ore

**Done 10 October; confirmed by Joe's playtest the same day, after 145's.** Belongs to **M7 — a world worth being in**, whose line covers how the
world looks. Joe, 10 October, before 145's facing work: *"use the skills we have and higgsfield, blender
mcp, and unreal mcp, to create models and textures of the new ores and implement them in the game? Feel
free to re-create the ferrite and scrap too"*, with options shown before anything is built.

Oxide salt, rootstone and blackiron ore drew as the engine's placeholder cylinder (184), and ferrite and
scrap were Tripo meshes from 5 August: a generic grey boulder pile with no ore visible in it, 821
triangles, and a melted-looking lump of scrap. All five are being made again.

### Where the look came from

- **The Visual Bible** (https://claude.ai/artifact/DeDk1CUhhiUHHffmuQFCDz): each world's palette by hex,
  materials, silhouette and signature material. Grimhold is squat because it is heavy; Ares slender because
  it is light; Verdance grown, with amber as counterpoint to cyan, never cyan alone.
- **Joe's boards** in `D:/Documents/SpaceMMOAssets`: `MaterialsVisualBoard.png` sets the style (chunky
  painterly resource pieces on a plain ground), and each world board's "Resource highlights" strip draws
  its ore: Ares' oxide salt as a red-orange crystal cluster, Grimhold's blackslag as black rock.
- **Task 174's image rules**, kept: the Visual Bible's stylised-realism anchor without its atmosphere, flat
  shadowless light, plain light-grey ground, no text. Nano Banana Pro, 2 credits an image.
- **What the game does with a mesh** (`FDepositPlacement`): fits it uniformly into 2 m wide by 3 m tall and
  stands its lowest point on the ground, so export size and pivot do not matter and proportion does: a flat
  design arrives knee-high. It needs simple collision (130).

### Decided by Joe, 10 October

From one sheet of three directions per material (`docs/wip/189-ore-deposits/concepts/`, git-ignored; the
script and every prompt are beside them in `generate.py` and `log.jsonl`):

| Material | Chosen | What it is |
|---|---|---|
| Ferrite Ore | A | Blue-grey block cluster with thick silver metal veins and nodules, rust and moss |
| Scrap Alloy | A | A heap of torn hull plates and girders, muted teal and off-white paint |
| Oxide Salt | C | Tall slender translucent rust-orange crystal spires on a dusty crust |
| Rootstone | B | Jade-grey stones split by a root system, amber sap in the cracks, cyan root tips |
| Blackiron Ore | A | A squat black boulder split by glowing ember-orange heat seams |

**The meshes are Tripo H3.1 image-to-3D through Higgsfield**, from a crop of each chosen concept: 9 credits
each at standard quality, which is all 45 credits left on the starter plan, with nothing over for a retry.

**The Unreal MCP was not connected this session** (`ECONNREFUSED` at start-up), so the import goes the way
168's did: a commandlet from code, unless Joe reconnects it.

**Also decided by Joe, 10 October**, after seeing the five meshes rendered from three sides: all five go
in as they are; **Blackiron's ember seams and Rootstone's amber sap and cyan root tips glow**; and the import
is a commandlet from code rather than the Unreal MCP.

### How it is built, regenerably

1. **`tools/deposits/prepare_deposits.py`** (Blender, run through the MCP or `--background`) reads the
   five Tripo GLBs from `client/RawContent/Deposits/Tripo/`, beside the concept crops they were made from,
   and writes `client/RawContent/Deposits/<Name>/`: the mesh fitted into the game's 2 by 3 m box and stood
   on its base, one 48-point `UCX_` hull, Tripo's colour, ORM and normal maps, and for the two that glow an
   emissive map: the colour where it is painted hot, black elsewhere. Plus `deposits.json`, each
   deposit's material settings.
2. **`tools/deposits/ue_import_deposits.py`** (the `pythonscript` commandlet, as the characters' importer
   is) makes `/Game/Deposits/<Name>/SM_Deposit_<Name>` with its hull, `MI_Deposit_<Name>`, and once
   `/Game/Deposits/Shared/M_Deposit_Textured`, and checks each save on disk.

**The material's job is undoing what Tripo baked.** Tripo painted the ferrite and the scrap about half
metallic everywhere (ORM blue channel mean 0.47), stone and paint included, and left near-zero roughness
patches on every mesh, so all five looked wet. The master floors roughness at `RoughMin` and passes
metallic through a smoothstep from `MetalLow` to `MetalHigh`, so only the brightest metal stays metal:
the ferrite's veins at 0.55 to 0.80, the scrap's bare steel at 0.45 to 0.75, and nothing for the salt, the
rock and the living stone. All per instance, and tunable in the editor.

**The glow is a mask made from each map's own colours**, checked on the map before it was trusted: the
ember seams are 8% of Blackiron's texture and nothing on its stone; the sap and root tips are 0.7% of
Rootstone's, and the brown root wood, the same hue family as the sap, is excluded by brightness and
saturation. Rootstone's strength went from 3 to 6 after a night render showed three specks.

### Found while building

- **Blender renames a taken name to `.001` silently**, and Unreal pairs `UCX_<mesh>_NN` with `<mesh>` by
  name. A second run beside a scene still holding the first run's objects exported
  `SM_Deposit_FerriteOre.001` with a hull named for it: a hull belonging to nothing. The script now clears
  the names first and asserts each one took.
- **Tripo's normal maps are OpenGL's convention**; the importer flips green, as the characters' does (180).
- **The static-mesh editor subsystem is `None` inside a commandlet**, so the import's checks read the body
  setup directly.
- **Nothing tested that a deposit mesh exists or is solid.** Three materials drew as the cylinder for a
  day, and the first two meshes once had no simple collision (130). See the tests below.

## 190 — The level-15 ores draw as the placeholder cylinder

*Found 10 October by 189's own test on its first run.* Belongs to **M7**. **Blocked on Higgsfield credits**,
which 189 spent to zero, or on Joe choosing another route.

`terran_ferrite`, `ares_regolith`, `verdant_amber` and `grimhold_slag` (Terran Ferrite, Ferric Regolith,
Luminous Amber, Grimhold Slag) have never had a mesh. Every homeworld has one or two of them 150 m from its
outpost, drawn as the engine cylinder since they were authored. 189 was asked for the new starter ores,
ferrite and scrap, and did not look past them; `SpaceMMO.Deposit.EveryDepositedItemHasAMesh` did.

They are on that test's `KnownPlaceholders` list, which says why, and which fails when one of them gets a
mesh and is not taken off it.

**What carries over from 189 without work:** both scripts in `tools/deposits/` take a new entry each; the
master material, its metal remap and the emissive mask are shared; and the Visual Bible's signature
materials fit these closer than they fit the starter ores: heartwood amber for Verdance, the Ares board's
oxide salt as a red crystal cluster, Grimhold's blackslag as black glassy rock. They want to read as
**rarer and more valuable** than the starter ore beside them, so a level-15 deposit is told apart from a
level-1 one at a glance. That is a concept question for Joe before anything is generated.

### What was verified, and how

- **The import reported `Result: OK`**, reading back from disk: each of the five meshes has one convex hull,
  is the size Blender wrote it to the centimetre (169.5 by 200 by 193.5 cm for the ferrite; the oxide salt
  the tallest at 249.7 cm), and wears its own instance.
- **The FBX round trip was checked in Blender** before Unreal saw it: each file holds its mesh and a
  `UCX_` hull named for it, stands on z = 0, and renders with the master material's logic as intended,
  day and night (`docs/wip/189-ore-deposits/renders/prepared_*.png`, git-ignored).
- **Client: 291 tests, `PASS`**, after a build reporting `Result: Succeeded` from `UnrealEngineSource`.
  Two new, in `SpaceMMODepositMeshTests.cpp`:
  - `SpaceMMO.Deposit.EveryDepositedItemHasAMesh` reads `origin.json` and the shipped config. **Run red
    first**, before `DefaultGame.ini` named the new meshes: it named oxide salt, rootstone and blackiron ore
    as drawing the cylinder, and found the four level-15 materials doing the same (190).
  - `SpaceMMO.Deposit.EveryMeshIsSolidAndDressed` loads every configured mesh and checks simple collision
    and a material of its own. **Not seen red**: every configured mesh has passed it, the August two
    included, since 130 gave them hulls.

**Not verified by anything automated:** how they look in the game's light, at a distance, against each
world's ground, and whether the glow reads at night or is too much by day. Every check here is headless.

### What a playtest has to say

Standalone, as before. A **dedicated server needs a re-cook** before it draws them: the new assets are not
in the staged build.

- **At each outpost, walk out to the starter field.** Terra: blue-grey boulders with silver veins. Ares:
  tall rust-orange crystal spires. Verdance: jade stone split by roots, with amber sap. Grimhold: a squat
  black boulder with orange seams. Scrap everywhere: a heap of torn hull plates and girders, muted teal and
  off-white.
- **Walk into one.** You stop against it. On Rootstone you can stand under the top of the leaning root,
  because the hull stops at 70% of its height, so the root's sweep is not an invisible wall.
- **At night**, Grimhold's seams glow ember orange, and Rootstone's sap and root tips faintly.
- **The level-15 rocks are still cylinders.** That is 190, not a fault here.

How it would fail:
- **A cylinder where a starter ore should be.** The client is older than this change.
- **Purple-and-black checks, or a wet, oily look.** The material instance lost its textures, or the metal
  remap did not apply: `EveryMeshIsSolidAndDressed` would only catch the engine default, not this.
- **Lighting that looks inside out on the bumps.** The normal map was not flipped from OpenGL's convention.
- **Glow too strong or too weak.** `EmissiveStrength` on `MI_Deposit_BlackironOre` and
  `MI_Deposit_Rootstone`, 6 each; change it in the editor, and in `prepare_deposits.py` so a rebuild keeps
  it.

## 191 — A sprint clip for every race, through the Blender MCP

**Done, 14 October:** built 11 October; the run-to-sprint blend rebuilt 13 October after Joe's playtest (below), and
his next approved it:
a sprint per race, made in Blender through the MCP, played in game by
each race's own child of `ABP_Human`, measured on the walker and on another player's copy. Belongs to **M7**,
beside 176, whose table already had a sprint row with no clip behind it. Joe, 11 October: *"use Blender MCP to add a sprinting animation to all of the characters
and implement it in the game."*

**What was already there.** Sprint itself is 136's: hold Left Shift on foot, a ceiling of `WalkSpeed` ×
`SprintMultiplier`, 6 × 1.8 = 10.8 m/s, carried to the server in `FWalkInput::bSprint`. What it lacks is a
clip. The speed blend space every race plays (`BS_Human_Speed`: idle, walk, the library's jog at 6 m/s) tops
out at the jog, so a sprinting character plays the jog at jog cadence and its feet slide (176).

**Decided by Joe, 11 October**, each the option recommended to him:
- **The controls stay as 136 built them:** hold Left Shift, on foot only (Shift is boost in the ship).
- **The speed stays 10.8 m/s.** No gameplay or server rule changes; the clips are authored to it.
- **One clip per race, each on its own rig.** The jump is shared because it has no planted foot (176). A
  sprint has one: the same clip played on a taller body swings longer legs through the same angles, so its
  feet would slide faster than the ground by the leg-length ratio, about 33% on the Martian, 25% on the elf
  and 18% on the orc (root heights over the Humanoid man's, 182). This needs a child of `ABP_Human` per race
  that swaps only the speed blend space; every race keeps the Humanoid man's jump (176).
- **Renders before import:** side and front, key poses and a looping video per race, for Joe's yes before
  anything goes into Unreal.

### What the library's clips do, measured 11 October

Read on the Humanoid man through Unreal's AnimPose API, retargeted as the game plays them, with root motion in
the pose so a planted foot shows as standing still:
- **`anim_Jog_Loop_Fwd` holds two strides in its 32 frames** (1.067 s): the left ball of the foot down at about
  frames 16-19 and 0-3, the right at 8-12 and 24-27. A blend space keeps its samples at the same fraction of
  their length, so **each sprint clip holds two strides too**, with the left foot landing at the start and
  halfway, the right at a quarter and three quarters. One stride against the jog's two would cross the legs in
  every blend between run and sprint. (`ABP_Human`'s blend space did not, having no sync group: see 13 October.)
- **The jog's root travels 3.64 m/s, and the game plays it at 6.** The walk's travels 1.27 m/s and is played at
  2. Both slide today, by 39% and 37%: 176's table assumed they matched. Not this task's to change, and not
  touched; recorded here because it is the same check, failed by clips nobody had measured.

### The clips, made in Blender 11 October

`rig_character.py` gained `sprint(name)`, `sprint_measure(name)`, `sprint_preview(name, out_dir)` and
`rest_on_jump()`, run on each body's saved rig through the MCP, its parameters per body in `GAITS`. Every frame
is keyed, the last equal to the first, the root still. Timing is designed in thirtieths of a second and keyed at
60 a second (*Keyed at 60*, below):

| Body | Stride | Contact | Keys | Character (176) |
|---|---|---|---|---|
| `HumanoidMale` | 0.47 s | 0.067 s | 57 | the baseline: lean 12°, arms driving past the hips |
| `MartianMale` | 0.60 s | 0.100 s | 73 | long and light: a slower stride on longer legs, little bob |
| `SpaceElfMale` | 0.53 s | 0.067 s | 65 | upright: lean 6°, the heel kicked highest |
| `SpaceOrcMale` | 0.53 s | 0.067 s | 65 | heavy: lean 14°, hips lower, feet apart, arms round his chest |

- **A planted foot is placed by its ball**, which slides back at exactly 10.8 m/s while down. Contact time is
  bounded by reach: two frames sweep the ball 0.72 m under the hip and three 1.08 m. The Martian's first try
  landed 0.30 m (scaled) ahead and left 0.68 m of the sweep behind him, past his reach at toe-off (1.03 of his
  leg, and 8 of 12 planted steps landed); landing 0.40 ahead centres it.
- **A swinging leg is placed by its joints**: the thigh's angle, the knee's fold and the ankle's angle against
  the shin, splined from the pose it leaves to the one it lands in, through the heel coming through folded and
  the knee driven high. See Joe's first look, below, for why.
- **The arms swing in the chest's own plane**, each opposite its leg, with a loose fist. Two faults found by
  looking: the elbow first bent in the plane of the arm's rest bend, which took the A-pose's outward hang with it
  and put the front hand up beside the head like a wave; and the chest's "forward" was taken as its local -Y,
  which runs along a bone, so the arms twisted backward instead of coming in. The orc's arms hang 40° out at rest
  and his fists swung 0.8-0.9 m from his midline against a 0.37 m torso until brought 18° in.
- **The knee's pole follows the foot in these rigs** (Auto-Rig Pro's `pole_parent` 1). With the heel kicked up
  behind, the pole went with it and the knee bent backward. The sprint keys it to 0, the root; `rest_on_jump()`
  puts it back, so the jump start is exactly as before.

**Joe's first look: "No, rethink ... the feet and legs are all warped looking, doesn't look natural in most of
the images."** Measured on the Humanoid man before changing anything: the ankle, 76° between shin and foot at
rest, reached **149°** as the knee drove through, the foot bent up toward the shin some 70° past neutral where a
real one stops near 20; the knee folded to **151°** at the heel kick, past where linear blend skinning holds the
back of a knee; and the boot bent **47°** at the toes on toe-off. The swing had been authored as a path for the
ball of the foot, with its pitch set against the ground, and nothing ever looked at the shin. Rebuilt as joint
angles, and `sprint_measure` now holds every frame to `LIMITS`:

| Body | Knee fold max | Ankle down / up of rest | Boot bend | Knee out of plane |
|---|---|---|---|---|
| `HumanoidMale` | 122.2° | 25.1° / 14.7° | 17.0° | 0.07 |
| `MartianMale` | 112.6° | 25.0° / 19.6° | 16.3° | 0.01 |
| `SpaceElfMale` | 124.3° | 25.3° / 12.5° | 22.7° | 0.07 |
| `SpaceOrcMale` | 108.3° | 27.2° / 20.8° | 0 | 0.19 |

Limits: knee 130°, ankle 50° down and 22° up, boot 32°, knee 0.25 out of the leg's plane; the final clips'
figures. The orc's first rebuild had his ankle 22.9° up at mid-stance; his hips were raised 1.5 cm for it. **Joe's second look: "Yes,
import all four."** Renders and videos: `Blender/Characters/<body>_renders/<body>_sprint_keyposes.png` and
`_sprint_preview.mp4`, the video running over a floor moving back at 10.8 m/s so a planted foot should stand
still on its squares; copies in `docs/wip/191-sprint/` (git-ignored).

**Exported** as `client/RawContent/Characters/<body>/<body>_Sprint.fbx`, the body and this clip alone, with
175's settings, and **read back in a clean Blender** by `verify_export.py --fps 60 --loop-speed 10.8 --planted N`,
new for this: 71 bones, all `SK_Mannequin`'s; the height exact; the root still; the last frame within 0.1 mm of
the first; every planted step sliding at 10.80 m/s (16 for each body but the Martian's 24); and halfway between
keys no planted ball more than 1.01 cm below them (below). Pelvis ranges for the clip importer: Humanoid
83.0-88.0 cm, Martian 108.5-111.7, elf 105.4-109.9, orc 97.2-104.3.

### Into Unreal, 11 October

**`SpaceMMOImportClips` imports the four sprints** (`anim_<body>_Sprint`, beside each body), each row now with its
own key rate, and **sets every clip's retarget source to the body it was made on** itself; it was
`ue_import_character.py`'s job, whose `AUTHORED_ON` still lists every such clip and sets the same source. Its
`Save` now checks the file on disk was written by the run, the 177 lesson the Python importer already had.

**`ABP_Human`'s speed blend space is not `BS_Human_Speed`.** The first run found nothing in the blueprint playing
that asset and stopped. Read off the asset registry and the blueprint's own bytes: the blend space is embedded, an
`AnimGraphNode_BlendSpaceGraph`, each sample a small graph holding a sequence player, and `BS_Human_Speed`
is referenced by nothing. A child blueprint cannot swap an embedded blend space (the engine implements asset
overrides only for asset players: `AnimBlueprintCompiler.cpp`, `OnOverrideAssets`), but it can swap a sequence
player. So, built the way the editor builds it (`UBlendSpace::AddSample`, then the node's `AddGraph` at the same
index; `ReplaceGraph` and `RemoveGraph` check for an open blueprint editor and would crash a commandlet):
- `ABP_Human`'s blend space gained a sample at **10.80 m/s, `TopSpeed(true)` read from the walk config**, whose
  player plays the Humanoid man's sprint. It also plays before a race is known, which draws him.
- **`ABP_MartianMale`, `ABP_SpaceElfMale`, `ABP_SpaceOrcMale`**, children of `ABP_Human` made through the editor's
  own factory, each with one parent asset override: that sprint sample's player, playing its body's sprint. Joe
  approved "a child that swaps only the speed blend space"; this swaps less, and every other part of each race's
  animation is `ABP_Human`'s, the Humanoid man's jump included (176).
- A re-run finds the sprint sample and repoints it rather than adding another: run three times, the third
  idempotent.

`Result: OK`, read back after compiling: *"ABP_Human's speed blend space plays 0.00 anim_Idle, 2.00
anim_Walk_Fwd_Loop_L, 6.00 anim_Jog_Loop_Fwd, 10.80 anim_HumanoidMale_Sprint"*, and for each child *"overrides
the sprint sample with anim_<body>_Sprint, and its class plays anim_<body>_Sprint there"*, the second half read off
the compiled class's node rather than the override list. Each sprint: 57, 73, 65, 65 keys at 60 a second, root
still, pelvis as Blender read it, retarget source its body.

- **The Martian, elf and orc jump starts came out with new bytes**, the same on two runs, the Humanoid man's
  identical to before. The only change in how they are imported is that the importer now sets their retarget source
  itself, reference pose included, so theirs evidently lacked it. Nothing plays them (176); committed rather than
  left for the next run to rewrite.
- `BS_Human_Speed` is left as it was: an orphan, and not this task's to delete.

**The game:** `FSpaceMMOCharacterBody::AnimClass` in `RaceBodies`, one per race; `AnimClassFor(Body, Default)`, the
lookup the pawn and the tests share; `ApplyCharacterMesh` sets it with the mesh, on every machine, so another
player's copy takes it from the replicated race (182). The log's drawing line names the blueprint. Nothing new
crosses the wire: the sprint itself was already replicated (136), and a copy's ground speed was made right by 182.
`FWalkConfig::TopSpeed(bSprint)` is the one sprint speed, used by the walk model and by the importer.

### Keyed at 60, because the game showed a foot sinking

**The test's first run passed the elf and orc and found no planted step at all on the Humanoid man or the
Martian.** Zero steps rather than slow ones, so it printed where each ball was drawn instead of guessing: the
Humanoid man's planted ball sat at 3.5 cm on every key and at 1.4 and **-0.9 cm** on the frames between them. A
ball 4.4 cm into the ground, mid-stride. Blender solves the planted foot with IK on a straight line at every frame;
Unreal interpolates each joint's rotation between keys, and with the ball travelling 36 cm between keys a
thirtieth of a second apart, it swings through an arc below that line. Nothing measured in Blender could see it,
because everything there was measured on whole frames.
- `verify_export.py` now samples the exported file halfway between planted keys and fails a sag over 1.5 cm. Run
  against the 30-key Humanoid export it read **4.40 cm** and failed, the game's own number.
- **Keyed at 60** (`SPRINT_FPS`), the same poses. Martian 1.01 cm, elf 0.52, orc 0.53; the Humanoid man still
  1.90, because he pushed off on a locked knee (0.3°), the ankle then riding the whole leg's length round the hip.
  Landing him 0.38 ahead instead of 0.30 (trials 0.34, 0.36 and 0.38, each exported and measured) pushes off on a
  37° knee and sinks **0.74 cm**. His key poses and video were re-rendered.
- The test draws at 120 frames a second now: drawn at 60, every frame lands on a key and the sag cannot be seen.

### What was verified, and how

- **Builds:** `SpaceMMOEditor`, `Result: Succeeded` from `UnrealEngineSource`, compiling the pawn, the walk model,
  the importer and both test files; rebuilt after every edit, and once more to confirm "Target is up to date"
  before trusting a run.
- **`SpaceMMO.Character.EachRaceSprintsOnItsOwnFeet`** (new, `SpaceMMOSprintTests.cpp`). For each race in
  `RaceBodies`: a walker on the Capital sprints through the server's input RPC and another player's copy is handed
  the walker's replicated state and race (`BodyRace` and its notify). Both bodies' blueprints run for two seconds,
  then the balls of their feet are read off the evaluated pose for a second and a half:

  | Race | Plays | Walker sprints | Planted feet slide (walker / copy) | Sink below standing |
  |---|---|---|---|---|
  | 0 | `ABP_Human` | 1080.0 cm/s | 1073.9 / 1073.9 | 0.74 cm |
  | 1 | `ABP_MartianMale` | 1080.0 | 1074.5 / 1074.5 | 1.01 |
  | 2 | `ABP_SpaceElfMale` | 1080.0 | 1075.1 / 1075.1 | 0.52 |
  | 3 | `ABP_SpaceOrcMale` | 1080.0 | 1075.1 / 1075.1 | 0.53 |

  Within 176's 5% (they are within 0.6%), and under a 1.5 cm sink. The sinks are `verify_export.py`'s numbers to
  the hundredth, measured independently. **The control,** the Humanoid man's sprint played on the Martian, slides
  at 1409.4 cm/s, +30.5%: the measurement tells one body's clip from another's.
- **Seen red for the reason it exists:** with `AnimClassFor` returning `CharacterAnimClass` for every race, the
  shared clip Joe chose against, the Martian's feet slid at 1409.6 cm/s, the elf's 1336.2 and the orc's 1279.6,
  +30.5%, +23.7% and +18.5% against the leg-length ratios predicted when he chose (33, 25, 18%), and the orc's sank
  2.59 cm. `ARaceWithoutABodyDrawsTheDefault`'s new lookup assertion failed too. Restored, rebuilt, green.
- **`SpaceMMO.Walk.SprintIsWalkSpeedTimesTheMultiplier`** (new): `TopSpeed` is 600 walking and 1080 sprinting,
  never under a walk, and the model settles at it. **`EveryRaceTheServerSendsHasABody`** now also loads each race's
  blueprint through `AnimClassFor`, from the API's own race list, and checks it is `ABP_Human` or a child.
- **Client suite: `PASS: 307 tests, 0 failures`.**
- **The dedicated server is re-cooked**, since the pawn's code changed: `SpaceMMOServer` `Result: Succeeded`,
  compiling the pawn and walk model; `UnrealPak` and `ShaderCompileWorker` up to date; the cook made 654 packages,
  `ExitCode=0`. The four sprints and four blueprints are in the server's IoStore container (`UnrealPak <utoc>
  -List`), and `check-staged-server.ps1` passes.

**Not verified by anything automated:** how it looks in motion on screen. No headless run renders. In particular
the blend from run to sprint and back (about a sixth of a second each way at this acceleration), a jump taken
from a sprint, and how another player's sprint reads at a distance.

**Found, not changed:** the library's jog and walk slide (39% and 37%, above). Every race's run skates today, and
will look worse beside a sprint that does not.

### What a playtest has to say

**Restart the editor first**: `ABP_Human` and the clips changed under it. For two players, the re-cooked dedicated
server and `join.bat a` / `b`.

- **Each race sprints on its own legs.** Hold Left Shift while running forward. `SpaceMMO.ForceBodyRace 0`, 1, 2 and
  3 show the Humanoid man, the Martian, the elf and the orc; -1 gives your own race back.
  - Humanoid: a strong lean, arms driving past the hips, the heel folding up behind. Martian: a long, light
    stride, a slower turnover. Elf: upright, the heel kicked highest. Orc: lower and heavier, fists swinging round
    his chest.
  - **The feet stay put on the ground while planted.** Watch a foot against the ground texture at full sprint: it
    should not skate forward or back. The run beside it does skate (the library's jog, 39% too slow), which is not
    this task's.
- **Run to sprint and back**: press and release Shift while running. The blend lasts about a sixth of a second each
  way, and the legs should not cross or stutter in it: both clips land the left foot at the start and halfway.
- **Jump from a sprint**: the Humanoid man's jump start, on every race (176), with no pop from the sprint into it.
- **Two players**: the other player's sprint plays on their race's body, with their feet as planted as on their own
  screen.
- **How it would fail:**
  - **A sprint that looks like the run, only faster:** the client is older than the assets (restart the editor),
    or the log's drawing line, "animation as '...'", does not name `ABP_<body>_C` for that race.
  - **The Martian, elf or orc skating while the Humanoid man does not:** that race is playing `ABP_Human`, the
    Humanoid man's clip on its longer legs (the test measured exactly this as 18-31% too fast). Same log line.
  - **Feet dipping into the ground mid-stride:** more than the 0.5-1 cm measured. The test would have failed at
    1.5 cm, so this would be new.
  - **Legs crossing or stuttering between run and sprint:** the jog and the sprint out of step.
  - **The other player's sprint wrong and your own right:** the staged server is older than this
    (`check-staged-server.ps1`), or their race did not reach you (182's "race N's body" lines).
  - **A character standing in its bind pose:** its blueprint did not load; the log says so by name.

### Joe's playtest, 13 October: the run-to-sprint blend

*"Sprinting looks a bit odd when going from the normal move speed to sprint on all races - the arms and legs move
much differently outward/inward as compared to the normal movement animation. I'd like it to be more of a seamless
transition from move to sprint."*

**Measured before changing anything** (`tools/characters/ue_measure_run.py`, new: the run on each body, retargeted as
the game plays it, every joint's place across the body at each of its 33 keys, into
`tools/characters/run_shape.json`). The library's jog swings each hand diagonally, in across the chest at the front
of its stride and out past the hip at the back, and flares the knees as each leg swings through. The sprints swung
the arms straight fore and aft, further out, and held the knees in line:

| Body | Hand at the front of its swing, run → sprint (cm from the midline) | Knee, mean | Ankle, mean |
|---|---|---|---|
| Humanoid | 11.8 → 20.4 | 17.3 → 11.7 | 13.7 → 13.0 |
| Martian | 12.1 → 33.1 | 19.3 → 9.7 | 14.6 → 10.0 |
| Elf | 13.6 → 28.8 | 20.0 → 13.0 | 15.5 → 14.8 |
| Orc | 24.5 → 53.6 | 27.7 → 26.7 | 23.5 → 31.4 |

Every blend between the two dragged those joints sideways, up to 29 cm, in the sixth of a second a change of pace
takes. The sprint's arms had been placed by angles from the A-pose, which on the long-armed and wide-chested bodies
left the hands far out; the knees by a pole kept in the leg's plane.

**The test first: `SpaceMMO.Character.SprintKeepsTheRunsShape`.** For each race, a walker and another player's copy
at the walk (2 m/s), halfway to the run (4 m/s), the run (6 m/s), halfway to the sprint (8.4 m/s: the walker's own
`SprintMultiplier` set to 1.4) and the sprint, each held two seconds and measured for a second and a half; at the
halfway paces the blend space plays half of each neighbour. Off the drawn pose it reads, for the elbows, hands,
knees and ankles on both sides, the middle of each joint's sideways sweep and how wide it is (nearest and furthest
from the midline, which do not depend on how many strides the window catches, as a mean would), and fore and aft,
how far apart the balls of the feet reach on each whole step. It asserts:
- the sprint sweeps where the run does, within 2 cm, and as wide, within 3;
- halfway to the sprint, every joint stays between them, within 1 cm, and sweeps no wider than the wider of them,
  within 1.5;
- at both halfway paces, every step reaches at least three quarters as far as the shortest step at either end, and
  there are at least two to measure. Two gaits blended in step reach about as far as each other; out of step, one's
  forward leg is the other's back one, and the blend's steps come up short;
- and through the change itself, which is what Joe watched: Shift pressed half a second into the measured stretch,
  and released. Every joint stays inside the sweep the run and the sprint make between them, within 1.5 cm, and
  every step reaches three quarters as far as the shorter of theirs.

The library's own walk-to-run blend, which nobody has found odd, is reported beside it sideways as a yardstick.

**Run against the first sprints, 116 assertions failed** (the steps were not yet measured), with the numbers of the
table above, and something more: halfway to the sprint each ankle's sideways sweep was 11-19 cm wide (the
Martian's 18.2 cm, against 4.7 in his run and 0.1 in his sprint). A blend of two leg poses that disagree sideways
throws the feet out and in, worse than either: what Joe saw.

**First, the sprint takes the run's shape across the body, fraction by fraction.** Both clips land the left foot at
the start and halfway, so at the same fraction of their length both are at the same point of the stride. `sprint()`
now puts each joint where the run's is across the body at that fraction, and keeps its own motion fore and aft and
up and down, which is what makes it a sprint:
- **the elbow**, by turning the whole arm about the chest's forward axis; **the hand**, by turning the upper arm
  about its own length, which keeps the elbow a hinge, as a person carries a hand across the chest. At most 34°
  across and 61° about its length (the orc), each looked at in front and side renders;
- **the knee**, by turning its pole about the line from hip to ankle: the knee goes round a circle about that line,
  and the pole sets where on it;
- **the ankle**, by placing it, but a planted one is held still across the body where the run's was as that foot
  landed, since a planted foot cannot slide sideways; the run's drifts a centimetre and a half while down. The
  swing eases out the difference over its first third.

`GAITS` lost `narrow`: the run decides where the feet go across the body. `sprint_measure` reports each joint's
largest distance from the run's across the body (`LIMITS`: 1 cm for elbows, hands and knees, 2.5 for ankles) in place
of the knee-splay limit, since the knees now flare as the run's do. Its planted-step band tightened from 2 mm to
0.5: the Martian's foot came within 0.9 mm of the ground the frame before landing, arriving at 1.3 m/s, and counted
as a slide. `verify_export.py` the same.

In Blender, on every body: elbows, hands and knees 0.00 cm from the run's at every frame; ankles 1.06, 1.88, 1.03
and 0.92 cm; every planted step at 10.80 m/s; the leg limits held. Read back from the exported files: sag between
keys 0.76, 1.42, 0.54 and 0.55 cm (the Martian's up from 1.01, his feet now as wide as his run's). Key poses, front
and side: `docs/wip/191-sprint/<body>_sprint_keyposes_13oct.png` (git-ignored); the Humanoid man's video is
re-rendered too (`_preview_13oct.mp4`), the others' are still 11 October's. **These were imported without Joe
seeing them first**, unlike 11 October's: the fix could only be measured in game.

**That fixed both ends and not the middle.** Every assertion on the run and the sprint passed, each joint's middle
within 0.9 cm of the run's and its sweep within 1.6 cm as wide. But halfway, **both ankles of every race still swung
3.5-10.6 cm wider than in either clip**, the Martian's left knee 4.8 cm wider, and some middles strayed up to 3.4 cm
outside both (the orc's right hand): 36 assertions, the same 18 on the walker and on the copy.

**Because `ABP_Human`'s speed blend space had never synced its samples.** A blend space asset keeps its own samples
in step. An embedded one, whose samples are separate sequence players, does so only through a sync group
(`AnimNode_BlendSpaceGraphBase.cpp` opens a sync scope only when its group is not `None`), and `ABP_Human`'s was
`None`. So each sample's player kept its own clock from wherever it stood when its weight rose from nothing, and
the sprint came in at whatever point of its stride it happened to be, not the run's; matching them fraction by
fraction cannot help two clips playing at unrelated fractions. Every blend this blueprint has made was unsynced,
the walk to the run included. The importer now puts the blend space in sync group `SpeedBlend` and reads it back off
the compiled blueprint.

**In step, it also matters which step.** Synced by length, a blend space keeps its samples at the same fraction of
their length, and the run is planted for about a quarter of each stride, the sprints for an eighth to a sixth: by
fraction, the run's planted leg is averaged with the sprint's already folding one. So the importer reads each clip's
footfalls off its own feet, on the body it plays on (the ball of the foot within 1.5 cm of its lowest), and writes
them as sync markers, `LeftFootDown`, `LeftFootUp`, `RightFootDown` and `RightFootUp`, on a `Footfalls` track, every
run: eight on the run and on each sprint, two strides each. The engine then matches clips marker by marker
(`FAnimGroupInstance::Prepare`: the heaviest sample leads; with markers, every follower with markers follows them,
any without follows by length). The Humanoid man's sprint puts his left foot down at 0.486 and 0.986 of the clip
and up at 0.078 and 0.578; the run at 0.488 and 0.990, and 0.121 and 0.621.

**The walk, which the same group now keeps with the run.** The step measure was added for this, and found it: synced,
halfway from walk to run, **every race's legs reached only 18-30 cm apart on each step, against 57-76 cm at the walk
and 82-108 at the run.** The legs barely parted, a shuffle every time a character sets off or slows. The walk holds
one stride where the run holds two, so matched by length, the walk's left foot comes down while the run's right is
planted. Unsynced,
as they were before, the two drifted through each other, in step one moment and not the next: the same test on the
committed blueprints passed walk to run in its window and failed run to sprint, steps collapsing to 30-44 cm partway
through. So the walk is marked too (`LibraryGaits` in the importer, one stride: right foot down at 0.334, left up at
0.393, left down at 0.824, right up at 0.895), and halfway from walk to run every step reaches 64-83 cm.

The walk and the run are the library's clips, changed by this. A re-import of the library would drop their markers;
the importer puts them back on every run.

### What was verified, 13 October

- **Builds:** `SpaceMMOEditor`, `Result: Succeeded` from `UnrealEngineSource`, compiling the importer and the test
  after each change, and never a test run on an unchecked build. `SpaceMMOServer` likewise.
- **The importer:** `Result: OK`, 0 problems. Footfalls read and written on all six clips, read back off each; the
  blend space *"plays 0.00 anim_Idle, 2.00 anim_Walk_Fwd_Loop_L, 6.00 anim_Jog_Loop_Fwd, 10.80
  anim_HumanoidMale_Sprint, in sync group 'SpeedBlend'"*, read off the compiled blueprint; each child's override read
  back as on 11 October.
- **`SprintKeepsTheRunsShape`**, the walker and another player's copy identical to the tenth of a centimetre:

  | Race | Sprint against run, across: middle / width | Halfway to the sprint: outside / wider | Steps, cm: walk · halfway · run · halfway · sprint |
  |---|---|---|---|
  | 0 Humanoid | 0.8 / 1.1 cm | 0.4 / 0.5 | 57-58 · 64 · 82-83 · 98 · 106 |
  | 1 Martian | 0.9 / 1.4 | 0.4 / 0.2 | 76 · 83 · 107-108 · 123-124 · 134-136 |
  | 2 Elf | 0.9 / 1.8 | 0.5 / 0.3 | 72 · 79 · 101-102 · 122-123 · 133-134 |
  | 3 Orc | 0.9 / 1.5 | 0.8 / 0.8 | 67-68 · 75 · 97-98 · 109-110 · 116 |

  The yardstick, walk to run sideways: at most 0.1 cm outside its ends, and narrower than either. **Through the
  change**, every joint inside both paces' sweep, and the steps lengthen and shorten without a short one: Shift
  pressed, 100 → 106 cm (Humanoid), 127 → 136 (Martian), 125 → 134 (elf), 112 → 116 (orc); released, 106 → 83,
  136 → 99, 134 → 101, 116 → 97.
- **Seen red for each reason it exists**, every time on the walker and the copy alike, the assets each time checked
  out of `HEAD` and restored byte for byte afterwards:
  - **what Joe played** (the first sprints, the committed blueprints, the walk and run unmarked): **160**
    assertions. 108 at the ends, the sprint not where the run is; 24 sideways halfway; 8 steps halfway to the sprint
    (30-42 cm against 82-107); and **20 through the change itself**, 18 of them a foot thrown outside both paces'
    sweep as Shift went down or up (the Martian's right foot came within 0.8 cm of his midline on releasing it,
    against 10.0-16.9 cm at either pace) and 2 a step short. The test's first version, run against the same, failed
    the 116 of these that existed then;
  - the reshaped sprints on the committed, unsynced blueprints: **44**, the 36 sideways ones above and all 8 steps
    from run to sprint;
  - synced, the walk not yet marked: **8**, every one a step from walk to run.
- **`EachRaceSprintsOnItsOwnFeet`** still green on the synced blend: planted feet slide at 1072.3, 1075.4, 1072.7 and
  1069.9 cm/s against 1080, sinking 0.63, 1.30, 0.54 and 0.46 cm; the control 1410.6.
- **Client suite: `PASS: 308 tests, 0 failures`.**
- **The dedicated server is re-cooked**, since the test file changed and the content with it: `SpaceMMOServer`
  `Result: Succeeded`, compiling it; `UnrealPak` and `ShaderCompileWorker` up to date; the cook made 645 of 654
  packages (9 skipped by platform), `ExitCode=0`. The walk, the run, the four sprints and the four blueprints are in
  the server's IoStore container (`UnrealPak <utoc> -List`), and `check-staged-server.ps1` passes.

**Not verified by anything automated:** how any of it looks. The change of pace is measured at one moment of the
stride, half a second into the stretch, not every moment a player might press Shift. Nor the idle: it has no
footfalls, and below 1 m/s, where it outweighs the walk, the group syncs by length to the idle's clip.

### What a playtest has to say, 13 October

This replaces 11 October's *Run to sprint and back*. **Restart the editor first**: `ABP_Human`, the walk, the run
and the four sprints changed under it. For two players, the re-cooked server and `join.bat a` / `b`.

- **Run to sprint and back, on every race** (`SpaceMMO.ForceBodyRace 0` to `3`; -1 gives your race back). Hold and
  release Left Shift while running, and watch the arms and knees through the change: the hands should cross in
  front of the chest at the front of each swing and pass out by the hip at the back at both paces, the knees flare
  as each leg comes through, and nothing should move out and back in as the pace changes. This is Joe's report.
- **The sprint itself looks different** from what Joe approved on 11 October: the run's arm and knee shape, faster and
  longer. Most of all the Martian's and orc's arms, whose hands swung 21 and 29 cm further out. The new key poses
  are in `docs/wip/191-sprint/`, `_13oct`.
- **Walk to run, setting off and stopping:** in step for the first time. The legs should go from walk to run without
  a shuffle or a skipped beat.
- **How it would fail:**
  - **Arms or knees still moving out and in through the change:** the client is older than the assets (restart the
    editor), or the blend space lost its sync group (the importer's *"in sync group 'SpeedBlend'"*; the test would
    fail by 3.5-10.6 cm).
  - **A shuffle between walk and run, or the legs stalling between run and sprint:** a clip lost its footfall
    markers. A re-import of the library drops the walk's and run's; re-running the importer restores them, and the
    test would fail by steps of 18-44 cm.
  - **A hitch at the instant Shift is pressed or released:** a clip jumping into step as its weight rises, or as the
    lead passes. The test presses and releases it once each, at one moment of the stride; at another it would be new.
  - **The legs crawling at a slow push of a stick, below 1 m/s:** the idle leading the group and the walk following
    its length. Not expected with keys, which pass that speed almost at once.
  - **The other player's sprint wrong and your own right:** the staged server is older than this
    (`check-staged-server.ps1`).

### Joe's playtest, 14 October

*"Great, looking perfect now!"* Played on the editor after the 13 October rebuild. Task closed.

## 192 — Weapons: a 0–99 skill and an ability tree for every weapon

**The model decided and its rules built, 15 October ([ADR-0015](adr/0015-every-weapon-is-a-skill.md));
the trees themselves are next.** Belongs to **M6**. Joe's combat notes of 14 October are in
[design-bible.md](design-bible.md) §2, "Weapon skills"; they replace the design bible's `guns` and `melee`
skills (101).

### Decided by Joe, 15 October

Joe's starting list on 14 October, family and type "not set in stone": Laser Rifle and Laser Pistol
(Laser, ranged), Assault Rifle and Magnum (Kinetic, ranged), Saber (Force, melee), Staff (Force, ranged),
with at least one melee and one ranged weapon wanted in every family. Asked in three rounds, with Claude's
suggestion first in each; what was offered against each answer is in the ADR's alternatives.

- **XP split 80/20.** 80% to the weapon used, 20% divided among the others of its family and type. Offered
  against full XP plus 25% to each sibling, and 70/30.
- **The missing melee weapons: Cutter (Laser) and Daggers (Kinetic).** Claude offered Cutter and Breaching
  Hammer; Joe kept the Cutter and chose *"Daggers (same as Combat Knife, but call them Daggers)"*.
- **"Force" becomes Resonance**, keeping the weapons.
- **A separate healing weapon: the Focus** (Resonance, ranged), so it shares XP with the Staff. Offered
  against the Staff healing, and no healing weapon.
- **The tree ends at level 70, not 50.** Offered after measuring the curve: 50 is 0.78% of the XP to 99,
  70 is 5.7%, 80 (also offered) is 15%.
- **Twenty points, evenly from level 4 to 70**, about every three and a half levels. Joe first chose
  "every second level to the cap", worded for a cap of 50; at 70 that meant nothing until level 32, so it
  was asked again.
- **XP for damage dealt** (healing done, for the Focus). Offered against per hit and per kill.
- **Two trees per weapon, three actives equipped.** Offered against one tree, and four actives.
- **Ship weapons get skills and trees like on-foot ones, and never share XP with them**, even within a
  family. Hardpoints stand in for "two equipped".

### Built, 15 October

**`SpaceMMO.Domain/Combat/Weapons.cs`**: `WeaponFamily` (Laser, Kinetic, Resonance, Missile),
`WeaponType`, `WeaponMount`, `WeaponSkill.IsSiblingOf`, `WeaponXp.Share` (integer, conserving: the
rounding goes to the weapon used) and `WeaponTree` (`LevelOfPoint`, `PointsUnlockedAt`). Nothing calls
them yet; they are the rules the first weapon will be built against.

**Verified:** domain 532, 22 new in `Combat/WeaponTests.cs`, whose schedule test asserts the ADR's list
of levels literally. **Broken on purpose, each failing its own tests:** no sharing, the mount ignored,
the type ignored, the rounding remainder dropped, the schedule rounded down, and an off-by-one in points.

### Still open

- **Each weapon's two trees**: themes, actives, passives and capstones, eighteen trees on foot and six for
  ships. The bulk of the milestone's design. **The Laser family's are drafted** (15 October), for Joe
  to edit, with the family's shared rules in [weapons/README.md](weapons/README.md):
  [Laser Rifle](weapons/laser-rifle.md) (Marksman, Thermal), [Laser Pistol](weapons/laser-pistol.md)
  (Gunslinger, Overclock) and [Cutter](weapons/cutter.md) (Breacher, Slag). **The Kinetic family's too**,
  same day: [Assault Rifle](weapons/assault-rifle.md) (Assault, Specialist), [Magnum](weapons/magnum.md)
  (Hand Cannon, Six-shooter) and [Daggers](weapons/daggers.md) (Flanker, Skirmisher), on a proposed
  family mechanic, **rounds** (magazines, a cylinder, throwing blades), and a family effect, **Stagger**.
- **Decided by Joe on the Kinetic drafts, 15 October:** *"Rounds is the right mechanic- ammo does not need
  to be crafted or a separate item, just baked into the weapon. Everything else sounds great!"* Rounds and
  Stagger stand, a reload is free, and the three drafts are approved in outline; their numbers are
  untested.
- **Resonance, decided by Joe the same day:** its mechanic is **charge** built by landing hits (healing,
  for the Focus) and spent on heavy attacks and abilities, chosen from charge, a rhythm and an energy pool;
  its effect is **Dissonance** (enemies deal less), with **Harmony** its mirror on allies, chosen from
  Dissonance, Echo and a resonant link. **Drafted:** [Staff](weapons/staff.md) (Wavecaster, Gravity),
  [Focus](weapons/focus.md) (Mender, Warden) and [Saber](weapons/saber.md) (Duelist, Vanguard). That
  completes the nine on-foot weapons in draft.
- **Ship weapons, decided by Joe the same day:** gimballed within about 15° (against fixed-forward and
  turrets); hardpoints that vary by hull, the shuttle one and the freighter two, one weapon firing at a time
  and switched between (against two on every ship, and all firing together); the families' mechanics
  carry over, and missiles lock on and fire from a rack (against one ship-wide energy pool); and the shuttle
  is armed with one light hardpoint (against unarmed). Recorded in [weapons/README.md](weapons/README.md#ship-weapons).
  **Drafted:** [Beam Laser](weapons/beam-laser.md) (Lance, Burn), [Railgun](weapons/railgun.md) (Disabler,
  Point defence; the Disabler built on ADR-0006's disabling) and [Missile Rack](weapons/missile-rack.md)
  (Hunter, Swarm). That completes every weapon ADR-0015 names, in draft.

### The drafts' questions, decided by Joe, 16 October

Four rounds, each offered with alternatives; the details are in [weapons/README.md](weapons/README.md).

- **Ships:** ships have **systems** (engines, weapons, the hold) with health of their own; hardpoints come
  in **light, medium and heavy**; missiles are countered by a **module and** the Railgun's point defence;
  the Missile family has its own effect, **Shaken**.
- **Combat rules:** **diminishing returns** on control in PvP; the Focus heals its holder **at half
  strength**; healing earns XP **only undoing enemy damage**; on-foot and ship weapons do **little to each
  other** (about 5% one way, nothing the other); **hit zones** (head, body, legs) and **facing**; **no
  stealth**; the **XP rate waits for damage numbers**.
- **Abilities:** the Magnum's **Deafening and Around the corner are cut** (Rattled and Lucky bounce stand
  in, Claude's); everything else flagged stays, the PvP-sensitive ones under diminishing returns (Joe gave
  no preference on Challenge, Grapple slug, silent locks or Second wind).
- **The Scattergun is added**: Kinetic, ranged, sharing XP with the Assault Rifle and Magnum. Not drafted.
- **Decided by Joe on the Rifle's draft, 15 October:** heat is the whole Laser family's mechanic; weak
  points stay and **PvE will exist** (now on M6's roadmap line and design-bible §10, undesigned);
  Exposed stays, "fun if done right"; blindness and smoke "will need to be designed eventually".
- **The Scattergun's trees**: drafted 16 October ([weapons/scattergun.md](weapons/scattergun.md)),
  Brawler and Gatekeeper, for Joe to edit. Adding it made the Assault Rifle's and Magnum's splits 80/10/10.
- **Ship weapon names** (Beam Laser, Railgun and Missile Rack are the drafts'), and whether more families
  than Laser, Kinetic and Missile fly.
- **XP per point of damage**, decided to wait for damage numbers (16 October): health and weapon damage
  need a scale first. And whatever earns a future buffer or shield its XP.
- **Exposed, blindness and smoke** still want designing ([weapons/README.md](weapons/README.md)).
- **Seeding the skills** (101): when the first weapon exists, with `family`, `type` and `mount` authored
  on each skill. The skills screen will want grouping before twelve more rows arrive, which is interface.

**Also blocked on:** nothing recorded. The attack record in 104 was built by 194 on 16 October, with the
Laser Rifle firing. **No longer blocked on** 102, decided 16 October (ADR-0017), or on equipment slots, built 16 October
by 193 (this line named 179's, which was where the slots were first expected).

**The XP rate, decided 16 October (ADR-0017):** a weapon reaches 70 in about 50 hours of fighting with it,
which puts the XP per point of damage near 0.12, to be measured and set when the first weapon fires (194).
Damage comes from the weapon's crafted tier, not its level.

## 193 — Equipment: slots to wear weapons, armour and tools in

**Built, 16 October; waiting on Joe's playtest.** Belongs to **M4** ("equippable tools, weapons and armour"). Split out of 179,
whose "equipment design that does not exist" was the one blocker art did not hold: 179 keeps the armour
itself, and 192's two equipped weapons need somewhere to go.

### Decided by Joe, 16 October

Each offered with alternatives:

- **Slots: Weapon 1, Weapon 2, Head, Body, Legs, and one per tool type.** Armour is **head, body and
  legs**, matching the hit zones, so each piece protects hits to its zone, and 96 fits are drawn rather
  than 160 (against New World's five pieces, and one suit). Weapons: two, switched between (ADR-0015).
- **Tools must be equipped to work**, one slot for each tool type: *"I would like tool slots - and one slot
  for each tool type. Tools will need to be equipped in those slots to work."* Offered against tools
  working from the pockets, as they do today. Only mining has a tool so far.
- **New gear auto-equips into an empty slot**: a tool or weapon claimed from a job goes straight into its
  slot when that slot is free, otherwise to the hangar as now. The opening keeps working unchanged, and
  existing mining lasers are equipped the same way when this lands. Offered against teaching it with a
  quest step.
- **Equip anywhere, out of combat**, from your **pockets, your ship's hold, or the hangar you are docked
  at** (against only when docked, and any time; and against pockets only). There is no combat yet, so
  "out of combat" is a rule waiting for the first weapon to fire.
- **Worn gear does not count against what you carry** (6 m³ on foot; ADR-0014). Offered against counting it.
- **A separate equipment screen on L**, as mocked below, opening beside the inventory the way the station
  screen does; **drag an item onto a slot, or double-click it**, to equip, and the reverse to take it off.
  The figure in the middle waits for armour to have something to show (179): **slots now, a live render of
  your own character later**. Offered against a group at the top of the inventory; U and O; a live figure
  now, and a silhouette per race.

```
EQUIPMENT

            [ Head: — ]
  [Weapon 1]    O     [Weapon 2]
  Laser Rifle  /|\    — empty —
            [ Body: — ]
            [ Legs: — ]

  Tools
  [Mining: Crude Mining Laser]
```

### Decided by Joe while it was built, 16 October

- **The deposit prompt says "not equipped (L)"** when a laser is owned but not in its slot, with the key
  read from the binding; "you have none" still means none. Offered against "not equipped" alone, and
  leaving the wording as it was.
- **Equipment covers the station screen.** Docked with the station and inventory open, L puts equipment
  on the left and hides the station screen without closing it; L again brings it back, and Tab over
  equipment swaps back to the station. Offered against the last-opened closing the other, and three columns.
- **Equipping says "Equipped Crude Mining Laser"**, once the server agrees, the way a move says "Moved".
  Asked after the first build, which said nothing: a double-click with the equipment screen closed took the
  item out of the inventory with no word of where it went. Moving a weapon between its two slots says
  nothing, since that happens on the screen being watched.
- **Weapon slot names stay in the panels' heading capitals** ("WEAPON 1"), as first rendered, rather than
  the mock's "Weapon 1".

### What was built

**Server.**
- `Equipment.cs` in the domain: the six slots, the five kinds an item can be, and the rules (which kinds
  fit which slots, which categories may be which kinds, the first empty slot). `InventoryKind.Equipped = 3`
  is the container worn things sit in.
- Content says what slot an item goes in: `equipsAs` on an item. The validator requires it of every
  weapon, armour and tool, and checks the kind suits the category, so a tool nobody can ever equip, and so
  never use, cannot be authored. The crude mining laser is `MiningTool`.
- Migration `Equipment`: `item_defs.equips_as`, `item_instances.equipped_slot`, and a unique index on
  `(inventory_id, equipped_slot)` where a slot is set, so two items can never share one whatever route a
  later change takes.
- **`EquipmentService` is the only way in or out.** Both transfer routes refuse the Equipped container in
  either direction: a drag would otherwise leave a laser worn in no slot, or a slot set on one in the pockets.
  - Equip reaches the pockets, a hold, or the hangar where the character is docked. What comes out of a
    full slot goes back where the new item came from, and the swap is refused (`no_room`) if it would not
    fit there, rather than half of it quietly going somewhere else. Weapon 1 onto Weapon 2 swaps them.
  - The swap is two saves inside one transaction, because Postgres checks the unique index row by row and
    a swap written in one save collides with itself.
  - Unequip goes to the container a slot was dragged onto (reach and room checked, refused rather than
    rerouted), or with none named to the pockets, then the docked hangar, else refused.
- **Both tool gates now ask for the tool equipped.** Gathering's asked for it carried; industry's still
  accepted one *anywhere its owner had one* — the sibling of gathering's pre-94 rule, which had outlived it.
  Both read the same condition now, so they cannot disagree about whether somebody holds the laser.
- **Auto-equip** when a claimed tool's slot is empty, inside the claim's transaction; never over something
  worn. **`--seed` equips the best-condition tool** each character owns where their slot is empty, from
  wherever it is (the server tidying its own change, not a player reaching), so nobody's mining stops the
  day this lands. Idempotent.
- API: `POST /characters/{id}/equipment/equip` `{itemInstanceId, slot?}` and `/equipment/unequip`
  `{slot, toInventoryId?}`, refusals as 409 with the reason; inventory items carry `equippedSlot` (null
  when not worn) and `equipsAs`, and the Equipped container is listed with the others.

**Client.**
- The wire enums, and kind 3 read as Equipped. **Until this, any kind past 2 was clamped to the pockets**,
  so the old client would have listed a worn laser as carried and the Equipped container as a second pair
  of pockets — a drop target the server then refuses.
- `USpaceMMOEquipmentScreen` on L, built by `SpaceMMOBuildMenus` as `WBP_EquipmentScreen` from two slot
  Blueprints, `WBP_EquipmentSlot` ("Head: —") and `WBP_WeaponSlot` (name over item, "— empty —"), as in
  the mock. The figure is a stand-in in outline.
- The inventory no longer lists worn gear (worn is not carried). Double-click a wearable item to equip it;
  drag it onto a slot to choose the slot (only slots it fits light up); drag a slot onto a container, or
  double-click it, to take it off.
- The deposit prompt asks what the server asks — the tool in its slot — and says "not equipped (L)".
- `SpaceMMOLookPanels Equipment` and `Gear` (equipment beside the inventory, docked, the station hidden
  under it) for looking without a server.

### Not done, and why

- **"Out of combat"** waits for combat: nothing fires yet.
- **Only the mining slot can be filled in play.** No weapon or armour exists as content (192's are designs,
  179 is the armour). The weapon slots, the swap and armour fitting are proven by the tests and the sample
  look, not by play.
- **Worn gear and death (103)**: settled by ADR-0016 -- what is worn is kept and loses 10 condition a death; built
  19 October.
- **The live figure** waits for armour to have something to show (179).

### Verified, and how

- Suites: Domain 572, Data 278, API 108, client 313 (`scripts/tests.bat SpaceMMO 313`), all passing after
  the last change, against a build that said `Result: Succeeded`.
- **Every new rule was broken on purpose and seen to fail its own test**, then restored: on the server, the
  gathering gate back to carried, the industry gate back to anywhere, the swap in one save (Postgres
  refuses it, as the comment says), no auto-equip on claim, auto-equip over a full slot (the unique index
  refuses it), transfers allowed to touch Equipped, the backfill choosing the worst laser, the swap's room
  check removed, any hangar reachable, unequip ignoring the pockets' room, a named destination ignoring reach
  and ignoring room, Choose always picking Weapon 1, and the validator skipping `equipsAs`; on the client,
  kind 3 clamped to 2 again, the Equipped container listed again, and the deposit prompt counting an owned
  laser as enough.
- **The client's parse test reads the server's own JSON**: the inventory endpoint's answer with a laser
  equipped, captured from the API test that equips one. MiningTool is 5 as a slot and 4 as a kind there.
- `--seed` against the dev database applied the migration and equipped five characters' lasers (Boreth222,
  Prospector5752, Spelf, Orenthal, Ayla1204); a second seed equipped nobody.
- **Rendered**: `SpaceMMOLookPanels Gear shot` captured the screen beside the inventory, docked, matching
  the mock. Its log says the station overlay was open while it was not drawn: hidden, not closed.

**Not verified by anything but Joe's playtest:** dragging onto a slot, double-clicking either way, dragging
a slot onto a container, Weapon 1 onto Weapon 2, L, Tab over equipment, Esc's order, and the deposit
prompt's red line over a real rock.

### Learned on the way

- **Class defaults a commandlet sets on a widget Blueprint do not reach copies of it placed inside another
  Blueprint.** The weapon slot's "— empty —" was set on its class, saved in its asset (the bytes are there),
  and the copies inside the equipment screen still said "—": the screen's asset stores its own values for
  them. Seen in the first render, which is the only place it could be. What each slot says is now decided in
  C++ from the slot (`ItemLabel`, tested), and the two slot Blueprints differ in layout only.
- **`FParse::Value` stops at `,` and `)` unless told not to.** `SpaceMMOBuildMenus -Rebuild=A,B,C` has only
  ever rebuilt A — three Blueprints were asked for and one came back. Fixed there, and in its sibling: a
  `-BackendPassword=` containing either character arrived cut short, which would read as a wrong password.

## 194 — The first weapon, end to end

**Done: stage 1 built 16 October and passed Joe's two-client playtest on 18 October** ("All playtests passed!");
**stage 2 is 103's losses, which passed with 103** (reported 24 October). Belongs to **M6**. The
build that ADR-0015, ADR-0016 and ADR-0017 were decided for: one weapon, fired on foot, doing damage that
can kill, earning XP, with death costing what ADR-0016 says. Everything after it is more of the same.

**The weapon is the Laser Rifle**, Joe's first on the list, Laser family, ranged (192,
[weapons/laser-rifle.md](weapons/laser-rifle.md)), basic attack only: its heat (weapons/README), heavy
attack and trees come after the loop works.

What it needs, in order:
1. **Content**: the Laser Rifle as an item (`Weapon`, `equipsAs: Weapon`, styles as every crafted good)
   and a tier-1 recipe; `weaponcrafting`, the rifle's skill (family, type, mount authored, ADR-0015) and
   `constitution` seeded (101).
2. **Health** on every character, 1,000 at constitution 1 to 2,000 at 99, held by the server.
3. **Firing from Weapon 1** (193's slot): the dedicated server decides the hit, with the zone and facing
   multipliers of ADR-0017 (head ×1.5, legs ×0.75, back ×1.2). About 110 damage a second at tier 1.
4. **XP**: the weapon's share and its sibling's (`WeaponXp.Share`, already built), constitution's third, at
   about 0.12 a point of damage until measured.
5. **Who may shoot whom**: the attack record in 104, on the faction space built 14 October.
6. **Death** as 103 lays it out.

**Interface, all Joe's to approve first:** a health bar, the rifle's heat, hit feedback, and what dying and
coming back look like.

**Open before it starts:** what the first thing to shoot is. PvE is undesigned (192), so either another
player (two clients, as 182 was tested) or a target that exists only to be shot. **Answered by Joe, 16 October:
two clients**, another player.

### Decided by Joe, 16 October

Each offered against alternatives, Claude's suggestion first:
- **Health comes back out of combat, quickly**: 10 s after the last damage dealt or taken, 5% of the maximum a
  second. Offered against only by respawning, and always slowly.
- **The HUD**: your health as a bar with its number at bottom centre, where stamina's will go under it (195);
  the target's name and a thin bar over their head while you are hitting them; **damage numbers** where each hit
  landed, gold for the head (Joe chose these over the bar and marker alone); the crosshair flashing on a hit and
  red on a kill.
- **Health bars are red, always, and glow harder as health runs low** — Joe's change to the mock's ice blue,
  given with his yes to the rest.
- **The bolt is a bright streak** from the shooter's chest to where it hit, with a flash there, seen by both.
  Offered against an instant beam, and nothing.
- **Dying shows a panel with a Respawn button**: "Killed by Orenthal", where you will come back, and the button.
  Offered against coming back by itself after 5 s, and at once.
- The two refusal lines in the mock, approved with it: "You can't attack them here" and "Nothing in Weapon 1
  fires".

### Stage 1, built 16 October

**Server.**
- Content: `weaponcrafting`, `constitution` and the Laser Rifle's skill seeded (101, in part), the skill carrying
  its family, type, mount and XP rate; the **Laser Rifle** item (tier 1: 55 a bolt, 500 ms, 150 m) and its recipe
  (weaponcrafting 1: 6 plate, 10 scrap, the plate's world for its look). The validator holds a weapon to having
  numbers and a weapon's skill, and refuses weapons without constitution to take its third.
- `CombatHealth` and `Hits` in the domain: health 1,000 to 2,000 by level, regeneration by the clock, the zone and
  facing multipliers, XP per hundred points of damage and constitution's third.
- `CombatService` and service-only `/combat` endpoints: a hit judged by `Pvp.CanAttack` with the target's
  protection and **the attack record** (104's per-pair timestamp, built here), the weapon in Weapon 1, the damage,
  both characters' health stored as of now before the clock moves, XP for the damage that landed (not overkill),
  a death record on a kill; respawning at the last docked station, or the home world's first; status for the game
  server to replicate. Faction space is written onto the star system at seed, so the API never reads `data/`.
  Docking now remembers the last station after undocking.

**Client and dedicated server.**
- `USpaceMMOCombatComponent` on every character, attached by the server as gathering is: the **Fire** key (left
  mouse, never through an open screen), the aim point from the camera, and on the server the shot itself —
  `SpaceMMO::Shot` against each character's capsule in system space, then a physics trace for buildings and a walk
  along the shot against the height function for the ground (terrain has no collision, ADR-0013). Health is
  replicated as of the last fight and worked out on every machine by the API's rule, so bars fill with nothing
  sent. A change to Weapon 1, however made, is noticed in the client's own inventory and sent to the server.
- `ASpaceMMOBoltActor`, the streak, drawn by every client from the server's multicast.
- `USpaceMMOCombatHud` (`WBP_CombatHud`, built by SpaceMMOBuildMenus) and the crosshair's flash.
- The dead cannot move (`SetMovementLocked` on the pawn, replicated so the owner's prediction stops too) and get
  the cursor for the Respawn button.
- `SpaceMMOLookPanels Combat` and `Dead` show the HUD over sample numbers; `SpaceMMO.Fire` fires from the console.

### Verified, and how

- Suites: Domain 616, Data 295, API 112, client 317, after the last change, against builds that said
  `Result: Succeeded`.
- **Broken on purpose, each failing its own test**: on the server, no rule check, regeneration not kept before the
  clock moves, XP for overkill (the health check constraint refuses it first), no constitution share, protection
  ignored, no attack record, faction space not seeded, the last dock forgotten, no home fallback, the head
  unscaled, regeneration with no wait, a weapon without numbers; on the client, regeneration with no wait, the
  head threshold raised, front and back swapped, the glow with no floor.
- **The client parses the API's own JSON**: a status, a landed head shot from behind (99) and a refusal, captured
  from the endpoint tests.
- `--seed` applied the `Combat` migration on the dev database: the rifle and its skills arrived with their
  numbers, faction space sits on the system, and the three docked characters have a last docked station.
- **Rendered**: `Combat` and `Dead` captures match the approved mock with Joe's red. The first capture showed no
  damage number; two log lines measured it being placed, then thousands of pixels off screen, because the look
  harness's character is falling at 32.6 m/s and the sample's hit point stayed put. In play a number stays where
  the shot landed, which is right; the sample now follows the head.

**Not verified by anything but the playtest:** the key, the aim, a bolt between two machines, a hit landing,
health and bars on the other client, killing, the panel, the button and coming back at the station.

### Playing it

Two characters of **different factions** (friendly fire is never legal), the target **not under new-player
protection** (main story finished), and a **Laser Rifle in Weapon 1** on whoever fires. On foot every fight is
on somebody's homeworld: the local may fire first, the intruder only answer (ADR-0009). The dev database's pair:
Ayla1204 (playera, faction A, six of seven main-story quests done) and Orenthal (player, faction B, three of
seven), with no rifles yet. A rifle is a weaponcrafting job: 6 Structural Plate and 10 Scrap Alloy at any station.

### Not done, and why

- **ADR-0016's costs** — half the materials dropped in a lootable container, 10% wear — are 103, stage 2, built
  19 October.
- **Heat, the focused beam, the trees** come once the loop is played.
- **No rifle model, no aiming or firing animation**, and the dead stand where they fell: the streak leaves the
  chest, and nothing yet says a character is down except the bars and the panel.
- **The XP rate** is ADR-0017's estimate until fights can be measured.
- **Equipping "out of combat"** (193) can now be enforced, and is not yet.
- **The bolt drew grey-white, not its red-orange**, from the start until 19 October: its colour was set on a material
  instance, which `M_SimpleGlow` never reads (its colour is custom primitive data). Found by 103's crate, measured off a
  render; fixed there for both (`SpaceMMOGlow`).


## 195 — Stamina, and a dodge roll

**Stage 1 built 19 October and passed Joe's playtest 20 October** (below). **Stage 2, the pool's size and XP from
the `stamina` skill, built with 101 and passed Joe's playtest 25 October** (see 101). **A shot through the first
quarter-second of a roll passed 6 November**, on screen and in the logs, using `SpaceMMO.AutoDodge`, a switch that rolls
one client on a timer so one person can shoot it (below; Joe had said it could not be done managing two windows).
Building that switch found that the server's "was dodging, and untouchable" line could not tell a dodged shot from a
miss, and it now can. Reading the playtest found 208 and 209. **Still not reported either way:** the bar's flash on
a refused dodge.
Belongs to **M6** for the
pool, and to **M5** for the key, as sprint (136) did. Decided in
[ADR-0017](adr/0017-the-scale-of-health-damage-and-stamina.md):

- A pool of 100 at stamina 1, 150 at 99, refilling 20 a second after 1 s without spending.
- **Sprint drains it** while held, and at zero drops to a run. Sprint has been free since 136.
- **The dodge roll, on Left Ctrl**: about 4 m over 0.5 s in the direction of movement, backwards if
  standing still, untouchable for the first 0.25 s, 25 stamina.
- **Jumping is free** (Joe, against a small cost).
- `stamina` seeded (101), earning XP for stamina spent; the rate is content.

Needs a roll animation for every race, made the way 191's sprint was (Blender MCP), and a stamina bar
(interface). The untouchable quarter-second only means something once something can hit (194), and in PvP
the server and the client have to agree when a roll began.

### Decided by Joe, 19 October
Each offered against alternatives, Claude's suggestion first unless said:
- **The bar: thin amber, with its number**, under health at bottom centre: the same width, about two-thirds its
  thickness, amber so it never reads as health. Too little stamina for a roll flashes the bar once, nothing else.
  Offered against a bar with no words, and against one matching health's thickness.
- **Shown always, with health** -- Joe's choice against the suggestion of showing it only while not full.
- **One roll, made once on the Humanoid man and played on every race**, as the falls and the jump are. Offered
  against a roll per race (191's way).
- **Standing still, the dodge is a backstep hop**: low, upright, still facing the target. Offered against a
  backward roll.
- **Sprint drains 10 stamina a second** -- chosen by Claude, as ADR-0017 gives no rate: 10 s of sprint from a full
  pool at level 1, 15 s at 99. A config value; say if it is wrong.

**Joe's look at the first renders, 19 October:** "The hop doesn't look like it gains any air ... it should gain a
little air. The roll looks quite comical. It's so fast and unnatural. It should look as natural as possible." The
hop was redone with 20 cm under the feet at its peak (it had none: the clip plays in place and the character does
not rise, so the air has to be in the clip), and **approved**. The roll was a tucked ball turning once in 0.23 s; no
roll in 0.5 s can look natural, which led to:
- **The roll is the library's motion capture, about 1.1 s** (`anim_LandRoll_R`, 2.1 s as captured, played a little
  under twice as fast from its crouch to standing). Offered against a 0.5 s dive-dash on the feet, and a hand-made
  roll at about 0.8 s. **ADR-0017 is amended** for it.
- **The dodges carry as far as their motions do**: the roll 2.9 m at the capture's own speed through it, the hop
  about 1.5 m. Offered against 4 m for both (the body sliding about a metre mid-roll), and 4 m for the roll only.

### Stage 1, built 19 October
- **The walk model** (`FWalkState`, stepped by the server and predicted by the owning client): the pool, refilling
  20 a second after 1 s without spending; sprint spending 10 a second and, run dry, staying a run until let go (so
  the refill's trickle cannot flick it on and off); the dodge on a press **counter**, so a tap between two of the
  server's ticks is not lost and one press is one dodge; a dodge refused for want of 25 stamina counted, for the bar's
  flash. Through a dodge the character is carried along the ground by **the clip's own travel** -- the roll by
  `RollProfile`, its root frame by frame from the capture, the hop eased over 1.5 m -- and nothing steers it or
  jumps out of it. `IsUntouchable` is the first 0.25 s.
- **The roll** is `anim_Dodge_Roll`, the library's `anim_LandRoll_R` copied and locked to its root by
  `SpaceMMOImportClips` (which logs its root's travel, the profile's source), played from its crouch (frame 3) at
  1.8x: 1.09 s and 2.86 m. **The hop** is `anim_HumanoidMale_Dodge_Back`, made in Blender (`rig_character.py`'s
  `BACKSTEP`), 20 cm of air. Both play on every race from **a slot the importer added to `ABP_Human`** (each race's
  blueprint inherits it), blended in over 0.08 s and out over 0.2, so the body returns to running rather than
  restarting its blueprint.
- **The pawn**: Left Ctrl counts a press; stamina and the dodge travel in `FCharacterNetState`; each machine plays a
  dodge's clip once, the owner from its prediction and everyone else from the server's state; the roll faces the way
  it goes from its first frame, and the hop keeps facing forward. **Presses while dead do nothing, then or on coming
  back**: an empty input's count of none would have read as a press, and presses saved up would have fired at once.
- **The server's shot goes through** anyone in the untouchable start of a dodge, and its log line says so
  ("character N was dodging, and untouchable"), so a dodged shot is told from a missed one.
- **The bar**: `StaminaLabelText`, `StaminaValueText` and `StaminaBar` under health in `WBP_CombatHud` (rebuilt by
  SpaceMMOBuildMenus), amber, flashing once when a dodge is refused. The number rounds down: 24.9 is not a dodge.
- **Not yet:** the pool's size from the `stamina` skill and XP for stamina spent (ADR-0017 decisions 6 and 7), which
  need the skill seeded (101) and an API path; until then everybody's pool is 100, the level-1 size.

### Verified, and how
- Client suite 337 (10 new), against a build that said `Result: Succeeded`. The walk model's rules, step by step
  on flat ground: ten seconds of sprint and then a run that stays one until let go; nothing back for a second, then
  20 a second, never past full; refused at 24, spent at 25; the roll carrying its capture's 2.86 m in 1.09 s however
  hard it is steered; standing still, 1.5 m back still facing forward; untouchable at 0.2 s and not at 0.3; one press
  one dodge, a press mid-roll not queued, no jump mid-roll. **On a pawn standing on the planet, through the input
  RPC the server takes:** the press dodges alive (the control) and does nothing dead or on coming back. **Against
  the built assets:** both clips load, are locked to their roots and play on every race's skeleton, and the walk
  model's profile is the roll clip's own root to within 0.1 cm.
- **Broken on purpose, each failing its own tests:** presses while dead counted as dodges; sprint never running dry;
  the refill with no wait (four tests, all of which count stamina exactly); untouchable for the whole dodge; the
  roll's profile not taken from its crouch (the clip check and the roll's reach); the bar's number rounded up.
- **Rendered:** `SpaceMMOLookPanels Combat` shows the bar as the mock had it, "STAMINA 72 / 100" under health.
- **Not verified by anything but the playtest:** the key, a roll and a hop seen on both screens, the clips blending
  in and out of running, the roll facing the way it goes, a shot passing through the roll's first quarter-second
  (no headless test drives the server's shot), and the bar flashing on a refused dodge.

### Joe's playtest, 20 October
*"Dodging and sprint look good now with stamina."* **Passed**: the key, the roll and the hop, sprint spending the
pool. Not reported either way, so still only as verified as the list above says: a shot passing through the roll's
first quarter-second (the server log's "was dodging, and untouchable" line is how to tell it from a miss), and the
bar's flash on a refused dodge.

### `SpaceMMO.AutoDodge`, built 26 October
Joe: "build the auto-roll switch."
- **The switch:** `SpaceMMO.AutoDodge 2.5` in a client's console rolls that client's character every 2.5 s, left
  then right, so it stays where it was aimed at; `0` stops it. It presses dodge the way Left Ctrl does, one more on
  the press count, and holds a sideways step for 0.4 s from the press so the server's step sees the two together and
  rolls them as the client did (`FAutoDodge`, beside the walk model). Its input goes to the server like a player's, and
  the window need not have focus. Applied after `SpaceMMO.AutoWalk`, so the two can run together.
- **It says it ran:** turning it on or off is logged once, and every press is logged with the side and the stamina it
  found ("auto-dodge 3 pressed, rolling left, 85 stamina"), adding "refused" when there is too little or the last
  dodge has not finished. **The server now logs every dodge it begins** ("dodges (roll) on the server, untouchable for
  0.25 s"), which is what decides a shot.
- **The server's dodge line could not tell a dodged shot from a miss**, found reading it for this. It named anybody
  in the untouchable start of a dodge anywhere in the world, out of range included, on every shot that did not land:
  with a target rolling every 2.5 s, any miss in that quarter-second would have read as a dodge. Now the shot is
  resolved against the dodgers too, and only one it would have reached before it stopped is named, on a hit as well as
  a miss: "it went through character N, dodging and untouchable" (`SpaceMMO::Shot::DodgedBy`).

**Verified:** client suite 353 (3 new), against a build that said `Result: Succeeded`.
- `AutoDodgePressesOnATimerLeftThenRight`: off presses nothing; on presses at once, left, held through 0.3 s and let
  go by 0.5 s to whatever the player's own axes wrote; the next at the interval, right; off lets go at once, and on
  again presses at once.
- `AutoDodgeRollsInPlaceAndKeepsUpWithStamina`, through the walk model a frame at a time with nobody at the keys: a
  minute at 2.5 s is 24 presses, every one a roll, no hops, none refused; the first goes left by a roll and not forward
  or back, and after an even number it is back where it began. At 1.5 s some are refused, which is what the help's
  "2.5 keeps up" rests on.
- `AShotNamesOnlyTheDodgerItWentThrough`: the one in the line of fire, by their index; nobody for a shot aimed between
  two rollers (the old line's false dodge); the one off to the side when aimed at them; nobody behind cover or behind
  the one it hit.
- **Broken on purpose, each failing those tests:** no sideways step (every press a hop back, 1.5 m behind, 24 hops);
  a dodger named however far past where the shot stopped; always left (7.4 m away after a minute).
- **Found by the first run, and a fact about the roll rather than the switch:** the first roll settles 309.6 cm to
  the left, not the capture's 286. The capture is still moving at about 1.9 m/s on its last frame, and with nothing
  pressed ground damping bleeds that off over about 23 cm while the clip stands up. True of every roll since
  19 October; the roll's own test stops measuring when the roll ends, and Joe's playtest passed it. Recorded, not
  changed.
- **Not verified by any test:** `TraceShot`'s use of the dodgers (no headless test drives the server's shot, as
  before), the console variable reaching the pawn, and the server's new dodge line. The playtest below is their
  check; the staged server was re-cooked with them.

**For the playtest:** two clients, one character each. In the target's console, `SpaceMMO.AutoDodge 2.5`; from the
other window, keep shooting at them. The rifle fires every 0.5 s and the window is 0.25 s in 2.5, so roughly one roll in
two catches a shot. Look for a bolt passing through a rolling body with no damage number, then in the staged server's
`SpaceMMO.log` for "went through character", each a little after a "dodges (roll) on the server" line. **How it
fails:** "went through" never appearing while hits keep landing on the roll's first frames is the untouchable window
not working; "auto-dodge ... pressed" lines in the target's log with no "dodges ... on the server" lines is the press
not reaching the server; a hop where a roll was expected is the step arriving without the press.

### Joe's playtest of the roll's quarter-second, 6 November
*"I ran the test and everything looked good visually!"* **Passed**, and the logs agree (`ClientA.log`, the target;
`ClientB.log`, the shooter; the staged server's `SpaceMMO.log`; 14:46:09 to 14:47:13 UTC):
- **The switch ran:** on and off logged once each; 26 presses, 13 each way, none refused; stamina never under 95.
- **The server began 26 dodges**, one for each press.
- **Nine shots went through**, of 26 fired: "it went through character 11, dodging and untouchable", no answer asked of
  the API and no damage. Ten landed, seven plainly missed. Under the old line a miss in the window would have read as
  a dodge; the seven are named as nothing.
- **No hit landed inside a window.** Shots 4, 14 and 19 share a server frame with a dodge beginning, but are logged
  before it: the shot's RPC comes first and the step that begins the dodge after. Shot 21, five frames into a roll,
  landed after the window.
- **Four of the nine are logged 0.39–0.58 s after their roll began, by the clock.** Only one to four frames, by the
  server's count: the window is judged on simulated time, a shot is judged at the start of a frame before that frame's
  step, and those frames stalled (208). Not the rule failing; on a stalling server it stretches, by the clock.
- **Two of the 26 were hops on the server**, where the target's screen rolled: presses 8 and 15. They reached the
  server 500 and 494 ms after being pressed, after the switch's 0.4 s sideways step had ended. Every other press
  arrived within 301 ms and was a roll, so the hold explains all 26. A hop is untouchable the same way, so the test
  stands. What it shows about real presses is 209.
- **How long a press took to reach the server:** 3–500 ms up to the last shot, 6–36 ms for the five after it. So in
  a fight, a roll's quarter-second on the server began up to half a second after it did on the target's screen.

## 196 — Repair at a station

**In progress: the look and the open rules decided by Joe, 24 October (below); the backend built 25 October (below);
the client's REPAIRS section built 6 November (below), on branch `claude/196-repairs-client-4d6f1a`. Next, Joe's
merge, a re-cook and a playtest, which is the only thing that can show a repaired rifle firing.** Belongs to
**M6**, with death, and to **M4**'s gear that matters. Decided in
[ADR-0016](adr/0016-death-costs-materials-and-gear-wears.md):

- Any station's industry bay repairs an item, for materials (some of what it is made of) and credits.
- Repair restores condition to the item's maximum and **lowers the maximum a little**: 2 points in Joe's
  preview, so an item dies and is repaired about sixty times before it is worn out.
- A broken item (condition 0) is kept, and unusable until repaired: the tool gates already refuse it.

Needs a maximum condition on every instance (a column), what each repair costs (content, per item or per
category), and what "worn out" means at the bottom: unusable for good, or gone. **103's wear was built 19 October**:
every death now takes 10 condition off what is worn, so a rifle worn ten deaths is broken, and stays broken until this
exists.

### Decided by Joe, 24 October
Each offered against alternatives, Claude's suggestion first:
- **A REPAIRS section in the Industry tab**, under JOBS: every damaged item the character wears, carries, or has in
  this station's hangar, with where it is (worn, pockets, hangar), a condition bar and "40 / 98", BROKEN in red at 0.
  Clicking one opens it like a recipe row, showing the materials it needs against what is here and the credits; the
  bottom bar's note says what the maximum falls to ("max 100 → 98") and its button becomes "Repair Mining Laser
  250 cr", without the runs count. Offered against a sixth tab, and against a Repair button on the item in the
  inventory and equipment screens while docked. The mock Joe approved, copied here on 6 November from the session's
  question, where nothing would have kept it. Its numbers are illustrative and predate the rates below: a full repair
  is 100 to 82 and 15 cr.
  ```
                      BORLASH
   1 Market [2 Industry] 3 Quests 4 My orders 5 Ships

   RECIPES
    Ferrite Plate x2               40 s  refining lv 2
    Crude Thruster x1          2 m 0 s  shipcrafting lv 3

   JOBS
    Ferrite Plate x2                   READY  [ Claim ]

   REPAIRS
    Laser Rifle    worn    [####......]   40 / 98
   +------------------------------------------------+
   | Mining Laser   worn    [..........] BROKEN 0/100|
   |   Ferrite Plate 2/2   Crude Lens 0/1    250 cr  |
   +------------------------------------------------+
    Spare Laser    hangar  [########..]   82 / 100

   max 100 -> 98       [ Repair Mining Laser  250 cr ]
  ```
- **Instant**: pay and it is done. Offered against a timed job in JOBS.
- **The maximum lost is in proportion to what is restored**: 2 per 100, so topping up 90 to 98 costs almost
  nothing. Offered against a flat 2 per repair (the preview's), which makes never repairing until broken the thrifty
  play, so near-broken gear would be carried into fights. Needs the maximum kept finer than whole points (or the
  fraction carried) so small repairs are not rounded to nothing or to a whole point. **The rate sets the
  lifetime** (worked in ADR-0016's amendment), so it was asked separately: **18 per 100, about 50 deaths**, keeping
  the preview's lifetime (Joe, 24 October). Offered against 10 per 100 (about 90) and 2 per 100 (about 450, which
  the mock's "max 100 → 98" had shown). A full repair from 0 takes 18; one death's top-up about 2. A config value.
- **Worn out is gone**: when its maximum is used up the item is destroyed, and the repair that will do it says so on
  its button first. Offered against kept but never repairable, and scrapped for some of its materials.
- **What a repair costs** (Joe, 25 October, asked once the rounding problem was seen): **materials**, a quarter of
  the item's recipe inputs for a full repair (0 to the maximum), in proportion for less; **the fractions are carried**
  -- each item keeps a tab of what it owes, and a whole unit is charged whenever its tab reaches one, so every repair
  costs exactly its share. Offered against rounding to the nearest (top-ups free of materials) and rounding up (ten
  top-ups about five times one full repair, which brings back the incentive to wait until broken). **Credits: the
  industry bay's crafting fee for one run** (`IndustryFees.ForJob(1)`, 15 cr at the draft rates) for a full repair, its
  share for less, rounded to the credit. Offered against a price authored per item, and materials only. An item with
  no recipe needs an authored cost; none exists yet.

### Backend built, 25 October
Joe, 25 October: "start on 196's backend".
- **The rules** (`Repairs`, Domain). Every item keeps a maximum in hundredths of a point (`item_instances.
  max_condition_hundredths`, 10000 new; every existing item migrated at 10000). A repair restores the whole points
  between the condition and the maximum's whole part, takes 18 hundredths off the maximum for each, and brings the
  condition to the new maximum's whole part. 18 per 100 is exactly 18 hundredths a point, so nothing rounds. Each
  item keeps a tab per material in ten-thousandths of a unit (`repair_tabs`): a quarter of the recipe per 100 points
  goes on it, and whole units are charged as it reaches them. Credits are `IndustryFees.ForJob(1)` times the points
  over 100, to the nearest credit, half up, so three points or fewer is free.
- **The service** (`RepairService`). Only docked at the station; only what the character wears, carries, or has put
  away in that station's hangar. Materials come from the hangar first and then the pockets, in any style, the item's
  own first. Credits are a `RepairCost` ledger entry naming the item. The character is locked and then the item, so
  two repairs of one item at once charge once. **Worn out**: the item is destroyed, taken out of its inventory and its
  slot so another can be equipped there, its tab deleted, and nothing charged.
- **The API.** `GET /industry/repairs?characterId=&stationId=` lists every damaged item there, worn first, then
  pockets, then hangar, each with its condition and maximum before and after, `wornOut`, `priced`, the materials
  (units now, held here, owed after) and `creditsMinorUnits`. `POST /industry/repairs` with `characterId`,
  `stationId` and `itemInstanceId` repairs it. Refusals are 409s with a reason, as a job's start is: `not_docked`,
  `not_here`, `not_damaged`, `no_recipe`, `insufficient_items`, `insufficient_funds`. Every item in
  `/characters/{id}/inventory` now carries `maxConditionHundredths` too, for "40 / 98" wherever an item is shown.

**Decided by Claude where Joe's answers left it open, each a line to change:**
- **"Worn out" is a maximum below 10, one death's wear**, so the next death would break it whatever its owner did.
  It is the threshold the "about 50 deaths" Joe chose was worked from: repaired after every death, an item comes back
  from 50 and the 51st repair destroys it. The other reading of "used up", below one point, keeps a few more repairs
  in which an item breaks on every death, about 60 deaths in all (`Repairs.WornOutBelowHundredths`).
- **The repair that wears an item out charges nothing**, since nothing comes back for it.
- **Only whole points restored are charged against the maximum.** A maximum of 98.20 allows 98, and the fifth of a
  point it never gives back costs nothing.
- **The item's acquisition value is unchanged by a repair**: upkeep, not cost.
- **A ship standing outside is not in the bay**: put it away first.
- **An item nothing makes is listed unpriced and refused** (`no_recipe`). None ships, and a test against the pack
  keeps it so. Where several recipes make one item, the current one prices it, then the first made; none do.

**Verified, and how** (25 October):
- Suites: Domain 609 (29 new), Data 343 (16 new), API 131 (5 new).
- **Against the shipped pack:** `EveryItemThatWearsCanBeRepairedTests` loads `data/`, gives a character a broken one
  of every item that wears, and quotes them through the service: every one priced, 15 cr, and each material exactly
  a quarter of its recipe, charged and on the tab together. Counted against the pack, never a literal.
- **The wire:** `RepairEndpointTests` writes what the API sends to its test output. A broken mining laser:
  `{"itemInstanceId":1,"itemDefId":2,"itemKey":"crude_mining_laser","name":"Crude Mining Laser","category":4,
  "style":0,"kind":0,"condition":0,"maxConditionHundredths":10000,"conditionAfter":82,"maxConditionAfterHundredths":
  8200,"wornOut":false,"priced":true,"materials":[{"itemDefId":1,"itemKey":"scrap_alloy","name":"Scrap Alloy",
  "units":2,"held":5,"owedAfterTenThousandths":0}],"creditsMinorUnits":1500}`, and the repair's answer
  `{"itemInstanceId":1,"destroyed":false,"condition":82,"maxConditionHundredths":8200,"charged":[{"itemDefId":1,
  "units":2}],"creditsMinorUnits":1500}`. Enums are numbers, as everywhere else on the wire.
- **Broken on purpose, each failing tests:** a flat 2 a repair (8 tests); the tab not carried (4); units rounded up
  (5); credits floored (3); worn out at 10 rather than below it (2), or below one point (2); the maximum charged for
  its fraction too (3); the pockets before the hangar (1); the slot kept by a worn-out item (1); a ship standing
  outside listed (2); the new maximum not saved (3); **both locks taken out** (the two-at-once test: both repairs
  charged). Either lock alone passes that test, as each serialises the two.
- **Seeded** into Joe's database on 25 October: migration `Repair` applied, all 11 items at a maximum of 100.00 and
  none outside the new constraint. His rifle and mining laser are at 90 from the evening's fight: a top-up each.

**Not verified:**
- **Nothing on screen**: the client half is not built. (Built 6 November, below.)
- **A repaired weapon in the game server's hands.** The server reads the loadout only when a character joins or asks
  it to (`RequestLoadoutRefresh`, which equipping uses), and fires nothing while it holds no weapon name
  (`SpaceMMOCombatComponent.cpp`, the shot's first check). A broken rifle reads as nothing in hand, so the REPAIRS
  button must ask for a refresh, or a repaired rifle stays silent until the next sign-in.

### Decided by Joe, 6 November: what the mock did not cover
Each shown as a sketch against alternatives, Claude's suggestion first unless said. The sketches used the numbers the
API sends.
- **The repair that destroys says Destroy, and takes two presses.** The note reads "worn out: this destroys it" in
  red; the button, plain rather than ice, reads "Destroy Mining Laser" with no price, and the first press turns it into
  "Click again to destroy". Choosing another row cancels it. **Joe took the two presses over Claude's suggestion of
  one.** Also offered: keeping the 24 October words, "last repair: it wears out at 0", on a Repair button. Those read as
  one more working repair, when the press destroys the item and gives nothing back, and it can hit an item that still
  works (5 / 10 is destroyed too, since its maximum would fall below 10).
- **An item nothing makes is listed, opens to say why, and its button is greyed**: "nothing makes this, so no repair
  can be priced" on the row, "cannot be repaired" in the note. Greyed because `priced` is the server's own verdict, so
  it does not break the rule that Start stays pressable when short. Offered against pressable, reading the refusal;
  and against leaving it off the list.
- **Refusals are in the player's words**, one line per reason in the red message stack, naming the item or material
  from the row: "Dock at a station to repair", "Mining Laser is not here any more", "Mining Laser needs no repair",
  "Nothing makes Mining Laser, so it cannot be priced", "Short of Scrap Alloy for this repair" ("short of materials"
  past two names), "Not enough credits: this repair costs 15 cr". A reason the client does not know falls back to the
  server's sentence. After any refusal the list is asked for again, so a stale row corrects itself. Offered against the
  server's sentences, which are written for a log ("Character 7 is not docked at station 1.").
- **A top-up with nothing due says so.** Materials charging no whole unit drop off the line; with none left it reads
  "no materials this time". A repair costing nothing says "free", on the row and the button, rather than "0 cr". Offered
  against listing every material with its zero ("Scrap Alloy 5/0"), and against showing the tab in fractions.
- **With nothing damaged the heading stays**, with the note "nothing damaged", as JOBS says "none running". Until the
  first answer lands it says "checking", so an unanswered list never claims nothing is damaged. Offered against hiding
  the section.
- **The rest, as sketched:** the world's tag on each row, as JOBS has it. Short of materials works as a short recipe
  does: red counts, button still pressable, the server decides, and the note adds "short of Scrap Alloy". Materials
  count the hangar and the pockets, which is where a repair takes them from. Where the whole maximum does not move the
  note gives hundredths, "max 98.90 → 98.54", not "max 98 → 98". A repair says "Repaired Laser Rifle: 82 / 82" in green,
  the row leaves the list, and the bar goes back to the selected recipe; a destroy says "Mining Laser wore out and is
  gone". Clicking a recipe shuts an open repair row.

### Client built, 6 November
To the mock above and the decisions above it.
- **The wire.** `FBackendRepairQuote`, `FBackendRepairMaterial` and `FBackendRepairResult`, read by `ParseRepairQuotes`
  and `ParseRepairResult`. `FBackendFailure` gained `Reason`, read from any body that has one, because the player's
  words key off it and `Message` is written for a log.
- **The calls.** `USpaceMMOBackendClient::FetchRepairs` and `RepairItem`. The list is asked for on opening the Industry
  tab, on arriving somewhere with it open, after a repair or a refusal, and on the two-second poll **only while the
  Industry tab is showing**. A refusal of the list is not shown: it means the player undocked between two polls.
- **The words.** All of them are pure statics on `FSpaceMMOStationWork`: `BuildRepairRows`, `BuildRepairBar`,
  `RepairPress`, `RepairDoneLine`, `RepairRefusalLine`. The bar is the same `FSpaceMMOStartBarText` as a recipe's, with
  `bRepair`, `bCanPress` and `bDestroys` added, so the overlay still fills one bar.
- **The row.** `USpaceMMORepairRow` and `WBP_RepairRow` (`SpaceMMOBuildMenus -Rebuild=WBP_RepairRow`). `SpaceMMOStylePanels`
  sets the overlay's `RepairRowClass` and makes `RunsBox` a bound part, so the count can go while the bar is a repair's.
  **That commandlet re-saves everything it touches**: four unrelated Blueprints came back changed and were restored, so
  only `WBP_StationOverlay` and `WBP_RepairRow` are in the commit.
- **After a repair** `ASpaceMMOPlayerController::HandleRepaired` asks the possessed pawn's combat component for
  `RequestLoadoutRefresh`, destroyed items included, and logs that it did. **Docked with nowhere to step out** the
  player is in the ship, which has no combat component (`AttachGathering` puts it on `ASpaceMMOCharacterPawn` only), and
  it logs that instead. Nothing is lost there, read from the code rather than played: the pawn they step out as is told
  its character, and `SetCharacter` reads the loadout.
- `SpaceMMOLookPanels Station Industry <word> shot` opens the sample row for `repair`, `topup`, `free`, `wornout`,
  `confirm`, `unpriced` or `repairshort`, or empties the section with `nodamage` or `checking`.

**Decided by Claude where Joe's answers left it open, each a line to change:**
- **The bar is measured against the whole maximum**, so it says what "40 / 98" says, not 40 out of 100.
- **"Click again to destroy" is also taken back by changing tab, closing the overlay or covering it** with the equipment
  or loot screen. Joe said choosing another row cancels it; a button still asking when the player comes back to it would
  be one press from destroying something they had stopped looking at. It has no timeout otherwise.
- **A fast double-click counts as both presses.** Not guarded: Joe chose two presses, and a delay between them was not
  offered. One line if the playtest finds it too easy.
- **A destroy's message is in the warning tone**, "nothing was gained", not green. The note "cannot be repaired" is red.
- **The button greys while a repair is on its way**, until the list that follows the server's answer lands, so a second
  press cannot be refused as `not_damaged` straight after the line saying it worked.
- **Clicking an open row leaves it open**, as a recipe's does.

**Verified, and how** (6 November):
- **Client suite: 370 tests, `PASS`, 0 failures** (`scripts/tests.bat`), against a build that said `Result: Succeeded`,
  compiled with `-DisableAdaptiveUnity` so every file sat in its unity blob as a later build will put it.
- **Against what the API really sends.** The list and the answer are task 196's wire JSON above. The worn-out list, the
  destroyed answer and three refusals (`not_docked`, `not_damaged`, `insufficient_items`) were captured for this from
  `RepairEndpointTests`, in a private database dropped afterwards. Each is followed through to the words on screen.
- **Broken on purpose, 27 rules in three batches, each build checked for `Result: Succeeded` and for having compiled,
  each rule failing the assertion that names it:** the maximum rounded rather than divided; the pockets called the
  hangar; the bar against 100; materials charging nothing still listed; "0 cr"; the note always whole; being short
  greying the button; one press destroying; unpriced checked before worn out; an unpriced repair pressable; an open
  repair leaving the recipe open; the done line told from the quote, not the answer; every row saying what it takes;
  one point reading BROKEN; "15.00 cr"; a press or the button not stopped while one is on its way; `wornOut` and
  `maxConditionAfterHundredths` read by a wrong name; the reason not read; clicking the selected recipe leaving a
  repair open; the loadout not asked for; the repaired row left open; any row shut by a repair; the server's sentence
  shown; every material called short; an item with no id kept. Sources restored and compared byte for byte.
- **The Blueprints.** `SpaceMMO.Panels` holds `WBP_RepairRow` to its seven parts and the overlay to `RepairRowClass` and
  `RunsBox`, and failed with the row taken away.
- **Rendered** (`SpaceMMOLookPanels`, 1920 x 1080, `-BackendUrl=http://localhost:9`), every state looked at: the broken
  laser, a top-up, free, worn out, the second press, unpriced, short, nothing damaged, checking, and a recipe with the
  bar back. Each matches the mock and the sketches. "Crude Mining Laser" stops about 20 px short of the place column:
  the longest name that repairs, and it never carries a tag. A longer name with a tag would push the figures out of
  the row.

**Not verified:**
- **A repaired rifle firing.** The test proves a repair reaches `RequestLoadoutRefresh` by the log line beside it, on a
  bare pawn with no server behind it. That the game server then reads the loadout and fires is the playtest's.
- **Anything against the real API from the game.** The JSON is real; the requests themselves have never left a client.
- **The dedicated-server target was not compiled here**: from a fresh worktree it holds the build mutex for most of an
  hour (task 103 says so). It compiles in the main checkout after the merge, before the re-cook.
- **Taking back the first press on changing tab or closing the overlay** has no test: the overlay needs a live widget.
  Row and recipe are tested. It is on the checklist.

**Left open:** the inventory still shows "cond 82" and the Ships tab "82%", without the maximum the API now sends. A
hull at 82 / 82 reads as 82% there, and wants Joe's word on how it should read before anyone changes it.

**Learned.**
- **`SpaceMMOLookPanels` runs itself again 2.5 s before the capture and puts the sample data back.** A look that changes
  the data has to go in its variant list or it captures the unchanged panel, which is what `nodamage` would have done.
- **`Send` has one exit that never reaches the callbacks**, with no session: it only broadcasts. Anything held until a
  callback runs, as the repair's in-flight guard is, has to clear itself there too.
- **A poll can answer while a POST is still out**, and clear a guard early. Only the list asked for after the POST's
  answer settles a repair.

## 197 — Docking never counted toward quests, so nobody could finish the main story

**Fixed 17 October; Ayla's quest counted by the seed and waiting to be turned in.** Found by Joe on 16 October
setting up 194's playtest: Ayla flew to the Capital and docked at Borlash, and "Out of the Gravity Well" stayed
at nothing, with no way to hand it in.

**The cause.** The quest engine has taken Dock events since M1 (`QuestService.RecordProgressAsync`'s own comment
names them), and nothing ever sent one: only gathering and industry report progress. So the last main-story quest
could not be finished by anybody, and since new-player protection lasts until the main story is done (ADR-0008),
**nobody could ever leave protection** — which is what would have stopped 194's playtest at the first shot. The
dev database confirms it: no character has ever completed `intro_fly_to_capital`. Task 145's notes had assumed it
worked ("a character who starts at the Capital finishes it standing still").

**Why no test caught it.** Every quest test fed its events in by hand. They proved the engine counts a dock event
and never that anything sends one — CLAUDE.md's "feed in the real value", one layer over.

**The fix.**
- `DockingService.DockAsync` reports a Dock event for the station, in the docking's own transaction.
- Being docked there already counts: when the quest is taken, and when the step before a Dock step finishes.
- `--seed` counts where everybody is docked, once, for characters who docked before docking counted. On the dev
  database it moved Ayla's quest to Ready to Turn In.
- **The siblings:** Travel and Talk are objective types the engine accepts and nothing raises either. No content
  uses them, so nothing is stuck; the validator now refuses them, so no quest can be authored that nobody could
  finish, until something raises them.

**Verified:** Domain 618, Data 300, API 112. `DockObjectiveTests` go through `DockingService` as the game server
does: docking at the target finishes the quest and pays, elsewhere does nothing, already docked counts at accept
and when the step before finishes, and the seed counts once and then finds nothing. Each part broken on purpose
fails its own test. One full data run took 7 min 19 s against the usual 50 s, with Joe's game and API running on
the same Postgres; a re-run took 50 s with no test slower than 2.2 s, and the cause was not found.

**For Joe:** turn the quest in from the station's Quests tab. Restart the API, or docking will not count again
until it is: the running one predates the fix.

## 198 — Shots feel late: measure the delay, and draw your own bolt at once

**Stage 1 built and played, 18 October. Stage 2 measured 18 October, fixed and played 19 October: the queue is
gone, "much better" in Joe's fight; what is left is each round trip's cost under load, task 202.** Belongs to
**M6**, with 194. Joe's two-client fight on 17 October: "some lag in the combat and the
damage appearing after 'shooting' each other".

**Measured from the 17 October logs, before changing anything.** The server logs a hit when it traces it, before
asking the API; the shooter's client logs "hit for N" when the answer arrives. All three logs share one clock.
- Server trace to the shooter's confirmation: **105–141 ms** on localhost, and **547 ms for the first hit**.
- `CombatService.HitAsync` alone, timed against the test database: **about 20 ms warm, 183 ms cold** (EF Core
  compiling the hit's queries the first time). That is most of the first hit's stall.
- HTTP to the API on localhost, timed with curl against a scratch copy: **about 1 ms**; a warm status call is 6 ms.
- The engine's HTTP thread is the event-loop one on both client and server (`CreateHttpThread using
  FCurlMultiPollEventLoopHttpThread` in both logs), so it has no 33 ms idle sleep. Its completions are handed to
  the game thread, and the dedicated server ticks at 30 Hz: up to 33 ms there.
- That accounts for about 60 ms of the 105–141. **The rest is unexplained**, and the leg from the click to the
  server has never been logged at all.
- **Ruled out:** the service-credential check (a byte compare), the HTTP thread's idle sleep (not the thread in
  use), `localhost` resolution (curl times `localhost` and `127.0.0.1` alike).

**The shooter's own bolt waited for the server**, too: drawn only from the server's multicast, so a round trip
plus a server frame after the click, before anything about damage.

### Decided by Joe, 18 October
- **Your own bolt is drawn the moment you click**, along your own aim; everyone else still sees the server's.
  Damage numbers still wait for the server. Offered against waiting for the server, as before.

### Built, 18 October
- **Every shot is numbered by the client that fired it**, and each machine logs it under that number:
  - the shooter: `Combat: shot N sent.`, `shot N came back from the server X ms after the click.` (the server's bolt
    arriving: the round trip), and `shot N hit for D, X ms after the click.` or `shot N refused, ...`;
  - the server: `character C hit character T with shot N, ...` or `fired shot N; it stopped ...`, then `shot N
    answered in X ms, Y ms after it arrived.` (the API as the game thread sees it, frame wait included), and
    `shot N from character C dropped, X ms after the last.` -- a click the cooldown refused, which was silent and
    looks exactly like lag from the other end;
  - the target: `Combat: health H of M as of the last fight (was B).`, on its own machine.
  All four logs share one clock, so the legs subtract.
- **The shooter's own bolt is drawn on the click**: the client traces the shot the way the server does (one
  function, `TraceShot`, for both) and draws it; the server's multicast skips the shooter's own screen.

### Verified, and how
- Client suite 321, against a build that said `Result: Succeeded`. Nothing here has a headless test: the numbering
  is log lines, and the bolt drawn on the click needs two machines and a world. **Both are the playtest's to show.**
- The shared trace is one function called from both places, so the shooter's bolt and the server's agree by
  construction, give or take where each machine thinks the shooter is standing.

### Joe's playtest, 18 October: passed, and the logs say where the delay is
Joe: "All playtests passed!" The numbered shots, read from the staged server's log and both clients':
- **Click to the server's bolt coming back: 16–80 ms** (the first shot 257 ms). The network and the trace are fine.
- **The API's answer, as the server waited for it: 0.6 to 11 seconds**, answered strictly one after another, and
  so out of order between the two shooters; the shooter saw damage **0.7–2.7 s** after the click. Refusals were
  as slow as hits, and a refusal stops before writing anything.
- The dedicated server ran at **about 21 frames a second**, not its usual 30: the machine was loaded.
- **The same `HitAsync`, timed again with the game closed: 17–24 ms** (180 cold), as on 17 October.

So the remaining delay is the backend, and only under the game's load. Each hit makes 15–20 database round trips
inside a transaction that locks both characters (`FOR UPDATE`), so hits on one pair queue behind each other, and
any slowness in each round trip is multiplied by the count. **Not yet known:** why each round trip is slow while
the game runs -- Postgres in Docker's virtual machine starved for CPU is the leading suspect, and the same
pattern as the unexplained 7-minute data test run in 197. The next measurement is inside the API: the time a hit
spends waiting for its lock against the time it spends in queries, logged where the game server can read it.

### Stage 2, 18 October: where the backend's time goes
Measured inside the API with a new instrument, against Postgres's own log of the playtest, and reproduced without
the game by a scratch fight under CPU load.

**The cause.** Not Postgres doing work: under load its own execute times stayed at **p50 0.03 ms, p90 0.4 ms**.
What slows is each round trip *between* processes. A statement goes from the API through Docker Desktop's port
proxy into the WSL2 virtual machine and back, and on a machine whose 8 cores are full each of those has to wait for
a turn: **about 40 ms a round trip instead of about 1**. A hit that earns XP makes **16 round trips**, and **15 of
them hold the pair's lock** (`FOR UPDATE` on both characters). So under load the lock is held about 0.6 s a hit,
which serves at most **1.7 hits a second** for the pair while two rifles offer 4. The queue then grows for as long
as the fight lasts, and the wait is spent in the lock.

- **Postgres's own log of the playtest** (`log_min_duration_statement` is 200 ms in `infra/docker-compose.yml`; read
  with `docker logs spacemmo-postgres`): the pair's lock statement waited **0.3–10.9 s**, and the whereabouts
  `UPDATE characters` waited up to **11 s** behind it. A few statements were slow in Postgres itself (a parse of
  0.75 s, a bind of 0.45 s, the kill's `INSERT` 1.3 s, a `COMMIT` 0.37 s), and **at least 8 new backends** opened
  mid-fight, each a new connection (below).
- **Reproduced without the game.** A scratch harness (two shooters each firing every 500 ms without waiting for the
  answer, every hit in its own context through the real `CombatService`, a scratch database) with 8 busy threads,
  one per core:

  | | unloaded | 8 busy threads | Joe's fight |
  |---|---|---|---|
  | a hit, as its caller waited | 45 ms p50 | **8.7 s p50, 17 s max** | 0.6–11 s |
  | each round trip after the lock | 1.2 ms | **44 ms p50, 324 max** | -- |
  | the lock held (querying + between) | 25 ms | **610 ms** | -- |
  | waiting for the lock | 5 ms | **7.2 s p50, 14 s max** | 0.3–10.9 s |
  | the API between round trips | 6 ms | 73 ms | -- |

  With statement logging on for the scratch database, Postgres's execute times in the loaded run were the
  0.03 / 0.4 ms above: the 44 ms is the trip, not the work.
- **`localhost` costs 2–4 s for every new connection.** Docker publishes `127.0.0.1:5432` only; `localhost`
  resolves to `::1` first, and Windows takes seconds to give up on the refused IPv6 attempt before trying IPv4. A
  probe opening unpooled connections: **4.1 s each on `localhost`, 16–28 ms on `127.0.0.1`** (170 ms under load).
  A pooled reopen costs nothing, so only a pool that has to grow pays -- which is what concurrent hits make it do:
  in the scratch fight every hit that needed a new connection waited 2.0–2.7 s for it. All five connection strings
  say `localhost` (`appsettings.json`, `DesignTimeDbContextFactory`, both test fixtures). It is not what makes the
  test suites slow: the Data suite took 55 s on `127.0.0.1` against 58 s on `localhost`.
- **A queued hit is judged by the clock it arrived with.** `now` is taken when the request arrives. By the time a
  queued hit holds the lock, later hits have recorded the attack at later times, so an intruder's answer sees the
  provocation "in the future" and is refused `not_allowed` (`Pvp.WasProvoked` refuses a negative elapsed time), and
  `last_combat_at` can be written backwards. The unloaded scratch fight refused Ayla's answers this way for its
  first two seconds; the loaded one refused 16 of 49. Joe's fight's refusals were not this: Ayla's nine came before
  Orenthal had fired, when she was the intruder.

**Ruled out, and how:**
- Postgres's own work: its execute times under load, above.
- The engine queueing requests: 251 concurrent, 16 to a host (`Creating http thread with maximum 251 concurrent
  requests` in the logs; `HttpMaxConnectionsPerServer` 16 in `HttpModule.cpp`).
- The API process between round trips: 73 ms of a loaded hit against 600 ms in round trips. This is the bucket
  console logging would land in; it was measured in the harness, not in Joe's terminal.
- 197's 7-minute data run is consistent with the same per-round-trip inflation (about ×35, and the suite is
  thousands of sequential round trips) under the game's load, but was not re-measured.

### Built, 18 October: the instrument, kept
- **`RoundTripTally`** (`SpaceMMO.Data/Diagnostics/RoundTrips.cs`): every statement and commit a piece of work sends,
  as long as each took, plus the time spent opening the connection, counted by interceptors every
  `SpaceMmoDbContext` carries into whichever tally is open on the current async flow.
- **`HitResult.Timing`**: each hit says where its time went. The endpoint logs it, one line a hit; since the fix
  below, its parts are the reads before the lock, taking the lock, the round trips holding it, connecting, and
  between (the API itself):
  `Hit by <attacker> on <target>, <landed or the refusal>: <total> ms in all = <ms> reading first (<n> round trips)
  + <ms> taking the lock + <ms> holding it (<n> round trips) + connecting <ms> + between <ms>. Round trips, ms:
  <each, in order>. Arrived <HH.mm.ss:fff>.`
- **`client/Saved/Logs/Api.log`**: the API's log as a file beside the game's, stamped in UTC as Unreal stamps its
  own, so the server's `shot N answered in` and the API's line subtract. `scripts/api.bat` sets the path
  (`Logging__File__Path`); the file gets the API's own lines and each request's start and finish, not every SQL
  statement. The previous run's file is kept as `Api-backup-<time>.log`. The API tests blank the path, so a test
  run never writes into a playtest's log.

**Verified:** Domain 618, Data 303, API 116. The tally is compared with statements counted through a different
hook; a self-hit makes none; a lock held by another transaction until the hit is seen waiting in
`pg_stat_activity` lands in `Locking`, not elsewhere. **Broken on purpose, each failing its own tests:** the lock
never marked (2 tests); the interceptors not registered (2); the file stamped in local time; the previous file not
kept; the endpoint not logging. **Not verified by anything but a playtest:** the line in `Api.log` during a real
fight. The running API predates all of this: restart it with `scripts/api.bat` to get the file.

### Proposed, waiting on Joe
1. **`127.0.0.1` in every connection string**, the five above. Removes the 2–4 s on each new connection. No design
   question in it.
2. **Hold the lock for two round trips, not fifteen.** One statement locks both characters and reads everything
   that depends on them (health, last fight, constitution, the attack record both ways, their skill rows); the
   save and the commit are the other two. What does not depend on them -- the weapon in Weapon 1, faction space,
   protection, the skill list -- is read before the lock, where its round trips delay only this hit and not the
   queue. Estimated, not measured: the lock held about 3 × 40 ms under load, so about 8 hits a second for a pair
   against 4 offered, and no queue; a loaded hit about 0.3 s instead of 8.7. The harness measures it once built.
3. **The clock read once the lock is held**, so a hit that waited is judged at the time it is decided. Needed with
   2: a shorter queue only narrows the window.
4. **Not proposed now: the game server answering the shooter before the database.** It would make damage numbers
   independent of the backend, and it moves deciding what a hit did out of the API, against ADR-0003: an ADR of its
   own, if 1–3 are not enough.

Tests that fail against the old behaviour, if built: a hit holds the lock for at most two round trips (16 → 2 is
the claim, asserted through the instrument); a hit queued behind another is judged at the time it took the lock (an
intruder's answer, queued behind its provocation's later shot, lands); the connection strings name `127.0.0.1`.

### Decided by Joe, 19 October
- **1, 2 and 3 together**, with tests that fail against the old behaviour. 4 not now.

### Built, 19 October: the fix
- **`127.0.0.1` in all five connection strings** (`appsettings.json`, `DesignTimeDbContextFactory`, both test fixtures'
  two each), and `infra/docker-compose.yml` says why beside the port it publishes.
- **`HitAsync` holds the lock for three round trips, not fifteen** -- one more than proposed, and the proposal was
  wrong in a way worth keeping. One statement cannot lock both characters *and* read their skill rows and attack
  records: a statement sees the database as it was when it began, and while the rows it locks are fetched again
  once the lock is granted, the rows it joins are not. Built that way first, a hit queued behind another read the
  rows from before it, and `A_hit_queued_behind_another_keeps_what_that_hit_wrote` failed on a duplicate attack
  record (`23505`); it would equally have overwritten the first hit's XP and judged an answer by an old attack.
  So: four reads before the lock that no hit changes (the weapon in Weapon 1; faction space and its system, one
  query; protection, one query; the skill list), then the lock, then **one read** of both characters' skill rows
  and the attacks between them (one query), the save and the commit. Eight round trips in all, from sixteen.
- XP goes into the rows that read already holds (`SkillAwards.AwardTracked`): `AwardAsync` would ask the database
  for a skill never earned before, under the lock.
- **EF's automatic savepoints are off for the hit.** EF wrapped every save in an open transaction in `SAVEPOINT` and
  `RELEASE`, two round trips the tally could not see (they go through the transaction, not as commands), protecting
  nothing: a failed save abandons the hit.
- **The clock is read once the lock is held**: `HitAsync` takes a `TimeProvider`, not a time.
- The death record's system is the one whose rules allowed the kill, from the same read as the rules, where it was
  the first system found by a query of its own. There is one system.

### Verified, and how
- **The same scratch fight, before and after**, the old code built from `122b9b8` against the same harness; real
  55-damage shots, both fighters at constitution 99 so nobody dies; old on `localhost` as the API ran, new on
  `127.0.0.1`:

  | | unloaded, before | after | 8 busy threads, before | after | 12 busy threads, before | after |
  |---|---|---|---|---|---|---|
  | a hit, p50 | 34 ms | 18 ms | 2.6 s | 0.22 s | **10.3 s** | **0.44 s** |
  | a hit, p90 | 2.1 s | 28 ms | 3.9 s | 0.30 s | 16.7 s | 0.66 s |
  | a hit, worst | 2.3 s | 0.31 s | 5.9 s | 0.58 s | 17.5 s | 1.1 s |
  | waiting for the lock, p50 | 4 ms | 2 ms | 1.6 s | 52 ms | 8.4 s | 64 ms |
  | round trips holding it | 15 | 3 | 15 | 3 | 15 | 3 |
  | answers wrongly refused | 5 | 0 | 11 | 0 | 14 | 0 |

  The 12-thread run is the playtest's condition (each round trip about 38 ms; it was 44 in the measurement above).
  What is left of a loaded hit is its eight round trips at 40–70 ms each, not a queue.
- Suites: Domain 618, Data 306, API 117.
- **New tests, each failing against the old behaviour:**
  - `A_hit_holds_the_lock_for_one_read_its_save_and_its_commit`: three round trips holding it on a first hit, a later
    one and a kill, counted from outside as well, and no savepoint.
  - `A_hit_queued_behind_another_keeps_what_that_hit_wrote`: a hit waiting behind one that writes the first attack
    record and XP rows keeps both hits' XP and one record. Fails on the duplicate key with the one-statement read.
  - `A_hit_that_queued_is_judged_when_it_takes_the_lock`: an intruder's answer, queued behind a later shot of its
    provoker, lands, and both characters' fight clocks read when it was decided.
  - `The_API_connects_to_Postgres_by_address_not_by_localhost`, from the `appsettings.json` built beside the tests.
  - The endpoint's log line now names the round trips holding the lock, and asserts three for a hit as the game
    server sends it.
- **Broken on purpose, each failing its own test:** the clock read on arrival (`not_allowed`); XP awarded through
  `AwardAsync` (5 held, not 3); protection read under the lock (4); savepoints left on; the read joined to the lock's
  statement (duplicate key); `localhost` back in `appsettings.json`.
- **Not verified by anything but a fight:** the delay as two players see it. Nothing changed on the client or the
  dedicated server, so no re-cook: **restart the API** with `scripts/api.bat`.

### For Joe: what to look at
- **Damage numbers within about half a second of the click**, all fight long, on both machines. Before, they fell
  further behind the longer the fight went on: that was the queue.
- **`client/Saved/Logs/Api.log`** has a line per hit. `holding it (3 round trips)` on every landed hit;
  `taking the lock` in tens of milliseconds, not seconds. If it is seconds again, the queue is back, and the line
  says whether the round trips themselves slowed (`Round trips, ms`) or something held the lock.
- **The intruder's answers land** while both are firing. A `not_allowed` on the intruder after the local has fired
  is the stale clock again.
- If the file is not there, the API was not started by `scripts/api.bat`: the console says `Logging to ... as well.`
  when it is.

### Joe's fight, 19 October: "much better"
Joe: "It's much better now ... I think we'll have to further fine tune it later, because it should be as
instantaneous as possible for smooth gameplay." Read from `client/Saved/Logs/Api.log` (71 hits, 17:34–17:38 UTC),
the staged server's log and both clients':

| | p50 | p90 | worst |
|---|---|---|---|
| the server's wait for the API | 958 ms | 2.3 s | 5.4 s |
| a hit in the API | 859 ms | 1.8 s | 4.9 s |
| the 4 reads before the lock | 302 ms | 678 ms | 2.0 s |
| waiting for the lock | **64 ms** | 443 ms | 2.1 s |
| the 3 round trips holding it | 273 ms | 681 ms | 2.8 s |
| the API between round trips | 87 ms | 192 ms | 3.8 s (the first hit, cold) |
| **each round trip** | **61 ms** | **267 ms** | 2.5 s |

Every landed hit held the lock for three round trips; refusals for one. The queue is gone -- the lock wait was
seconds and is tens of milliseconds -- and what is left is eight round trips that cost more under the real game
than under the harness's busy threads (61 ms against 39). The shooters saw damage 0.7 s (Orenthal) and 1.1 s
(Ayla) after the click, typically. That is task 202.

### Still open
- **As instantaneous as possible**: task 202.
- The first hit's cold stall, once per API start: 4.9 s in this fight, nearly all of it between round trips (EF
  compiling the hit's queries, measured at 183 ms unloaded on 17 October).
- The server's 30 Hz tick costs up to 33 ms twice per hit (the shot arriving, the API's answer arriving). It is
  `NetServerMaxTickRate`, settable in the staged server's own `Saved/Config` without a re-cook: a switch, if the
  numbers point at it.

## 199 — One character in the world per account, and no offline game after a disconnect

**Done: built 18 October, passed Joe's playtest the same day** (`join.bat a` twice, and the server stopped under both
clients). Belongs to **M5**. Found by Joe on 17 October: `join.bat a` run twice put two
copies of Ayla in the world, one per window.

**The cause.** The dedicated server resolves a connection's character after it joins (`ServerIdentify`, then
`AdoptIdentity`), and nothing asked whether that character, or anyone on the account, was already in the world.

**The sibling, found looking for it.** When a client loses its server for any reason, the engine loads the default
map, `/Engine/Maps/Entry`, as a **standalone game**: it signs in from the credentials file, claims the character
as its own server would, and writes whereabouts to the real backend. `ClientA-backup-2026.10.17-03.56.21.log` shows
it: the connection timed out at 03:19:05, and at 03:19:27 that window logged `Connection identified as character
11 (Ayla1204) on account 8`. So "disconnect the older window" alone would still leave two Aylas: the bumped
window would become an offline one the server cannot see.

### Decided by Joe, 18 October
Each offered against alternatives, Claude's suggestion first:
- **The newest sign-in wins**: the earlier window is disconnected. Offered against refusing the second, which
  locks a crashed client's owner out until the dead connection times out.
- **One per account**, not per character: an account cannot run two of its characters at once.
- **The window that loses shows a panel**, death-panel style, over a dark empty background: "SIGNED IN ELSEWHERE",
  "This account was signed in from another window or computer, so this one has been disconnected.", and a Quit
  button only (a Reconnect would bump the other window straight back). Offered against closing the window.
- **Any other lost connection shows the same panel in its own words**: "DISCONNECTED", "The connection to the
  server was lost.", Quit. Offered against adding Reconnect, and against quitting.

### Built, 18 October
- **Server:** the controller keeps the account it plays (`AccountId`). When a sign-in resolves, `EndEarlierSessions`
  finds every other connection on the account (`EndedBySignIn`) and ends it: its whereabouts are recorded while
  its pawn still exists (the engine's kick destroys the pawn first, and `Destroyed` would find nothing to read),
  it is told why (`ClientSessionEnded`), and it is kicked. When it was the same character, **its pawn's position is
  handed to the new connection**, fresher than the backend's record by up to the 15 s whereabouts interval.
- **Client:** a reason for the session ending is held by the backend client, which outlives the map change: from
  the server's `ClientSessionEnded`, or from any failure of the client's own game connection (`LosesTheServer`). The
  first reason holds, so the drop after "signed in elsewhere" does not overwrite it. On the map it falls back to,
  the controller shows `WBP_SessionEnded` and does nothing else: no HUD, and no sign-in.
- `WBP_SessionEnded` is built by SpaceMMOBuildMenus. `SpaceMMOLookPanels SignedInElsewhere` and `Disconnected` show
  it.

### Verified, and how
- Client suite 321 (4 new), against a build that said `Result: Succeeded`.
- **Broken on purpose, each failing its own test and nothing else:** a connection still signing in ended by
  anybody's sign-in (the zero check dropped); a server ending its own session when a client of its drops (the
  server check dropped); the connection dropping after "signed in elsewhere" overwriting the reason.
- **Rendered:** `SpaceMMOLookPanels SignedInElsewhere` and `Disconnected` match the approved mocks, the box centred
  on a near-black screen. The engine's own green development messages still draw over it at top left, as over
  everything in a development build.
- **Not verified by anything but the playtest:** the server finding the earlier connection, the kick, the client
  falling back and showing the panel, the position handed over, and that the bumped window never signs in again.

### Known limits
- **One game server.** The check is the dedicated server's own list of connections; with more than one server the
  backend will have to hold who is online.

## 200 — A respawn slid the character across the planet

**Done: built 18 October (`4dd9521`), passed in 103's two-client playtest** (reported 24 October; its step 4
respawns and runs back). Belongs to **M6**, with 194. Joe, 18 October: "after dying and
respawning, the character 'slides' across the planet to the respawn point. It should be more of a teleportation."

**The cause.** The owning client draws its own character where it predicts, and blends toward the server's
position when they disagree, snapping only past `FShipReconciliation::SnapThresholdKilometres` -- a kilometre,
inherited from ships, at 5 a second. A respawn is not a disagreement, and a station is usually nearer than a
kilometre, so it was blended: about a second of sliding along the straight line to the station. Other players'
windows already jumped (remote smoothing, on by default, snaps anything past 2 m); with it off they would have
slid too.

**The siblings:** every move the server makes on purpose goes through `ResumeAt` (respawn, and restoring where a
character was at sign-in) or `StartAt` (a new character's home start). Both now mark it.

**The fix.** A placement epoch, beside 145's facing epoch: the server bumps it in `ResumeAt` and `StartAt`, it
travels in `FCharacterNetState`, and a client seeing a new one takes the position at once
(`FollowOwnPosition`) -- or, drawing another player, starts its follower afresh there.

**Verified:** client suite 324, against a build that said `Result: Succeeded`. `SpaceMMO.Placement` checks that a
placement is jumped to while a disagreement of the same size still blends (a frame in, over 90% of the way left),
and, on a pawn spawned in a test world, that `ResumeAt` and `StartAt` each mark one. **Broken on purpose, each
failing its own test:** a placement blended like a disagreement; `ResumeAt` not marking; `StartAt` not marking.
**Not verified by anything but the playtest:** that the respawning player's own window jumps, and that nothing
else -- the camera, the render origin -- slides after it.

## 201 — A dying animation for every race

**Done: built 18 October (`4dd9521`, `2014479`), passed in 103's two-client playtest** (reported 24 October; its
step 1 is a kill). Belongs to **M6**, with 194 and 103. Joe, 18
October: "I would like a dying animation for each race."

**What is there.** Nothing plays on death: the dead stand where they fell, movement locked (194's "Not done").
Every race's body is on the animation library's `SK_Mannequin`, each playing its own child of `ABP_Human` (191).
The project also has Epic's mannequin death clips from the third-person template --
`Characters/Mannequins/Anims/Death/MM_Death_Front_01`-`03`, `Back_01`, `Left_01`, `Right_01` -- on that template's
own `SK_Mannequin`, a different asset with the same UE5 mannequin bones. Measured by reading the assets' package
references, 18 October; not yet played on any race.

### Decided by Joe, 18 October
Each offered against alternatives, Claude's suggestion first:
- **Epic's clips on every race**, retargeted onto the library skeleton, each race measured lying down and rendered
  for Joe before it is wired in. Offered against a clip authored per race in Blender (191's way, days of work), and
  against Epic's now with Blender later.
- **The fall follows the killing shot**: from the front backward, from behind forward, from a side to the other
  side. Offered against one fall always.
- **The body lies there until Respawn**, seen by everyone. Offered against fading after a few seconds.

### Epic's clips never reach the ground (measured 18 October)
Copied onto the library skeleton by a commandlet and measured on every race's body as the game draws it, then
rendered on the Humanoid: **at the last frame the pelvis is still 80–112 cm up and the head 80–154 cm**, only the
feet on the ground -- doubled over, or staggering, never lying. Measured again on Epic's own mannequin with the
original clips: the same, 83–93 cm for the pelvis throughout. So the copy was faithful and the clips are what they
are: hit reactions that hand over to a ragdoll part-way. A ragdoll cannot finish them here: the terrain has no
collision (ADR-0013), and physics' gravity is world -Z, which is "down" at one point on a round planet.

The library's own clips, measured the same way on the Humanoid: `anim_Finisher_Victim_05` ends flat (pelvis and head
12 cm) after a three-second take-down; `anim_Stand_To_Prone` and `anim_Prone_Idle` lie face down, as a deliberate
lie-down; `anim_Downed_Idle_R` is propped on an elbow (head 51 cm). Nothing goes from shot to lying, in any direction.

The copies and the commandlet that made them were removed again; this paragraph is what they found.

**Decided by Joe, 18 October, on that:** four falls -- backward, forward, to each side -- each ending flat on the
ground, **authored once in Blender on the Humanoid's rig and played on every race** as the library's clips are,
measured lying on each body, with renders for his yes before anything is imported. Offered against a set per race
(191's way), and against the library's finisher collapse for every death as a stopgap.

### How it is built
- The pawn plays a death without touching any animation blueprint: `ShowDeath` plays the clip on the body mesh and
  holds its last frame; `EndDeath` hands the body back to its blueprint. A client arriving after the fall, or a
  body applied late, shows it already lying. The clips and which way each falls are config (`DeathClips`), empty
  until the Blender falls exist; until then a death logs that no clip loads and leaves the body standing.
- `SpaceMMOLookPanels Fall <Backward|Forward|ToLeft|ToRight> shot`, with `SpaceMMO.ForceBodyRace`, captures a fall
  at four moments without the HUD, for looking at the clips on each race.
- The server decides the fall when a shot kills (`FallFrom`, from the hit's facing and which side it came from)
  and a variant among that fall's clips, both replicated with `bDead`, so every machine plays the same one.

### The falls, made in Blender 18 October
`rig_character.py`'s `fall()` on the Humanoid man's rig, keyed every frame at 30 a second from eased key poses: the
hit (chest and head snap back, arms flinch out), a stagger, the knees giving unevenly, the hips down in about
free-fall time, the back or front landing, a settle, then held -- 1.3 s to lying, 41 keys.

| Fall | Shot from | Ends |
|---|---|---|
| `Death_Backward` | the front | on the back, arms out, head turned |
| `Death_Forward` | behind | face down, onto the knees first, head turned onto a cheek |
| `Death_ToLeft` | the right | down on the left side, rolled part way onto the back, the lower arm under the head |
| `Death_ToRight` | the left | the same, mirrored by `mirror()` rather than keyed again |

- **Nothing goes below the ground**, measured off the evaluated mesh every frame: `fall()` lifts the body when
  anything but a foot would, and each foot by its own target. The first drafts sank 2.8 cm (heels), 16 cm (a knee and
  a thumb, forward) and 63 cm (the side fall's lower arm, flung outward into the ground); each was found by the bone
  `fall()` records, and the arms by `fall_arm_search`'s grid, not by eye.
- **Joe's first look** (the backward fall alone, to settle the style before the other three): yes. The first draft
  had read as a squat and a sit-up -- arms reaching forward, torso upright -- and was redone limp, asymmetric, with
  the arms trailing.
- Exported as `HumanoidMale_Death_*.fbx`, imported by `SpaceMMOImportClips` onto the library skeleton with the
  Humanoid as retarget source (his jump's arrangement): root still, the pelvis 92 cm to 15-17.
- `SpaceMMO.Death.EveryDeathEndsLyingOnTheGroundOnEveryRace` evaluates each clip's last frame on every race's body at
  its drawn height: pelvis under 30 cm, head under 40, no joint below the ground.

### Verified, and how, 18 October
- Client suite 327, against a build that said `Result: Succeeded`.
- **The lying test caught a real fault on its first run:** the forward fall put the SpaceOrc's thumbs 2.5 cm under the
  ground, and the side fall his lower upper arm at -0.2 cm, where every other race was 3-12 cm clear. A clip shared
  across bodies moves the arms by angle, and the orc's hang 40 degrees out on a far broader frame (191 met the same).
  Fixed in the clip, not the test: the forward fall's arms were searched again for poses with the forearm on the
  ground and the hand 7-9 cm clear on the Humanoid, and the side falls lie 1.5 cm higher.
- **Broken on purpose:** a fall pointed at the library's jog fails the lying test (pelvis 87 cm on the Humanoid).
- **Rendered in game** by `SpaceMMOLookPanels Fall` on all four races (backward), and the orc's forward and side falls:
  each race plays them and ends in its lying pose. The look harness's character is in mid-air, so ground contact is
  the tests' and the playtest's to show.
- **Known limit:** the test measures joints. A body's skin lies below its joints, so a broad body on its side -- the
  orc -- may still sink a few centimetres of shoulder into the ground with every joint above it. If the playtest
  shows it, the fix is a per-race lift while dead, measured, in `RaceBodies`.
- **Not verified by anything but the playtest:** a death between two clients, the body lying where it fell on both
  screens, the fall matching the side the killing shot came from, a late-joining or re-signing client seeing the
  body already down, and Respawn bringing it back standing.

## 202 — Damage as instantaneous as possible

**In progress. Options 2 and 1 done and fought (25 October, 6 November): a warm hit is 155 ms in the API, but more
than half of what the server waits is now outside it (below). Option 3 set aside for what the industry does, the game
server owning the fight: [ADR-0018](adr/0018-the-game-server-owns-the-fight.md), accepted 6 November, to be built as
204 to 207, with the server's stalling frames, 208, beside them.** Belongs to **M6**, with 194 and 198. Joe, after
198's fix: "it should be as instantaneous as possible for smooth gameplay."

**Where it stands** (198, Joe's fight of 19 October): the click reaches the server and its bolt comes back in
about 50 ms (p50 48 and 55 ms on the two clients); the server then waits for the API **958 ms typically, 2.3 s at p90**. Inside the API a hit is eight
round trips to Postgres, and on a machine running two clients and the server each costs **61 ms typically and
267 ms at p90**, against about 1 ms with the game closed -- not Postgres's work, which stays under 0.1 ms, but the
trip from the API through Docker Desktop's port proxy into its WSL2 virtual machine and back, each hop waiting for a
core. The pair's lock is no longer the problem (64 ms typically).

**What is known about each way forward**, only 2 measured so far (below):
1. **Fewer round trips.** The four reads before the lock (the weapon; faction space; protection; the skill list)
   can be one query: eight round trips to five, about 180 ms of the 860 at the fight's p50. The three under the lock
   cannot be fewer as long as the read must follow the lock (198) and EF commits separately from its save.
2. **Cheaper round trips.** Postgres outside Docker's virtual machine -- installed on Windows, or the API and
   Postgres both inside it -- takes the proxy and the VM out of every trip. How much that saves under load is the
   open question, and the scratch fight harness of 198 can answer it against a second Postgres before anything is
   moved. Joe's dev setup, `infra/docker-compose.yml` and `docs/setup.md` all change with it. **Measured 20 October,
   below: a hit under load 4–11 times shorter against a Postgres on Windows.**
3. **Not waiting for the database at all.** The game server already replicates health and knows the weapon in hand;
   it could show the damage number and the bar the moment it traces the hit and let the API's answer confirm or
   correct it. The only way to instantaneous whatever the backend costs, and the only one that changes who decides
   what a hit did -- the API, by ADR-0003 -- so it needs an ADR, and a rule for a correction (a refused hit already
   drawn, a kill the API did not grant).
4. **The server's 30 Hz tick** costs up to 33 ms twice per hit (`NetServerMaxTickRate`, settable in the staged
   server's `Saved/Config` without a re-cook). Small beside the rest.

**Blocked on:** 204 to 207, in order. 208 stands apart and can go first.

**Ruled out:** the lock queue (fixed in 198); `localhost` resolution (fixed in 198); the engine's HTTP queue (251
concurrent, 16 to a host); Postgres's own execution time.

### Option 2 measured, 20 October: a Postgres on Windows against the one in Docker
**Under load, a round trip to a Postgres running on Windows costs 4 to 26 times less than one through Docker, and a
hit in the API 4 to 11 times less.** 198's scratch fight (two shooters each firing every 500 ms without
waiting, every hit in its own context through the real `CombatService.HitAsync`, a scratch database `spacemmo_load`)
was pointed in turn at the Docker Postgres on `127.0.0.1:5432` and at a second one run by hand on Windows on
`127.0.0.1:5433`. Both were the same 17.10, the Windows one from EnterpriseDB's binaries zip, initialised and configured
as `infra/docker-compose.yml` does it (`--locale=C`, UTF8, `shared_buffers` 256MB, 100 connections, statements logged
over 200 ms). Each run was 30 s, with 25-damage shots so nobody dies, and every run names the server that answered it.
There were two rounds, back to back at each load, with the order swapped in the second, between 03:46 and 03:54 UTC.
Before every run the CPU was at 9–12% with nothing else above 2%, read from performance counters, which see Defender
and Docker's VM.

Each cell is round 1 / round 2, in ms. "Each round trip" is every statement but the one waiting for the lock.

| | no load: Docker | Windows | 8 busy threads: Docker | Windows | 12 busy threads: Docker | Windows |
|---|---|---|---|---|---|---|
| a hit in the API, p50 | 15 / 16 | 10 / 7 | 200 / 213 | 20 / 19 | **377 / 442** | **92 / 49** |
| a hit in the API, p90 | 24 / 24 | 15 / 14 | 292 / 309 | 38 / 38 | 516 / 572 | 153 / 141 |
| each round trip, p50 | 1.1 / 1.1 | 0.4 / 0.4 | 18 / 19 | 0.7 / 0.7 | **35 / 42** | **8.3 / 3.5** |
| each round trip, p90 | 2.2 / 2.1 | 0.7 / 0.7 | 34 / 36 | 7.2 / 7.4 | 60 / 62 | 17 / 17 |
| waiting for the lock, p50 | 1.8 / 1.9 | 1.7 / 1.7 | 37 / 43 | 0.4 / 0.5 | 51 / 58 | 15 / 8 |
| the commit, p50 | 2.2 / 2.2 | 0.2 / 0.2 | 31 / 34 | 1.3 / 0.9 | 65 / 66 | 11 / 4 |
| the worst hit | 311 / 299 | 335 / 327 | 607 / 553 | 500 / 497 | 835 / 999 | 607 / 686 |

- **With nothing else running, both are fast.** Either would be invisible in a fight.
- **At 8 busy threads, a Docker trip goes from 1 ms to 18; a Windows trip stays under 1.** A hit takes 200 ms against
  20.
- **12 busy threads is 198's stand-in for the playtest.** Docker's 35–42 ms a trip is where 198 measured it (38), and
  below the fight's 61. A hit takes 377–442 ms against 49–92. Windows's trips slow down too, to 3.5–8 ms, because with
  more threads than cores everything waits.
- **Why, consistent with this but not proven:** a trip into Docker passes through several processes in turn: Npgsql,
  Docker Desktop's port proxy on Windows, the VM's virtual CPU, the forwarding inside the VM, Postgres, and back. Each
  one has to get a core, and the VM's virtual CPUs are themselves threads competing with Windows's. On Windows the
  trip is the API and Postgres over loopback.
- **The worst hit barely moves**, about 0.3 s unloaded on both. With nothing else running that can only be the API's
  own cold start (198's "first hit's cold stall"), which no move of the database touches.
- **Part of the commit's difference is not the trip.** Unloaded, a commit takes 0.2 ms on Windows and 2.2 ms in
  Docker. Windows flushes the WAL with `open_datasync` on NTFS; the VM uses `fdatasync` through its virtual disk. A
  dev box loses nothing by that, and it is 2 ms against the 30–60 ms that load adds to Docker's trips.
- **What it would make of Joe's fight: estimated, not measured.** The fight's trips (61 ms) cost more than the
  harness's at 12 threads, so the game loads the machine harder than 12 busy threads do. If Windows keeps the same
  advantage there, a hit in the API goes from about 0.86 s to 0.1–0.2 s, and the server's wait from about 0.96 s to
  0.2–0.3 s.

**Ruled out, and how:**
- **Something else loading the machine:** the counters before every run, above. A first attempt that overlapped an
  editor build is not used here. It pointed the same way (at 8 threads, Docker 45 ms a trip against Windows 0.9). An
  unidentified load held the CPU at 80–100% from 01:24 to 02:48 UTC that night. It was not a build, and nothing like
  it appeared during the runs.
- **A difference in Postgres:** both were 17.10 with the same settings. The only differences were the platform's own
  defaults (`wal_sync_method`, above).
- **198's harness numbers being an artefact of its statement logging:** 198 logged every statement; these runs log
  only those over 200 ms, as Joe's database does. Docker's 12-thread trips came out the same (35–42 ms here, 38 in
  198).

**Not measured:**
- **Docker's port proxy against the VM itself.** Moving Postgres removes both, so the decision does not need the split.
- **Option 2's other form, the API and Postgres both inside the VM.** It needs the API built and run under Linux, and
  it leaves the VM's virtual CPUs competing with the game.
- **A real fight against a Windows Postgres.** The busy threads are a lighter stand-in for the game. Only a fight on
  the moved setup says what Joe sees.

### Recommendation: do 2, before 1
**Move Joe's Postgres out of Docker onto Windows.** It is the biggest cut available without a design decision: a
loaded hit in the harness gets 4–11 times shorter, and no code changes. It also shrinks option 1 to almost nothing. At
3.5–8 ms a trip, folding the four reads before the lock into one query saves 10–25 ms; in Docker it saves about 110.
Whether option 3 is still wanted is for a fight on the moved setup to say.

### Option 2 done, 25 October: Postgres on Windows
**Joe said yes on 24 October**, and approved the download, the installer's license and its admin prompt. As
planned below, with these differences: the container was `stop`ped rather than `down`ed, so the container is kept
as well as its volume; and pgAdmin and Stack Builder were left out. `docs/setup.md` §1 has how it was installed, how
to check it, and how to go back.
- **What runs:** PostgreSQL 17.11 (Docker had 17.10) from EnterpriseDB's installer through winget, hash-checked,
  service `postgresql-x64-17` starting with Windows as NetworkService. Superuser `spacemmo` with the dev password,
  cluster `--locale C`, UTF8. `ALTER SYSTEM` gave it the compose file's `max_connections` 100, `shared_buffers`
  256MB and `log_min_duration_statement` 200ms, and `listen_addresses` `127.0.0.1` (the installer listens on every
  interface). The installer opened no firewall rule.
- **Checked after, not assumed:** every database UTF8 with `C` collation and ctype; the settings live after the
  restart; one listener, `127.0.0.1:5432`.
- **The data:** `pg_dump -Fc` of `spacemmo` from the container (122 KB, 31 tables), restored into a database
  created UTF8/`C` from `template0`. **All 31 tables' row counts identical** before and after, latest migration
  `DeathCosts` on both. The test databases were not moved; their fixtures create them.
- **Verified against it:** `--seed` connects and finds no migration to apply; the Data suite 320 and the API suite
  121, both of which create their own databases on it, pass.
- **Not verified:** what it makes of a hit in a real fight. Read `Api.log` after one: `Round trips, ms` should read
  single digits where it read 61, and the hit's total well under 0.86 s. That decides 1 and 3. **Fought 25 October,
  next section.**

### Joe's fight on the moved setup, 25 October
**A hit's wait is a little over halved; the round trips are not single digits.** Joe: "Tested, things look good." Read
from that session's `Api.log` (18 hits, 142 round trips, every one against the Windows Postgres: no Docker container
was running) and the staged server's `SpaceMMO.log`, against 198's fight of 19 October through Docker:

| | Docker, 19 October | Windows, 25 October |
|---|---|---|
| a round trip, p50 | 61 ms | **17 ms** |
| a round trip, p90 | 267 ms | **75 ms** |
| a hit in the API, p50 | about 860 ms | **334 ms** (17 hits; 103 to 1,044) |
| a hit in the API, p90 | | 656 ms |
| the server's wait, p50 | 958 ms | **415 ms** |
| the server's wait, p90 | 2.3 s | 857 ms |

- **Better by about 2.5 times, where the harness promised 4 to 11.** The harness's 12 busy threads gave Windows trips
  of 3.5–8 ms; the fight's are 17. So the game loads the machine harder than 12 threads did, as 20 October guessed
  from Docker's 61 against 38, and a trip waits for a core whatever it crosses.
- **What 1 would buy now:** three of eight trips, about 50 ms of a 334 ms hit at the fight's p50. Smaller than it
  was, and the only one that needs no decision.
- **What 3 would buy:** the number and the bar the moment the server traces the hit, whatever the API costs. Still
  the only way to instantaneous on one machine running two clients, the server, the API and Postgres; and with
  players on their own machines, most of the load that makes these trips slow would presumably not be on the API's.
- **Not measured:** the same fight with one client, which would say how much of the 17 ms is the second client.

### What the move did to the test suites, found and fixed 25 October
**The API suite failed every test in its collection when it ran straight after the Data suite**: 127 of 131, each in
a millisecond, with "Could not reach Postgres ... need the local container running". The 101 run's five failures were
the same thing, smaller. Reproduced on the second try with the output kept, and Postgres's own log
(`C:\Program Files\PostgreSQL\17\data\log`) says why:
- **On Windows, `DROP DATABASE` forces an immediate checkpoint**, which waits for every file touched since the last
  one to be synced. After a full Data run (343 tests, every one truncating every table) that was **53,886 files: sync
  29.4 s, 35.1 s in all**, twice in two runs. Npgsql gives up on a command at 30 s, so the API fixture's drop timed out
  and its catch reported the timeout as an unreachable server. The Data fixture's own drop took 13.5 s in the same run.
- **Not seen under Docker**, where 198's and 202's runs dropped the same databases. Consistent with Linux syncing small
  files far faster than NTFS; not measured there.
- **The fix, in both fixtures:** the drop may take five minutes, and the message says what the exception said and
  names the native Postgres, not a container that is no longer how it runs. Postgres's settings are untouched: making
  checkpoints cheaper (`fsync`, `full_page_writes`) would cost Joe's own database its safety to save the tests 35 s.
- **Verified in the same sequence that failed:** Data 343 and then API 131, all passing, with the API fixture's drop
  taking 34.1 s (53,930 files) in Postgres's log, past the old limit.

### Option 1 done, 26 October: one read before the lock, where there were four
Joe, 26 October: "do option 1". `CombatService.HitAsync` reads the weapon in Weapon 1, the faction space, whether the
target is protected and the skill list in **one statement** (`ReadBeforeLockAsync`), so a hit is **five round trips
where it was eight**: that read, the lock, the read under it, the save and the commit.
- **Each part is the query its own method sends**, composed rather than rewritten: `LoadoutAsync`, `IsProtectedAsync`
  and the faction space's read now build theirs from the same `IQueryable`, so a hit and the status endpoint cannot
  come to judge a weapon or protection differently. The statement hangs off the attacker's row; each part is a
  `LEFT JOIN LATERAL`, so a missing part leaves the others standing.
- **Untracked, and it never reads a character**: a tracked entity is not refreshed by a later query, so a character
  read before the lock would hide what the lock reads, and a hit that queued would be judged on health from before the
  hit ahead of it.
- What the three under the lock are, and why they cannot be fewer, is unchanged (198).

**Verified:** Data 345 (2 new), API 131, Domain 609. `A_hit_reads_what_it_cannot_change_in_one_round_trip` counts a
first hit, another and a kill from outside (an interceptor, not the tally): one read before the lock and five in all.
`Without_faction_space_an_armed_shot_is_refused_for_the_rules` is the case composing could break: a system with no
faction space must not take the weapon with it. The statement itself was captured once from that interceptor: one
`SELECT`, the three parts as lateral joins and the skills joined beside them, about ten rows. **Broken on purpose,
each failing its own test:** the four reads put back (the count); the rules joined so their absence drops the row
(`no_weapon` for `no_rules`); protection read for the attacker rather than the target
(`A_new_player_is_safe_until_they_shoot_back`).

**Not verified at the time:** a fight. **Fought 6 November, next section.**

### Option 1 fought, 6 November: the API is no longer most of the wait
Ten hits in Joe's playtest of 195 (`Api.log`, the staged server's `SpaceMMO.log`, `ClientB.log`, all on one clock).
**All ten read "reading first (1 round trips)", "holding it (3 round trips)" and five numbers**, as predicted. "Warm"
is the seven after the first three, which queued together behind the first.

| | 25 October | 6 November, all ten | 6 November, the warm seven |
|---|---|---|---|
| a hit in the API, p50 | 334 ms | 239 ms | **155 ms** |
| the server's wait, p50 | 415 ms | 559 ms | **356 ms** |
| damage on screen after the click, p50 | not read | 918 ms | **517 ms** |
| the bolt back after the click, 26 shots | | **136 ms** p50, 297 ms p90, 19 to 328 | |

Ten hits is few, and 25 October's 17 include whatever cold ones it had, so this says which way things moved and not by
exactly how much.
- **Most of the server's wait is now outside the API.** Over the warm seven the API took 1,383 ms of the 3,323 ms the
  server waited. Shot 24's answer was logged by the API at 14:46:56.393 and read by the server at 57.105: 712 ms sitting
  there. Shots 8 and 18 did the same for 271 and 388 ms. That is the server's frames (208), not the database.
- **The bolt's 136 ms is not 198's 50.** ADR-0018 was accepted on "about 50 ms"; the honest figure on this machine, in
  a fight, is the table's, and it is written into the ADR. Still about a quarter of a warm hit's 517 ms.
- **The first hit took 3,008 ms in the API**, 3,696 ms to the screen, worse than anything on 25 October (1,044 ms).
  Option 1's composed query was the suspect, its compile being bigger, and is **ruled out**: the same first hit in a
  fresh process from exported copies of `e5e26dd` and `b4515be`, on the idle machine, four runs each, took 220–231 ms
  before and 223–224 ms after. The second hit halves, 21–22 ms to 9–12; the third is the same, 7 and 6–7. So the fight's
  3 s is load, not the query. What in the API waited 2.6 s of it ("between 2636.1") is not known.

### Option 3 set aside, 26 October: what the industry does is the game server owning the fight
Joe, choosing 1: "For option 3, is that the industry standard for combat in MMO's? I would expect that we're following
the industry standard and doing something tried and true."

**Not as written.** Option 3 drew a hit at once and let the API confirm or correct it, a halfway house that exists only
because every hit here is a database transaction. What online action games and MMOs generally do (Claude's account of
common practice, not measured here):
- **The game server owns the fight, in memory.** Health, cooldowns and the fight's state are held by the server
  simulating the area, which decides a hit and replicates the result within its own tick: the shooter sees it one
  network round trip after firing, whatever the database is doing. Clients predict only their own cosmetics, as 198's
  bolt does.
- **The database is written behind, not per hit.** Fight state is saved on a timer, at logout and on death; what is
  wealth (items, currency, trades, what a death costs) is written in a transaction when it happens. A crash can cost
  a few minutes of play (the "rollback" MMO players know) without duplicating anything.
- **This project already does it once:** stamina is counted by the game server and reported in batches, and the API
  awards the XP (101).

**What it would mean here.** ADR-0003's reason for the backend is that a UE server crash must never destroy or
duplicate a player's assets. Health mid-fight is not an asset; XP, death costs and items are. So: the game server
decides each hit and applies the damage to health it holds; it reports hits to the API in batches, for XP and the
attack record; and it reports a death at once, which the API costs as it does now (103). A hit would show about 50 ms
after the click (the bolt's own round trip, 198) rather than 415 ms, and no backend cost would ever show in a fight
again. **Open:** how the game server judges who may attack whom, which is C# today (`Pvp.CanAttack`: faction space,
protection, retaliation): ported to C++ and checked against the C# with shared cases, or asked of the API once per pair
and held. **Needs an ADR** narrowing ADR-0003's "every economy action costs a round trip" to wealth, and replaces
option 3.

**Drafted as [ADR-0018](adr/0018-the-game-server-owns-the-fight.md), 26 October**, Joe: "yes, draft the ADR for the
server owning the fight". Beyond the above it settles: reports every 2 s and when a character leaves, a death reported
at once and costed in one transaction, every report carrying an id the API applies once (writing behind without that
is how MMOs duplicate things), and four stages, the per-hit endpoint kept until the switch so both can be fought.

**Accepted 6 November**, Joe: "yes, I accept ADR-0018", and of point 6, the rule ported to C++ with shared cases, "yes
to (a)". ADR-0003 is marked amended and M6 names it. The stages are 204 to 207.

**What the move was** (the plan as written before it, 20 October):
- **Install PostgreSQL 17 on Windows as a service:** `winget install PostgreSQL.PostgreSQL.17`, EnterpriseDB's
  installer, 374 MB. `docs/setup.md` already lists it as the alternative to Docker. Initialise the cluster with
  `--locale=C -E UTF8` and the `spacemmo` role, listening on `127.0.0.1` only, with the compose file's settings.
- **Move the dev database across** with `pg_dump` and `pg_restore`, keeping Joe's account and characters.
- **Take over port 5432 once the Docker container is stopped** (`docker compose down`, keeping its volume as a
  fallback). Then none of the five connection strings change.
- **Make the native install the primary path in `docs/setup.md`.** `infra/docker-compose.yml` stays for a machine
  that prefers Docker. Nothing in `scripts/` names Docker, and there is no CI.
- **Then fight, and read `Api.log`:** `Round trips, ms` should read single digits where it read 61.

## 203 — A stamina report whose answer is lost is awarded twice

**Done 13 December, with 205.** Belongs to **M6**, with 101. A failed stamina report is now kept whole, amount and id,
and sent again unchanged until the API answers (`USpaceMMOCombatComponent::ReportStamina`); `POST /combat/stamina`
takes a `reportId` and applies an id once, answering a repeat with the first answer, in the `applied_reports` table
205's fight reports use. Leaving with a report out sends the rest under an id of its own. Tested: the API's
`A_stamina_report_with_an_id_is_awarded_once` and the Data suite's once-only tests (a mutation removing the id check
failed exactly those). **Not exercised in a playtest:** the client's resend, which needs the API to fail mid-report.

**As found, 26 October:** `USpaceMMOCombatComponent::
ReportStamina` counts a report as sent, and takes it back when the request fails so the next report carries it again.
A request the API applied and whose answer never arrived (a timeout, a dropped connection) fails on the game server
all the same, so the same stamina is reported and awarded twice. Rare on one machine, where nothing has been seen to
time out, and small: stamina XP. But it is the write-behind duplication ADR-0018 point 5 exists to rule out, in the
one write-behind report the game server already sends.

**The fix, as ADR-0018 has it for every report:** the game server gives each report an id and sends the same id
again on a retry; the API records the ids it has applied in the report's own transaction and answers a repeat with
the first answer, applying nothing. A table and a column, so a migration. Do it with 205, which needs the same table.

**Not measured:** whether it has happened. It would show as a "Stamina: reporting N spent by character C failed ...
kept for the next" warning in the server's log for a report that `Api.log` shows the API answering, at the same moment.

## 204 — ADR-0018 stage 1: combat's rules in C++, kept equal by shared cases

**Done 12 December. Nothing calls the port yet; 205 does.** Belongs to **M6**. [ADR-0018](adr/0018-the-game-server-owns-the-fight.md) point 6. `Pvp.CanAttack`, `FactionSpace`'s zones and territory, and
`Hits.Damage` ported to C++, about 360 lines of C# with comments, all pure. The C# suite writes a file of cases from the
real faction space (positions, factions, protection, attack times, and the answer), and the client suite reads it and
must agree, so neither copy drifts without a test going red. The C# stays the reference.

- **The port:** `client/Source/SpaceMMOBackend/Public/SpaceMMOCombatRules.h`: `FSpaceMMOFactionSpace` (`ZoneAt`,
  `TerritoryAt`), `FSpaceMMOAttackAttempt`, `FSpaceMMOPvp` (`CanAttack`, `WasProvoked`), `FSpaceMMOHits` (`ZonePercent`,
  `FacingPercent`, `Damage`). The arithmetic is in the C#'s order, so points exactly on a radius round the same way.
  Times are `FDateTime`/`FTimespan`, whose 100 ns ticks are .NET's, so the retaliation window's edge compares exactly.
  **Two choices the C# did not make:** a negative weapon damage is logged and does nothing, and an unknown zone or
  facing counts as plain, both with an `ensure`, where C# throws: a game server should not fall over on bad content.
- **The cases:** `client/Source/SpaceMMOBackend/Private/Tests/Cases/CombatRules.json`, 1,736 attacks and 441 hits,
  written by `services/SpaceMMO.Data.Tests/Combat/CombatRuleCasesTests.cs` from the shipped `origin.json`. The points
  are the Capital, every body, and points toward each body just inside, on and just outside both radii, and along
  the divide. A second faction space puts whole-number points exactly on each radius and on the plane. Each pair of
  factions is asked with and without protection, and with an attack never, a second ago, exactly the window ago, a
  millisecond past it, and a millisecond in the future. Every weapon damage 0-40 (every remainder the half-up rounding
  meets) and some large ones, on every zone and facing. No trigonometry or random numbers, whose last bits differ
  between runtimes; square roots and the four operations are exact in IEEE, so the file comes out the same anywhere.
- **A golden file.** When the C# answers move (a rule, or the authored faction space), its test rewrites the file and
  fails, saying to commit it; the client's `SpaceMMO.Combat.RulesAgreeWithTheServer` then says whether the port agrees.
- **Made to fail, five ways, each built and run alone:** the anchorage's edge made exclusive, the retaliation window's
  edge made exclusive, a point on the divide given to Faction B, damage rounded down at a half, and protection made to
  beat provocation. Every one went red, naming the case: for example the radius one on a point toward a body exactly
  40 km out, and the rounding one on 1 damage to the head (1.5, which C# rounds to 2).
- **Verified:** client suite PASS 378; C# Domain 609 and Data 346 passed.

## 205 — ADR-0018 stage 2: the game server decides and applies hits, and reports them in batches

**Done 13 December, behind `SpaceMMO.Combat.ServerDecides` (on), so either path can still be fought until 207.**
Belongs to **M6**.

- **The API.** `POST /combat/reports` (service only): an id, the hits (attacker, target, weapon skill, damage, killed,
  time) and the fighters (health, last moment of combat). `CombatService.ReportFightAsync` locks every character named,
  in id order, and in one transaction pays each hit's XP as `HitAsync` did (hit by hit, half up), moves each attack
  record forward only, records a killing hit's death (`DeathCostService.RecordDeath`), stores health, and records the
  id in `applied_reports` (migration `AppliedReports`). A repeat id applies nothing and gets the first answer; an id
  is not taken across kinds (stamina, fight). The answer gives each fighter's maximum health, the deaths, and any
  character it did not know. Refused: no id, over 10,000 hits, damage outside 0-100,000, a hit on oneself, a
  negative health, a fighter twice, **and any hit or fighter undated** -- a misnamed time binds to year 1 and would
  pass otherwise. `GET /combat/rules` serves the faction space. `/combat/{id}` now also says faction, protection and
  the attacks inside the retaliation window, by or on them.
- **The game server.** `FSpaceMMOFight::Judge` (in `SpaceMMOCombatRules`) refuses in `HitAsync`'s order -- self,
  attacker_dead, target_dead, no_weapon, no_rules, not_allowed -- and takes off no more than the target had. Health is
  held on the server: read from the API once, when the character arrives, and never again while they are there.
  Weapon, faction and protection are read again on every possession (stepping out of a ship) and on leaving a
  station on foot (`SpaceMMODockingComponent`), where the quest that ends protection is handed in.
  `USpaceMMOFightSubsystem` fetches the rules (retrying), keeps who attacked whom (learned from status too), and sends
  one report every 2 s while anyone fights, one out at a time; a failed one goes again unchanged. A killing hit sends
  at once, and so does a character leaving and the world ending. **What dying costs waits for the report carrying the
  death to be answered**, and so does respawning (`IsDeathUnreported` / `WhenDeathReported`), because the API refuses
  to bring back somebody it does not know is dead.
- **The wire, both ways in files.** The API suite keeps its answers to rules, status and a report as
  `Tests/Cases/CombatRulesAnswer.json`, `CombatStatusAnswer.json` and `FightReportAnswer.json`; the client's
  `SpaceMMO.Combat.ReportBodyIsWhatTheApiReads` writes `FightReportBody.json` from the judge's own hits, and the API
  suite posts it as it stands. Character ids are 101 and 102 in the files and mapped each way.
- **Made to fail:** the judge with the factions swapped (`JudgesTheSharedCases`, `JudgesAsTheApiDoes`); the body's
  `at` renamed `time` (the client test, then the API refused the body with a 400); the applied-id checks removed (the
  four once-only Data tests). In the fight playtest, built and played: costing the death at once rather than after the
  report (failed "costed after it, not before": costed at 87505, applied at 87640), and leaving a station reading
  nothing (B stayed protected and A's shot was refused).
- **`tools/playtest/scenarios/fight.py`** (`up --players 2 --races 0 3`): a human and an orc on Terra, rifles worn by
  SQL. B starts protected and A's shot is refused, on the server; B's story is finished and B docks and leaves; A's
  next hit shows on B's screen at once (1000 to 945), the API's health matches within a report, the attack is
  recorded, B dies, the killing report goes in the same frame and is applied before the death is costed, the API has
  one death with its killer, A is paid the XP the hits work out to, and B respawns. PASS, three runs in one session.
- **Verified:** client suite PASS 395; Api 142, Data 359, Domain 625.
- **Not exercised:** a report failing and going again (needs the API down mid-fight); a respawn that has to wait for
  its death (the API answered in 35 ms); `ServerDecides 0` since the kill sequence was shared out into `Die`; a
  character leaving mid-fight, and the world ending with a report waiting. Each logs what it does.
- **Found on the way:** the playtest's click does not reach the death panel's Respawn button (223), so the scenario
  respawns with the new `SpaceMMO.Respawn`, the button's own call.

**As planned:** ADR-0018 points 1, 2, 3 and 5. Judges with
`FSpaceMMOPvp` and `FSpaceMMOHits`; the game server still has to load the faction space from content. The server judges a hit, works out the
damage and takes it off health it holds. Every 2 s while anyone fights, and when a character leaves, one report: each
hit's attacker, target, weapon skill, damage and time, and each fighter's health and last moment of combat. The API
awards the XP, writes the attack records and stores health, in one transaction. **Every report carries an id the API
applies once**, which is also 203's fix. The server loads a character's recent attack records and their protection on
joining, and protection again on leaving a station. `POST /combat/hits` keeps working until the switch, so either path
can be fought.

## 206 — ADR-0018 stage 3: a death is reported at once

**Mostly done by 205, 13 December; what is left is small.** A killing hit now sends its report at once, with an id,
and the API records the death in it; what dying costs is still a second call (the loot subsystem's, as before), made
once that report is answered. Left: taking the cost in the report's own transaction. What the gap risks is a server
that dies between the two, and then the API costs the death itself when the character respawns, at the last
whereabouts and with no crate in the world -- 103's fallback. Belongs to **M6**. ADR-0018 point 4.

**As planned:** On taking someone to 0, the game server reports the
death, the killer and where, with an id, on its own and at once; the API records it and takes what it costs (103's
`DeathCostService`) in one transaction, and respawning works as now.

## 207 — ADR-0018 stage 4: retire `POST /combat/hits`

**Pending. 205 is done and a fight on the new path has been played by the harness (205's `fight` scenario); blocked
on Joe fighting on it, and on deciding whether 206's remainder matters first.** Belongs to **M6**. `POST /combat/hits` and
`CombatService.HitAsync` go, and with them the hit's timing log. The C# rules stay, as the reference 204's cases come from
and for the API's own uses.

## 208 — The game server's frames stall in a fight

**In progress. The frame watch is built, and found a first answer before any fight: the stalls it caught were the game
thread blocked on the hard disk (below). One fight will say whether the fight's stalls are the same.** Belongs to **M6**, with 202.
This is what ADR-0018's gain is capped by: a hit can show no sooner than the server's next update.

**What the staged server's log shows** (every line carries the frame counter; a 30 Hz server is 33 ms a frame):

| 6 November | ms a frame | gaps of 100 ms or more inside one frame step | worst |
|---|---|---|---|
| auto-dodge only, before the first shot, 5.5 s | 43 | 2 | 421 ms |
| shooting, 44.6 s | 50 | **27** | 525 ms |
| auto-dodge only, after the last shot, 12.2 s | 41 | **0** | |

**What it costs:** an answer from the API sat 271–712 ms before the server read it (202); a press took up to 500 ms to
reach the server (195, 209); the bolt came back in 136 ms where 198 had about 50; and a dodge's untouchable window
stretches by the clock, because it is judged on simulated time (195).

**What the log rules in and out, without proving a cause:**
- **It comes and goes with the fight, not merely with two clients being open**: both were running and the target still
  rolling in the 12 s with none. **But not shot by shot.** Only 13 of the fight's 29 stalls have a shot in them, 21 are
  within half a second of one (and half a second either side of 26 shots covers over half of those 45 s, so that is
  little better than chance), the worst began half a second before a shot with none in the 3.6 s before it, and a
  stall of 585 ms came 4 s before the first shot. So whatever it is goes with the fight, and is not the shot's handling.
- **Not only the API's work on the same cores.** The stall around shot 5, 390 ms across one frame step, came with no API
  call in flight: the last was answered 2.6 s earlier, and shot 5 missed.
- **Probably not the shot's own code.** From arrival to asking the API took 2 and 7 ms on shots 21 and 24, and up to 227
  ms on others, for shots of a similar length. Work that varies a hundredfold is waiting for something, not working.
  Not proven: `ClearDistanceMetres` walks the terrain in 2 m steps on the game thread, and has never been timed.

### The frame watch, built 6 November
Joe: "start on 208". `USpaceMMOFrameWatchSubsystem`, on the server and every client. Any frame over
`SpaceMMO.FrameWatchMs` (100; 0 is off) logs a `FRAME:` line, and a `FRAMES:` summary every ten seconds says it ran.
- **By stage**, from the engine's own delegates: waiting (before the world ticks: the tick-rate wait), receiving (packets
  and RPCs), actors, sending, after (HTTP answers; drawing, on a client).
- **Each both by the clock and as how long the game thread actually ran**, with how busy the machine was. That is the
  point: ran most of it is the server's own work; ran none on a busy machine is waiting for a core; ran none on a quiet
  machine is blocked on something. The clock alone reads the same for all three. Thread time comes from Windows
  (`GetThreadTimes`), good to about 16 ms.
- **Verified:** client suite 356 (3 new). A frame walked through by hand lands in the right stages and the line reads as
  it should; summaries come every ten seconds and start over. `AWaitingThreadReadsAsNotRunning` is the measurement
  itself, against the real clocks: a quarter-second's sleep and a quarter-second's spin must read differently. **Broken
  on purpose, each failing:** a stage charged to the one being entered; a summary that never starts over; "running" read
  off the clock (the sleep then read 0.251 s of running). Re-cooked, and seen running in the staged server, below.

### Found before any fight, 6 November: D: is a spinning hard disk
The rig (`scripts/rig-remote-drawing.ps1`, three headless clients, nothing rendering) run once to see the watch work
found the server stalling with the game thread not running at all, on a machine with cores to spare:

| The same 45 s rig | first run, after the cook | run again, files warm |
|---|---|---|
| slow frames | 6 | 1 |
| worst | 952 ms | 787 ms |
| game thread ran in them | **0 ms, all six** | 250 ms, the one |
| machine busy | 22–68% | 100% |
| where the time went | receiving, in five | waiting |

- **Blocked, neither working nor short of a core.** So not what the section above guessed, for these.
- **Each comes the first time something runs.** The first client's connection took 480 ms and the next two under 1 ms;
  the first character's spawn 885 ms and the next two 1 ms. Warm, they vanish.
- **`D:` is a Seagate ST2000DM001, 7,200 rpm.** The engine, both clients' binaries and content, the staged server, the
  API and every log are on it. Postgres is on `C:`, a Samsung 990 PRO. A thread that misses the cache waits on a disk
  head: no CPU, an idle-looking machine. Reads on `D:` in the warm run: 0.2 a second.
- **What it may also explain, unproven:** the first hit's 2.6 s "between" in the API (202), which is 224 ms warm on an
  idle machine, and 26-minute builds.
- **Not shown: that a fight's stalls are this.** The rig's are all first-time. A fight's come and go for 45 s.
- **Also found:** a re-cook deletes the staged server's logs. The fight of 6 November's `SpaceMMO.log` went with the
  cook, after the numbers here were taken from it. Copy it first.

**Next: one fight**, with the watch on and disk counters recording, a minute as usual and a minute with both clients at
`t.MaxFPS 60`. Each `FRAME:` line then says which it is, and the counters say what `D:` was doing. If it is the
disk, the fix is moving the project off `D:`; `C:` has 635 GB free, and a junction would keep every path in the scripts.
Joe's call, and its size is not measured. Two clients, a server, the API and Postgres on eight cores is also not what
players will have.

## 209 — A dodge's direction should travel with its press

**Pending. Found 6 November reading 195's playtest; not built.** Belongs to **M6**, with 195. The walk model takes a
dodge's direction from `Move` in whatever input the server steps when it first sees the new press count. `ServerSendWalkInput`
is unreliable and each input replaces the last, so the count always gets there but the `Move` of that moment need not.
A press arriving after the direction key is let go is a **hop on the server and a roll on the player's screen**, and
reconciliation drags them back. `SpaceMMO.AutoDodge` did it on 2 of 26 presses: it lets go after 0.4 s, and those two took
500 and 494 ms to arrive. A player holding a direction will not meet it; one tapping a direction with the roll, in a fight,
can.

**The fix:** `FWalkInput` carries the direction as it stood at the press, beside the count, and the step uses that, so a
late press still goes the way it was pressed. A walk-model test: the press seen with `Move` already zero rolls the
way it was pressed. Changes the input's layout, so a client build and a re-cook. `FAutoDodge`'s hold then only has to
outlast nothing, and its comment says otherwise until then.

**Ruled out:** a hop reaching the server for any other reason. The 24 presses that arrived within 301 ms were all
rolls, and the 2 that took longer than the hold were both hops.

## 210 — An agent that playtests the game

**Built 11 December.** Joe: *"I would love an agent to automate the user testing that I'm currently required to do."*

`tools/playtest/playtest.py` runs a private game and plays it: its own database (`spacemmo_playtest`), API (5091),
server (7799) and accounts, and clients that draw on the real graphics card to no window. Commands reach a client
through `USpaceMMOPlaytestDriver`, which is there only with `-PlaytestDir=`: it presses keys and clicks **through Slate,
as a hand does**, so what is tested includes the binding, the focus and the screen in the way. It answers with the
words on the screen and where they are, where the character is, and pictures. `.claude/agents/playtester.md` is the agent.

- **No cook.** Server and clients run from the editor's build, so compile and go: up in about 45 s warm.
- **Scenarios** in `tools/playtest/scenarios`: `smoke` (15 checks: walk, sprint, three screens, gather scrap) and `worlds`
  (stands on all five and takes a picture).
- **Verified:** both run and their pictures looked at. Client suite 358. `SpaceMMO.Playtest.SteersTowardWhatItIsSentTo`
  covers the steering's signs.

**What went wrong building it, each a way for it to lie or do harm:**
- **It overwrote Joe's remembered sign-in**, `client/Saved/session.txt`, with a playtest account's. Sign-ins are only
  signatures and the playtest API had Joe's signing key, so his next game would have opened as whoever is account 1 in
  his database. Now its API has its own key, and `up` fails if that file changes. **The cause was a bug in the game**,
  fixed: the login screen, which exists behind every sign-in, remembered one made from a credentials file too.
- **"E mines it" passed on the prompt's own words.** Looks in the inventory now.
- **The API's service secret is in user secrets**, which outrank `ServiceSecretFile`; the environment outranks both.
- **A server is ready when it ticks** (a `FRAMES:` line), not when its socket opens, which can be minutes earlier.
- **`-DisablePython`**, or editor add-ons hold it up for minutes.

**It cannot tell:** whether a cook works, what real players' frame times are (everything shares one machine), how
anything feels, or sound.

## 211 — All five worlds were drawn in Ares' colours

**Done 11 December; found by 210's first tour.** Belongs to **M7**, with 123. Verdance and Grimhold both drew red-brown.
On a client the palette arrives a frame before the planet's `BeginPlay`, which put the plain material back over it. Joe's
own log of 6 November has the same order, so every networked game had it. The log said each world was "painted", and
each had been.

Two faults, either enough alone: `ApplyTerrainMaterial` replaced the painted instance, and `SetTerrainPalette`, coming
first, painted an instance of the engine's placeholder, which takes any parameter and draws none.
`SpaceMMO.Terrain.PaletteReachesTheGroundInEitherOrder` tries both orders, and failed on the old one. Seen in the running
game afterwards: Verdance green, Grimhold black, the Capital pale grey.

## 212 — A sky

**On by default since 11 December, on Joe's yes; stars, per-world air and the server's clock still to do.** Belongs to **M7**. Every world's sky is black, day and night, and nothing on any of them says otherwise.
First of the Capital's tasks ([worlds/capital.md](worlds/capital.md)): the largest part of every picture, what the others
are judged under, and built once for five worlds. Air, sun, clouds, and a day that turns, with each world's own colours
in `data/` beside its palette. Show Joe before building.

**Built 11 December behind `SpaceMMO.Sky`, and switched on by default the same day when Joe had seen the pictures.**
`SpaceMMO.Sky 0` still brings back the black sky and the old light, for comparing. `USpaceMMOSkySubsystem` puts the
engine's sky atmosphere and volumetric clouds on the nearest body's centre (`PlanetCenterAtComponentTransform`, a ground
radius of 20 km, which the engine takes down to 0.1 km), moves them when the render origin rebases, and turns the key
light to the sun. Turning the switch off destroys both and puts the key light and ambient back as they were: a playtest
took the same picture before and after and they match.

- **One sun for the system, turning about Y, leaning 25 degrees.** About Z, the obvious axis, it would stand for ever
  over Borlash, which is on the Capital's +Z pole. `SpaceMMO.Sky.SunGivesEveryStartADayAndANight` checks Borlash and a
  real homeworld start (`origin.json`) each get a full day and a full night, and that noon at Borlash is hour 12. It
  was made to fail by turning the sun about Z: "Full night at some hour over Z=1" failed, as it should.
- **The hour is `SpaceMMO.Hour`, a console variable, for now.** It should come from the server's clock so everyone
  agrees, and how long a day is is Joe's to say. A consequence of the lean worth knowing: small caps round ±Y have a
  polar summer and a polar night, as Earth's poles do.
- **The clouds are `/Game/Sky/M_Clouds`, made by `tools/sky/ue_make_clouds.py`.** The engine's own cloud materials
  are sampled across a flat world, and would streak on every side of a ball but the top. These are a noise in
  kilometres from the planet's centre, which the game sets each rebase, so they are the same all round.
- **The fill light was a second sun.** Every directional light is an atmosphere sun by default; the fill light is told
  not to be.
- **Seen in the running game** (`python tools/playtest/playtest.py run sky`): blue by day, gold at dawn, dusk glow, a
  dark night with the city's lights, clouds over both Borlash and Terra. The first run's pictures were taken while
  shaders compiled and had no clouds; the second, with them warm, did. **Still wrong, and not the sky's:** the
  Capital's ground is near-white by day, which is the exposure (bias 8, manual) and 213's palette.
- **On by default.** The playtest scenario now checks the sky is up before anyone touches the switch, then takes its
  picture without it by turning it off. Run 12 December from `H:`: passes, `Sky: raised` at frame 0.
- **Night on Terra has bright clouds over dark ground, and that is right.** At 16:00 by Borlash's clock Terra is in
  night (the sun 43 degrees down), but on a world of 20 km radius the line between day and night is a few kilometres
  off, so distant clouds a few kilometres up are still in sunlight. Striking; not a bug.
- **Not done:** stars at night, each world's own air colour in `data/`, and the hour from the server, with a day
  length that is Joe's to choose.

## 213 — The Capital's ground

**Pending, after 212.** Belongs to **M7**. Textures where 121 left flat colours, on the channels it left for them. And
its palette: the board is green and stone, `origin.json` is grey, and grey is what 211 showed. Textures per world are
then content, as the palette is.

## 214 — The Capital's plants

**Pending, after 213.** Belongs to **M7**. Grass, bushes and trees scattered by every client from the terrain function, as
121 sketched: no content, no network, and nothing to gather. Trees are the exception if a player cannot walk through
one, because the server then has to agree where it is (ADR-0013): decide before building.

## 215 — The Capital's sea

**Pending.** Belongs to **M7**. The board says 68% water. The cheap way is a sphere at a sea level, with the ground
showing where it is higher; what makes it expensive is walking into it, which the server adjudicates. Joe to say: a
shore that stops you, wading, or swimming.

## 216 — Creatures: zones, roaming, chasing

**Done 12 December: two Rooftop Predators roam a zone west of Borlash's landing spot, chase whoever walks up and give
up at their leash, on the game server.** Joe agreed [worlds/capital.md](worlds/capital.md)'s creature rules that day
("the creature rules are good"). Belongs to **M6** (PvE). Zones in `data/`, and creatures
the game server spawns in them that wander, notice, chase, give up and go home. Plain shapes will do until 217.
Fighting is 218.

**Plan, 12 December, in two stages, the way resource nodes already travel:**

- **216a, content to the wire.** Kinds in `data/creatures/creatures.json` (name, the asset folder, temper, health,
  walk and run speeds matching the clips, how near it notices, how far past its zone it chases, how long it takes to
  come back); zones in `data/creatures/capital.json`, one file per world (body, direction, radius, which creature, how
  many). The
  validator refuses a hostile zone whose circle, chase included, reaches a station's pad: "nothing hostile inside
  Borlash's walls" as a rule rather than a promise. Seeded into two tables, served at `/world/creatures`, parsed by
  the client with a test fed what the API actually sends.
- **216b, the game server's creatures.** The server spawns each zone's creatures, replicated; every machine draws
  them on its own ground from a direction on the body, as a loot crate is placed. A pure brain, tested headless:
  wander the zone at walking pace with pauses; a hostile one notices the nearest player within its radius and runs
  at them, stopping at arm's length; past its zone and chase it gives up, runs home ignoring everyone and is whole
  again; a skittish one runs from whoever comes near. Who hurt it most waits for 218, which has damage. No steering
  round things: zones go on open ground (capital.md). The client-only Predator by the landing spot goes.

**216a as built.** `CreatureKind` and `CreatureZone` in the domain's content pack, validated, upserted into
`creature_kinds` and `creature_zones` (migration `CreatureZones`; **Joe's database needs a `--seed` to have them**), and
served without ids at `/world/creatures`. The rule for the city: a hostile zone's radius plus its chase must stay clear of
every station's pad and its blend (or its docking range, for a station with no pad). `CreatureContentTests` refuses one
740 m from Borlash's centre and accepts 760 m; made to fail by dropping the chase from the reach. The shipped zone is
`zone_capital_predators_west`: two Predators, 120 m radius, 600 m west of the landing spot and 1.1 km from Borlash.
`CreatureEndpointTests` writes the API's real answer to `client/.../Tests/Cases/WorldCreatures.json`, and
`SpaceMMO.Protocol.ParsesTheCreaturesTheApiSends` parses that file and compares it with `data/creatures` (made to fail by
renaming `noticeMetres` in the parser: "notices expected 20 but was 0").

**216b as built.**

- **`FCreatureBrain`** (`SpaceMMOCreatureBrain.h`), a pure function on a sphere of the body's drawn radius: positions
  are unit directions, distances are along the ground (atan2, not acos, which has no digits left a few centimetres
  apart on 20 km). Modes Pause, Wander, Chase, Flee, Return; gaits Still, Walk, Run choose Idle, Walk, Run.
- **Wandering** makes for a random point in the zone a stroll of at most 20 m at a time, pausing 3 to 8 s between.
  The first version walked 96% of the time; the second picked a new point every stroll and never got more than 56 m
  from the middle. Twenty simulated minutes now reach 60 m and more and never leave the zone.
- **Separation, after the first playtest with both chasing**: they gave up, and got home, in the same millisecond,
  one mesh inside the other. Creatures keep 3 m apart (the Predator is 2.7 m long), home is within 3 m of the zone's
  centre rather than on it, and every stroll and every run home has a stuck timer. Without the home tolerance the second
  ran in place against the first until its timer let it go, 8.6 s; `KeepsApartFromItsKin` failed on that and on
  separation removed (0.08 m apart).
- **Seven headless tests** (`SpaceMMO.Creature.*`): ground measured, wanders its zone, hostile chases (21 m unnoticed,
  19 m noticed, there in 2.5 to 3 s, at arm's length, facing them), gives up at its leash (180 m, home in about 30 s
  noticing nobody), goes home when its target is gone, tempers differ (neutral ignores a player a metre away, skittish
  flees to 30 m), keeps apart. Also made to fail by a doubled leash and by a zero arm's length.
- **`ASpaceMMOCreatureActor`** is the server's and replicated: asset, body key, direction, heading and gait, the
  vectors as exact doubles. Each machine draws it on its own terrain through its own render origin, eased toward the
  server's word (a jump of over 20 m is taken at once), standing along the ground's normal; a dedicated server loads no
  mesh. It sees players on foot on its body, alive, within 0.5 km of the ground. `bAlwaysRelevant`: every client is sent
  every creature, right for two and wrong for hundreds.
- **`USpaceMMOCreatureSubsystem`** fetches `/world/creatures` on the server (and a standalone game, its own server),
  waits for the planets to settle, and spawns each zone's count at points seeded by the zone's key, so a log reads the
  same twice. It logs a zone it cannot fill. The client-only placement is gone.
- **Seen in the running game** (`python tools/playtest/playtest.py run predator`, a dedicated server and one client):
  the server spawned two, the client drew both and spawned none; one noticed the player at 19.8 m, stood 2.52 m off
  facing them, every clip played there; the player sprinted for Borlash and it gave up 180.1 m from home with them
  48.6 m ahead, and was home 30 s later, 3.0 m from the centre. Both chased in one run (before separation). The scenario
  counts only server lines written during the run, since the server and its log outlive one.
- **Not yet:** health, respawn and anger wait for 218, which has damage; no skittish or neutral creature is authored, so
  those tempers are tested headless only; from the landing spot the Predators are over the horizon (283 m on the
  Capital), so nobody sees them until they walk west.

**Joe's first playtest, 12 December (standalone, `play.bat`).** "Looks great", with two findings:

- **It could not be found.** Joe landed 250 m from the zone's centre, then walked 340 m from it to one side, never in
  sight over the 283 m horizon. The log showed both spawned and strolling. Nothing in the game said where they were, so
  **`SpaceMMO.Creature.Where`** now prints, for each creature this machine has, how far it is along the ground, which
  way to turn from where the camera looks, its gait, and whether it is drawn, with a mesh, and how far the drawn mesh
  is from the player's pawn. A drawn distance far from the ground distance means drawn in the wrong place. The lines go
  to the console, which also writes them to the log (`FConsoleOutputDevice` forwards to `GLog`; a `UE_LOG` as well
  wrote every line twice).
- **It stuttered when walked away from.** The log had Run and Idle swapping every frame, sixty times a second. The
  player walks at 6 m/s and the Predator runs at 6, so it trailed at exactly arm's length and arrived, and did not, on
  alternate frames, the gait following one threshold. Now the two thresholds are kept apart: standing at arm's length,
  it runs again only once the player is 1 m beyond (`RejoinMetres`); running, it stands only after 0.3 s with nothing
  to do (`SettleSeconds`), so a tick on which the player's new position has not arrived does not stop it.
  `SpaceMMO.Creature.FollowsWithoutFlickering` walks a player away with the position arriving every other tick, at 6
  m/s and then at 3 (caught up with). It failed with 16 gait changes against the one-frame rule, and on a shuffle
  setting it running with the margin removed; `HostileChases` checks it stands after the settle.
- **Seen in the running game** (`playtest.py run creature_where`, dedicated server and one client): `Where` drew both,
  each within 5 m of the ground distance; facing the scrap deposit on +Y they were "turn 106 degrees right", on -Y
  "left", facing one "ahead". Walked away from for 8 s, the client played one clip change (Run) and the Predator
  stayed 3 m behind. The `predator` scenario still passes (noticed at 19.9 m, stood 2.53 m off, gave up at 180.2 m).
  **Not seen standalone**, which is what Joe plays: the brain runs the same there, and the uneven-update case is the
  headless test's.

**The playtester, 12 December (dedicated server and standalone, 23 manoeuvres).** The flicker was gone: no two clip
changes under 0.25 s apart anywhere. But the fix brought a fault of its own: after the player stopped, the Predator
often ran on the spot beside them, once for over 80 s, one `plays Run` and nothing after. A player's character creeps
0.3 to 3 cm/s after its keys are released (task 222), and the settle counted any step over 0.1 mm a tick as moving: every
case that kept running had the player creeping away faster than that, every case that stood was slower. Now following
slower than 0.25 m/s (`SettleBelowMetresPerSecond`) counts as nothing to do. `FollowsWithoutFlickering`'s stop has the
player creep away at 2 cm/s; with the old threshold it never stood. Also from that run: `Where` read "turn 10 degrees
right" with a Predator under the crosshair at arm's length, measured from the pawn while the camera sits over the
shoulder; it now measures from the camera to the drawn mesh.

- **The playtester's tools, kept:** `playtest.py solo x y z` starts a standalone game as player S on the playtest's API
  and accounts (it stops itself if its command line lost either, or if a playtest account would be remembered as
  Joe's); `predator_follow` puts a Predator at arm's length through eight manoeuvres, counting clip changes and whether it
  stands, and `creature_where_turns` checks `Where`'s turns against pictures. `predator_follow` now rejoins before each
  manoeuvre on the dedicated server: eight in a row walked the Predator to its leash, where it gave up as it should.
- **Seen after the fix:** `predator_follow` passed all eight manoeuvres on the dedicated server (walk away, backwards,
  stop-go three times, circles, through it, a fourteen-tap shuffle, strafing round it, a 30 s stand): no clip changes
  under 0.25 s apart, and it stood at 2.49 to 3.14 m every time the player stopped, with the player creeping 0.4 to 0.8
  cm/s. Standalone (`solo`), the three that failed most there -- walk away, backwards, stop-go -- passed the same way.
  `creature_where` and `predator` pass. Client suite 388.
- **Decided, 13 December:** the Predator ran at 6 m/s and a player walks at 6, so a walking player could never be caught
  and a Predator that fell behind -- after a slow frame standalone, the playtester saw it trail at 5.2 m -- never closed
  the gap. Joe: it should outrun a walking player. It runs at 8 m/s now. Sprinting (10.8) still gets away from it,
  which is Claude's pick rather than Joe's and is to be played; `SpaceMMO.Creature.HostilesOutrunAWalker` holds every
  hostile between the two, reading `data/creatures` and the walk model's own numbers.

**The Run clip at 8 m/s, 13 December.** Its clip was made for 6 m/s (a paw on the ground slides back at exactly that),
so it is now played at the speed the creature is drawn moving over the speed it was made for, between 0.5 and 2 times:
the standard speed-matched playback of a locomotion cycle. One rate for the gait would have been wrong the other way,
because a Predator that has caught a walking player runs at their 6 m/s, not its 8. The speeds the clips were made at
are a table in `ASpaceMMOCreatureActor::ClipMetresPerSecond`, and `ClipSpeedsAreTheAuthoredOnes` reads
`predator_animate.py`'s `CLIPS` to keep it so. `Where` now ends with the drawn speed, the clip and its rate.

- **Seen:** the new `predator_outruns` scenario on the dedicated server: stood over, sprint away 4 s (11 m gained),
  closing at 8.1 to 8.2 m/s with the Run at 1.35 to 1.37x, standing again at 3 m; walked away from for 6 s, it was at
  3 m at the end, running at the player's 5.5 m/s with the Run at 0.91x. Walks read 0.8 m/s at 0.96 to 1.02x.
  `creature_where` and `predator` pass (noticed 19.8 m, stood 2.52 m, gave up at 180.1 m). Client suite 391, Api 133,
  Data 348, Domain 625.
- **Mutations, each restored:** the data back at 6 m/s fails `HostilesOutrunAWalker`; the brain tests' Predator at 6
  fails `FollowsWithoutFlickering`'s new catch-up check (it trailed at 3.50 m); the table's Run at 8 fails
  `ClipSpeedsAreTheAuthoredOnes` and `GaitPlaysAtItsSpeed`.
- **Not checked by anything headless:** whether 1.33x looks right. The rate makes the paws keep pace with the ground,
  but a cycle a third quicker is a quicker-looking animal, and that is a look for Joe. If it reads as scurrying, the
  answer is a Run re-authored at 8 m/s with a longer stride, and the table follows it.

## 217 — The Rooftop Predator, ready for the game

**In the game, 12 December, for looking at: one stands by Borlash's landing spot and plays any clip on a console
command. Joe approved the look and the clips on 11 December, all but Die, which was redone the same day; he asked
for it in the game the next.** Belongs to **M6**. The first of five: a light
mesh with the detail baked in, its size, a skeleton, and its clips. **Measured 11 December:** 1.5 million triangles, one
mesh, one 4096 texture set, no skeleton, no clips; the other four the same. The wireframe and the clips go to Joe before
they go in the game.

Three scripts rebuild it from Joe's FBX in about a minute, each in a background Blender
(`tools/creatures/predator_bake.py`, `predator_rig.py`, `predator_animate.py`; `predator_preview.py` makes the review
videos). The editable source is `client/RawContent/Creatures/RooftopPredator/animated.blend`, with its four maps beside it.

- **Mesh:** 20,000 triangles at 2.4 times the modelled size: 2.8 m nose to tail-tip and 1.08 m at the shoulder, a big
  cat's. Colour, normal, roughness and metal baked from the original at 2048 on the GPU. Then `_ORM` (roughness and
  metal where Unreal reads them) and `_E`, a mask of its lights taken from the cyan in its colour: 3.8% of the texture,
  checked by eye against the colour map. That is what Pounce brightens and Go dark puts out.
- **Skeleton:** 29 bones: root, pelvis, three spine, neck, head, six tail, four per leg. Joints read off pictures of each
  side over a 10 cm grid (it stands mid-stride, so the sides differ) and centred in each limb from the mesh. Nearly rigid
  skin, at most three influences, because it is a machine with pinned joints. Bent to extremes, every part stays whole.
- **Clips, at 30 fps, in place unless said:** Idle 2.0 s, Walk 1.0 s for 0.8 m/s, Run 0.6 s for 6 m/s, Rake 1.0 s
  (claws land at 0.30 and 0.55 s), Pounce 1.9 s (crouches to 0.8 s, lands at 1.53 s, and carries **10 m of root motion**),
  Bite 0.9 s (hit at 0.35 s: the strike out of Go dark), Hurt 0.5 s, Die 1.6 s. Times are on each Action as properties.
  Written as where the paws go, solved by IK and baked to every bone: **every paw on the ground reaches where it was sent**,
  measured on every frame. Only paws in the air fall short: up to 10 cm in Rake's swipes and 6 cm in Pounce's flight.
- **Known weak:** the unwrap is Blender's automatic one, thousands of small islands; it wastes texture and may show seams
  far off. A hand unwrap is the fix if it does. The Run is a plain gallop, not yet looked at against reference.
- **Die, redone after Joe's review:** "the feet stick up weird in the back". The review camera stands at the front left
  and never showed it. From behind (`predator_preview.py ... Die --angles`, added for this), the hind paws had been
  kept in a standing pose under hips that drop half a metre. The legs folded into a crouch, and the left one, lifted
  clear because the body rolls, ended in the air with its toes up, because the toes hold a world orientation that
  ignored the paw tipping. Now the hind legs go limp: they slide back, each paw tips until it lies flat behind the
  hock, and the toes turn with it to trail. Mid-fall the paws leave the ground, so the toes knuckle over as they drag
  rather than swinging through the floor. Every leg still reaches where it is sent (0.0 cm worst).
- **Into Unreal, 12 December.** `tools/creatures/predator_export.py` writes `RooftopPredator.fbx` (mesh, skeleton, all
  eight clips as takes) from `animated.blend`; `tools/creatures/ue_import_predator.py` makes `/Game/Creatures/Shared/
  M_Creature` (colour, normal, ORM, and the light mask as `GlowColour x Glow`, a parameter Pounce and Go dark can drive)
  and, under `/Game/Creatures/RooftopPredator`, the textures, `MI_`, `SK_` on its own skeleton, and
  `anim_RooftopPredator_<Clip>`, Pounce with root motion on. It measures what it made and prints a Result.
- **Exported in metres, every animated pose was 1/100.** Blender's FBX, with either `FBX_SCALE_ALL` or
  `FBX_SCALE_NONE`, gave Unreal a skeleton in metres under a root bone scaled 100. The mesh is bound under that same
  scale, so the rest pose looked perfect: 276 cm long, hips at 83 cm. The clips carry no such scale on their root, so
  they drew the body at 1/100: Pounce's leap stored as 10 cm, Die's hips dropping half a centimetre. The export now
  works in centimetres: in memory, the scene's unit becomes the centimetre, the armature is scaled 100 (the mesh, its
  child, with it; scaling both made the mesh 10,000 times larger) and applied, and every location key is multiplied
  by 100. The `.blend` is not changed.
- **Two of the three tries that led there were measured against the wrong skeleton.** Re-importing over an existing
  skeleton reuses it and does not update its reference pose, so each export was read against the one before and looked
  as if it changed nothing. The import now deletes the last mesh, skeleton and clips first.
- **`SpaceMMO.Creature.PredatorIsTheReviewedOne`** checks the imported assets: size, skeleton at size with an unscaled
  root, the head along the actor's +X once turned, every clip at its length, Pounce's root motion 10 m. Made to fail by
  importing the metres export and by flipping the turn's sign: "Its root bone is not scaled" and "Turned, its head lies
  along the actor's +X" both failed. **Pounce's 10 m alone does not catch the metres bug**: extracted root motion
  includes the root's scale and still read 10 m. The root-scale line is what does.
- **In the world: `ASpaceMMOCreatureActor`, placed by `USpaceMMOCreatureSubsystem`.** It was placed on each client, as
  deposits are, once the planets wore their final terrain: one Predator 25 m from the Capital's +Z pole, facing it.
  216 replaced that the same day with the game server's, replicated, in a zone; how it is drawn stayed.
  The actor measures which way the mesh faces from its skeleton (tail tip to head: +Y in the mesh, so it turns it -90
  degrees) rather than assuming the axes. `SpaceMMO.Creature.Play <Clip>` plays any clip; Idle, Walk and Run loop,
  the others play once and go back to Idle, Die holds.
- **Pounce's leap needs consuming.** The single-node player `PlayAnimation` uses extracts root motion from any clip
  with it on, whatever the instance's mode (`FAnimNode_SingleNode::Evaluate_AnyThread` passes the sequence's own
  flag), so the root is pinned and the leap handed over to be consumed. The first playtest's mid-leap picture had it
  crouched where it started, and `NoRootMotionExtraction` changed nothing (the log showed mode 0 and a root at 0).
  The actor now asks for root motion from everything, consumes it each tick and moves the body by it, as 216's
  movement will; a new clip brings it home. It logged root and pelvis a few times a second during a one-shot clip:
  at 1.20 s into Pounce the root was 526 cm forward and 109 cm up, the authored track. That logging went with 216.
- **Seen in the running game** (`python tools/playtest/playtest.py run predator`): placed, mesh loaded and turned to
  face the player walking up, idling, every clip taken. Pictures: it faces the camera, the cyan lights show, Rake's
  paw is up, Pounce is in the air at the camera, Die lies down.
- **Next:** 218, which makes it fight (216 made it move). The Run against reference, and a hand unwrap if seams show.

## 218 — Fighting creatures

**In progress: piece 1 of 3 done 13 December.** Belongs to **M6**. 205 gave the game server the fight. The Predator
first, in three pieces: (1) health, shots, its Rake and kill XP; (2) Pounce, Bite, the weak point and going dark;
(3) the body to gather from. **Loot decided by Joe on 11 December: New World's way**, the kill pays weapon XP and the
body is gathered from with the gathering skill, never credits or finished gear (`worlds/capital.md`). Still open: what
each body gives, how long it stays, and whether only the killer may gather it. **XP decided by Joe on 13 December:
paid on the kill**, not per hit.

### Piece 1, built 13 December

- **The game server owns a creature's health** (ADR-0018's split): shots meet a capsule fitted to its skeleton, damage
  is the weapon's, and on 0 it dies, plays Die, lies 60 s, and comes back after its kind's `respawnSeconds` somewhere
  in its zone. The kill goes in the next fight report at once (`creatureKills`), and the API pays it.
- **It fights back.** Hurt, it turns on whoever has hurt it most among those it can see (a tie goes to whoever hurt
  it first), runs at them, and within 3.5 m plays its kind's attack; each blow lands at the clip's own `hit` events
  (Rake: two claws) if they are still within 4 m and not in a dodge's untouchable start. A player it kills is dead as
  any other is, with `death_records.killer_creature_key` naming it, and the death screen reads "Killed by Rooftop
  Predator".
- **Losing them, it goes home whole and forgets who hurt it** (World of Warcraft's evade), so a kill pays only those
  who hurt it since.
- **A shot passes through anyone the shooter may not hurt** (found by the playtest, below). The server asks the rules
  it judges hits by (`FSpaceMMOFight::MayHurt`, the part of `Judge` that refuses `not_allowed`); the shooter's own
  screen has no rules, so its drawn bolt passes only through the shooter's own faction, which is now replicated.
  The log names whom a shot went through.
- **Content:** `killXp` and `attack {clip, damage, everySeconds}` on each kind, validated; migration `CreatureFights`
  -- **re-seed to apply it**. Kill XP is not served to clients.

**Claude's picks, for Joe to tune:** Predator kill XP 110; Rake 50 a claw, two claws, every 1.4 s (71 a second, so 14 s
to kill a player standing still); everyone who hurt it is paid the whole kill XP, once each, in the weapon they last
hurt it with, shared 80/20 with its siblings as damage XP is; nothing for damage to a creature; corpse 60 s.

**Balance, for Joe:** one rifle against one Predator is a coin flip. In the playtest a player starting 19 m away had it
down to 240 of 900 when it killed them, and Predators live in pairs, which together kill a lone player in about 7 s.
Two players with rifles killed one in about 8 s, the one it clawed left on 400.

### Verified, and how, 13 December

- **Headless:** `SpaceMMO.Creature.WoundsKnowWhoHurtIt`, `HurtGoesForWhoeverDidIt`, `TurnsOnWhoeverHurtsItMost`,
  `AttacksInReach`, `ClipTimesAreTheAuthoredOnes` (read from `predator_animate.py`), `ShotShapeFitsThePredator` (the
  capsule against the imported skeleton's bones; it caught the first guess, which reached 0.6 m past the snout and
  0.6 m behind the rump), `SpaceMMO.Combat.MayHurtIsJudgesRule`; C# `CombatReportTests` (paid once each, sent twice
  pays once, unknown creature pays nothing and says so, killed by a creature). The report body and answer cross the
  wire as each side sends them (`FightReportBody.json`, `FightReportAnswer.json`, `WorldCreatures.json`).
- **Shown to fail:** reversing who it turns on, or attacking out of reach, fails three Creature tests; letting a shot
  stop at anyone of another side fails three Combat tests; dropping the once-each or the creature killer fails two C#.
- **Playtest `creature_fight`, six runs.** The first three found the scenario's faults (a long walk out returned after
  A was dead; the two stood 0.4 m apart; one loop fired for both at half rate). Runs 3 and 5 found the game's: a player
  behind the one being clawed put every shot into the other's back, each refused `not_allowed`, while the Predator
  killed them both. Run 6, after the fix: both fired, 22 of A's shots passed through B and none was spent on B, the
  Predator died, and the kill paid A and B 110 rifle XP each, read from the database.
- **Not seen in the game:** a shot that passed through an ally and then hit the creature (A's crosshair was on B, and
  the 22 went on past it). The code is the same path: with the ally left out, the creature is simply first on the line.

### The health bar, and "Always show enemy health bars", 14 December

**Approved by Joe on 13 December**, both from sketches. The person's bar, reused: over a creature while it hunts you
and for 5 s after you hit it, never over the dead (which now includes people: an empty bar no longer lingers over a
body). A creature's sits 0.45 m over the top of its hit shape, not its drawn box, which a long body across a curved
world makes far too tall. The setting, a checkbox under Invert look, puts one over every creature and every player
of the other faction within 60 m (`USpaceMMOCombatHud::ShowsBar`, `EnemyBarMetres`); off by default, saved on Apply.

- **Verified:** `SpaceMMO.Combat.BarsShowOverWhomTheyShould` (fails if the dead or the 60 m are dropped); playtest
  `creature_bar`: no bar over a roaming Predator at 37 m; the box ticked and Apply pressed on the real screen, the
  setting logged and saved, and a bar over the same Predator at 38 m; unticked, gone; a hunting Predator barred with
  it off. Pictures looked at.
- **The playtest restores `GameUserSettings.ini`**, which Joe's own game shares, and a client saves its settings
  as it quits: stop the clients before restoring it, or a running client's choice lands in Joe's file.

### Not yet

- It plays no Hurt clip when shot; its kin do not join in; it does not steer round anything.
- The shooter's own bolt still stops at a protected player or one at the anchorage whom the server lets the shot
  through; only faction is known on a client.
- Pieces 2 and 3.

## 219 — The Capital's other four creatures

**Pending, after 217 and 218.** Belongs to **M6**: Canal Strider, City Avian, Pollinator Drone, Verdant Soul.

## 220 — The four homeworlds, the Capital's way

**Pending, after the Capital.** Belongs to **M7**. Terra, Verdance, Ares and Grimhold each get a page in `docs/worlds`,
then ground, plants or none, water or none, and creatures of their own, each from Joe's board for it. The sky, the
scatter and the creatures are built by then; this is mostly art and content. To be split into a task a world.

## 221 — Move the engine and the project off the hard disk

**Done 12 December, all but deleting the `D:` copies. Joe chose `H:`.** Belongs to no milestone: it is the machine, not the game. 208 found
`D:` is a 7,200 rpm disk and the game's first-time stalls were the game thread waiting on it, and a one-line change
took a 13-minute build the day this was decided.

- **Measured 11 December:** the engine (`D:\Programming\UnrealEngineSource`) 320.5 GB in 477,671 files, of which
  plugins 153, binaries 49, source 40, build products 36, git 31; the project 34.5 GB, of which 23.6 GB is build
  products; Joe's art (`D:\Documents\SpaceMMOAssets`) 1.7 GB, left where it is. `H:` is an NVMe drive with 636 GB free
  once Joe had cleared it.
- **The local shader and asset cache moves with the engine.** A source engine keeps it in `Engine/DerivedDataCache`
  (`BaseEngine.ini`, `[DerivedDataBackendGraph] Local`), not under `%LOCALAPPDATA%`.
- **How:** `robocopy` each folder to the same path on `H:`, rename the `D:` original out of the way, and leave a
  directory junction at the old path. Every script, build command, `.uproject` association and git worktree keeps its
  `D:` path. A last `robocopy` pass with nothing running catches what changed during the long copy.
- **The project's swap needs every Claude session closed.** A process whose working directory is inside a folder
  stops Windows renaming it, and this session's is the project.
- **The `D:` copies are deleted only after a week of normal use**, and only on Joe's word.
- **Engine moved 11 December:** 477,795 files, 320.5 GB, none failed, in 2 h 58 min (32 MB/s, the hard disk's pace).
  The final `/MIR` pass found nothing changed. robocopy reports one directory skipped: the destination root, which
  the script makes first. `D:\Programming\UnrealEngineSource` is now a junction; the original is `...on-D-old`.
- **The first build after it recompiles the whole engine, once.** UBT resolves the junction and logs `H:` paths
  throughout, so it rebuilt itself ("UnrealBuildTool assembly is newer"), and UnrealHeaderTool's new timestamp
  outdated every module: 3,972 actions for a change of nothing. Expect the same, smaller, for the project's modules
  after its swap.
- **Project copied 11 December:** 28,594 files, 34.3 GB, none failed, 19 minutes. The engine's rebuild was stopped
  at step 320 of 3,972 so the project could be swapped without a build writing into it; one full build after both
  moves does the work of two, and what compiled is kept.
- **Project swapped 11 December by Joe**, with every session closed. His first run failed at the rename ("Access to
  the path is denied": the app was still closing); the copy runs first and the rename changes nothing when it fails,
  so the second run simply went through. Its `/MIR` pass then found nothing to copy.
- **The session now opens at `H:\Programming\SpaceMMO`**, and Claude's memory for the project is filed by that path:
  it started empty until copied across from the `D--` folder.
- **Measured after, 12 December:** the one-off full rebuild, 3,607 actions, 2 h 20 min. A build with nothing to do,
  75 s (a one-line change took 13 minutes on `D:`). The suite, 376 tests, 1 min 57 s, all passing. The playtester's
  `up`, 60 s. `playtest.py run sky` passes, and its log shows `Sky: raised` at frame 0, before any console command.
- **Server re-cooked from `H:`, 12 December.** `SpaceMMOServer` rebuilt the engine once (998 actions, 57 min) as the
  editor had. The first cook failed only because the test suite, run beside it, held port 8000 for a plugin's
  listener; run alone it succeeded. Started once on a spare port with no backend: game mode, listening, world up.
- **Left:** delete `D:\Programming\*.on-D-old` after a week, on Joe's word.

## 222 — A character creeps after its keys are released

**Open, found 12 December by the playtester** (task 216). After a walk, with no key held, the player's character keeps
moving at 0.3 to 3 cm/s, steadily, not slowing: 0.79 cm/s for 31 s, 620 m from anything, on the dedicated server; 0.88
standalone. A freshly spawned character moves 0.00. The state's `speed_mps` reads about 1e-7 meanwhile, while the HUD's
debug line shows 0.1 to 0.3 m/s -- the two disagree, which is itself worth explaining. It kept a following Predator
running on the spot until 216's settle learned to ignore it.

- **Not ruled out:** that it is the playtest driver's key injection rather than the game. The driver releases keys
  through Slate as a keyboard does, but nobody has measured it with a real keyboard. Joe can: walk, let go, run
  `SpaceMMO.Creature.Where` near a standing Predator twice a minute apart, or watch the HUD's speed.
- **Not started.** Nothing depends on it now.

## 223 — The playtest's click does not reach the death panel's Respawn button

**Cause found and fixed 14 December (task 218's settings row).** No harness click reached any button: the settings
screen's checkbox ticked, and its Apply never logged. `SButton::OnMouseButtonUp` counts a click only if the button is
*hovered* at the release, where a checkbox asks only whether the release is over it; and Slate synthesises a mouse
move from the real cursor every tick, which sits elsewhere on the desktop and un-hovers the button between the
driver's move and its press. The driver now moves over the point again in the same frame as the press and as the
release, without touching the real cursor. Apply then ran every time in `creature_bar`. **Not yet tried on Respawn
itself**; the scenarios still use `SpaceMMO.Respawn`.

The original note:

**Found 13 December, writing 205's fight playtest; not investigated.** The harness's `click("Respawn")` reported done,
B's client knew B was dead, and nothing reached the server: no "asks to respawn" line, which `ServerRespawn` now
logs on arrival. So the click did not reach `USpaceMMOCombatHud::HandleRespawnClicked`. The scenario respawns with
`SpaceMMO.Respawn` instead, which calls `RequestRespawn` as the button does, so the button itself is untested by the
harness. **Not ruled out:** whether other UMG buttons the harness clicks (the station tabs) work and this one differs
-- the death panel may be drawn without the cursor, or over a widget that takes the click. Joe's own clicks on it
work. **Not started.** Nothing depends on it.

## 224 — The Laser Rifle: a model, held and fired

**Asked by Joe on 14 December:** "a model and animations for the gun that the characters are using, as well as
improved animations for the shots", with Higgsfield where useful. Belongs to the **combat milestone**. **Measured the
same day:** there is no gun. Hands are empty, nothing changes pose on a shot, and the bolt starts from a point 75% of
the way up the body's centre line (`SpaceMMO::Shot::MuzzleHeightFraction`), not from anything held. Which weapon a
character holds is known only to its own client (`WeaponName`); others would need it replicated to draw one.

- **Its look is Terran**: the rifle is made from ferrite plate (`craft_laser_rifle`'s main input), and a crafted good
  takes its main input's world's style (task 187). One model for now; the other styles are later.
- **Concepts, 14 December:** four directions from `docs/wip/224-laser-rifle/generate.py` (Nano Banana Pro, 8 credits;
  262 left), job ids in its `log.jsonl`. Only A came back as the exact side profile asked for; B to D are
  three-quarter views, and C and D borrow a real rifle's lower receiver, C with a magazine well a laser that never
  reloads should not have.
- **Joe's pick, 14 December: A**, the converted dockyard cutter, and the plan below. *"the rifle should sit on the
  character's back and come to the hands on the first shot, then go back after about 20 seconds without firing"*.
- **The plan, as proposed:** clean views of the chosen rifle, then image-to-3D, then the Predator's route in
  Blender (a light mesh with the detail baked, a grip pivot, `Muzzle` and `LeftHand` sockets). Held on `hand_r`, the
  other hand placed on the fore-grip by IK, as UE5's own samples do. Clips on the shared mannequin skeleton: a low
  ready over the legs' own locomotion, raised to the shoulder to fire with an aim offset for looking up and down, and
  an additive recoil. The bolt to leave the muzzle (drawn only; the server's shot is unchanged), a flash there, and
  an impact on what it hits.
- **The model, 14 December.** `generate.py clean` removed the sling from A's side view (2 credits); `generate.py
  mesh` made it 3D with Tripo H3.1 (18 credits; 242 left), two million triangles and 4K maps. `tools/weapons/` takes
  it from there: `rifle_bake.py` decimates to 16,000 triangles and bakes colour, normal, ORM and a glow mask (the
  vents' warm red, 2.2% of the texture) at 2048; `rifle_export.py` puts the grip at the origin with the barrel along
  +X, 0.90 m long, and adds `Muzzle` and `LeftHand` sockets; `ue_import_rifle.py` makes `SM_LaserRifle` and
  `MI_LaserRifle` (a child of the creatures' material, glow orange) in `/Game/Weapons/LaserRifle`. Sources in
  `client/RawContent/Weapons/LaserRifle`. The bake's UV islands are many and small, which costs texture detail; a
  hand unwrap would be the fix if it shows.
- **Piece 1, held and fired, 14 December.** `SpaceMMOBuildRifle` (commandlet) copies Epic's own rifle clips from the
  third person template onto the bodies' skeleton with Unreal's Duplicate and Retarget (`/Game/Characters/Shared/Rifle`:
  the aiming idle, the recoil, the aim offset and its three poses), registers a `Rifle` slot, reparents `ABP_Human` to
  `USpaceMMOBodyAnimInstance`, and puts between the locomotion and the dodge slot: the aiming idle tilted by the aim
  offset, through the `Rifle` slot, blended over the legs above `spine_01` (mesh-space rotation) by `RifleAlpha`, then
  the left hand on the fore-grip by two-bone IK. `USpaceMMOHeldWeapon` draws it on every machine but the dedicated
  server, from the item key the server now replicates to everyone with the time of the last shot it took and that
  shot's pitch: on `spine_05` until a shot, on `hand_r` until 20 s after the last (`SpaceMMO::Rifle`), the body
  turned to the aim while it is up, Epic's recoil in the slot and the shroud's glow flaring on each shot. Once the
  rifle is all the way up, a bolt is drawn from its `Muzzle` socket; the server's shot is unchanged.
  **Measured, not assumed** (`SpaceMMO.Rifle.HeldOnEveryBody` runs each race's blueprint with the rifle in it):
  - The grip was first solved on the aiming idle alone and held the rifle **14 degrees to the left** in the game:
    the aim offset's centre pose holds the hand differently from the idle. Re-solved on the hand as drawn; now level
    and straight ahead on every body (1.000 along the facing, within 1.5 degrees).
  - The aim offset's pitch is not in degrees: an unnamed axis with its up pose at 0.9888 and down at -0.9799, which
    tilt this rifle 77.5 degrees up and 70.8 down. `AimOffsetInput` maps the view's pitch onto that; the commandlet
    fails if the poses move.
  - **The human body's arm is 51 cm**, the others' 67 and more. Its left hand is 1.6 cm short of the fore-grip even
    with the IK allowed 8% stretch, at the very start of the grip; the other races reach it exactly. Further back is
    the receiver, more stretch distorts the arm. To look at in the pictures.
  - Grip to muzzle is not the barrel: the grip hangs under it and the muzzle is 14.6 cm higher, which a first
    measurement read as the rifle 13 degrees nose-up.
  - Against the graph with no rifle chain in it, the same test fails on every body: barrel 88 degrees down, the left
    hand 70 cm off, no weight in the `Rifle` slot. (`IsSlotActive` passed there, as it only asks whether a montage
  names the slot; the test reads the slot node's own weight.)
- **Playtested 14 December** (`tools/playtest/scenarios/rifle.py`, human and orc, 15 checks, PASS): each screen
  draws both rifles from the item key; A's shot brings A's rifle up at once on A's screen and on B's; later bolts
  leave the muzzle on both, about 1 m from where the server's shot starts; still up at 15 s; on the back 20.5 s
  after the last shot on both screens. Both screens draw A's aim at the same angle (8.4 degrees on A's own view,
  8.6 from the server's shot). Side-on pictures: holstered upright on the back, shouldered and level when drawn, both
  hands on it. From behind and above, a shouldered rifle runs up the screen toward the horizon and reads as held
  upright; it is not. Three scenario faults were found on the way, none in the game: placing a rifle on its back as
  a pawn first appears also says "goes on the back", rejoining restarts each client's log, and one look turns at most
  about 6 degrees. **The model has a cord from the back of the rifle to the neck**, part of concept A as made, not
  the sling the clean view removed.
- **Known gap: sideways movement while drawn slides.** The legs still play the speed-only locomotion, which faces
  where it walks; with the body turned to the aim, a sidestep is a forward walk cycle moving sideways. **Piece 1b**:
  strafe legs from Epic's rifle Walk and Jog clips (eight directions each, also in the template), by direction
  against the aim.
- **Piece 1b, built 14 December: the legs step the way the body goes while the rifle is up.** Measured first, on
  the graph as it was: a planted foot slid backwards whatever the direction, 225-855 cm/s off the body's motion
  sideways and back, on every race (`SpaceMMO.Strafe.EachRaceStrafesOnItsFeet`, red).
  - *The clips.* `SpaceMMOBuildRifle` copies Epic's 16 rifle walks and jogs to `Shared/Rifle`. Measured on each body
    (`SpaceMMO.Strafe.Clips`): on the Humanoid man the walks carry him 283-287 cm/s and the jogs 566-588, each within
    5 degrees of the way it is named. The same joint turns on longer legs reach further, so each race has a
    `RifleStrideScale` in `DefaultGame.ini`, the mean over the 16 clips: Martian 1.34, elf 1.27, orc 1.16 (the orc's
    backward jog is 9% shorter than its forward one, the one spread worth knowing).
  - *Their steps are re-marked.* Epic's sync markers put the walks' at the plant and the jogs' a quarter-stride later,
    and four jogs had none. Each copy now has L and R where that foot lands: where the ball of the foot stops
    swinging along the clip's direction and starts going back with the ground, read relative to the root (the clips
    carry the root forward; read with it, every landing came out on the last frame). By height it could not be done:
    a backward step lands on the toe and the ball lifts again before the heel, one step read as two.
  - *The graph.* Between the locomotion and the rifle's upper-body blend, a two-way blend to the strafe by
    `StrafeAlpha` (the raise, times the feet on the ground over 0.12 s, times the ground speed from 20 to 100 cm/s).
    The strafe is a two-way blend of `BS_Rifle_Walk` and `BS_Rifle_Jog` by `StrafeGait`, each a direction-only blend
    space (-180 to 180, wrapping) played at speed over its clips' speed, in the sync group `RifleStrafe`. The speed is
    divided by the race's stride scale first, and the walk gives way to the jog between 380 and 440 cm/s of it.
    `USpaceMMOHeldWeapon` pushes the values from the pawn's published direction and ground speed, on every machine.
  - **Two layouts were tried and measured before this one.** (1) *One 2D blend space with the rifle idle at speed
    0*: blending the idle's wide stance with a walk turned the planted foot 10-45 degrees off its line at walking
    pace. Standing now takes the locomotion's idle legs instead, and below its own speed the walk plays slower.
    (2) *Walk and jog in one blend space by speed*: synced by steps, a mix takes the cadence of whichever weighs
    more, and between them the feet slid 21% slow to 10% fast, which is where the Martian and the elf run at full
    stick. Playing each gait at its own rate puts them on an exact, slower jog.
  - *Measured:* 208 cases (four races; six directions; four paces from the walk to the run, and two sprints; on the
    walker and on another player's copy handed its replicated state), every planted foot within 10.7% of the body's
    motion, speed and direction at once; the test allows 12%. The worst is the orc's backward jog.
  - *Sabotaged, each turned the tests red:* the Martian's stride scale set to 1 (both tests; its clips measure
    1.350); the direction fed to the blend spaces negated (137 failures, sideways and diagonal; forward and back
    pass, as a sign cannot show there). The commandlet run twice changes nothing the second time.
  - **Sprinting with the rifle up played the jog faster** (1.9 times on the Humanoid man), its feet planted. Joe
    chose on 15 December to lower the rifle instead, as most shooters do: task 230.
  - **Not done:** the rifle-down run beside it still skates (task 229); no turn-in-place, so a standing body turning
    to a new aim swivels on its feet; a jump with the rifle up plays the locomotion's jump under the rifle.
  - Playtest: `scenarios/rifle_strafe.py` (needs `up --players 2 --races X Y`): A sidesteps and backs away with the
    rifle up while B watches head-on.
- **Piece 2**: a draw from the back and a holster to it, authored in Blender. Epic's `MM_Rifle_Equip` raises the
  rifle from the chest, not the back, so it is not used; today the rifle moves between back and hands in one frame.
  **Blocked out, 16 December, awaiting Joe's word on the draw** (`tools/weapons/rifle_draw.py`, scene
  `D:/Documents/SpaceMMOAssets/Blender/Characters/RifleDraw.blend`):
  - *The poses are the game's*: `SpaceMMOAuthoring.SpaceMMODumpRiflePoses` stands a body in a test world under its
    own animation blueprint and writes every bone's component-space transform, rifle on the back and rifle up, with
    the placements, to `client/Saved/RiflePoses/Race<n>.json`. Put on the Humanoid in Blender they read back to 0.000
    cm on all 71 bones; the rifle placed from them has its grip 2.1 cm from the right palm and its LeftHand socket
    5.8 cm from the IK'd left palm. Unreal component space to Blender is (x, -y, z) / 100, a reflection.
  - **Ruled out: drawing the carry the game has now with the firing grip.** That carry hangs the pistol grip low at
    the right hip pointing up the back, so the hand holding it as `InHand` does needs the forearm coming from below
    the grip: swinging the elbow round its whole circle at the grab leaves the wrist bent 116 degrees at best (the
    game's own aim pose bends it 36). Taking it in a natural grip instead and turning it into the firing grip during
    the swing needs the rifle to turn 96 degrees or more in the palm, searched over forearm roll, wrist bend up to
    50 degrees and every elbow. Solving the arms from a blend of key poses also let the rifle cut 13 cm through the
    back between keys, which is why the blockout drives the arms from the rifle's own path every frame.
  - *The skeleton has no weapon bone* (no `ik_hand_gun`; the Free Animation Library mannequin's 72 bones), so the
    standard of animating a weapon bone and attaching the rifle to it is not available without re-importing all four
    bodies.
  - **Ruled out: the grip-up carry** (pistol grip by the right shoulder blade, barrel down to the left hip), which
    shooters commonly use and which let the hand close on the firing grip with a 9-degree wrist. Joe, on the blocked
    draw: "the character's arm looking super contorted when trying to grab it". Measured after: at the grab the elbow
    stood 19 cm above the shoulder and 17 cm behind it, the hand behind the neck. A wrist angle alone does not say an
    arm is natural; `arm_strain` now also scores the elbow's rise and how far back it goes, and the hand reaching
    inward past the shoulder. Searching grip-up carries against that found none under a 49-degree wrist that still
    lay on the back; the ones that scored well stood 47 cm off it.
  - **A hand-off on the carry the game has** (`block_draw_handoff`), as people draw a slung rifle: the right hand
    reaches back to the hip and takes the pistol grip turned round, pulls the rifle down the right side muzzle up,
    brings it to port arms, the left hand takes the fore-grip, the right lets go and closes again in the firing grip,
    and the rifle is pushed out and mounted. The rifle changes hands three times -- back to `hand_r`, to `hand_l`, to
    `hand_r` -- each keeping its world transform so no body pops, then easing onto `InHand`. Joe, on the first one:
    "look at how bent and warped the elbow is -- looks like it's bending almost backward". It was:
    - **The arm solver had no elbow hinge.** It turned each bone by the smallest rotation that pointed it, so the elbow
      landed in the right place but folded any way: 139 degrees off its hinge, bent 85 degrees backward past straight.
      `reach` now bends the elbow only about its hinge (the forearm's local Z; the game's idle and aim poses bend
      about it alone, to 0.1 degrees) and only from straight to 170, rolls the upper arm to put the hinge across the
      arm's plane, keeps a near-straight arm from flipping over, and puts half the forearm's roll in
      `lowerarm_twist_01`. Checked: the game's idle and aim poses come back unchanged (the left aim arm to 1.6 cm, it
      being 1.6 degrees off its own hinge), and 300 random targets never leave the hinge.
    - *This skeleton's bone Y axis does not run along the limb* (imported as Unreal has it, a child sits along its
      parent's X), so limb lines are taken from where the child is, and rolls are about X.
    - *Strain now scores the two rolls*: the forearm's twist and the upper arm's roll, each against a band round what
      the game's poses use. The upper arm's is tight (-15 to +65 degrees from rest): the only upper-arm twist bone is
      half way down, so the shoulder's skin takes the whole roll, and 70 degrees past the idle's creased it deeply.
    - With all that, every arm in every frame is one an arm can make, but frames 12-18 still do not look natural: the
      rifle held upright like a torch before the face, the left hand on the barrel at the chin. Poses found by scoring
      measurements come out valid and stiff; the industry's way is an animator keying from reference footage or a
      captured motion. Joe chose a captured motion.
  - **The capture: Mixamo "Grab And Put Back Rifle"** (226 frames at 30 fps, draw and holster; kept in
    `D:/Documents/SpaceMMOAssets/Reference`, outside the repository). `sample_mocap` and `retarget` put it on this
    skeleton: each bone takes the turn its Mixamo bone made since frame 1 on top of the game's idle (the actor stands
    arms down there too), the actor's hip turn taken out (they step 33 degrees into a bladed stance), each arm put
    back through the hinged `reach`. Checked: limbs within 9 degrees of the actor's, no elbow off its hinge, frame 1
    is the idle. The body's motion reads well: reach over the right shoulder to the back of the head, lift, swing
    forward, the left hand meeting it low in front at 2.4 s -- slow for a game's draw, which is 0.7-1.2 s.
  - **Ruled out: riding the rifle on the actor's hand.** The actor held no rifle. No single hold of it in the right
    hand -- 3,600 tried, by the pistol grip or the barrel at any turn -- both lies along the back at the grab and
    arrives at the catch pointing ahead by the left hand: the best points 76 degrees off ahead, 23 cm from the left
    hand. Locked to the hand, the rifle lay flat over the head like a barbell; keyed instead and the hand turned to
    it, the tip over the shoulder needed the arm straight overhead and cut the right shoulder.
  - *What the reach fits*: the actor's fist closes at the back of the head, 15 cm short of where the game's rifle
    hangs; the game's carry (grip at the right hip, muzzle behind the head) puts the barrel there, and a carry
    mirrored to the muzzle behind the right shoulder fits the reach better (18 degrees of wrist against 43) and
    clears the back by 2.2 cm (`mirrored_carry(25, -0.08, roll=30, back=0.02)`). Not adopted: it moves the carry
    Joe approved in task 225.
  - Also fixed on the way: quaternion angles over 180 degrees were read as large turns (`_degrees`, `_turn`), in
    `reach`'s choice of roll among others; the solver's checks came back unchanged.
  - **Joe's choice: the actor's reach, then a quick pull keyed by hand, on the carry the game has**
    (`build_quick_draw`, 1.03 s). Frames 13-31 of the capture, the right hand eased onto the barrel 10 cm past the
    fore-grip where the game's rifle hangs (`barrel_grip(0.10, 75)`: 15 cm and 43 degrees off the actor's hand at the
    grab); then 13 keyed frames (`QUICK_PULL`, as called there): drawn up out of the carry, tipped forward over the
    right shoulder, level in front where the left hand takes the fore-grip, and into the game's aim, the body easing
    from the actor's pose into the aim with it and both arms into the aim's own over the last three frames. Each hand
    rolls round what it holds (the fist round the barrel, the left hand round the fore-grip) and its elbow goes round
    its circle to whichever strains the arm least, kept near the last frame's (`_easiest_roll`). Measured: wrists
    within 86 degrees right and 42 left, no elbow off its hinge; the rifle cuts the right shoulder up to 8 cm at
    frames 39-43 as the right hand slides back to the grip (the game's own aim pose cuts it 3.6).
    - *Ruled out on the way*: a left hand catching the rifle up over the right shoulder (its wrist 170 degrees: the
      catch moved to level in front); elbows blended from the actor's toward the aim's (wrist folded back on the
      forearm: the elbow is searched instead); the upper-arm roll band scoring a raised arm (the actor's overhead
      reach reads -146 against a band read off arms down and level, and scored against it the elbow jumped 150
      degrees in a frame: dropped for the right arm through the pull).
  - Joe, on the GIF: "looks natural enough for now, although ... his shoulder doesn't pivot naturally -- instead of
    the whole shoulder moving, it looks like it twists it up to a fine point". Measured: overhead, the upper arm was
    turned 163-180 degrees against the collarbone, which had lifted only 15 with the arm raised 150. The skin at the
    shoulder joint is weighted about half to `clavicle` and half to `upperarm_twist_01`, barely to `upperarm`, and
    the draw left the twist bone at rest relative to the upper arm, so the joint took the arm's whole roll.
    - *First attempt, wrong*: the twist bone set against the roll at -0.80, the game idle's share, judged on one
      front render of the shoulder. Joe: "the arm is still twisted unnaturally during the sequence, it gets pinched up
      in a small area". `skin_rings` (each ring of skin along the arm, its distance from the bone line against rest,
      read off the skinned mesh every frame) showed why: the twist bone sits half way down the upper arm, so the
      roll it took back was wrung into the middle of the arm instead -- shoulder 0.61 -> 0.76 of its thickness, mid
      upper arm 0.96 -> 0.41, frames 23-36. One twist bone cannot spread 150-170 degrees of roll without wringing
      somewhere; the roll itself had to come down.
    - *Ruled out*: the elbow's position (swept round its circle, the roll stays -157 to -171); the twist bone's share
      alone (best, 0.5, leaves 0.72); turning the collarbone back about its own length past 45 degrees (60 and 75
      measure thicker but pull the skin between chest and arm into a fin).
    - **Fixed, in `quick_draw`**: `roll_collarbone` turns the collarbone back about its own length as the arm goes
      overhead, none below 90 degrees of raise and 45 from 150 up, as it does in a person (roll at the grab -168 ->
      -114, wrist 27 -> 10 degrees); `untwist_shoulder` at 0.5; `shrug` lifts the collarbone a third of the raise past
      30 degrees. All three eased out over the last three frames (the game's aim raises the left arm past 90 to the
      fore-grip, and without the ease the last frame was 56 degrees off the aim).
    - Checked: every ring of both arms but the bent elbow keeps 0.78 of its thickness or more in every frame (was
      0.41); the end is the aim exactly; hands within 0.1 cm of where they were; wrists within 86 right and 38 left;
      before-and-after renders at 0.33-0.73 s. The rifle now cuts the right shoulder up to 9.2 cm while the hand
      slides to the grip (was 8). `roll_collarbone`'s direction for the left side is mirrored by reasoning, not
      measured: no left arm here goes past 90 degrees.
  - **The draw accepted by Joe** (16 December, after the shoulder fix: "That's much better, I like it").
  - **The holster, blocked out** (`quick_holster`, 1.33 s): the draw's keyed pull played backward (the right hand
    sliding up from the pistol grip to the barrel, the left letting go, the rifle back over the right shoulder and down
    into the carry, 0.43 s), then the capture's own put-back from frame 175 (the actor's hand behind the head) to 202
    (arm down): the hand eased off the barrel over 5 frames, the body into the game's idle exactly over the last 4,
    the shoulder passes as in the draw. Frame 175 chosen as the put-back frame nearest the draw's grab (23 cm, 47
    degrees). Checked: ends on the idle exactly; rings of both arms at 0.78 or more; wrists within the draw's (86, 38);
    the hand's path smooth across both joins. The capture brings the hand down forward, palm open at head height,
    which may read as a wave. **Accepted by Joe** (16 December: "Looks good!").
  - **The weapon bone: the standard.** Confirmed by Joe on 17 December ("Yes to both", asked plainly after his
    "Looks good!" of the 16th had answered a message asking two things).
    From the grab to the end the rifle is fixed to neither hand -- each hand rolls round what it holds, and the right
    slides along it -- so it is animated on `ik_hand_gun`, as Epic's clips do, and the rifle hangs on that bone for
    the clip. The shared skeleton asset (`FreeAnimationLibrary/.../SK_Mannequin`) always carried `ik_hand_gun` and
    `ik_hand_root`, but none of the four bodies' meshes did (71 bones, none `ik_*`), and a mesh cannot attach to a
    bone it lacks. `rig_character.py`'s export now sets Auto-Rig Pro's `arp_ue_ik`, adding the seven unskinned
    `ik_*` bones under the root.
    - Checked on all four re-exports against the committed FBXs: the same 71 bones in the same places and parents,
      vertices within 0.0004 mm, identical weights, the jump clip within 0.0003 degrees; `verify_export.py` OK on
      each (78 bones, all in SK_Mannequin; heights 1.80/2.15/2.15/2.35 m).
    - **Found on the way, fixed (a sibling of every future export)**: `export()` baked any control the action does not
      key in whatever pose was last left on it. The jump keys no fingers, and the Martian, elf and orc men's
      `.blend`s still held the sprint's loose hand, so a re-export came out with every finger curled 35-105 degrees
      and the legs 2-13 degrees off the jump that was imported. Shown by exporting with and without the IK bones
      (identical to each other, both off the committed file) and then with every control reset first (identical to
      the committed file). `export()` now resets every control before baking.
    - **Re-imported** (`ue_import_character.py`): heights, LODs, materials and skeleton all as before. Its clip check
      then failed every body clip at 5.7-78 cm, in each case on an `ik_*` bone: clips imported before the bodies had
      those bones have no track for them, and an untracked bone takes the body's rest pose retargeted and the
      skeleton's not. The check now compares only the bones a clip animates, and names the rest. It also failed on
      `anim_HumanoidMale_Dodge_Back` (195), never added to `AUTHORED_ON` -- added.
  - **Clips imported** (16 December): `rifle_draw.py`'s `with_gun` keys `ik_hand_gun` every frame so the rifle, hung on
    it as the game hangs it in `hand_r` (`rifle_in_hand`), is where the draw puts it -- on the back before the grab,
    in the hands after. At the end of the draw and the start of the holster the bone is on `hand_r` within 0.004 mm,
    so handing the rifle back to the hand cannot jump. `export_clip` writes the armature alone as `root`, every bone,
    every frame (`RawContent/Characters/HumanoidMale/HumanoidMale_RifleDraw.fbx`, `_RifleHolster.fbx`); read back
    in Blender, every bone every frame within 0.002 mm. `SpaceMMOImportClips` brings them in as
    `anim_HumanoidMale_RifleDraw` and `_RifleHolster` (74 tracks, 0 problems). **Measured in Unreal**, evaluated on
    `SK_HumanoidMale` with retargeting, every bone every frame against Blender: within 0.008 mm; the rifle hung on the
    evaluated `ik_hand_gun`: 0 cm, 0 degrees -- so the skeleton's translation retargeting does not touch the bone's
    track on the body it was made on (other races unmeasured). Holster start and end, and draw end, meet the game's
    aim and idle within 0.007 mm.
  - **Found by that measurement: the draw started mid-motion.** Its first frame was 23.5 cm off the game's idle at
    the right fingertips (the hand 13 cm, moving 5 cm a frame): the capture's reach begins about frame 5, and the
    clip began at 13. The GIF Joe approved held that first frame for a second, which hid it; in game it would pop.
    Started at frame 6 instead (`quick_draw(R, start=6)`): 0.65 cm off the idle, the hand gathering speed from 0.3 cm
    a frame; from the grab on unchanged, every check as before. The draw is 1.27 s, not 1.03. **Adopted by Joe, 17
    December** ("Yes to both"), exported and re-imported: `anim_HumanoidMale_RifleDraw` has 39 keys, 1.267 s, 74
    tracks, 0 problems. Measured in Unreal as before: every bone every frame within 0.003 mm of Blender; the first
    frame 0.65 cm off the idle (the right index fingertip), the last on the aim within 0.003 mm.
  - Not yet: the swap notifies and their timing, playing the clips in the game (an upper-body slot, and whether it
    overrides the legs), and every race but the Humanoid man's.
- **Piece 3**: the shot itself: a flash and a light at the muzzle, a white-hot core in the orange bolt, sparks and a
  flash where it lands, a scorch on the ground fading over a few seconds. Niagara is the standard; the bolt today is
  two meshes and a glow material.
  **Concepts, 14 December** (`generate.py effects`, Nano Banana Pro over the playtest's own side-on capture, 4
  credits; 238 left; jobs `0dc2ae26-a0e4-4f7e-b9ff-25deeca50a5c` firing, `839307ea-c5ad-4d4e-8642-621185343e2f`
  impact): a short star flash at the muzzle lighting the hands and sand, the shroud's holes glowing, a white-cored
  bolt; where it lands, a plate-sized flash, sparks, a dust puff and a scorch glowing as it cools. Generated concepts,
  not engine captures. **Measured for the contract:** the server sends a bolt's ends and only whether it hit somebody;
  a shot that stopped on the ground or on cover and one that ran out of range in the air look the same to the client
  (`TraceShot` knows: its end is `Clear` short of the range). A scorch needs that told, which changes the bolt's
  multicast and so the server.
  **Built, 14 December, as Joe approved it with the impact toned down** ("Yes, go with the toned-down impact"):
  - *What a shot stopped on* is `ESpaceMMOBoltEnd` (Air, Ground, Cover, Somebody), decided by
    `ClearDistanceMetres`, which also gives the surface's normal: a trace hit's for cover, the terrain's for the
    ground. `MulticastBolt` carries both in place of its old "hit somebody" bool. **The ground's crossing is now
    halved down to under a centimetre**: the two-metre walk alone ended a steep shot up to 1.4 m inside the ground
    (measured, 143 cm, by putting the walk back), where neither a scorch's 8 cm box nor the sparks would show.
  - *The bolt* (`ASpaceMMOBoltActor`): a 1.5 cm white-hot core inside the 4 cm streak; on anything but air a 30 cm
    flash going white to orange over 0.12 s; on a surface `NS_BoltSparks`; on the ground also `NS_BoltDust` and a
    40 cm decal, `M_BoltScorch`, glowing for 1 s, whole until 3 s and faded by 5. A world keeps at most 16 scorches,
    the oldest giving way; one shooter makes about ten (two a second, five seconds each). The actor lives until the
    last of its landing is gone.
  - *The assets* are made by `SpaceMMOBuildShotEffects` from Niagara's lightweight (stateless) burst template, its
    modules set by property name and read back from a fresh process: sparks 12-18, 0.3-0.6 s, white-hot to orange to
    dark, thrown in a 60-degree cone round the normal and falling along `User.Gravity`, which the bolt sets to the
    planet's down there (no world axis is down here). Dust 4-6 soft puffs, 0.8-1.1 s, in its own translucent
    `M_BoltDust`: Niagara's sprite material is additive, and pale dust in it would glow on pale sand. Stateless
    sparks do not collide; they arc and fade rather than bounce.
  - *The muzzle* (`USpaceMMOHeldWeapon`): a white core and a four-pointed orange star with a forward spike, turned a
    random way each shot, for 0.06 s; an orange point light, 4 cd, out over 0.1 s, sized against the 25 lux sun.
    Only a shot from a rifle already up flashes, as only those bolts leave the muzzle; the first shot from the back
    does not. Heat builds with steady fire: 0.3 a shot, cooling over 2.5 s, full in about three seconds of firing
    (0.2 took six: `SpaceMMO.ShotEffects.Heat` caught the comment claiming three).
  - `SpaceMMO.ShotEffects.Speed` slows the effects, visual only, for pictures; it logs each change.
  - Tests: `SpaceMMO.ShotEffects.*` (heat, the assets as saved, what a shot stops on against the test world's
    planet and a block, each landing's parts and lifetimes and the cap) and the muzzle checks in
    `SpaceMMO.Rifle.HeldOnEveryBody`. The stopped-on test was turned red by putting the two-metre walk back and
    reporting the ground as cover. Playtest: `scenarios/shots.py`, passing, with pictures in
    `docs/wip/224-laser-rifle/effects/in-game.png` (not committed).
  - **The playtest found two faults no test had.** (1) *The rifle's sockets were scaled 100 times*: the FBX import
    converts the empties' metres to centimetres by scale, and the flash hanging from `Muzzle` was a white ball 7.5 m
    across. Measured in `HeldOnEveryBody` (the core's drawn size and distance from the muzzle, 754 cm and 83 cm,
    now 7.5 cm and 0.8 cm); `EveryWeaponHasAModel` asserts each socket carries no scale and went red on the asset as
    it was; `ue_import_rifle.py` unscales them and checks it, and the saved asset was fixed in place. (2) *The
    slow-down did not reach Niagara*, which keeps its own clock: slowed pictures showed no sparks or dust because
    they were over, at full speed. Each burst now takes the speed as its time dilation; `BoltLandings` checks it and
    went red without it (1.000, not 0.050).
  - **How it looks in the game** (third person, 5-8 m): the flash and scorch read; the sparks are a few pale
    streaks, washed toward white by the additive sprite on pale sand; the dust barely shows. Toned down as chosen;
    the sparks' colour and count are the knobs if they should read more.
  - **Not done:** first person draws no muzzle flash (the rifle is hidden there, and its flash with it); a bolt's
    sparks and dust stay where they were spawned if the render origin moves in their second of life.

## 225 — The rifle on each body: off the orc's back, the human's hand on the grip

**Asked by Joe on 14 December**, after seeing 224's first piece: *"Looks like it's inside the Orc's back when stowed,
and the human hand isn't fully on the gun when equipped"*. A clean-up of how the rifle sits, not new behaviour.
**Blocked on nothing**; 224's pieces 1b (strafe legs) and 2 (draw and holster clips) touch the same graph, so do this
first or alongside 2, which will move both placements anyway.

- **The orc's back.** One placement, `SpaceMMO::Rifle::OnBack()`, hangs the rifle from `spine_05` on every body. It
  was worked out on the mannequin's unarmed idle, and the offsets scale with each body's height, so every race
  measured the same "grip 13.6 cm behind the chest" in `SpaceMMO.Rifle.HeldOnEveryBody`. That number is from the
  bone, not the skin: the orc's mesh is far thicker through the back than the mannequin's proportions scaled up, so
  the rifle sits inside it. **Not measured yet: how deep.** The test checks the rifle is behind the chest bone, which
  the orc passes while clipping; it needs to measure against the body's surface (its skinned vertices, or its physics
  asset's back capsules) before any number is tuned. Likely fix: a back offset per race in `RaceBodies`, set from
  that measurement.
- **The human's left hand.** Measured in 224: the human body's arm is 51 cm against 67 cm and more on the others,
  and with the IK allowed 8% stretch its wrist stops 1.6 cm short of the target; the others reach it exactly. Joe
  sees more than that: **the visible gap is the palm, not the wrist bone**, and the test only measures the bone.
  Also not addressed in 224: the left hand keeps the clip's open pose, fingers not wrapped round a fore-grip that is
  thicker than the one Epic's clips were made for. Options, to be measured rather than chosen blind: bring the rifle
  back toward the body for short arms (a per-race in-hand offset), a left-hand target per race, and a finger curl on
  the left hand while the rifle is up. More stretch was ruled out in 224 (it distorts the arm), and so was sliding the
  hand further back (it lands on the receiver).
- **Done looks like:** pictures of each race, side-on and from behind, holstered and drawn, with the rifle clear of
  every back and both hands closed on it; and the test measuring the rifle against the back's surface and the palm
  against the fore-grip, failing on today's placement first.

**Done 14 December.** Both measured against the skin, as drawn, by `SpaceMMO.Rifle.FitsEveryBody`: the body skinned
by hand from its imported model and the pose the blueprint left, the rifle read from its render data. Both fixes are
per-race values in `RaceBodies` (`DefaultGame.ini`), solved by that measurement rather than tuned by eye.

- **The backs.** Before: the orc's rifle had 14,673 of its 21,207 points inside the body, 16 cm deep; the elf's 2 cm;
  human and Martian 0.1 cm. `RifleOnBackOffset` (in `spine_05`'s space) is the least move straight out of the back
  that leaves the rifle 0.5 cm clear: 1 cm for human and Martian, 3.5 for the elf, 18.5 for the orc. Now nothing is
  inside on any body and the nearest point is 0.7-1.0 cm off the skin; the test asserts none inside and the nearest
  within 2 cm, so a rifle floating off the back fails too.
- **The left hand.** The visible gap was not reach. With the IK keeping the clip's turn of the left hand relative to
  the right, the clip left each body's hand at its **own angle** to the rifle (relative pitch -52 degrees on the
  human, -35 on the Martian and elf, the orc's yaw 40 degrees round), though each body's hand bones sit the same way
  in its skin (fingers along +X, index toward -Z). So the graph changed: the IK now takes the right hand's turn
  (`bTakeRotationFromEffectorSpace`), its target is a pin read from the instance (`LeftHandAt`), and a `ModifyBone`
  after it turns `hand_l` in its own space by `LeftHandTurn` -- the hand locked to the rifle, as shooters do it.
  `SpaceMMOBuildRifle` fits this into a graph built before, and its chain check expects the new node. Each body's
  `RifleLeftHandAt` and `RifleLeftHandTurn` are solved: the hand moved rigidly to put the palm and every finger
  0.3 cm from the rifle, nothing sunk in more than 1 cm, the palm's middle on the fore-grip (32.3-53.2 cm along the
  rifle, `rifle_export.py`), and within the arm's rest length at 7% stretch. Human before: palm 2.6 cm off and every
  finger 3 cm or more; now every left-hand part of every body is between -0.4 and +0.3 cm, the palm's middle 33-36 cm
  along. The human's wrist needs 5.8% stretch (56.6 cm on a 53.5 cm arm, the IK allows 8).
- **A measurement that answered anyway, caught.** The first solve's distance came from the nearest triangle's side,
  searched to 6 cm: a point deeper inside than that read as 6 cm *outside*, so the solve buried the human's fingers in
  the receiver and called it a fit. The grip check now uses a grid whose inside comes from a flood fill from the
  outside (`FRifleField`); the right hand's numbers, for reference only, still use the nearest triangle and read
  1.6-3.7 cm "into" a grip that looks right in the pictures.
- **Verified failing first.** The human's old target and clip turn put back: palm 2.6 cm and four fingers over 3 cm,
  red. The orc's first solved wrist, before the fore-grip bound: its palm's middle 31.1 cm along, over the receiver,
  red. The orc's offset zeroed: 14,673 points inside, red.
- **The solves are kept** in the test, run with `SPACEMMO_SOLVE_RIFLE_FIT=1`: they print each body's values to paste
  into `RaceBodies`. A new body runs it once.
- **Pictures:** playtest `scenarios/rifle_fit.py` (two players, run with each race as A for the clean side view);
  `docs/wip/224-laser-rifle/fit-225-sheet.png` and `fit-225-hands.png`, not in git.
- **Still to look at**: the orc's left thumb comes up over the top of the barrel (a thumb-over grip) rather than
  round it; no finger curl was needed for the measure, the clip's own fingers reach the rifle once the hand is turned
  right. Side views at 2 m are low resolution; Joe's own eye at a closer camera is the check. The removed check in
  `HeldOnEveryBody` (wrist bone within 15 cm of the `LeftHand` socket) depended on hand size -- the orc's wrist is
  20 cm from it with the palm on the grip -- and is now FitsEveryBody's, against the skin.

## 226 — A crafted item goes to hand, not into its slot

**Done 14 December.** Joe: "I just crafted the Laser Rifle and it auto equipped ... can we change that so it goes into
my user's held inventory, and hangar inventory if there is no room in held?" Auto-equip was Joe's 16 October decision,
so the opening's mining laser worked without a trip to the equipment screen; it is gone. `ClaimJobAsync` now puts each
made item (the non-stackable ones: tools, weapons) into the pockets when the character is docked at the job's station
and `RoomForAsync` finds room, otherwise the hangar. Docked there only, as `StartJobAsync` reaches into the pockets only
then: a claim from across the system must not put things in somebody's hands. Stackable outputs (refined materials)
still go to the hangar, as before; Joe's words were about the rifle, and nothing yet asks otherwise.
`EquipmentService.EquipIfSlotEmptyAsync` had no other caller and was removed.

- Tests: `ClaimingATool_DockedWithRoom_PutsItInThePockets_NotOn`, `..._WithNoRoomInThePockets_PutsItInTheHangar`,
  `..._NotDockedThere_PutsItInTheHangar`. Delivering always to the hangar turns the first red; always to the pockets,
  the second.
- **Consequence for the opening, not changed:** after "First Tools" the laser is in the pockets, not on, and "Into
  the Rock" says only "Mine 20 ore". A new player's first swing is refused with "You need a Crude Mining Laser
  equipped". The step's text (or a hint) is interface wording, so it waits for Joe's word.
- **The opening quest, reworded (Joe, 14 December).** With the laser in the pockets, "Into the Rock" read as if it
  would work at once, and gathering needs the tool equipped (task 193). Its step now reads "Equip your new laser from
  your inventory (I), then mine 20 ore from your home world. It cuts where bare hands cannot." -- the wording Joe
  approved -- in `data/quests/main-story.json` and the client's offline preview journal. Needs a re-seed to reach a
  database.

## 227 — A weapon equipped in a standalone game was not drawn until the next undock

**Done 14 December.** Joe's crafted rifle went into Weapon 1 while docked and did not appear on his back until he
undocked. Read from his log: "Equipment: equip 12 into Weapon 1" at 21:28:12, and no "Held weapon ... carries" until
the undock at 21:28:20. He plays a standalone game (`-game`), which is its own server, and the watch in
`USpaceMMOCombatComponent::TickComponent` that asks the server to re-read the loadout after an equip ran only on pawns
*without* authority -- clients of a dedicated server. Here it never ran; the undock re-possessed the pawn, and
possession re-reads the loadout. The watch now runs on any locally controlled pawn; on the authority,
`ServerRefreshLoadout` is a direct call. No other guard of the same shape (grep `IsLocallyControlled() && !HasAuthority`).

- Playtest `scenarios/standalone_equip.py` (needs `up --players 1` and `solo 60.0 0 20.3`): the rifle dragged into
  Weapon 1 by the equipment screen, as a player does. Before: equipped, nothing drawn, "holding nothing that fires".
  After: drawn 0.1 s after the equip.
- **Not covered by an automated test**: test worlds have no game instance, so no backend client and no inventory to
  watch.

## 228 — Third-person shots land off the crosshair

**Done 14 December.** Joe: "the shots while in 3rd person don't match up with the crosshair, they drift off from where
I'm pointing". `AimPoint` found what was under the crosshair by a collision trace, people and creatures -- not the
ground, which is the planet's height field and has no collision. With the crosshair on the sand, the aim point was
160 m down the crosshair's ray, under the ground, and a bolt from the chest toward it met the sand somewhere else.
It now finds the ground and cover by `ClearDistanceMetres`, the shot's own test.

- Measured, not reasoned: each own shot logs "Aim: the crosshair is on ... m from the camera; the bolt ended ... m
  from there, ... degrees off the crosshair" (`LogCrosshairMiss`). Playtest `scenarios/aim.py`, aiming level and then
  down in six steps: before, 0.7-3.2 m and 2.4-6.2 degrees off, worst when steepest; after, at most 0.01 m and 0.02
  degrees.
- **Not covered by an automated test**: `AimPoint` needs a player controller's view, which test worlds lack. The
  playtest is the check; it was red before the fix.
- People and creatures under the crosshair were already found and are unchanged. Left alone: a shot at something
  nearer the muzzle than the camera's crosshair point (cover beside the shooter) still stops on that cover, as it should.

## 229 — The run skates: the library's walk and jog play at three times their stride

**Recorded 14 December, found by 224's piece 1b.** Task 176 noted it in passing ("the library's jog and walk slide
... Every race's run skates today") and gave it no number; this is that. Measured off each body with the rifle down,
each clip on a sequence player while piece 1b was being built: the library's `anim_Jog_Loop_Fwd` carries the
Humanoid man 204 cm/s and `anim_Walk_Fwd_Loop_L` 103 cm/s; the Martian 260 and 150, the elf 247 and 143, the orc 239
and 121. `ABP_Human`'s speed blend space places them at 6 m/s and 2 m/s, so a running character's planted foot slides
at a third of its speed, on every race (in the game, 197 cm/s under a 600 cm/s run). The sprint (176) and the
rifle's strafe (224 piece 1b) do not skate; the run beside them does, and with the rifle up the contrast is in every
fight.

- **Ruled out:** the measurement. The same helper holds each race's sprint within 5% of its speed
  (`EachRaceSprintsOnItsOwnFeet`), and the strafe's within 12%.
- **Candidates, not decided:** Epic's unarmed walk and jog from the same template (`Mannequins/Anims/Unarmed`, with
  `BS_Idle_Walk_Run`), placed at their measured speeds and played at speed over speed as the strafe's gaits are; or
  the library clips played at that rate. Either changes how every race runs and wants Joe's eye.
- Blocked on nothing.

## 230 — Z draws and stows the weapon; a sprint lowers the rifle

**Asked by Joe on 15 December**, choosing for 224 piece 1b's open question: "lower the rifle when sprinting. Can we
also set the hotkey of 'z' for stowing/unstowing the equipped weapon?"

- **Z** (`DrawWeapon` in `DefaultInput.ini`; `SpaceMMO.DrawWeapon` in the console) stows Weapon 1 if it is up and
  draws it if not. Drawn with Z it stays up until Z again; a shot still brings it up for 20 s, as Joe set it on 14
  December, and Z stows a rifle a shot drew. Dying clears the choice. The rule is `SpaceMMO::Rifle::IsUp`: drawn by
  choice, or a shot since the last choice less than 20 s ago.
  - *Who knows:* the choice is the server's, replicated on the combat component (`bDrawnByChoice`, its server time,
    and a serial) so every player sees it. The owner shows its own at once and takes the server's once the server
    echoes its serial (`USpaceMMOHeldWeapon::ChooseDrawn`).
  - *A sibling fixed with it:* each machine also remembers the shots it saw, to be up before the server's time
    arrives, and that memory was OR-ed with the server's state. Put back, a stow a second after a shot left the rifle
    up on the shooter's and everyone else's screen for the rest of the 20 s (`DrawnByChoice` went red). The latest
    shot of the two now goes through the one rule.
- **Sprinting lowers the rifle.** Above 1.08 times the walk speed the rifle stays in the hands with the aim offset
  pitched 50 degrees down, over 0.2 s; the body turns to where it runs, and the legs are the locomotion's sprint, not
  the strafe's. Read from the ground speed, which every machine has, so another player's copy lowers with them; the
  sprint's acceleration crosses the line in a twentieth of a second. A shot from a lowered rifle neither flashes nor
  leaves the muzzle (it starts where the server's does, as a shot from the back does).
  - *Firing mid-sprint ends the sprint* (`EndSprintForShot`): held Shift does not restart it; pressing it again does,
    as after stamina runs out. The shot itself fires at once, as one from the back always has. **Not** enforced by the
    server: the rifle is presentation, and a refusal there would race the move that ends the sprint.
  - Epic's template has no rifle sprint or low-ready clip; the lowered pose is the aiming pose pitched down, so the
    arms do not swing. A carried-rifle sprint clip is the upgrade if it reads stiff.
- **Measured:** every race sprinting right and back, walker and copy: 1080 cm/s, facing within a degree of where it
  runs, rifle lowered fully, the barrel drawn 59-60 degrees below level (against within 20 of level while up), strafe
  weight 0, the planted foot 8-13 cm/s off; and back to the strafe after.
  `SpaceMMO.Rifle.DrawnByChoice` runs the draw, 25 s held, the stow, a shot, a stow a second after a shot, a shot after
  that, the 20 s, and the owner's own draw and stow ahead of the server, on the walker and a copy.
  `SpaceMMO.Rifle.UpRule` holds the rule case by case.
- **Sabotaged, each red:** the sprint line set at 10 times the walk (48 failures, every race, walker and copy); the old
  OR of a machine's own shots put back (the stow after a shot, on walker and copy).
- **Not covered by an automated test:** the Z key and the fire key reaching these (test worlds have no player
  controller), and the shot ending the sprint. Playtest `scenarios/rifle_draw.py` (needs `up --players 2 --races X
  Y`) presses Z, waits past 20 s, sprints, fires mid-sprint with Shift held, and stows, checking both clients' logs.
  Passing, human and orc. *The look is barely pictured:* A's own camera, from behind, shows the rifle at the right hip
  pointing down (a broad orc hides it); B's side-on pictures come too late, A already far off. The down pose bends the
  spine forward, so the sprint may read a little hunched: Joe's eye.
- `docs/setup.md`'s controls tables now list Z, the fire key, sprint, dodge, equipment and orbit.

## 231 — The weapon skill tree screen and the ability bar

**Both screens approved by Joe, 17 December, as mocked; built 18 December (step 4, below), waiting for Joe's look.** Belongs to **M6**. Joe, 17 December: "I think we'll need a skill tree
UI, and a UI that contains the active abilities we've chosen for that weapon with cooldowns, etc. I'm thinking
something similar to New World UI for both", and then visuals of the abilities. The trees, the points and the three
equipped actives are 192's design ([weapons/laser-rifle.md](weapons/laser-rifle.md), ADR-0015); none of it is
built: today the rifle has its bolt and nothing else, and the shroud's heat is a glow, not a limit.

**Decided by Joe, 17 December:** the three actives are on **Q, R and F**, as in New World (offered against 1/2/3).
Start with the mockups, before heat and the heavy attack.

**The order proposed, 17 December** (only the first part chosen so far):
1. Heat as a limit (overheating locks the rifle) and the heavy attack (hold, 1.5 s, the Focused beam), run by the game
   server (ADR-0018). The actives lean on both: Vent dumps heat, Killshot wants a full charge.
2. An ability system: server cooldowns, using and cancelling an ability. Unreal's standard is the Gameplay Ability
   System; to be checked against the server-run fight of 204-207 before choosing it, and said plainly if not.
3. Spending points: kept by the API, with a reset. What a reset costs is Joe's (New World's are free at low levels).
4. These two screens, as approved.
5. The first actives with their animation and effects, each look shown first. Three, to fill a bar, not all six.

**The mock** (`docs/wip/weapon-ui/mock.html`, git-ignored, over a frame of the game; `?shot#fight`, `#overheat`,
`#weapon2`, `#tree`, `#tree-tip` freeze a state for a picture), in the game's style (173):
- *The ability bar*, bottom centre: the two weapons (1, 2), then Q, R, F. Health and stamina move up above it,
  otherwise as they are. A cooldown is a dark sweep and the seconds left; coming ready flashes ice blue once; an
  ability with a duration keeps an ice outline and a draining line; while overheated the slots tint orange.
- *Heat* as an orange arc right of the crosshair, "OVERHEATED" under it; a bar beside the abilities is the other
  option, toggled in the mock. *The heavy attack's charge* is a ring round the crosshair, ice blue when full.
- *The skill tree*, reached from the Skills screen (K) by a weapon's row: a tab per weapon, the two trees side by
  side (circles actives, small circles their upgrades, squares passives, a diamond the capstone with its 10-point
  count), the three equipped along the bottom, filled by dragging. Points spent are pending until Apply. Back and
  Reset bottom-left, Apply bottom-right.
- Icons are placeholders.

**E is the interact key; boarding moved there from F** (Joe, 17 December: "Yes, make E the interact key and move
boarding there", asked against keeping F for boarding). Built the same day:
- `FSpaceMMOInteract`: the nearest thing in reach is what E works -- a crate (5 m), a deposit (8 m) or a ship (15 m from
  its centre, `FBoarding`, measured in system space as `ServerEmbark` measures it), ties to the smaller thing. It
  generalises the crate-or-deposit rule of 103, which now calls it. Asked on the client by the key and by the deposit
  prompt, which hides when anything else would take E, so no prompt names a key that does something else. The server
  still finds its own deposit, crate or ship; this only chooses which request to send.
- Bound once, by the gathering component (action `Interact`, was `Gather`); the character no longer binds boarding,
  since two actions on E would both fire. In the ship E is roll, so stepping out is its own action, `Disembark`, still
  on F. There is no boarding prompt, as there was none for F; one would be new interface, Joe's to approve.
- `FBoarding`'s comment said a hundred metres and setup.md fifty; the range has been 15 m since commit 5c720ec. Both
  corrected.
- Tests `SpaceMMO.Interact.*`: the rule case by case; the real input settings (E is Interact alone, F Disembark alone,
  no Board or Gather left); a character and a ship in a world, in reach and out of it. Playtest
  `scenarios/board.py`: walk to a ship, E boards (and the log says E chose the ship), F steps out, F on foot does
  nothing.
- Verified 17 December: the three tests pass, and each went red with a Board action put back on E and the ship left
  out of the rule. Full suite 418 of 418, before and after the cursor fix below. `board` passed from a fresh
  playtest game, the pictures agreeing (walked to the ship, flying it at 2 m, dropped out beside it); `smoke` passed,
  E still gathering; `fight` passed, docking and undocking B with G. The server was rebuilt and re-cooked.
- A new character owns no ship, so `board` docks, puts a shuttle in the hangar by SQL (the playtest database only)
  and summons it from the Ships tab.

**Found by that playtest: docking opened the station screen without a cursor.** `UpdateHudContext` opens the overlay on
docking and closes it on undocking, and called nothing that frees or takes the mouse, so with the mouse captured (the
default) Summon could not be clicked until Tab had closed and reopened the screen, and after undocking the cursor
stayed free over the ground. So it had been since 13 August (cc0a1a8). The death screen beside it already did this
right; the overlay now does the same, calling `ApplyMouseCapture` when docking changes it. Checked by `board` ("with
the cursor to click it", "one click on Summon reaches the API", "undocking takes the cursor back"), which failed
twice on this before the fix (the click landed on nothing, the state read "no cursor" with the screen up). There is
no headless test: nothing in the suite yet builds a local controller with a backend client and its screens.

**`fight` had been failing since 13 December, not from this.** It waited for "refused here, not_allowed" when A shot the
protected B; since task 218 the server passes a shot through anyone the shooter may not hurt and names them instead,
so the scenario's first two checks failed while the game was right. It now waits for that line.

**Decided by Joe, 17 December**, answering the three questions the mock left: the ability bar and the skill tree are
right as drawn ("yes"); **heat sits at the crosshair**, the orange arc, not a bar beside the abilities; **a reset is
free at low levels, then costs credits** (built so in step 3, below). Where "low" ends and what the credits are is not decided: Claude's pick, for
Joe to tune when points are built (step 3), is free through weapon level 20 (about the first five points) and then a
price rising with the weapon's level. The mock's bar option for heat is dropped.

**Step 3 built 18 December: points and the three equipped, kept by the API.** No screen yet; the console commands in
setup.md do what the screen will, by the same calls.

- **The trees are content** (`data/weapons/laser-rifle.json`, from the design page): 14 nodes a tree, checked on load
  (an upgrade names an active in its own tree, one capstone a tree). The design page's numbers are in each node's text
  and nowhere else yet: what a node does is code, written with the ability.
- **The rules are in `WeaponBuilds`** (Domain): a node a point, an upgrade after its active, a capstone after ten others
  in its tree, three actives equipped at most. **An apply is judged whole and is all or nothing**, which is what the
  mock's pending points need.
- **Equipping is per weapon skill, not per rifle**, so a second Laser Rifle has the same three.
- **Nothing changes within ten seconds of a fight** (`in_combat`), from Joe's rule of 16 October that equipment is
  changed out of combat. The wait is health's, 10 s.
- **A reset is free through level 20 and then 100 credits for each level past it**: 100 at 21, 5,000 at 70. Claude's
  pick, two numbers in `WeaponBuilds`, **for Joe to tune**. The player names the price they were shown, and is refused if
  it is another by now. Ledger reason `WeaponReset`, a sink.
- A node dropped from content is deleted on the next seed, and everyone who had it has the point back.
- **A migration (`WeaponTrees`), so the database must be seeded before the API will start.**

**Step 4 built 18 December: both screens.** K, then the weapon's row, opens its trees.

- **The trees are `USpaceMMOWeaponTreeScreen`, made in C++** on the mock's 1920 x 1080 pixels and scaled down together on a
  smaller screen, where every other screen is a Blueprint: nearly all of it follows from the trees the API sends. Its rules
  and words are `FSpaceMMOWeaponTreePlan`, with no widget in it. The API still judges; these are its rules again, so a
  click answers at once.
- **The bar is `USpaceMMOAbilityBar`**, painted, made by the combat HUD. The equipped keys now replicate to their owner
  (`EquippedAbilities`), so an ability nobody has built yet shows dim on its key rather than as an empty one.
- **Cooldowns and each tree's line are content now** (`cooldownSeconds`, `theme`), sent with the build. A test holds
  Pinpoint's to the ability's own, since nothing else would.
- Icons are the mock's, as strokes in code (`SpaceMMOAbilityIcons.cpp`). **Placeholders**, as the mock said.
- **Differs from the mock, for Joe to say yes or no to**: a reset asks for a second press, which names its price;
  taking a planned ability back takes its upgrades too, and a capstone left short of ten; the weapon slots carry no 1 and
  2, as nothing switches weapons yet; the skills row has a "›"; no draining line for an ability with a duration, as
  none has one before step 5; the on-foot and flight readouts are hidden behind the trees.
- "Pinpoint ready in 8 s" is gone from the messages: the bar says it.
- **A migration (`WeaponNodeCooldowns`), so the database must be seeded before the API will start.**

**Found by playing it, not by the tests**: nothing in the trees could be clicked. A user widget made in C++ lets the mouse
through to whatever is behind it unless told otherwise, and the headless test had called what a click calls. It asks now
whether the mouse reaches each node. The first guess, that a moved cursor was dropping the press, was wrong and cost a
build and a run, though what it changed (a press is kept if the mouse slips off and back, as on any button) is right. Also:
the bar would have begun a cooldown by saying 13, since a client's guess at the server's clock can be a fraction behind.

Checked by `SpaceMMO.WeaponTree.*`, `SpaceMMO.AbilityBar.*` and `SpaceMMO.Abilities.TheyAreWhatIsEquipped`, against the
answers the API's suite writes, and seen failing against planted bugs (ten in C++, four in C#). Played with
`tools/playtest/scenarios/weapon_tree.py`: opened, planned, taken back, applied, dragged on and between keys, used, cooled,
reset at a changed price and then for nothing. The driver's `shot` takes `over=`, a picture with the mouse on something.

**Not checked in play**: a reset paid for, a refusal in a fight said on the screen (the same refusal is played through the
console by `pinpoint`), the trees opened in flight or docked, and more than one weapon's tab.

**A client crashed once during these runs, not explained**: an access violation in the engine's renderer
(`FSceneExtensionsUpdaters::End`, freeing a render graph on a background worker), with none of our code on the stack, on
a machine 98% busy and standing still with no screen open. It did not repeat. Recorded so a second one is recognised.

**Seen while there, not changed**: the skills screen has more rows than its panel has room for, so the last few run off the
bottom of it. Grouping or scrolling them is interface, so Joe's to choose.

**Step 5 begun 18 December: Vent and Disruptor bolt proposed and mocked, then chosen by Joe ("Yes to all"): Vent as hot
air and dust (A), Disruptor's arcs in ice (A), and Vent used while overheated, ending the lock. Both are built
(below).** Why these two: with Pinpoint they fill the bar, one is close defence and one is control, they come one from each tree, and
between them they teach the walk model the two things most later abilities need (a shove, a speed factor). ADR-0019 had
already named Vent a good second.

The mock is `docs/wip/231-vent-disruptor/` (git-ignored; `mock.html` plays, `*-sheet.png` are stills), on playtest frames.
- *Vent*: the shroud flares for 0.25 s, then a blast along the ground. **A** hot air and dust; **B** a ring of fire.
  Proposed: A, since flames on the ground should mean burning ground (Incendiary shot) and Vent does not burn.
- *Disruptor bolt*: arcs round the bolt, a burst where it lands, a charge at the muzzle bursting, arcs over the body for the
  3 s of the slow. **A** ice; **B** violet. Proposed: A, keeping orange for heat and ice for precision, and violet free
  for the Resonance family. The one hit sees INTERRUPTED under the crosshair and SLOWED counting where MARKED does;
  the shooter sees INTERRUPTED beside the damage.
- **Numbers the design page does not give, Claude's picks for Joe to tune**: Vent reaches 5 m, does twice a bolt's damage
  at 100 heat and in proportion below it, and shoves about 3 m; Disruptor does a bolt's damage for a bolt's heat.
- **Asked**: whether Vent works while overheated and ends the lock. Proposed: yes, so overheating on purpose can be a play.
  **Joe: yes.**

**Vent built 18 December:**
- *The ability*: `USpaceMMOVentAbility`, on a base it shares with Pinpoint (`USpaceMMOWeaponAbility`: the press's target
  data, the cooldown, the server's refusal), so the next one is its rule and its effect and little else.
- *The press* takes the heat and any overheat at once, on the player's machine and on the server; the blast comes 0.25 s
  later on the server's clock, from where its user stands by then. Killed in between, there is none.
- *Who it hits*: everyone whose body is within 5 m of the user's chest, with nothing solid between, whom they may hurt,
  through the hit judgement every shot goes through (zones, armour, reports, retaliation). Not allies, not somebody in
  the untouchable start of a dodge. Damage is 200% of a bolt's at 100 heat and in proportion below.
- *The shove* is the walk model's (`FCharacterWalkModel::BeginShove`): the server begins it, the owner is told of it in
  their net state and steps the rest of it themselves, as they step their dodges, so it is not a correction they are
  dragged by. 3 m at 100 heat and 35% of that at none, in 0.45 s, fast at first. Nothing pressed steers, jumps or dodges
  out of it, and it ends a dodge under way. Creatures are thrown by the same curve and neither walk nor begin an attack
  until they land. Everyone sees the stagger: Epic's mannequin hit reactions, one from in front and one from behind.
- *With under 5 heat* the press does nothing and spends nothing.
- *The look* (`ASpaceMMOVentActor`): the shroud swelling, then a hot ring on the ground, dust, jets and steam, all fainter
  with less heat. **Not as the mock**: the ring always runs to the full 5 m, where the mock drew it shorter at low heat,
  since 5 m is always how far the blast reaches and a shorter ring would lie.
- *The arc* keeps the old heat through the flare and empties in 0.2 s at the blast.

**Found while building it**: two file-wide names from step 4 (`Dot`, `Weapon`) hid others once their files were compiled
together with their neighbours, which only happens after they are committed: the editor builds changed files alone. So
step 4's commit did not build from a clean tree. Renamed here.

**Found in the first pictures, not by the tests**: Vent's dust went up and down instead of out. Niagara's burst template
turns its cone from Z onto X, which no code of ours said or knew. **The bolt's sparks and dust have had the same fault
since piece 3 of 224**: they flew along whatever was hit instead of off it, and at that size nobody saw. Both fixed, and
`BurstsFlyOffWhatTheyHit` reads the turn out of the built asset. Also: what is drawn on the ground was drawn on the legs of
whoever stood in it, so bodies and creatures no longer take decals.

Checked by `SpaceMMO.Vent.*`, `SpaceMMO.Walk.AShoveCarriesThem` and `SpaceMMO.ShotEffects.BurstsFlyOffWhatTheyHit`, seen
failing against planted bugs. Played with `tools/playtest/scenarios/vent.py`, three players: the press, the blast, the
throw as all four machines had it, overheated, nearly cold, and pictures of each slowed twenty times. (Only the effects are
slowed, so in those pictures the one thrown has landed before the ring is out; at full speed they are 40 ms apart.)
`tools/playtest/scenarios/pinpoint.py` passes again on the shared base.

**Not checked in play**: Vent on a creature (tested headless), on somebody mid-air or against a wall, on a slope, at night,
in first person, and with more than one person in reach.

**Disruptor bolt built 19 December**, which fills the three keys:
- *The ability*: `USpaceMMODisruptorAbility`, on the same base. A bolt from the same muzzle at the same speed as any other, for
  a bolt's damage (55) and 8 heat; not while overheated. What it does besides, it does only to whoever it hurts.
- *The interrupt*, decided on the server as the bolt lands (`Interrupt`):
  - **a charge others can see** (held 0.2 s, the muzzle light's own rule) ends and nothing is fired, and the button, still
    held, does nothing until pressed again. A release already on its way when it landed is refused, so it is who was first
    on the server that counts. A tap is not a charge, so a bolt cannot be interrupted;
  - **a Vent in its quarter second** never blasts. Its heat is gone and its cooldown runs: that is the price of being caught;
  - **a creature's blow not yet landed** is gone, and it stands through its flinch.
- *The slow* is a GameplayEffect of 3 s whose factor (0.7) reaches the walk model as `FWalkState::SpeedFactor`: the server
  steps by it and the owner adopts it with their net state and predicts by it. Run and sprint only: a dodge, a jump and a
  shove are not slowed. A second bolt starts the 3 s again and does not slow further. Death clears it. Creatures
  walk and run by it too.
- *The look*: ice arcs on one component (`USpaceMMOShockArcs`, flat strips turned to the eye, pulled 35 cm toward it so a
  body does not swallow them), used round the bolt, where it lands, at the muzzle of a stopped charge and over the body for
  as long as the slow lasts, with a pool of light at the feet. `ASpaceMMOShockActor` follows the tag, not the bolt, so
  somebody who comes into view of a slowed person sees it too.
- *The words* as mocked: INTERRUPTED under the crosshair with the charge ring breaking, SLOWED counting above the health bar (over MARKED
  when both), and INTERRUPTED under the shooter's damage number. **One difference**: the mock put the shooter's word
  right of the body; the game's damage number stands on the body, so the word does too.

Checked by `SpaceMMO.Disruptor.*` and `SpaceMMO.Walk.ASlowSlowsTheirLegsOnly`, seen failing against fifteen planted bugs. Played
with `tools/playtest/scenarios/disruptor.py`, three players: a charge and a Vent stopped, on the server and on every machine; the
one hit walking at 4.2 m/s of their 6.0, the same on their own screen, and back to 6.0 after; marked and slowed at once; and a Rooftop
Predator slowed and its blow stopped. `vent.py` and `pinpoint.py` pass again.

**Not checked in play**: at night, in first person, sprinting or dodging while slowed, on another race's body than an
orc's, two people using it on one, and through a real connection's delay (all of this ran on one machine, about 1 ms away).
**The upgrades** (Feedback, Snare) can be taken on the tree and do nothing yet, like every other upgrade.

## 232 — Heat and the heavy attack, decided on the game server

**Begun 17 December.** Belongs to **M6**; step 1 of 231's order, which the actives of step 5 lean on (Vent dumps heat,
Killshot wants a full charge). The rules are 192's draft ([weapons/laser-rifle.md](weapons/laser-rifle.md)): a bolt
adds 8 heat; the Focused beam charges for up to 1.5 s, does three bolts' damage at full charge and pierces one target,
scales with charge if released early, and adds 25 heat at full; heat drains at 20 a second from a second after the last
shot; at 100 the rifle is overheated for 2 s and starts again at 50. Every number is a first guess.

**The plan:**
1. *The rates are the weapon's*, in `data/items` beside damage and cooldown, because each Laser weapon has its own
   (Joe, 15 October): a `heat` block and a `heavy` block on the item's `weapon`, carried as damage and cooldown are,
   to the game server's status read. A weapon without them has no heat and no heavy attack.
2. *Heat as a pure rule*, `FSpaceMMOHeat`: what a shot adds, what time drains, when it locks and when it frees. Tested
   alone, like `FSpaceMMOFight`.
3. *Held and decided by the game server* (ADR-0018): a shot is refused while overheated, as it is refused during the
   cooldown, and the heat is replicated to its owner only, for the crosshair. The charge is timed by the server from a
   "charging" message to the release, never by a number the client sends.
4. *Click against hold on the same button*, as New World does it and as the design bible asks: a press shorter than
   0.2 s fires a bolt when it is released, a longer one begins the charge. This puts up to 0.2 s between a tap and its
   bolt, which is the standard price of sharing a button; firing the bolt on the press instead would make every heavy
   attack begin with a bolt nobody asked for. Joe's to judge in play.
5. *The crosshair*, as approved in 231's mock: heat as an orange arc right of the crosshair, hidden at zero,
   "OVERHEATED" under it; the charge as a ring round the crosshair, ice blue when full.
6. *Its look*: the Focused beam's effect to be shown to Joe before it is built; until then it draws as the bolt does.

**Split 17 December**, because piercing reworks the trace, which stops at the first person today. **Piece 1, heat**
(plan 1-3 and 5's arc), built and verified that day; **piece 2, the Focused beam** (plan 1's heavy block is already
carried; 4, 5's charge ring, 6, and the damage, the scaling and the pierce), built the same day, and 6, its look, once
Joe chose it.

**Piece 1, built 17 December:**
- *Data*: `weapon.heat` and `weapon.heavy` on items, validated (a restart heat at or above 100 would never fire again; a
  heavy attack adding heat to a weapon without heat is refused); nine columns on `item_defs`, migration `WeaponHeat`
  -- **re-seed to apply it**; carried by `WeaponLoadout` and `WeaponResponse` as objects, null for none.
- *Rule*: `FSpaceMMOHeat` in `SpaceMMOHeat.h`. The state is a curve on the server's clock -- heat, when it begins to
  drain, when a lock ends -- so one message after a shot lets the owner draw it draining with nothing more sent.
- *Server*: `ServerFire` refuses an overheated shot before taking the cooldown (`ClientShotRefused("overheated")`,
  which shows no message: the crosshair says it) and logs the shot that overheats. Rates and state go to the owner
  only.
- *Owner*: drops a click while overheated, and adds its own shot's heat on the click (`PredictedHeat`), replaced by the
  server's state when that arrives and on any refusal, since a refused shot changes nothing to send.
- *Crosshair*: the arc and "OVERHEATED", to the mock's measures; the mock's glow round the word is not drawn.
- *Driver*: the state reports `heats`, `heat` and `overheated` as the player's screen has them.

**Verified 17 December:** Domain 645, Data 365, API 142 (twice; a first run had one failure that did not repeat and was
not captured, so which test is not known); the loader and wire tests went red with a heat column blanked and the
heat left off the response. `SpaceMMO.Heat.*` (2) and the parser test with the API's own JSON, captured that day; red
with "exactly 100" not overheating and the drain's delay left in milliseconds. Full suite 420 of 420. Playtest `heat`:
six bolts read 48 on the player's screen, it drains to nothing, the thirteenth in a row overheats it on the server
(shot 19 of the run), a click while locked sends nothing, free after 2 s at 43.6 and draining, and fires again;
pictures part-way, overheated and cooling match the mock. Its first two runs failed on the scenario, not the game:
waiting on the log between shots, and a picture mid-burst, each left over a second between bolts, which drains.

**Not covered:** a request reaching the server while overheated (the owner's own check stops every click first, so
`ClientShotRefused("overheated")` has run only in reasoning); the server's cooldown drop sends nothing, so a guess
made on a dropped shot stands until the next shot or the lock's end; heat starts cold for a character who rejoins,
so leaving and coming back ends an overheat early.

**Piece 2, built 17 December** (Joe: "Looks great! Let's move to piece 2", taking the 0.2 s tap to his play):
- *Rule*: `FSpaceMMOCharge` in `SpaceMMOCharge.h`, with the heavy block as `FSpaceMMOHeavyRates` (replacing
  `FBackendWeapon`'s five loose fields). A press under 0.2 s is a bolt, fired on the release; longer is the heavy
  attack. **The charge counts from the press or from when the weapon is next ready, whichever is later** -- the
  cooldown's end, or an overheat's -- so holding through a cooldown gains nothing. This was decided here, not in the
  draft: counted from the press, holding every shot 0.5 s through the cooldown made two thirds more damage than tapping (92 a shot to 55)
  for nothing. Counted this way, charging never beats tapping for damage over time (165 in 2 s at full against 220 for
  four bolts); it buys burst and the pierce, and costs time. Damage and heat run evenly from a bolt's (55, 8) to the
  full charge's (165, 25); the pierce is at full only.
- *Server*: the Fire key's press sends `ServerBeginCharge`, every press, a tap's too, so the server's clock starts at
  the press; `ServerFire` carries whether the release was the heavy attack, never a time. The server takes the time
  from the press's arrival to the release's, from the ready moment as above, and counts within 0.1 s of full as full
  (`FullToleranceSeconds`), so jitter between the two messages cannot cost a player who waited for the ring the pierce.
  A heavy release with no press on record fires as a bolt, logged. A hit's damage is judged with the charge's weapon
  damage (`DecideHit`, `HitCreature`). The old path that asks the API to judge (`ServerDecides 0`, to go with task
  207) does a bolt's damage for a heavy attack, as the API reads the weapon itself; it pierces as the new one does.
- *Pierce*: `TraceBeam` traces again along the same line with whoever was reached left out (`TraceShot`'s and
  `NearestCreature`'s `Through`), up to the pierce count, until it reaches nobody or cover or the ground stops it. Each
  stretch is judged as a hit of its own and logged "pierced through N before"; one bolt is drawn, to the last end.
- *Owner*: a weapon without a heavy attack still fires on the press. With one, the press is held (`PressFire`,
  `ReleaseFire`, both bound to Fire); past 0.2 s it says "charging", ends a sprint as a shot does, and is dropped if the
  player dies or a screen opens. Heat is guessed at the charge's rate; the own bolt pierces at full.
- *Crosshair*: the charge ring as the mock has it, inside the heat arc: radius 27, 2.5 thick, white filling clockwise
  from the top over a faint track, ice blue (143, 216, 255) at full with a wider faint ring under it for the glow. Not
  drawn for the first 0.2 s, so a tap never flashes one.
- *Console*: `SpaceMMO.HoldFire <seconds>` presses and releases the key that far apart. The driver's state gives
  `hasHeavy` and `charge`.
- *Look (plan 6)*: shown to Joe as `docs/wip/232-focused-beam/beam-mock.html` (not committed: `docs/wip` is ignored), over
  the playtest's side-on capture, with three looks: A an orange beam whose width says the charge; B the same, white and
  ice blue at full, the ring's colour (Claude's pick); C a fatter bolt until full, a beam only then. Each has a charge
  tell others see (vents lighting, light gathering at the muzzle), which would need the charge sent to everyone.
  **Joe chose B** ("Go with the ice-at-full beam", 17 December), and it is built in `ASpaceMMOBoltActor` (`LaunchBeam`):
  there at once from the muzzle to the end, 8 to 18 cm of glow round a 2 to 4 cm core by charge, bright 0.06 s, thinned
  and faded by 0.3 s, a 1.5 cm thread till 0.5 s; orange (the bolt's colour) short of full, ice (linear 1.7, 4.2, 6.0) round
  a cool white core at full; its landing flash larger and longer with charge; and out of the far side of each person it
  pierced, a smaller flash and sparks thrown on along it, 30 cm past where it went in (`ExitDepthCentimetres`: the trace
  knows where a shot goes in, not out, so this is a picture of the far side, not a measure of it). The multicast carries
  the look in one byte (`PackLook`: 0 a bolt, else the charge, a full charge arriving as exactly one) and where it went
  into each person pierced. **Changed after the first picture**: one glow at 0.6 opacity right across drew, from beside
  the beam, as a flat tube with hard edges; it is now 0.3 at its full width round an inner glow half as wide at 0.6, so the
  edge falls off in steps, and that read as light in the second. The charge tell was not part of the choice and is not
  built.

**Verified 17 December:** `SpaceMMO.Charge.Rule` (the counting, the tolerance, damage and heat along the charge, the
pierce at full only, and charging never out-damaging tapping, at every 0.05 s of hold) and
`SpaceMMO.Charge.PierceReachesTheNextInLine` (three people on the test world's planet at 0, 5 and 10 m: a bolt reaches
the near one, a full charge both, a second pierce nobody more, and a wall between them stops it after the near one).
Red with the trace no longer leaving out whom it went through, and with the charge counted from the press; the
parser test reads the heavy block from the API's own JSON. The pierce test's first version stood its people 0.8 m apart,
not 5 m, by taking the planet to sit at the origin: its wall then stood beyond both and it failed; it measures the
distances now. Full suite 422 of 422. Playtest `beam` (`--players 3 --races 0 3 3`), with the fire key's own binding
pressed and released: a tap is a bolt; a 0.9 s hold was timed 0.93 s by the server, 62%, 123 weapon damage and 18.6
heat, no pierce, hitting B; the ring half full and then full and ice blue in the pictures; a full charge (100%, 165,
25 heat, pierce 1) hit B and then C 1.4 m behind, one shot, both decided on the server; a 0.6 s hold begun at once after a
bolt was charged 0.17 s, from the cooldown's end. `fight` and `heat` pass again.
**The playtest found a fault in the harness**: the driver's `face` aimed at the middle of the target's whole box, which
for an unarmed character took in its empty held-weapon part, left 54 m off where it was made, and an editor build's
camera frustum (20 m across, hidden in game). Facing B looked at the sky. Found by having `face` name every part over
3 m or off-centre (`odd_parts`, kept); the middle is now of drawn parts with size. The fight scenario's armed B had
hidden it. Also: the driver's `fire` moves the pointer to the screen's centre, which a captured mouse reads as a look;
`key LeftMouseButton` presses the button with no movement and is what `beam` uses.
**And its sibling in the game, fixed the same day**: the bar over a person's head and the messages over your own are
placed by `SpaceMMO::Hud::VisibleBounds`, which skipped the camera's parts but took in the same empty weapon, so the
bar over any unarmed character was pulled tens of metres off. Two fixes: the held weapon is attached to the body when
it is made (only hanging a model attached it before), and `VisibleBounds` leaves out parts with nothing in them.
`SpaceMMO.Hud.AnUnarmedCharactersBoxIsTheirOwn` puts an unarmed character on the test world's planet, moves them 50 m,
and measures both; with both fixes taken out it read the empty weapon 68 km off and failed all four checks. The beam
playtest's picture after hitting the unarmed B shows B's name and bar over B's head. Full suite 423 of 423.

**The look, verified 17 December:** `SpaceMMO.ShotEffects.BeamLooks` reads the beam off its parts as they tick: the look's
byte round trip (a full charge exactly one, 0.99 not), there and landed at once, the whole length laid along the shot,
13 cm round 3 at half charge and 18 round 4 at full, orange and then ice in the colour on the part where the glow material
reads it, thinner and fainter at 0.2 s, a thread alone at 0.4 s and nothing at 0.6 s, the exit's flash a body's depth
past where it went in, with sparks, and a beam out through somebody into open air drawn and then gone. Red with the beam
always orange and with it flying like a bolt. Full suite 424 of 424. Playtest `beam` now ends with the look slowed
twenty-five times (`SpaceMMO.ShotEffects.Speed 0.04` on every machine): a full charge drawn "in ice, out through 1" on
A's, B's and C's machines alike, from their own logs, and a part charge "in orange"; pictures from A behind the shooter
and from C beside the line.

**Not covered:** the ring on the owner and the server's timing can disagree by the jitter between the two messages (the
tolerance covers the pierce, not the in-between damage). A part that is not drawn but has size still counts in
`VisibleBounds` (hidden ones were left in on purpose: first person hides your own body, and the messages over you are
placed by it). (Others seeing a charge, and a dodge cancelling one, were open here until 18 December: below.)

**The charge seen coming, and a dodge ending it, 18 December.** Joe: "make dodge cancel the charge, and I'd like others
to see a charge coming. Maybe the rifle glows as it's charging?" -- the look his own suggestion, so built and shown
rather than mocked first.
- *A dodge ends a charge*, as every action game that shares a button this way does. On the owner at once, from its own
  predicted dodge (`DodgesStarted` on the walk state, counted at the press), and on the server from the dodge it steps
  itself, so it needs no word from the owner. Nothing fires when the button comes up. Death ends it on the server too.
- *A press dropped on the owner's machine is said to the server* (`ServerCancelCharge`): a screen opening is invisible
  to it, and the record others draw from must end.
- *Sent to everyone but the owner*: `FSpaceMMOChargeTell`, the server's record of the held press -- shown from a tap's
  length after the press, counting from the press or the weapon's ready moment, the weapon's charge time -- read
  against the server's clock, so it is one message a press, not a stream. The owner draws its own at once.
- *The rifle glows*: the shroud's own `Glow`, which a shot flares, builds in its orange with the charge (up to 8 over
  the resting 0.6), turns the ring's ice blue at full, and pulses 30% either way of 12, three times a second, so full
  reads as ready, not only bright (`SpaceMMO::Rifle::ChargeGlow`). A charge brings the rifle to the hands as a shot does
  and keeps it up as long after, so it never glows on a back, and the release never finds it on its way up.
- Each machine logs the shroud's changes ("glows with a charge", "shows a full charge, in ice", "shows no charge"),
  which is what the playtest reads from B's and C's machines.

**Verified 18 December:** `SpaceMMO.Charge.OthersSeeItAndADodgeEndsIt` (the record as a rule, a tap never shown, a press
in the cooldown shown empty until it counts; on a body in a test world the press's message begins a charge, a dodge
ends it and its record with no word from the owner, and so does dying) and `SpaceMMO.Rifle.AChargeGlowsOnTheShroud`
(read off the rifle's own material, frame by frame, the charge arriving as the server sends it: on the back at 0.6, up
in the hands at 4.96 and orange half way, ice and 9.0 to 16.2 at full, back to 0.6 and its own colour the frame it
ends, still in the hands 5 s on). Red with the rifle not reading the charge (six failures) and the server not watching
for the dodge (two). Full suite 426 of 426. Server re-cooked. Playtest `beam` (`--players 3 --races 0 3 3`): B's and C's
machines logged A's shroud glowing, full in ice, and dark again on the release; A's roll mid-charge dropped the press
on A's machine, the server ended the charge ("its owner dropped the press": the owner's message arrived before the
server stepped the roll, so the server's own dodge check is covered by the headless test, not this run), B's machine
went dark, and nothing fired. Its one failure was the scenario's: it recomputed the 0.92 s charge's damage from the
time as printed to a hundredth (122.5) against the server's 123; it allows one point now.

**But the glow cannot be seen by the one it warns.** B's pictures, 12 m in front of A and facing A, half charged and
full: the two are the same picture, A's rifle end-on, the shroud's slots behind the muzzle and the hands. From behind A
it is a faint blue tint. Correct on the material and unreadable at a fight's range from the front, which is where a
target stands. Proposed to Joe, not built: a gathering light at the muzzle as well, the side every target faces,
growing with the charge and ice at full (232's first mock had it as one of its tells).

**The muzzle light, mocked 18 December, for Joe's yes** (Joe: "Yes to the muzzle light mock"). Painted onto the
playtest's own frames rather than drawn fresh, so the scale is the real one: B's picture of A at 12 m (37 px to the
metre) and A's own. Kept in `docs/wip/232-focused-beam/muzzle/` (not tracked) with the script that paints it. As
mocked: a core of 1.2 to 3.2 cm (sigma) whose brightness runs 2 to 8, and a glow round it of 5 to 17 cm at 0.6 to 1.6,
the shroud's orange while it rises, with six motes drawn in from 30 cm on a 0.35 s trip; at full the motes stop, the
glow grows to 20 cm, turns ice and pulses with the shroud (30 %, 3 Hz). In the shooter's own view the same light covers
the target beside the crosshair, so the mock dims it for its owner: glow at a quarter and half the size, core at half.
The crosshair ring already tells the shooter the charge.

**Built 18 December** (Joe: "Yes, build it with the dimmed version"). `SpaceMMO::Rifle::ChargeMuzzle` decides it and
`USpaceMMOHeldWeapon::ShowChargeMuzzle` draws it at the `Muzzle` socket, made the first time a charge is seen in the
hands. A Gaussian glow has no direct counterpart on a mesh, so the mock's two widths became three nested spheres in the
prototyping kit's glow, which bloom softens: a core of 3 to 8 cm (9 at full), white two-thirds of the way; a glow of
twice the mock's width; a halo of four times it. Ice at full, pulsing on the shroud's clock so the two beat together.
Six 1.5 cm motes come in across the barrel. The owner (`IsLocallyControlled`) gets the dimmed one; first person hides
it with the rifle. Measured on the drawn parts, not the rule: the halo is 80 cm across at full, and the muzzle is 87 cm
from the head, so it clears the face it would otherwise cut through.

**The first build drew grey discs.** Its numbers were the mock's, which were screen units. In the playtest's pictures
the halo was 40 % darker than the sand round it, with no colour; only the core, at 2 to 8, showed. The glow is
see-through, so a shell dimmer than what is behind it can only darken it, and the exposure is fixed for a 25 lux sun
(sunlit sand near 5 in the glow's units; the shroud's 8 to 12 were sized against the same scene). Now every shell is
brighter than that and faint by its opacity: core 14 to 24, glow 15 to 40 at 0.2, halo 12 to 30 at 0.06. The owner is
dimmed by opacity too, since dimming the colour would turn it grey again. `TheChargeLightsTheMuzzle` asserts every
shell, for anyone at any charge and either end of the pulse, outshines sunlit ground (the dimmest is 5.35), and fails
against the first build's halo.

**Tuned by eye with a switch, not a rebuild:** `SpaceMMO.ChargeMuzzle.Gain` multiplies the glow and halo, and is said
in the log line when it is not 1. Pictures at 1, 2 and 4 (`docs/wip/232-focused-beam/muzzle/gain-1-2-4.png`): at 2 and
above the halo becomes a pale disc with a hard edge, the outermost sphere showing as a sphere, so others' stays at 1.
The owner's at a quarter, as mocked, was only a white rim: the mock painted over the rifle, which from behind hides
the core. At half it is a small light at the muzzle, clear of the target, and that is what is built.

**Playtest, 18 December** (`beam`, three players, staged server re-cooked for the first build; the second build
changed only drawing): every check passes. On B's and C's machines A's muzzle lights as A charges and goes dark on
release and on the dodge; on A's it lights dimmed. Pictures in `docs/wip/232-focused-beam/muzzle/built-in-game.png`:
from 12 m in front, orange rising and an ice ball at full, where the shroud alone showed nothing. The scenario's one
failure in the second run was its own: it read A's log for the release once, before A's client had written it; it waits
for the line now.

Not done: no light cast on the shooter's hands or face (the mock had none; the shot's own muzzle light does that for
0.1 s). The halo is a little smaller and fainter than the mock's: brighter needs a material that fades to its edge
rather than a sphere, which the prototyping kit does not have.

## 233 — The ability system: GAS, and Pinpoint first

**Begun 18 December.** Belongs to **M6**; step 2 of 231's order, after 232. Joe, 18 December: "Go with GAS", asked
against an ability component of our own. How it fits the fight that exists is
[ADR-0019](adr/0019-abilities-use-the-gameplay-ability-system.md), **accepted by Joe as written on 18 December**: the ability system
component on a new player state (the character pawn is destroyed on boarding, so a cooldown kept on it would reset);
abilities, cooldowns and effects in GAS; health, heat, the charge and movement left where they are, an ability's damage
going through the same hit judgement as a bolt, and effects that change damage read by it.

**No longer blocked** (ADR-0019 accepted 18 December). In order:
1. The plugin on, `ASpaceMMOPlayerState` with its component, set by the game mode; the avatar set on possession and
   cleared on boarding.
2. Pinpoint end to end, on Q with nothing to spend yet (granted to any Laser Rifle by hand until 3 below): predicted
   activation, its 12 s cooldown effect, the instant full-charge beam through the existing judgement, the 6 s mark, and
   +15% damage taken while marked, read by the hit rule. Its look shown to Joe first.
3. Points and the three equipped kept by the API (231 step 3), and the server granting from them. **Built 18 December.**

Played in a fight before the other two actives are begun (231 step 5).

**Step 1 built 18 December.** The `GameplayAbilities` plugin is on and `ASpaceMMOPlayerState` (backend module) holds
each player's ability system component: Mixed replication, 100 updates a second as Lyra has it (a player state's own
rate is one a second, which would show a cooldown late). The game mode names the class by path in `InitGame`, as it does
the controller, so the core module still knows nothing of it. **The avatar follows the engine's own `OnPawnSet`**,
announced on the server at every possession, so boarding, stepping out and being restored into a ship are one handler:
the pawn while it is a walking character, nothing otherwise. Clients hear it mostly from GAS, which replicates the avatar
itself, and drops it when the pawn is destroyed. GAS refuses an ability with no avatar, so a pilot has none without a rule of our own.
Whatever was under way is cancelled with the old body; cooldowns and effects stay.

Checked by `SpaceMMO.Abilities.TheySurviveBoardingAShip` (boards and steps out through the game's own functions, the
pawn destroyed between, with a 12 s effect running and an ability asked for throughout) and
`TheGameModeGivesPlayersThem` (the class is found by path, so a rename would compile and leave everyone without); both
fail with a ship allowed as the avatar and the path misspelt. The `board` playtest reads the change on the server and on
every client; its first run failed on the clients, which had it right and said nothing, since the log line was in the one
handler GAS does not go through. It is said from the component now, whichever way the body changed. GAS's cue folder is set to `/Game/GameplayCues`: unset, it searches all of `/Game` at startup. **Its
settings class reads the `AbilitySystemGlobals` section, not one under its own name**, which is ignored silently.

Signing in as another
character on the same connection clears the last one's effects (step 3); reconnecting makes a new
player state, so it does clear cooldowns, and nothing yet prevents that.

**Step 2's look, mocked 18 December** (`docs/wip/233-pinpoint/`, not tracked, with the script). On the hit,
the full-charge beam as built and four ice brackets that snap onto the target and fade. While marked, either A, an ice
diamond over the head that empties as the 6 s run, seen by everybody; or B, the brackets staying. On the marked player's
own screen, MARKED and the seconds above their health. Proposed: A, with the brackets only for the hit, since it shows
the time left, stays clear of the crosshair's ring, and gives Exposed (the upgrade that shows the mark through walls)
something to show. **Joe chose A, 18 December**: "Yes, build it with the diamond".

**Step 2 built 18 December.** Q fires Pinpoint (`USpaceMMOPinpointAbility`), given by the server to whoever holds a Laser
Rifle until step 3 has points choose it.

- **One message carries the press and the aim.** GAS lets an ability be activated by an event with target data, and sends
  that with the activation, so the aim (`FSpaceMMOAimTargetData`, system kilometres in full doubles) needs no second
  call. The owner's machine starts the cooldown and draws the beam on the press; the server fires the real one through the
  combat component's own path, so heat, pierce, dodges, cover and reports are the heavy attack's, not copies of it. A
  refusal there gives the cooldown back and drops the guessed heat.
- **It marks the first it hits, after its own damage**: the beam that brings a mark does not gain by it. People and
  creatures both (`USpaceMMOAbilitySystemComponent` on the player state and on the creature). Dying ends a mark; the
  dead one's own cooldowns run on.
- **The 15% is in the hit rule**, as ADR-0019 has it: `Hits.Damage` takes what the target takes in percent and rounds
  once, in C# and C++, with every shared case now worked out at 100 and at 115.
- **GAS does not send others how long an effect has left**, only its tag, so the component replicates when the mark ends
  by the server's clock. The diamond empties by that on every screen.
- **A marked target behind cover shows no diamond**, since seeing it through walls is what Exposed is to buy.
- Held back by being dead or overheated, as a shot is; a bolt's cooldown does not hold it, so it is not swallowed just
  after one. It drops a charge in progress. With the API deciding hits (`SpaceMMO.Combat.ServerDecides 0`) it marks nobody.
- The cooldown was words ("Pinpoint ready in 8 s") until the ability bar was built (231 step 4).

Checked by `SpaceMMO.Pinpoint.*` (used through GAS on people and on a Predator in a test world), each seen failing
against its own planted bug: everyone hit marked, the 15% missing on a person and on a creature, the mark kept after
death, the ability given twice, the cooldown spent while overheated, the aim rounded to floats, the mark seen through a
wall, and Q unbound.

Played with three clients (`tools/playtest/scenarios/pinpoint.py`, all passing): the press predicted on A's machine and
confirmed by the server, B marked and C behind them hit but not marked, the diamond on A's and C's screens, the brackets
on A's alone, MARKED on B's, the mark gone on all three at its end, a second press refused with the seconds left, ready
again after twelve, a bolt worth 55 worth 63 on B marked, and the mark gone when B died. The first run's pictures had the
diamond reading as a ring with a dot in it, its dark edge drawn over its fill; redrawn as mocked.

**Not checked in play**: a refusal by the server (the owner refuses the same things first, so it takes a race between
the two to happen), a creature marked over the network (headless only), and a mark hidden by a building (the rule is
tested; nobody has stood behind one). The message during a cooldown sits where every message does, over a target
straight ahead, until the bar replaces it.

**Step 3 built 18 December: the server grants what is equipped, and nothing else.** **A Laser Rifle alone no longer gives
Pinpoint**: it takes a point (weapon level 4) and a key, on the weapon's trees (231 step 4) or through the console.

- The API's combat status carries `weapon.abilities`, three node keys for Q, R and F, so they arrive by the read the
  server already makes when a weapon changes. `USpaceMMOAbilitySystemComponent::SetEquipped` turns keys into abilities;
  one not built yet is logged and gives nothing. The key is the ability spec's input id, which replicates, so a client
  presses what the server granted.
- **Moving an ability to another key keeps it; taking it off and back does not reset its cooldown**, which is an effect
  of the player's and not the ability's.
- **Another character on the same connection starts clean**: abilities, cooldowns and marks go in `SetCharacter`, and an
  answer about the last one that arrives late is dropped.
- R and F are bound (`Ability2`, `Ability3`). F is still `Disembark` in a ship, where nobody has abilities.

Checked 18 December: client 435 of 435, Domain 667, Data 375, API 144. The status, the build and the body that buys it
are files each side's suite shares, written by the side that sends them or checked against what it sends. Seen failing
against planted bugs: an empty key losing its place or sent as "" for null, a key not moved, a mark and a cooldown
handed to the next character, a capstone counting both trees, the free levels off by one, an upgrade without its
active, changes allowed in a fight, a reset at another price, a reset clearing everybody's points, one character shown
another's keys, and a node dropped from content left standing (which the first version of its test missed).

Played with three clients (`pinpoint`, passing): a rifle alone gives nothing, a point is refused at level 1, taken at
21, equipped on R and then on Q with the server having each at once and R doing nothing after; then the whole fight of
step 2 as before; then a change refused right after it, and a reset refused without its price. `board` passes, F
stepping out and doing nothing on foot. Server rebuilt and cooked.

**Not checked in play**: a reset that is paid for, signing in as another character on the same connection, and using an
ability after boarding and stepping out (all three headless only).
