#pragma once

#include "AbilitySystemInterface.h"
#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"

#include "SpaceMMOPlayerState.generated.h"

class UAbilitySystemComponent;
class USpaceMMOAbilitySystemComponent;

/**
 * A player's abilities, their cooldowns and the effects on them (ADR-0019, task 233).
 *
 * <strong>Here rather than on the character pawn, because the pawn is destroyed when its player boards a ship</strong>
 * and a new one is made when they step out: a cooldown kept on it would be reset by climbing in and out. This lives as
 * long as the connection does, as Epic's Lyra has it for the same reason.
 *
 * The component's avatar is the pawn while that pawn is a character on foot, and nothing while its player flies: GAS
 * refuses every activation without an avatar, so a pilot has no abilities and loses no cooldown. Set from the engine's
 * own announcement that the player's pawn changed, which comes on the server for every possession and on every client
 * as the pawn's player state arrives, so no route in or out of a ship has to remember to say so.
 *
 * Health, heat, the charge and movement are not here (ADR-0019 point 4): they stay with the combat component and the
 * walk model.
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOPlayerState : public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ASpaceMMOPlayerState();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	virtual void PostInitializeComponents() override;

	/** On the owner's machine, once its controller has this: the controller can arrive after the pawn did. */
	virtual void ClientInitialize(AController* Controller) override;

private:
	/** The player's pawn changed: the avatar follows it, or is dropped for anything that is not a walking character. */
	UFUNCTION()
	void HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn);

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO")
	TObjectPtr<USpaceMMOAbilitySystemComponent> Abilities;
};
