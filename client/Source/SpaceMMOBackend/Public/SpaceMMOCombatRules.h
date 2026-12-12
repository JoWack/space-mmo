#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "Misc/Timespan.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCoordinates.h"

/**
 * Who may attack whom, and what a hit does: the API's rules, ported so the game server can judge a fight within its
 * own tick (ADR-0018 point 6, task 204).
 *
 * **The C# stays the reference.** `Pvp.CanAttack`, `FactionSpace` and `Hits.Damage` in `services/SpaceMMO.Domain/
 * Combat` are where these rules are designed and argued, and their comments say why each one is the way it is. This is
 * a translation, line for line where it can be. The C# suite writes `Tests/Cases/CombatRules.json` from the real faction
 * space and its own answers, and `SpaceMMO.Combat.RulesAgreeWithTheServer` reads it and must give the same answer to
 * every case, so neither copy can change without a test going red.
 *
 * Pure functions over values the caller gathers, as in C#: nothing here looks anything up.
 */

/** Which of the system's three regions a point falls in (ADR-0008). C#'s `PvpZone`; append, never reorder. */
enum class ESpaceMMOPvpZone : uint8
{
	/** Within the safe radius of the Capital. No PvP at all. */
	Anchorage = 0,

	/** The contested ring around the Capital, hot for both factions. */
	Approach = 1,

	/** Everything further out, which belongs to one faction or the other. */
	FactionSpace = 2,
};

/** The shape of the system's PvP rules, from content (`factionSpace` in `data/universe/origin.json`). C#'s `FactionSpace`. */
struct SPACEMMOBACKEND_API FSpaceMMOFactionSpace
{
	/** Where the Capital is: the centre of both radii, and a point on the divide. */
	FSystemCoordinate Capital;

	/** No PvP within this distance of the Capital. */
	double SafeRadiusKilometres = 0.0;

	/** Contested out to this distance, then faction space beyond it. */
	double ContestedRadiusKilometres = 0.0;

	/** The direction Faction A's half lies in, from the Capital. A point exactly on the plane is Faction A's. */
	FVector FactionADirection = FVector::ZeroVector;

	/** How long after being attacked a victim may answer back. */
	FTimespan RetaliationWindow;

	/** Which region a point falls in. */
	ESpaceMMOPvpZone ZoneAt(const FSystemCoordinate& Position) const;

	/** Whose half of the system a point is in, ignoring the radii: the plane partitions everything. */
	EBackendFaction TerritoryAt(const FSystemCoordinate& Position) const;
};

/** Everything one attack needs to be judged, gathered by the caller. C#'s `AttackAttempt`. */
struct FSpaceMMOAttackAttempt
{
	EBackendFaction AttackerFaction = EBackendFaction::A;
	EBackendFaction TargetFaction = EBackendFaction::A;

	/** Where this is happening. Both are assumed to be in range. */
	FSystemCoordinate Position;

	/** Whether the target has not yet finished the `main_story` chain (ADR-0008). */
	bool bTargetIsProtected = false;

	/** When the target last attacked this attacker, if they have. Pairwise on purpose. */
	TOptional<FDateTime> TargetAttackedAttackerAt;

	/** The game server's clock, in UTC. Never a client's. */
	FDateTime Now;
};

/** Whether one character may shoot another, per ADR-0008 and ADR-0009. C#'s `Pvp`. */
struct SPACEMMOBACKEND_API FSpaceMMOPvp
{
	/** Whether the attack is legal. */
	static bool CanAttack(const FSpaceMMOFactionSpace& Space, const FSpaceMMOAttackAttempt& Attempt);

	/** Whether the target attacked this attacker recently enough to be answered. A time in the future is not. */
	static bool WasProvoked(const FSpaceMMOFactionSpace& Space, const FSpaceMMOAttackAttempt& Attempt);
};

/** What a hit does before armour (ADR-0017). C#'s `Hits`. */
struct SPACEMMOBACKEND_API FSpaceMMOHits
{
	/** A zone's multiplier, in percent: head 150, body 100, legs 75. */
	static int32 ZonePercent(EBackendHitZone Zone);

	/** A facing's multiplier, in percent: 120 from behind, otherwise 100. */
	static int32 FacingPercent(EBackendHitFacing Facing);

	/**
	 * A hit's damage: the weapon's, times its zone's and its facing's multipliers, rounded half up.
	 *
	 * C# throws on a negative weapon damage; a game server should not fall over on bad content, so this reports it
	 * and does no damage.
	 */
	static int32 Damage(int32 WeaponDamage, EBackendHitZone Zone, EBackendHitFacing Facing);
};
