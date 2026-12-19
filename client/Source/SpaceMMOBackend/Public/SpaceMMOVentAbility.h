#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOWeaponAbility.h"

#include "SpaceMMOVentAbility.generated.h"

/**
 * Vent, the Laser Rifle's second active (task 231, docs/weapons/laser-rifle.md): all the rifle's heat at once, as a
 * blast round whoever uses it, a quarter of a second after the press. The hotter the rifle was, the more it hurts and the
 * further it shoves (FSpaceMMOVent).
 *
 * Overheated is no bar: it lets the whole hundred go and ends the lock, so overheating on purpose can be a play (Joe,
 * 18 December). A rifle with next to no heat has nothing to let go, and the press does nothing.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOVentAbility : public USpaceMMOWeaponAbility
{
	GENERATED_BODY()

public:
	USpaceMMOVentAbility();

	virtual bool MayUse(const USpaceMMOCombatComponent& Combat) const override;

protected:
	virtual void UseHere(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
	virtual void UseOnServer(USpaceMMOCombatComponent& Combat, const FSpaceMMOAimTargetData& Aim) const override;
};
