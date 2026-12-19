#pragma once

#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "CoreMinimal.h"

#include "SpaceMMOWeaponAbility.generated.h"

class USpaceMMOCombatComponent;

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
 * A weapon's active ability: what every one of them does the same (ADR-0019).
 *
 * The owner's press is predicted: its cooldown starts and its look is drawn on the press, and the game server does the
 * same with the aim point sent along, then does the real thing through the combat component -- the same rules, heat and
 * reports as any shot (points 3 and 4). Refused there, GAS takes the cooldown back and the guessed heat goes with it.
 */
UCLASS(Abstract)
class SPACEMMOBACKEND_API USpaceMMOWeaponAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	USpaceMMOWeaponAbility();

	/** What a log calls it, and the tag that asks for it. */
	const TCHAR* GetSaidName() const { return SaidName; }
	const FGameplayTag& GetUseTag() const { return UseTag; }

	/** Whether it may be used now, its cooldown aside, by this machine's account of the fight. */
	virtual bool MayUse(const USpaceMMOCombatComponent& Combat) const PURE_VIRTUAL(USpaceMMOWeaponAbility::MayUse, return false;);

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	/** What its owner sees at once; and what the server does. On a machine that is both, in that order. */
	virtual void UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const {}
	virtual void UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const {}

	const TCHAR* SaidName = TEXT("an ability");

	FGameplayTag UseTag;
};
