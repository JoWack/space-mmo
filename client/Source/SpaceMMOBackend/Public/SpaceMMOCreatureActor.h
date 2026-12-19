#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMOCreatureActor.generated.h"

class APawn;
class ASpaceMMOPlanetActor;
class UAnimSequence;
class USkeletalMeshComponent;
class USpaceMMOAbilitySystemComponent;
class USpaceMMOCombatComponent;

/**
 * Where a creature can be shot (task 218): a capsule lying along it, nose to rump, in metres from its feet along the
 * way it faces. Its tail is left out: a shot through a tail is a miss everyone would forgive.
 */
struct FCreatureShotShape
{
	/** How far behind its feet the capsule's axis starts, and how far in front it ends. */
	double BackMetres = 0.0;
	double FrontMetres = 0.0;

	/** How high the axis runs above the ground. */
	double HeightMetres = 0.0;

	double RadiusMetres = 0.0;
};

/** What a hit on a creature did (task 218). */
struct FCreatureHitResult
{
	/** What it took off: never more than the creature had. */
	int32 Dealt = 0;

	int32 HealthAfter = 0;

	bool bKilled = false;
};

/**
 * A creature on a planet's surface (tasks 216, 217).
 *
 * <para>
 * <strong>The game server's, and replicated.</strong> The server spawns it in its zone (USpaceMMOCreatureSubsystem) and
 * steps its brain (FCreatureBrain) from where the players are. What crosses the wire is which body it is on, where on
 * that body as a direction from the centre, which way it faces and its gait; every machine puts it on its own ground
 * from its own terrain and render origin, as a loot crate is placed, so the actor's own movement never replicates.
 * Nothing about it is stored: a creature's place and temper are never in the database (capital.md, ADR-0018).
 * </para>
 * <para>
 * Its assets are found by name: /Game/Creatures/&lt;Asset&gt;/SK_&lt;Asset&gt; and anim_&lt;Asset&gt;_&lt;Clip&gt;, as
 * tools/creatures/ue_import_predator.py makes them. A dedicated server loads none of them.
 * </para>
 * <para>
 * <strong>Fighting it (task 218).</strong> Its health is the game server's and replicated, for the bar over it. Shots
 * meet it by FCreatureShotShape, a capsule worked out from where the server says it stands, as a character's is; it
 * is angry at whoever has hurt it most (FCreatureWounds), attacks at arm's length with its kind's attack, and its blows
 * land when the clip says they do (ClipBlowSeconds). Killed, it falls and stays CorpseSeconds, then is gone until its
 * kind's respawn time, when it stands up whole somewhere in its zone; its kill goes in the fight report, which pays
 * everyone who hurt it. Running home on its leash makes it whole again and forgets who hurt it.
 * </para>
 * <para>
 * Not yet: its other attacks, its weak point and going dark (218's second piece), the body to gather from (its third),
 * anything to collide with, and relevancy by distance -- every client is sent every creature, which is right for a
 * handful and wrong for hundreds.
 * </para>
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOCreatureActor : public AActor
{
	GENERATED_BODY()

public:
	ASpaceMMOCreatureActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Server: what it is, where it lives and where it starts. Call before FinishSpawning.
	 *
	 * @param Index Which of its zone's creatures it is, for the log.
	 * @param Seed  Its own random stream, so two in one zone do not stroll in step.
	 */
	void StartOnServer(const FBackendCreatureKind& Kind, const FBackendCreatureZone& Zone, int32 Index,
		const FVector& Start, int32 Seed);

	/**
	 * Loads the mesh for an asset folder and turns it so its head lies along the actor's +X. Measured off its own
	 * skeleton, from the tail's tip to the head, rather than assumed from how Blender's exporter and Unreal's importer
	 * happened to agree on axes. Nothing on a dedicated server, which draws nothing.
	 */
	void UseMesh(const FString& InAsset);

	/**
	 * Plays a clip by name. Idle, Walk and Run loop; the attacks and Hurt play once and go back to Idle; Die plays once
	 * and holds its last frame. False, and nothing changes, when there is no such clip.
	 *
	 * Its gait chooses Idle, Walk or Run by itself; this is for looking at the others (SpaceMMO.Creature.Play), until
	 * 218 has it attack.
	 */
	bool Play(const FString& Clip);

	/** The asset folder, e.g. RooftopPredator: what the playtest driver calls it. */
	const FString& GetKind() const { return Asset; }

	const FString& GetClip() const { return Clip; }

	const FString& GetBodyKey() const { return BodyKey; }

	/** Where it stands, as the server last said: a unit direction from the body's centre. */
	const FVector& GetDirection() const { return Direction; }

	ECreatureGait GetGait() const { return static_cast<ECreatureGait>(Gait); }

	/** The drawn body, turned within the actor so that the mesh's head lies along the actor's +X. */
	USkeletalMeshComponent* GetBody() const { return Body; }

	/** How fast it is drawn moving along the ground, smoothed: what its Walk or Run clip is played to match. */
	double GetDrawnMetresPerSecond() const { return DrawnMetresPerSecond; }

	/** The rate its clip is playing at: 1 for anything but a gait that travels. */
	float GetPlayRate() const { return PlayRate; }

	/**
	 * The ground speed a clip was made for, in metres per second: a paw on the ground slides back at exactly this, so
	 * played at it the feet do not slide. Zero for a clip that does not travel, and for an asset nobody has listed.
	 *
	 * These are the numbers the clips were authored with (tools/creatures/predator_animate.py's CLIPS), copied, and
	 * SpaceMMO.Creature.ClipSpeedsAreTheAuthoredOnes reads that file to keep them so.
	 */
	static double ClipMetresPerSecond(const FString& Asset, const FString& Clip);

	/**
	 * The rate to play a clip at, moving at a given speed: the speed over the one the clip was made for, so a Predator
	 * running at 8 m/s plays a 6 m/s Run a third faster and one keeping pace with a walking player at 6 plays it as
	 * made. The standard speed-matched playback of a locomotion cycle, kept between MinPlayRate and MaxPlayRate so a
	 * creature just setting off is not drawn frozen mid-stride. 1 for a clip that does not travel.
	 */
	static float GaitPlayRate(const FString& Asset, const FString& Clip, double MetresPerSecond);

	static constexpr float MinPlayRate = 0.5f;
	static constexpr float MaxPlayRate = 2.0f;

	/**
	 * A clip's length, and when into it each blow lands, in seconds: the numbers the clips were authored with
	 * (tools/creatures/predator_animate.py's CLIPS, Rake's hit_left and hit_right), copied, and
	 * SpaceMMO.Creature.ClipTimesAreTheAuthoredOnes reads that file to keep them so. Zero and none for a clip nobody has
	 * listed.
	 */
	static double ClipSeconds(const FString& Asset, const FString& Clip);
	static TArray<double> ClipBlowSeconds(const FString& Asset, const FString& Clip);

	/** Where a kind of creature can be shot; false for an asset nobody has measured. */
	static bool ShotShapeOf(const FString& Asset, FCreatureShotShape& Out);

	/** How long a killed creature lies where it fell before it is gone. Until 218's third piece makes it gatherable. */
	static constexpr double CorpseSeconds = 60.0;

	/**
	 * Its capsule now, in system kilometres, from where the server last said it stands: the same answer on the server,
	 * which judges a shot, and on a client, which aims and draws its own bolt. False while it is dead, or before this
	 * machine has its planet.
	 */
	bool ShotCapsule(FVector& OutBackKilometres, FVector& OutFrontKilometres, double& OutRadiusMetres);

	/** Server: a hit from a character. Dead, it takes nothing. */
	FCreatureHitResult TakeHit(const USpaceMMOCombatComponent& From, int32 Damage);

	/**
	 * Server: throws it back along the ground (task 231), as a character is thrown (FCharacterWalkModel::ShoveDistance):
	 * until it has come to rest it neither moves itself nor begins an attack. One under way goes on, from wherever that
	 * leaves it.
	 */
	void Shove(const FVector& Way, double Metres);
	bool IsShoved() const { return ShoveMetres > 0.0; }

	/**
	 * Server: stops a blow it has begun and not yet landed (task 231): it flinches instead, and waits its usual time to
	 * attack again. False, and nothing done, with no blow on its way.
	 */
	bool Interrupt();

#if WITH_DEV_AUTOMATION_TESTS
	/** For the tests: a blow begun, due this long from now, and how many are. */
	void BeginBlowForTest(const double Seconds) { BlowsDue = {Seconds}; }
	int32 GetBlowsDueForTest() const { return BlowsDue.Num(); }
#endif

	bool IsDead() const { return bDead; }
	int32 GetHealth() const { return Health; }
	int32 GetMaxHealth() const { return MaxHealth; }

	/** What players are shown, e.g. Rooftop Predator. */
	const FString& GetDisplayName() const { return DisplayName; }

	/** Its kind's key, e.g. creature_rooftop_predator: what the fight report names it by. Server only. */
	const FString& GetKindKey() const { return Kind.Key; }

	/** Whom it is chasing, if anyone: replicated, so a client can tell it is after them. */
	APawn* GetQuarry() const { return Quarry; }

	virtual void BeginPlay() override;

	virtual void Tick(float DeltaSeconds) override;

	/** The planet it stands on here, by body key; null until this machine has made it. */
	const ASpaceMMOPlanetActor* FindPlanet();

protected:
	UFUNCTION()
	void OnRep_Asset();

	UFUNCTION()
	void OnRep_Dead();

	/** An attack's clip, on every machine that draws: what it plays is not otherwise replicated. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlay(const FString& InClip);

private:
	/** Server: one step of its brain, from the players on its body. */
	void ThinkOnServer(double DeltaSeconds);

	/** Every machine that draws: eases what is drawn toward what the server said, and puts it on the ground. */
	void Draw(double DeltaSeconds);

	/** Its gait's clip, when that has changed. */
	void PlayGait();

	/** Server: its blows that are due, on whoever it attacked, if they are still in reach. */
	void LandBlows(double DeltaSeconds, const TMap<uint32, class ASpaceMMOCharacterPawn*>& Pawns, double RadiusMetres);

	/** Server: whole again somewhere in its zone, a respawn time after it was killed. */
	void Revive(double RadiusMetres);

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	/** The effects on it (ADR-0019): so far only a mark. It has no abilities; its attacks are its brain's. */
	UPROPERTY()
	TObjectPtr<USpaceMMOAbilitySystemComponent> Effects;

	/** The arcs over it on this machine, while it is slowed (task 231). */
	TWeakObjectPtr<class ASpaceMMOShockActor> ShockLook;

	UPROPERTY(ReplicatedUsing = OnRep_Asset)
	FString Asset;

	UPROPERTY(Replicated)
	FString BodyKey;

	/** Where it stands and which way it faces: unit vectors, exact on the wire (FVector replicates as doubles). */
	UPROPERTY(Replicated)
	FVector Direction = FVector::UpVector;

	UPROPERTY(Replicated)
	FVector Heading = FVector::ForwardVector;

	/** ECreatureGait. */
	UPROPERTY(Replicated)
	uint8 Gait = 0;

	UPROPERTY(Replicated)
	FString DisplayName;

	UPROPERTY(Replicated)
	int32 Health = 0;

	UPROPERTY(Replicated)
	int32 MaxHealth = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Dead)
	bool bDead = false;

	/** Dead long enough to be gone from sight, until it comes back. */
	UPROPERTY(Replicated)
	bool bGone = false;

	UPROPERTY(Replicated)
	TObjectPtr<APawn> Quarry;

	FString Clip;

	/** The gait whose clip is playing, so a change of gait is what changes the clip. */
	uint8 PlayedGait = 0xFF;

	/** Seconds until a clip that plays once hands back to its gait's; zero when nothing is pending. */
	float SecondsToGait = 0.0f;

	/** What is drawn, eased toward Direction and Heading. */
	FVector DrawnDirection = FVector::ZeroVector;
	FVector DrawnHeading = FVector::ForwardVector;

	/** How fast what is drawn moves along the ground, smoothed, and the rate that sets its gait's clip playing at. */
	double DrawnMetresPerSecond = 0.0;
	float PlayRate = 1.0f;

	TWeakObjectPtr<const ASpaceMMOPlanetActor> Planet;

	/** Server only: who it is and how it thinks. */
	FBackendCreatureKind Kind;
	FCreatureZoneShape Zone;
	FString ZoneKey;
	int32 Index = 0;
	FCreatureMind Mind;
	FRandomStream Random;

	FCreatureWounds Wounds;

	/** Server: a shove under way -- which way, how far in all (nothing for none), for how long so far, and from where. */
	FVector ShoveWay = FVector::ZeroVector;
	double ShoveMetres = 0.0;
	double ShoveSeconds = 0.0;
	FVector ShovedFrom = FVector::UpVector;

	/** Server: carries it on from where it stood before its own step, which the shove takes the place of. */
	void CarryShove(const FVector& Stood, double DeltaSeconds, double RadiusMetres);

	/** Seconds since it was killed. */
	double SecondsDead = 0.0;

	/** Seconds until each blow of the attack under way lands, and on whom: a sighting id. */
	TArray<double> BlowsDue;
	uint32 BlowsOn = 0;
};
