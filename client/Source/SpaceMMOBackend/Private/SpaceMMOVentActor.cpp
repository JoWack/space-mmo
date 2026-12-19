#include "SpaceMMOVentActor.h"

#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOGlow.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMORifle.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** The ring's box: a little wider than the blast reaches, so its soft edge is not cut, and deep enough for a slope. */
	constexpr double RingBoxMetres = 5.5;
	constexpr double RingDepthCentimetres = 90.0;

	/** How far from the middle the ring starts, in metres: about a body's own width. */
	constexpr double RingFromMetres = 0.4;

	/** How far off the ground the dust is let go, so its lower half is not in it. */
	constexpr double DustLiftCentimetres = 12.0;

	/** The flare's sizes across at its full swell, in centimetres; it starts at a third of them. */
	constexpr double CoreCentimetres = 9.0;
	constexpr double GlowCentimetres = 38.0;
	constexpr double HaloCentimetres = 80.0;

	/** Its owner, looking over the rifle, is shown a smaller one, as of the charge. */
	constexpr double OwnerSize = 0.6;

	/**
	 * The light, in candela, sized against the planet's 25 lux sun: at full heat the flare puts about 50 lux on the hands,
	 * and the blast about 35 on the ground a metre and a half out.
	 */
	constexpr double FlareCandela = 12.0;
	constexpr double BlastCandela = 80.0;

	FLinearColor Lit(const FLinearColor& Colour, const double Bright, const double Alpha)
	{
		return FLinearColor(static_cast<float>(Colour.R * Bright), static_cast<float>(Colour.G * Bright),
			static_cast<float>(Colour.B * Bright), static_cast<float>(Alpha));
	}

	UStaticMeshComponent* MakeShell(AActor* Owner, USceneComponent* Root, const TCHAR* Name, UStaticMesh* Mesh, const int32 Order)
	{
		UStaticMeshComponent* const Shell = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Shell->SetupAttachment(Root);
		Shell->SetStaticMesh(Mesh);
		Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shell->SetCastShadow(false);
		Shell->SetGenerateOverlapEvents(false);
		Shell->SetMobility(EComponentMobility::Movable);
		Shell->SetTranslucentSortPriority(Order);
		Shell->SetVisibility(false);

		return Shell;
	}
}

ASpaceMMOVentActor::ASpaceMMOVentActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// After the bodies have moved, so the flare is on the rifle and not where it was a frame ago.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	bReplicates = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// Made by SpaceMMOBuildShotEffects.
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DustAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_VentDust.NS_VentDust"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> JetsAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_VentJets.NS_VentJets"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SteamAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_VentSteam.NS_VentSteam"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingAsset(TEXT("/Game/Weapons/LaserRifle/FX/M_VentRing.M_VentRing"));

	DustSystem = DustAsset.Object;
	JetsSystem = JetsAsset.Object;
	SteamSystem = SteamAsset.Object;
	RingMaterial = RingAsset.Object;

	USceneComponent* const Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Halo = MakeShell(this, Root, TEXT("Halo"), Sphere.Object, 0);
	Glow = MakeShell(this, Root, TEXT("Glow"), Sphere.Object, 1);
	Core = MakeShell(this, Root, TEXT("Core"), Sphere.Object, 2);

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(0.0f);
	Light->SetAttenuationRadius(700.0f);
	Light->SetLightColor(FLinearColor(1.0f, 0.45f, 0.14f));
	Light->SetCastShadows(false);
	Light->SetVisibility(false);
}

double ASpaceMMOVentActor::RingMetres(const double Seconds)
{
	const double Left = 1.0 - FMath::Clamp(Seconds / RingSeconds, 0.0, 1.0);

	return RingFromMetres + (FSpaceMMOVent::ReachMetres - RingFromMetres) * (1.0 - Left * Left);
}

void ASpaceMMOVentActor::Begin(USpaceMMOCombatComponent& Of, const float InHeat)
{
	Combat = &Of;
	Pawn = Cast<ASpaceMMOCharacterPawn>(Of.GetOwner());
	Heat = FMath::Clamp(InHeat, 0.0f, 1.0f);
	Elapsed = 0.0;
	bBegun = true;

	for (UStaticMeshComponent* const Shell : {Core.Get(), Glow.Get(), Halo.Get()})
	{
		SpaceMMO::Glow::Apply(Shell, FLinearColor::Transparent);
	}
}

void ASpaceMMOVentActor::CallOff()
{
	Destroy();
}

bool ASpaceMMOVentActor::RiflePlace(FVector& OutWorld) const
{
	if (!Pawn.IsValid())
	{
		return false;
	}

	const USpaceMMOHeldWeapon* const Rifle = Pawn->FindComponentByClass<USpaceMMOHeldWeapon>();

	if (Rifle == nullptr || !Rifle->ShroudLocation(OutWorld))
	{
		OutWorld = Pawn->GetActorLocation()
			+ Pawn->GetSurfaceNormal().GetSafeNormal() * Pawn->GetBodyHeightCentimetres() * 0.7;
	}

	return true;
}

bool ASpaceMMOVentActor::IsRifleSeen() const
{
	const USpaceMMOHeldWeapon* const Rifle = Pawn.IsValid() ? Pawn->FindComponentByClass<USpaceMMOHeldWeapon>() : nullptr;

	return Rifle != nullptr && Rifle->IsVisible();
}

UNiagaraComponent* ASpaceMMOVentActor::Burst(UNiagaraSystem* System, const FVector& World, const FLinearColor& Tint)
{
	if (System == nullptr)
	{
		return nullptr;
	}

	// Its cone is its X, as the bolt's bursts' is: the planet's up there.
	UNiagaraComponent* const Made = UNiagaraFunctionLibrary::SpawnSystemAttached(System, RootComponent, NAME_None, World,
		FRotationMatrix::MakeFromX(Up).Rotator(), EAttachLocation::KeepWorldPosition, false, false, ENCPoolMethod::None, true);

	if (Made != nullptr)
	{
		Made->SetVariableLinearColor(TEXT("User.Tint"), Tint);
		Made->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
		Made->Activate(true);
	}

	return Made;
}

void ASpaceMMOVentActor::Blast()
{
	bBlasted = true;

	const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (Origin == nullptr || !Pawn.IsValid())
	{
		return;
	}

	BlastPosition = Pawn->GetSystemPosition();
	Up = Pawn->GetSurfaceNormal().GetSafeNormal();

	const FVector Feet = Origin->ToWorldLocation(BlastPosition);
	FVector Shroud = Feet;
	RiflePlace(Shroud);
	ShroudPosition = FSystemCoordinate::FromLocalCentimetres(Shroud, Origin->GetRenderOrigin());

	const float Strong = Strength(Heat);

	SetActorLocation(Feet);

	Dust = Burst(DustSystem, Feet + Up * DustLiftCentimetres, FLinearColor(1.0f, 1.0f, 1.0f, Strong));

	if (IsRifleSeen())
	{
		Jets = Burst(JetsSystem, Shroud, FLinearColor(Strong, Strong, Strong, 1.0f));
		Steam = Burst(SteamSystem, Shroud, FLinearColor(1.0f, 1.0f, 1.0f, Strong));
	}

	if (RingMaterial != nullptr)
	{
		RingLook = UMaterialInstanceDynamic::Create(RingMaterial, this);

		Ring = NewObject<UDecalComponent>(this, TEXT("Ring"));
		Ring->SetupAttachment(RootComponent);
		Ring->SetDecalMaterial(RingLook);
		Ring->DecalSize = FVector(RingDepthCentimetres, RingBoxMetres * 100.0, RingBoxMetres * 100.0);
		Ring->RegisterComponent();

		// A decal projects along its X: into the ground.
		Ring->SetWorldLocationAndRotation(Feet, FRotationMatrix::MakeFromX(-Up).Rotator());
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Vent: %s's blast at %.0f heat: %s, %s%s, a ring to %.1f m."), *GetNameSafe(Pawn.Get()),
		Heat * 100.0f, Dust != nullptr ? TEXT("dust") : TEXT("no dust"),
		Jets != nullptr ? TEXT("jets") : TEXT("no jets"), Steam != nullptr ? TEXT(" and steam") : TEXT(""),
		Ring != nullptr ? RingMetres(RingSeconds) : 0.0);
}

void ASpaceMMOVentActor::ShowFlare(const double Share, const double Fade)
{
	FVector At;

	// On the rifle after the blast too: it is the shroud still glowing.
	const bool bShown = Fade > 0.0 && IsRifleSeen() && RiflePlace(At);

	for (UStaticMeshComponent* const Shell : {Core.Get(), Glow.Get(), Halo.Get()})
	{
		Shell->SetVisibility(bShown);
	}

	if (!bShown)
	{
		return;
	}

	const double Strong = Strength(Heat);
	const double Size = (0.33 + 0.67 * Share) * (0.6 + 0.4 * Heat) * (Pawn->IsLocallyControlled() ? OwnerSize : 1.0);
	const FLinearColor Orange = SpaceMMO::Rifle::ChargeRisingColour();
	const FLinearColor White = FLinearColor::White * 0.65f + Orange * 0.35f;

	const auto Put = [&At, Size](UStaticMeshComponent* const Shell, const double Across, const FLinearColor& Colour)
	{
		// The engine's sphere is 100 units across.
		Shell->SetWorldLocation(At);
		Shell->SetWorldScale3D(FVector(Across * Size / 100.0));
		SpaceMMO::Glow::SetColour(Shell, Colour);
	};

	// Faint by opacity, never by colour: a shell darker than the sunlit ground behind it turns grey (task 232).
	Put(Core, CoreCentimetres, Lit(White, 24.0, Share * Fade));
	Put(Glow, GlowCentimetres, Lit(Orange, 40.0, 0.3 * Strong * Share * Fade));
	Put(Halo, HaloCentimetres, Lit(Orange, 30.0, 0.09 * Strong * Share * Fade));
}

void ASpaceMMOVentActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bBegun)
	{
		return;
	}

	const bool bGone = !Pawn.IsValid() || !Combat.IsValid();

	// Killed, or gone, while it flared: no blast, as on the server.
	if (!bBlasted && (bGone || Combat->IsDead()))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Vent: called off, %s."), bGone ? TEXT("its user is gone") : TEXT("they died in the flare"));
		Destroy();

		return;
	}

	Elapsed += DeltaSeconds * SpaceMMO::ShotEffects::Speed();

	const double Since = Elapsed - FSpaceMMOVent::FlareSeconds;

	if (Since < 0.0)
	{
		const double Share = FMath::Square(Elapsed / FSpaceMMOVent::FlareSeconds);
		FVector At;

		ShowFlare(Share, 1.0);

		if (RiflePlace(At))
		{
			Light->SetWorldLocation(At);
			Light->SetIntensity(static_cast<float>(FlareCandela * Strength(Heat) * Share));
			Light->SetVisibility(true);
		}

		return;
	}

	if (!bBlasted)
	{
		Blast();
	}

	if (Since >= GoneSeconds)
	{
		Destroy();

		return;
	}

	const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (Origin == nullptr)
	{
		return;
	}

	const FVector Feet = Origin->ToWorldLocation(BlastPosition);
	const FVector Shroud = Origin->ToWorldLocation(ShroudPosition);

	SetActorLocation(Feet);
	ShowFlare(1.0, FMath::Square(FMath::Clamp(1.0 - Since / JetGlowSeconds, 0.0, 1.0)));

	const double GroundGlow = FMath::Square(FMath::Clamp(1.0 - Since / GroundGlowSeconds, 0.0, 1.0));

	Light->SetWorldLocation(Feet + Up * 100.0);
	Light->SetIntensity(static_cast<float>(BlastCandela * Strength(Heat) * GroundGlow));
	Light->SetVisibility(GroundGlow > 0.0);

	if (RingLook != nullptr)
	{
		const double Edge = FMath::Clamp(1.0 - Since / EdgeSeconds, 0.0, 1.0);

		RingLook->SetScalarParameterValue(TEXT("Radius"), static_cast<float>(RingMetres(Since) / RingBoxMetres));
		RingLook->SetScalarParameterValue(TEXT("Edge"), static_cast<float>(Edge * Strength(Heat)));
		RingLook->SetScalarParameterValue(TEXT("Ground"), static_cast<float>(GroundGlow * Strength(Heat)));
		Ring->SetVisibility(Edge > 0.0 || GroundGlow > 0.0);
	}

	// Niagara keeps its own clock, so a slowed picture slows it too.
	for (UNiagaraComponent* const Each : {Dust.Get(), Jets.Get(), Steam.Get()})
	{
		if (Each != nullptr)
		{
			Each->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
			Each->SetWorldLocation(Each == Dust.Get() ? Feet + Up * DustLiftCentimetres : Shroud);
		}
	}
}
