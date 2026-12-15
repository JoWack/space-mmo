#pragma once

#include "Animation/AnimInstance.h"
#include "CoreMinimal.h"
#include "SpaceMMORifle.h"

#include "SpaceMMOBodyAnimInstance.generated.h"

/**
 * The parent of every body's animation blueprint (ABP_Human, and through it the other races' children), so the graph
 * has values to read that the game sets (task 224). The commandlet SpaceMMOBuildRifle reparents ABP_Human to it and
 * wires these into the nodes it adds; nothing here runs logic of its own, the held weapon pushes the values each frame.
 *
 * The graph it feeds: the legs' own locomotion, with Epic's rifle aim above spine_01 blended in by RifleAlpha, the
 * aim tilted by AimPitch, a slot for the recoil, and the left hand put on the rifle's fore-grip by IK, at LeftHandAt
 * and turned by LeftHandTurn, both in the right hand's space so it moves with the rifle.
 */
UCLASS()
class SPACEMMOCORE_API USpaceMMOBodyAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The slot the rifle's recoil plays in: above the aim, below the IK, upper body only. */
	static const FName RifleSlot;

	/** How much of the upper body holds the rifle up: 0 with it on the back, 1 with it in the hands. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float RifleAlpha = 0.0f;

	/** The aim offset's pitch input, -1 (down) to 1 (up): SpaceMMO::Rifle::AimOffsetInput of the pitch in degrees. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float AimPitchInput = 0.0f;

	/** Where the left hand's IK puts its bone, in hand_r's space: this body's RifleLeftHandAt (task 225). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	FVector LeftHandAt = SpaceMMO::Rifle::LeftHandInHand();

	/** How the left hand is turned in hand_r's space, which it then follows rigidly: this body's RifleLeftHandTurn. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	FRotator LeftHandTurn = SpaceMMO::Rifle::LeftHandTurn();

	/**
	 * Task 224 piece 1b: how much of the legs play the rifle's strafe rather than the locomotion, 0 to 1:
	 * SpaceMMO::Rifle::StrafeWeight. The rifle's raise while moving on the ground; it falls away in the air, where the
	 * locomotion's jump plays, and standing, where its idle does.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float StrafeAlpha = 0.0f;

	/** Which way the body moves against the way it is drawn facing: 0 ahead, 90 right, -90 left, 180 back. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float StrafeDirection = 0.0f;

	/** How much of the strafe is the jog rather than the walk: SpaceMMO::Rifle::StrafeGait. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float StrafeGait = 0.0f;

	/** The rates the walk and the jog play at, so each carries the body at its speed: SpaceMMO::Rifle::StrafeRate. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float StrafeWalkRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Body")
	float StrafeJogRate = 1.0f;
};
