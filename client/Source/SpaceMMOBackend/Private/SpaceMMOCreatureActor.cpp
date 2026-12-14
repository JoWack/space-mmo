#include "SpaceMMOCreatureActor.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "ReferenceSkeleton.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"

namespace SpaceMMOCreature
{
	/** Clips that loop. Every other clip plays once. */
	bool Loops(const FString& Clip)
	{
		return Clip == TEXT("Idle") || Clip == TEXT("Walk") || Clip == TEXT("Run");
	}

	const TCHAR* GaitClip(const ECreatureGait Gait)
	{
		switch (Gait)
		{
		case ECreatureGait::Walk:
			return TEXT("Walk");
		case ECreatureGait::Run:
			return TEXT("Run");
		default:
			return TEXT("Idle");
		}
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

	/** How quickly the drawing closes on the server's word, per second. A run's 8 m/s at 30 updates a second is 27 cm
	 * an update, so this trails a runner by about two thirds of a metre and never stutters. */
	constexpr double EasePerSecond = 12.0;

	/** A jump the drawing takes at once rather than easing out: a spawn, or anything that is not walking. */
	constexpr double SnapMetres = 20.0;

	/**
	 * How long the drawn speed takes to follow a change, for the clip's play rate. The easing above already smooths the
	 * server's 30 steps a second; this takes out what is left of them, so the stride does not visibly hurry and slow.
	 */
	constexpr double PaceSmoothingSeconds = 0.15;

	/** How far above the ground a player may be and still be seen: standing, jumping, on a rooftop. Not in a ship. */
	constexpr double SeenUpToKilometres = 0.5;

	const TCHAR* EventName(const ECreatureEvent Event)
	{
		switch (Event)
		{
		case ECreatureEvent::Noticed:
			return TEXT("notices");
		case ECreatureEvent::Startled:
			return TEXT("is startled by");
		case ECreatureEvent::GaveUp:
			return TEXT("gives up on its chase and runs home");
		case ECreatureEvent::LostThem:
			return TEXT("has lost whom it chased and runs home");
		case ECreatureEvent::Home:
			return TEXT("is home");
		default:
			return TEXT("");
		}
	}
}

ASpaceMMOCreatureActor::ASpaceMMOCreatureActor()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;

	// Every client is sent every creature: few enough today, and relevancy by distance would need a position in this
	// world's frame, which on the server it does not keep (see the class comment).
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);

	// Nothing to collide with yet (218 gives it a body to fight).
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);

	// It animates where nobody is looking too, so a creature turned to in the middle of a clip is in the middle of it.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;
}

void ASpaceMMOCreatureActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ASpaceMMOCreatureActor, Asset);
	DOREPLIFETIME(ASpaceMMOCreatureActor, BodyKey);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Direction);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Heading);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Gait);
}

void ASpaceMMOCreatureActor::StartOnServer(const FBackendCreatureKind& InKind, const FBackendCreatureZone& InZone,
	const int32 InIndex, const FVector& Start, const int32 Seed)
{
	Kind = InKind;
	ZoneKey = InZone.Key;
	Index = InIndex;
	Zone.Centre = InZone.Direction;
	Zone.RadiusMetres = InZone.RadiusMetres;
	Random.Initialize(Seed);

	Asset = InKind.Asset;
	BodyKey = InZone.BodyKey;

	Mind.Direction = Start.GetSafeNormal();
	Mind.Heading = FCreatureBrain::TangentToward(Mind.Direction, Zone.Centre);

	if (Mind.Heading.IsZero())
	{
		Mind.Heading = FVector::VectorPlaneProject(FVector::ForwardVector, Mind.Direction).GetSafeNormal();
	}

	// Each stands about for a while first, and not all for the same while.
	Mind.SecondsLeft = Random.FRandRange(0.0, FCreatureBrain::PauseMaxSeconds);

	Direction = Mind.Direction;
	Heading = Mind.Heading;
	Gait = static_cast<uint8>(ECreatureGait::Still);
}

void ASpaceMMOCreatureActor::UseMesh(const FString& InAsset)
{
	const UWorld* const World = GetWorld();

	if (InAsset.IsEmpty() || (World != nullptr && World->GetNetMode() == NM_DedicatedServer))
	{
		return;
	}

	const FString MeshPath = FString::Printf(TEXT("/Game/Creatures/%s/SK_%s.SK_%s"), *InAsset, *InAsset, *InAsset);

	USkeletalMesh* const Mesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);

	if (Mesh == nullptr)
	{
		// Said, because a creature with no mesh is an empty actor that looks exactly like one never placed.
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: no mesh at %s; '%s' will not be seen."), *MeshPath, *InAsset);

		return;
	}

	Asset = InAsset;
	Body->SetSkeletalMeshAsset(Mesh);

	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const FVector Facing = SpaceMMOCreature::ReferencePosition(Skeleton, TEXT("head"))
		- SpaceMMOCreature::ReferencePosition(Skeleton, TEXT("tail_06"));
	const double MeshYawDegrees = FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X));

	Body->SetRelativeRotation(FRotator(0.0, -MeshYawDegrees, 0.0));

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s's mesh faces %.1f degrees in its own space; turned to face +X."),
		*Asset, MeshYawDegrees);

	PlayedGait = 0xFF;
	PlayGait();
}

double ASpaceMMOCreatureActor::ClipMetresPerSecond(const FString& InAsset, const FString& InClip)
{
	// tools/creatures/predator_animate.py: "Walk": (1.0, True, 0.8, ...), "Run": (0.6, True, 6.0, ...).
	if (InAsset == TEXT("RooftopPredator"))
	{
		return InClip == TEXT("Walk") ? 0.8 : InClip == TEXT("Run") ? 6.0 : 0.0;
	}

	return 0.0;
}

float ASpaceMMOCreatureActor::GaitPlayRate(const FString& InAsset, const FString& InClip, const double MetresPerSecond)
{
	const double MadeFor = ClipMetresPerSecond(InAsset, InClip);

	return MadeFor > 0.0
		? FMath::Clamp(static_cast<float>(MetresPerSecond / MadeFor), MinPlayRate, MaxPlayRate)
		: 1.0f;
}

bool ASpaceMMOCreatureActor::Play(const FString& InClip)
{
	const FString Path = FString::Printf(TEXT("/Game/Creatures/%s/anim_%s_%s.anim_%s_%s"),
		*Asset, *Asset, *InClip, *Asset, *InClip);

	UAnimSequence* const Sequence = Body != nullptr && Body->GetSkeletalMeshAsset() != nullptr
		? LoadObject<UAnimSequence>(nullptr, *Path)
		: nullptr;

	if (Sequence == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: %s has no clip '%s' (%s)."), *Asset, *InClip, *Path);

		return false;
	}

	const bool bLoops = SpaceMMOCreature::Loops(InClip);

	Body->PlayAnimation(Sequence, bLoops);

	// The rate Draw last chose was for the clip before; a gait's is set again on the next frame.
	PlayRate = GaitPlayRate(Asset, InClip, DrawnMetresPerSecond);
	Body->SetPlayRate(PlayRate);

	// Pounce carries its 10 m leap as root motion. The single-node player PlayAnimation uses always pins the root of a
	// root-motion clip and hands the movement over to be consumed, whatever mode the instance is in
	// (FAnimNode_SingleNode::Evaluate_AnyThread extracts by the sequence's own flag): the first playtest's mid-leap
	// picture had it crouched where it started. So this consumes it -- the instance collects it, Draw moves the body by
	// it -- and a new clip brings the body home. When 218 makes Pounce an attack, the server moves the creature instead.
	if (UAnimInstance* const Instance = Body->GetAnimInstance())
	{
		Instance->SetRootMotionMode(ERootMotionMode::RootMotionFromEverything);
		Instance->ConsumeExtractedRootMotion(1.0f);
	}

	Body->SetRelativeLocation(FVector::ZeroVector);

	Clip = InClip;
	SecondsToGait = (bLoops || InClip == TEXT("Die")) ? 0.0f : Sequence->GetPlayLength();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s plays %s (%.2f s, %s)."), *Asset, *InClip,
		Sequence->GetPlayLength(), bLoops ? TEXT("looping") : InClip == TEXT("Die") ? TEXT("holds") : TEXT("then its gait"));

	return true;
}

void ASpaceMMOCreatureActor::OnRep_Asset()
{
	UseMesh(Asset);
}

void ASpaceMMOCreatureActor::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !Kind.Key.IsEmpty())
	{
		const ASpaceMMOPlanetActor* const Here = FindPlanet();

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s starts %.1f m from its zone's centre, on %s."),
			*Asset, Index, *ZoneKey,
			Here != nullptr
				? FCreatureBrain::GroundMetres(Mind.Direction, Zone.Centre, Here->GetPlanetConfig().RadiusKilometres * 1000.0)
				: -1.0,
			*BodyKey);
	}

	// A listen server or standalone game draws its own; a client draws once Asset arrives (OnRep_Asset).
	if (!Asset.IsEmpty() && Body->GetSkeletalMeshAsset() == nullptr)
	{
		UseMesh(Asset);
	}
}

void ASpaceMMOCreatureActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HasAuthority() && !Kind.Key.IsEmpty())
	{
		ThinkOnServer(DeltaSeconds);
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		Draw(DeltaSeconds);
	}
}

const ASpaceMMOPlanetActor* ASpaceMMOCreatureActor::FindPlanet()
{
	if (Planet.IsValid())
	{
		return Planet.Get();
	}

	for (TActorIterator<ASpaceMMOPlanetActor> It(GetWorld()); It; ++It)
	{
		if (It->BodyKey == BodyKey)
		{
			Planet = *It;
			return *It;
		}
	}

	return nullptr;
}

void ASpaceMMOCreatureActor::ThinkOnServer(const double DeltaSeconds)
{
	const ASpaceMMOPlanetActor* const Here = FindPlanet();

	if (Here == nullptr)
	{
		return;
	}

	const FPlanetConfig PlanetConfig = Here->GetPlanetConfig();
	const double RadiusMetres = PlanetConfig.RadiusKilometres * 1000.0;

	// Everyone on foot on this body, alive, and on the ground rather than in a ship above it.
	TArray<FCreatureSighting, TInlineAllocator<16>> Sightings;
	TMap<uint32, FString> Names;

	for (TActorIterator<ASpaceMMOCharacterPawn> It(GetWorld()); It; ++It)
	{
		const USpaceMMOCombatComponent* const Combat = It->FindComponentByClass<USpaceMMOCombatComponent>();

		if (Combat != nullptr && Combat->IsDead())
		{
			continue;
		}

		const FVector Offset = It->GetSystemPosition().Kilometres - PlanetConfig.Centre.Kilometres;

		if (Offset.Size() - PlanetConfig.RadiusKilometres > SpaceMMOCreature::SeenUpToKilometres)
		{
			continue;
		}

		Sightings.Add({It->GetUniqueID(), Offset.GetSafeNormal()});
		Names.Add(It->GetUniqueID(), Combat != nullptr ? Combat->GetDisplayName() : It->GetName());
	}

	// The others on this body, to keep out of their way.
	TArray<FVector, TInlineAllocator<16>> Kin;

	for (TActorIterator<ASpaceMMOCreatureActor> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->BodyKey == BodyKey)
		{
			Kin.Add(It->Direction);
		}
	}

	const uint32 Before = Mind.TargetId;
	const ECreatureEvent Event =
		FCreatureBrain::Step(Mind, Zone, Kind, RadiusMetres, Sightings, Kin, Random, DeltaSeconds);

	if (Event != ECreatureEvent::None)
	{
		// The transitions, with distances: what a playtest checks, and what a report of odd behaviour is read from.
		const uint32 Whom = Mind.TargetId != 0 ? Mind.TargetId : Before;
		const FCreatureSighting* const Them = Sightings.FindByPredicate(
			[Whom](const FCreatureSighting& Each) { return Each.Id == Whom; });

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s %s%s%s, %.1f m from home%s."),
			*Asset, Index, *ZoneKey, SpaceMMOCreature::EventName(Event),
			(Event == ECreatureEvent::Noticed || Event == ECreatureEvent::Startled) ? TEXT(" ") : TEXT(""),
			(Event == ECreatureEvent::Noticed || Event == ECreatureEvent::Startled) ? *Names.FindRef(Whom) : TEXT(""),
			FCreatureBrain::GroundMetres(Mind.Direction, Zone.Centre, RadiusMetres),
			Them != nullptr
				? *FString::Printf(TEXT(", them %.1f m away"), FCreatureBrain::GroundMetres(Mind.Direction, Them->Direction, RadiusMetres))
				: TEXT(""));
	}

	Direction = Mind.Direction;
	Heading = Mind.Heading;
	Gait = static_cast<uint8>(Mind.Gait);
}

void ASpaceMMOCreatureActor::PlayGait()
{
	if (Gait == PlayedGait || SecondsToGait > 0.0f || Clip == TEXT("Die"))
	{
		return;
	}

	if (Play(SpaceMMOCreature::GaitClip(static_cast<ECreatureGait>(Gait))))
	{
		PlayedGait = Gait;
	}
}

void ASpaceMMOCreatureActor::Draw(const double DeltaSeconds)
{
	// The root motion the last pose extracted (Pounce's leap), applied to the body rather than the actor, so where the
	// creature stands -- the server's -- stays put and the next clip starts from there.
	if (UAnimInstance* const Instance = Body != nullptr ? Body->GetAnimInstance() : nullptr)
	{
		const FRootMotionMovementParams Motion = Instance->ConsumeExtractedRootMotion(1.0f);

		if (Motion.bHasRootMotion)
		{
			Body->AddWorldOffset(Body->ConvertLocalRootMotionToWorld(Motion.GetRootMotionTransform()).GetTranslation());
		}
	}

	if (SecondsToGait > 0.0f)
	{
		SecondsToGait -= DeltaSeconds;

		if (SecondsToGait <= 0.0f)
		{
			SecondsToGait = 0.0f;
			PlayedGait = 0xFF;
		}
	}

	PlayGait();

	const ASpaceMMOPlanetActor* const Here = FindPlanet();
	const UWorld* const World = GetWorld();
	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (Here == nullptr || Origin == nullptr)
	{
		// Not until this machine has the planet: hidden rather than drawn at the origin.
		SetActorHiddenInGame(true);
		return;
	}

	SetActorHiddenInGame(false);

	const FPlanetConfig PlanetConfig = Here->GetPlanetConfig();
	const FPlanetTerrainConfig Terrain = Here->GetTerrainConfig();
	const double RadiusMetres = PlanetConfig.RadiusKilometres * 1000.0;

	// Eased toward the server's word, along the ground; a long way off is taken at once.
	if (DrawnDirection.IsZero()
		|| FCreatureBrain::GroundMetres(DrawnDirection, Direction, RadiusMetres) > SpaceMMOCreature::SnapMetres)
	{
		DrawnDirection = Direction;
		DrawnHeading = Heading;
	}
	else
	{
		const double Ease = 1.0 - FMath::Exp(-SpaceMMOCreature::EasePerSecond * DeltaSeconds);
		const double Step = FCreatureBrain::GroundMetres(DrawnDirection, Direction, RadiusMetres) * Ease;

		DrawnDirection = FCreatureBrain::MoveAlong(DrawnDirection, FCreatureBrain::TangentToward(DrawnDirection, Direction),
			Step, RadiusMetres);
		DrawnHeading = FMath::Lerp(DrawnHeading, Heading, Ease).GetSafeNormal();

		// The speed it is seen moving at, which is what the feet have to match; a snap is not moving, so is left out.
		if (DeltaSeconds > 0.0)
		{
			DrawnMetresPerSecond += (Step / DeltaSeconds - DrawnMetresPerSecond)
				* (1.0 - FMath::Exp(-DeltaSeconds / SpaceMMOCreature::PaceSmoothingSeconds));
		}
	}

	// Walk and Run played at the speed it is moving, so the paws stay put on the ground; anything else as made.
	if (Body->GetSkeletalMeshAsset() != nullptr && !Clip.IsEmpty())
	{
		const float Rate = GaitPlayRate(Asset, Clip, DrawnMetresPerSecond);

		if (!FMath::IsNearlyEqual(Rate, PlayRate, 0.01f))
		{
			PlayRate = Rate;
			Body->SetPlayRate(PlayRate);
		}
	}

	// Stands along the ground's normal, as a deposit does, and faces the way the server says along the ground.
	const FSystemCoordinate Feet = FPlanetTerrain::SurfacePosition(PlanetConfig, Terrain, DrawnDirection);
	const FVector Up = FPlanetTerrain::SurfaceNormal(PlanetConfig, Terrain, DrawnDirection);
	FVector Forward = FVector::VectorPlaneProject(DrawnHeading, Up).GetSafeNormal();

	if (Forward.IsNearlyZero())
	{
		Forward = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	}

	// The mesh's feet are at its origin (predator_bake.py puts them on Z=0), so the anchor is the ground itself.
	SetActorLocationAndRotation(Origin->ToWorldLocation(Feet), FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat());
}
