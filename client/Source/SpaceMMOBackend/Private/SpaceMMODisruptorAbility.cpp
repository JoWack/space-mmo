#include "SpaceMMODisruptorAbility.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOCombatComponent.h"

USpaceMMODisruptorAbility::USpaceMMODisruptorAbility()
{
	SaidName = TEXT("Disruptor bolt");
	UseTag = SpaceMMO::AbilityTags::UseDisruptor;
	CooldownGameplayEffectClass = USpaceMMODisruptorCooldown::StaticClass();
}

bool USpaceMMODisruptorAbility::MayUse(const USpaceMMOCombatComponent& Combat) const
{
	return Combat.MayUseBoltAbility();
}

void USpaceMMODisruptorAbility::UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.DisruptorHere(Aim.AimKilometres, Aim.Shot);
}

void USpaceMMODisruptorAbility::UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.DisruptorOnServer(Aim.AimKilometres, Aim.Shot);
}
