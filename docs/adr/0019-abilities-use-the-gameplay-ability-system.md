# ADR-0019 — Abilities use Unreal's Gameplay Ability System; the fight's health stays where ADR-0018 put it

**Status:** Accepted · 2026-12-18 · GAS chosen by Joe ("Go with GAS", 18 December, against an ability component of our
own); the details below were drafted by Claude and accepted by Joe as written the same day ("I accept ADR-0019").

## Context

Task 231's order puts an ability system second, after heat and the heavy attack (task 232, built). Everything after
it leans on it: spending points, the skill tree and ability bar screens, and the first three actives on Q, R and F.

The Laser Rifle's draft trees ([weapons/laser-rifle.md](../weapons/laser-rifle.md)) are mostly **timed effects on
people**: Pinpoint's mark (+15% damage taken, 6 s), Disruptor's interrupt and 30% slow, Snare's root, Scorch's burn
stacking three times, Steady stance (no movement, no heat), Braced (-20% damage taken), Thermal shield, and cooldowns
that other things shorten (Recycle, Shared aim) or lengthen (Feedback). Six actives, eight passives, two capstones per
weapon, and every later weapon brings its own.

**Unreal's standard for this is the Gameplay Ability System** (the engine's `GameplayAbilities` plugin, present in
this engine's source). Abilities, their cooldowns and costs, timed and stacking effects, and gameplay tags for states
("marked", "rooted", "in stance") are what it is for, with activation predicted on the owner's machine and decided on
the server. Epic's own games use it, and it is what an Unreal developer joining the project would expect to find.

**What it meets here** is a fight already built without it, and working:

- The combat component (`USpaceMMOCombatComponent`) holds health, the weapon, heat (`FSpaceMMOHeat`) and the heavy
  attack's charge (`FSpaceMMOCharge`) on the game server, and judges every hit there (ADR-0018). The rules for who may
  hurt whom, and for damage, are a C++ port kept equal to the C# reference by shared cases (ADR-0018 point 6,
  task 204).
- Movement is our own walk model (`FCharacterWalkModel`), stepped by the server and predicted by the owner, with the
  dodge in it. GAS's movement prediction is written for Unreal's `CharacterMovementComponent`, which this project
  does not use.
- **The character pawn is destroyed when its player boards a ship** (`SpaceMMOCharacterPawn.cpp`, after `Possess`),
  and a new one is made when they step out. Anything kept on the pawn starts again.

## Decision

### 1. GAS for abilities, cooldowns and effects

Every active is a `UGameplayAbility`. Its cooldown is a `GameplayEffect` with a duration and a cooldown tag, which is
what the ability bar's sweep and seconds read. Every timed or stacking state (a mark, a slow, a root, a burn, a stance,
a damage reduction) is a `GameplayEffect` granting a tag, with its numbers in the effect. Passives are effects with no
end, applied while the node is taken. States the game already has and that abilities ask about (charging, dodging,
overheated, dead) are given as loose tags by the code that owns them, so an ability can be blocked by them without
reaching into that code.

### 2. The ability system component lives on the player state

A new `ASpaceMMOPlayerState` holds the `UAbilitySystemComponent` for every player, with the character pawn as its
avatar, as GAS's documentation and Epic's sample Lyra do for any game whose pawns come and go. So boarding a ship and
stepping out cannot reset a cooldown, and an effect on someone outlives the pawn they had when it landed. Abilities
refuse to activate without a walking character as the avatar (a ship's pilot has none). Creatures, which are never
re-made, get a component on the creature actor, and only when the first effect needs to land on one.

Replication as GAS recommends: **Mixed** for players (the owner gets its own effects in full, others only the tags
and cues they need to draw), **Minimal** for creatures.

### 3. ADR-0018 holds: the server decides

Activation is predicted on the owner's machine, GAS's standard **LocalPredicted** policy, so a key press shows its
cooldown and its first frames at once, as a bolt is drawn on the click (task 198). Everything that hurts, moves or
changes someone else is done on the server alone, by the server's own trace, as every hit is now. A prediction the
server refuses is rolled back by GAS, as a refused shot is today.

### 4. Health, heat, the charge, the dodge and movement stay where they are

This is the departure from the textbook, said plainly: **in a pure GAS game, health is an attribute and damage is an
execution calculation.** Here, for now, they are not.

- **An ability's damage goes through the same hit judgement as a bolt**, the combat component's: who may hurt whom
  (ADR-0008, 0009), zones and facing (ADR-0017), the log, and the fight reports (ADR-0018). One place decides damage.
- **Effects that change damage are read by that judgement**, from the target's and the attacker's tags (a mark, a
  stance's reduction, a shield), as multipliers in the rule. They are added to the shared C++ and C# cases as they are
  built, as every rule in it was.
- **Effects that change movement** (a slow, a root, a stance that ends on moving) reach the walk model as a speed
  factor and a flag in the state the server steps and the owner predicts, as the dodge does. GAS does not move anyone.
- **Heat and the charge stay the combat component's**; abilities read and change them through it (Vent dumps the heat,
  Killshot asks whether the beam was at full).

Moving health into an attribute set, with damage as an execution calculation, is left open: a later ADR, if keeping the
two apart costs more than it saves.

### 5. Points and the three equipped are the API's

Which nodes a character has taken in each weapon's trees, and which three actives are on Q, R and F, outlive the fight,
so the API owns them (ADR-0018's table), validates every spend (20 points, a capstone after 10 in its tree, an upgrade
after its active), and keeps the reset: free through weapon level 20, then credits rising with the level, for Joe to
tune (task 231). The game server reads them with the weapon, as it reads the heavy attack today, and grants the
abilities and the passives' effects when they change. It never decides a spend.

### 6. One ability first, end to end

Before the rest: **Pinpoint**, the Marksman's first active. An instant full-charge Focused beam that marks its target for
6 s, the mark making them take 15% more damage from everyone, on a 12 s cooldown. It exercises a key on the ability
bar, a predicted activation, a cooldown effect the bar draws, damage through the existing beam and hit judgement, an
effect with a duration on someone else, and a damage multiplier read by the rule. Played in a fight before the other
two are begun. (Vent was named first in conversation; it also needs an area and a knockback in the walk model, which
makes it a worse first test of GAS and a good second.)

## Consequences

Positive:

- **The standard, with its documentation and its tooling**: the ability debugger (`showdebug abilitysystem`), gameplay
  tags, cues for effects' visuals, and an answer to most questions on the internet.
- **Every effect in the draft trees is data in one kind of object**, not a feature each: a new weapon's tree is mostly
  effects and abilities, not new systems.
- **Prediction and rollback of activation and cooldowns come with it.**

Negative:

- **Two homes for fight state**: health, heat and the charge in the combat component; cooldowns and effects in the
  ability system. Every ability that touches both needs both, and a reader has two places to look. This is the price of
  not rewriting a working fight at the same time as adding to it.
- **A new player state, and a new place for a character's state to live** while the pawn comes and goes. Anything else
  that should survive boarding has a home now; anything that should not must be cleared there.
- **The walk model has to learn movement effects** itself, with prediction, since GAS's own is for a component this
  project does not use.
- **GAS is large and opinionated.** Its plugin and its patterns (specs, handles, tasks, cues, attribute sets) are a lot
  to learn for one solo project, and its prediction has known rough edges (effects removed in prediction, for one).
- **The API's old judging path does not know effects.** Until task 207 retires `POST /combat/hits`, a fight run with
  `ServerDecides 0` ignores marks and reductions. That path exists only to be compared against.

## Alternatives considered

- **An ability component of our own**, cooldowns as end times on the server's clock as heat is. Smaller, and consistent
  with what exists. Rejected by Joe: every effect in the trees would be built by hand, one at a time, and in the end it
  would be GameplayEffects built worse.
- **GAS entire, health as an attribute, now.** The textbook. Rejected for now, not for good: it rewrites the working
  fight, its reports and its shared cases with the C# reference at the same time as building abilities, and two large
  changes at once are how a fight that works stops working with nobody sure which change did it.
- **The ability system component on the character pawn.** Simpler, and wrong here: boarding a ship destroys the pawn,
  so stepping out of a ship would reset every cooldown.
