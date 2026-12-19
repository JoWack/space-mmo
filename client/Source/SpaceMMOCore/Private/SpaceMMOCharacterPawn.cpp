#include "SpaceMMOCharacterPawn.h"

#include "SpaceMMOUserSettings.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "SpaceMMOLog.h"
#include "SpaceMMOBoarding.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOShipPawn.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOViewSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/**
	 * Prints where the character is, where its mesh is drawn, and what is looking at it.
	 *
	 * <strong>Written because three plausible causes were proposed for one symptom and all three
	 * were wrong.</strong> The character does not stay centred while moving, which can be the actor
	 * moving away from the camera, the pose drifting away from the actor, or the view being
	 * attached to something else entirely — and no amount of reasoning from a screenshot separates
	 * them. This prints the three numbers that do.
	 *
	 * A console variable rather than a command-line flag, for two reasons: this machine mangles
	 * Unreal arguments, and a running game reads its command line once, which is exactly the trap
	 * that has already cost two rounds today. Toggle it with `SpaceMMO.LogCharacterDraw 1`.
	 */
	static TAutoConsoleVariable<int32> CVarLogCharacterDraw(
		TEXT("SpaceMMO.LogCharacterDraw"),
		1,
		TEXT("Log the character's actor, mesh and camera positions once a second."),
		ECVF_Default);

	/**
	 * Plays your own character as one race (task 182); -1 gives it its real race back.
	 *
	 * For seeing every body without a character of each race. It goes the way the real race goes -- to
	 * the server, and from there to every client -- so two clients set to two races each see the other's.
	 * The first version redrew every character on the machine instead, and with two clients each showed
	 * both players as its own choice, which reads exactly like a race that never replicated (Joe's
	 * playtest, 5 October).
	 */
	static TAutoConsoleVariable<int32> CVarForceBodyRace(
		TEXT("SpaceMMO.ForceBodyRace"),
		-1,
		TEXT("Play your own character as this race, as everyone sees it: 0 Humanoid, 1 Martian, ")
		TEXT("2 SpaceElf, 3 SpaceOrc. -1 gives it its real race back."),
		ECVF_Default);

	/**
	 * How other players are drawn (task 182): 1 draws the newest state's projection and eases out only
	 * each update's jump (FRemoteFollower); 0 is the first way, a blend toward the projection at 5 a
	 * second that trails a runner by 1.2 m. A switch so one session can compare them.
	 */
	static TAutoConsoleVariable<int32> CVarRemoteSmoothing(
		TEXT("SpaceMMO.RemoteSmoothing"),
		1,
		TEXT("1: draw other players at their projected position, easing out each update's jump. ")
		TEXT("0: the old blend toward it, which trails a moving player."),
		ECVF_Default);

	/**
	 * Walks your own character by itself (task 182): a wide circle, sprinting every other lap, stopping
	 * for a second in eight. Its input goes to the server like a player's, so a second client watching it
	 * measures how other players are drawn without anyone at the keys. Development only.
	 */
	static TAutoConsoleVariable<int32> CVarAutoWalk(
		TEXT("SpaceMMO.AutoWalk"),
		0,
		TEXT("1: walk this client's character in a circle by itself, for measuring how others see it."),
		ECVF_Default);

	/**
	 * Rolls your own character by itself every so many seconds, left then right (task 195), so one person can shoot it
	 * from a second window and see a shot go through the untouchable start of a roll. Its press goes to the server like
	 * the key's. Every press is logged here, and the server logs each dodge it begins and each shot that went through
	 * one. 2.5 s or more keeps up with the stamina it costs; less runs the pool dry and the log says so.
	 */
	static TAutoConsoleVariable<float> CVarAutoDodge(
		TEXT("SpaceMMO.AutoDodge"),
		0.0f,
		TEXT("Seconds between rolls this client's character makes by itself, left then right; 0 is off. ")
		TEXT("2.5 keeps up with stamina. For shooting a rolling target from another window."),
		ECVF_Default);

	/** How fast each update's jump eases out when drawing another player, and the jump taken at once. */
	constexpr double RemoteEasePerSecond = 10.0;
	constexpr double RemoteSnapKilometres = 0.002;

	// The cameras as framed for the human, 180 cm: the third-person pivot and the first-person eyes, above
	// the feet. A taller race's are these scaled by its height (177).
	constexpr double ThirdPersonPivotCentimetres = 160.0;
	constexpr double FirstPersonEyeCentimetres = 165.0;
}

const FName ASpaceMMOCharacterPawn::DodgeSlot(TEXT("DefaultSlot"));

FSystemCoordinate FRemoteFollower::Projected(const double Now) const
{
	return FShipFlightModel::Extrapolate(Position, VelocityCentimetres, Now - ReceivedAt);
}

void FRemoteFollower::Receive(
	const FSystemCoordinate& NewPosition, const FVector& NewVelocityCentimetres, const double Now,
	const double SnapKilometres)
{
	// Where the drawing is this instant, by the old state, so the new one changes nothing on screen yet.
	const FVector WasDrawing = bHasState
		? Projected(Now).Kilometres + OffsetKilometres
		: NewPosition.Kilometres;

	Position = NewPosition;
	VelocityCentimetres = NewVelocityCentimetres;
	ReceivedAt = Now;
	bHasState = true;

	OffsetKilometres = WasDrawing - NewPosition.Kilometres;

	if (OffsetKilometres.Size() > SnapKilometres)
	{
		OffsetKilometres = FVector::ZeroVector;
	}
}

FSystemCoordinate FRemoteFollower::Draw(const double Now, const double DeltaSeconds, const double EasePerSecond)
{
	OffsetKilometres *= FMath::Exp(-EasePerSecond * FMath::Max(DeltaSeconds, 0.0));

	return FSystemCoordinate(Projected(Now).Kilometres + OffsetKilometres);
}

ASpaceMMOCharacterPawn::ASpaceMMOCharacterPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;

	// Off for the same reason as the ship: Unreal replicates world transforms, and world
	// transforms are not comparable between clients that rebase independently.
	SetReplicateMovement(false);

	CharacterRoot = CreateDefaultSubobject<USceneComponent>(TEXT("CharacterRoot"));
	SetRootComponent(CharacterRoot);

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(CharacterRoot);

	// Position is owned by the walk model and ground contact, not by Chaos. Leaving collision on
	// would let the solver fight the authoritative position and win intermittently.
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaceholderMesh(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	if (PlaceholderMesh.Succeeded())
	{
		Body->SetStaticMesh(PlaceholderMesh.Object);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BodyMaterial(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	if (BodyMaterial.Succeeded())
	{
		Body->SetMaterial(0, BodyMaterial.Object);
	}

	// The engine cylinder is 100 cm tall with its origin at the centre, so a person-sized one is
	// scaled to 1.8 and lifted 90 cm: it then spans 0 to 180 cm above the root, standing on its
	// feet with its head at 1.8 m and both cameras -- at 160 and 165 cm -- at eye height.
	//
	// The scale was 0.9, which is what this comment's arithmetic gives if the mesh is 200 cm tall.
	// It is 100, measured: half height 50. So the character was 90 cm tall with its feet 45 cm
	// above its own origin -- floating on the flat, and buried to the knees on anything sloped,
	// which is two symptoms of one number.
	Body->SetRelativeScale3D(FVector(0.4, 0.4, 1.8));
	Body->SetRelativeLocation(FVector(0.0, 0.0, 90.0));

	// The real body, sharing the placeholder's root and its convention: the pawn's origin is the
	// character's feet, so a model whose own origin is at its feet needs no offset at all.
	BodyMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(CharacterRoot);

	// Collision off for the same reason the placeholder's is: position is owned by the walk model
	// and ground contact, and a solver given an opinion here would fight the authoritative one and
	// win intermittently.
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// What is drawn on the ground is not on whoever stands in it: Vent's ring lit its user's legs (task 231).
	BodyMesh->SetReceivesDecals(false);

	// Animation is drawn, not simulated. Ticking the pose after physics keeps it out of the way of
	// anything that decides where the character actually is.
	BodyMesh->PrimaryComponentTick.TickGroup = TG_PostPhysics;

	// Hidden until a mesh is actually configured, so an unset path shows the tube rather than
	// nothing at all.
	BodyMesh->SetVisibility(false);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(CharacterRoot);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->SetRelativeLocation(FVector(0.0, 0.0, ThirdPersonPivotCentimetres));
	CameraBoom->bDoCollisionTest = false;

	// Follows the character's own orientation rather than the controller's, because the character's
	// up is the ground's normal and the controller has no idea where that points.
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bInheritPitch = true;
	CameraBoom->bInheritYaw = true;
	CameraBoom->bInheritRoll = true;

	ThirdPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ThirdPersonCamera"));
	ThirdPersonCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(CharacterRoot);
	FirstPersonCamera->SetRelativeLocation(FVector(20.0, 0.0, FirstPersonEyeCentimetres));
	FirstPersonCamera->SetActive(false);
}

void ASpaceMMOCharacterPawn::BeginPlay()
{
	Super::BeginPlay();

	Navigation = FShipNavigation();
	Navigation.SystemPosition = FSystemCoordinate(StartingSystemPositionKilometres);
	Navigation.RenderOrigin = Navigation.SystemPosition;

	double StartX = 0.0;
	double StartY = 0.0;
	double StartZ = 0.0;

	if (FParse::Value(FCommandLine::Get(), TEXT("WalkStartX="), StartX)
		| FParse::Value(FCommandLine::Get(), TEXT("WalkStartY="), StartY)
		| FParse::Value(FCommandLine::Get(), TEXT("WalkStartZ="), StartZ))
	{
		Navigation.SystemPosition = FSystemCoordinate(FVector(StartX, StartY, StartZ));
		Navigation.RenderOrigin = Navigation.SystemPosition;
	}

	// Before the ground is resolved, because it changes what is drawn rather than where anything
	// is, and a warning about a missing model is worth having in the log above the first frame.
	ApplyCharacterMesh();
	ApplyCameraView();

	// Said out loud whether it is on or off, because the alternative has already happened: a console
	// variable resets every run, and a run where somebody forgot to set it produces a log with no
	// draw lines in it -- which is indistinguishable from a run where nothing went wrong. A
	// diagnostic that can silently not happen is worse than none, because it answers anyway, and
	// this line is what makes "off" a fact rather than an absence.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Character draw logging is %s (SpaceMMO.LogCharacterDraw)."),
		CVarLogCharacterDraw.GetValueOnGameThread() > 0 ? TEXT("ON") : TEXT("OFF"));

	// Picked up rather than reset. This pawn is spawned fresh every time somebody steps out of a
	// ship, and a camera that jumped back to its default on every trip would be worse than one that
	// never moved.
	if (const UGameInstance* const Game = GetGameInstance())
	{
		if (const USpaceMMOViewSubsystem* const Remembered =
			Game->GetSubsystem<USpaceMMOViewSubsystem>())
		{
			View.ArmTargetCentimetres = Remembered->CharacterArmCentimetres;
		}
	}

	if (CameraBoom != nullptr && View.ArmTargetCentimetres > 0.0)
	{
		CameraBoom->TargetArmLength = static_cast<float>(View.ArmTargetCentimetres);
	}

	// Resolve the ground before the first step so the character starts standing on the surface with
	// its up already correct, rather than upright in world space and snapping on frame one.
	ResolveSurface();

	WalkState.Rotation = FCharacterWalkModel::AlignToSurface(GetActorQuat(), SurfaceNormal);

	PublishRenderOrigin();
	ApplyWorldTransform();

	UE_LOG(LogSpaceMMO, Log, TEXT("Character ready at %s, up %s"),
		*Navigation.SystemPosition.ToString(), *SurfaceNormal.ToCompactString());
}

void ASpaceMMOCharacterPawn::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ASpaceMMOCharacterPawn, NetState);
	DOREPLIFETIME(ASpaceMMOCharacterPawn, BodyRace);
	DOREPLIFETIME(ASpaceMMOCharacterPawn, bMovementLocked);
}

void ASpaceMMOCharacterPawn::SetBodyRace(const int32 RealRace)
{
	// SpaceMMO.ForceBodyRace stands in for the real race here, before anything is sent, so the server
	// and every other client see the same choice.
	const int32 Forced = CVarForceBodyRace.GetValueOnGameThread();
	const int32 Race = Forced >= 0 ? Forced : RealRace;

	if (Race == BodyRace || Race == BodyRaceRequested)
	{
		return;
	}

	if (Forced >= 0)
	{
		UE_LOG(LogSpaceMMO, Log, TEXT("SpaceMMO.ForceBodyRace plays this character as race %d (its own is %d)."),
			Race, RealRace);
	}

	BodyRaceRequested = Race;

	// On a listen server or in a standalone game this client is the server, and the property is set
	// here; a remote client asks, and draws the body when the value comes back.
	if (HasAuthority())
	{
		ServerSetBodyRace_Implementation(Race);
	}
	else
	{
		ServerSetBodyRace(Race);
	}
}

void ASpaceMMOCharacterPawn::ServerSetBodyRace_Implementation(const int32 Race)
{
	if (Race == BodyRace)
	{
		return;
	}

	BodyRace = Race;

	// The server applies it too: a listen server draws, and a dedicated one says in its log which race
	// each pawn is, which is the first thing to read when a body comes out wrong on someone's screen.
	ApplyCharacterMesh();
}

void ASpaceMMOCharacterPawn::OnRep_BodyRace()
{
	ApplyCharacterMesh();
}

const FSpaceMMOCharacterBody* ASpaceMMOCharacterPawn::FindBody(
	const TArray<FSpaceMMOCharacterBody>& Bodies, const int32 Race)
{
	return Bodies.FindByPredicate([Race](const FSpaceMMOCharacterBody& Body) { return Body.Race == Race; });
}

FSoftClassPath ASpaceMMOCharacterPawn::AnimClassFor(const FSpaceMMOCharacterBody* const Body, const FSoftClassPath& Default)
{
	return Body != nullptr && !Body->AnimClass.IsNull() ? Body->AnimClass : Default;
}

void ASpaceMMOCharacterPawn::ResolveSurface()
{
	UWorld* World = GetWorld();

	if (World == nullptr)
	{
		return;
	}

	Gravity = FVector::ZeroVector;
	const bool bWasOnGround = bOnGround;

	// Nothing to stand on yet. Recorded rather than ignored, so the first planet to appear can put
	// the character on the ground instead of above it.
	bool bFoundAPlanet = false;

	bOnGround = false;
	SurfaceNormal = FVector::UpVector;

	FGroundContact Ground;

	// Which body this character is standing on, chosen once.
	//
	// <strong>Gravity below is summed over every planet; standing is about exactly one.</strong>
	// Those are different questions and they were being answered by the same loop, which was
	// invisible while the scene held a single planet and is a bug the moment it holds five: the
	// surface normal was last-writer-wins across the iterator, and the first-ground placement took
	// whichever planet came back first -- so a character spawning at the Capital could be stood on
	// Grimhold, two hundred kilometres away (task 157).
	const ASpaceMMOPlanetActor* const Underfoot =
		ASpaceMMOPlanetActor::NearestTo(World, Navigation.SystemPosition);

	for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
	{
		bFoundAPlanet = true;

		const FPlanetConfig& Planet = It->GetPlanetConfig();

		const bool bIsUnderfoot = *It == Underfoot;

		// The first planet this character has ever seen, and it is below them: the spawn placed
		// them above where the ground was going to be, because at that moment nothing could say
		// where that was.
		//
		// Placed rather than dropped, using the same height function contact uses -- so this is not
		// the spawn positioning somebody by hand, it is the ground being met immediately instead of
		// after fifty metres of falling. Which planet's terrain it lands on is whatever the actor is
		// wearing now, so a body reshaped by content after the spawn is still the one answered
		// against (task 129).
		if (bAwaitingFirstGround && bIsUnderfoot)
		{
			bAwaitingFirstGround = false;

			const FVector Up =
				(Navigation.SystemPosition.Kilometres - Planet.Centre.Kilometres).GetSafeNormal();

			if (!Up.IsNearlyZero())
			{
				Navigation.SystemPosition = FSystemCoordinate(FPlanetTerrain::SurfacePosition(
					Planet, It->GetTerrainConfig(), Up).Kilometres
					+ (Up * StandingHeightKilometres));

				WalkState.Velocity = FVector::ZeroVector;

				UE_LOG(LogSpaceMMO, Log,
					TEXT("Stood on the ground at %s rather than falling to it."),
					*Navigation.SystemPosition.ToString());
			}
		}

		Gravity += FPlanetPhysics::GravityAcceleration(Planet, Navigation.SystemPosition);

		const FGroundContact Contact = FPlanetTerrain::ResolveContact(
			Planet,
			It->GetTerrainConfig(),
			Navigation.SystemPosition,
			WalkState.Velocity,
			StandingHeightKilometres,
			FPlanetTerrain::DefaultContactToleranceKilometres,
			bWasOnGround);

		// The normal is taken from whichever body is underfoot even when not touching it, so a
		// jumping character stays oriented to the ground it left rather than snapping upright.
		//
		// From the nearest body specifically. Unguarded, this was assigned once per planet and the
		// last one the iterator happened to return won -- which with one planet is the right answer
		// and with five is a character standing upright with respect to a world on the far side of
		// the system.
		if (bIsUnderfoot)
		{
			SurfaceNormal = Contact.SurfaceNormal;
		}

		if (!Contact.bOnGround)
		{
			continue;
		}

		bOnGround = true;

		// Recorded, not applied. A building's floor gets its say first, and the higher of the two
		// wins; applying this here is what put a character inside a counter.
		Ground = Contact;

		// Raw facts, and nothing derived from them.
		//
		// Two attempts at computing "how far are the feet off the ground" were both wrong -- one
		// measured along world Z on a character aligned to a sphere, the other used a bounding
		// sphere radius as a stand-in for a cylinder's half height -- and each produced a confident
		// number that disagreed with the screen. So this prints what is actually known and leaves
		// the arithmetic to whoever is reading, which is the only version that cannot be subtly
		// wrong.
		if (!bReportedStandingGap)
		{
			bReportedStandingGap = true;

			// Whichever body is actually being drawn.
			//
			// It measured the placeholder unconditionally, which stopped being the right answer
			// the moment a character model could be configured: the tube is hidden then, and the
			// diagnostic would have gone on confidently describing a cylinder nobody can see while
			// the visible character floated or sank. A measurement that silently measures the
			// wrong thing is worse than none, because it answers anyway.
			const bool bUsingModel =
				BodyMesh != nullptr
				&& BodyMesh->GetSkeletalMeshAsset() != nullptr
				&& BodyMesh->IsVisible();

			const USceneComponent* const Drawn = bUsingModel
				? static_cast<USceneComponent*>(BodyMesh)
				: static_cast<USceneComponent*>(Body);

			if (Drawn != nullptr)
			{
				// Local bounds, so this is the mesh's own shape rather than where it happens to be
				// standing this frame -- the same reason the static version read the asset's
				// bounds rather than the component's world ones.
				const FBoxSphereBounds Local = bUsingModel
					? BodyMesh->GetSkeletalMeshAsset()->GetBounds()
					: (Body->GetStaticMesh() != nullptr
						? Body->GetStaticMesh()->GetBounds()
						: FBoxSphereBounds(ForceInit));

				const FVector Scale = Drawn->GetRelativeScale3D();

				UE_LOG(LogSpaceMMO, Log,
					TEXT("Standing gap: drawing the %s; standing height %.1f cm; relative Z %.1f cm, "
						"scale Z %.2f; mesh local origin Z %.1f, half height %.1f cm -> scaled half "
						"height %.1f cm, so mesh spans %.1f..%.1f cm above the root."),
					bUsingModel ? TEXT("character model") : TEXT("placeholder tube"),
					StandingHeightKilometres * 100000.0,
					Drawn->GetRelativeLocation().Z,
					Scale.Z,
					Local.Origin.Z,
					Local.BoxExtent.Z,
					Local.BoxExtent.Z * Scale.Z,
					Drawn->GetRelativeLocation().Z
						+ ((Local.Origin.Z - Local.BoxExtent.Z) * Scale.Z),
					Drawn->GetRelativeLocation().Z
						+ ((Local.Origin.Z + Local.BoxExtent.Z) * Scale.Z));
			}
		}
	}

	// Still no planet. Keep waiting: one arrives a few hundred milliseconds after a connection gets
	// its pawn, and until then there is nowhere to stand.
	//
	// Never for a character who was put back somewhere recorded. They are already standing where
	// they were standing, and re-arming this would move them to whatever the height field says is
	// under that spot the moment a planet appeared -- off a roof, out of a station, down a cliff.
	if (!bFoundAPlanet && !bResumedFromRecord)
	{
		bAwaitingFirstGround = true;
	}

	// Both answers are in. One of them is now applied.
	ResolveFooting(bWasOnGround, Ground);
}

FVector ASpaceMMOCharacterPawn::GroundNormalAt(const FSystemCoordinate& Where) const
{
	const ASpaceMMOPlanetActor* const Underfoot = ASpaceMMOPlanetActor::NearestTo(GetWorld(), Where);

	// As ResolveSurface leaves it with nothing to stand on.
	if (Underfoot == nullptr)
	{
		return FVector::UpVector;
	}

	// ResolveContact's own normal rather than a second way of computing it, so the copy drawing somebody
	// and the client walking them cannot come to disagree. It depends on where, not on how fast.
	return FPlanetTerrain::ResolveContact(
		Underfoot->GetPlanetConfig(),
		Underfoot->GetTerrainConfig(),
		Where,
		FVector::ZeroVector,
		StandingHeightKilometres).SurfaceNormal;
}

void ASpaceMMOCharacterPawn::ResolveFooting(
	const bool bWasStanding, const FGroundContact& Ground)
{
	UWorld* const World = GetWorld();

	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	const FVector Up = SurfaceNormal.GetSafeNormal();

	// Nothing to probe with. The ground still gets applied: refusing to answer must not also
	// discard the answer that was already arrived at.
	if (World == nullptr || Origin == nullptr || CollisionRadiusCentimetres <= 0.0
		|| Up.IsNearlyZero())
	{
		StandOnGround(Ground);

		return;
	}

	const double HalfHeight =
		FMath::Max(CollisionRadiusCentimetres, GetBodyHeightCentimetres() * 0.5);

	const FVector Feet = Origin->ToWorldLocation(Navigation.SystemPosition);

	// The probe starts with its lowest point above the feet rather than at them, so a character
	// resting exactly on a floor sweeps against it cleanly instead of beginning inside it. Ten
	// centimetres of headroom costs nothing in a building with four metre ceilings.
	const FVector From = Feet + Up * (HalfHeight + FloorProbeLiftCentimetres);
	const FVector To = Feet + Up * (HalfHeight - FloorProbeReachCentimetres);

	// Simple collision only, as everywhere else here: a mesh imported without it is invisible to
	// this, and a floor nobody can stand on looks exactly like a floor that is not there.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SpaceMMOCharacterFloor), false, this);

	FHitResult Hit;

	const bool bFound = World->SweepSingleByChannel(
		Hit,
		From,
		To,
		FRotationMatrix::MakeFromZ(Up).ToQuat(),
		ECC_Pawn,
		FCollisionShape::MakeCapsule(
			static_cast<float>(CollisionRadiusCentimetres), static_cast<float>(HalfHeight)),
		Params);

	// A probe that begins inside something says nothing about what is underfoot -- it reports the
	// way out of what it started in. ResolveBlocking pushes a character out of walls, but only while
	// it moves, and the ground then takes it straight back down. So a way out that leads up through
	// a floor is taken here, measured rather than guessed: the floor's top is found from above
	// (task 175). Any other way out still waits for ResolveBlocking.
	if (bFound && Hit.bBlockingHit && Hit.bStartPenetrating && ClimbOutOfFloor(Hit, Up, HalfHeight))
	{
		return;
	}

	if (!bFound || !Hit.bBlockingHit || Hit.bStartPenetrating)
	{
		StandOnGround(Ground);

		return;
	}

	const FVector FloorFeet = Hit.Location - Up * HalfHeight;

	const double GapCentimetres = FVector::DotProduct(Feet - FloorFeet, Up);

	const double SeparationSpeed = FVector::DotProduct(WalkState.Velocity, Up);

	if (!FCharacterWalkModel::StandsOn(
			Hit.ImpactNormal, Up, GapCentimetres, SeparationSpeed, bWasStanding))
	{
		StandOnGround(Ground);

		return;
	}

	// Both have hold. The higher one wins, which is the whole arbitration: a floor below the ground
	// is a floor the ground is standing on top of, and a floor above it is a building.
	//
	// Compared in world space, because that is the frame the sweep answered in. Converting the
	// ground's system coordinate across is one call; treating the sweep's centimetres as kilometres
	// would be a number that looks like a comparison and is not one.
	if (Ground.bOnGround
		&& FVector::DotProduct(Origin->ToWorldLocation(Ground.Position) - FloorFeet, Up) > 0.0)
	{
		StandOnGround(Ground);

		return;
	}

	Navigation.SystemPosition = FSystemCoordinate(
		Navigation.SystemPosition.Kilometres
		+ ((FloorFeet - Feet) / SpaceMMO::Coordinates::CentimetresPerKilometre));

	bOnGround = true;

	const bool bBegan = StoodOn.Get() != Hit.GetActor();

	StoodOn = Hit.GetActor();

	// Resolved along the character's own up rather than along the surface's normal, and the
	// difference matters on the stair ramp. Up on a planet is the direction away from its centre --
	// that substitution is what makes the whole walk model work -- and a character leaning 26
	// degrees because the floor under one foot is a slope would be a body that disagrees with every
	// other thing standing in the building.
	WalkState = FCharacterWalkModel::ResolveBlockingHit(WalkState, Up, 0.0);

	if (bBegan && CVarLogCharacterDraw.GetValueOnGameThread() > 0)
	{
		// Where the thing being stood on changes, and not otherwise.
		//
		// The first version of this logged where standing began and asked bOnGround, which
		// ResolveSurface clears at the top of every call -- so it fired on almost every one, twice a
		// frame, 8622 times in a session, and said nothing by saying it constantly. Tracking what is
		// underfoot rather than whether anything is says the same thing in one line per floor.
		UE_LOG(LogSpaceMMO, Log,
			TEXT("Standing on %s, %.1f cm %s the feet, normal %s."),
			*GetNameSafe(Hit.GetActor()),
			FMath::Abs(GapCentimetres),
			GapCentimetres >= 0.0 ? TEXT("below") : TEXT("above"),
			*Hit.ImpactNormal.ToCompactString());
	}
}

void ASpaceMMOCharacterPawn::StandOnGround(const FGroundContact& Ground)
{
	StoodOn = nullptr;

	if (!Ground.bOnGround)
	{
		return;
	}

	Navigation.SystemPosition = Ground.Position;
	WalkState.Velocity = Ground.Velocity;
}

void ASpaceMMOCharacterPawn::ReportEmbedding(const FHitResult& Inside, const TCHAR* Outcome)
{
	const UWorld* const World = GetWorld();
	const double Now = World != nullptr ? World->GetTimeSeconds() : 0.0;

	if (Now < NextEmbeddingReportSeconds)
	{
		return;
	}

	NextEmbeddingReportSeconds = Now + 2.0;

	UE_LOG(LogSpaceMMO, Log,
		TEXT("Feet inside %s (%s), %.1f cm deep, way out %s: %s."),
		*GetNameSafe(Inside.GetActor()), *GetNameSafe(Inside.GetComponent()), Inside.PenetrationDepth,
		*Inside.Normal.ToCompactString(), Outcome);
}

bool ASpaceMMOCharacterPawn::ClimbOutOfFloor(const FHitResult& Inside, const FVector& Up, const double HalfHeight)
{
	UWorld* const World = GetWorld();

	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (World == nullptr || Origin == nullptr)
	{
		return false;
	}

	// Out through the side of something is a wall's business, and ResolveBlocking's.
	if (!FCharacterWalkModel::WayOutIsUp(Inside.Normal, Up))
	{
		ReportEmbedding(Inside, TEXT("the way out is not up; left to ResolveBlocking"));

		return false;
	}

	const FVector Feet = Origin->ToWorldLocation(Navigation.SystemPosition);

	// The same capsule, brought down onto the floor from a step's reach above the feet. The first
	// thing it meets is the top of whatever the feet are inside -- or, if it began inside something
	// too, there is nothing here to stand on that this can find, and the answer is no.
	const FVector From = Feet + Up * (HalfHeight + FCharacterWalkModel::DeepestClimbOutCentimetres);
	const FVector To = Feet + Up * HalfHeight;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SpaceMMOCharacterClimbOut), false, this);
	FHitResult Top;

	const bool bTop = World->SweepSingleByChannel(
		Top,
		From,
		To,
		FRotationMatrix::MakeFromZ(Up).ToQuat(),
		ECC_Pawn,
		FCollisionShape::MakeCapsule(
			static_cast<float>(CollisionRadiusCentimetres), static_cast<float>(HalfHeight)),
		Params);

	if (!bTop || !Top.bBlockingHit || Top.bStartPenetrating)
	{
		ReportEmbedding(Inside, !bTop || !Top.bBlockingHit
			? TEXT("nothing to stand on within a metre above the feet")
			: TEXT("a metre above the feet is inside something too"));

		return false;
	}

	const FVector FloorFeet = Top.Location - Up * HalfHeight;
	const double AboveCentimetres = FVector::DotProduct(FloorFeet - Feet, Up);

	if (!FCharacterWalkModel::ClimbsOutOnto(Inside.Normal, Top.ImpactNormal, Up, AboveCentimetres))
	{
		ReportEmbedding(Inside, *FString::Printf(
			TEXT("the top found above is no floor to climb onto: %.1f cm up, normal %s"),
			AboveCentimetres, *Top.ImpactNormal.ToCompactString()));

		return false;
	}

	Navigation.SystemPosition = FSystemCoordinate(
		Navigation.SystemPosition.Kilometres
		+ ((FloorFeet - Feet + Up * FCharacterWalkModel::SeparationCentimetres(0.0))
			/ SpaceMMO::Coordinates::CentimetresPerKilometre));

	bOnGround = true;
	StoodOn = Top.GetActor();
	WalkState = FCharacterWalkModel::ResolveBlockingHit(WalkState, Up, 0.0);

	// Always said, not behind the draw-logging switch: it happens only when something has put a
	// character inside a floor, and the line is how the next one is found without a playtest.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Climbed out of %s: the feet were %.0f cm inside its floor, at %s."),
		*GetNameSafe(Top.GetActor()), AboveCentimetres, *Navigation.SystemPosition.ToString());

	return true;
}

void ASpaceMMOCharacterPawn::ResolveBlocking(const FSystemCoordinate& From)
{
	UWorld* const World = GetWorld();

	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (World == nullptr || Origin == nullptr || CollisionRadiusCentimetres <= 0.0)
	{
		return;
	}

	// The sweep happens in Unreal world space, which is the render origin's frame -- and both ends
	// are converted in the same frame, so a rebase between frames cannot skew the sweep. That is
	// the whole reason this is a query and not a physics body: there is no state to carry across a
	// rebase.
	const FVector Start = Origin->ToWorldLocation(From);
	const FVector End = Origin->ToWorldLocation(Navigation.SystemPosition);

	if (FVector::DistSquared(Start, End) < UE_DOUBLE_SMALL_NUMBER)
	{
		// Standing still asks nothing of the world, so it neither begins a contact nor ends one. A
		// character resting against a hull is still resting against it, and counting those seconds
		// as time spent failing to walk is how a diagnostic learns to cry wolf.
		return;
	}

	// A capsule standing on the character's feet, which is where the pawn's origin is.
	const double HalfHeight =
		FMath::Max(CollisionRadiusCentimetres, GetBodyHeightCentimetres() * 0.5);

	const FVector Up = SurfaceNormal.GetSafeNormal().IsNearlyZero()
		? FVector::UpVector
		: SurfaceNormal.GetSafeNormal();

	const FVector Lift = Up * HalfHeight;

	const FQuat Orientation = FRotationMatrix::MakeFromZ(Up).ToQuat();

	const FCollisionShape Capsule = FCollisionShape::MakeCapsule(
		static_cast<float>(CollisionRadiusCentimetres), static_cast<float>(HalfHeight));

	// Simple collision only, which is what leaving bTraceComplex false selects -- the engine picks
	// exactly one of the two, never both. An imported mesh with no simple collision is invisible to
	// this sweep however solid it looks, which is why placement warns about one.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SpaceMMOCharacterBlocking), false, this);

	// Capsule centres rather than feet, because that is what a sweep moves.
	FVector Here = Start + Lift;
	FVector Want = End + Lift;

	const AActor* Touched = nullptr;
	FVector LastNormal = FVector::ZeroVector;

	// Three passes. The first stops the character against whatever it walked into; the second
	// spends the rest of the step along that surface, which is the difference between sliding and
	// being pinned; the third settles the corner where sliding runs into something else. Past that
	// the character is in a crevice and stopping is the honest answer.
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		FHitResult Hit;

		const bool bHit = World->SweepSingleByChannel(
			Hit, Here, Want, Orientation, ECC_Pawn, Capsule, Params);

		if (!bHit || !Hit.bBlockingHit)
		{
			Here = Want;

			break;
		}

		Touched = Hit.GetActor();

		// A sweep that begins inside something has no surface to report crossing, so its impact
		// normal means nothing; what it does know is the shortest way out. Take that and try the
		// step again rather than resolving against a normal that was never measured.
		if (Hit.bStartPenetrating)
		{
			LastNormal = Hit.Normal.GetSafeNormal();

			const FVector Out =
				LastNormal * FCharacterWalkModel::SeparationCentimetres(Hit.PenetrationDepth);

			Here += Out;
			Want += Out;

			continue;
		}

		LastNormal = Hit.ImpactNormal;

		// Stop a hair clear of the contact, then spend what is left of the step along the surface.
		//
		// <strong>Keeping the remainder is the fix.</strong> Clamping to the contact and stopping
		// there leaves a character in continuous contact moving only by the separation push, which
		// measured at six centimetres a second against a walk of six hundred and read in the game as
		// the controls having died. The arithmetic is in the walk model, where it has tests.
		const FVector Contact =
			Hit.Location + LastNormal * FCharacterWalkModel::SeparationCentimetres(0.0);

		Want = Contact + FCharacterWalkModel::SlideDeltaCentimetres(Want - Hit.Location, LastNormal);
		Here = Contact;

		WalkState =
			FCharacterWalkModel::ResolveBlockingHit(WalkState, LastNormal, Hit.PenetrationDepth);
	}

	// Applied as a delta rather than by converting back through the render origin, which has no
	// reverse and would not want one: a difference between two points in the same frame means the
	// same thing whatever the origin happens to be, so this cannot be skewed by a rebase.
	const FVector CorrectionKilometres =
		((Here - Lift) - End) / SpaceMMO::Coordinates::CentimetresPerKilometre;

	Navigation.SystemPosition =
		FSystemCoordinate(Navigation.SystemPosition.Kilometres + CorrectionKilometres);

	ReportBlocking(Touched, LastNormal, (End - Start).Size());
}

void ASpaceMMOCharacterPawn::ReportBlocking(
	const AActor* const Touched, const FVector& Normal, const double WantedCentimetres)
{
	const UWorld* const World = GetWorld();

	if (World == nullptr)
	{
		return;
	}

	const bool bLogging = CVarLogCharacterDraw.GetValueOnGameThread() > 0;

	const AActor* const Was = BlockedBy.Get();

	if (Touched == Was)
	{
		// The same contact, still going. Keep adding up what is being asked of it.
		if (Touched != nullptr)
		{
			BlockedWantedCentimetres += WantedCentimetres;
		}

		return;
	}

	if (Was != nullptr)
	{
		const double Seconds = FMath::Max(0.0, World->GetTimeSeconds() - BlockedSinceSeconds);

		const double GotCentimetres =
			(Navigation.SystemPosition.Kilometres - BlockedFrom.Kilometres).Size()
			* SpaceMMO::Coordinates::CentimetresPerKilometre;

		if (bLogging)
		{
			UE_LOG(LogSpaceMMO, Log,
				TEXT("Cleared %s after %.1f s: asked for %.0f cm along it and got %.0f."),
				*GetNameSafe(Was), Seconds, BlockedWantedCentimetres, GotCentimetres);
		}

		// The line that would have found the pinning bug in one reading rather than in a script over
		// 1794 of them. Asked against got, because a contact going nowhere is only a fault if the
		// character was trying to go somewhere: standing beside a ship for ten seconds asks for
		// nothing and must not read as being stuck.
		//
		// A metre of asking is past any stumble, and a tenth of it arriving is far below anything
		// sliding produces -- a step almost parallel to a surface keeps nearly all of its length,
		// which SpaceMMO.Walk.SpendsTheRestOfTheStepAlongTheWall pins down.
		if (BlockedWantedCentimetres > 100.0 && GotCentimetres < BlockedWantedCentimetres * 0.1)
		{
			UE_LOG(LogSpaceMMO, Warning,
				TEXT("Pinned against %s for %.1f s: asked to move %.0f cm and moved %.0f. That is ")
				TEXT("stuck, not sliding."),
				*GetNameSafe(Was), Seconds, BlockedWantedCentimetres, GotCentimetres);
		}
	}

	BlockedBy = Touched;
	BlockedSinceSeconds = World->GetTimeSeconds();
	BlockedFrom = Navigation.SystemPosition;
	BlockedWantedCentimetres = Touched != nullptr ? WantedCentimetres : 0.0;

	if (Touched != nullptr && bLogging)
	{
		// Named, because a mesh with no collision on it is silently intangible and looks exactly
		// like broken movement code -- which ADR-0013 lists as an accepted cost of this approach.
		UE_LOG(LogSpaceMMO, Log,
			TEXT("Blocked by %s, normal %s. Watching how far it lets the character get."),
			*GetNameSafe(Touched), *Normal.ToCompactString());
	}
}

void ASpaceMMOCharacterPawn::SimulateStep(const double DeltaSeconds)
{
	// Ground first: the walk model needs to know which way is up and whether it has anything to
	// push against before it can decide what this step does.
	ResolveSurface();

	// Locked, nothing pressed moves them (task 194); gravity and the ground still act, so they stay on it. Dodges
	// pressed while locked are taken as seen and do nothing: an empty input's count of none would read as a press, and
	// presses saved up while dead would dodge the moment they came back (task 195).
	FWalkInput Input = PendingInput;

	if (bMovementLocked)
	{
		Input = FWalkInput();
		Input.DodgePresses = PendingInput.DodgePresses;
		WalkState.DodgePressesSeen = PendingInput.DodgePresses;

		// Nor does a shove go on carrying somebody it killed.
		FCharacterWalkModel::EndShove(WalkState);
	}

	WalkState = FCharacterWalkModel::Step(WalkState, Input, WalkConfig, SurfaceNormal, Gravity, bOnGround, DeltaSeconds);

	const FSystemCoordinate Before = Navigation.SystemPosition;

	Navigation.SystemPosition = FSystemCoordinate(
		Navigation.SystemPosition.Kilometres
		+ FCharacterWalkModel::PositionDeltaKilometres(WalkState, DeltaSeconds));

	// Anything solid in the way, before the ground gets a say. A character stopped by a wall has
	// not moved, so resolving the ground at the position they were prevented from reaching would
	// stand them on the wrong piece of terrain for a frame.
	ResolveBlocking(Before);

	// And again after moving, so the step that would have driven the character into a hill is
	// undone in the same frame rather than being visible for one.
	ResolveSurface();

	if (!Navigation.SystemPosition.IsWithinLocalSpaceOf(Navigation.RenderOrigin))
	{
		Navigation.RenderOrigin = Navigation.SystemPosition;
		++Navigation.RebaseCount;
	}
}

void ASpaceMMOCharacterPawn::PublishNetState()
{
	NetState.SystemPosition = Navigation.SystemPosition;
	NetState.Velocity = WalkState.Velocity;
	NetState.Rotation = WalkState.Rotation;
	NetState.bOnGround = bOnGround;
	NetState.FacingEpoch = FacingEpoch;
	NetState.PlacementEpoch = PlacementEpoch;
	NetState.Stamina = static_cast<float>(FMath::Min(WalkState.Stamina, WalkConfig.StaminaMax));
	NetState.StaminaMax = static_cast<float>(WalkConfig.StaminaMax);
	NetState.Dodge = WalkState.Dodge;
	NetState.DodgeSeconds = static_cast<float>(WalkState.DodgeSeconds);
	NetState.DodgesStarted = WalkState.DodgesStarted;
	NetState.ShoveDirection = WalkState.ShoveDirection;
	NetState.ShoveCentimetres = static_cast<float>(WalkState.ShoveCentimetres);
	NetState.ShoveSeconds = static_cast<float>(WalkState.ShoveSeconds);
	NetState.ShovesStarted = WalkState.ShovesStarted;
	NetState.SpeedFactor = static_cast<float>(WalkState.SpeedFactor);

	const UWorld* World = GetWorld();

	NetState.ServerTimeSeconds = World != nullptr ? World->GetTimeSeconds() : 0.0;
}

bool ASpaceMMOCharacterPawn::ServerSendWalkInput_Validate(FWalkInput Input)
{
	// Nothing to reject; Sanitised clamps every axis, so no value here can be hostile.
	return true;
}

void ASpaceMMOCharacterPawn::ServerSendWalkInput_Implementation(FWalkInput Input)
{
	PendingInput = Input.Sanitised();
}

void ASpaceMMOCharacterPawn::ReconcileWithServer(const double DeltaSeconds)
{
	if (NetState.ServerTimeSeconds <= LastAppliedServerTime)
	{
		return;
	}

	LastAppliedServerTime = NetState.ServerTimeSeconds;

	// The server's facing once, at the start, and the client's from then on (task 165). Once, so a
	// facing the server chose -- stepping out of a ship towards its nose -- is the one the client
	// starts turning from; and only once, because after that every facing the server has came from
	// this client a moment ago, and taking it back would undo the turn made since.
	//
	// And again whenever the server has turned the character since (task 145): a new one is stood at
	// their outpost, facing it, seconds after the pawn began, and the client would otherwise never see
	// that turn.
	if (!bTookServerFacing || NetState.FacingEpoch != SeenFacingEpoch)
	{
		WalkState.Rotation = NetState.Rotation;
		bTookServerFacing = true;
		SeenFacingEpoch = NetState.FacingEpoch;
	}

	// Somewhere the server put them on purpose is taken at once, not blended toward (task 200).
	const bool bPlaced = NetState.PlacementEpoch != SeenPlacementEpoch;

	SeenPlacementEpoch = NetState.PlacementEpoch;

	Navigation.SystemPosition = FollowOwnPosition(
		Navigation.SystemPosition, NetState.SystemPosition, Reconciliation, DeltaSeconds, bPlaced);

	WalkState.Velocity = NetState.Velocity;

	// The pool is the server's: this client predicts it between states, and takes the server's when they part by
	// more than the prediction can account for (task 195). Its size comes from the character's stamina level.
	WalkConfig.StaminaMax = NetState.StaminaMax;

	// And how slowed they are (task 231), for every step from here.
	WalkState.SpeedFactor = NetState.SpeedFactor;

	if (FMath::Abs(NetState.Stamina - WalkState.Stamina) > 2.0)
	{
		WalkState.Stamina = NetState.Stamina;
	}

	// Shoved (task 231), which only the server can have begun: taken up from as far into it as the server was, and
	// stepped here from then on. The little it was ahead by the time this arrived is the reconciliation's to close.
	// Whatever dodge was begun here meanwhile, the server refused.
	if (NetState.ShovesStarted != WalkState.ShovesStarted)
	{
		WalkState.ShovesStarted = NetState.ShovesStarted;
		WalkState.ShoveDirection = NetState.ShoveDirection;
		WalkState.ShoveCentimetres = NetState.ShoveCentimetres;
		WalkState.ShoveSeconds = NetState.ShoveSeconds;

		if (FCharacterWalkModel::IsShoved(WalkState))
		{
			WalkState.Dodge = EWalkDodge::None;
			WalkState.DodgeSeconds = 0.0;
		}
	}
}

FSystemCoordinate ASpaceMMOCharacterPawn::FollowOwnPosition(
	const FSystemCoordinate& Predicted, const FSystemCoordinate& Server, const FShipReconciliation& Rules,
	const double DeltaSeconds, const bool bPlacedOnPurpose)
{
	return bPlacedOnPurpose ? Server : FShipFlightModel::ReconcilePosition(Predicted, Server, Rules, DeltaSeconds);
}

void ASpaceMMOCharacterPawn::FollowServerState(const double DeltaSeconds)
{
	const UWorld* World = GetWorld();
	const double Now = World != nullptr ? World->GetTimeSeconds() : 0.0;
	const bool bSmooth = CVarRemoteSmoothing.GetValueOnGameThread() > 0;

	const FSystemCoordinate DrawnBefore = Navigation.SystemPosition;
	const FQuat FacingBefore = WalkState.Rotation;

	if (NetState.ServerTimeSeconds > LastAppliedServerTime)
	{
		// How far this state moves the projection: the correction each update makes, either way of drawing.
		if (RemoteFollower.bHasState)
		{
			const double JumpCentimetres = (RemoteFollower.Projected(Now).Kilometres - NetState.SystemPosition.Kilometres).Size()
				* SpaceMMO::Coordinates::CentimetresPerKilometre;

			RemoteStats.JumpSum += JumpCentimetres;
			RemoteStats.JumpMax = FMath::Max(RemoteStats.JumpMax, JumpCentimetres);
		}

		if (RemoteStats.LastArrival >= 0.0)
		{
			const double Gap = Now - RemoteStats.LastArrival;

			RemoteStats.GapSum += Gap;
			RemoteStats.GapMax = FMath::Max(RemoteStats.GapMax, Gap);
		}

		RemoteStats.LastArrival = Now;
		++RemoteStats.Updates;

		LastAppliedServerTime = NetState.ServerTimeSeconds;
		LastNetStateReceivedAt = Now;

		// Put somewhere on purpose (task 200): started afresh there, with nothing of the old drawing to ease out.
		if (NetState.PlacementEpoch != SeenPlacementEpoch)
		{
			SeenPlacementEpoch = NetState.PlacementEpoch;
			RemoteFollower.bHasState = false;
			Navigation.SystemPosition = NetState.SystemPosition;
		}

		RemoteFollower.Receive(NetState.SystemPosition, NetState.Velocity, Now, RemoteSnapKilometres);
	}

	const FSystemCoordinate Target = RemoteFollower.bHasState
		? RemoteFollower.Projected(Now)
		: NetState.SystemPosition;

	if (bSmooth && !RemoteFollower.bHasState)
	{
		// Nothing from the server yet to project, and an empty follower would draw them at the origin.
		Navigation.SystemPosition = NetState.SystemPosition;
	}
	else if (bSmooth)
	{
		Navigation.SystemPosition = RemoteFollower.Draw(Now, DeltaSeconds, RemoteEasePerSecond);

		// Eased toward the server's facing rather than taking each update's: thirty steps a second
		// show on a turning body.
		WalkState.Rotation = FQuat::Slerp(
			WalkState.Rotation, NetState.Rotation, 1.0 - FMath::Exp(-15.0 * FMath::Max(DeltaSeconds, 0.0)));
	}
	else
	{
		Navigation.SystemPosition = FShipFlightModel::ReconcilePosition(
			Navigation.SystemPosition, Target, Reconciliation, DeltaSeconds);

		// Drawn, not simulated. Orientation comes from the server, which already aligned it to the
		// ground the character is actually standing on.
		WalkState.Rotation = NetState.Rotation;
	}

	WalkState.Velocity = NetState.Velocity;
	bOnGround = NetState.bOnGround;

	// Another player's dodge, as the server has it: which clip to play, and whether a shot from here can touch them.
	WalkState.Stamina = NetState.Stamina;
	WalkConfig.StaminaMax = NetState.StaminaMax;
	WalkState.Dodge = NetState.Dodge;
	WalkState.DodgeSeconds = NetState.DodgeSeconds;
	WalkState.DodgesStarted = NetState.DodgesStarted;

	// And their being thrown back (task 231), for the stagger.
	WalkState.ShoveDirection = NetState.ShoveDirection;
	WalkState.ShoveCentimetres = NetState.ShoveCentimetres;
	WalkState.ShoveSeconds = NetState.ShoveSeconds;
	WalkState.ShovesStarted = NetState.ShovesStarted;
	WalkState.SpeedFactor = NetState.SpeedFactor;

	// Which way is up where they are drawn, by the call their own client and the server take it from (task
	// 182). Nothing else told this copy: it kept the up BeginPlay found at the system origin, where it began
	// play before any state had arrived -- 89 degrees from the ground at Borlash. So a 6 m/s run was read as
	// 0.9 m/s across the ground and 5.9 m/s straight up, the legs walked while the body slid, and the body
	// turned toward a direction measured in the wrong plane (Joe's two clients, 5 October).
	SurfaceNormal = GroundNormalAt(Navigation.SystemPosition);

	// The rest of this second's REMOTE: line.
	if (DeltaSeconds > 0.0 && RemoteFollower.bHasState)
	{
		const double Behind = (Navigation.SystemPosition.Kilometres - Target.Kilometres).Size()
			* SpaceMMO::Coordinates::CentimetresPerKilometre;
		const double DrawnSpeed = (Navigation.SystemPosition.Kilometres - DrawnBefore.Kilometres).Size()
			* SpaceMMO::Coordinates::CentimetresPerKilometre / DeltaSeconds / 100.0;
		const double SpeedError = FMath::Abs(DrawnSpeed - NetState.Velocity.Size() / 100.0);

		++RemoteStats.Frames;
		RemoteStats.BehindSum += Behind;
		RemoteStats.BehindMax = FMath::Max(RemoteStats.BehindMax, Behind);
		RemoteStats.SpeedErrorSum += SpeedError;
		RemoteStats.SpeedErrorMax = FMath::Max(RemoteStats.SpeedErrorMax, SpeedError);
		RemoteStats.FacingStepMax = FMath::Max(
			RemoteStats.FacingStepMax, FMath::RadiansToDegrees(FacingBefore.AngularDistance(WalkState.Rotation)));
	}
}

void ASpaceMMOCharacterPawn::ReportRemoteDrawing()
{
	const FRemoteDrawStats& S = RemoteStats;

	if (S.Frames > 0)
	{
		UE_LOG(LogSpaceMMO, Log,
			TEXT("REMOTE: %s drawn %s: %d update(s), gap mean %.0f ms, max %.0f ms; each moved the projection "
				"%.1f cm on average, %.1f at most; drawn %.1f cm from it on average, %.1f at most; drawn speed off "
				"the server's by %.2f m/s on average, %.2f at most; facing turned %.1f deg in one frame at most."),
			*GetName(),
			CVarRemoteSmoothing.GetValueOnGameThread() > 0 ? TEXT("smoothed") : TEXT("by the old blend"),
			S.Updates,
			S.Updates > 1 ? 1000.0 * S.GapSum / (S.Updates - 1) : 0.0,
			1000.0 * S.GapMax,
			S.Updates > 0 ? S.JumpSum / S.Updates : 0.0,
			S.JumpMax,
			S.BehindSum / S.Frames,
			S.BehindMax,
			S.SpeedErrorSum / S.Frames,
			S.SpeedErrorMax,
			S.FacingStepMax);
	}

	const double LastArrival = RemoteStats.LastArrival;

	RemoteStats = FRemoteDrawStats();
	RemoteStats.LastArrival = LastArrival;
}

void ASpaceMMOCharacterPawn::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// A character with a player gets the switch through SetBodyRace, which its controller calls every
	// frame. One with none -- spawned by -SpawnCharacter in a standalone game -- has no controller to
	// ask, so the switch reaches it here, which is what lets a body be checked headless.
	if (CVarForceBodyRace.GetValueOnGameThread() != AppliedForceBodyRace)
	{
		AppliedForceBodyRace = CVarForceBodyRace.GetValueOnGameThread();

		if (HasAuthority() && !IsPlayerControlled())
		{
			SetBodyRace(INDEX_NONE);
		}
	}

	// Input as a player's would arrive, before the step that uses it, so the server sees nothing unusual.
	if (IsLocallyControlled() && CVarAutoWalk.GetValueOnGameThread() > 0)
	{
		const double Clock = GetWorld() != nullptr ? GetWorld()->GetTimeSeconds() : 0.0;

		PendingInput.Move = FMath::Fmod(Clock, 8.0) < 7.0 ? FVector2D(1.0, 0.0) : FVector2D::ZeroVector;
		PendingInput.Turn = 0.15;
		PendingInput.bSprint = FMath::Fmod(Clock, 16.0) >= 8.0;
	}

	// The same way, and after the walk, so a roll's sideways step wins over its circle while it is held (task 195).
	if (IsLocallyControlled())
	{
		const float Interval = CVarAutoDodge.GetValueOnGameThread();

		if (Interval != AppliedAutoDodge)
		{
			AppliedAutoDodge = Interval;

			if (Interval > 0.0f)
			{
				UE_LOG(LogSpaceMMO, Log, TEXT("%s: SpaceMMO.AutoDodge on, a roll every %.1f s, left then right."),
					*GetName(), Interval);
			}
			else
			{
				UE_LOG(LogSpaceMMO, Log, TEXT("%s: SpaceMMO.AutoDodge off."), *GetName());
			}
		}

		const double Clock = GetWorld() != nullptr ? GetWorld()->GetTimeSeconds() : 0.0;

		if (AutoDodge.Apply(Clock, Interval, PendingInput))
		{
			// What the step is about to judge it by, so a press that does nothing never reads as one lost on the way
			// to the server: not dead or held, on the ground, its cost there, and the last dodge finished.
			const TCHAR* Refused = bMovementLocked ? TEXT("; locked (dead, or held), refused")
				: !bOnGround ? TEXT("; in the air, refused")
				: WalkState.Stamina < WalkConfig.DodgeStaminaCost ? TEXT("; too little stamina, refused")
				: WalkState.Dodge != EWalkDodge::None ? TEXT("; still in the last dodge, refused") : TEXT("");

			UE_LOG(LogSpaceMMO, Log, TEXT("%s: auto-dodge %d pressed, rolling %s, %.0f stamina%s."),
				*GetName(), AutoDodge.Presses, AutoDodge.Side() < 0.0 ? TEXT("left") : TEXT("right"),
				WalkState.Stamina, Refused);
		}
	}

	if (HasAuthority())
	{
		// A remote player's facing is theirs (task 165): their client turned with every frame of
		// mouse movement, and re-simulating that from whichever frame's value arrived last left the
		// server walking the character a different way. A listen server's own character has no
		// client but itself, and turns from its input as before.
		if (!IsLocallyControlled())
		{
			FCharacterWalkModel::AdoptClientFacing(WalkState, PendingInput, FacingEpoch);
		}

		SimulateStep(DeltaSeconds);
		PublishNetState();
	}
	else if (IsLocallyControlled())
	{
		SimulateStep(DeltaSeconds);
		ServerSendWalkInput(
			FCharacterWalkModel::ForServer(PendingInput, WalkState, bTookServerFacing, SeenFacingEpoch));
		ReconcileWithServer(DeltaSeconds);
	}
	else
	{
		FollowServerState(DeltaSeconds);
	}

	// A dodge begun since the last frame plays its clip, on every machine that draws: the owner's from its own
	// prediction, everyone else's from the server's state (task 195).
	if (WalkState.DodgesStarted != PlayedDodges)
	{
		PlayedDodges = WalkState.DodgesStarted;

		if (WalkState.Dodge != EWalkDodge::None && GetNetMode() != NM_DedicatedServer)
		{
			PlayDodge(WalkState.Dodge);
		}
		else if (WalkState.Dodge != EWalkDodge::None)
		{
			// The server's own record of when a dodge began, which is what decides a shot, to set against the shots
			// its log says went through somebody dodging (task 195).
			UE_LOG(LogSpaceMMO, Log, TEXT("%s: dodges (%s) on the server, untouchable for %.2f s."),
				*GetName(), WalkState.Dodge == EWalkDodge::Roll ? TEXT("roll") : TEXT("hop"),
				WalkConfig.DodgeUntouchableSeconds);
		}
	}

	FollowShove();

	if (IsLocallyControlled())
	{
		PublishRenderOrigin();

		// Drawn, never simulated. design-bible.md section 8: the camera is a client concern and must
		// never affect server-side validation, which is why this sits outside the step above.
		ApplyView(DeltaSeconds);
	}

	ApplyWorldTransform();

	// Cleared each frame because the legacy input path only calls the handlers while a key is held.
	//
	// Only where that path runs. On a dedicated server the input comes from the owning client's
	// messages, and clearing it each tick meant a character stood still on any tick no message
	// happened to land in. Held there until the next one replaces it (task 165).
	if (IsLocallyControlled())
	{
		PendingInput.Move = FVector2D::ZeroVector;
		PendingInput.Turn = 0.0;
	}

	// Drawn, not simulated: this turns the model and touches nothing the server has an opinion on.
	UpdateMeshFacing(DeltaSeconds);

	DiagnosticSeconds += DeltaSeconds;

	DrawDiagnosticSeconds += DeltaSeconds;

	if (CVarLogCharacterDraw.GetValueOnGameThread() > 0)
	{
		// Sampled every frame, reported every second.
		//
		// The first version of this only measured on the second, and a once-a-second sample cannot
		// see a transient: a character that swings wide during a turn and comes back would report
		// the same steady number as one that never moved. What is being complained about is a
		// moment, so the diagnostic has to watch every frame and keep the worst one.
		TrackHowFarOffCentre();

		TrackGroundUnderfoot();

		if (DrawDiagnosticSeconds >= 1.0)
		{
			DrawDiagnosticSeconds = 0.0;

			ReportHowItIsDrawn();

			ReportGroundUnderfoot();

			// Only another player's pawn on this client follows the server's states.
			if (!HasAuthority() && !IsLocallyControlled())
			{
				ReportRemoteDrawing();
			}

			WorstHorizontalDegrees = 0.0;
			WorstVerticalDegrees = 0.0;
			WorstDrawnFromActorCentimetres = 0.0;
		}
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("LogApproach")) && DiagnosticSeconds >= 1.0)
	{
		DiagnosticSeconds = 0.0;

		const ASpaceMMOShipPawn* Nearest = nullptr;
		double NearestKm = TNumericLimits<double>::Max();

		for (TActorIterator<ASpaceMMOShipPawn> It(GetWorld()); It; ++It)
		{
			const double Distance =
				(Navigation.SystemPosition.Kilometres - It->GetSystemPosition().Kilometres).Size();

			if (Distance < NearestKm)
			{
				NearestKm = Distance;
				Nearest = *It;
			}
		}

		UE_LOG(LogSpaceMMO, Log,
			TEXT("ONFOOT: sys %s | %s | ship %.1f m away, drawn %.1f m | speed %.1f m/s"),
			*Navigation.SystemPosition.ToString(),
			bOnGround ? TEXT("GROUNDED") : TEXT("AIRBORNE"),
			NearestKm * 1000.0,
			Nearest != nullptr
				? (Nearest->GetActorLocation() - GetActorLocation()).Size() / 100.0
				: -1.0,
			GetSpeedMetresPerSecond());
	}

	if (bShowWalkDebug && GEngine != nullptr && IsLocallyControlled())
	{
		GEngine->AddOnScreenDebugMessage(
			10, 0.0f, FColor::Green,
			FString::Printf(
				TEXT("On foot %s | %.1f m/s | %s"),
				*Navigation.SystemPosition.ToString(),
				GetSpeedMetresPerSecond(),
				bOnGround ? TEXT("GROUNDED") : TEXT("AIRBORNE")));

		GEngine->AddOnScreenDebugMessage(
			11, 0.0f, FColor::Emerald,
			FString::Printf(TEXT("Up %s"), *SurfaceNormal.ToCompactString()));
	}
}

void ASpaceMMOCharacterPawn::PublishRenderOrigin()
{
	const UWorld* World = GetWorld();

	if (!IsLocallyControlled())
	{
		return;
	}

	// Rebase from wherever the character actually is, before publishing.
	//
	// The rebase test used to live only in the locally-simulated movement path, so a position that
	// arrived any other way — a spawn, a teleport off a ship, replication from the server — left
	// the render origin wherever it had been. On disembarking, this pawn begins play at the system
	// origin, publishes that, and the whole world is then drawn relative to a point forty
	// kilometres from the player. Static meshes survive it; a kilometres-wide generated mesh does
	// not, which is what "there is no ground under me" turned out to be.
	//
	// Asking the question here means it is asked once per frame against the position that is
	// actually being rendered, whatever produced it.
	if (!Navigation.SystemPosition.IsWithinLocalSpaceOf(Navigation.RenderOrigin))
	{
		Navigation.RenderOrigin = Navigation.SystemPosition;
		++Navigation.RebaseCount;

		UE_LOG(LogSpaceMMO, Log,
			TEXT("REBASE %d: character sys %s"),
			Navigation.RebaseCount,
			*Navigation.SystemPosition.ToString());
	}

	if (USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr)
	{
		Origin->SetRenderOrigin(Navigation.RenderOrigin);
	}
}

void ASpaceMMOCharacterPawn::ApplyWorldTransform()
{
	const UWorld* World = GetWorld();

	const USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	// Against the subsystem's origin, not this pawn's own, so remote characters are drawn in the
	// frame of reference this client is actually rendering in.
	const FVector Location = Origin != nullptr
		? Origin->ToWorldLocation(Navigation.SystemPosition)
		: Navigation.RenderLocationCentimetres();

	SetActorLocationAndRotation(Location, WalkState.Rotation);
}

void ASpaceMMOCharacterPawn::SetSystemPosition(const FSystemCoordinate& NewPosition)
{
	Navigation.SystemPosition = NewPosition;
	Navigation.RenderOrigin = NewPosition;
	++Navigation.RebaseCount;

	ResolveSurface();

	WalkState.Rotation = FCharacterWalkModel::AlignToSurface(WalkState.Rotation, SurfaceNormal);

	PublishRenderOrigin();
	ApplyWorldTransform();
}

void ASpaceMMOCharacterPawn::SetMovementLocked(const bool bLocked)
{
	if (HasAuthority() && bMovementLocked != bLocked)
	{
		bMovementLocked = bLocked;
		WalkState.Velocity = FVector::ZeroVector;
		FCharacterWalkModel::EndShove(WalkState);

		UE_LOG(LogSpaceMMO, Log, TEXT("%s: movement %s."), *GetName(), bLocked ? TEXT("locked") : TEXT("free"));
	}
}

void ASpaceMMOCharacterPawn::ResumeAt(const FSystemCoordinate& Where)
{
	// Both before SetSystemPosition, which resolves the surface on the way through. It is
	// ResolveSurface that carries the first-planet placement, and arriving there still armed would
	// move the character off the position being restored in the same call that set it.
	bResumedFromRecord = true;
	bAwaitingFirstGround = false;

	// Nothing carries over from a spawn that is being undone. A restored character standing still
	// with the spawn's downward velocity would start by falling, which is the exact appearance
	// this is meant to remove.
	WalkState.Velocity = FVector::ZeroVector;

	SetSystemPosition(Where);

	// So every client jumps here rather than sliding across whatever lies between (task 200).
	++PlacementEpoch;

	// Said out loud, because a restore that silently did not happen looks exactly like a character
	// who never went anywhere -- and this is the one line that tells the two apart in a log.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Put back at %s, where the world last saw this character."),
		*Where.ToString());
}

bool ASpaceMMOCharacterPawn::StartAt(
	const ASpaceMMOPlanetActor& Planet, const FVector& Direction, const FVector* FaceTowardKilometres)
{
	const FVector Up = Direction.GetSafeNormal();

	if (Up.IsNearlyZero())
	{
		UE_LOG(LogSpaceMMO, Warning,
			TEXT("Not started on '%s': the start direction %s names no point on the planet."),
			*Planet.BodyKey, *Direction.ToString());

		return false;
	}

	// As ResumeAt, and for its reason: the first-planet placement must not fire afterwards.
	bResumedFromRecord = true;
	bAwaitingFirstGround = false;
	WalkState.Velocity = FVector::ZeroVector;

	const FPlanetConfig PlanetConfig = Planet.GetPlanetConfig();

	const FVector Ground =
		FPlanetTerrain::SurfacePosition(PlanetConfig, Planet.GetTerrainConfig(), Up).Kilometres
		+ (Up * StandingHeightKilometres);

	if (FaceTowardKilometres != nullptr)
	{
		// Up from the planet's centre rather than the slope underfoot: which way the outpost lies is
		// a question about the sphere, and SetSystemPosition then lays this facing onto the ground.
		WalkState.Rotation =
			FCharacterWalkModel::FacingToward(Up, *FaceTowardKilometres - Ground, WalkState.Rotation);

		// So the owning client takes it, and the server stops taking the client's old one.
		++FacingEpoch;
	}

	SetSystemPosition(FSystemCoordinate(Ground));

	// As ResumeAt: a jump, not a slide from wherever the pawn first spawned (task 200).
	++PlacementEpoch;

	// The one line that says a new character went home. A new character with no such line, standing
	// at the Capital, is a start that never ran -- otherwise indistinguishable from one that ran with
	// the Capital's coordinates.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Started on '%s' at %s km%s."),
		*Planet.BodyKey,
		*Navigation.SystemPosition.ToString(),
		FaceTowardKilometres != nullptr
			? *FString::Printf(TEXT(", facing %s km"), *FaceTowardKilometres->ToString())
			: TEXT(", facing wherever it was"));

	return true;
}

void ASpaceMMOCharacterPawn::RequestEmbark()
{
	ServerEmbark();
}

void ASpaceMMOCharacterPawn::ServerEmbark_Implementation()
{
	AController* OwningController = GetController();
	UWorld* World = GetWorld();

	if (OwningController == nullptr || World == nullptr)
	{
		return;
	}

	// Nearest in range, chosen here rather than named by the client. Nearest rather than first,
	// so parking two ships side by side does not board whichever happened to spawn earlier.
	ASpaceMMOShipPawn* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();

	for (TActorIterator<ASpaceMMOShipPawn> It(World); It; ++It)
	{
		ASpaceMMOShipPawn* Ship = *It;

		// Somebody else is flying it.
		if (Ship == nullptr || Ship->GetController() != nullptr)
		{
			continue;
		}

		const double Distance =
			(Navigation.SystemPosition.Kilometres - Ship->GetSystemPosition().Kilometres).Size();

		if (Distance < BestDistance
			&& FBoarding::CanEmbark(Navigation.SystemPosition, Ship->GetSystemPosition()))
		{
			Best = Ship;
			BestDistance = Distance;
		}
	}

	if (Best == nullptr)
	{
		UE_LOG(LogSpaceMMO, Log, TEXT("No ship within boarding range."));

		return;
	}

	UE_LOG(LogSpaceMMO, Log,
		TEXT("Boarded a ship from %.3f km away."), BestDistance);

	OwningController->Possess(Best);

	// Destroyed only after possession has moved on. Destroying first would leave the controller
	// briefly possessing nothing, and anything that runs in that window has no pawn to ask.
	Destroy();
}

void ASpaceMMOCharacterPawn::ToggleCameraView()
{
	bFirstPerson = !bFirstPerson;

	ApplyCameraView();
}

void ASpaceMMOCharacterPawn::ApplyCameraView()
{
	if (ThirdPersonCamera != nullptr)
	{
		ThirdPersonCamera->SetActive(!bFirstPerson);
	}

	if (FirstPersonCamera != nullptr)
	{
		FirstPersonCamera->SetActive(bFirstPerson);
	}

	// The body goes away in first person: the camera is inside the character's head, and a model
	// drawn there fills the screen with the underside of a jaw and the inside of a torso.
	//
	// Only ever this pawn's own body, and only on the machine looking through its eyes. bFirstPerson
	// is set by a key press, which only the locally controlled pawn receives, so another player's
	// character is never hidden by their choice of view.
	const bool bBodyVisible = !bFirstPerson;

	if (BodyMesh != nullptr && BodyMesh->GetSkeletalMeshAsset() != nullptr)
	{
		BodyMesh->SetVisibility(bBodyVisible);
	}
	else if (Body != nullptr)
	{
		Body->SetVisibility(bBodyVisible);
	}
}

void ASpaceMMOCharacterPawn::TrackHowFarOffCentre()
{
	const APlayerController* const Viewer = Cast<APlayerController>(GetController());

	if (Viewer == nullptr)
	{
		return;
	}

	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;

	Viewer->GetPlayerViewPoint(CameraLocation, CameraRotation);

	// <strong>The bone, not the actor.</strong> The previous version of this measured
	// GetActorLocation, which is bolted to the camera boom and therefore reads zero degrees off
	// centre forever, whatever is on screen. It duly proved the actor was centred, which was never
	// the question: what a player looks at is the skinned mesh, and a pose can walk that anywhere
	// while the actor it hangs from does not move at all.
	const FVector Drawn = BodyMesh != nullptr
		? BodyMesh->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace)
		: GetActorLocation();

	const FVector ToCharacter = Drawn - CameraLocation;

	if (ToCharacter.IsNearlyZero())
	{
		return;
	}

	// Split into the camera's own axes, because left-of-centre and low-in-frame are different
	// complaints and one unsigned angle cannot tell them apart -- which is what the first version
	// of this got wrong.
	const FMatrix CameraFrame = FRotationMatrix(CameraRotation);

	const double Forward = FVector::DotProduct(ToCharacter, CameraFrame.GetUnitAxis(EAxis::X));
	const double Right = FVector::DotProduct(ToCharacter, CameraFrame.GetUnitAxis(EAxis::Y));
	const double Up = FVector::DotProduct(ToCharacter, CameraFrame.GetUnitAxis(EAxis::Z));

	if (FMath::Abs(Forward) < UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	WorstHorizontalDegrees = FMath::Max(
		WorstHorizontalDegrees, FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(Right, Forward))));

	WorstVerticalDegrees = FMath::Max(
		WorstVerticalDegrees, FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(Up, Forward))));

	// And the same difference in plain centimetres, between where the character is and where it is
	// drawn. A sawtooth here -- climbing, then snapping back -- is a pose accumulating motion and
	// releasing it, and it is the shape the complaint describes.
	const double DrawnFromActor = (Drawn - GetActorLocation()).Size();

	WorstDrawnFromActorCentimetres = FMath::Max(WorstDrawnFromActorCentimetres, DrawnFromActor);

	LastDrawnFromActorCentimetres = DrawnFromActor;
}

void ASpaceMMOCharacterPawn::ReportHowItIsDrawn() const
{
	const FVector Actor = GetActorLocation();

	// Where the pose actually puts the body, in the mesh's own frame. This is the number that
	// separates "the mesh is drifting" from "the actor is": root motion left in a pose walks the
	// root bone away from the component while the component itself never moves, so a component
	// transform will happily report everything is fine.
	FVector RootBone = FVector::ZeroVector;
	FVector PelvisBone = FVector::ZeroVector;

	FString AnimReport = TEXT("<no anim instance>");

	if (BodyMesh != nullptr)
	{
		RootBone = BodyMesh->GetBoneLocation(TEXT("root"), EBoneSpaces::ComponentSpace);
		PelvisBone = BodyMesh->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::ComponentSpace);

		if (const UAnimInstance* const Anim = BodyMesh->GetAnimInstance())
		{
			// The mode the running instance actually has, not the one the asset was saved with.
			// Whether a dropdown took effect is exactly the sort of thing worth reading off the
			// built object rather than believing.
			AnimReport = FString::Printf(
				TEXT("%s, root motion mode %d"),
				*GetNameSafe(Anim->GetClass()),
				static_cast<int32>(Anim->RootMotionMode.GetValue()));
		}
	}

	// What is looking at it, and from where. A view target that is not this pawn would put the
	// character anywhere on screen at all, and nothing else here would look wrong.
	//
	// Named when nothing is: that is another player's copy, and with two of them on a client their
	// lines could not be told apart.
	FString ViewReport = FString::Printf(TEXT("<no view target: %s>"), *GetName());

	if (const APlayerController* const Viewer = Cast<APlayerController>(GetController()))
	{
		const AActor* const ViewTarget = Viewer->GetViewTarget();

		FVector CameraLocation = FVector::ZeroVector;
		FRotator CameraRotation = FRotator::ZeroRotator;

		Viewer->GetPlayerViewPoint(CameraLocation, CameraRotation);

		// How far off the middle of the screen the character is, as an angle. Zero is dead centre,
		// and it is the number the complaint is actually about.
		const FVector ToCharacter = Actor - CameraLocation;

		const double OffAxisDegrees = ToCharacter.IsNearlyZero()
			? 0.0
			: FMath::RadiansToDegrees(
				FMath::Acos(
					FMath::Clamp(
						FVector::DotProduct(
							ToCharacter.GetSafeNormal(), CameraRotation.Vector()),
						-1.0,
						1.0)));

		ViewReport = FString::Printf(
			TEXT("view target %s, camera %.0f cm away, feet %.1f deg off axis; "
				"worst this second: %.1f deg sideways, %.1f deg vertical; "
				"body drawn %.0f cm from the actor now, %.0f cm at worst"),
			*GetNameSafe(ViewTarget),
			ToCharacter.Size(),
			OffAxisDegrees,
			WorstHorizontalDegrees,
			WorstVerticalDegrees,
			LastDrawnFromActorCentimetres,
			WorstDrawnFromActorCentimetres);
	}

	// The four values the animation graph is actually handed, printed beside what it drew. Which
	// sample plays is entirely a function of these, so a wrong pose is either a wrong number here
	// or a wrong asset there -- and there is no way to tell which from a screenshot.
	//
	// With the up three of them are measured against. Another player's copy kept the wrong one for
	// as long as it was drawn, and every number here was arithmetic on it (task 182).
	UE_LOG(LogSpaceMMO, Log,
		TEXT("DRAW: speed %.2f m/s, direction %.1f deg (body facing %.1f, residual %.1f), "
			"vertical %.2f m/s, %s, up %s | "
			"actor %s | mesh relative %s | root bone (component) %s | pelvis %s | %s | %s"),
		GetGroundSpeedMetresPerSecond(),
		GetMoveDirectionDegrees(),
		MeshFacingDegrees,
		GetAnimationDirectionDegrees(),
		GetVerticalSpeedMetresPerSecond(),
		bOnGround ? TEXT("GROUNDED") : TEXT("AIRBORNE"),
		*SurfaceNormal.ToCompactString(),
		*Actor.ToCompactString(),
		BodyMesh != nullptr ? *BodyMesh->GetRelativeLocation().ToCompactString() : TEXT("<none>"),
		*RootBone.ToCompactString(),
		*PelvisBone.ToCompactString(),
		*AnimReport,
		*ViewReport);
}

void ASpaceMMOCharacterPawn::TrackGroundUnderfoot()
{
	UWorld* const World = GetWorld();

	const ASpaceMMOPlanetActor* const Underfoot = World != nullptr
		? ASpaceMMOPlanetActor::NearestTo(World, Navigation.SystemPosition)
		: nullptr;

	if (Underfoot == nullptr)
	{
		return;
	}

	const FPlanetConfig Planet = Underfoot->GetPlanetConfig();

	const FVector Outward = Navigation.SystemPosition.Kilometres - Planet.Centre.Kilometres;

	double DrawnRadius = 0.0;

	// No patch under the feet means the globe is drawn, or nothing is. Not sampled rather than
	// guessed at: the globe is a sampling every 331 m and the question is about standing on it.
	if (!Underfoot->DrawnGroundRadiusKilometres(Outward, DrawnRadius))
	{
		return;
	}

	// The feet are the root: the character stands at zero height above it, which the standing-gap
	// line prints once at spawn.
	const double Gap = (DrawnRadius - Outward.Size()) * 1000.0;

	LastGroundGapMetres = Gap;

	LastFeetAboveFunctionMetres = FPlanetTerrain::AltitudeAboveGroundKilometres(
		Planet, Underfoot->GetTerrainConfig(), Navigation.SystemPosition) * 1000.0;

	if (GroundGapSamples == 0 || FMath::Abs(Gap) > FMath::Abs(WorstGroundGapMetres))
	{
		WorstGroundGapMetres = Gap;
	}

	++GroundGapSamples;
}

void ASpaceMMOCharacterPawn::ReportGroundUnderfoot()
{
	// Silent with no patch under the feet rather than printing zeros: a line that reads "0.00 m"
	// when nothing was measured is the diagnostic that answers anyway.
	if (GroundGapSamples > 0)
	{
		UE_LOG(LogSpaceMMO, Log,
			TEXT("FEET: drawn ground %.2f m %s the feet now, worst %+.2f m over %d frame(s); "
				"feet %.2f m above the height function, %s."),
			FMath::Abs(LastGroundGapMetres),
			LastGroundGapMetres >= 0.0 ? TEXT("above") : TEXT("below"),
			WorstGroundGapMetres,
			GroundGapSamples,
			LastFeetAboveFunctionMetres,
			bOnGround ? TEXT("GROUNDED") : TEXT("AIRBORNE"));
	}

	WorstGroundGapMetres = 0.0;
	GroundGapSamples = 0;
}

double ASpaceMMOCharacterPawn::TurnTowards(
	const double CurrentDegrees, const double DesiredDegrees, const double MaxStepDegrees)
{
	// Normalised into -180..180 first, so the difference between them is the short way round by
	// construction rather than by luck. Turning from 170 to -170 is twenty degrees, and a version
	// of this that subtracted the raw values would spin the character the other three hundred and
	// forty every time somebody ran backwards.
	const double Delta =
		FRotator::NormalizeAxis(DesiredDegrees) - FRotator::NormalizeAxis(CurrentDegrees);

	const double Shortest = FRotator::NormalizeAxis(Delta);

	if (MaxStepDegrees <= 0.0 || FMath::Abs(Shortest) <= MaxStepDegrees)
	{
		// Close enough to land on it exactly. Stepping past and oscillating around the target is
		// the other way this goes wrong, and it reads as a body that jitters while running.
		return FRotator::NormalizeAxis(DesiredDegrees);
	}

	return FRotator::NormalizeAxis(
		FRotator::NormalizeAxis(CurrentDegrees) + (FMath::Sign(Shortest) * MaxStepDegrees));
}

void ASpaceMMOCharacterPawn::UpdateMeshFacing(const double DeltaSeconds)
{
	if (BodyMesh == nullptr)
	{
		return;
	}

	if (!bCharacterFacesTravel)
	{
		MeshFacingDegrees = 0.0;
		BodyMesh->SetRelativeRotation(CharacterMeshRotation);

		return;
	}

	const bool bTravelling = GetGroundSpeedMetresPerSecond() >= CharacterFacingSpeedThresholdMetresPerSecond;

	// A dodge (task 195): the roll faces the way it goes from its first frame, not after a swing round; the hop
	// goes backwards facing forward, and turning to face the way it goes would spin them round, so it turns nothing.
	// Nor does a shove (task 231).
	if (WalkState.Dodge == EWalkDodge::Roll && bTravelling)
	{
		MeshFacingDegrees = GetMoveDirectionDegrees();
	}
	// A rifle in the hands (task 224) faces the aim, moving or not: the pawn faces it already, so the body's own
	// yaw goes back to nothing. Twice the usual rate, because the first shot from a standing turn should not leave
	// the rifle pointing at the old heading for half a second.
	else if (bFacesAim)
	{
		MeshFacingDegrees = TurnTowards(MeshFacingDegrees, 0.0, 2.0 * CharacterTurnRateDegreesPerSecond * DeltaSeconds);
	}
	// Only while actually going somewhere. Below the threshold there is no direction of travel to
	// face, and reading one out of a velocity that is basically noise would have the body twitching
	// round while the character stands still.
	else if (WalkState.Dodge != EWalkDodge::Hop && !IsShoved() && bTravelling)
	{
		MeshFacingDegrees = TurnTowards(
			MeshFacingDegrees,
			GetMoveDirectionDegrees(),
			CharacterTurnRateDegreesPerSecond * DeltaSeconds);
	}

	// Added to the authored offset rather than replacing it: that value is how the model sits on
	// the pawn at all, and losing it would leave the character facing ninety degrees off whichever
	// way they walked.
	BodyMesh->SetRelativeRotation(
		FRotator(
			CharacterMeshRotation.Pitch,
			CharacterMeshRotation.Yaw + MeshFacingDegrees,
			CharacterMeshRotation.Roll));
}

double ASpaceMMOCharacterPawn::UniformScaleForHeight(
	const double AuthoredHeightCentimetres, const double TargetCentimetres)
{
	// Either being unusable leaves the model exactly as authored. Dividing by a zero height, or
	// scaling to a zero target, both end with a character that is not there at all -- which reads
	// as a failure to spawn rather than as a number nobody set.
	if (AuthoredHeightCentimetres <= UE_DOUBLE_SMALL_NUMBER || TargetCentimetres <= 0.0)
	{
		return 1.0;
	}

	return TargetCentimetres / AuthoredHeightCentimetres;
}

double ASpaceMMOCharacterPawn::GetBodyHeightCentimetres() const
{
	const FSpaceMMOCharacterBody* const RaceBody = FindBody(RaceBodies, BodyRace);

	return RaceBody != nullptr && RaceBody->HeightCentimetres > 0.0
		? RaceBody->HeightCentimetres
		: CharacterHeightCentimetres;
}

FVector2D ASpaceMMOCharacterPawn::ViewHeightsFor(const double BodyCentimetres, const double FramedForCentimetres)
{
	const FVector2D Framed(ThirdPersonPivotCentimetres, FirstPersonEyeCentimetres);

	if (BodyCentimetres <= 0.0 || FramedForCentimetres <= UE_DOUBLE_SMALL_NUMBER)
	{
		return Framed;
	}

	return Framed * (BodyCentimetres / FramedForCentimetres);
}

void ASpaceMMOCharacterPawn::ApplyCharacterMesh()
{
	if (BodyMesh == nullptr)
	{
		return;
	}

	// The race's body once the race is known (task 182), drawn at its own height; CharacterMesh before
	// that, or for a race config gives no body. The capsule is the same height (177), read by every sweep
	// from GetBodyHeightCentimetres, so it needs nothing here.
	const FSpaceMMOCharacterBody* const RaceBody = FindBody(RaceBodies, BodyRace);
	const FSoftObjectPath& MeshPath = RaceBody != nullptr ? RaceBody->Mesh : CharacterMesh;
	const double DrawnHeight = GetBodyHeightCentimetres();

	// Its own blueprint, for a sprint made on its own legs (191). Chosen here, where the body is, so another
	// player's copy takes it from the replicated race exactly as their own client does.
	const FSoftClassPath AnimClassPath = AnimClassFor(RaceBody, CharacterAnimClass);

	// The cameras at this body's eyes (177), before anything below can return: a body that fails to load
	// is still that race, and sees from that height.
	const FVector2D Eyes = ViewHeightsFor(DrawnHeight, CharacterHeightCentimetres);

	if (CameraBoom != nullptr)
	{
		CameraBoom->SetRelativeLocation(FVector(0.0, 0.0, Eyes.X));
	}

	if (FirstPersonCamera != nullptr)
	{
		const FVector FirstPerson = FirstPersonCamera->GetRelativeLocation();

		FirstPersonCamera->SetRelativeLocation(FVector(FirstPerson.X, FirstPerson.Y, Eyes.Y));
	}

	// Said on every path, including the one that does nothing. An unset model and code that never
	// ran produce the same evidence -- a tube -- and only one of them is somebody's mistake.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Character model configured as '%s' (%s, %s), animation as '%s'."),
		MeshPath.IsNull() ? TEXT("<unset>") : *MeshPath.ToString(),
		RaceBody != nullptr ? *FString::Printf(TEXT("race %d's body"), BodyRace)
			: BodyRace == INDEX_NONE ? TEXT("no race yet")
			: *FString::Printf(TEXT("race %d has no body configured"), BodyRace),
		IsLocallyControlled() ? TEXT("this player's") : HasAuthority() ? TEXT("the server's copy") : TEXT("another player's"),
		AnimClassPath.IsNull() ? TEXT("<unset>") : *AnimClassPath.ToString());

	if (MeshPath.IsNull())
	{
		return;
	}

	USkeletalMesh* const Mesh = Cast<USkeletalMesh>(MeshPath.TryLoad());

	// Named-but-wrong is worth saying out loud: from the outside a typo and an unset path look
	// identical, and one of them is a mistake somebody wants telling about.
	if (Mesh == nullptr)
	{
		UE_LOG(LogSpaceMMO, Warning,
			TEXT("Character model '%s' did not load; the placeholder stays."),
			*MeshPath.ToString());

		return;
	}

	// Measured off the model, not assumed. The bounds are the reference pose's, which is the only
	// thing that knows what scale somebody exported at.
	const double AuthoredHeight = Mesh->GetBounds().BoxExtent.Z * 2.0;
	const double Scale = UniformScaleForHeight(AuthoredHeight, DrawnHeight);

	BodyMesh->SetSkeletalMeshAsset(Mesh);
	BodyMesh->SetRelativeRotation(CharacterMeshRotation);
	BodyMesh->SetRelativeLocation(CharacterMeshOffset);
	BodyMesh->SetRelativeScale3D(FVector(Scale));
	BodyMesh->SetVisibility(true);

	// The tube has done its job. Hidden rather than destroyed, so a model that fails to load on a
	// later run still has something to fall back to.
	if (Body != nullptr)
	{
		Body->SetVisibility(false);
	}

	if (!AnimClassPath.IsNull())
	{
		UClass* const AnimClass = AnimClassPath.TryLoadClass<UAnimInstance>();

		if (AnimClass == nullptr)
		{
			// A model in its bind pose is a T-posed statue sliding around the planet, which is a
			// working state on the way to an animated one -- but not one to arrive at silently.
			UE_LOG(LogSpaceMMO, Warning,
				TEXT("Animation blueprint '%s' did not load; '%s' stands in its bind pose."),
				*AnimClassPath.ToString(), *Mesh->GetName());
		}
		else
		{
			BodyMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			BodyMesh->SetAnimInstanceClass(AnimClass);
		}
	}

	// A body put on a character already dead -- their race arriving after the fall -- lies down too (task 201).
	ApplyDeathPose();

	// The authored height is named as well as the applied scale, because a model that needs a large
	// multiplier is a model exported at the wrong scale, and that is worth being told rather than
	// silently corrected forever.
	UE_LOG(LogSpaceMMO, Log,
		TEXT("Character drawing as '%s': authored %.1f cm, scaled %.3f to stand %.1f cm; "
			"rotated %s, offset %s; collides as %.1f cm; sees from %.1f cm, %.1f in first person."),
		*Mesh->GetName(),
		AuthoredHeight,
		Scale,
		AuthoredHeight * Scale,
		*CharacterMeshRotation.ToCompactString(),
		*CharacterMeshOffset.ToCompactString(),
		GetBodyHeightCentimetres(),
		Eyes.X,
		Eyes.Y);
}

const FSpaceMMODeathClip* ASpaceMMOCharacterPawn::ChooseDeathClip(
	const TArray<FSpaceMMODeathClip>& Clips, const ESpaceMMOFall Fall, const uint8 Variant)
{
	TArray<const FSpaceMMODeathClip*> Falling;

	for (const FSpaceMMODeathClip& Clip : Clips)
	{
		if (Clip.Fall == Fall)
		{
			Falling.Add(&Clip);
		}
	}

	// A fall nothing is authored for -- or None, from a character found dead -- still lies down.
	if (Falling.IsEmpty())
	{
		for (const FSpaceMMODeathClip& Clip : Clips)
		{
			Falling.Add(&Clip);
		}
	}

	return Falling.IsEmpty() ? nullptr : Falling[Variant % Falling.Num()];
}

void ASpaceMMOCharacterPawn::ShowDeath(const ESpaceMMOFall Fall, const uint8 Variant, const double SecondsSince)
{
	const UWorld* World = GetWorld();

	bShowingDeath = true;
	DeathFall = Fall;
	DeathVariant = Variant;
	DeathBeganSeconds = (World != nullptr ? World->GetTimeSeconds() : 0.0) - FMath::Max(SecondsSince, 0.0);

	ApplyDeathPose();
}

void ASpaceMMOCharacterPawn::ApplyDeathPose()
{
	if (!bShowingDeath || BodyMesh == nullptr || BodyMesh->GetSkeletalMeshAsset() == nullptr)
	{
		return;
	}

	const FSpaceMMODeathClip* const Chosen = ChooseDeathClip(DeathClips, DeathFall, DeathVariant);
	UAnimSequence* const Clip = Chosen != nullptr ? Cast<UAnimSequence>(Chosen->Clip.TryLoad()) : nullptr;

	if (Clip == nullptr)
	{
		// Said, because a body that stays standing looks exactly like a death nobody told it about.
		UE_LOG(LogSpaceMMO, Warning, TEXT("%s: no death clip loads for fall %d; the body stays standing."),
			*GetName(), static_cast<int32>(DeathFall));

		return;
	}

	const UWorld* World = GetWorld();
	const double Into = FMath::Clamp(
		(World != nullptr ? World->GetTimeSeconds() : 0.0) - DeathBeganSeconds, 0.0, Clip->GetPlayLength());

	// The body leaves its blueprint for the one clip, which holds its last frame once played: lying where they
	// fell until EndDeath.
	BodyMesh->PlayAnimation(Clip, false);
	BodyMesh->SetPosition(static_cast<float>(Into), false);

	UE_LOG(LogSpaceMMO, Log, TEXT("%s: falls %s, playing %s from %.2f s of %.2f."),
		*GetName(), *StaticEnum<ESpaceMMOFall>()->GetNameStringByValue(static_cast<int64>(DeathFall)),
		*Clip->GetName(), Into, Clip->GetPlayLength());
}

void ASpaceMMOCharacterPawn::EndDeath()
{
	if (!bShowingDeath)
	{
		return;
	}

	bShowingDeath = false;

	// The blueprint again, made afresh from the class the body was given.
	if (BodyMesh != nullptr && BodyMesh->GetAnimationMode() != EAnimationMode::AnimationBlueprint)
	{
		BodyMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	}

	UE_LOG(LogSpaceMMO, Log, TEXT("%s: up again, back to its animation blueprint."), *GetName());
}

void ASpaceMMOCharacterPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (PlayerInputComponent == nullptr)
	{
		return;
	}

	PlayerInputComponent->BindAxis(
		TEXT("WalkForward"), this, &ASpaceMMOCharacterPawn::MoveForward);
	PlayerInputComponent->BindAxis(
		TEXT("WalkRight"), this, &ASpaceMMOCharacterPawn::MoveRight);
	PlayerInputComponent->BindAxis(
		TEXT("WalkTurn"), this, &ASpaceMMOCharacterPawn::TurnRight);
	PlayerInputComponent->BindAxis(
		TEXT("WalkLook"), this, &ASpaceMMOCharacterPawn::LookUp);

	PlayerInputComponent->BindAction(
		TEXT("WalkJump"), IE_Pressed, this, &ASpaceMMOCharacterPawn::StartJump);
	PlayerInputComponent->BindAction(
		TEXT("WalkJump"), IE_Released, this, &ASpaceMMOCharacterPawn::StopJump);
	PlayerInputComponent->BindAction(
		TEXT("ToggleCamera"), IE_Pressed, this, &ASpaceMMOCharacterPawn::ToggleCameraView);

	// Boarding is on the interact key, E, with gathering and crates: the nearest thing in reach is what it works, so it
	// is bound once, by the gathering component (FSpaceMMOInteract, task 231). Bound here too, one press would both
	// gather and board.

	PlayerInputComponent->BindAction(
		TEXT("WalkDodge"), IE_Pressed, this, &ASpaceMMOCharacterPawn::PressDodge);

	PlayerInputComponent->BindAction(
		TEXT("WalkSprint"), IE_Pressed, this, &ASpaceMMOCharacterPawn::StartSprint);
	PlayerInputComponent->BindAction(
		TEXT("WalkSprint"), IE_Released, this, &ASpaceMMOCharacterPawn::StopSprint);

	PlayerInputComponent->BindAxis(TEXT("ViewZoom"), this, &ASpaceMMOCharacterPawn::ZoomView);

	PlayerInputComponent->BindAction(
		TEXT("OrbitView"), IE_Pressed, this, &ASpaceMMOCharacterPawn::StartOrbit);
	PlayerInputComponent->BindAction(
		TEXT("OrbitView"), IE_Released, this, &ASpaceMMOCharacterPawn::StopOrbit);
}

void ASpaceMMOCharacterPawn::StartSprint() { PendingInput.bSprint = true; }

void ASpaceMMOCharacterPawn::PressDodge()
{
	++PendingInput.DodgePresses;
}

void ASpaceMMOCharacterPawn::PlayDodge(const EWalkDodge Dodge)
{
	UAnimInstance* const Anim = BodyMesh != nullptr ? BodyMesh->GetAnimInstance() : nullptr;

	// The dead play their fall, not a roll; and a body not on its blueprint has no slot to play it in.
	if (Anim == nullptr || bShowingDeath)
	{
		return;
	}

	const bool bRoll = Dodge == EWalkDodge::Roll;
	UAnimSequenceBase* const Clip = Cast<UAnimSequenceBase>((bRoll ? DodgeRollClip : DodgeHopClip).TryLoad());

	if (Clip == nullptr)
	{
		UE_LOG(LogSpaceMMO, Warning, TEXT("%s: no %s clip loads; the dodge moves them without one."),
			*GetName(), bRoll ? TEXT("roll") : TEXT("hop"));

		return;
	}

	// The roll from its crouch, at the rate the walk model carries them at; the hop as made. Blended in and out over
	// the running underneath, so the body goes back to it rather than restarting its blueprint.
	const float Rate = bRoll ? static_cast<float>(WalkConfig.RollPlayRate) : 1.0f;
	const float From = bRoll ? static_cast<float>(FCharacterWalkModel::RollStartFrame / FCharacterWalkModel::RollCaptureRate) : 0.0f;

	Anim->PlaySlotAnimationAsDynamicMontage(Clip, DodgeSlot, 0.08f, 0.2f, Rate, 1, -1.0f, From);

	UE_LOG(LogSpaceMMO, Log, TEXT("%s: dodges (%s), playing %s from %.2f s at %.2fx."),
		*GetName(), bRoll ? TEXT("roll") : TEXT("hop"), *Clip->GetName(), From, Rate);
}

void ASpaceMMOCharacterPawn::Shove(const FVector& Direction, const double Metres)
{
	if (!HasAuthority() || bMovementLocked)
	{
		return;
	}

	FCharacterWalkModel::BeginShove(WalkState, Direction, Metres * 100.0);
	ShovedFrom = Navigation.SystemPosition;
}

void ASpaceMMOCharacterPawn::FollowShove()
{
	const bool bNew = WalkState.ShovesStarted != FollowedShoves;

	FollowedShoves = WalkState.ShovesStarted;

	// Said on every machine, with how far it really went: what was asked for, less whatever was in the way.
	if (bFollowingShove && (bNew || !IsShoved()))
	{
		bFollowingShove = false;

		UE_LOG(LogSpaceMMO, Log, TEXT("%s: shoved %.2f m in all."), *GetName(),
			(Navigation.SystemPosition.Kilometres - ShovedFrom.Kilometres).Size() * 1000.0);
	}

	if (!bNew || !IsShoved())
	{
		return;
	}

	bFollowingShove = true;

	// The server knew when it began it, a step before this.
	if (!HasAuthority())
	{
		ShovedFrom = Navigation.SystemPosition;
	}

	// Against the way the body is drawn facing, not the way the pawn does: with the rifle stowed the two differ.
	const FVector Facing = FQuat(SurfaceNormal, FMath::DegreesToRadians(MeshFacingDegrees))
		.RotateVector(WalkState.Rotation.GetForwardVector());
	const bool bBackward = FVector::DotProduct(Facing, WalkState.ShoveDirection) <= 0.0;
	UAnimInstance* const Anim =
		BodyMesh != nullptr && GetNetMode() != NM_DedicatedServer ? BodyMesh->GetAnimInstance() : nullptr;
	UAnimSequenceBase* const Clip = Anim != nullptr && !bShowingDeath
		? Cast<UAnimSequenceBase>((bBackward ? ShovedBackClip : ShovedForwardClip).TryLoad())
		: nullptr;

	if (Clip != nullptr)
	{
		Anim->PlaySlotAnimationAsDynamicMontage(Clip, DodgeSlot, 0.06f, 0.2f);
	}

	UE_LOG(LogSpaceMMO, Log, TEXT("%s: shoved %s, %.2f m over %.2f s%s%s."), *GetName(),
		bBackward ? TEXT("backward") : TEXT("forward"), WalkState.ShoveCentimetres / 100.0, WalkConfig.ShoveSeconds,
		Clip != nullptr ? TEXT(", playing ") : TEXT(""), Clip != nullptr ? *Clip->GetName() : TEXT(""));
}
void ASpaceMMOCharacterPawn::StopSprint() { PendingInput.bSprint = false; }

void ASpaceMMOCharacterPawn::StartOrbit() { View.bOrbiting = true; }
void ASpaceMMOCharacterPawn::StopOrbit() { View.bOrbiting = false; }

void ASpaceMMOCharacterPawn::ZoomView(const float Value)
{
	if (FMath::IsNearlyZero(Value))
	{
		return;
	}

	View.Wheel(Value, ZoomNearCentimetres, ZoomFarCentimetres, ZoomStepFraction);

	// Remembered off the pawn, because this pawn does not survive being boarded: stepping into a
	// ship destroys it and stepping out spawns another. A zoom kept here would reset on every trip.
	if (const UGameInstance* const Game = GetGameInstance())
	{
		if (USpaceMMOViewSubsystem* const Remembered =
			Game->GetSubsystem<USpaceMMOViewSubsystem>())
		{
			Remembered->CharacterArmCentimetres = View.ArmTargetCentimetres;
		}
	}
}

void ASpaceMMOCharacterPawn::ApplyView(const double DeltaSeconds)
{
	View.Advance(DeltaSeconds, OrbitReturnSeconds);

	if (CameraBoom == nullptr)
	{
		return;
	}

	// Eased rather than set, so a fast scroll glides out instead of jumping. The rate is the
	// reciprocal of the time asked for, which is what FInterpTo's "speed" means.
	CameraBoom->TargetArmLength = static_cast<float>(FMath::FInterpTo(
		static_cast<double>(CameraBoom->TargetArmLength),
		View.ArmTargetCentimetres,
		DeltaSeconds,
		ZoomSmoothingSeconds > 0.0 ? 1.0 / ZoomSmoothingSeconds : 0.0));

	// The orbit rides on top of the ordinary look pitch rather than replacing it, so letting go of
	// the key returns the swing and leaves the player looking where they were looking.
	CameraBoom->SetRelativeRotation(
		FRotator(ViewPitchDegrees + View.Orbit.Pitch, View.Orbit.Yaw, 0.0));

	// SocketOffset rather than TargetOffset: this one is applied in the arm's rotated frame, so the
	// shoulder stays over the shoulder through a pitch or a swing. TargetOffset is world space and
	// would slide around the character as the view turned.
	CameraBoom->SocketOffset = FThirdPersonView::ShoulderAt(
		ShoulderOffset,
		CameraBoom->TargetArmLength,
		ShoulderReferenceArmCentimetres);
}

void ASpaceMMOCharacterPawn::MoveForward(const float Value)
{
	PendingInput.Move.X = Value;
}

void ASpaceMMOCharacterPawn::MoveRight(const float Value)
{
	PendingInput.Move.Y = Value;
}

void ASpaceMMOCharacterPawn::TurnRight(const float RawValue)
{
	// The player's sensitivity (task 110). Before the orbit branch, so the swung camera and the
	// turning body move at the same rate for the same hand movement.
	const float Value = USpaceMMOUserSettings::ScaleLook(RawValue, /* bVertical */ false);

	// While the orbit key is held the mouse swings the camera and the character stands its ground.
	// Turn is simulated by the server, so this has to stop the input reaching PendingInput rather
	// than be undone afterwards -- a turn sent and then cancelled is a turn the server performed.
	if (View.bOrbiting)
	{
		View.Swing(Value * OrbitSensitivityDegrees, 0.0, MaxLookPitchDegrees);

		PendingInput.Turn = 0.0;

		return;
	}

	PendingInput.Turn = Value;
}

void ASpaceMMOCharacterPawn::LookUp(const float RawValue)
{
	const float Value = USpaceMMOUserSettings::ScaleLook(RawValue, /* bVertical */ true);

	if (FMath::IsNearlyZero(Value))
	{
		return;
	}

	// While the orbit key is held the mouse swings the camera instead. Kept apart from the pitch
	// below so that releasing the key gives back the swing and not the look.
	if (View.bOrbiting)
	{
		View.Swing(0.0, Value * OrbitSensitivityDegrees, MaxLookPitchDegrees);

		return;
	}

	// Clamped rather than wrapped. Past vertical the view rolls over and every subsequent movement
	// reads inverted, which is indistinguishable from broken controls and has no recovery that is
	// not itself surprising.
	ViewPitchDegrees = FMath::Clamp(
		ViewPitchDegrees + (Value * LookSensitivityDegrees),
		-MaxLookPitchDegrees,
		MaxLookPitchDegrees);

	// On the boom, which already inherits the character's own orientation -- and the character's up
	// is the ground's normal, not the world's. Adding pitch to a controller rotation instead would
	// be pitching about an axis that means nothing on a sphere.
	if (CameraBoom != nullptr)
	{
		CameraBoom->SetRelativeRotation(FRotator(ViewPitchDegrees, 0.0, 0.0));
	}

	// The first-person camera is on the root rather than the boom, so it has to be tilted too or
	// looking up works in one view and silently does nothing in the other.
	if (FirstPersonCamera != nullptr)
	{
		FirstPersonCamera->SetRelativeRotation(FRotator(ViewPitchDegrees, 0.0, 0.0));
	}
}

void ASpaceMMOCharacterPawn::StartJump()
{
	PendingInput.bJump = true;
}

void ASpaceMMOCharacterPawn::StopJump()
{
	// Held rather than edge-triggered, so the jump survives until a frame actually consumes it —
	// pressing jump between two ticks would otherwise be silently dropped.
	PendingInput.bJump = false;
}
