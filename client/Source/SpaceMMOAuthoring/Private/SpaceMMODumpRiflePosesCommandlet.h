#pragma once

#include "Commandlets/Commandlet.h"
#include "CoreMinimal.h"

#include "SpaceMMODumpRiflePosesCommandlet.generated.h"

/**
 * Writes the poses a rifle draw is authored between (task 224 piece 2), as the game draws them, so Blender starts and
 * ends the clip on exactly those:
 *
 *   UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=SpaceMMOAuthoring.SpaceMMODumpRiflePoses" [-race=0]
 *
 * A body of the race is stood on a test world's planet with its own animation blueprint, and its animation values set
 * as the held weapon sets them: once standing with the rifle on the back, once with it up and aimed level. Every bone's
 * component-space transform is written for each, with the reference pose and the rifle's placements on the back and in
 * the hand, to client/Saved/RiflePoses/Race<n>.json, in centimetres and the mannequin's own axes (+Y ahead, -X right).
 */
UCLASS()
class USpaceMMODumpRiflePosesCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USpaceMMODumpRiflePosesCommandlet();

	virtual int32 Main(const FString& Params) override;
};
