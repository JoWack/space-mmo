#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceMMOCreatureSubsystem.generated.h"

/**
 * Puts the creatures on the ground, on each client (task 217).
 *
 * For now one Rooftop Predator, standing 25 m from the Capital's landing spot by Borlash and looking at it, so that
 * whoever lands there sees it. Waits for the planets to wear their final terrain, for the reason the deposit
 * subsystem gives: placed against the compiled-in default, it would be left floating or buried when the real ground
 * arrives. Not on a dedicated server, which has nothing to draw it with and does not own creatures until 216.
 *
 * `SpaceMMO.Creature.Play <Clip>` plays any of its clips, for looking at them in the game: Idle, Walk, Run, Rake,
 * Pounce, Bite, Hurt, Die.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOCreatureSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Plays a clip on every creature placed; how many took it. */
	int32 PlayOnAll(const FString& Clip);

private:
	UFUNCTION()
	void HandlePlanetsPainted();

	void PlaceWhenReady();

	bool bPlaced = false;

	UPROPERTY()
	TArray<TObjectPtr<class ASpaceMMOCreatureActor>> Placed;
};
