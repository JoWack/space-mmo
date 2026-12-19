#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOWeaponAbility.h"

#include "SpaceMMODisruptorAbility.generated.h"

/**
 * Disruptor bolt, the Laser Rifle's third active (task 231, docs/weapons/laser-rifle.md): a bolt, with a bolt's damage and
 * heat, that interrupts whatever the one it hits is doing -- a heavy attack charging, a Vent about to blast, a creature's
 * blow on its way -- and slows them thirty percent for three seconds, on a fifteen second cooldown.
 *
 * Held back while dead or overheated, as a bolt is. The bolt's own cooldown does not hold it back, but begins again with
 * it, as with Pinpoint: pressed to stop something, it must not be swallowed.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMODisruptorAbility : public USpaceMMOWeaponAbility
{
	GENERATED_BODY()

public:
	USpaceMMODisruptorAbility();

	virtual bool MayUse(const USpaceMMOCombatComponent& Combat) const override;

protected:
	virtual void UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
	virtual void UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
};
