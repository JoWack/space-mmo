#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceMMOCreatureSubsystem.generated.h"

class ASpaceMMOCreatureActor;

/**
 * Puts the creatures in the world: the game server's job (task 216).
 *
 * The server asks the API for the creatures and their zones (/world/creatures, authored in data/creatures) and spawns
 * each zone's count at random points in it, once the planets wear the terrain they will keep -- the deposit
 * subsystem's reason: placed against the compiled-in default, a creature would think on ground that then moves. The
 * actors replicate; a client spawns nothing and draws what it is sent. A standalone game is its own server and does
 * the same, so a creature is never somewhere only one machine believes in.
 *
 * Nothing is stored. A restarted server spawns them afresh, standing about in their zones (capital.md).
 *
 * `SpaceMMO.Creature.Play <Clip>` plays any of their clips on this machine's copies, for looking at them: Idle, Walk,
 * Run, Rake, Pounce, Bite, Hurt, Die. The gait takes back over when a one-shot ends.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOCreatureSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Plays a clip on every creature this machine has; how many took it. */
	int32 PlayOnAll(const FString& Clip);

private:
	UFUNCTION()
	void HandlePlanetsPainted();

	void HandleCreaturesLoaded();

	/** Server: spawns every zone's creatures, once the creatures have arrived and the planets settled. Once. */
	void SpawnWhenReady();

	bool bSpawned = false;
};
