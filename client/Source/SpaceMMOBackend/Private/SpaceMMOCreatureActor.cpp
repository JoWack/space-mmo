#include "SpaceMMOCreatureActor.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "ReferenceSkeleton.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMORenderOrigin.h"

namespace SpaceMMOCreature
{
	/** Clips that loop. Every other clip plays once. */
	bool Loops(const FString& Clip)
	{
		return Clip == TEXT("Idle") || Clip == TEXT("Walk") || Clip == TEXT("Run");
	}

	/** A bone's position in the mesh's own space at its reference pose, by walking up its parents. */
	FVector ReferencePosition(const FReferenceSkeleton& Skeleton, const FName Bone)
	{
		int32 Index = Skeleton.FindBoneIndex(Bone);

		if (Index == INDEX_NONE)
		{
			return FVector::ZeroVector;
		}

		FTransform Accumulated = FTransform::Identity;

		while (Index != INDEX_NONE)
		{
			Accumulated = Accumulated * Skeleton.GetRefBonePose()[Index];
			Index = Skeleton.GetParentIndex(Index);
		}

		return Accumulated.GetLocation();
	}
}

ASpaceMMOCreatureActor::ASpaceMMOCreatureActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);

	// Nothing to collide with yet: it is for looking at (216 and 218 give it a body to fight).
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);

	// It animates where nobody is looking too, so a creature turned to in the middle of a clip is in the middle of it.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;
}

void ASpaceMMOCreatureActor::Configure(
	const FString& InKind,
	const FPlanetConfig& InPlanet,
	const FPlanetTerrainConfig& InTerrain,
	const FVector& InDirection,
	const FVector& LookAt)
{
	Kind = InKind;
	Planet = InPlanet;
	Terrain = InTerrain;
	Direction = InDirection.GetSafeNormal();

	SurfacePosition = FPlanetTerrain::SurfacePosition(Planet, Terrain, Direction);
	LookAtPosition = FPlanetTerrain::SurfacePosition(Planet, Terrain, LookAt);

	const FString MeshPath = FString::Printf(TEXT("/Game/Creatures/%s/SK_%s.SK_%s"), *Kind, *Kind, *Kind);

	USkeletalMesh* const Mesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);

	if (Mesh == nullptr)
	{
		// Said, because a creature with no mesh is an empty actor that looks exactly like one never placed.
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: no mesh at %s; '%s' will not be seen."), *MeshPath, *Kind);

		return;
	}

	Body->SetSkeletalMeshAsset(Mesh);

	// Which way the mesh faces is measured off its own skeleton, from the tail's tip to the head, rather than
	// assumed from how Blender's exporter and Unreal's importer happened to agree on axes this time. The actor's +X
	// is its facing; the mesh is turned until its head lies along it.
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const FVector Facing = SpaceMMOCreature::ReferencePosition(Skeleton, TEXT("head"))
		- SpaceMMOCreature::ReferencePosition(Skeleton, TEXT("tail_06"));
	const double MeshYawDegrees = FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X));

	Body->SetRelativeRotation(FRotator(0.0, -MeshYawDegrees, 0.0));

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s's mesh faces %.1f degrees in its own space; turned to face +X."),
		*Kind, MeshYawDegrees);

	ApplyRenderTransform();
}

bool ASpaceMMOCreatureActor::Play(const FString& InClip)
{
	const FString Path = FString::Printf(TEXT("/Game/Creatures/%s/anim_%s_%s.anim_%s_%s"),
		*Kind, *Kind, *InClip, *Kind, *InClip);

	UAnimSequence* const Sequence = LoadObject<UAnimSequence>(nullptr, *Path);

	if (Sequence == nullptr || Body == nullptr || Body->GetSkeletalMeshAsset() == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: %s has no clip '%s' (%s)."), *Kind, *InClip, *Path);

		return false;
	}

	const bool bLoops = SpaceMMOCreature::Loops(InClip);

	Body->PlayAnimation(Sequence, bLoops);

	// Pounce carries its 10 m leap as root motion. The single-node player PlayAnimation uses always pins the root of
	// a root-motion clip and hands the movement over to be consumed, whatever mode the instance is in
	// (FAnimNode_SingleNode::Evaluate_AnyThread extracts by the sequence's own flag): the first playtest's mid-leap
	// picture had it crouched where it started, and a mode of NoRootMotionExtraction changed nothing. So this
	// consumes it, as 216's movement will -- the instance collects it, Tick moves the body by it -- and a new clip
	// brings the body home. Set after PlayAnimation, which is what makes the instance.
	if (UAnimInstance* const Instance = Body->GetAnimInstance())
	{
		Instance->SetRootMotionMode(ERootMotionMode::RootMotionFromEverything);
		Instance->ConsumeExtractedRootMotion(1.0f);
	}

	Body->SetRelativeLocation(FVector::ZeroVector);

	Clip = InClip;
	SecondsToIdle = (bLoops || InClip == TEXT("Die")) ? 0.0f : Sequence->GetPlayLength();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s plays %s (%.2f s, %s)."), *Kind, *InClip,
		Sequence->GetPlayLength(), bLoops ? TEXT("looping") : InClip == TEXT("Die") ? TEXT("holds") : TEXT("then Idle"));

	return true;
}

void ASpaceMMOCreatureActor::BeginPlay()
{
	Super::BeginPlay();

	ApplyRenderTransform();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s at %s, %.4f km above the nominal radius."),
		*Kind, *SurfacePosition.ToString(),
		(SurfacePosition.Kilometres - Planet.Centre.Kilometres).Size() - Planet.RadiusKilometres);

	Play(TEXT("Idle"));
}

void ASpaceMMOCreatureActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// The root motion the last pose extracted, applied to the body rather than the actor, so that where the creature
	// stands -- derived from its direction on the planet -- stays put and the next clip starts from there.
	if (UAnimInstance* const Instance = Body != nullptr ? Body->GetAnimInstance() : nullptr)
	{
		const FRootMotionMovementParams Motion = Instance->ConsumeExtractedRootMotion(1.0f);

		if (Motion.bHasRootMotion)
		{
			Body->AddWorldOffset(Body->ConvertLocalRootMotionToWorld(Motion.GetRootMotionTransform()).GetTranslation());
		}
	}

	if (SecondsToIdle > 0.0f)
	{
		// Where the clip actually has the body, a few times a second while a one-shot plays: a leap that does not
		// show has to be told apart from one that is not happening, and a picture cannot do that.
		SecondsSinceReport += DeltaSeconds;

		if (SecondsSinceReport >= 0.25f && Body != nullptr)
		{
			SecondsSinceReport = 0.0f;

			const FTransform ToActor = GetActorTransform().Inverse();

			const UAnimInstance* const Instance = Body->GetAnimInstance();

			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Creature: %s %s at %.2f s: root %s, pelvis %s cm from where it stands (%s, root motion mode %d)."),
				*Kind, *Clip, Body->GetPosition(),
				*ToActor.TransformPosition(Body->GetBoneLocation(TEXT("root"))).ToCompactString(),
				*ToActor.TransformPosition(Body->GetBoneLocation(TEXT("pelvis"))).ToCompactString(),
				Instance != nullptr ? *Instance->GetClass()->GetName() : TEXT("no instance"),
				Instance != nullptr ? static_cast<int32>(Instance->RootMotionMode.GetValue()) : -1);
		}

		SecondsToIdle -= DeltaSeconds;

		if (SecondsToIdle <= 0.0f)
		{
			SecondsToIdle = 0.0f;
			Play(TEXT("Idle"));
		}
	}

	const UWorld* const World = GetWorld();

	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	// It does not move, so only a change of what world zero means can invalidate where it is drawn.
	if (Origin != nullptr && Origin->GetRevision() != BuiltAtRevision)
	{
		ApplyRenderTransform();
	}
}

void ASpaceMMOCreatureActor::ApplyRenderTransform()
{
	const UWorld* const World = GetWorld();

	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (Origin == nullptr)
	{
		return;
	}

	// Stands along the ground's normal, as a deposit does, and faces along the ground towards what it looks at.
	const FVector Up = FPlanetTerrain::SurfaceNormal(Planet, Terrain, Direction);
	const FVector Towards = LookAtPosition.Kilometres - SurfacePosition.Kilometres;
	FVector Forward = FVector::VectorPlaneProject(Towards, Up).GetSafeNormal();

	if (Forward.IsNearlyZero())
	{
		Forward = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	}

	// The mesh's feet are at its origin (predator_bake.py puts them on Z=0), so the anchor is the ground itself.
	SetActorLocationAndRotation(Origin->ToWorldLocation(SurfacePosition), FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat());

	BuiltAtRevision = Origin->GetRevision();
}
