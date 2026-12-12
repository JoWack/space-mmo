#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMOCreatureActor.generated.h"

class ASpaceMMOPlanetActor;
class UAnimSequence;
class USkeletalMeshComponent;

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
 * Not yet: anything to fight (218), anything to collide with, and relevancy by distance -- every client is sent every
 * creature, which is right for a handful and wrong for hundreds.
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

	virtual void BeginPlay() override;

	virtual void Tick(float DeltaSeconds) override;

protected:
	UFUNCTION()
	void OnRep_Asset();

private:
	/** Server: one step of its brain, from the players on its body. */
	void ThinkOnServer(double DeltaSeconds);

	/** Every machine that draws: eases what is drawn toward what the server said, and puts it on the ground. */
	void Draw(double DeltaSeconds);

	/** The planet it stands on here, by body key; null until this machine has made it. */
	const ASpaceMMOPlanetActor* FindPlanet();

	/** Its gait's clip, when that has changed. */
	void PlayGait();

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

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

	FString Clip;

	/** The gait whose clip is playing, so a change of gait is what changes the clip. */
	uint8 PlayedGait = 0xFF;

	/** Seconds until a clip that plays once hands back to its gait's; zero when nothing is pending. */
	float SecondsToGait = 0.0f;

	/** What is drawn, eased toward Direction and Heading. */
	FVector DrawnDirection = FVector::ZeroVector;
	FVector DrawnHeading = FVector::ForwardVector;

	TWeakObjectPtr<const ASpaceMMOPlanetActor> Planet;

	/** Server only: who it is and how it thinks. */
	FBackendCreatureKind Kind;
	FCreatureZoneShape Zone;
	FString ZoneKey;
	int32 Index = 0;
	FCreatureMind Mind;
	FRandomStream Random;
};
