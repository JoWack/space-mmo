#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "SpaceMMOBackendTypes.h"

/**
 * What a creature is doing (task 216). The rules are docs/worlds/capital.md's, agreed by Joe on 12 December.
 */
enum class ECreatureMode : uint8
{
	/** Standing about between strolls. */
	Pause = 0,

	/** Walking to a spot in its zone. */
	Wander = 1,

	/** Running at the player it noticed, and standing over them once it is there. Hostile only. */
	Chase = 2,

	/** Running from whoever came near. Skittish only. */
	Flee = 3,

	/**
	 * Gave up: running home, noticing nobody, whole again when it gets there. The leash. Home is within a body's length
	 * of its zone's centre, since two cannot both stand on the one point.
	 */
	Return = 4,
};

/** How it is moving, which is what decides the clip: Idle, Walk or Run. Replicated; append, never reorder. */
enum class ECreatureGait : uint8
{
	Still = 0,
	Walk = 1,
	Run = 2,
};

/** Its zone: a circle on the ground. */
struct FCreatureZoneShape
{
	/** The centre, a unit direction from the body's centre. Also where it runs home to. */
	FVector Centre = FVector::UpVector;

	double RadiusMetres = 0.0;
};

/** One player it might see, on the same body. */
struct FCreatureSighting
{
	/** Anything that tells players apart from one tick to the next. */
	uint32 Id = 0;

	/** Where they stand, a unit direction from the body's centre. */
	FVector Direction = FVector::UpVector;
};

/** Everything that changes as a creature lives. The game server's; nothing of it is stored. */
struct FCreatureMind
{
	/** Where it stands, a unit direction from the body's centre. */
	FVector Direction = FVector::UpVector;

	/** Which way it faces, along the ground: a unit vector perpendicular to Direction. */
	FVector Heading = FVector::ForwardVector;

	ECreatureMode Mode = ECreatureMode::Pause;
	ECreatureGait Gait = ECreatureGait::Still;

	/**
	 * Pausing: how long before it strolls again. Strolling or going home: how long before it stops trying, the stuck
	 * timer -- another creature standing on the way, or on the spot itself, would otherwise keep it walking in place.
	 */
	double SecondsLeft = 0.0;

	/** Wandering: where this stroll ends. */
	FVector Goal = FVector::UpVector;

	/** Where in its zone it is making for, a stroll at a time; a new one once it is reached. */
	FVector Destination = FVector::UpVector;

	bool bHasDestination = false;

	/** Chasing or fleeing: whom. */
	uint32 TargetId = 0;

	/**
	 * Chasing: how long it has had next to nothing to do (SettleBelowMetresPerSecond), so a frame without a step does
	 * not stand it still, and a player's creep does not keep it running.
	 */
	double SecondsUnmoved = 0.0;

	/**
	 * Whom it is angry at (task 218): whoever has hurt it most of those it can see, 0 for nobody. Set by whoever holds
	 * its wounds (FCreatureWounds) before each step; the brain goes for them, whatever its temper but skittish, which
	 * runs from them instead.
	 */
	uint32 AngryAt = 0;

	/** Chasing: seconds until it may attack again. */
	double SecondsToAttack = 0.0;

	/**
	 * Attacking: seconds it stands its ground for, facing its quarry, while the attack's clip plays. Set by whoever
	 * knows the clip, on an Attack event: a creature that ran on through its claws would slide.
	 */
	double SecondsHeld = 0.0;
};

/** What changed in a step, for the log: the transitions are what a playtest checks and what a puzzle is read from. */
enum class ECreatureEvent : uint8
{
	None,
	Noticed,
	Startled,
	GaveUp,
	LostThem,
	Home,

	/** Hurt, and going for whoever did it (218). */
	Angered,

	/** In reach of its quarry with its attack ready: play the attack, and land its blows. */
	Attack,
};

/**
 * What has hurt a creature since it was last whole (task 218): whom it is angry at, and whom its kill pays. Pure, so the
 * rules are tested without a world.
 */
struct SPACEMMOBACKEND_API FCreatureWounds
{
	struct FWound
	{
		/** The sighting id: what tells players apart to the brain. */
		uint32 Id = 0;

		int32 CharacterId = 0;

		/** The weapon skill they last hurt it with: the one its kill pays. */
		FString WeaponSkillKey;

		int32 Damage = 0;
	};

	TArray<FWound> Wounds;

	void Add(uint32 Id, int32 CharacterId, const FString& WeaponSkillKey, int32 Damage);

	/** Whoever has hurt it most among those it can see; 0 when none of them has. Ties go to whoever hurt it first. */
	uint32 Angriest(TConstArrayView<FCreatureSighting> Sightings) const;

	/** Everyone who hurt it, once each, whatever they did after: whom its kill pays. */
	TArray<FBackendFightReportPayee> Payees() const;

	void Forget() { Wounds.Reset(); }
};

/**
 * How a creature behaves, as a pure function (task 216): the game server steps it, and the tests drive it with no
 * world at all, as the walk and flight models are.
 *
 * Everything is on a sphere of the body's drawn radius: positions are directions from its centre and distances are
 * along its ground, so a zone is the same size whatever the body. Height is the terrain function's, which every
 * machine evaluates for itself when it draws the creature.
 *
 * Not yet: its kind nearby joining in when one is hurt (capital.md's neutral rule), and steering round things. Zones go
 * on open ground, as capital.md says; there is no navigation mesh and cannot be one, because the ground is a function.
 */
struct SPACEMMOBACKEND_API FCreatureBrain
{
	/** How close a chasing creature comes: arm's length, where its attack reaches. */
	static constexpr double ArmsLengthMetres = 2.5;

	/**
	 * How near its quarry must be for it to start an attack (218): arm's length and the margin it stands within before
	 * running again. A blow lands on whoever is within BlowReachMetres when it falls, so stepping back is not a dodge,
	 * and a roll is.
	 */
	static constexpr double AttackReachMetres = 3.5;
	static constexpr double BlowReachMetres = 4.0;

	/**
	 * A creature standing at arm's length runs again only once its quarry is this much further away, and stands only
	 * once it has not needed to move for SettleSeconds: the start and stop thresholds of an acceptance radius, kept
	 * apart. With one threshold, a player walking away from a Predator -- 6 m/s each, so it trails at exactly arm's
	 * length -- had it arriving and not arriving on alternate frames, swapping Run and Idle up to sixty times a second.
	 */
	static constexpr double RejoinMetres = 1.0;
	static constexpr double SettleSeconds = 0.3;

	/**
	 * Slower than this, following counts as having nothing to do. A player's character creeps a centimetre or three a
	 * second after its keys are released, and with "moved at all" as the test -- 0.1 mm a tick -- a Predator following
	 * that creep never settled and ran on the spot beside a standing player for over a minute (the playtester, 12
	 * December).
	 */
	static constexpr double SettleBelowMetresPerSecond = 0.25;

	/** How long it stands about between strolls. */
	static constexpr double PauseMinSeconds = 3.0;
	static constexpr double PauseMaxSeconds = 8.0;

	/**
	 * The longest stroll, in metres. It makes for a random point in its zone a stroll at a time, pausing between, so it
	 * mills about rather than marching across a 120 m zone for two minutes without stopping (the first test had it
	 * walking 96% of the time) -- and still reaches every part of it, which a new point every stroll did not (the next
	 * had it dithering within 56 m of the middle).
	 */
	static constexpr double LongestStrollMetres = 20.0;

	/**
	 * How far apart creatures keep, centre to centre: the Predator is 2.7 m long. Without it, two chasing one player
	 * close on the same line and two going home end on the same point, and run as one, two meshes in one place: the
	 * first playtest with two had them give up, and get home, in the same millisecond.
	 */
	static constexpr double PersonalSpaceMetres = 3.0;

	/** A skittish creature keeps running until whoever startled it is this many times its notice distance away. */
	static constexpr double FleeUntilNoticeMultiple = 1.5;

	/**
	 * Advances one step.
	 *
	 * @param Sightings Every player on this body it could notice, wherever they are: it decides who is near.
	 * @param Kin       Where every other creature on this body stands, so it keeps out of their space.
	 * @return What changed, if anything did.
	 */
	static ECreatureEvent Step(
		FCreatureMind& Mind,
		const FCreatureZoneShape& Zone,
		const FBackendCreatureKind& Kind,
		double BodyRadiusMetres,
		TConstArrayView<FCreatureSighting> Sightings,
		TConstArrayView<FVector> Kin,
		FRandomStream& Random,
		double DeltaSeconds);

	/**
	 * Steps out of any other creature's space, no faster than it can run: separation, the oldest of the steering rules.
	 * Two on exactly one spot part along the way it faces.
	 */
	static void KeepApart(FCreatureMind& Mind, TConstArrayView<FVector> Kin, double MetresPerSecond,
		double BodyRadiusMetres, double DeltaSeconds);

	/** How far apart two directions are along the ground, in metres. */
	static double GroundMetres(const FVector& A, const FVector& B, double BodyRadiusMetres);

	/** The unit tangent at From pointing along the ground toward To; zero when they coincide or are opposite. */
	static FVector TangentToward(const FVector& From, const FVector& To);

	/** From, moved Metres along the ground in the tangent direction Along. */
	static FVector MoveAlong(const FVector& From, const FVector& Along, double Metres, double BodyRadiusMetres);

	/** A random point in the zone, uniformly over its area. */
	static FVector PointInZone(const FCreatureZoneShape& Zone, double BodyRadiusMetres, FRandomStream& Random);

	/** How far from home it may be before it gives up: its zone, and its chase past the zone's edge. */
	static double LeashMetres(const FCreatureZoneShape& Zone, const FBackendCreatureKind& Kind)
	{
		return Zone.RadiusMetres + Kind.ChaseMetres;
	}

private:
	/** What it does, before it keeps out of the others' way. */
	static ECreatureEvent Decide(FCreatureMind& Mind, const FCreatureZoneShape& Zone, const FBackendCreatureKind& Kind,
		double BodyRadiusMetres, TConstArrayView<FCreatureSighting> Sightings, FRandomStream& Random, double DeltaSeconds);
};
