#include "SpaceMMOPinpointAbility.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOCombatComponent.h"

USpaceMMOPinpointAbility::USpaceMMOPinpointAbility()
{
	SaidName = TEXT("Pinpoint");
	UseTag = SpaceMMO::AbilityTags::UsePinpoint;
	CooldownGameplayEffectClass = USpaceMMOPinpointCooldown::StaticClass();
}

bool USpaceMMOPinpointAbility::MayUse(const USpaceMMOCombatComponent& Combat) const
{
	return Combat.MayUseFocusedAbility();
}

void USpaceMMOPinpointAbility::UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.PinpointHere(Aim.AimKilometres, Aim.Shot);
}

void USpaceMMOPinpointAbility::UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.PinpointOnServer(Aim.AimKilometres, Aim.Shot);
}
