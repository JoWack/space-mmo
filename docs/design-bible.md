# SpaceMMO — Design Bible

The single source of truth for game content. Anything in this document that appears
as a table is intended to become `data/*.json` verbatim; writing it down here *is*
the implementation spec.

Names marked `TODO(name)` are placeholders awaiting a decision. Keys are stable and
safe to reference in code — **never rename a key to match a display name**, because
keys end up in the database.

---

## 1. Races and factions

Players choose a race at character creation. Race determines faction and starting
planet; neither is changeable later.

| Race key | Race | Faction key | Starting body key | Planet character |
|---|---|---|---|---|
| `humanoid` | Humanoid | `faction_a` | `body_terra` | Earth-like: temperate, oceans, familiar |
| `martian` | Martian | `faction_a` | `body_ares` | Mars-like: thin atmosphere, red desert, low gravity |
| `space_elf` | Space Elf | `faction_b` | `body_verdance` | Lush, luminous, quasi-mystical — *Gaia*-inspired, a planet that reads as alive |
| `space_orc` | Space Orc | `faction_b` | `body_grimhold` | Dark, industrial, grimy; heavy gravity, perpetual overcast |

- `TODO(name)`: display names for all four planets.
- **Faction names, final (Joe, 30 September 2026): `faction_a` is _Humanity United_, `faction_b` is
  _Tusk and Thorn_.** Display names only. The keys stay `faction_a` / `faction_b`, and the stored enum
  values stay `A` / `B`: the server persists enums as strings, so renaming those is a data migration
  that buys nothing a display name does not.

All four starting bodies sit in the **starting system** (`system_origin`), alongside
the **capital world** (`body_capital`) — a neutral hub hosting the global market,
spaceports, housing, and the career questline givers.

This system is the whole game, permanently; there is no procedural galaxy behind it
(see [ADR-0007](adr/0007-one-handcrafted-system.md)).

### Faction implications

Decided in [ADR-0008](adr/0008-factions-pvp-and-markets.md); this section previously
deferred them.

- **Space is split down the middle.** One half belongs to `faction_a`, the other to
  `faction_b`, and PvP is enabled against the opposing faction in their space.
- **The capital has a safe anchorage inside a contested approach.** You can be
  attacked on the way in from either side of the line, and not once you are docked.
  Without that shell, reaching the only global market would be risk-free from every
  homeworld, and the war zone would have no bearing on the economy.
- **New characters cannot be attacked until the onboarding questline completes** —
  its final leg crosses the contested approach carrying the ship they just built.
- **Legality is a pure function** of the two characters' factions, whether the target
  is still protected, and a position — no zone actors, no regions table. It lives in
  `SpaceMMO.Domain`.
- **Raw materials are planet-locked.** Each homeworld yields ores that exist nowhere
  else, which is what makes hauling a profession and gives the line something to
  divide.
- **Early and mid-tier crafting is self-sufficient within a race**, so a new player
  never stalls on an empty market. **High-tier recipes require materials from all four
  planets** — that requirement is the reason the global market and the PvP zone both
  exist, and removing it would quietly turn the split system into scenery.

---

## 2. Skills

RuneScape-style: levels 1–99, XP curve per [ADR-0004](adr/0004-progression-curve.md),
13,034,431 XP at level 99. Skills are intentionally grindy; each unlocks items and
capabilities at threshold levels.

Three categories. The M1 slice implements only the skills marked **[M1]**.

### Life skills (`life`)

| Skill key | Name | Role |
|---|---|---|
| `gathering` | Gathering | **[M1]** Hand-collecting surface materials; the very first skill any player uses |
| `mining` | Mining | **[M1]** Tool-gated ore extraction from deposits and asteroids |
| `refining` | Refining | **[M1]** Raw ore → refined materials |
| `toolcrafting` | Toolcrafting | **[M1]** Tools, which gate other gathering skills |
| `shipcrafting` | Shipcrafting | **[M1]** Hulls, ship components, whole ships |
| `woodcutting` | Woodcutting | Organic material harvesting |
| `cooking` | Cooking | Consumables, buffs |
| `armorcrafting` | Armorcrafting | Personal armor |
| `weaponcrafting` | Weaponcrafting | Personal weapons |
| `electronics` | Electronics | **[M1]** Ship modules, sensors, computers — brought forward for the thruster |
| `construction` | Construction | Player housing, station modules |

### Combat skills (`combat`)

| Skill key | Name | Role |
|---|---|---|
| ~~`guns`~~ | ~~Guns~~ | ~~Ranged personal combat~~ — replaced by a skill per weapon; see "Weapon skills" below |
| ~~`melee`~~ | ~~Melee~~ | ~~Close personal combat~~ — replaced by a skill per weapon; see "Weapon skills" below |
| `constitution` | Constitution | Max health |
| `stamina` | Stamina | Sprint, jump, exertion pool |

### Pilot skills (`pilot`)

| Skill key | Name | Role |
|---|---|---|
| `ship_handling` | Ship Handling | Maneuver, speed, fuel efficiency; gates hull classes |
| `lasers` | Lasers | Energy ship weapons |
| `missiles` | Missiles | Guided ship ordnance |
| `warp` | Warp | Warp range, spool time; gates inter-system travel |

**Note on `constitution` and `stamina`:** these are pools, not activities, so they
needed a defined XP source before they could be implemented. **Decided 16 October in
[ADR-0017](adr/0017-the-scale-of-health-damage-and-stamina.md):** constitution earns a third of
every combat XP award on top, and health runs from 1,000 at level 1 to 2,000 at 99; stamina earns
XP for stamina spent, and its pool runs from 100 to 150. Sprint and a dodge roll spend it; jumping
is free.

### Weapon skills (Joe, 14 October 2026)

**This replaces `guns` and `melee` above, and widens `lasers` and `missiles`.** Every weapon is a
skill of its own. Joe's notes, as given:

- "All weapons should scale 0-99 skills similar to the other skills. Including on-foot and in-ship
  weapons."
- **Shared XP by family and type.** "For on-foot weapons, weapons of the same family+type give shared
  XP, with a heavy emphasis on the exact weapon being used (for example, using the Laser Rifle will give
  the majority of XP to Laser Rifle, but also some XP to other 'Laser' + 'Ranged' weapons)".
- **A tree per weapon, in the manner of New World.** Each weapon has a skill tree: active abilities to
  choose from ("same amount as New World"), and passives that enhance the weapon and its abilities.
  Each weapon has a basic attack and a heavy attack (a click against holding the click).
- **Skill points come from levelling that weapon**, at certain levels rather than every one, and all
  of them are unlocked by level 50. Levels past that give rewards such as titles and weapon skins.
- **Two weapons equipped at once**, switched between as in New World.

**Settled with Joe on 15 October, and recorded as [ADR-0015](adr/0015-every-weapon-is-a-skill.md)**,
which is the reference; in brief:

| Family | On foot, ranged | On foot, melee |
|---|---|---|
| Laser | Laser Rifle, Laser Pistol | Cutter |
| Kinetic | Assault Rifle, Magnum, Scattergun (added 16 October) | Daggers |
| Resonance | Staff, Focus (the healer) | Saber |

- **Resonance** replaces Joe's first name for the family, "Force".
- **Ship weapons** are skills of the same kind: a Laser beam, a Kinetic railgun and Missiles to begin with.
- **XP is earned for damage dealt** (healing done, for the Focus), and **80% goes to the weapon used, 20%
  divided among its siblings**: the same family, type and mount. With no sibling the weapon keeps all of
  it. Ship and on-foot weapons never share.
- **Two trees per weapon, three actives equipped**, beside the basic and heavy attacks.
- **Twenty points, evenly from level 4 to level 70** (moved from 50, which is 0.78% of the XP to 99 on
  this curve; 70 is 5.7%). 70 to 99 is titles, skins and the like.
- **Points can be reset: free at low levels, then for credits** (Joe, 17 December, task 231). Free through weapon
  level 20, then 100 credits for each level past it: a first pick, for Joe to tune.
- **Weapons are player-made** (§5, `weaponcrafting`), so each is a crafted good with a style (task 187).
- **Every weapon's trees, the families' mechanics (heat, rounds, charge) and the combat rules** (diminishing
  returns in PvP, hit zones and facing, no stealth, ship systems and hardpoint sizes) are in
  [weapons/](weapons/README.md).

---

## 3. Item taxonomy

Item categories, which drive UI grouping and station storage rules:

| Category key | Meaning | Stackable | Has condition |
|---|---|---|---|
| `raw` | Unprocessed gathered material | Yes | No |
| `refined` | Processed intermediate | Yes | No |
| `component` | Manufactured part | Yes | No |
| `consumable` | Single-use | Yes | No |
| `tool` | Equipment gating a gathering skill | No | Yes |
| `module` | Ship-fittable equipment | No | Yes |
| `armor` | Personal protective equipment | No | Yes |
| `weapon` | Personal weapon | No | Yes |
| `hull` | Ship frame | No | Yes |

Every item carries a `volume_m3`. Cargo capacity is volumetric, not slot-based —
this is what makes bulk hauling a real profession and gives freighters a purpose.

**Stackable and non-stackable items are stored differently.** Stackable items are
`(item_def, qty)` pairs. Non-stackable items get per-instance rows carrying
`condition` (0–100) and `acquisition_value`, because death resolution can leave an
item *damaged* rather than destroyed, and insurance payouts are pegged to what a
specific hull actually cost. See [economy-design.md](economy-design.md) §3a–3b.

The repair loop that `condition` implies is **decided by
[ADR-0016](adr/0016-death-costs-materials-and-gear-wears.md)** (16 October): any station repairs an
item for materials and credits, restoring its condition and lowering its maximum a little, so items
eventually wear out. A repair skill may come later. It was **deferred past M3**. The column exists from the first migration regardless, since
adding one to a table full of live player items is far worse than carrying an unused
one.

---

## 4. The onboarding questline (`main_story`)

The new-player experience, and simultaneously the M1 vertical slice of the economy.
The player begins on their race's starting planet and ends flying a ship they built
themselves to the capital world.

Every step is server-validated. Quest credit rewards are the game's **only credit
faucet** — see [economy-design.md](economy-design.md).

| # | Quest key | Objective | Teaches | Reward |
|---|---|---|---|---|
| 1 | `intro_gather_scrap` | Gather 10 `scrap_alloy` by hand from surface debris | Gathering; the world has resources | 500 cr, 200 `gathering` XP |
| 2 | `intro_craft_tool` | Craft 1 `crude_mining_laser` from 8 `scrap_alloy` | Crafting; tools are made, not given | 750 cr, 300 `toolcrafting` XP |
| 3 | `intro_mine_ore` | Mine 20 of the home world's ore (`ferrite_ore` on Terra; any homeworld's counts, task 186) using the crude mining laser | Tools gate gathering | 1,000 cr, 500 `mining` XP |
| 4 | `intro_refine_plate` | Refine 20 ore into 4 `ferrite_plate`, by that ore's own recipe (task 185) | Refining; industry jobs take time | 1,250 cr, 600 `refining` XP |
| 5 | `intro_build_hull` | Build 1 `shuttle_hull_section` from 4 `ferrite_plate` + 2 `scrap_alloy` | Manufacturing a real ship part | 2,000 cr, 900 `shipcrafting` XP |
| 6 | `intro_assemble_ship` | Assemble `hull_shuttle` from 1 `shuttle_hull_section` + 1 `crude_thruster` | You built your own ship | 2,500 cr, 1,200 `shipcrafting` XP |
| 7 | `intro_fly_to_capital` | Fly to `body_capital` and dock | Flight, navigation, docking | 5,000 cr |

**Total one-shot faucet: 13,000 credits per character.** This number matters — it is
the entire starting money supply per player, and every price in the early game must
be sane relative to it.

On arrival at the capital, career questline givers unlock. Career chains are **not**
designed yet; they are the natural M4 content milestone.

### Objective types the quest engine must support

`gather` · `craft` · `refine` · `travel` · `dock` · `talk`

That set covers the whole onboarding chain, which is why the chain is a good forcing
function for the engine's design.

---

## 5. M1 content: items and recipes

The complete item set for the onboarding chain. This is `data/items/` and
`data/recipes/`.

### Items

| Key | Name | Category | Volume m³ | Notes |
|---|---|---|---|---|
| `scrap_alloy` | Scrap Alloy | `raw` | 0.1 | Hand-gatherable; the bootstrap material |
| `ferrite_ore` | Ferrite Ore | `raw` | 0.4 | Requires a mining tool |
| `ferrite_plate` | Structural Plate | `refined` | 0.2 | Refined from any homeworld's ore; denser than its inputs by design. "Ferrite Plate" until 9 October 2026; the key keeps the old name (task 185) |
| `crude_mining_laser` | Crude Mining Laser | `tool` | 2.0 | Gates `mining` |
| `crude_thruster` | Crude Thruster | `component` | 5.0 | `electronics` 1 |
| `shuttle_hull_section` | Shuttle Hull Section | `component` | 20.0 | First real manufactured good |
| `hull_shuttle` | Shuttle | `hull` | 200.0 | The player's first ship |

**Everything is player-made, with no exceptions.** `crude_thruster` was the one, held
back until `electronics` existed and bought from a faction supply order in the meantime
— and that supply order was never built, so from the first day of content to 6 September
the questline could not be finished at all (task 148). The exception was removed rather
than the missing shop added: `electronics` arrives one milestone early with a single
level-1 recipe, which is a smaller thing than a shop that sells goods no player made.

Joe, 6 September, on being offered the shop: *"Every item in the game should be
craftable."* The rule was always here; what it lacked was anything checking it.
`TheOpeningCanBeWalkedTests` now does, and its allowlist of unmakeable items is empty
and meant to stay so.

### Recipes

| Output | Qty | Skill | Level | Job time | Inputs |
|---|---|---|---|---|---|
| `crude_mining_laser` | 1 | `toolcrafting` | 1 | 30 s | 8 × `scrap_alloy` |
| `ferrite_plate` | 4 | `refining` | 1 | 60 s | 20 of one homeworld's ore: `ferrite_ore`, `oxide_salt`, `rootstone` or `blackiron_ore`, one recipe each (task 185) |
| `crude_thruster` | 1 | `electronics` | 1 | 120 s | 2 × `ferrite_plate`, 4 × `scrap_alloy` |
| `shuttle_hull_section` | 1 | `shipcrafting` | 1 | 300 s | 4 × `ferrite_plate`, 2 × `scrap_alloy` |
| `hull_shuttle` | 1 | `shipcrafting` | 10 | 900 s | 1 × `shuttle_hull_section`, 1 × `crude_thruster` |

Level requirements are set so the questline's own XP rewards carry the player past each
gate. **The first recipe in any skill must be level 1**, and that is a rule rather than a
preference: a skill's own recipes are the only thing that grants its XP, so a first gate
above 1 is a skill nobody can ever start. `shuttle_hull_section` asked for `shipcrafting`
5 until 6 September and the questline stopped there for every player who ever tried it
(task 148). The same reasoning `craft_crude_mining_laser` records for needing no tool: or
the chain could never start.

**These numbers are first-draft and expected to change once EconSim runs.** They live in
JSON precisely so that changing them is not a deploy — but `TheOpeningCanBeWalkedTests`
walks the chain against whatever is in there, so a change that strands a player fails a
build rather than a playtest.

### Resource nodes

Every homeworld yields the common hand-gathered scrap and a tool-gated ore of its own,
and **the ore is a material that exists on that planet and nowhere else**
([ADR-0008](adr/0008-factions-pvp-and-markets.md)). Scrap is the one raw material every
world shares (Joe, 9 October 2026). The three ore names other than ferrite were approved by
Joe the same day, and are authored by task 184.

| Body | Hand-gathered | Tool-gated ore | Qty per node | Respawn |
|---|---|---|---|---|
| Terra | `scrap_alloy` | `ferrite_ore` | 25 / 200 | 5 / 20 min |
| Ares | `scrap_alloy` | `oxide_salt` | 25 / 200 | 5 / 20 min |
| Verdance | `scrap_alloy` | `rootstone` | 25 / 200 | 5 / 20 min |
| Grimhold | `scrap_alloy` | `blackiron_ore` | 25 / 200 | 5 / 20 min |

**Mechanically equivalent, materially distinct.** The four ores have identical
quantities, respawn timers and recipe roles, so no race has an economic
advantage at creation — which was the original reason for making distributions
identical, and it survives intact. What changed is that they are no longer the *same
item*. Each refines into the same plate by a recipe of its own (task 185), and the
questline's "Mine 20 ore" accepts any of them (task 186).

Terra keeps `ferrite_ore` because it is the familiar world and should have the
familiar metal. That also leaves three new ores to author rather than four.
`heartwood_amber` and `blackslag`, proposed here before 9 October 2026, are not used:
each would sit on the same world as a level-15 material of nearly the same name
(`verdant_amber`, "Luminous Amber"; `grimhold_slag`, "Grimhold Slag").

**Scrap is common, decided by Joe on 9 October 2026.** This section used to make scrap
per-planet too, on the grounds that a finished item's style is inherited from its
components, so "a Terran crude tool can only look Terran if the scrap it was built from
remembers where it came from". With one shared scrap, a good made from scrap alone — the
crude mining laser — has no world to inherit a style from. Joe settled what it gets on
10 October 2026 (task 187): **Common**, a fifth style shared by everything made from shared
materials alone — "only good manufactured from racial-specific materials have that racial
style". A crafted good takes the style of its recipe's main input, so ferrite makes Terran
plate and Terran plate makes a Terran thruster, whoever is doing the making.

**What is actually seeded today is ferrite and scrap on the capital** and one level-15
deposit per homeworld, which is what the mining loop has been developed and tested
against. The table above is the target (tasks 184 to 186), not the current state of
`data/universe/origin.json`. Once ferrite is planet-locked to Terra, the capital's ferrite
moves there, since a planet-locked material may occur on only one body. Whether the
capital keeps its scrap is still open — a pure trade hub arguably should not have any
deposits at all — and the plan for now is that it does, since scrap is common.

Scarcity no longer "begins outside the starting system" — there is no outside
([ADR-0007](adr/0007-one-handcrafted-system.md)). It begins at the point in the
crafting tree where recipes stop being satisfiable from one planet: early and mid-tier
chains are self-sufficient within a race, and high-tier recipes require materials from
all four. That threshold is the whole reason the capital's global market and the
contested approach exist, and EconSim asserts it has not been tuned away.

---

## 6. Industry jobs

Every recipe in §5 is produced by an **industry job**: materials are committed, the server
starts a clock, and the player returns later to collect. Not an instant craft.

```
Running  ──▶  Claimed      inputs consumed at start, outputs created at claim
   │
   └──────▶  Cancelled     progress-scaled refund
```

Inputs are consumed **at start**, so one pile of ore cannot seed five jobs. Outputs are
created **at claim**, so nobody gets goods before paying the time cost. Both halves are
required; either alone is exploitable.

**XP is awarded at claim, never at start.** Awarding it at start would make start-and-cancel
an XP farm costing only the job fee. This is a constraint rather than a choice.

`CompletesAt` is computed server-side; the client's clock is never consulted.

### Jobs run while logged off

Completion is measured against the server clock, so a 900-second assembly finishes whether or
not the player is connected. This is what makes a RuneScape-depth grind compatible with
having a job, and it is why job durations can be long without being hostile.

### Slots

Concurrent jobs are limited **per skill**, not globally — a refining job consumes a refining
slot.

| Skill level | Slots |
|---|---|
| 1–24 | 1 |
| 25–49 | 2 |
| 50–74 | 3 |
| 75–98 | 4 |
| 99 | 5 |

Per-skill rather than global is what makes specialisation a real choice: a master refiner runs
five refining lines while still limited to one shipcrafting line. Thresholds are spaced by
grind rather than by level number — level 50 is only about 0.8% of the XP needed for 99, so
evenly spaced levels would front-load nearly every reward into the first few hours.

Slots also give cancellation a cost beyond materials: a blocked slot is lost throughput.

### Batch duration is linear

Running a recipe *n* times takes *n* × the recipe duration. There is no batch discount —
batching saves clicks, not time. An economy of scale would favour established industrialists
over new players and add a second number to balance on every recipe.

### Cancelling a job

The refund is proportional to the time **remaining**:

| Cancelled at | Inputs returned |
|---|---|
| 0% | 100% |
| 25% | 75% |
| 50% | 50% |
| 95% | 5% |
| complete | nothing — claim it instead |

One rule covers both cases worth caring about. A misclick caught immediately is forgiven
without needing a special grace period, and a job cannot serve as a free option on the output
price, because backing out late costs nearly the full inputs.

**The job fee is never refunded**, on the same reasoning as the market broker fee: churn has
to cost something.

Rounding is half **up**, which is the opposite of the money rule ([ADR-0005](adr/0005-money-representation.md))
and safe for a different reason — the refund is capped by what was consumed, so it can return
material but never create it. Rounding down instead would make single-unit inputs
all-or-nothing: a hull section cancelled at 5% progress would floor to zero and simply vanish,
which reads as a bug however it is documented.

---

## 7. Gathering

Resource deposits are the **only place material enters the economy**. Everything downstream —
every price, every crafted good — rests on this supply curve.

Gathering is server-authoritative in a specific way: the client asks to gather, and the server
decides how much wall-clock time has elapsed since that character last did. A client calling in
a tight loop extracts exactly as much as one calling at the tick interval.

| Rate | Value |
|---|---|
| Tick interval | 3 seconds |
| Units per tick | 1 at level 1, rising to 4 at level 75+ |
| Banked ticks | 20 maximum |
| XP | 5 per unit extracted |

Yield is **deterministic**, not a per-tick success roll. A roll would be more RuneScape-authentic,
but deterministic output makes EconSim's material-flow measurements depend on the rates being
tested rather than on variance — which matters far more while the economy is being balanced.

XP is per **unit**, not per tick, so levelling does not accelerate itself.

Banked ticks are capped at 20 because gathering is an active verb, unlike industry jobs, which
are deliberately designed to run while logged off. The cap absorbs latency and brief
interruptions without letting an idle client return to claim an hour of extraction it never
performed.

Depleted nodes refill **lazily**, when someone next tries to work them. Nothing observes a node
except a player gathering from it, so a background sweeper would be pure cost.

### Shared versus per-character deposits

**Deposits are shared by default**: one pool everyone draws down, so depleting it denies it to
everyone until it respawns. That is what makes a rich deposit worth reaching first and worth
defending.

The model is stored **per node**, not as one global setting, and both models use the same
depletion table — a shared node has a single row owned by nobody, a per-character node has one
row per gatherer. Switching a node between them is an `UPDATE` on one column, never a migration.

The granularity is the point. If shared deposits turn out to make the starting planets miserable
for new players, those specific nodes can be switched to per-character without giving up
contention in deep space, where competition over good deposits is exactly the intent.

---

## 8. Perspective and controls

Third person by default, with a first-person toggle, both on foot and in ship. The
camera is a client concern only — it must never affect server-side validation, which
is why interaction range is checked against the pawn, never the camera.

---

## 9. Quest kinds

| Kind | Repeatable | Pays credits | Notes |
|---|---|---|---|
| `main_story` | No | Yes — the bootstrap faucet | The onboarding chain in §4, then later story arcs |
| `career` | No | Yes | Unlocked at the capital world; not yet designed |
| `sidequest` | **Yes**, with cooldown | Yes — the steady-state faucet | Subject to the daily credit cap |
| `bounty` | Player-generated | Player-funded transfer, not a faucet | Posted against players who kill in low-security space |

Repeatable sidequests are the ongoing credit faucet, bounded by a per-character daily
credit cap. Once a character hits the cap, sidequests still award XP and items — only
the credit reward is withheld, so the content stays worth doing. Full design in
[economy-design.md](economy-design.md) §2b.

Content for repeatable sidequests is **not yet written** and is not in M1 scope. The
`GrantFaucetCredits` chokepoint and its daily ledger *are* in M1 scope, because every
future credit source must route through them.

---

## 10. Open design questions

1. ~~**Faction warfare rules**~~ — decided in
   [ADR-0008](adr/0008-factions-pvp-and-markets.md); see §1. What remains open is
   *tuning*: the capital's fee premium, flight times between bodies, and which
   high-tier recipes cross faction lines. Those are content numbers, and EconSim
   should settle them.
2. ~~**`constitution` / `stamina` XP sources**~~ — decided in
   [ADR-0017](adr/0017-the-scale-of-health-damage-and-stamina.md); see §2.
3. ~~**Repair loop mechanics**~~ — decided in
   [ADR-0016](adr/0016-death-costs-materials-and-gear-wears.md): a station service, materials and
   credits, and a maximum that falls with each repair. What a repair costs per item is content.
4. **Repeatable sidequest content** — the daily cap and the mechanism are designed;
   the actual quests are not written.
5. **Career questline content** — the natural M4 content milestone.
6. **All `TODO(name)` naming** — planets. (Factions named 30 September: §1.)
7. ~~**What death costs**~~ — decided 16 October in
   [ADR-0016](adr/0016-death-costs-materials-and-gear-wears.md), superseding ADR-0006: only materials
   are lost, half dropped and half destroyed; gear and ships are kept and wear; insurance is retired.
   Open: what a disabled ship gives up, and whether faction space keeps a defended player's drop.
8. **PvE** — Joe confirmed on 15 October that there will be creatures to fight, with weak points
   (task 192, [weapons/README.md](weapons/README.md)). The Capital's are drafted in
   [worlds/capital.md](worlds/capital.md). What they drop, decided by Joe on 11 December: the kill pays weapon XP and
   the body is gathered from with the gathering skill, never credits or finished gear. Hosted by M6.

### Recently resolved

- ~~Steady-state credit faucet~~ → rate-limited repeatable sidequests under a
  per-character daily cap. [economy-design.md](economy-design.md) §2b.
- ~~Ship destruction and loss~~ → optional tiered insurance paying a percentage of
  recorded acquisition value, plus cause-dependent loot destruction.
  [economy-design.md](economy-design.md) §3a–3b, [ADR-0006](adr/0006-death-and-insurance.md).
- ~~Industry job cancellation~~ → progress-scaled refund, per-skill job slots unlocked at
  levels 25/50/75/99, and linear batch duration. See §6.
