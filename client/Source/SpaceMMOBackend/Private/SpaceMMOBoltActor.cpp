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
#include "SpaceMMOShockArcs.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Laser red-orange, bright enough to read against a lit desert at range. Linear, and over 1 to glow. */
	const FLinearColor BoltColour(6.0f, 1.2f, 0.25f, 1.0f);

	/** The streak's middle, and the flash's first instant: white, a little warm. */
	const FLinearColor WhiteHot(10.0f, 8.5f, 6.5f, 1.0f);

	/**
	 * A full charge's beam (task 232): the crosshair ring's ice blue at full, sRGB (143, 216, 255), in linear and lifted
	 * to the bolt's brightness so it glows as hard; and its core, white a little cool rather than warm.
	 */
	const FLinearColor IceColour(1.7f, 4.2f, 6.0f, 1.0f);
	const FLinearColor IceWhite(8.5f, 9.5f, 10.0f, 1.0f);

	/**
	 * At its brightest the beam's glow is this opaque, and its inner glow, half as wide, this: one 18 cm tube at 0.6 read
	 * as a pipe close up, not light.
	 */
	constexpr float BeamSheathOpacity = 0.3f;
	constexpr float BeamInnerOpacity = 0.6f;
	constexpr double BeamInnerScale = 0.5;

	/** Its thread, once the beam has faded: a line about this wide, this faint at first. */
	constexpr double ThreadCentimetres = 1.5;
	constexpr float ThreadOpacity = 0.25f;

	/** An exit's flash against the landing's. */
	constexpr double ExitFlashScale = 0.75;

	/** A colour dimmed by Brightness, with Opacity for its alpha. */
	FLinearColor Dimmed(const FLinearColor& Colour, const float Brightness, const float Opacity)
	{
		return FLinearColor(Colour.R * Brightness, Colour.G * Brightness, Colour.B * Brightness, Opacity);
	}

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
	Core->SetTranslucentSortPriority(2);

	// Between the two, for a beam only.
	Inner = MakePart(this, TEXT("Inner"), Cylinder.Object);
	Inner->SetupAttachment(Root);
	Inner->SetTranslucentSortPriority(1);
	Inner->SetVisibility(false);

	Flash = MakePart(this, TEXT("Flash"), Sphere.Object);
	Flash->SetupAttachment(Root);
	Flash->SetVisibility(false);
}

uint8 ASpaceMMOBoltActor::PackLook(const bool bBeam, const double Charge)
{
	return bBeam ? static_cast<uint8>(2 + FMath::RoundToInt(FMath::Clamp(Charge, 0.0, 1.0) * 253.0)) : 0;
}

float ASpaceMMOBoltActor::BeamChargeOf(const uint8 Look)
{
	return IsBeamLook(Look) ? static_cast<float>(Look - 2) / 253.0f : -1.0f;
}

FLinearColor ASpaceMMOBoltActor::GetShotColour() const
{
	return bDisruptor || BeamCharge >= 1.0f ? IceColour : BoltColour;
}

double ASpaceMMOBoltActor::FlashLifeSeconds() const
{
	return bDisruptor ? ShockSeconds : FlashSeconds + (IsBeam() ? 0.08 * BeamCharge : 0.0);
}

double ASpaceMMOBoltActor::FlashSizeCentimetres() const
{
	return FlashCentimetres * (IsBeam() ? 1.0 + BeamCharge : 1.0);
}

void ASpaceMMOBoltActor::LaunchDisruptor(const FSystemCoordinate& Start, const FSystemCoordinate& End,
	const ESpaceMMOBoltEnd InEndedOn, const FVector& Normal, const FVector& Up)
{
	bDisruptor = true;

	Arcs = NewObject<USpaceMMOShockArcs>(this, TEXT("Arcs"));
	Arcs->SetupAttachment(RootComponent);
	Arcs->RegisterComponent();

	Launch(Start, End, InEndedOn, Normal, Up);
}

void ASpaceMMOBoltActor::LaunchBeam(const FSystemCoordinate& Start, const FSystemCoordinate& End,
	const ESpaceMMOBoltEnd InEndedOn, const FVector& Normal, const FVector& Up, const float Charge,
	const TArray<FSystemCoordinate>& Through)
{
	BeamCharge = FMath::Clamp(Charge, 0.0f, 1.0f);

	const FVector Direction = (End.Kilometres - Start.Kilometres).GetSafeNormal();

	ExitPositions.Reset();

	for (const FSystemCoordinate& In : Through)
	{
		ExitPositions.Add(FSystemCoordinate(In.Kilometres + Direction * ExitDepthCentimetres / 100000.0));
	}

	Launch(Start, End, InEndedOn, Normal, Up);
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
	SpaceMMO::Glow::Apply(Streak, GetShotColour());
	SpaceMMO::Glow::Apply(Inner, GetShotColour());
	SpaceMMO::Glow::Apply(Core, bDisruptor || BeamCharge >= 1.0f ? IceWhite : WhiteHot);
	SpaceMMO::Glow::Apply(Flash, WhiteHot);

	Place();
}

double ASpaceMMOBoltActor::SinceLanded() const
{
	// A beam is there at once: it lands as it is fired.
	return Elapsed - (IsBeam() ? 0.0 : LengthMetres / SpeedMetresPerSecond);
}

bool ASpaceMMOBoltActor::IsFlashing() const
{
	return bLanded && EndedOn != ESpaceMMOBoltEnd::Air && SinceLanded() < FlashLifeSeconds();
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
	TArray<UNiagaraComponent*, TInlineAllocator<4>> Bursts{Sparks.Get(), Dust.Get()};

	for (UNiagaraComponent* const Exit : ExitSparks)
	{
		Bursts.Add(Exit);
	}

	for (UNiagaraComponent* const Burst : Bursts)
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

		const bool bLandingBusy = EndedOn != ESpaceMMOBoltEnd::Air
			&& (Since < FlashLifeSeconds()
				|| (Sparks != nullptr && Since < SparksSeconds)
				|| (Dust != nullptr && Since < DustSeconds)
				|| Scorch != nullptr);

		// A beam is drawn until its thread is gone, and its exits until their sparks are, whatever it ended on.
		const bool bBeamBusy = IsBeam()
			&& (Since < BeamThreadSeconds || (!ExitSparks.IsEmpty() && Since < SparksSeconds));

		const bool bBusy = bLandingBusy || bBeamBusy;

		if (!bBusy)
		{
			Destroy();

			return;
		}
	}

	Place();
}

UNiagaraComponent* ASpaceMMOBoltActor::Burst(UNiagaraSystem* System, const FVector& EndWorld, const FVector& Facing)
{
	if (System == nullptr)
	{
		return nullptr;
	}

	// Its cone is its X -- Niagara's burst template turns it there from Z -- so X goes along the surface's normal; until
	// 18 December this said Z, and the sparks flew along the wall (task 231). Its gravity is the planet's down there, which
	// no world axis is.
	UNiagaraComponent* const Made = UNiagaraFunctionLibrary::SpawnSystemAttached(System, RootComponent, NAME_None,
		EndWorld, FRotationMatrix::MakeFromX(Facing).Rotator(), EAttachLocation::KeepWorldPosition,
		false, false, ENCPoolMethod::None, true);

	if (Made != nullptr)
	{
		Made->SetVariableVec3(TEXT("User.Gravity"), -PlanetUp * 980.0);
		Made->SetCustomTimeDilation(SpaceMMO::ShotEffects::Speed());
		Made->Activate(true);
	}

	return Made;
}

void ASpaceMMOBoltActor::Land(const FVector& EndWorld, const FVector& Direction)
{
	bLanded = true;

	// Out of the far side of each one the beam went through: a smaller flash, and sparks thrown on along the beam.
	if (IsBeam())
	{
		const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

		for (int32 Index = 0; Index < ExitPositions.Num() && Origin != nullptr; ++Index)
		{
			const FVector ExitWorld = Origin->ToWorldLocation(ExitPositions[Index]);

			UStaticMeshComponent* const ExitFlash = NewObject<UStaticMeshComponent>(this);
			ExitFlash->SetStaticMesh(Flash->GetStaticMesh());
			ExitFlash->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ExitFlash->SetCastShadow(false);
			ExitFlash->SetupAttachment(RootComponent);
			ExitFlash->RegisterComponent();
			SpaceMMO::Glow::Apply(ExitFlash, WhiteHot);
			ExitFlashes.Add(ExitFlash);

			if (UNiagaraComponent* const Out = Burst(SparksSystem, ExitWorld, Direction))
			{
				ExitSparks.Add(Out);
			}
		}

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Beam: %.0f%% charged, %s, %.1f m to %s, out through %d with %d exit bursts."),
			BeamCharge * 100.0f, BeamCharge >= 1.0f ? TEXT("in ice") : TEXT("in orange"), LengthMetres,
			LexToString(EndedOn), ExitPositions.Num(), ExitSparks.Num());
	}

	if (EndedOn == ESpaceMMOBoltEnd::Air)
	{
		return;
	}

	Sparks = Burst(SparksSystem, EndWorld, SurfaceNormal);

	int32 Kept = 0;

	if (EndedOn == ESpaceMMOBoltEnd::Ground)
	{
		Dust = Burst(DustSystem, EndWorld, SurfaceNormal);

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

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("%s: lands on %s after %.1f m: a flash, %s%s%s."),
		IsBeam() ? TEXT("Beam") : bDisruptor ? TEXT("Disruptor bolt") : TEXT("Bolt"), LexToString(EndedOn), LengthMetres,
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

void ASpaceMMOBoltActor::PlaceBeam(const FVector& Direction)
{
	const double Since = SinceLanded();
	const bool bShown = Since < BeamThreadSeconds && LengthMetres > 0.0;

	// Bright, then thinning and fading out by BeamGoneSeconds; after that only a faint thread of its colour, going too.
	const double Fade = Since < BeamBrightSeconds
		? 1.0
		: FMath::Clamp(1.0 - (Since - BeamBrightSeconds) / (BeamGoneSeconds - BeamBrightSeconds), 0.0, 1.0);
	const bool bThread = bShown && Fade <= 0.0;

	Streak->SetVisibility(bShown);
	Core->SetVisibility(bShown && !bThread);
	Inner->SetVisibility(bShown && !bThread);

	if (!bShown)
	{
		return;
	}

	const FVector Middle = Direction * LengthMetres * 0.5 * 100.0;
	const FRotator Along = FRotationMatrix::MakeFromZ(Direction).Rotator();
	const double LengthUnits = LengthMetres * 100.0 / MeshUnits;

	double SheathAcross = ThreadCentimetres;
	FLinearColor SheathColour;

	if (bThread)
	{
		const float Left = static_cast<float>(
			FMath::Clamp(1.0 - (Since - BeamGoneSeconds) / (BeamThreadSeconds - BeamGoneSeconds), 0.0, 1.0));

		SheathColour = Dimmed(GetShotColour(), Left, ThreadOpacity * Left);
	}
	else
	{
		SheathAcross = BeamSheathCentimetres(BeamCharge) * (0.5 + 0.5 * Fade);
		SheathColour = Dimmed(GetShotColour(), static_cast<float>(Fade), BeamSheathOpacity * static_cast<float>(Fade));

		const double CoreAcross = BeamCoreCentimetres(BeamCharge) * (0.4 + 0.6 * Fade);
		const double InnerAcross = SheathAcross * BeamInnerScale;

		Inner->SetRelativeLocation(Middle);
		Inner->SetWorldRotation(Along);
		Inner->SetRelativeScale3D(FVector(InnerAcross / MeshUnits, InnerAcross / MeshUnits, LengthUnits));
		SpaceMMO::Glow::SetColour(Inner,
			Dimmed(GetShotColour(), static_cast<float>(Fade), BeamInnerOpacity * static_cast<float>(Fade)));

		Core->SetRelativeLocation(Middle);
		Core->SetWorldRotation(Along);
		Core->SetRelativeScale3D(FVector(CoreAcross / MeshUnits, CoreAcross / MeshUnits, LengthUnits));
		SpaceMMO::Glow::SetColour(Core, Dimmed(BeamCharge >= 1.0f ? IceWhite : WhiteHot, static_cast<float>(Fade),
			static_cast<float>(Fade)));
	}

	Streak->SetRelativeLocation(Middle);
	Streak->SetWorldRotation(Along);
	Streak->SetRelativeScale3D(FVector(SheathAcross / MeshUnits, SheathAcross / MeshUnits, LengthUnits));
	SpaceMMO::Glow::SetColour(Streak, SheathColour);
}

void ASpaceMMOBoltActor::DrawArcs(const FVector& Start, const FVector& End, const double Tail, const double Travelled)
{
	if (Arcs == nullptr)
	{
		return;
	}

	const FVector Direction = (End - Start).GetSafeNormal();
	FVector Eye = Start;
	USpaceMMOShockArcs::EyeOf(GetWorld(), Eye);

	if (!bLanded)
	{
		// A new shape every time it is drawn: it is gone in a fifth of a second.
		TArray<FSpaceMMOShockArc> Round;

		for (int32 Which = 0; Which < 3 && Travelled > Tail; ++Which)
		{
			FSpaceMMOShockArc& Arc = Round.AddDefaulted_GetRef();
			Arc.From = Start + Direction * Tail * 100.0;
			Arc.To = Start + Direction * Travelled * 100.0;
			Arc.Jag = 0.09;
		}

		Arcs->Draw(Round, Eye, FMath::FloorToInt32(Elapsed * 1000.0), 1.0f);

		return;
	}

	const double Since = SinceLanded();
	const double Left = EndedOn == ESpaceMMOBoltEnd::Air ? 0.0 : FMath::Clamp(1.0 - Since / ShockSeconds, 0.0, 1.0);
	const double Grown = 1.0 - FMath::Square(1.0 - FMath::Clamp(Since / 0.08, 0.0, 1.0));

	Arcs->Draw(Left > 0.0 ? USpaceMMOShockArcs::Star(End, Eye, ShockArcs, ShockArcCentimetres * (0.3 + 0.7 * Grown))
		: TArray<FSpaceMMOShockArc>(), Eye, FMath::FloorToInt32(Since * ShockJumpsPerSecond), static_cast<float>(Left));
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
	// A beam is there at once.
	const double Travelled = IsBeam() ? LengthMetres : FMath::Min(LengthMetres, Elapsed * SpeedMetresPerSecond);
	const double Tail = FMath::Max(0.0, Travelled - StreakMetres);
	const double Shown = Travelled - Tail;

	SetActorLocation(Start);

	const bool bInFlight = Travelled < LengthMetres;

	if (!bInFlight && !bLanded)
	{
		Land(End, Direction);
	}

	if (IsBeam())
	{
		PlaceBeam(Direction);
	}
	else
	{
		Streak->SetVisibility(bInFlight && Shown > 0.0);
		Core->SetVisibility(bInFlight && Shown > 0.0);
	}

	if (!IsBeam() && Shown > 0.0)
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

	DrawArcs(Start, End, Tail, Travelled);

	// Where it landed, on anything but air: a quick flash that swells and goes from white to the shot's colour. A beam's
	// is larger with its charge, and its exits flash with it.
	const bool bFlashing = IsFlashing();
	const double FlashThrough = FMath::Clamp(SinceLanded() / FlashLifeSeconds(), 0.0, 1.0);
	const double FlashSize = FlashSizeCentimetres() * (0.4 + 0.6 * FlashThrough);
	FLinearColor FlashColour = FMath::Lerp(WhiteHot, GetShotColour(), static_cast<float>(FlashThrough));

	if (bDisruptor)
	{
		// A glow the arcs come out of, going as they do, rather than a ball in front of them.
		FlashColour = FMath::Lerp(IceWhite, IceColour, static_cast<float>(FlashThrough));
		FlashColour.A = static_cast<float>(0.5 * (1.0 - FlashThrough));
	}

	Flash->SetVisibility(bFlashing);

	if (bFlashing)
	{
		Flash->SetWorldLocation(End);
		Flash->SetRelativeScale3D(FVector(FlashSize / MeshUnits));
		SpaceMMO::Glow::SetColour(Flash, FlashColour);
	}

	const bool bExitsFlashing = bLanded && SinceLanded() < FlashLifeSeconds();

	for (int32 Index = 0; Index < ExitFlashes.Num() && Index < ExitPositions.Num(); ++Index)
	{
		UStaticMeshComponent* const ExitFlash = ExitFlashes[Index];
		const FVector ExitWorld = Origin->ToWorldLocation(ExitPositions[Index]);

		ExitFlash->SetVisibility(bExitsFlashing);
		ExitFlash->SetWorldLocation(ExitWorld);
		ExitFlash->SetRelativeScale3D(FVector(FlashSize * ExitFlashScale / MeshUnits));
		SpaceMMO::Glow::SetColour(ExitFlash, FlashColour);

		if (ExitSparks.IsValidIndex(Index) && ExitSparks[Index] != nullptr)
		{
			ExitSparks[Index]->SetWorldLocation(ExitWorld);
		}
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
