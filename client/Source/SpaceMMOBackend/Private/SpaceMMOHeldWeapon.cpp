#include "SpaceMMOHeldWeapon.h"

#include "Animation/AnimSequenceBase.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMORifle.h"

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
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s carries %s (%s)."), *GetNameSafe(GetOwner()),
		ItemKey.IsEmpty() ? TEXT("nothing") : *ItemKey, Mesh != nullptr ? *Mesh->GetName() : TEXT("no model"));
}

void USpaceMMOHeldWeapon::Hang(const bool bHands)
{
	if (bHung && bHands == bInHands)
	{
		return;
	}

	const ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	USkeletalMeshComponent* const Body = Pawn != nullptr ? Pawn->GetBodyMesh() : nullptr;

	if (Body == nullptr)
	{
		return;
	}

	const FName Bone = bHands ? SpaceMMO::Rifle::HandBone : SpaceMMO::Rifle::BackBone;

	AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Bone);
	// Scaled with the body, as the offsets and the left hand's IK target are: they are in the skeleton's units, so
	// a rifle kept at one size in a 1.3-times body would leave the left hand short of its fore-grip.
	SetRelativeTransform(bHands ? SpaceMMO::Rifle::InHand() : SpaceMMO::Rifle::OnBack());

	bInHands = bHands;
	bHung = true;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Held weapon: %s's %s %s."), *GetNameSafe(GetOwner()), *ShownKey,
		bHands ? TEXT("comes to the hands") : TEXT("goes on the back"));
}

void USpaceMMOHeldWeapon::Fired()
{
	const UWorld* const World = GetWorld();

	FiredRealSeconds = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	if (GetStaticMesh() == nullptr)
	{
		return;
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
	const double SinceOwnShot = FiredRealSeconds >= 0.0 ? Now - FiredRealSeconds : -1.0;

	// Up if this machine saw it fire lately, or the server says it fired lately: the first covers the gap before the
	// replicated time arrives, the second a machine that joined, or missed the unreliable bolt.
	const bool bUp = GetStaticMesh() != nullptr && !Fighting->IsDead()
		&& (SpaceMMO::Rifle::IsDrawn(SinceOwnShot) || SpaceMMO::Rifle::IsDrawn(Fighting->SecondsSinceShot()));

	if (GetStaticMesh() != nullptr)
	{
		Hang(bUp);
	}

	Pawn->SetFacesAim(bUp);

	const float Rate = DeltaTime / static_cast<float>(bUp ? SpaceMMO::Rifle::RaiseSeconds : SpaceMMO::Rifle::LowerSeconds);

	Raise = FMath::Clamp(Raise + (bUp ? Rate : -Rate), 0.0f, 1.0f);

	USkeletalMeshComponent* const Body = Pawn->GetBodyMesh();

	// Seen when the body is: first person hides this character's own body (the camera is in its head) without
	// reaching what is attached to it, and a rifle with no hands on it would hang in front of the eyes.
	SetVisibility(GetStaticMesh() != nullptr && Body != nullptr && Body->IsVisible());

	if (USpaceMMOBodyAnimInstance* const Anim = Body != nullptr ? Cast<USpaceMMOBodyAnimInstance>(Body->GetAnimInstance()) : nullptr)
	{
		Anim->RifleAlpha = Raise;

		// The owner's rifle follows their view as they look; anyone else's holds the pitch of their last shot.
		Anim->AimPitchInput = static_cast<float>(SpaceMMO::Rifle::AimOffsetInput(
			Pawn->IsLocallyControlled() ? Pawn->GetViewPitchDegrees() : Fighting->GetShotAimPitch()));
	}

	if (Heat != nullptr)
	{
		const double Flare = SinceOwnShot >= 0.0 ? SpaceMMO::Rifle::FlareGlow * FMath::Exp(-SinceOwnShot / SpaceMMO::Rifle::FlareSeconds) : 0.0;

		Heat->SetScalarParameterValue(TEXT("Glow"), static_cast<float>(SpaceMMO::Rifle::RestingGlow + Flare));
	}
}
