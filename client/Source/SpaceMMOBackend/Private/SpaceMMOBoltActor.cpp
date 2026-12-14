#include "SpaceMMOBoltActor.h"

#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOGlow.h"
#include "SpaceMMORenderOrigin.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Laser red-orange, bright enough to read against a lit desert at range. Linear, and over 1 to glow. */
	const FLinearColor BoltColour(6.0f, 1.2f, 0.25f, 1.0f);

	/** The streak's middle, and the flash's first instant: white, a little warm. */
	const FLinearColor WhiteHot(10.0f, 8.5f, 6.5f, 1.0f);

	/** The engine's cylinder is 100 units tall and 100 across. */
	constexpr double MeshUnits = 100.0;

	/** A streak about four centimetres across, its core under two. */
	constexpr double StreakWidthCentimetres = 4.0;
	constexpr double CoreWidthCentimetres = 1.5;

	/** The flash, at its largest, across: about a dinner plate. */
	constexpr double FlashCentimetres = 30.0;

	/** How deep a scorch's box reaches either side of the surface, so a bump does not cut it off. */
	constexpr double ScorchDepthCentimetres = 8.0;

	float GSpeed = 1.0f;

	void SpeedChanged(IConsoleVariable* Variable)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Shot effects: playing at %.3f of their speed."), SpaceMMO::ShotEffects::Speed());
	}

	FAutoConsoleVariableRef CVarSpeed(
		TEXT("SpaceMMO.ShotEffects.Speed"),
		GSpeed,
		TEXT("How fast the rifle's shot effects play, 1 normally: lower to catch a muzzle flash in a picture. Visual only."),
		FConsoleVariableDelegate::CreateStatic(&SpeedChanged));

	UStaticMeshComponent* MakePart(AActor* Owner, const TCHAR* Name, UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(false);
		Part->SetGenerateOverlapEvents(false);
		Part->SetMobility(EComponentMobility::Movable);

		return Part;
	}
}

float SpaceMMO::ShotEffects::Speed()
{
	return FMath::Max(0.001f, GSpeed);
}

const TCHAR* LexToString(const ESpaceMMOBoltEnd End)
{
	switch (End)
	{
	case ESpaceMMOBoltEnd::Ground:
		return TEXT("the ground");
	case ESpaceMMOBoltEnd::Cover:
		return TEXT("cover");
	case ESpaceMMOBoltEnd::Somebody:
		return TEXT("somebody");
	default:
		return TEXT("nothing");
	}
}

ASpaceMMOBoltActor::ASpaceMMOBoltActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// Each client draws its own from the server's multicast; there is nothing to replicate.
	bReplicates = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// Made by SpaceMMOBuildShotEffects from Niagara's lightweight burst template, and its scorch decal.
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> SparksAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_BoltSparks.NS_BoltSparks"));
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> DustAsset(TEXT("/Game/Weapons/LaserRifle/FX/NS_BoltDust.NS_BoltDust"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ScorchAsset(TEXT("/Game/Weapons/LaserRifle/FX/M_BoltScorch.M_BoltScorch"));

	SparksSystem = SparksAsset.Object;
	DustSystem = DustAsset.Object;
	ScorchMaterial = ScorchAsset.Object;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Streak = MakePart(this, TEXT("Streak"), Cylinder.Object);
	Streak->SetupAttachment(Root);

	// Inside the streak, so drawn after it, or the streak's glow would cover it from some angles and not others.
	Core = MakePart(this, TEXT("Core"), Cylinder.Object);
	Core->SetupAttachment(Root);
	Core->SetTranslucentSortPriority(1);

	Flash = MakePart(this, TEXT("Flash"), Sphere.Object);
	Flash->SetupAttachment(Root);
	Flash->SetVisibility(false);
}

void ASpaceMMOBoltActor::Launch(const FSystemCoordinate& Start, const FSystemCoordinate& End, const ESpaceMMOBoltEnd InEndedOn,
	const FVector& Normal, const FVector& Up)
{
	StartPosition = Start;
	EndPosition = End;
	LengthMetres = FVector::Distance(Start.Kilometres, End.Kilometres) * 1000.0;
	EndedOn = InEndedOn;
	SurfaceNormal = Normal.IsNearlyZero() ? Up.GetSafeNormal() : Normal.GetSafeNormal();
	PlanetUp = Up.IsNearlyZero() ? FVector::UpVector : Up.GetSafeNormal();
	bLaunched = true;
	bLanded = false;
	Elapsed = 0.0;

	// The prototyping kit's glow, unlit and translucent. Its colour goes on the part, where the material reads it: set on
	// a material instance, as it was from 194 until 19 October, it was ignored and the bolt drew grey-white (SpaceMMOGlow).
	SpaceMMO::Glow::Apply(Streak, BoltColour);
	SpaceMMO::Glow::Apply(Core, WhiteHot);
	SpaceMMO::Glow::Apply(Flash, WhiteHot);

	Place();
}

double ASpaceMMOBoltActor::SinceLanded() const
{
	return Elapsed - LengthMetres / SpeedMetresPerSecond;
}

bool ASpaceMMOBoltActor::IsFlashing() const
{
	return bLanded && EndedOn != ESpaceMMOBoltEnd::Air && SinceLanded() < FlashSeconds;
}

void ASpaceMMOBoltActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bLaunched)
	{
		return;
	}

	Elapsed += DeltaSeconds * SpaceMMO::ShotEffects::Speed();

	// Niagara keeps its own clock, so the slow-down is handed to it too: without this the sparks and dust were over
	// at full speed while the rest crawled, and a slowed picture showed none of them (14 December).
	for (UNiagaraComponent* const Burst : {Sparks.Get(), Dust.Get()})
	{
		if (Burst != nullptr)
		{
			Burst->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
		}
	}

	if (bLanded)
	{
		const double Since = SinceLanded();

		if (Scorch != nullptr && Since >= ScorchSeconds)
		{
			EndScorch();
		}

		const bool bBusy = EndedOn != ESpaceMMOBoltEnd::Air
			&& (Since < FlashSeconds
				|| (Sparks != nullptr && Since < SparksSeconds)
				|| (Dust != nullptr && Since < DustSeconds)
				|| Scorch != nullptr);

		if (!bBusy)
		{
			Destroy();

			return;
		}
	}

	Place();
}

UNiagaraComponent* ASpaceMMOBoltActor::Burst(UNiagaraSystem* System, const FVector& EndWorld)
{
	if (System == nullptr)
	{
		return nullptr;
	}

	// Its cone is its Z, so Z goes along the surface's normal; its gravity is the planet's down there, which no world
	// axis is.
	UNiagaraComponent* const Made = UNiagaraFunctionLibrary::SpawnSystemAttached(System, RootComponent, NAME_None,
		EndWorld, FRotationMatrix::MakeFromZ(SurfaceNormal).Rotator(), EAttachLocation::KeepWorldPosition,
		false, false, ENCPoolMethod::None, true);

	if (Made != nullptr)
	{
		Made->SetVariableVec3(TEXT("User.Gravity"), -PlanetUp * 980.0);
		Made->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
		Made->Activate(true);
	}

	return Made;
}

void ASpaceMMOBoltActor::Land(const FVector& EndWorld)
{
	bLanded = true;

	if (EndedOn == ESpaceMMOBoltEnd::Air)
	{
		return;
	}

	Sparks = Burst(SparksSystem, EndWorld);

	int32 Kept = 0;

	if (EndedOn == ESpaceMMOBoltEnd::Ground)
	{
		Dust = Burst(DustSystem, EndWorld);

		if (ScorchMaterial != nullptr)
		{
			ScorchLook = UMaterialInstanceDynamic::Create(ScorchMaterial, this);

			Scorch = NewObject<UDecalComponent>(this, TEXT("Scorch"));
			Scorch->SetupAttachment(RootComponent);
			Scorch->SetDecalMaterial(ScorchLook);
			Scorch->DecalSize = FVector(ScorchDepthCentimetres, ScorchCentimetres * 0.5, ScorchCentimetres * 0.5);
			Scorch->RegisterComponent();

			// A decal projects along its X: into the ground.
			Scorch->SetWorldLocationAndRotation(EndWorld, FRotationMatrix::MakeFromX(-SurfaceNormal).Rotator());

			ScorchMadeSeconds = GetWorld()->GetTimeSeconds();

			// The oldest give way, so a long fight leaves a few marks rather than a carpet.
			TArray<ASpaceMMOBoltActor*> Scorched;

			for (TActorIterator<ASpaceMMOBoltActor> It(GetWorld()); It; ++It)
			{
				if (It->Scorch != nullptr)
				{
					Scorched.Add(*It);
				}
			}

			Scorched.Sort([](const ASpaceMMOBoltActor& A, const ASpaceMMOBoltActor& B)
			{
				return A.ScorchMadeSeconds < B.ScorchMadeSeconds;
			});

			for (int32 Index = 0; Index < Scorched.Num() - MaxScorches; ++Index)
			{
				Scorched[Index]->EndScorch();
			}

			Kept = FMath::Min(Scorched.Num(), MaxScorches);
		}
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Bolt: lands on %s after %.1f m: a flash, %s%s%s."),
		LexToString(EndedOn), LengthMetres,
		Sparks != nullptr ? TEXT("sparks") : TEXT("no sparks"),
		Dust != nullptr ? TEXT(", dust") : TEXT(""),
		Scorch != nullptr ? *FString::Printf(TEXT(" and a scorch, %d of %d kept"), Kept, MaxScorches) : TEXT(""));
}

void ASpaceMMOBoltActor::EndScorch()
{
	if (Scorch != nullptr)
	{
		Scorch->DestroyComponent();
		Scorch = nullptr;
	}
}

void ASpaceMMOBoltActor::Place()
{
	const UWorld* World = GetWorld();

	const USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (Origin == nullptr || LengthMetres <= 0.0)
	{
		return;
	}

	const FVector Start = Origin->ToWorldLocation(StartPosition);
	const FVector End = Origin->ToWorldLocation(EndPosition);
	const FVector Direction = (End - Start).GetSafeNormal();

	// The head runs from the muzzle to the end; the tail follows a streak's length behind, never before the muzzle.
	const double Travelled = FMath::Min(LengthMetres, Elapsed * SpeedMetresPerSecond);
	const double Tail = FMath::Max(0.0, Travelled - StreakMetres);
	const double Shown = Travelled - Tail;

	SetActorLocation(Start);

	const bool bInFlight = Travelled < LengthMetres;

	if (!bInFlight && !bLanded)
	{
		Land(End);
	}

	Streak->SetVisibility(bInFlight && Shown > 0.0);
	Core->SetVisibility(bInFlight && Shown > 0.0);

	if (Shown > 0.0)
	{
		// The cylinder stands on its middle along Z; laid along the shot and stretched to the streak.
		const FVector Middle = Direction * (Tail + Shown * 0.5) * 100.0;
		const FRotator Along = FRotationMatrix::MakeFromZ(Direction).Rotator();

		Streak->SetRelativeLocation(Middle);
		Streak->SetWorldRotation(Along);
		Streak->SetRelativeScale3D(FVector(
			StreakWidthCentimetres / MeshUnits, StreakWidthCentimetres / MeshUnits, Shown * 100.0 / MeshUnits));

		Core->SetRelativeLocation(Middle);
		Core->SetWorldRotation(Along);
		Core->SetRelativeScale3D(FVector(
			CoreWidthCentimetres / MeshUnits, CoreWidthCentimetres / MeshUnits, Shown * 100.0 / MeshUnits));
	}

	// Where it landed, on anything but air: a quick flash that swells and goes from white to the bolt's orange.
	const bool bFlashing = IsFlashing();

	Flash->SetVisibility(bFlashing);

	if (bFlashing)
	{
		const double Through = FMath::Clamp(SinceLanded() / FlashSeconds, 0.0, 1.0);
		const double Size = FlashCentimetres * (0.4 + 0.6 * Through);

		Flash->SetWorldLocation(End);
		Flash->SetRelativeScale3D(FVector(Size / MeshUnits));
		SpaceMMO::Glow::SetColour(Flash, FMath::Lerp(WhiteHot, BoltColour, static_cast<float>(Through)));
	}

	// The landing's parts stay where it landed when the render origin moves.
	for (USceneComponent* const Part : {static_cast<USceneComponent*>(Sparks.Get()), static_cast<USceneComponent*>(Dust.Get())})
	{
		if (Part != nullptr)
		{
			Part->SetWorldLocation(End);
		}
	}

	if (Scorch != nullptr)
	{
		const double Since = SinceLanded();
		const double Glow = FMath::Square(FMath::Clamp(1.0 - Since / ScorchGlowSeconds, 0.0, 1.0));
		const double Fade = FMath::Clamp((ScorchSeconds - Since) / ScorchFadeSeconds, 0.0, 1.0);

		Scorch->SetWorldLocation(End);
		ScorchLook->SetScalarParameterValue(TEXT("Glow"), static_cast<float>(Glow));
		ScorchLook->SetScalarParameterValue(TEXT("Fade"), static_cast<float>(Fade));
	}
}
