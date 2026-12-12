#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "SpaceMMOCreatureActor.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SpaceMMOCreatureTests
{
	/** A bone's position in the mesh's own space at its reference pose. */
	FVector ReferencePosition(const FReferenceSkeleton& Skeleton, const FName Bone)
	{
		FTransform Accumulated = FTransform::Identity;

		for (int32 Index = Skeleton.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Accumulated = Accumulated * Skeleton.GetRefBonePose()[Index];
		}

		return Accumulated.GetLocation();
	}
}

/**
 * The Rooftop Predator as imported is the creature that was reviewed (task 217): its size, which way the game turns
 * it, every clip at the length it was made for, and the 10 m of Pounce.
 *
 * Measured off the assets, because the import's fault was invisible everywhere else: exported in metres, the skeleton
 * arrived scaled by a root bone while the clips did not, the rest pose looked perfect, and every animated pose was
 * 1/100 -- Pounce's leap stored as 10 cm. Asserting that the clips merely exist would have passed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreaturePredatorIsTheReviewedOneTest,
	"SpaceMMO.Creature.PredatorIsTheReviewedOne",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreaturePredatorIsTheReviewedOneTest::RunTest(const FString& Parameters)
{
	const USkeletalMesh* const Mesh =
		LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Creatures/RooftopPredator/SK_RooftopPredator.SK_RooftopPredator"));

	if (!TestNotNull(TEXT("SK_RooftopPredator loads"), Mesh))
	{
		return false;
	}

	// Blender's read-back of the exported FBX: 2.7 m nose to tail-tip, 1.085 m tall.
	const FVector Size = Mesh->GetBounds().BoxExtent * 2.0;
	TestTrue(FString::Printf(TEXT("It is 2.7 m long (%.1f cm)"), FMath::Max(Size.X, Size.Y)),
		FMath::IsNearlyEqual(FMath::Max(Size.X, Size.Y), 270.0, 15.0));
	TestTrue(FString::Printf(TEXT("It is 1.085 m tall (%.1f cm)"), Size.Z), FMath::IsNearlyEqual(Size.Z, 108.5, 6.0));

	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const FVector Hips = SpaceMMOCreatureTests::ReferencePosition(Skeleton, TEXT("pelvis"));
	TestTrue(FString::Printf(TEXT("The skeleton is at its size too: hips %.1f cm up"), Hips.Z), Hips.Z > 60.0 && Hips.Z < 110.0);
	TestTrue(TEXT("Its root bone is not scaled"),
		Skeleton.GetRefBonePose()[0].GetScale3D().Equals(FVector::OneVector, 0.01));

	// Which way the game's actor turns it: the head must end up along the actor's +X, its facing.
	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOCreatureTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	ASpaceMMOCreatureActor* const Predator = World->SpawnActor<ASpaceMMOCreatureActor>();

	if (TestNotNull(TEXT("The actor spawns"), Predator))
	{
		Predator->Configure(TEXT("RooftopPredator"), FPlanetConfig(), FPlanetTerrainConfig(), FVector::UpVector, FVector::ForwardVector);

		const FVector Facing = Predator->GetBody()->GetRelativeRotation().RotateVector(
			SpaceMMOCreatureTests::ReferencePosition(Skeleton, TEXT("head"))
			- SpaceMMOCreatureTests::ReferencePosition(Skeleton, TEXT("tail_06")));

		TestTrue(FString::Printf(TEXT("Turned, its head lies along the actor's +X (%s)"), *Facing.GetSafeNormal().ToCompactString()),
			Facing.GetSafeNormal().X > 0.99);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);

	// predator_animate.py's CLIPS.
	const TPair<const TCHAR*, double> Clips[] = {
		{TEXT("Idle"), 2.0}, {TEXT("Walk"), 1.0}, {TEXT("Run"), 0.6}, {TEXT("Rake"), 1.0},
		{TEXT("Pounce"), 1.9}, {TEXT("Bite"), 0.9}, {TEXT("Hurt"), 0.5}, {TEXT("Die"), 1.6},
	};

	for (const TPair<const TCHAR*, double>& Clip : Clips)
	{
		const FString Path = FString::Printf(TEXT("/Game/Creatures/RooftopPredator/anim_RooftopPredator_%s.anim_RooftopPredator_%s"),
			Clip.Key, Clip.Key);
		const UAnimSequence* const Sequence = LoadObject<UAnimSequence>(nullptr, *Path);

		if (TestNotNull(FString::Printf(TEXT("%s loads"), Clip.Key), Sequence))
		{
			TestTrue(FString::Printf(TEXT("%s is %.2f s (%.3f)"), Clip.Key, Clip.Value, Sequence->GetPlayLength()),
				FMath::IsNearlyEqual(Sequence->GetPlayLength(), Clip.Value, 0.02));
		}
	}

	const UAnimSequence* const Pounce = LoadObject<UAnimSequence>(nullptr,
		TEXT("/Game/Creatures/RooftopPredator/anim_RooftopPredator_Pounce.anim_RooftopPredator_Pounce"));

	if (Pounce != nullptr)
	{
		TestTrue(TEXT("Pounce carries root motion"), Pounce->bEnableRootMotion);

		const FAnimExtractContext Extract(0.0, true);
		const double Metres = Pounce->ExtractRootMotionFromRange(0.0, Pounce->GetPlayLength(), Extract).GetTranslation().Size() / 100.0;

		TestTrue(FString::Printf(TEXT("Pounce leaps 10 m (%.2f m)"), Metres), FMath::IsNearlyEqual(Metres, 10.0, 0.3));
	}

	return true;
}

#endif
