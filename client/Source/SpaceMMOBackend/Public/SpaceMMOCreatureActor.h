#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOPlanet.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMOCreatureActor.generated.h"

class UAnimSequence;
class USkeletalMeshComponent;

/**
 * A creature standing on a planet's surface, playing one of its clips (task 217).
 *
 * <strong>Only for looking at, for now.</strong> It is placed by each client, the way deposits are, from a direction
 * on a body: not replicated, nothing to fight, nothing to collide with. Task 216 makes creatures the server's, with
 * zones and roaming, and 218 makes them fight; both replace how this one is placed, not how it is drawn.
 *
 * Its assets are found by name: /Game/Creatures/&lt;Kind&gt;/SK_&lt;Kind&gt; and anim_&lt;Kind&gt;_&lt;Clip&gt;, as
 * tools/creatures/ue_import_predator.py makes them.
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOCreatureActor : public AActor
{
	GENERATED_BODY()

public:
	ASpaceMMOCreatureActor();

	/**
	 * Everything the actor needs to place itself. Call before FinishSpawning, for the reason the deposit gives: a
	 * plain SpawnActor runs BeginPlay at the origin first.
	 *
	 * @param Direction Where on the body it stands, from the body's centre.
	 * @param LookAt    Another direction on the same body, which it turns its head towards.
	 */
	void Configure(
		const FString& InKind,
		const FPlanetConfig& InPlanet,
		const FPlanetTerrainConfig& InTerrain,
		const FVector& Direction,
		const FVector& LookAt);

	/**
	 * Plays a clip by name. Idle, Walk and Run loop; the attacks and Hurt play once and go back to Idle; Die plays
	 * once and holds its last frame. False, and nothing changes, when there is no such clip.
	 */
	bool Play(const FString& Clip);

	const FString& GetKind() const { return Kind; }

	const FString& GetClip() const { return Clip; }

	/** The drawn body, turned within the actor so that the mesh's head lies along the actor's +X. */
	USkeletalMeshComponent* GetBody() const { return Body; }

	FSystemCoordinate GetSurfacePosition() const { return SurfacePosition; }

	virtual void BeginPlay() override;

	virtual void Tick(float DeltaSeconds) override;

private:
	/** Recomputes the Unreal transform from the system position and the current render origin. */
	void ApplyRenderTransform();

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	FString Kind;

	FString Clip;

	FPlanetConfig Planet;

	FPlanetTerrainConfig Terrain;

	FVector Direction = FVector::UpVector;

	FSystemCoordinate SurfacePosition;

	/** Where the thing it looks at stands, so its facing is a direction along the ground. */
	FSystemCoordinate LookAtPosition;

	/** Seconds until a clip that plays once hands back to Idle; zero when nothing is pending. */
	float SecondsToIdle = 0.0f;

	/** For the position report while a one-shot plays. */
	float SecondsSinceReport = 0.0f;

	int32 BuiltAtRevision = -1;
};
