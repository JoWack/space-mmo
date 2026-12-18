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

	/** What a target takes while nothing on them changes it, and while marked by Pinpoint (task 233), in percent. */
	static constexpr int32 UnchangedTakenPercent = 100;
	static constexpr int32 MarkedTakenPercent = 115;

	/**
	 * A hit's damage: the weapon's, times its zone's and its facing's multipliers and what the target takes, rounded
	 * half up once, at the end.
	 *
	 * C# throws on a negative weapon damage; a game server should not fall over on bad content, so this reports it
	 * and does no damage.
	 */
	static int32 Damage(
		int32 WeaponDamage, EBackendHitZone Zone, EBackendHitFacing Facing, int32 TakenPercent = UnchangedTakenPercent);
};

/** One side of a hit, as the game server holds it while the character is in its world (ADR-0018, task 205). */
struct FSpaceMMOFighter
{
	int32 CharacterId = 0;
	EBackendFaction Faction = EBackendFaction::A;
	bool bProtected = false;

	/** Health now, regeneration included. */
	int32 Health = 0;

	/** Whether Weapon 1 holds something that fires, and what it does. */
	bool bHasWeapon = false;
	int32 WeaponDamage = 0;

	/** What effects on them make of every hit they take (ADR-0019 point 4): 115 while marked. */
	int32 TakenPercent = FSpaceMMOHits::UnchangedTakenPercent;
};

/** What the game server decided a hit did. */
struct FSpaceMMOJudgedHit
{
	/**
	 * Empty for a hit that landed; otherwise the API's own word for why not, so the shooter's screen says the same
	 * whichever decided: self, attacker_dead, target_dead, no_weapon, no_rules or not_allowed.
	 */
	FString Refusal;

	/** What it took off: never more than the target had, which is what its XP is paid on. */
	int32 Damage = 0;

	int32 TargetHealthAfter = 0;

	bool bKilled = false;

	bool Landed() const { return Refusal.IsEmpty(); }
};

/**
 * A hit, judged where the fight is (ADR-0018 point 1, task 205): what `CombatService.HitAsync` decides in its
 * transaction, from what the game server holds instead of what it reads. The refusals are asked in the API's order,
 * so the same hit is refused for the same reason on either path.
 */
struct SPACEMMOBACKEND_API FSpaceMMOFight
{
	/**
	 * @param Space    Null before the rules have arrived: every hit is then refused as no_rules, as the API refuses one.
	 * @param Position Where the shot was fired from, which decides which region's rules apply.
	 * @param TargetAttackedAttackerAt When the target last attacked the attacker, for an answer (ADR-0009).
	 */
	static FSpaceMMOJudgedHit Judge(
		const FSpaceMMOFighter& Attacker,
		const FSpaceMMOFighter& Target,
		const FSpaceMMOFactionSpace* Space,
		const FSystemCoordinate& Position,
		EBackendHitZone Zone,
		EBackendHitFacing Facing,
		const TOptional<FDateTime>& TargetAttackedAttackerAt,
		const FDateTime& Now);

	/**
	 * Whether the attacker may hurt the target here at all, whatever the hit: Judge's question of the rules, alone
	 * (task 218). Someone this is false for does not stop the attacker's shot.
	 */
	static bool MayHurt(
		const FSpaceMMOFighter& Attacker,
		const FSpaceMMOFighter& Target,
		const FSpaceMMOFactionSpace& Space,
		const FSystemCoordinate& Position,
		const TOptional<FDateTime>& TargetAttackedAttackerAt,
		const FDateTime& Now);

	/** The faction space as /combat/rules serves it: C#'s FactionSpace.FromContent, field for field. */
	static FSpaceMMOFactionSpace SpaceFromRules(const FBackendCombatRules& Rules);
};
