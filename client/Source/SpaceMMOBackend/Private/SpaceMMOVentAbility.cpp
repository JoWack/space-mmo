#include "SpaceMMOVentAbility.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOCombatComponent.h"

USpaceMMOVentAbility::USpaceMMOVentAbility()
{
	SaidName = TEXT("Vent");
	UseTag = SpaceMMO::AbilityTags::UseVent;
	CooldownGameplayEffectClass = USpaceMMOVentCooldown::StaticClass();
}

bool USpaceMMOVentAbility::MayUse(const USpaceMMOCombatComponent& Combat) const
{
	return Combat.MayUseVent();
}

void USpaceMMOVentAbility::UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.VentHere(Aim.Shot);
}

void USpaceMMOVentAbility::UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const
{
	Combat.VentOnServer(Aim.Shot);
}
