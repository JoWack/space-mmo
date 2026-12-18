#pragma once

#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "CoreMinimal.h"

#include "SpaceMMOPinpointAbility.generated.h"

/**
 * Where an ability was aimed, sent with the press (GAS's target data). System kilometres rather than GAS's own location
 * kinds, which are places in this machine's world: every machine here has its own origin.
 */
USTRUCT()
struct SPACEMMOBACKEND_API FSpaceMMOAimTargetData : public FGameplayAbilityTargetData
{
	GENERATED_BODY()

	UPROPERTY()
	FVector AimKilometres = FVector::ZeroVector;

	/** The client's number for the shot, shared with its bolts, so every machine's log names the same one (task 198). */
	UPROPERTY()
	int32 Shot = 0;

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	virtual FString ToString() const override { return TEXT("FSpaceMMOAimTargetData"); }

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);

	/** An event carrying one, for TriggerAbilityFromGameplayEvent; and reading it back, null for an event without one. */
	static FGameplayEventData Event(const FVector& AimKilometres, int32 Shot);
	static const FSpaceMMOAimTargetData* From(const FGameplayEventData* Event);
};

template <>
struct TStructOpsTypeTraits<FSpaceMMOAimTargetData> : public TStructOpsTypeTraitsBase2<FSpaceMMOAimTargetData>
{
	enum
	{
		WithNetSerializer = true
	};
};

/**
 * Pinpoint, the Laser Rifle's first active (task 233, docs/weapons/laser-rifle.md): a full-charge Focused beam at once,
 * marking the first it hits for six seconds, on a twelve second cooldown.
 *
 * The owner's press is predicted: its cooldown starts and its beam is drawn on the click, and the game server does the
 * same with the aim point sent along, then fires the real one through the combat component -- the same trace, rules, heat
 * and reports as any shot (ADR-0019 points 3 and 4). Refused there, GAS takes the cooldown back and the guessed heat goes
 * with it.
 *
 * Held back while dead or overheated, as a shot is. The bolt's own cooldown does not hold it back, but begins again with
 * it: an ability pressed just after a bolt must not be swallowed.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOPinpointAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	USpaceMMOPinpointAbility();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};
