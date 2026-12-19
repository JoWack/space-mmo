#pragma once

#include "Commandlets/Commandlet.h"
#include "CoreMinimal.h"

#include "SpaceMMOBuildShotEffectsCommandlet.generated.h"

/**
 * Makes the laser rifle's shot effects (task 224, piece 3):
 *
 *   UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=SpaceMMOAuthoring.SpaceMMOBuildShotEffects"
 *
 * Run from PowerShell with the editor closed, quoted, as the other builders.
 *
 * With -vent it makes only Vent's, and with -shock only Disruptor bolt's (task 231).
 *
 * With -dump, it only prints every editable property of the objects inside the named assets (-assets=a,b), so a
 * template's settings are read before any are changed.
 */
UCLASS()
class USpaceMMOBuildShotEffectsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USpaceMMOBuildShotEffectsCommandlet();

	virtual int32 Main(const FString& Params) override;
};
