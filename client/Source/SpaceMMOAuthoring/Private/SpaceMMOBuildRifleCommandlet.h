#pragma once

#include "Commandlets/Commandlet.h"
#include "CoreMinimal.h"

#include "SpaceMMOBuildRifleCommandlet.generated.h"

/**
 * Gives every body a rifle to hold (task 224):
 *
 *   UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=SpaceMMOAuthoring.SpaceMMOBuildRifle"
 *
 * Run from PowerShell with the editor closed, quoted, for the reasons USpaceMMOImportClipsCommandlet gives.
 *
 *  1. Copies Epic's rifle clips -- the aiming idle, the recoil and the aim offset with its three poses, from the
 *     third person template -- onto the skeleton every body plays on, which is the Free Animation Library's copy of
 *     the mannequin, not the template's. Same bones; Unreal's own Duplicate and Retarget, into
 *     /Game/Characters/Shared/Rifle. Root locked and no root motion, as every clip here (task 125).
 *  2. Registers the slot "Rifle" on that skeleton.
 *  3. Reparents ABP_Human to USpaceMMOBodyAnimInstance, whose RifleAlpha and AimPitch the game sets.
 *  4. Puts into ABP_Human's AnimGraph, between its locomotion and the dodge slot: the aiming idle, tilted by the aim
 *     offset at AimPitch, through the Rifle slot, blended over the locomotion above spine_01 by RifleAlpha; then the
 *     left hand put by two-bone IK at the instance's LeftHandAt in the right hand's space, taking the right hand's
 *     turn, then turned from there by its LeftHandTurn (a ModifyBone, task 225), both by RifleAlpha.
 *     The other races' blueprints are children of ABP_Human and inherit it; each is compiled and saved.
 *
 * Measures what it made rather than trusting it: each copy is on the bodies' skeleton and as long as its original,
 * the graph has each node and the chain reaches the output, and every blueprint compiled. Run again, it finds the
 * rifle chain already in place and changes nothing.
 */
UCLASS()
class USpaceMMOBuildRifleCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USpaceMMOBuildRifleCommandlet();

	virtual int32 Main(const FString& Params) override;
};
