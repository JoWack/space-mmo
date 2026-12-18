# Architecture Decision Records

Each ADR captures one decision that is expensive to reverse, the reasoning behind it,
and the alternatives that were rejected. The point is not ceremony — it is that in six
months the reasoning will have been forgotten, and re-deriving it costs more than
writing it down did.

Format: **Status · Context · Decision · Consequences · Alternatives considered.**
Consequences always include the negative ones. An ADR with only upsides is a sales
pitch, not a decision record.

| ADR | Decision | Status |
|---|---|---|
| [0001](0001-coordinates.md) | Three-tier coordinate system with local physics grids | Accepted |
| [0002](0002-generation.md) | Procedural generation as a pure function; DB stores only deltas | Accepted · narrowed to terrain by [0007](0007-one-handcrafted-system.md) |
| [0003](0003-topology.md) | Server-per-system topology with an authoritative backend monolith | Accepted · shard boundary amended by [0007](0007-one-handcrafted-system.md) · narrowed to wealth by [0018](0018-the-game-server-owns-the-fight.md) |
| [0004](0004-progression-curve.md) | Adopt the RuneScape XP curve unmodified | Accepted |
| [0005](0005-money-representation.md) | Credits as int64 minor units on an append-only ledger | Accepted |
| [0006](0006-death-and-insurance.md) | Cause-based loot destruction; insurance pegged to acquisition value | Superseded by [0016](0016-death-costs-materials-and-gear-wears.md) |
| [0007](0007-one-handcrafted-system.md) | One handcrafted system, not a procedural galaxy | Accepted |
| [0008](0008-factions-pvp-and-markets.md) | Faction warfare, PvP zoning, and market structure | Accepted · PvP rule amended by [0009](0009-retaliation.md) |
| [0009](0009-retaliation.md) | Pairwise aggression; faction space is defended, not hunted | Accepted |
| [0010](0010-deposits-are-sized-for-a-full-server.md) | Deposits are server-scale, so raw ore is worthless until the server is full | Accepted |
| [0011](0011-caves-are-authored-volumes.md) | Caves are authored volumes, not a density field | Accepted |
| [0012](0012-a-ship-is-earned-and-carries-its-own-hold.md) | A ship is earned, summoned, and carries its own hold | Accepted |
| [0013](0013-terrain-is-a-function-everything-else-collides.md) | Terrain stays a function; everything else gets collision primitives | Accepted |
| [0014](0014-capacity-is-volume-and-it-binds-everywhere.md) | Capacity is volume, enforced on every route into an inventory | Accepted |
| [0015](0015-every-weapon-is-a-skill.md) | Every weapon is a 0–99 skill with two trees; XP shared 80/20 within family and type | Accepted |
| [0016](0016-death-costs-materials-and-gear-wears.md) | Death costs the materials you carry; gear and ships are kept, and wear | Accepted |
| [0017](0017-the-scale-of-health-damage-and-stamina.md) | The scale of health, damage and stamina | Accepted |
| [0018](0018-the-game-server-owns-the-fight.md) | The game server owns the fight; the backend owns what it costs | Accepted |
| [0019](0019-abilities-use-the-gameplay-ability-system.md) | Abilities use Unreal's Gameplay Ability System; the fight's health stays where 0018 put it | Accepted |

## When to write one

Write an ADR when a decision is hard to reverse *and* someone could reasonably have
chosen differently. Coordinate systems, currency representation, and server topology
qualify. Naming conventions and library choices usually do not.

Do not edit an accepted ADR's decision. Supersede it with a new one and mark the old
`Superseded by ADR-NNNN`, so the history of the reasoning survives.
