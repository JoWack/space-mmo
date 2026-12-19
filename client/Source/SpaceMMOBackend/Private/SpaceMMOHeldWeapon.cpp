#include "SpaceMMOHeldWeapon.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/PointLightComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOGlow.h"
#include "SpaceMMORifle.h"

namespace
{
	/** The flash's core and the star's points. Linear, over 1 to glow. */
	const FLinearColor FlashCore(10.0f, 8.5f, 6.5f, 1.0f);
	const FLinearColor FlashPoints(8.0f, 3.0f, 0.8f, 1.0f);

	/**
	 * A switch for tuning the charge's light at the muzzle by eye (task 232): multiplies the glow's and halo's colour.
	 * 1 is SpaceMMO::Rifle::ChargeMuzzle's own; the value in use is said whenever the muzzle starts showing a charge.
	 */
	float GChargeMuzzleGain = 1.0f;
	FAutoConsoleVariableRef CVarChargeMuzzleGain(TEXT("SpaceMMO.ChargeMuzzle.Gain"), GChargeMuzzleGain,
		TEXT("Multiplies the brightness of the charge light's glow and halo at the rifle's muzzle. 1 is as designed."));

	/** The engine's sphere is 100 units across. */
	constexpr double SphereUnits = 100.0;

	/** One part of the star: where its middle is from the muzzle, how it is turned, and its size, in centimetres. */
	struct FFlashPart
	{
		FVector Middle;
		FRotator Turn;
		FVector Size;
	};

	/** The core, the spike out along the barrel, and four short points round it, crossing the barrel. */
	const FFlashPart FlashShape[] = {
		{FVector(1.0, 0.0, 0.0), FRotator::ZeroRotator, FVector(6.0, 6.0, 6.0)},
		{FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator, FVector(24.0, 3.5, 3.5)},
		{FVector(2.0, 0.0, 6.0), FRotator::ZeroRotator, FVector(2.5, 2.5, 13.0)},
		{FVector(2.0, 0.0, -6.0), FRotator::ZeroRotator, FVector(2.5, 2.5, 13.0)},
		{FVector(2.0, 6.0, 0.0), FRotator::ZeroRotator, FVector(2.5, 13.0, 2.5)},
		{FVector(2.0, -6.0, 0.0), FRotator::ZeroRotator, FVector(2.5, 13.0, 2.5)},
	};
}

USpaceMMOHeldWeapon::USpaceMMOHeldWeapon()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	// A thing carried, never a thing bumped into: the body's capsule is what collides.
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetVisibility(false);
}

void USpaceMMOHeldWeapon::BeginPlay()
{
	Super::BeginPlay();

	SetComponentTickEnabled(true);
}

USpaceMMOCombatComponent* USpaceMMOHeldWeapon::Combat() const
{
	const AActor* const Owner = GetOwner();

	return Owner != nullptr ? Owner->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;
}

void USpaceMMOHeldWeapon::ShowWeapon(const FString& ItemKey)
{
	if (ItemKey == ShownKey)
	{
		return;
	}

	ShownKey = ItemKey;
	Heat = nullptr;
	bHung = false;

	const FString Path = SpaceMMO::Rifle::MeshFor(ItemKey);
	UStaticMesh* const Mesh = Path.IsEmpty() ? nullptr : LoadObject<UStaticMesh>(nullptr, *Path);

	SetStaticMesh(Mesh);
	SetVisibility(Mesh != nullptr);

	if (Mesh != nullptr)
	{
		// Its own copy of the material, so one rifle's heat is not every rifle's.
		Heat = CreateDynamicMaterialInstance(0);

		if (Heat != nullptr)
		{
			Heat->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("GlowColour")), RestGlowColour);
		}

		ShownCharge = 0;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s carries %s (%s)."), *GetNameSafe(GetOwner()),
		ItemKey.IsEmpty() ? TEXT("nothing") : *ItemKey, Mesh != nullptr ? *Mesh->GetName() : TEXT("no model"));
}

void USpaceMMOHeldWeapon::Hang(const bool bHands)
{
	const ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	USkeletalMeshComponent* const Body = Pawn != nullptr ? Pawn->GetBodyMesh() : nullptr;

	if (Body == nullptr || (bHung && bHands == bInHands && Pawn->GetBodyRace() == HungRace))
	{
		return;
	}

	const FName Bone = bHands ? SpaceMMO::Rifle::HandBone : SpaceMMO::Rifle::BackBone;

	AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Bone);
	// Scaled with the body, as the offsets and the left hand's IK target are: they are in the skeleton's units, so
	// a rifle kept at one size in a 1.3-times body would leave the left hand short of its fore-grip.
	FTransform Place = bHands ? SpaceMMO::Rifle::InHand() : SpaceMMO::Rifle::OnBack();

	// Off this body's back by its own measure (task 225): every body is drawn at scale 1 at its own height.
	if (const FSpaceMMOCharacterBody* const Race = ASpaceMMOCharacterPawn::FindBody(Pawn->GetRaceBodies(), Pawn->GetBodyRace());
		Race != nullptr && !bHands)
	{
		Place.AddToTranslation(Race->RifleOnBackOffset);
	}

	SetRelativeTransform(Place);

	bInHands = bHands;
	bHung = true;
	HungRace = Pawn->GetBodyRace();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s's %s %s."), *GetNameSafe(GetOwner()), *ShownKey,
		bHands ? TEXT("comes to the hands") : TEXT("goes on the back"));
}

uint8 USpaceMMOHeldWeapon::ChooseDrawn(const bool bDrawn)
{
	const UWorld* const World = GetWorld();
	const USpaceMMOCombatComponent* const Fighting = Combat();

	// Past whichever is later, this machine's last or the server's, so the server's echo is told from an older one.
	const uint8 Base = Fighting != nullptr && OwnChoiceRealSeconds < 0.0 ? Fighting->GetDrawChoiceSerial() : OwnChoiceSerial;

	bOwnChoiceDrawn = bDrawn;
	OwnChoiceSerial = static_cast<uint8>(Base + 1);
	OwnChoiceRealSeconds = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	return OwnChoiceSerial;
}

void USpaceMMOHeldWeapon::Fired()
{
	const UWorld* const World = GetWorld();

	// The heat this shot adds to whatever is left of the last ones', read before the clock moves on.
	const double Left = GetHeat();

	FiredRealSeconds = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	if (GetStaticMesh() == nullptr)
	{
		return;
	}

	HeatAtShot = SpaceMMO::Rifle::HeatAfterShot(Left);

	// Flashes only from a rifle already up: those are the shots whose bolt leaves the muzzle (BoltStartKilometres), and
	// a flash at a muzzle still swinging up from the back would light up a foot from where the bolt starts.
	bShotFlashes = bInHands && IsAiming();

	if (bShotFlashes)
	{
		MakeMuzzleFlash();

		if (FlashRoot != nullptr)
		{
			FlashRoot->SetRelativeRotation(FRotator(0.0, 0.0, FMath::FRandRange(0.0, 90.0)));
		}
	}

	Hang(true);

	ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());

	// What the aim is drawn at, and where from: the owner's own view, or the server's word on the last shot. Said, so
	// a rifle drawn at the wrong angle on one screen can be traced to the number that did it.
	if (const USpaceMMOCombatComponent* const Fighting = Combat(); Pawn != nullptr && Fighting != nullptr)
	{
		const bool bOwn = Pawn->IsLocallyControlled();
		const double Pitch = bOwn ? Pawn->GetViewPitchDegrees() : Fighting->GetShotAimPitch();

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s fires, aimed %.1f degrees up (%s), the aim offset at %.3f."),
			*GetNameSafe(GetOwner()), Pitch, bOwn ? TEXT("its own view") : TEXT("the server's last shot"),
			SpaceMMO::Rifle::AimOffsetInput(Pitch));
	}
	USkeletalMeshComponent* const Body = Pawn != nullptr ? Pawn->GetBodyMesh() : nullptr;

	if (Pawn != nullptr)
	{
		Pawn->SetFacesAim(true);
	}

	// Epic's recoil, additive, in the slot above the aim: it kicks whatever angle the rifle is held at.
	if (UAnimInstance* const Anim = Body != nullptr ? Body->GetAnimInstance() : nullptr)
	{
		if (UAnimSequenceBase* const Recoil = LoadObject<UAnimSequenceBase>(nullptr, SpaceMMO::Rifle::FireClip))
		{
			Anim->PlaySlotAnimationAsDynamicMontage(Recoil, USpaceMMOBodyAnimInstance::RifleSlot, 0.02f, 0.1f);
		}
	}
}

double USpaceMMOHeldWeapon::SinceOwnShot() const
{
	const UWorld* const World = GetWorld();

	return FiredRealSeconds >= 0.0 && World != nullptr
		? (World->GetRealTimeSeconds() - FiredRealSeconds) * SpaceMMO::ShotEffects::Speed()
		: -1.0;
}

void USpaceMMOHeldWeapon::Vented(const double VentedHeat)
{
	const UWorld* const World = GetWorld();

	VentedRealSeconds = World != nullptr ? World->GetRealTimeSeconds() : 0.0;
	VentHeat = FMath::Clamp(VentedHeat, 0.0, 1.0);

	if (GetStaticMesh() == nullptr)
	{
		return;
	}

	Hang(true);

	if (ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		Pawn->SetFacesAim(true);
	}
}

double USpaceMMOHeldWeapon::SinceVent() const
{
	const UWorld* const World = GetWorld();

	return VentedRealSeconds >= 0.0 && World != nullptr
		? (World->GetRealTimeSeconds() - VentedRealSeconds) * SpaceMMO::ShotEffects::Speed()
		: -1.0;
}

bool USpaceMMOHeldWeapon::ShroudLocation(FVector& OutWorld) const
{
	if (!MuzzleLocation(OutWorld) || !DoesSocketExist(SpaceMMO::Rifle::LeftHandSocket))
	{
		return false;
	}

	// The shroud is the barrel's vented sleeve, between the fore-grip and the muzzle.
	OutWorld = (OutWorld + GetSocketLocation(SpaceMMO::Rifle::LeftHandSocket)) * 0.5;

	return true;
}

double USpaceMMOHeldWeapon::GetHeat() const
{
	const double Since = SinceOwnShot();
	const double Vent = SinceVent();

	// What steady fire had built up goes with the blast.
	if (Vent >= FSpaceMMOVent::FlareSeconds && Vent < Since)
	{
		return 0.0;
	}

	return Since >= 0.0 ? SpaceMMO::Rifle::CooledHeat(HeatAtShot, Since) : 0.0;
}

bool USpaceMMOHeldWeapon::IsMuzzleFlashing() const
{
	return FlashRoot != nullptr && FlashRoot->IsVisible();
}

float USpaceMMOHeldWeapon::GetMuzzleLightCandela() const
{
	return MuzzleLight != nullptr && MuzzleLight->IsVisible() ? MuzzleLight->Intensity : 0.0f;
}

void USpaceMMOHeldWeapon::MakeMuzzleFlash()
{
	if (FlashRoot != nullptr || GetOwner() == nullptr || !DoesSocketExist(SpaceMMO::Rifle::MuzzleSocket))
	{
		return;
	}

	UStaticMesh* const Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	FlashRoot = NewObject<USceneComponent>(GetOwner(), TEXT("MuzzleFlash"));
	FlashRoot->SetupAttachment(this, SpaceMMO::Rifle::MuzzleSocket);
	FlashRoot->SetVisibility(false, true);
	FlashRoot->RegisterComponent();

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(FlashShape); ++Index)
	{
		const FFlashPart& Shape = FlashShape[Index];

		UStaticMeshComponent* const Part = NewObject<UStaticMeshComponent>(GetOwner());
		Part->SetStaticMesh(Sphere);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCastShadow(false);
		Part->SetupAttachment(FlashRoot);
		Part->SetRelativeLocation(Shape.Middle);
		Part->SetRelativeRotation(Shape.Turn);
		Part->SetRelativeScale3D(Shape.Size / SphereUnits);
		Part->SetVisibility(false);
		Part->RegisterComponent();

		// The core drawn over the points that cross it.
		Part->SetTranslucentSortPriority(Index == 0 ? 2 : 1);
		SpaceMMO::Glow::Apply(Part, Index == 0 ? FlashCore : FlashPoints);

		FlashParts.Add(Part);
	}

	MuzzleLight = NewObject<UPointLightComponent>(GetOwner(), TEXT("MuzzleLight"));
	MuzzleLight->SetupAttachment(FlashRoot);
	MuzzleLight->SetIntensityUnits(ELightUnits::Candelas);
	MuzzleLight->SetIntensity(0.0f);
	MuzzleLight->SetLightColor(FLinearColor(1.0f, 0.45f, 0.15f));
	MuzzleLight->SetAttenuationRadius(static_cast<float>(SpaceMMO::Rifle::MuzzleLightRadiusCentimetres));
	MuzzleLight->SetCastShadows(false);
	MuzzleLight->SetVisibility(false);
	MuzzleLight->RegisterComponent();
}

void USpaceMMOHeldWeapon::ShowMuzzleFlash(const double SinceShot)
{
	if (FlashRoot == nullptr)
	{
		return;
	}

	// Only while it is in the hands and drawn: first person hides the rifle, and its flash with it.
	const bool bDrawn = bShotFlashes && bInHands && IsVisible() && SinceShot >= 0.0;
	const bool bFlash = bDrawn && SinceShot < SpaceMMO::Rifle::MuzzleFlashSeconds;
	const bool bLight = bDrawn && SinceShot < SpaceMMO::Rifle::MuzzleLightSeconds;

	FlashRoot->SetVisibility(bFlash);

	for (UStaticMeshComponent* const Part : FlashParts)
	{
		Part->SetVisibility(bFlash);
	}

	if (bFlash)
	{
		// Born whole and shrinking: a flash is brightest at its first instant.
		FlashRoot->SetRelativeScale3D(FVector(1.0 - 0.6 * SinceShot / SpaceMMO::Rifle::MuzzleFlashSeconds));
	}

	MuzzleLight->SetVisibility(bLight);
	MuzzleLight->SetIntensity(bLight
		? static_cast<float>(SpaceMMO::Rifle::MuzzleLightCandela * (1.0 - SinceShot / SpaceMMO::Rifle::MuzzleLightSeconds))
		: 0.0f);
}

void USpaceMMOHeldWeapon::MakeChargeMuzzle()
{
	if (ChargeRoot != nullptr || GetOwner() == nullptr || !DoesSocketExist(SpaceMMO::Rifle::MuzzleSocket))
	{
		return;
	}

	UStaticMesh* const Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	ChargeRoot = NewObject<USceneComponent>(GetOwner(), TEXT("ChargeMuzzle"));
	ChargeRoot->SetupAttachment(this, SpaceMMO::Rifle::MuzzleSocket);
	ChargeRoot->SetVisibility(false, true);
	ChargeRoot->RegisterComponent();

	const auto Part = [this, Sphere](const int32 SortPriority)
	{
		UStaticMeshComponent* const Made = NewObject<UStaticMeshComponent>(GetOwner());
		Made->SetStaticMesh(Sphere);
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetGenerateOverlapEvents(false);
		Made->SetCastShadow(false);
		Made->SetupAttachment(ChargeRoot);
		Made->SetVisibility(false);
		Made->RegisterComponent();
		// The core over the glow over the halo, whichever way they are seen.
		Made->SetTranslucentSortPriority(SortPriority);
		SpaceMMO::Glow::Apply(Made, FLinearColor::Transparent);

		return Made;
	};

	ChargeParts.Add(Part(3));
	ChargeParts.Add(Part(2));
	ChargeParts.Add(Part(1));

	for (int32 Index = 0; Index < SpaceMMO::Rifle::ChargeMotes; ++Index)
	{
		ChargeMotes.Add(Part(2));
	}
}

void USpaceMMOHeldWeapon::ShowChargeMuzzle(const double Charge, const double Seconds, const bool bOwner)
{
	// In the hands and drawn, as the flash is: first person hides the rifle, and this with it.
	const bool bShown = Charge >= 0.0 && bInHands && IsVisible() && GetStaticMesh() != nullptr;

	if (bShown)
	{
		MakeChargeMuzzle();
	}

	const int32 Showing = !bShown || ChargeRoot == nullptr ? 0 : bOwner ? 2 : 1;

	if (Showing != ShownMuzzleCharge)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s's muzzle %s%s."), *GetNameSafe(GetOwner()),
			Showing == 2 ? TEXT("gathers a charge, dimmed for its owner") : Showing == 1 ? TEXT("gathers a charge")
				: TEXT("shows no charge"),
			Showing != 0 && GChargeMuzzleGain != 1.0f ? *FString::Printf(TEXT(" (gain %.2f)"), GChargeMuzzleGain) : TEXT(""));

		ShownMuzzleCharge = Showing;
	}

	if (ChargeRoot == nullptr)
	{
		return;
	}

	ChargeRoot->SetVisibility(Showing != 0);

	const SpaceMMO::Rifle::FChargeMuzzle Light = SpaceMMO::Rifle::ChargeMuzzle(Showing != 0 ? Charge : -1.0, Seconds, bOwner);
	const double Sizes[] = {Light.CoreCentimetres, Light.GlowCentimetres, Light.HaloCentimetres};
	const auto Gained = [](const FLinearColor& In)
	{
		return FLinearColor(In.R * GChargeMuzzleGain, In.G * GChargeMuzzleGain, In.B * GChargeMuzzleGain, In.A);
	};
	const FLinearColor Colours[] = {Light.Core, Gained(Light.Glow), Gained(Light.Halo)};

	for (int32 Index = 0; Index < ChargeParts.Num(); ++Index)
	{
		UStaticMeshComponent* const Made = ChargeParts[Index];

		Made->SetVisibility(Showing != 0);

		if (Showing != 0)
		{
			// Scaled against the muzzle socket's own scale, so a diameter here is centimetres in the world.
			Made->SetWorldScale3D(FVector(Sizes[Index] / SphereUnits));
			SpaceMMO::Glow::SetColour(Made, Colours[Index]);
		}
	}

	const FLinearColor MoteColour = Charge >= 1.0 ? SpaceMMO::Rifle::ChargeFullColour() : SpaceMMO::Rifle::ChargeRisingColour();

	for (int32 Index = 0; Index < ChargeMotes.Num(); ++Index)
	{
		UStaticMeshComponent* const Mote = ChargeMotes[Index];
		const bool bMote = Showing != 0 && Light.bMotes;

		Mote->SetVisibility(bMote);

		if (bMote)
		{
			const FVector3d At = SpaceMMO::Rifle::ChargeMote(Index, Seconds, bOwner);
			const double Size = SpaceMMO::Rifle::ChargeMoteCentimetres * (bOwner ? SpaceMMO::Rifle::ChargeMuzzleOwnerSize : 1.0);

			// Across the barrel, which is the socket's X.
			Mote->SetWorldLocation(ChargeRoot->GetComponentLocation() + ChargeRoot->GetRightVector() * At.X
				+ ChargeRoot->GetUpVector() * At.Y);
			Mote->SetWorldScale3D(FVector(Size / SphereUnits));
			SpaceMMO::Glow::SetColour(Mote, FLinearColor(MoteColour.R * 1.5f, MoteColour.G * 1.5f, MoteColour.B * 1.5f,
				static_cast<float>(At.Z)));
		}
	}
}

bool USpaceMMOHeldWeapon::MuzzleLocation(FVector& OutWorld) const
{
	if (GetStaticMesh() == nullptr || !bInHands || !DoesSocketExist(SpaceMMO::Rifle::MuzzleSocket))
	{
		return false;
	}

	OutWorld = GetSocketLocation(SpaceMMO::Rifle::MuzzleSocket);

	return true;
}

void USpaceMMOHeldWeapon::TickComponent(
	const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* const ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const USpaceMMOCombatComponent* const Fighting = Combat();
	ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	const UWorld* const World = GetWorld();

	if (Fighting == nullptr || Pawn == nullptr || World == nullptr)
	{
		return;
	}

	ShowWeapon(Fighting->GetHeldWeaponKey());

	const double Now = World->GetRealTimeSeconds();
	const double SinceOwnShotReal = FiredRealSeconds >= 0.0 ? Now - FiredRealSeconds : -1.0;
	const double SinceShot = SinceOwnShot();

	// The latest shot, as this machine saw it fire or as the server says: the first covers the gap before the
	// replicated time arrives, the second a machine that joined, or missed the unreliable bolt.
	const double ServerSinceShot = Fighting->SecondsSinceShot();
	double LatestShot = SinceOwnShotReal < 0.0 ? ServerSinceShot
		: ServerSinceShot < 0.0 ? SinceOwnShotReal : FMath::Min(SinceOwnShotReal, ServerSinceShot);

	// A charge held brings the rifle up as a shot does, and keeps it up as long after (task 232): a glow on the back
	// would be a charge nobody could aim, and the release must not find it still on its way to the hands.
	const double Charge = Fighting->ChargeTellNow();

	if (Charge >= 0.0)
	{
		ChargeSeenRealSeconds = Now;
	}

	if (ChargeSeenRealSeconds >= 0.0)
	{
		const double SinceCharge = Now - ChargeSeenRealSeconds;

		LatestShot = LatestShot < 0.0 ? SinceCharge : FMath::Min(LatestShot, SinceCharge);
	}

	// Vent brings it up and keeps it there the same way (task 231).
	if (VentedRealSeconds >= 0.0)
	{
		const double SinceVented = Now - VentedRealSeconds;

		LatestShot = LatestShot < 0.0 ? SinceVented : FMath::Min(LatestShot, SinceVented);
	}

	// The draw-or-stow choice: this player's own until the server has it, then the server's, which everyone has.
	const bool bOwnPending = OwnChoiceRealSeconds >= 0.0 && OwnChoiceSerial != Fighting->GetDrawChoiceSerial();
	const bool bChosen = bOwnPending ? bOwnChoiceDrawn : Fighting->IsDrawnByChoice();
	const double SinceChoice = bOwnPending ? Now - OwnChoiceRealSeconds : Fighting->SecondsSinceDrawChoice();

	bUp = GetStaticMesh() != nullptr && !Fighting->IsDead() && SpaceMMO::Rifle::IsUp(bChosen, SinceChoice, LatestShot);

	// A sprint carries it lowered: the body runs facing where it goes, on its own legs (task 230). Being thrown back is as
	// quick and is no sprint (task 231).
	const double Ground = Pawn->GetGroundSpeedMetresPerSecond() * 100.0;
	const bool bLower = bUp && !Pawn->IsShoved() && SpaceMMO::Rifle::IsSprintPace(Ground, Pawn->GetWalkConfig().WalkSpeed);
	const float LowerRate = DeltaTime / static_cast<float>(SpaceMMO::Rifle::LoweredSeconds);

	Lowered = FMath::Clamp(Lowered + (bLower ? LowerRate : -LowerRate), 0.0f, 1.0f);

	if (GetStaticMesh() != nullptr)
	{
		Hang(bUp);
	}

	Pawn->SetFacesAim(bUp && !bLower);

	const float Rate = DeltaTime / static_cast<float>(bUp ? SpaceMMO::Rifle::RaiseSeconds : SpaceMMO::Rifle::LowerSeconds);

	Raise = FMath::Clamp(Raise + (bUp ? Rate : -Rate), 0.0f, 1.0f);

	USkeletalMeshComponent* const Body = Pawn->GetBodyMesh();

	// Seen when the body is: first person hides this character's own body (the camera is in its head) without
	// reaching what is attached to it, and a rifle with no hands on it would hang in front of the eyes.
	SetVisibility(GetStaticMesh() != nullptr && Body != nullptr && Body->IsVisible());

	if (USpaceMMOBodyAnimInstance* const Anim = Body != nullptr ? Cast<USpaceMMOBodyAnimInstance>(Body->GetAnimInstance()) : nullptr)
	{
		Anim->RifleAlpha = Raise;

		// This body's own grip on the fore-grip (task 225).
		const FSpaceMMOCharacterBody* const Race = ASpaceMMOCharacterPawn::FindBody(Pawn->GetRaceBodies(), Pawn->GetBodyRace());

		if (Race != nullptr)
		{
			Anim->LeftHandAt = Race->RifleLeftHandAt;
			Anim->LeftHandTurn = Race->RifleLeftHandTurn;
		}

		// The legs (task 224 piece 1b): with the body turned to the aim, they step the way it goes against that.
		const float GroundRate = DeltaTime / static_cast<float>(SpaceMMO::Rifle::StrafeGroundSeconds);

		OnGround = FMath::Clamp(OnGround + (Pawn->IsOnGround() ? GroundRate : -GroundRate), 0.0f, 1.0f);
		Anim->StrafeAlpha = static_cast<float>(SpaceMMO::Rifle::StrafeWeight(Raise, OnGround, Ground) * (1.0f - Lowered));
		Anim->StrafeDirection = static_cast<float>(Pawn->GetAnimationDirectionDegrees());

		const double Input = SpaceMMO::Rifle::StrafeInputSpeed(Ground, Race != nullptr ? Race->RifleStrideScale : 1.0);

		Anim->StrafeGait = static_cast<float>(SpaceMMO::Rifle::StrafeGait(Input));
		Anim->StrafeWalkRate = static_cast<float>(SpaceMMO::Rifle::StrafeRate(Input, SpaceMMO::Rifle::StrafeWalkSpeed));
		Anim->StrafeJogRate = static_cast<float>(SpaceMMO::Rifle::StrafeRate(Input, SpaceMMO::Rifle::StrafeJogSpeed));

		// The owner's rifle follows their view as they look; anyone else's holds the pitch of their last shot. Lowered
		// for a sprint, it points at the ground ahead.
		const double Aim = Pawn->IsLocallyControlled() ? Pawn->GetViewPitchDegrees() : Fighting->GetShotAimPitch();

		Anim->AimPitchInput = static_cast<float>(SpaceMMO::Rifle::AimOffsetInput(
			FMath::Lerp(Aim, SpaceMMO::Rifle::LoweredAimDegrees, static_cast<double>(Lowered))));
	}

	ShowMuzzleFlash(SinceShot);

	// And at the muzzle, the end a target faces, on the shroud's clock so the two pulse together.
	ShowChargeMuzzle(Charge, Now * SpaceMMO::ShotEffects::Speed(), Pawn->IsLocallyControlled());

	// Each shot's flare, over the heat steady fire has built up.
	if (Heat != nullptr)
	{
		const double Flare = SinceShot >= 0.0 ? SpaceMMO::Rifle::FlareGlow * FMath::Exp(-SinceShot / SpaceMMO::Rifle::FlareSeconds) : 0.0;

		// And the charge, for everyone to see coming (task 232): orange building, ice and pulsing at full.
		const int32 Showing = Charge < 0.0 ? 0 : Charge >= 1.0 ? 2 : 1;

		if (Showing != ShownCharge)
		{
			Heat->SetVectorParameterValue(TEXT("GlowColour"), Showing == 2 ? SpaceMMO::Rifle::ChargeFullColour() : RestGlowColour);

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s's shroud %s."), *GetNameSafe(GetOwner()),
				Showing == 2 ? TEXT("shows a full charge, in ice") : Showing == 1 ? TEXT("glows with a charge") : TEXT("shows no charge"));

			ShownCharge = Showing;
		}

		Heat->SetScalarParameterValue(TEXT("Glow"),
			static_cast<float>(SpaceMMO::Rifle::RestingGlow + Flare + SpaceMMO::Rifle::HeatGlow * GetHeat()
				+ SpaceMMO::Rifle::ChargeGlow(Charge, Now * SpaceMMO::ShotEffects::Speed())
				+ SpaceMMO::Rifle::VentGlow(SinceVent(), FSpaceMMOVent::FlareSeconds, VentHeat)));
	}
}
