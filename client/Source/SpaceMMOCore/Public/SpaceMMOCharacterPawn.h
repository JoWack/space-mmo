#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOFlightModel.h"
#include "SpaceMMORifle.h"
#include "SpaceMMOViewControls.h"
#include "SpaceMMOWalkModel.h"
#include "SpaceMMOCharacterPawn.generated.h"

class UCameraComponent;
class USkeletalMeshComponent;
class USpringArmComponent;
class UStaticMeshComponent;

// Declared rather than included: the ground's answer is passed through this header by reference,
// and pulling the whole terrain function in to say so would put a height field in the include graph
// of everything that knows what a character is.
struct FGroundContact;

/**
 * What the server publishes about a character on foot.
 *
 * The same shape and the same reasoning as a ship's: position travels as a system coordinate
 * rather than an Unreal transform, because every client rebases its render origin independently
 * and a world location therefore means something different on each of them.
 */
USTRUCT()
struct FCharacterNetState
{
	GENERATED_BODY()

	UPROPERTY()
	FSystemCoordinate SystemPosition;

	UPROPERTY()
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY()
	FQuat Rotation = FQuat::Identity;

	UPROPERTY()
	bool bOnGround = false;

	UPROPERTY()
	double ServerTimeSeconds = 0.0;

	/** Bumped when the server turns the character on purpose; see FWalkInput::FacingEpoch. */
	UPROPERTY()
	uint8 FacingEpoch = 0;

	/**
	 * Bumped when the server puts the character somewhere on purpose -- a respawn, a restore, a home start -- so
	 * every client jumps there rather than blending across the ground between (task 200).
	 */
	UPROPERTY()
	uint8 PlacementEpoch = 0;

	/** The stamina pool and the dodge, as the server stepped them (task 195): the owner's bar, everyone's clips. */
	UPROPERTY()
	float Stamina = 100.0f;

	UPROPERTY()
	float StaminaMax = 100.0f;

	UPROPERTY()
	EWalkDodge Dodge = EWalkDodge::None;

	UPROPERTY()
	float DodgeSeconds = 0.0f;

	UPROPERTY()
	uint8 DodgesStarted = 0;

	/** A shove, as the server stepped it (task 231): the owner steps it from here, and everyone plays the stagger. */
	UPROPERTY()
	FVector ShoveDirection = FVector::ZeroVector;

	UPROPERTY()
	float ShoveCentimetres = 0.0f;

	UPROPERTY()
	float ShoveSeconds = 0.0f;

	UPROPERTY()
	uint8 ShovesStarted = 0;

	/** What is left of their top speed (task 231): the owner steps by the server's, or it would run ahead and be pulled back. */
	UPROPERTY()
	float SpeedFactor = 1.0f;
};

/** Which way a body goes down (task 201): away from the shot that killed it. */
UENUM()
enum class ESpaceMMOFall : uint8
{
	/** Not known: a character found dead at sign-in. Any clip will do; they are already lying down. */
	None = 0,
	Backward = 1,
	Forward = 2,
	ToLeft = 3,
	ToRight = 4,
};

/** A death clip as config names it, and which way the body goes in it (task 201). */
USTRUCT()
struct FSpaceMMODeathClip
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config)
	ESpaceMMOFall Fall = ESpaceMMOFall::Backward;

	UPROPERTY(EditAnywhere, Config)
	FSoftObjectPath Clip;
};

/**
 * One race's body, as config names it (task 182).
 *
 * The race is EBackendRace's value as a number -- Humanoid 0, Martian 1, SpaceElf 2, SpaceOrc 3 --
 * because the enum lives in SpaceMMOBackend, which depends on this module rather than the other way
 * round. A test there checks every race the server sends has a body here.
 */
USTRUCT()
struct FSpaceMMOCharacterBody
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config)
	int32 Race = 0;

	UPROPERTY(EditAnywhere, Config)
	FSoftObjectPath Mesh;

	/**
	 * How tall it is, in centimetres: its own height. It sizes the drawing (182), and since 177 the
	 * capsule the server sweeps and the cameras' height too, so a race is as tall to a lintel as it
	 * looks and sees from its own eyes (Joe, 5 October).
	 */
	UPROPERTY(EditAnywhere, Config)
	double HeightCentimetres = 180.0;

	/**
	 * The animation blueprint this body plays (task 191), or unset for CharacterAnimClass. Each race's is
	 * ABP_Human or a child of it whose only change is the clip its sprint sample plays, for one authored on
	 * this body: a planted foot slides at the speed the body moves only on the legs the clip was made for.
	 */
	UPROPERTY(EditAnywhere, Config)
	FSoftClassPath AnimClass;

	/**
	 * Where the rifle on the back is moved from SpaceMMO::Rifle::OnBack(), in spine_05's space, centimetres (task 225).
	 * One placement was worked out on the mannequin, and every body is drawn at scale 1 at its own height, so it sat 14.7
	 * cm inside the orc's back and 2.1 inside the elf's. Each is the least move straight out of the back that leaves the
	 * rifle 0.5 cm clear of the skin, found by SpaceMMO.Rifle.FitsEveryBody's measurement, which checks it stays so.
	 */
	UPROPERTY(EditAnywhere, Config)
	FVector RifleOnBackOffset = FVector::ZeroVector;

	/**
	 * Where the left hand's bone goes with the rifle up, and how it is turned, both in hand_r's space (task 225). The
	 * clip leaves each body's left hand at its own angle to the right -- the human's 17 degrees steeper than the
	 * Martian's, the orc's 40 degrees round -- so one target put the human's palm 3 cm under the fore-grip and the
	 * orc's fingers 6 cm off it. Each is the wrist and turn that put that body's palm and every finger on the rifle
	 * without sinking in, solved against its skin and checked by SpaceMMO.Rifle.FitsEveryBody.
	 */
	UPROPERTY(EditAnywhere, Config)
	FVector RifleLeftHandAt = SpaceMMO::Rifle::LeftHandInHand();

	UPROPERTY(EditAnywhere, Config)
	FRotator RifleLeftHandTurn = SpaceMMO::Rifle::LeftHandTurn();

	/**
	 * How much faster the shared rifle walk and jog carry this body than the Humanoid man's (task 224 piece 1b): the same
	 * joint turns on longer legs reach further. The mean over all sixteen clips, measured off each body's pose, and held
	 * to it by SpaceMMO.Strafe.Clips. The strafe's speed is divided by it (SpaceMMO::Rifle::StrafeInputSpeed).
	 */
	UPROPERTY(EditAnywhere, Config)
	double RifleStrideScale = 1.0;
};

/**
 * How a client draws another player from the states the server sends (task 182). Pure, for the tests.
 *
 * It draws the newest state carried forward along its velocity -- exactly there, so a player running a
 * straight line is drawn where the server last knew them to be heading -- plus an offset that takes up
 * the jump each new state makes against the last one's projection, eased out over a fraction of a second.
 *
 * The first way blended the drawing toward that projection at 5 a second, which trails a moving target
 * by its speed over 5: 1.2 m behind a runner and 2.2 m behind a sprinter. Joe saw it with two clients
 * as a player drawn somewhere they were not, and stuttering (5 October).
 */
struct SPACEMMOCORE_API FRemoteFollower
{
	/** The newest state's position, velocity and when this client received it. */
	FSystemCoordinate Position;
	FVector VelocityCentimetres = FVector::ZeroVector;
	double ReceivedAt = 0.0;

	/** What is left of the last update's jump, still being eased out. */
	FVector OffsetKilometres = FVector::ZeroVector;

	bool bHasState = false;

	/** Where the newest state puts the player at Now. */
	FSystemCoordinate Projected(double Now) const;

	/**
	 * A new state, received at Now. The drawing stays exactly where it was this instant, and the
	 * difference starts to ease out; a jump past SnapKilometres -- a teleport, a respawn -- is taken at once.
	 */
	void Receive(const FSystemCoordinate& NewPosition, const FVector& NewVelocityCentimetres, double Now,
		double SnapKilometres);

	/** Where to draw at Now, DeltaSeconds after the previous frame. */
	FSystemCoordinate Draw(double Now, double DeltaSeconds, double EasePerSecond);
};

/**
 * A person on foot, standing on a planet.
 *
 * Holds its position as an {@link FSystemCoordinate} exactly as a ship does, and derives its
 * Unreal transform from it against the shared render origin — so a character can walk around a
 * body a hundred million kilometres from the system origin without single-precision rendering
 * falling apart (ADR-0001).
 *
 * <strong>Its up axis is the ground's normal, not the world's.</strong> Everything that follows
 * from that — turning, movement, the camera — comes out of {@link FCharacterWalkModel}, which
 * knows nothing about actors and is tested by walking a full arc around a planet with no world
 * loaded at all.
 */
UCLASS(Config = Game)
class SPACEMMOCORE_API ASpaceMMOCharacterPawn : public APawn
{
	GENERATED_BODY()

public:
	ASpaceMMOCharacterPawn();

	virtual void Tick(float DeltaSeconds) override;

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	FSystemCoordinate GetSystemPosition() const { return Navigation.SystemPosition; }

	/**
	 * Stops everything a player presses from moving them, or lets it again (task 194): while dead, until they
	 * come back. Server only; replicated, so the owning client's prediction stops too rather than walking off and
	 * being pulled back.
	 */
	void SetMovementLocked(bool bLocked);

	bool IsMovementLocked() const { return bMovementLocked; }

	/** How wide the body is, for anything that has to hit it rather than walk into it (task 194). */
	double GetCollisionRadiusCentimetres() const { return CollisionRadiusCentimetres; }

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Character")
	void SetSystemPosition(const FSystemCoordinate& NewPosition);

	/**
	 * Puts a returning character back where the world last saw them (task 147).
	 *
	 * <strong>Not the same call as SetSystemPosition</strong>, because this has to stop the
	 * first-planet placement as well as move the pawn. That placement exists so a character spawned
	 * before the world had a planet in it meets the ground instead of falling fifty metres to it
	 * (task 146) — and left armed, it would fire a moment later and move a restored character to
	 * whatever the height field says is under them, which is not the same thing as where they were.
	 */
	void ResumeAt(const FSystemCoordinate& Where);

	/**
	 * Stands a new character on a planet, at a direction from its centre, facing a point (task 145).
	 *
	 * <strong>Placed by the height function</strong>, the same one ground contact uses, against the
	 * terrain the planet is wearing now -- so the caller must wait until planets have their real shape,
	 * or the character is stood on ground that then moves (129). Stops the first-planet placement the
	 * way ResumeAt does, so it cannot fire afterwards and move them.
	 *
	 * Faces FaceTowardKilometres, a system position, when given: server-side, by bumping the facing
	 * epoch so the owning client takes the new facing rather than sending back its old one.
	 *
	 * @return False, having moved nothing, when the direction names no point on the sphere.
	 */
	bool StartAt(
		const class ASpaceMMOPlanetActor& Planet, const FVector& Direction, const FVector* FaceTowardKilometres);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	bool IsOnGround() const { return bOnGround; }

	/**
	 * A shot ends the sprint (task 230): sprinting carries the rifle lowered, and firing brings it up. The sprint key
	 * held down does not start it again; pressing it does, as after stamina runs out.
	 */
	void EndSprintForShot() { PendingInput.bSprint = false; }

	/** Which way is up where the character is standing. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	FVector GetSurfaceNormal() const { return SurfaceNormal; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	double GetSpeedMetresPerSecond() const { return WalkState.Velocity.Size() / 100.0; }

	/**
	 * Speed across the ground, in metres per second, ignoring any rise or fall.
	 *
	 * <strong>This is what an animation blend space should be driven by</strong>, not the total
	 * speed above: a character falling off a cliff is moving quickly and walking nowhere, and
	 * blending a run on total speed would have them sprinting in mid-air.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	double GetGroundSpeedMetresPerSecond() const
	{
		return FCharacterWalkModel::GroundSpeed(WalkState, SurfaceNormal) / 100.0;
	}

	/** Metres per second along the surface normal: positive rising, negative falling. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	double GetVerticalSpeedMetresPerSecond() const
	{
		return FCharacterWalkModel::VerticalSpeed(WalkState, SurfaceNormal) / 100.0;
	}

	/**
	 * Which way the character is travelling relative to the way it faces, in degrees.
	 *
	 * Zero ahead, +90 right, -90 left, ±180 back — the convention a directional blend space wants,
	 * so strafing plays a sidestep rather than a forward run performed sideways.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	double GetMoveDirectionDegrees() const
	{
		return FCharacterWalkModel::MoveDirectionDegrees(WalkState, SurfaceNormal);
	}

	/**
	 * The character's body, for an animation blueprint to be set on.
	 *
	 * <strong>Everything animation needs is already published above</strong> — ground speed,
	 * direction, vertical speed, whether the feet are down — and all four are readable on a remote
	 * player's pawn as well, because FollowServerState fills the same walk state from what the
	 * server replicated, and works out the up three of them are measured against from where it draws
	 * them. So an animation blueprint drives everybody's character from one set of values, and none
	 * of it feeds back: animation is drawn, never simulated. The server owns where a person is, and a
	 * pose must never be able to argue with it.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	USkeletalMeshComponent* GetBodyMesh() const { return BodyMesh; }

	/**
	 * While set, the body turns to face where the character is looking rather than where it is going: a rifle in
	 * the hands is pointed at what it shoots (task 224). The pawn itself already faces the aim, since the mouse
	 * turns it, so this brings the body's own yaw back to the pawn's. Presentation only, like all of the facing.
	 */
	void SetFacesAim(const bool bInFacesAim) { bFacesAim = bInFacesAim; }

	bool FacesAim() const { return bFacesAim; }

	/** Where the view is tilted, up positive. Local to the controlling machine: on anyone else's copy, zero. */
	double GetViewPitchDegrees() const { return ViewPitchDegrees; }

	/**
	 * Which race's body to draw (task 182): EBackendRace's value.
	 *
	 * Called on the owning client, because only it knows: the character list, with each character's
	 * race, comes from the backend to that client, and the dedicated server knows a connection's
	 * character by ID alone. The server keeps the value and replicates it, so every client draws
	 * everybody's race. It takes the client's word, which is fine while a race is only how a body
	 * looks; anything a race decides in play must ask the backend instead.
	 *
	 * Repeating the same race does nothing, so a caller can say it every frame.
	 */
	void SetBodyRace(int32 Race);

	/** The race being drawn, or INDEX_NONE before anyone has said, which draws CharacterMesh. */
	int32 GetBodyRace() const { return BodyRace; }

	/** The body config gives a race, or null, which draws CharacterMesh. Pure, for the tests. */
	static const FSpaceMMOCharacterBody* FindBody(const TArray<FSpaceMMOCharacterBody>& Bodies, int32 Race);

	/**
	 * The animation blueprint a body plays (task 191): its own, or Default -- CharacterAnimClass -- for no
	 * body or a body that names none. Pure, for the tests, which resolve every race through it.
	 */
	static FSoftClassPath AnimClassFor(const FSpaceMMOCharacterBody* Body, const FSoftClassPath& Default);

	/** CharacterAnimClass, the blueprint before a race is known, for the tests to resolve through AnimClassFor. */
	const FSoftClassPath& GetDefaultAnimClass() const { return CharacterAnimClass; }

	/** How this character moves, for the clip importer to place the sprint at the speed it runs (191). */
	const FWalkConfig& GetWalkConfig() const { return WalkConfig; }

	/** The bodies config names, for the tests to measure. */
	const TArray<FSpaceMMOCharacterBody>& GetRaceBodies() const { return RaceBodies; }

	/**
	 * Plays the death, or shows it already played (task 201): a clip of the body falling Fall's way, Variant
	 * choosing among several, SecondsSince into it -- so a client arriving after the fall sees the body lying, not
	 * falling again. Held on its last frame until EndDeath. Drawing only: nothing the server simulates moves.
	 */
	void ShowDeath(ESpaceMMOFall Fall, uint8 Variant, double SecondsSince);

	/** Back to the body's animation blueprint: they came back (task 201). */
	void EndDeath();

	/** Whether the body is showing a death. */
	bool IsShowingDeath() const { return bShowingDeath; }

	/** Which clip a fall plays: one of those falling that way, chosen by Variant; any, if none does. Pure. */
	static const FSpaceMMODeathClip* ChooseDeathClip(
		const TArray<FSpaceMMODeathClip>& Clips, ESpaceMMOFall Fall, uint8 Variant);

	/** The death clips config names, for the tests to check every fall has one. */
	const TArray<FSpaceMMODeathClip>& GetDeathClips() const { return DeathClips; }

	/** What is left in the stamina pool, and its size (task 195): the owner's prediction, the server's elsewhere. */
	double GetStamina() const { return FMath::Min(WalkState.Stamina, WalkConfig.StaminaMax); }
	double GetStaminaMax() const { return WalkConfig.StaminaMax; }

	/**
	 * The pool this character's stamina level gives them (task 101), from the API. Server only: it travels to every
	 * client in the net state, and the owner predicts with the size the server sends. A size below one is ignored,
	 * which is what an API that did not say sends.
	 */
	void SetStaminaMax(const double Max)
	{
		if (HasAuthority() && Max >= 1.0)
		{
			WalkConfig.StaminaMax = Max;
		}
	}

	/** Every point of stamina spent since this pawn began stepping (task 101): what the server reports for XP. */
	double GetStaminaSpent() const { return WalkState.StaminaSpent; }

	/** How many dodges were refused for want of stamina, so the bar can flash once for each. */
	uint8 GetDodgesRefused() const { return WalkState.DodgesRefused; }

	/** How many dodges this body has begun, as this machine stepped it: a change is a new dodge (task 232 ends a charge on one). */
	uint8 GetDodgesStarted() const { return WalkState.DodgesStarted; }

#if WITH_DEV_AUTOMATION_TESTS
	/** For the tests: counts a dodge begun, as the walk model does when one starts, without stepping it. */
	void CountDodgeForTest() { ++WalkState.DodgesStarted; }
#endif

	/** Whether nothing can hit this character: the start of a dodge (ADR-0017). */
	bool IsUntouchable() const { return FCharacterWalkModel::IsUntouchable(WalkState, WalkConfig); }

	/**
	 * Server: throws them back along the ground (task 231), as Vent's blast does. Nothing while their feet are locked:
	 * dead, or held.
	 */
	void Shove(const FVector& Direction, double Metres);

	/** Whether a shove is carrying them now, as this machine has it; and how many have. */
	bool IsShoved() const { return FCharacterWalkModel::IsShoved(WalkState); }
	uint8 GetShovesStarted() const { return WalkState.ShovesStarted; }

	/** Server: what the effects on them leave of their top speed (task 231), one for all of it. */
	void SetSpeedFactor(const double Factor)
	{
		if (HasAuthority())
		{
			WalkState.SpeedFactor = Factor;
		}
	}

	/** And what that is, as this machine has it. */
	double GetSpeedFactor() const { return WalkState.SpeedFactor; }

	/** The stagger clips config names: thrown backward, hit from in front, and thrown forward. */
	const FSoftObjectPath& GetShovedBackClip() const { return ShovedBackClip; }
	const FSoftObjectPath& GetShovedForwardClip() const { return ShovedForwardClip; }

#if WITH_DEV_AUTOMATION_TESTS
	void PressDodgeForTest() { PressDodge(); }

	/** For the tests: one step as the server or the owner makes it, and what the server would send after it. */
	void StepForTest(const double DeltaSeconds)
	{
		SimulateStep(DeltaSeconds);
		PublishNetState();
	}

	const FCharacterNetState& GetNetStateForTest() const { return NetState; }

	/** And what the owner does with a state the server sent. */
	void TakeNetStateForTest(const FCharacterNetState& State, const double DeltaSeconds)
	{
		NetState = State;
		ReconcileWithServer(DeltaSeconds);
	}
#endif

	/** The two dodge clips config names, for the tests to check they load. */
	const FSoftObjectPath& GetDodgeRollClip() const { return DodgeRollClip; }
	const FSoftObjectPath& GetDodgeHopClip() const { return DodgeHopClip; }

	/** The slot every race's blueprint plays the dodges from (task 195). */
	static const FName DodgeSlot;

#if !UE_BUILD_SHIPPING
	/** SpaceMMOLookPanels Combat: the stamina bar part-spent, held there every tick. */
	void HoldStaminaForLook(const double Stamina)
	{
		WalkState.Stamina = Stamina;
		WalkState.SinceSpentSeconds = 0.0;
	}
#endif

	/**
	 * Uniform scale that stands a model of a given height at a target height.
	 *
	 * Pure and static so the arithmetic can be checked without a mesh, a world or an editor — the
	 * same treatment, and the same reasoning, as FDepositPlacement::UniformScale.
	 *
	 * Returns 1 when either height is unusable, which leaves the model exactly as authored rather
	 * than collapsing it to a point.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	static double UniformScaleForHeight(double AuthoredHeightCentimetres, double TargetCentimetres);

	/**
	 * How tall this character is, in centimetres: its race's body, or CharacterHeightCentimetres before a
	 * race is known or for one with no body (177). The capsule every sweep uses is this tall, on the server
	 * as on the client, since both hold the replicated race.
	 */
	double GetBodyHeightCentimetres() const;

	/**
	 * Where the third-person camera's pivot (X) and the first-person eyes (Y) sit for a body, in centimetres
	 * above the feet: the 160 and 165 framed for the human, scaled by the body's height over the one they
	 * were framed for. An unusable height leaves them as framed. Pure, for the tests.
	 */
	static FVector2D ViewHeightsFor(double BodyCentimetres, double FramedForCentimetres);

	/**
	 * Turns one angle toward another by at most a given step, the short way round.
	 *
	 * <strong>The short way is the whole point.</strong> Turning from 170 degrees to -170 is a
	 * twenty degree step, not a three hundred and forty degree spin, and the naive version of this
	 * makes a character pirouette every time they run backwards past the wrap. This project has
	 * already lost an evening to the same discontinuity in a blend space.
	 *
	 * Pure and static so the wrap can be tested without a mesh, a world or an editor.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	static double TurnTowards(double CurrentDegrees, double DesiredDegrees, double MaxStepDegrees);

	/**
	 * Which way the character is travelling relative to the way its <em>body</em> is drawn facing.
	 *
	 * Zero once the body has finished turning to face travel, which is what makes a forward run the
	 * only clip a facing-travel character needs. While the turn is still catching up it is the
	 * residual, so a blend space with real strafe animations in it would fill the gap correctly.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Character")
	double GetAnimationDirectionDegrees() const
	{
		return FRotator::NormalizeAxis(GetMoveDirectionDegrees() - MeshFacingDegrees);
	}

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Character")
	void ToggleCameraView();

	/**
	 * Asks to climb into the nearest ship.
	 *
	 * A request. The server picks the ship and checks the range, because a client that nominates
	 * a ship on the other side of the planet is nominating, not deciding.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Character")
	void RequestEmbark();

	/**
	 * Where the character will be when it begins play.
	 *
	 * Must be called on a deferred spawn, before FinishSpawning. Setting the position afterwards
	 * is too late: BeginPlay has already resolved the ground and aligned the character to it, so
	 * the log reports the default position and the first frame is spent somewhere else entirely.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Character")
	void SetStartingSystemPosition(const FVector& Kilometres)
	{
		StartingSystemPositionKilometres = Kilometres;
	}

protected:
	virtual void BeginPlay() override;

	/** Pilot intent, sent to the server every frame the character is locally controlled. */
	UFUNCTION(Server, Unreliable, WithValidation)
	void ServerSendWalkInput(FWalkInput Input);

	/** Reliable, unlike input: a dropped boarding request is not fixed by the next frame. */
	UFUNCTION(Server, Reliable)
	void ServerEmbark();

	/** The owning client's word for its character's race; see SetBodyRace. */
	UFUNCTION(Server, Reliable)
	void ServerSetBodyRace(int32 Race);

	UFUNCTION()
	void OnRep_BodyRace();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Character")
	FWalkConfig WalkConfig;

	/** How this client resolves disagreement with the server. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Character")
	FShipReconciliation Reconciliation;

	/**
	 * How far the character's lowest point is from its origin, in kilometres.
	 *
	 * <strong>Zero, because this pawn's origin is its feet.</strong> The body mesh is offset upward
	 * from the root and both cameras sit at eye height above it -- 160 and 165 cm -- so everything
	 * here is built around an origin on the ground.
	 *
	 * It was ninety centimetres, documented as the distance from the character's centre to its feet,
	 * which is the other convention entirely. Ground contact duly held the origin ninety centimetres
	 * up and the whole character floated by exactly that: measured at 90.0 cm above the ground with
	 * a standing height of 90.0 cm, which is the pair of numbers that named it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Character")
	double StandingHeightKilometres = 0.0;

	/** So the standing-gap measurement is reported once rather than sixty times a second. */
	bool bReportedStandingGap = false;

	UPROPERTY(EditAnywhere, Category = "SpaceMMO|Character")
	FVector StartingSystemPositionKilometres = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "SpaceMMO|Character")
	bool bShowWalkDebug = true;

private:
	/** Puts the configured model and animation blueprint on the pawn, or says why it did not. */
	void ApplyCharacterMesh();

	/** Swings the drawn body round toward the direction of travel. Presentation only. */
	void UpdateMeshFacing(double DeltaSeconds);

	/** Prints actor, mesh, pose and camera positions. Behind SpaceMMO.LogCharacterDraw. */
	void ReportHowItIsDrawn() const;

	/** Samples how far off centre the character is drawn, every frame, keeping the worst. */
	void TrackHowFarOffCentre();

	/**
	 * Samples where the drawn ground is relative to the feet, every frame, keeping the worst.
	 *
	 * Task 164: the character stood on the height function while the player saw the patch's
	 * triangles, and the two were a metre apart in Joe's screenshot. That was found by rebuilding
	 * the patch from the log in a test, because nothing in the game measured it. This does.
	 */
	void TrackGroundUnderfoot();

	/** Prints the drawn ground against the feet since the last report. Behind LogCharacterDraw. */
	void ReportGroundUnderfoot();

	/**
	 * Applies which camera is live and what the body does about it.
	 *
	 * One function rather than two, because the two decisions are the same decision: in first
	 * person the character is inside their own head, and a model drawn there fills the screen with
	 * the underside of a jaw.
	 */
	void ApplyCameraView();

	void SimulateStep(double DeltaSeconds);
	void PublishNetState();
	void ReconcileWithServer(double DeltaSeconds);
	void FollowServerState(double DeltaSeconds);

public:
	/**
	 * Where this client draws a character it moves itself, given where the server says it is: blended toward it,
	 * or taken at once when the server put it there on purpose (task 200). Pure, for the tests.
	 *
	 * The blend is for disagreement -- a prediction a little off. A respawn is not disagreement, and blending
	 * one slid the character across the planet to the station for a second (Joe, 18 October): the snap threshold
	 * is a kilometre, inherited from ships, and a station is usually nearer than that.
	 */
	static FSystemCoordinate FollowOwnPosition(
		const FSystemCoordinate& Predicted, const FSystemCoordinate& Server, const FShipReconciliation& Rules,
		double DeltaSeconds, bool bPlacedOnPurpose);

	/** How many times the server has put this character somewhere on purpose (task 200). */
	uint8 GetPlacementEpoch() const { return PlacementEpoch; }

private:

	void PublishRenderOrigin();
	void ApplyWorldTransform();

	/** Gravity from every planet, and the ground beneath, resolved together. */
	void ResolveSurface();

	/**
	 * Which way is up at Where: the ground's normal on the body underfoot, by the call ResolveSurface
	 * takes it from. For another player's copy, which draws and never resolves the ground (task 182).
	 */
	FVector GroundNormalAt(const FSystemCoordinate& Where) const;

	/**
	 * Puts the character on whichever is higher, the ground or a floor, and only then moves them.
	 *
	 * <strong>The height field is not the only floor (ADR-0013), and the two are one question.</strong>
	 * Terrain is a pure function of direction and knows nothing about a building standing on it, so
	 * a character walking into a station falls through the slab to the ground the planet says is
	 * there. This probes downward for geometry and arbitrates.
	 *
	 * <strong>Nothing is applied until both answers are in, and that is the fix rather than a
	 * tidiness.</strong> Resolving the ground first and correcting afterwards worked as long as the
	 * ground disagreed by a lot: a character on the gallery, four and a half metres up, is far
	 * enough away that FPlanetTerrain lets go of them. A character on a metre-high counter is not.
	 * Ground contact holds on out to ten times its tolerance once it has somebody -- two metres,
	 * sized for a ship crossing twelve metres of ground per frame -- so it claimed a character
	 * standing on the counter and teleported them down to the terrain, which is to say into the
	 * middle of the counter. The probe then began inside the geometry, reported the way out rather
	 * than what was underfoot, and declined to answer. Waist deep, on the floor, in a box.
	 *
	 * A query, like every other use of collision here -- the pawn owns no physics body, so a render
	 * origin rebase has no solver state to disturb (ADR-0001).
	 *
	 * @param bWasStanding Whether the character was on the ground when this step began. Widens the
	 *                     band, so walking down a step does not go airborne at every one.
	 * @param Ground       What the height field decided, computed but deliberately not yet applied.
	 */
	void ResolveFooting(bool bWasStanding, const FGroundContact& Ground);

	/** Applies what the height field decided, which every path that declines geometry must do. */
	void StandOnGround(const FGroundContact& Ground);

	/**
	 * Lifts a character found standing inside a floor onto its top (task 175).
	 *
	 * Called when the floor probe begins inside something, which used to be answered by standing on
	 * the height field -- inside whatever the probe began in. FCharacterWalkModel::ClimbsOutOnto
	 * decides whether this is a floor to climb out of; this asks the world where its top is, by
	 * bringing the same capsule down onto it from a metre above.
	 *
	 * @param Inside The probe's hit, which began inside something and knows the shortest way out.
	 * @return Whether the character was lifted, and now stands on that floor.
	 */
	bool ClimbOutOfFloor(const FHitResult& Inside, const FVector& Up, double HalfHeight);

	/**
	 * Says why a character found inside something was or was not lifted out, at most every two seconds.
	 * It happens every frame for as long as somebody is stuck, and a stuck character with nothing in
	 * the log is the playtest that finds it.
	 */
	void ReportEmbedding(const FHitResult& Inside, const TCHAR* Outcome);

	double NextEmbeddingReportSeconds = 0.0;

	/**
	 * Whether this character is still waiting to meet the ground for the first time.
	 *
	 * <strong>A connection gets its pawn before the world has a planet in it</strong> — 323 ms
	 * apart, measured, and recorded in SpaceMMOGameMode. So the spawn cannot place anybody on the
	 * surface: there is nothing to ask where the surface is. It puts them above where the ground
	 * will be and lets contact catch them, which is robust to the planet arriving late and to it
	 * arriving wearing terrain the spawn had never heard of (task 129).
	 *
	 * Robust, and it reads as being dropped into the world from fifty metres up. So the first time a
	 * planet does appear, the character is placed on it rather than dropped onto it — the same
	 * contact function either way, applied at once instead of after a fall.
	 */
	bool bAwaitingFirstGround = false;

	/**
	 * Whether this character was put back somewhere recorded rather than spawned.
	 *
	 * Sticky, and it has to be: the first-planet placement re-arms itself every frame there is no
	 * planet to stand on, so clearing the flag once would only postpone it until the planet
	 * arrived (which is later than a restore, every time).
	 */
	bool bResumedFromRecord = false;

	/** What the character is currently standing on, if it is geometry. Diagnostic only. */
	TWeakObjectPtr<const AActor> StoodOn;

	/** How far above the feet the floor probe starts, in centimetres. */
	static constexpr double FloorProbeLiftCentimetres = 10.0;

	/** And how far below them it reaches. */
	static constexpr double FloorProbeReachCentimetres = 60.0;

	/**
	 * Pushes the character out of anything solid it has walked into.
	 *
	 * <strong>A query, never a simulation (ADR-0013).</strong> The pawn owns no physics body: it
	 * sweeps a capsule from where it was to where the walk model wants it, and resolves any hit
	 * itself. Chaos is used to answer "is something in the way" and for nothing else, so there is
	 * no accumulated physics state for the render origin to disturb when the world rebases.
	 *
	 * The ground is not among the things it can hit. Terrain has no collision geometry at all and
	 * is resolved by FPlanetTerrain as a function of position, which is the half of ADR-0013 that
	 * did not change.
	 */
	void ResolveBlocking(const FSystemCoordinate& From);

	/**
	 * Says what the character is pressed against, and how far that surface let it travel.
	 *
	 * <strong>What is measured is the harm, not the contact.</strong> A character leaning on a hull
	 * and a character who cannot walk produce exactly the same per-frame line -- an actor name, a
	 * normal, a depth of zero -- and the first is correct behaviour while the second is a bug.
	 * Finding out which one was happening took piping 1794 of those lines into a script.
	 *
	 * What separates them is how far the contact let the character get against how far it was trying
	 * to go, so both are accumulated across the contact and reported at its edges: one line when it
	 * begins, one when it ends. Asking against getting is what makes standing still beside a ship
	 * read differently from pressing into one, which a distance on its own cannot do.
	 *
	 * @param WantedCentimetres How far this step tried to move, before anything was in the way.
	 */
	void ReportBlocking(const AActor* Touched, const FVector& Normal, double WantedCentimetres);

	/** What the character is currently pressed against, if anything. Diagnostic only. */
	TWeakObjectPtr<const AActor> BlockedBy;

	/** When the current contact began, in world seconds. */
	double BlockedSinceSeconds = 0.0;

	/** Where the character was when the current contact began. */
	FSystemCoordinate BlockedFrom;

	/** How far the character has asked to move since the current contact began, in centimetres. */
	double BlockedWantedCentimetres = 0.0;

	/** How wide and tall the character is to a sweep, in centimetres. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double CollisionRadiusCentimetres = 34.0;


	/**
	 * How far back the camera sits, how it zooms, and how it swings.
	 *
	 * Shared with the ship, because a character and a hull are the same problem from the camera's
	 * side: the only thing that differs is what the mouse would otherwise have been doing.
	 */
	FThirdPersonView View;

	/** Closest and furthest the camera may sit, in centimetres. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double ZoomNearCentimetres = 150.0;

	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double ZoomFarCentimetres = 900.0;

	/** How much of the current distance one wheel notch is worth. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double ZoomStepFraction = 0.15;

	/** How long the camera takes to catch up with a zoom, so a fast scroll glides. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double ZoomSmoothingSeconds = 0.15;

	/** How long the view takes to swing back behind the pawn once the orbit key is released. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double OrbitReturnSeconds = 0.4;

	/** Degrees of swing per unit of mouse movement while the orbit key is held. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double OrbitSensitivityDegrees = 2.0;

	/**
	 * How far the camera sits beside the character, so the crosshair has the middle of the screen.
	 *
	 * Y is right and Z is up in the arm's own frame, so the shoulder stays over the shoulder as the
	 * view pitches and swings. Right rather than left because that is the convention nearly
	 * everywhere, and because aiming will be right-handed when M6 arrives.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	FVector ShoulderOffset = FVector(0.0, 55.0, 20.0);

	/** The camera distance ShoulderOffset was framed at. The offset scales with the zoom from here. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|View")
	double ShoulderReferenceArmCentimetres = 400.0;

	/** Takes a wheel notch. Positive zooms in. */
	void ZoomView(float Value);

public:
	/** Whether the camera is being swung, which is when a crosshair stops meaning anything. */
	bool IsOrbiting() const { return View.bOrbiting; }

protected:

	/** Starts and stops the orbit, which is what makes the mouse swing the view instead of the pawn. */
	void StartOrbit();
	void StopOrbit();

	/** Eases the boom toward where the zoom and the orbit want it. */
	void ApplyView(double DeltaSeconds);

	/** Holds the sprint key down. Travels to the server in FWalkInput, like the jump does. */
	void StartSprint();
	void StopSprint();

	/** Left Ctrl: one dodge (task 195). */
	void PressDodge();

	/** Plays a dodge's clip on the body, over its locomotion, from ABP_Human's slot. */
	void PlayDodge(EWalkDodge Dodge);

	/** The last dodge a clip was played for, by WalkState.DodgesStarted, so each plays once. */
	uint8 PlayedDodges = 0;

	/** Plays the stagger for the shove under way, and says where it began and how far it went (task 231). */
	void FollowShove();

	/** The last shove followed, where the one under way began, and whether one is. */
	uint8 FollowedShoves = 0;
	FSystemCoordinate ShovedFrom;
	bool bFollowingShove = false;

	void MoveForward(float Value);
	void MoveRight(float Value);
	void TurnRight(float Value);

	/**
	 * Tilts the view up and down.
	 *
	 * <strong>The camera, not the character.</strong> Turning is part of the walk model because it
	 * changes which way the body faces and the server simulates that; pitch changes nothing about
	 * where somebody stands or walks, so putting it in FWalkInput would replicate a number the
	 * simulation has no use for and add a field to a struct with headless tests over it.
	 *
	 * Clamped short of vertical, because a view that passes straight up flips the horizon over and
	 * there is no way back from it that is not a second bug.
	 */
	void LookUp(float Value);

	/** Degrees per unit of mouse movement. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double LookSensitivityDegrees = 1.5;

	/** How far the view may tilt from level, short of straight up or straight down. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double MaxLookPitchDegrees = 85.0;

	/** Where the view is tilted to. Local to whoever is looking; nothing else depends on it. */
	double ViewPitchDegrees = 0.0;
	void StartJump();
	void StopJump();

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<USceneComponent> CharacterRoot;

	/**
	 * The placeholder tube, kept and shown only when no character mesh is configured or it fails
	 * to load.
	 *
	 * The same reasoning the deposit settings give for falling back to an engine cylinder: a
	 * character that failed to render would still walk, still gather and still be invisible, which
	 * reads as the player not existing and is far worse than an ugly stand-in.
	 */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<USkeletalMeshComponent> BodyMesh;

	/**
	 * The character model, e.g. <c>/Game/Characters/Human/HumanCharacterRigged</c>.
	 *
	 * <strong>Config, so a model can be swapped without a rebuild.</strong> The same reason the
	 * terrain material is config: deciding how something looks means trying a value, looking at it,
	 * and trying another, and a compile in the middle of that loop is how people stop iterating.
	 *
	 * Set it in DefaultGame.ini under [/Script/SpaceMMOCore.SpaceMMOCharacterPawn]. Unset leaves
	 * the placeholder tube, which is a working state and says so in the log.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftObjectPath CharacterMesh;

	/** The animation blueprint to run on it. Unset leaves the model in its bind pose. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftClassPath CharacterAnimClass;

	/**
	 * A body per race (task 182), drawn in place of CharacterMesh once the character's race is known.
	 * Every one is on SK_Mannequin, so CharacterAnimClass would play on all of them; each names its own
	 * child of it instead, for its own sprint (191). A race with no body here draws CharacterMesh, and
	 * says so.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	TArray<FSpaceMMOCharacterBody> RaceBodies;

	/**
	 * The death clips (task 201): Epic's mannequin deaths, copied onto the skeleton every race's body is on, so one
	 * set plays on all of them. Several may fall the same way; a death chooses among them.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	TArray<FSpaceMMODeathClip> DeathClips;

	/**
	 * The dodges (task 195): the library's motion-captured roll, played from its crouch at WalkConfig.RollPlayRate,
	 * and the hop back made on the Humanoid man. Both play on every race, from ABP_Human's slot.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftObjectPath DodgeRollClip;

	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftObjectPath DodgeHopClip;

	/** The staggers of somebody shoved (task 231): Epic's mannequin hit reactions, played from the same slot. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftObjectPath ShovedBackClip;

	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FSoftObjectPath ShovedForwardClip;

	/** The death being shown, so a body applied after it -- a race arriving late -- shows it too. */
	bool bShowingDeath = false;
	ESpaceMMOFall DeathFall = ESpaceMMOFall::None;
	uint8 DeathVariant = 0;

	/** When the fall began, on this world's clock. */
	double DeathBeganSeconds = 0.0;

	/** Puts the death being shown on the body as it is now. */
	void ApplyDeathPose();

	/** The race being drawn; INDEX_NONE until the owning client says (SetBodyRace). */
	UPROPERTY(ReplicatedUsing = OnRep_BodyRace)
	int32 BodyRace = INDEX_NONE;

	/** See SetMovementLocked. */
	UPROPERTY(Replicated)
	bool bMovementLocked = false;

	/** The last race this client asked the server for, so a caller every frame sends it once. */
	int32 BodyRaceRequested = INDEX_NONE;

	/** SpaceMMO.ForceBodyRace as last seen, so a character with no player takes a change the frame it happens. */
	int32 AppliedForceBodyRace = INDEX_NONE;

	/** SpaceMMO.AutoDodge's rolls, and its value as last seen, so turning it on or off is logged once (task 195). */
	FAutoDodge AutoDodge;
	float AppliedAutoDodge = 0.0f;

	/** How this client draws the pawn when it is another player's (SpaceMMO.RemoteSmoothing 1). */
	FRemoteFollower RemoteFollower;

	/**
	 * What drawing another player looked like over the last second, for the REMOTE: log line: how often
	 * states arrived, how far each moved the projection, how far the drawing was from it, how evenly it
	 * moved against the speed the server sent, and the biggest turn in one frame.
	 */
	struct FRemoteDrawStats
	{
		int32 Frames = 0;
		int32 Updates = 0;
		double GapSum = 0.0;
		double GapMax = 0.0;
		double LastArrival = -1.0;
		double JumpSum = 0.0;
		double JumpMax = 0.0;
		double BehindSum = 0.0;
		double BehindMax = 0.0;
		double SpeedErrorSum = 0.0;
		double SpeedErrorMax = 0.0;
		double FacingStepMax = 0.0;
	};

	FRemoteDrawStats RemoteStats;

	/** Logs and clears RemoteStats. */
	void ReportRemoteDrawing();

	/**
	 * How the model sits on the pawn, which no two exporters agree about.
	 *
	 * Config rather than compiled for exactly the reason above: whether a mesh faces +X or +Y, and
	 * whether its origin is at its feet or its hips, is discovered by looking at it. Unreal's own
	 * mannequin wants -90 degrees of yaw; a mesh exported facing forward wants none.
	 *
	 * The offset is measured from the pawn's origin, which <em>is</em> the character's feet — see
	 * StandingHeightKilometres, which is zero for that reason.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FRotator CharacterMeshRotation = FRotator(0.0, -90.0, 0.0);

	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	FVector CharacterMeshOffset = FVector::ZeroVector;

	/**
	 * How tall the character stands, in centimetres. Zero leaves the model at its authored size.
	 *
	 * <strong>Fitted rather than trusted, for the same reason deposits are.</strong>
	 * FDepositPlacement already argues this at length: exporters disagree about scale, and a model
	 * of any dimensions should arrive at a sensible size with its shape intact. The first character
	 * model imported at 98 cm — a person normalised to roughly one unit, and one unit arriving as a
	 * metre — which read as a child standing next to a boulder and looked like the boulder was
	 * wrong.
	 *
	 * 180 cm because that is what everything else on this pawn was built around: the placeholder
	 * tube stood 180, the third-person boom sits at 160 and the first-person camera at 165, both
	 * eye height on a person that tall.
	 *
	 * Scaling here rather than in the asset is the cheap fix, not the correct one. Anything later
	 * attached to a socket — a mining laser in a hand — inherits this multiplier and has to
	 * remember it. Re-exporting the model at human scale and setting this to zero is the version
	 * with one authority instead of two.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double CharacterHeightCentimetres = 180.0;

	/**
	 * Whether the drawn body turns to face the way the character is travelling.
	 *
	 * <strong>The mesh only. Nothing the server simulates moves.</strong> The pawn still faces
	 * wherever the mouse points and still strafes; this changes what that looks like, from
	 * side-stepping to running. Chosen because the animation library's lateral clips are angled
	 * runs rather than strafes, and a character who faces where they are going needs none of them —
	 * a forward run covers every direction.
	 *
	 * Keeping it out of the walk model is deliberate: that model is pure, tested, and evaluated by
	 * the dedicated server as well as here, and how a body is drawn is not something the server
	 * should ever have an opinion about.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	bool bCharacterFacesTravel = true;

	/** How fast the body swings round to face travel, in degrees per second. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double CharacterTurnRateDegreesPerSecond = 720.0;

	/** See SetFacesAim. */
	bool bFacesAim = false;

	/** Below this, there is no travel to face and the body holds the way it was last going. */
	UPROPERTY(EditAnywhere, Config, Category = "SpaceMMO|Character")
	double CharacterFacingSpeedThresholdMetresPerSecond = 0.2;


	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<UCameraComponent> ThirdPersonCamera;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Character")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	UPROPERTY(Replicated)
	FCharacterNetState NetState;

	/** Reused from flight: system position, render origin and rebase count are not ship-specific. */
	FShipNavigation Navigation;

	FWalkState WalkState;

	FWalkInput PendingInput;

	/** Whether this client has taken the server's facing yet; until then it sends none of its own. */
	bool bTookServerFacing = false;

	/** The server's: how many times it has turned this character on purpose (task 145). */
	uint8 FacingEpoch = 0;

	/** The client's: the latest of those it has taken. */
	uint8 SeenFacingEpoch = 0;

	/** The server's: how many times it has put this character somewhere on purpose (task 200). */
	uint8 PlacementEpoch = 0;

	/** The client's: the latest of those it has jumped to. */
	uint8 SeenPlacementEpoch = 0;

	FVector SurfaceNormal = FVector::UpVector;

	FVector Gravity = FVector::ZeroVector;

	bool bOnGround = false;

	bool bFirstPerson = false;

	double LastAppliedServerTime = -1.0;

	double LastNetStateReceivedAt = 0.0;

	/** Diagnostic only: seconds since the last on-foot line. */
	double DiagnosticSeconds = 0.0;

	/** The same, for the draw report, so the two rate limits do not steal each other's ticks. */
	double DrawDiagnosticSeconds = 0.0;

	/** Yaw the body is drawn at, relative to the pawn's own facing. Presentation only. */
	double MeshFacingDegrees = 0.0;

	/** Worst offsets seen since the last draw report, in the camera's own axes. */
	double WorstHorizontalDegrees = 0.0;

	double WorstVerticalDegrees = 0.0;

	/** How far the drawn body is from the actor it hangs on, worst and latest, in centimetres. */
	double WorstDrawnFromActorCentimetres = 0.0;

	double LastDrawnFromActorCentimetres = 0.0;

	/**
	 * Drawn ground minus feet since the last report, in metres: positive is ground drawn above the
	 * feet, which is a character sunk into it. The worst by magnitude, and how many frames had any.
	 */
	double WorstGroundGapMetres = 0.0;

	double LastGroundGapMetres = 0.0;

	/** The feet against the height function itself, which contact keeps within its tolerance. */
	double LastFeetAboveFunctionMetres = 0.0;

	int32 GroundGapSamples = 0;
};
