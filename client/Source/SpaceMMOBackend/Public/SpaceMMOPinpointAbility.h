#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOWeaponAbility.h"

#include "SpaceMMOPinpointAbility.generated.h"

/**
 * Pinpoint, the Laser Rifle's first active (task 233, docs/weapons/laser-rifle.md): a full-charge Focused beam at once,
 * marking the first it hits for six seconds, on a twelve second cooldown.
 *
 * Held back while dead or overheated, as a shot is. The bolt's own cooldown does not hold it back, but begins again with
 * it: an ability pressed just after a bolt must not be swallowed.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOPinpointAbility : public USpaceMMOWeaponAbility
{
	GENERATED_BODY()

public:
	USpaceMMOPinpointAbility();

	virtual bool MayUse(const USpaceMMOCombatComponent& Combat) const override;

protected:
	virtual void UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
	virtual void UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
};
