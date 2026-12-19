#include "SpaceMMOCreatureActor.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "ReferenceSkeleton.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOFightSubsystem.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOShockActor.h"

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
		case ECreatureEvent::Angered:
			return TEXT("is angered by");
		case ECreatureEvent::Attack:
			return TEXT("attacks");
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

	// As a character's: what is drawn on the ground is not on it.
	Body->SetReceivesDecals(false);

	// It animates where nobody is looking too, so a creature turned to in the middle of a clip is in the middle of it.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;

	// Nobody owns a creature, so nobody is sent its effects in full: the tags, and when a mark ends (ADR-0019).
	Effects = CreateDefaultSubobject<USpaceMMOAbilitySystemComponent>(TEXT("Effects"));
	Effects->SetIsReplicated(true);
	Effects->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
}

void ASpaceMMOCreatureActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ASpaceMMOCreatureActor, Asset);
	DOREPLIFETIME(ASpaceMMOCreatureActor, BodyKey);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Direction);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Heading);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Gait);
	DOREPLIFETIME(ASpaceMMOCreatureActor, DisplayName);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Health);
	DOREPLIFETIME(ASpaceMMOCreatureActor, MaxHealth);
	DOREPLIFETIME(ASpaceMMOCreatureActor, bDead);
	DOREPLIFETIME(ASpaceMMOCreatureActor, bGone);
	DOREPLIFETIME(ASpaceMMOCreatureActor, Quarry);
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
	DisplayName = InKind.Name;
	MaxHealth = FMath::Max(InKind.Health, 1);
	Health = MaxHealth;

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

double ASpaceMMOCreatureActor::ClipSeconds(const FString& InAsset, const FString& InClip)
{
	// tools/creatures/predator_animate.py's CLIPS: the first number of each.
	if (InAsset == TEXT("RooftopPredator"))
	{
		static const TMap<FString, double> Lengths = {
			{TEXT("Idle"), 2.0}, {TEXT("Walk"), 1.0}, {TEXT("Run"), 0.6}, {TEXT("Rake"), 1.0},
			{TEXT("Pounce"), 1.9}, {TEXT("Bite"), 0.9}, {TEXT("Hurt"), 0.5}, {TEXT("Die"), 1.6}};

		return Lengths.FindRef(InClip);
	}

	return 0.0;
}

TArray<double> ASpaceMMOCreatureActor::ClipBlowSeconds(const FString& InAsset, const FString& InClip)
{
	// tools/creatures/predator_animate.py: "Rake": {"hit_left": 0.30, "hit_right": 0.55}, "Bite": {"hit": 0.35}.
	if (InAsset == TEXT("RooftopPredator"))
	{
		if (InClip == TEXT("Rake"))
		{
			return {0.30, 0.55};
		}

		if (InClip == TEXT("Bite"))
		{
			return {0.35};
		}
	}

	return {};
}

bool ASpaceMMOCreatureActor::ShotShapeOf(const FString& InAsset, FCreatureShotShape& Out)
{
	// Fitted to the imported skeleton, and kept there by SpaceMMO.Creature.ShotShapeFitsThePredator: the pelvis starts
	// 0.36 m behind its feet, the head runs 0.68 to 0.98 m in front, the spine is 0.84 m up and it is 1.08 m at the
	// shoulder. The capsule runs from the rump to the snout, its tail left out.
	if (InAsset == TEXT("RooftopPredator"))
	{
		Out.BackMetres = 0.25;
		Out.FrontMetres = 0.75;
		Out.HeightMetres = 0.78;
		Out.RadiusMetres = 0.30;

		return true;
	}

	return false;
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
		ASpaceMMOShockActor::FollowSlow(*this, Body, ShockLook);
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

	// Dead: it lies where it fell, is gone after a while, and comes back whole a respawn time after the kill.
	if (bDead)
	{
		SecondsDead += DeltaSeconds;

		if (!bGone && SecondsDead >= CorpseSeconds)
		{
			bGone = true;
			SetActorHiddenInGame(true);
		}

		if (SecondsDead >= FMath::Max(Kind.RespawnSeconds, 1))
		{
			Revive(RadiusMetres);
		}

		return;
	}

	// Everyone on foot on this body, alive, and on the ground rather than in a ship above it.
	TArray<FCreatureSighting, TInlineAllocator<16>> Sightings;
	TMap<uint32, FString> Names;
	TMap<uint32, ASpaceMMOCharacterPawn*> Pawns;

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
		Pawns.Add(It->GetUniqueID(), *It);
	}

	// The others on this body, to keep out of their way.
	TArray<FVector, TInlineAllocator<16>> Kin;

	for (TActorIterator<ASpaceMMOCreatureActor> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->BodyKey == BodyKey && !It->bDead)
		{
			Kin.Add(It->Direction);
		}
	}

	// Whoever has hurt it most, of those it can see. Going home, it notices nobody.
	Mind.AngryAt = Mind.Mode == ECreatureMode::Return ? 0 : Wounds.Angriest(Sightings);

	const uint32 Before = Mind.TargetId;
	const FVector Stood = Mind.Direction;

	if (IsShoved())
	{
		// It begins nothing on its way back; a moment after it has come to rest it may.
		Mind.SecondsToAttack = FMath::Max(Mind.SecondsToAttack, 2.0 * DeltaSeconds);
	}

	// Slowed (task 231), all of its going about is: the same creature with slower legs. Its attacks are not.
	FBackendCreatureKind Now = Kind;
	Now.WalkMetresPerSecond *= Effects->SpeedFactor();
	Now.RunMetresPerSecond *= Effects->SpeedFactor();

	const ECreatureEvent Event =
		FCreatureBrain::Step(Mind, Zone, Now, RadiusMetres, Sightings, Kin, Random, DeltaSeconds);

	if (IsShoved())
	{
		CarryShove(Stood, DeltaSeconds, RadiusMetres);
	}

	if (Event == ECreatureEvent::Attack)
	{
		const TArray<double> Blows = ClipBlowSeconds(Asset, Kind.AttackClip);
		const double Length = ClipSeconds(Asset, Kind.AttackClip);

		// A clip nobody has timed lands its one blow at once, rather than none at all.
		BlowsDue = Blows.IsEmpty() ? TArray<double>{0.0} : Blows;
		BlowsOn = Mind.TargetId;
		Mind.SecondsHeld = Length > 0.0 ? Length : 0.5;

		MulticastPlay(Kind.AttackClip);
	}
	else if (Event == ECreatureEvent::Home)
	{
		// The leash: whole again, and nobody's quarry.
		if (Health < MaxHealth || !Wounds.Wounds.IsEmpty())
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s is whole again (%d/%d), and forgets who hurt it."),
				*Asset, Index, *ZoneKey, Health, MaxHealth);
		}

		Health = MaxHealth;
		Wounds.Forget();
	}

	if (Event == ECreatureEvent::GaveUp || Event == ECreatureEvent::LostThem)
	{
		BlowsDue.Reset();
	}

	if (Event != ECreatureEvent::None)
	{
		// The transitions, with distances: what a playtest checks, and what a report of odd behaviour is read from.
		const uint32 Whom = Mind.TargetId != 0 ? Mind.TargetId : Before;
		const FCreatureSighting* const Them = Sightings.FindByPredicate(
			[Whom](const FCreatureSighting& Each) { return Each.Id == Whom; });
		const bool bNamed = Event == ECreatureEvent::Noticed || Event == ECreatureEvent::Startled
			|| Event == ECreatureEvent::Angered || Event == ECreatureEvent::Attack;

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s %s%s%s, %.1f m from home%s."),
			*Asset, Index, *ZoneKey, SpaceMMOCreature::EventName(Event),
			bNamed ? TEXT(" ") : TEXT(""),
			bNamed ? *Names.FindRef(Whom) : TEXT(""),
			FCreatureBrain::GroundMetres(Mind.Direction, Zone.Centre, RadiusMetres),
			Them != nullptr
				? *FString::Printf(TEXT(", them %.1f m away"), FCreatureBrain::GroundMetres(Mind.Direction, Them->Direction, RadiusMetres))
				: TEXT(""));
	}

	LandBlows(DeltaSeconds, Pawns, RadiusMetres);

	Direction = Mind.Direction;
	Heading = Mind.Heading;
	Gait = static_cast<uint8>(Mind.Gait);
	Quarry = Mind.Mode == ECreatureMode::Chase ? Pawns.FindRef(Mind.TargetId) : nullptr;
}

void ASpaceMMOCreatureActor::LandBlows(
	const double DeltaSeconds, const TMap<uint32, ASpaceMMOCharacterPawn*>& Pawns, const double RadiusMetres)
{
	for (int32 Blow = BlowsDue.Num() - 1; Blow >= 0; --Blow)
	{
		BlowsDue[Blow] -= DeltaSeconds;

		if (BlowsDue[Blow] > 0.0)
		{
			continue;
		}

		BlowsDue.RemoveAt(Blow);

		ASpaceMMOCharacterPawn* const Pawn = Pawns.FindRef(BlowsOn);
		USpaceMMOCombatComponent* const Combat = Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

		if (Combat == nullptr || Combat->IsDead())
		{
			continue;
		}

		const ASpaceMMOPlanetActor* const Here = FindPlanet();
		const FVector TheirDirection = Here != nullptr
			? (Pawn->GetSystemPosition().Kilometres - Here->GetPlanetConfig().Centre.Kilometres).GetSafeNormal()
			: FVector::ZeroVector;
		const double Apart = FCreatureBrain::GroundMetres(Mind.Direction, TheirDirection, RadiusMetres);

		if (Apart > FCreatureBrain::BlowReachMetres)
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d's blow falls short of %s, %.1f m away."),
				*Asset, Index, *Combat->GetDisplayName(), Apart);

			continue;
		}

		// A roll's untouchable start beats a blow as it beats a shot (ADR-0017): the counter capital.md promises.
		if (Pawn->IsUntouchable())
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d's blow goes through %s, dodging and untouchable."),
				*Asset, Index, *Combat->GetDisplayName());

			continue;
		}

		const FVector Along = FCreatureBrain::TangentToward(Mind.Direction, TheirDirection);

		Combat->TakeCreatureHit(Kind.Key, DisplayName, Kind.AttackDamage, Along.IsZero() ? Mind.Heading : Along);
	}
}

void ASpaceMMOCreatureActor::Shove(const FVector& Way, const double Metres)
{
	if (!HasAuthority() || bDead || Metres <= 0.0 || Way.IsNearlyZero())
	{
		return;
	}

	ShoveWay = Way.GetSafeNormal();
	ShoveMetres = Metres;
	ShoveSeconds = 0.0;
	ShovedFrom = Mind.Direction;

	// Not over an attack: the claws it is still swinging would land out of a flinch.
	if (BlowsDue.IsEmpty())
	{
		MulticastPlay(TEXT("Hurt"));
	}
}

bool ASpaceMMOCreatureActor::Interrupt()
{
	if (!HasAuthority() || bDead || BlowsDue.IsEmpty())
	{
		return false;
	}

	BlowsDue.Reset();

	// Stood through the flinch rather than through the swing it was stopped in. The time to its next was set as this one
	// began, so it is out a whole attack.
	const FString Flinch = TEXT("Hurt");
	Mind.SecondsHeld = ClipSeconds(Asset, Flinch);
	MulticastPlay(Flinch);

	return true;
}

void ASpaceMMOCreatureActor::CarryShove(const FVector& Stood, const double DeltaSeconds, const double RadiusMetres)
{
	const FWalkConfig Walk;
	const double Before = FCharacterWalkModel::ShoveDistance(ShoveSeconds, ShoveMetres, Walk);

	ShoveSeconds += DeltaSeconds;

	const double After = FCharacterWalkModel::ShoveDistance(ShoveSeconds, ShoveMetres, Walk);
	const FVector Along = FVector::VectorPlaneProject(ShoveWay, Stood).GetSafeNormal();

	Mind.Direction = FCreatureBrain::MoveAlong(Stood, Along, After - Before, RadiusMetres);
	Mind.Heading = FVector::VectorPlaneProject(Mind.Heading, Mind.Direction).GetSafeNormal();
	Mind.Gait = ECreatureGait::Still;

	if (ShoveSeconds >= Walk.ShoveSeconds)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s was shoved %.2f m in all."), *Asset, Index, *ZoneKey,
			FCreatureBrain::GroundMetres(ShovedFrom, Mind.Direction, RadiusMetres));

		ShoveMetres = 0.0;
	}
}

FCreatureHitResult ASpaceMMOCreatureActor::TakeHit(const USpaceMMOCombatComponent& From, const int32 Damage)
{
	FCreatureHitResult Result;

	if (!HasAuthority() || bDead || Kind.Key.IsEmpty() || Damage <= 0)
	{
		Result.HealthAfter = Health;
		return Result;
	}

	Result.Dealt = FMath::Min(Damage, Health);
	Health -= Result.Dealt;
	Result.HealthAfter = Health;
	Result.bKilled = Health <= 0;

	const AActor* const Shooter = From.GetOwner();

	Wounds.Add(Shooter != nullptr ? Shooter->GetUniqueID() : 0, From.GetCharacterId(), From.GetWeaponSkillKey(), Result.Dealt);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s takes %d from %s, left on %d/%d%s."),
		*Asset, Index, *ZoneKey, Result.Dealt, *From.GetDisplayName(), Health, MaxHealth,
		Result.bKilled ? TEXT(", and dies") : TEXT(""));

	if (!Result.bKilled)
	{
		return Result;
	}

	ShoveMetres = 0.0;

	FBackendFightReportCreatureKill Kill;
	Kill.CreatureKey = Kind.Key;
	Kill.At = FDateTime::UtcNow();
	Kill.Payees = Wounds.Payees();

	TArray<FString> Paid;

	for (const FBackendFightReportPayee& Payee : Kill.Payees)
	{
		Paid.Add(FString::Printf(TEXT("character %d with %s"), Payee.CharacterId, *Payee.WeaponSkillKey));
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s killed; its kill pays %s."),
		*Asset, Index, *ZoneKey, Paid.IsEmpty() ? TEXT("nobody") : *FString::Join(Paid, TEXT(", ")));

	if (USpaceMMOFightSubsystem* const Fight = GetWorld() != nullptr ? GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr)
	{
		Fight->NoteCreatureKill(Kill);
	}

	// Nothing marks or slows a corpse, nor what stands up in its place.
	Effects->ClearAfflictions();

	bDead = true;
	SecondsDead = 0.0;
	Wounds.Forget();
	BlowsDue.Reset();
	Mind.Gait = ECreatureGait::Still;
	Mind.TargetId = 0;
	Gait = static_cast<uint8>(ECreatureGait::Still);
	Quarry = nullptr;

	// A listen server or standalone game draws its own; clients from the replicated flag.
	OnRep_Dead();

	return Result;
}

void ASpaceMMOCreatureActor::Revive(const double RadiusMetres)
{
	bDead = false;
	bGone = false;
	SecondsDead = 0.0;
	Health = MaxHealth;
	Wounds.Forget();
	BlowsDue.Reset();

	Mind = FCreatureMind();
	Mind.Direction = FCreatureBrain::PointInZone(Zone, RadiusMetres, Random);
	Mind.Heading = FCreatureBrain::TangentToward(Mind.Direction, Zone.Centre);

	if (Mind.Heading.IsZero())
	{
		Mind.Heading = FVector::VectorPlaneProject(FVector::ForwardVector, Mind.Direction).GetSafeNormal();
	}

	Mind.SecondsLeft = Random.FRandRange(0.0, FCreatureBrain::PauseMaxSeconds);

	Direction = Mind.Direction;
	Heading = Mind.Heading;
	Gait = static_cast<uint8>(ECreatureGait::Still);
	SetActorHiddenInGame(false);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %s #%d of %s is back, %.1f m from its zone's centre."),
		*Asset, Index, *ZoneKey, FCreatureBrain::GroundMetres(Mind.Direction, Zone.Centre, RadiusMetres));

	OnRep_Dead();
}

void ASpaceMMOCreatureActor::OnRep_Dead()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	if (bDead)
	{
		SecondsToGait = 0.0f;
		Play(TEXT("Die"));

		return;
	}

	// Back: whatever it last played, Die included, gives way to its gait, and it is drawn where it now stands.
	Clip.Reset();
	SecondsToGait = 0.0f;
	PlayedGait = 0xFF;
	DrawnDirection = FVector::ZeroVector;
	PlayGait();
}

void ASpaceMMOCreatureActor::MulticastPlay_Implementation(const FString& InClip)
{
	if (GetNetMode() == NM_DedicatedServer || bDead)
	{
		return;
	}

	Play(InClip);
}

bool ASpaceMMOCreatureActor::ShotCapsule(FVector& OutBackKilometres, FVector& OutFrontKilometres, double& OutRadiusMetres)
{
	FCreatureShotShape Shape;
	const ASpaceMMOPlanetActor* const Here = FindPlanet();

	if (bDead || Here == nullptr || !ShotShapeOf(Asset, Shape))
	{
		return false;
	}

	const FPlanetConfig PlanetConfig = Here->GetPlanetConfig();
	const FPlanetTerrainConfig Terrain = Here->GetTerrainConfig();

	// Stood as it is drawn: on the ground's normal, facing the way the server says.
	const FSystemCoordinate Feet = FPlanetTerrain::SurfacePosition(PlanetConfig, Terrain, Direction);
	const FVector Up = FPlanetTerrain::SurfaceNormal(PlanetConfig, Terrain, Direction);
	FVector Forward = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();

	if (Forward.IsNearlyZero())
	{
		Forward = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	}

	const FVector Middle = Feet.Kilometres + Up * Shape.HeightMetres / 1000.0;

	OutBackKilometres = Middle - Forward * Shape.BackMetres / 1000.0;
	OutFrontKilometres = Middle + Forward * Shape.FrontMetres / 1000.0;
	OutRadiusMetres = Shape.RadiusMetres;

	return true;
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

	if (Here == nullptr || Origin == nullptr || bGone)
	{
		// Not until this machine has the planet: hidden rather than drawn at the origin. Nor once a corpse is gone.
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
