#include "SpaceMMOShockActor.h"

#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOGlow.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMORifle.h"
#include "SpaceMMOShockArcs.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/**
	 * The bones worth an arc: the big ones of a person, and the predator's, whose tail is half of it. A body with few of
	 * these uses all it has. Fingers are left out, or most arcs would be between two of them.
	 */
	const TCHAR* const ShockBones[] = {
		TEXT("head"), TEXT("neck_01"), TEXT("neck"), TEXT("spine_05"), TEXT("spine_03"), TEXT("spine_02"), TEXT("spine_01"),
		TEXT("pelvis"), TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("forearm_l"),
		TEXT("forearm_r"), TEXT("hand_l"), TEXT("hand_r"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
		TEXT("foot_l"), TEXT("foot_r"), TEXT("tail_02"), TEXT("tail_04")};

	constexpr int32 FewestShockBones = 6;

	/** How far apart two bones may be for an arc between them. */
	constexpr double ShortestArcCentimetres = 20.0;
	constexpr double LongestArcCentimetres = 80.0;

	/** The ground's two: how far from the feet they start and reach, and how far off it they are. */
	constexpr double GroundFromCentimetres = 15.0;
	constexpr double GroundReachCentimetres = 60.0;
	constexpr double GroundLiftCentimetres = 4.0;
	constexpr int32 GroundArcs = 2;

	/** The pool of light: half across, and how deep its box goes for a slope. */
	constexpr double PoolCentimetres = 85.0;
	constexpr double PoolDepthCentimetres = 60.0;

	/** The burst's light across, at first and at its largest, and how many arcs fly off it, how far. */
	constexpr double BurstGlowFrom = 26.0;
	constexpr double BurstGlowTo = 42.0;
	constexpr double BurstHaloScale = 2.1;
	constexpr int32 BurstArcs = 5;
	constexpr double BurstArcCentimetres = 40.0;

	UStaticMeshComponent* MakeBall(AActor* Owner, USceneComponent* Root, const TCHAR* Name, UStaticMesh* Mesh, const int32 Order)
	{
		UStaticMeshComponent* const Ball = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Ball->SetupAttachment(Root);
		Ball->SetStaticMesh(Mesh);
		Ball->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ball->SetCastShadow(false);
		Ball->SetGenerateOverlapEvents(false);
		Ball->SetMobility(EComponentMobility::Movable);
		Ball->SetTranslucentSortPriority(Order);
		Ball->SetVisibility(false);

		return Ball;
	}

	FActorSpawnParameters LookParameters()
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		return Parameters;
	}
}

ASpaceMMOShockActor::ASpaceMMOShockActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// After the bodies have moved, so the arcs are on them and not where they were a frame ago.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	bReplicates = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// Made by SpaceMMOBuildShotEffects. The smoke is Vent's steam, darkened.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PoolAsset(TEXT("/Game/Weapons/LaserRifle/FX/M_ShockPool.M_ShockPool"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SmokeAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_VentSteam.NS_VentSteam"));

	PoolMaterial = PoolAsset.Object;
	SmokeSystem = SmokeAsset.Object;

	USceneComponent* const Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Arcs = CreateDefaultSubobject<USpaceMMOShockArcs>(TEXT("Arcs"));
	Arcs->SetupAttachment(Root);

	Halo = MakeBall(this, Root, TEXT("Halo"), Sphere.Object, 0);
	Glow = MakeBall(this, Root, TEXT("Glow"), Sphere.Object, 1);
}

int32 ASpaceMMOShockActor::ArcsOver(const double SecondsLeft)
{
	if (SecondsLeft <= 0.0)
	{
		return 0;
	}

	return FSpaceMMODisruptor::SlowSeconds - SecondsLeft < FreshSeconds
		? 4 : 1 + FMath::RoundToInt32(2.4 * FMath::Clamp(SecondsLeft / FSpaceMMODisruptor::SlowSeconds, 0.0, 1.0));
}

void ASpaceMMOShockActor::FollowSlow(AActor& Slowed, USkeletalMeshComponent* Body, TWeakObjectPtr<ASpaceMMOShockActor>& Look)
{
	UWorld* const World = Slowed.GetWorld();
	const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(&Slowed);

	if (Look.IsValid() || World == nullptr || World->GetNetMode() == NM_DedicatedServer || Effects == nullptr
		|| Effects->SlowSecondsLeft() <= 0.0)
	{
		return;
	}

	if (ASpaceMMOShockActor* const Made =
		World->SpawnActor<ASpaceMMOShockActor>(StaticClass(), FTransform(Slowed.GetActorLocation()), LookParameters()))
	{
		Look = Made;
		Made->BeginSlow(Slowed, Body);
	}
}

ASpaceMMOShockActor* ASpaceMMOShockActor::BurstCharge(USpaceMMOCombatComponent& Combat, const float Charge)
{
	UWorld* const World = Combat.GetWorld();
	const ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(Combat.GetOwner());
	const USpaceMMOHeldWeapon* const Rifle = Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOHeldWeapon>() : nullptr;

	FVector Muzzle;

	if (World == nullptr || Rifle == nullptr || !Rifle->IsVisible() || !Rifle->MuzzleLocation(Muzzle))
	{
		return nullptr;
	}

	ASpaceMMOShockActor* const Made =
		World->SpawnActor<ASpaceMMOShockActor>(StaticClass(), FTransform(Muzzle), LookParameters());

	if (Made != nullptr)
	{
		Made->BeginBurst(Muzzle, Pawn->GetSurfaceNormal().GetSafeNormal(), Charge);
	}

	return Made;
}

void ASpaceMMOShockActor::BeginSlow(AActor& Slowed, USkeletalMeshComponent* const InBody)
{
	Over = &Slowed;
	Body = InBody;

	if (InBody != nullptr)
	{
		for (const TCHAR* const Bone : ShockBones)
		{
			if (InBody->GetBoneIndex(Bone) != INDEX_NONE)
			{
				Bones.Add(Bone);
			}
		}

		if (Bones.Num() < FewestShockBones)
		{
			Bones.Reset();

			for (int32 Index = 0; Index < InBody->GetNumBones(); ++Index)
			{
				const FName Bone = InBody->GetBoneName(Index);

				if (!Bone.ToString().StartsWith(TEXT("ik_")) && Bone != TEXT("root"))
				{
					Bones.Add(Bone);
				}
			}
		}
	}

	if (PoolMaterial != nullptr)
	{
		PoolLook = UMaterialInstanceDynamic::Create(PoolMaterial, this);

		Pool = NewObject<UDecalComponent>(this, TEXT("Pool"));
		Pool->SetupAttachment(RootComponent);
		Pool->SetDecalMaterial(PoolLook);
		Pool->DecalSize = FVector(PoolDepthCentimetres, PoolCentimetres, PoolCentimetres);
		Pool->RegisterComponent();
	}

	DrawSlow();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Shock: %s is slowed, drawn with %d arcs between %d bones%s."),
		*GetNameSafe(&Slowed), Arcs->GetArcsDrawn(), Bones.Num(), Pool != nullptr ? TEXT(" and a pool of light") : TEXT(""));
}

void ASpaceMMOShockActor::BeginBurst(const FVector& MuzzleWorld, const FVector& Up, const float InCharge)
{
	Charge = FMath::Clamp(InCharge, 0.0f, 1.0f);

	if (const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>())
	{
		BurstPosition = FSystemCoordinate::FromLocalCentimetres(MuzzleWorld, Origin->GetRenderOrigin());
	}

	SpaceMMO::Glow::Apply(Glow, FLinearColor::Transparent);
	SpaceMMO::Glow::Apply(Halo, FLinearColor::Transparent);

	if (SmokeSystem != nullptr)
	{
		Smoke = UNiagaraFunctionLibrary::SpawnSystemAttached(SmokeSystem, RootComponent, NAME_None, MuzzleWorld,
			FRotationMatrix::MakeFromX(Up).Rotator(), EAttachLocation::KeepWorldPosition, false, false, ENCPoolMethod::None, true);

		if (Smoke != nullptr)
		{
			Smoke->SetVariableLinearColor(TEXT("User.Tint"), FLinearColor(0.35f, 0.35f, 0.37f, 1.0f));
			Smoke->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
			Smoke->Activate(true);
		}
	}

	DrawBurst();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Shock: a charge %.0f%% full bursts at the muzzle, %d arcs%s."),
		Charge * 100.0f, Arcs->GetArcsDrawn(), Smoke != nullptr ? TEXT(" and smoke") : TEXT(""));
}

void ASpaceMMOShockActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Elapsed += DeltaSeconds * SpaceMMO::ShotEffects::Speed();

	if (Charge >= 0.0f)
	{
		DrawBurst();
	}
	else
	{
		DrawSlow();
	}
}

void ASpaceMMOShockActor::DrawSlow()
{
	const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Over.Get());
	const double Left = Effects != nullptr ? Effects->SlowSecondsLeft() : 0.0;

	// Run out, or cleared by a death, or they went out of this machine's sight.
	if (Left <= 0.0)
	{
		Destroy();

		return;
	}

	SetActorLocation(Over->GetActorLocation());

	const FVector Up = Over->GetActorUpVector();
	const double Share = FMath::Clamp(Left / FSpaceMMODisruptor::SlowSeconds, 0.0, 1.0);
	const bool bFresh = FSpaceMMODisruptor::SlowSeconds - Left < FreshSeconds;
	const int32 Jump = FMath::FloorToInt32(Left * CrawlJumpsPerSecond);

	// Not over a body that is not drawn, which is their own in first person: the arcs would hang in front of their eyes.
	const bool bBodySeen = Body.IsValid() && Body->IsVisible() && !Over->IsHidden();

	TArray<FSpaceMMOShockArc> Wanted;

	for (int32 Which = 0; bBodySeen && Bones.Num() > 1 && Which < ArcsOver(Left); ++Which)
	{
		// Once it has settled they come and go.
		if (!bFresh && USpaceMMOShockArcs::Chance(Jump, 100 + Which) < 0.3)
		{
			continue;
		}

		const int32 First = FMath::Min(static_cast<int32>(USpaceMMOShockArcs::Chance(Jump, Which * 2) * Bones.Num()), Bones.Num() - 1);
		const FVector From = Body->GetBoneLocation(Bones[First]);
		const int32 Start = static_cast<int32>(USpaceMMOShockArcs::Chance(Jump, Which * 2 + 1) * Bones.Num());

		// The first bone a fair way off, looking round from a chance one.
		for (int32 Along = 0; Along < Bones.Num(); ++Along)
		{
			const FVector To = Body->GetBoneLocation(Bones[(Start + Along) % Bones.Num()]);
			const double Apart = FVector::Distance(From, To);

			if (Apart >= ShortestArcCentimetres && Apart <= LongestArcCentimetres)
			{
				FSpaceMMOShockArc& Made = Wanted.AddDefaulted_GetRef();
				Made.From = From;
				Made.To = To;
				Made.WidthCentimetres = bFresh ? 5.5 : 3.5;

				break;
			}
		}
	}

	FVector Aside;
	FVector Ahead;
	Up.FindBestAxisVectors(Aside, Ahead);

	for (int32 Which = 0; bBodySeen && Which < GroundArcs; ++Which)
	{
		const double Way = 2.0 * UE_DOUBLE_PI * USpaceMMOShockArcs::Chance(Jump, 200 + Which);
		const FVector Out = Aside * FMath::Cos(Way) + Ahead * FMath::Sin(Way);
		const FVector Feet = Over->GetActorLocation() + Up * GroundLiftCentimetres;

		FSpaceMMOShockArc& Made = Wanted.AddDefaulted_GetRef();
		Made.From = Feet + Out * GroundFromCentimetres;
		Made.To = Feet + Out * (GroundFromCentimetres + (GroundReachCentimetres - GroundFromCentimetres)
			* (0.5 + 0.5 * USpaceMMOShockArcs::Chance(Jump, 300 + Which)));
		Made.WidthCentimetres = 3.0;
	}

	FVector Eye = FVector::ZeroVector;
	USpaceMMOShockArcs::EyeOf(GetWorld(), Eye);

	Arcs->Draw(Wanted, Eye, Jump, static_cast<float>(0.9 * (0.55 + 0.45 * Share)));

	if (Pool != nullptr)
	{
		// A decal projects along its X: into the ground.
		Pool->SetWorldLocationAndRotation(Over->GetActorLocation(), FRotationMatrix::MakeFromX(-Up).Rotator());
		Pool->SetVisibility(!Over->IsHidden());
		PoolLook->SetScalarParameterValue(TEXT("Strength"), static_cast<float>(0.4 + 0.6 * Share));
	}
}

void ASpaceMMOShockActor::DrawBurst()
{
	if (Elapsed >= BurstGoneSeconds)
	{
		Destroy();

		return;
	}

	const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (Origin == nullptr)
	{
		return;
	}

	const FVector Muzzle = Origin->ToWorldLocation(BurstPosition);
	const double Through = FMath::Clamp(Elapsed / BurstSeconds, 0.0, 1.0);
	const double Fade = 1.0 - Through;

	SetActorLocation(Muzzle);

	// As large as the charge was full.
	const double Full = 0.5 + 0.5 * Charge;
	const double Across = FMath::Lerp(BurstGlowFrom, BurstGlowTo, Through) * Full;
	const FLinearColor Orange = SpaceMMO::Rifle::ChargeRisingColour();

	const auto Put = [&](UStaticMeshComponent* const Ball, const double Size, const double Bright, const double Solid)
	{
		Ball->SetWorldLocation(Muzzle);
		Ball->SetWorldScale3D(FVector(Size / 100.0));
		Ball->SetVisibility(Fade > 0.0);

		// Faint by opacity, never by colour, or it darkens the sand behind it (task 232).
		SpaceMMO::Glow::SetColour(Ball, FLinearColor(static_cast<float>(Orange.R * Bright), static_cast<float>(Orange.G * Bright),
			static_cast<float>(Orange.B * Bright), static_cast<float>(Solid * Fade)));
	};

	Put(Glow, Across, 32.0, 0.6);
	Put(Halo, Across * BurstHaloScale, 26.0, 0.16);

	FVector Eye = FVector::ZeroVector;
	USpaceMMOShockArcs::EyeOf(GetWorld(), Eye);

	Arcs->Draw(Fade > 0.0 ? USpaceMMOShockArcs::Star(Muzzle, Eye, BurstArcs, BurstArcCentimetres * Full) : TArray<FSpaceMMOShockArc>(),
		Eye, FMath::FloorToInt32(Elapsed * BurstJumpsPerSecond), static_cast<float>(Fade));

	if (Smoke != nullptr)
	{
		Smoke->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
		Smoke->SetWorldLocation(Muzzle);
	}
}
