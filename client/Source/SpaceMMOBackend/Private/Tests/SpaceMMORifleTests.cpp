#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "Algo/Unique.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "StaticMeshResources.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORifle.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 224: the Laser Rifle on the back, in the hands on a shot, back again 20 s after the last.
 *
 * The rules are pure and checked as such. The rest is measured off the body as it is drawn: each race's blueprint
 * run frame by frame with the rifle in it, the rifle's own sockets read where they end up. A graph wired to nothing,
 * a clip on the wrong skeleton, a transform with its axes swapped, all leave every constant as written and a rifle
 * pointing at the floor, and only this sees it.
 */
namespace SpaceMMORifleTests
{
	constexpr float TickSeconds = 1.0f / 60.0f;

	/** The weapons the server can hand a character: the seeded items with a "weapon" block, keyed as the API sends them. */
	TArray<FString> SeededWeaponKeys(FString& OutWhere)
	{
		OutWhere = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("data"), TEXT("items"), TEXT("core.json")));

		TArray<FString> Keys;
		FString Text;
		TSharedPtr<FJsonObject> Root;

		if (!FFileHelper::LoadFileToString(Text, *OutWhere)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return Keys;
		}

		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;

		if (Root->TryGetArrayField(TEXT("items"), Items))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Items)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;

				if (Item->TryGetObject(Object) && (*Object)->HasField(TEXT("weapon")))
				{
					Keys.Add((*Object)->GetStringField(TEXT("key")));
				}
			}
		}

		return Keys;
	}

	/** A game world for one test, torn down however the test leaves: the sprint tests' arrangement. */
	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMORifleTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FScopedWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};

	/** Where the rifle is, as drawn: its muzzle and grip in the world, and what it hangs from. */
	struct FLook
	{
		FName HangsFrom;
		FVector Barrel = FVector::ZeroVector;
		FVector Grip = FVector::ZeroVector;
		FVector Muzzle = FVector::ZeroVector;
		FVector Chest = FVector::ZeroVector;
		FVector Forward = FVector::ZeroVector;
		FVector Up = FVector::ZeroVector;
		float Raise = 0.0f;
		bool bRecoilSlotLive = false;

		/** The left hand's bone in the right hand's space, as the IK left it; what it was asked for is LeftHandInHand. */
		FVector LeftInRight = FVector::ZeroVector;

		/** How far the left hand's bone is from the rifle's LeftHand socket, in centimetres. */
		double LeftToSocket = 0.0;

		/** Diagnostics: the right hand in the body's own space, and the barrel there; the body's turn from the pawn. */
		FRotator HandInBody;
		FVector BarrelInBody = FVector::ZeroVector;
		FRotator BodyFromPawn;
		double ArmLength = 0.0;
		double ShoulderToTarget = 0.0;

		double PitchDegrees() const
		{
			return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Barrel, Up), -1.0, 1.0)));
		}
	};

	struct FBody
	{
		ASpaceMMOCharacterPawn* Pawn = nullptr;
		USpaceMMOHeldWeapon* Rifle = nullptr;

		/** One frame, as a client draws one: the pawn, the rifle's own tick, then the blueprint. */
		void Frame(UWorld& World)
		{
			const float Seconds = TickSeconds;

			World.TimeSeconds += Seconds;
			World.RealTimeSeconds += Seconds;
			Pawn->Tick(Seconds);
			Rifle->TickComponent(Seconds, LEVELTICK_All, nullptr);

			USkeletalMeshComponent* const Mesh = Pawn->GetBodyMesh();
			Mesh->TickAnimation(Seconds, false);
			Mesh->RefreshBoneTransforms();
			Rifle->UpdateComponentToWorld();
		}

		/** Time passing with nothing drawn: the clocks the rifle reads move on, nothing is simulated. */
		static void Skip(UWorld& World, const float Seconds)
		{
			World.TimeSeconds += Seconds;
			World.RealTimeSeconds += Seconds;
		}

		/** Where this body's left hand is sent, in the right hand's space: its own (task 225). */
		FVector LeftTarget() const
		{
			const FSpaceMMOCharacterBody* const Race = ASpaceMMOCharacterPawn::FindBody(Pawn->GetRaceBodies(), Pawn->GetBodyRace());

			return Race != nullptr ? Race->RifleLeftHandAt : SpaceMMO::Rifle::LeftHandInHand();
		}

		FLook Look() const
		{
			FLook Out;
			USkeletalMeshComponent* const Mesh = Pawn->GetBodyMesh();

			Out.HangsFrom = Rifle->GetAttachSocketName();
			Out.Grip = Rifle->GetComponentLocation();
			Out.Muzzle = Rifle->GetSocketLocation(SpaceMMO::Rifle::MuzzleSocket);
			// The model's own +X, which its barrel runs along. Not grip to muzzle: the grip hangs under the barrel and
			// the muzzle is 14.6 cm above it, which reads as 13 degrees up on a rifle held level.
			Out.Barrel = Rifle->GetForwardVector();
			Out.Chest = Mesh->GetSocketLocation(SpaceMMO::Rifle::BackBone);
			Out.Forward = Pawn->GetActorForwardVector();
			Out.Up = Pawn->GetSurfaceNormal().GetSafeNormal();
			Out.Raise = Rifle->GetRaise();

			const UAnimInstance* const Anim = Mesh->GetAnimInstance();
			// The slot node's own weight, which only a slot of that name in the graph, evaluated, reports. IsSlotActive
			// asks only whether a montage names the slot, and is true with no slot in the graph at all.
			Out.bRecoilSlotLive = Anim != nullptr && Anim->GetSlotNodeGlobalWeight(USpaceMMOBodyAnimInstance::RifleSlot) > 0.0f;

			const FTransform Right = Mesh->GetBoneTransform(Mesh->GetBoneIndex(SpaceMMO::Rifle::HandBone), FTransform::Identity);
			const FTransform Left = Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("hand_l")), FTransform::Identity);
			Out.LeftInRight = Left.GetRelativeTransform(Right).GetLocation();
			Out.HandInBody = Right.Rotator();
			Out.BarrelInBody = Mesh->GetComponentTransform().InverseTransformVectorNoScale(Out.Barrel);
			Out.BodyFromPawn = (Pawn->GetActorQuat().Inverse() * Mesh->GetComponentQuat()).Rotator();

			const FVector Shoulder = Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("upperarm_l")), FTransform::Identity).GetLocation();
			const FVector Elbow = Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("lowerarm_l")), FTransform::Identity).GetLocation();
			Out.ArmLength = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Left.GetLocation());
			Out.ShoulderToTarget = FVector::Dist(Shoulder, Right.TransformPosition(LeftTarget()));
			Out.LeftToSocket = FVector::Dist(Mesh->GetSocketLocation(TEXT("hand_l")),
				Rifle->GetSocketLocation(SpaceMMO::Rifle::LeftHandSocket)) / Mesh->GetComponentScale().X;

			return Out;
		}
	};

	FBody Spawn(UWorld& World, const ASpaceMMOPlanetActor& Planet, const int32 Race, const FString& WeaponKey)
	{
		FBody Out;

		Out.Pawn = World.SpawnActorDeferred<ASpaceMMOCharacterPawn>(ASpaceMMOCharacterPawn::StaticClass(), FTransform::Identity,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

		if (Out.Pawn == nullptr)
		{
			return Out;
		}

		Out.Pawn->FinishSpawning(FTransform::Identity);

		// The server makes it and replicates it; here it is made by hand, carrying what the API calls weapon 1.
		USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Out.Pawn, TEXT("Combat"));
		Combat->RegisterComponent();
		FindFProperty<FStrProperty>(USpaceMMOCombatComponent::StaticClass(), TEXT("HeldWeaponKey"))
			->SetPropertyValue_InContainer(Combat, WeaponKey);

		// Begun by hand: a world with no game mode begins play for nobody.
		Out.Pawn->DispatchBeginPlay();
		Out.Pawn->SetBodyRace(Race);
		Out.Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(
			Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), FVector(0.3, 1.0, 0.2).GetSafeNormal()));

		Out.Rifle = Out.Pawn->FindComponentByClass<USpaceMMOHeldWeapon>();

		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleRulesTest,
	"SpaceMMO.Rifle.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleRulesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMO::Rifle;

	TestFalse(TEXT("Never fired is on the back"), IsDrawn(-1.0));
	TestTrue(TEXT("Up the moment it fires"), IsDrawn(0.0));
	TestTrue(TEXT("Still up at 19.9 s"), IsDrawn(19.9));
	TestFalse(TEXT("On the back at 20 s, Joe's 'about 20 seconds'"), IsDrawn(20.0));

	TestEqual(TEXT("At the aiming idle's own angle the aim offset adds nothing"), AimOffsetInput(AimRestDegrees), 0.0, 1e-9);
	TestEqual(TEXT("Level is a touch up from it"), AimOffsetInput(0.0), 5.0 / 77.5 * AimUpInput, 1e-9);
	TestEqual(TEXT("The up pose's angle is the up pose"), AimOffsetInput(AimRestDegrees + AimUpDegrees), AimUpInput, 1e-9);
	TestEqual(TEXT("The down pose's angle is the down pose"), AimOffsetInput(AimRestDegrees - AimDownDegrees), AimDownInput, 1e-9);
	TestEqual(TEXT("Straight up is held at the up pose"), AimOffsetInput(90.0), AimUpInput, 1e-9);
	TestEqual(TEXT("Straight down is held at the down pose"), AimOffsetInput(-90.0), AimDownInput, 1e-9);

	const FVector Up(0.2, -0.3, 0.9);
	const FVector Side = FVector::CrossProduct(Up, FVector(1.0, 0.0, 0.0)).GetSafeNormal();

	TestEqual(TEXT("Across the ground is level"), PitchDegrees(Side, Up), 0.0, 1e-6);
	TestEqual(TEXT("Along the up is 90"), PitchDegrees(Up * 3.0, Up), 90.0, 1e-4);
	TestEqual(TEXT("Halfway is 45"), PitchDegrees(Side * Up.Size() + Up, Up), 45.0, 1e-6);
	TestEqual(TEXT("Nothing is level"), PitchDegrees(FVector::ZeroVector, Up), 0.0, 1e-9);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleEveryWeaponHasAModelTest,
	"SpaceMMO.Rifle.EveryWeaponHasAModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleEveryWeaponHasAModelTest::RunTest(const FString& Parameters)
{
	FString Where;
	const TArray<FString> Keys = SpaceMMORifleTests::SeededWeaponKeys(Where);

	if (!TestTrue(*FString::Printf(TEXT("%s names weapons"), *Where), Keys.Num() > 0))
	{
		return false;
	}

	for (const FString& Key : Keys)
	{
		const FString Path = SpaceMMO::Rifle::MeshFor(Key);
		const UStaticMesh* const Mesh = Path.IsEmpty() ? nullptr : LoadObject<UStaticMesh>(nullptr, *Path);

		if (!TestNotNull(*FString::Printf(TEXT("Weapon %s has a model (%s)"), *Key, *Path), Mesh))
		{
			continue;
		}

		const UStaticMeshSocket* const Muzzle = Mesh->FindSocket(SpaceMMO::Rifle::MuzzleSocket);
		const UStaticMeshSocket* const Left = Mesh->FindSocket(SpaceMMO::Rifle::LeftHandSocket);

		if (TestNotNull(*FString::Printf(TEXT("%s has a Muzzle socket"), *Key), Muzzle)
			&& TestNotNull(*FString::Printf(TEXT("%s has a LeftHand socket"), *Key), Left))
		{
			// The grip is the origin and the barrel runs along +X: InHand and OnBack were worked out on that.
			AddInfo(FString::Printf(TEXT("%s: muzzle at %s, left hand at %s, %d triangles."), *Key,
				*Muzzle->RelativeLocation.ToCompactString(), *Left->RelativeLocation.ToCompactString(),
				Mesh->GetNumTriangles(0)));
			TestTrue(*FString::Printf(TEXT("%s's muzzle is well ahead of its grip"), *Key), Muzzle->RelativeLocation.X > 40.0);
			// What hangs from a socket takes its scale: a muzzle flash 6 cm across was drawn 7.5 m across by one.
			for (const UStaticMeshSocket* const Socket : {Muzzle, Left})
			{
				TestTrue(*FString::Printf(TEXT("%s's %s socket carries no scale (%s)"), *Key, *Socket->SocketName.ToString(),
					*Socket->RelativeScale.ToCompactString()), Socket->RelativeScale.Equals(FVector::OneVector, 0.001));
			}
			TestTrue(*FString::Printf(TEXT("%s's fore-grip is between grip and muzzle"), *Key),
				Left->RelativeLocation.X > 10.0 && Left->RelativeLocation.X < Muzzle->RelativeLocation.X);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleHeldOnEveryBodyTest,
	"SpaceMMO.Rifle.HeldOnEveryBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleHeldOnEveryBodyTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORifleTests;

	FString Where;
	const TArray<FString> Keys = SeededWeaponKeys(Where);
	const TArray<FSpaceMMOCharacterBody>& Bodies = GetDefault<ASpaceMMOCharacterPawn>()->GetRaceBodies();

	if (!TestTrue(TEXT("There is a weapon and a body to hold it"), Keys.Contains(TEXT("laser_rifle")) && Bodies.Num() > 0))
	{
		return false;
	}

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* Planet = nullptr;

	for (TActorIterator<ASpaceMMOPlanetActor> It(Scoped.World); It; ++It)
	{
		Planet = *It;
	}

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	for (const FSpaceMMOCharacterBody& Race : Bodies)
	{
		FBody Body = Spawn(*Scoped.World, *Planet, Race.Race, TEXT("laser_rifle"));
		const FString Who = FString::Printf(TEXT("Race %d"), Race.Race);

		if (!TestNotNull(*(Who + TEXT(" carries a held weapon")), Body.Rifle))
		{
			continue;
		}

		TestTrue(*(Who + TEXT(" plays a blueprint the rifle can drive")),
			Cast<USpaceMMOBodyAnimInstance>(Body.Pawn->GetBodyMesh()->GetAnimInstance()) != nullptr);

		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		// On the back: hanging from the spine, behind the chest, muzzle up over a shoulder.
		const FLook Back = Body.Look();

		AddInfo(FString::Printf(TEXT("%s, holstered: from %s, grip %.1f cm ahead of the chest and muzzle %.1f, barrel %.0f degrees up."),
			*Who, *Back.HangsFrom.ToString(), FVector::DotProduct(Back.Grip - Back.Chest, Back.Forward),
			FVector::DotProduct(Back.Muzzle - Back.Chest, Back.Forward), Back.PitchDegrees()));
		TestEqual(*(Who + TEXT("'s rifle starts on the back")), Back.HangsFrom, SpaceMMO::Rifle::BackBone);
		TestTrue(*(Who + TEXT("'s holstered rifle is behind the chest")), FVector::DotProduct(Back.Grip - Back.Chest, Back.Forward) < -5.0
			&& FVector::DotProduct(Back.Muzzle - Back.Chest, Back.Forward) < -5.0);
		TestTrue(*(Who + TEXT("'s holstered rifle points up")), Back.PitchDegrees() > 30.0);
		TestTrue(*(Who + TEXT("'s muzzle is up by the shoulders")), FVector::DotProduct(Back.Muzzle - Back.Chest, Back.Up) > 10.0);

		// A shot: in the hands at once, and up into the aim within the raise.
		Body.Rifle->Fired();
		Body.Frame(*Scoped.World);

		const FLook Shot = Body.Look();

		TestEqual(*(Who + TEXT("'s rifle comes to the hand on the shot")), Shot.HangsFrom, SpaceMMO::Rifle::HandBone);
		// That bolt leaves from the body, the rifle still swinging up (BoltStartKilometres), so nothing flashes at a
		// muzzle a foot from where it starts.
		TestFalse(*(Who + TEXT("'s shot from the back does not flash")), Body.Rifle->IsMuzzleFlashing());
		TestTrue(*(Who + TEXT("'s recoil plays in the Rifle slot")), Shot.bRecoilSlotLive);

		for (int32 Frame = 0; Frame < 45; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		const FLook Aimed = Body.Look();
		const double Along = FVector::DotProduct(Aimed.Barrel, Aimed.Forward);

		AddInfo(FString::Printf(TEXT("%s, drawn: barrel %.3f along the facing, %.1f degrees up; muzzle %.1f cm ahead of the chest. "
				"Left hand in the right's space %s, asked for %s; %.1f cm from the fore-grip socket."),
			*Who, Along, Aimed.PitchDegrees(), FVector::DotProduct(Aimed.Muzzle - Aimed.Chest, Aimed.Forward),
			*Aimed.LeftInRight.ToCompactString(), *Body.LeftTarget().ToCompactString(), Aimed.LeftToSocket));
		AddInfo(FString::Printf(TEXT("%s, drawn, in the body's space: right hand %s (Epic's aiming idle: R=16.17 P=-11.89 Y=-81.78), "
				"barrel %s; the body is turned %s from the pawn. Left arm %.1f cm long as drawn, its shoulder %.1f cm from the target."),
			*Who, *Aimed.HandInBody.ToCompactString(), *Aimed.BarrelInBody.ToCompactString(), *Aimed.BodyFromPawn.ToCompactString(),
			Aimed.ArmLength, Aimed.ShoulderToTarget));

		TestEqual(*(Who + TEXT(" is all the way up")), Aimed.Raise, 1.0f);
		TestTrue(*(Who + TEXT("'s rifle points where the character faces")), Along > 0.95);
		TestTrue(*(Who + TEXT("'s rifle is held level")), FMath::Abs(Aimed.PitchDegrees()) < 10.0);
		TestTrue(*(Who + TEXT("'s muzzle is well out in front")), FVector::DotProduct(Aimed.Muzzle - Aimed.Chest, Aimed.Forward) > 40.0);
		// Two centimetres: the human body's arm is 51 cm against the others' 67 and more, and even stretched 8% its
		// hand stops 1.6 cm short, at the very start of the fore-grip. Measured on 14 December; more stretch distorts
		// the arm, and further back is the receiver. A hand that misses by more is off the rifle.
		TestTrue(*FString::Printf(TEXT("%s's left hand reaches the IK's target (%.1f cm off)"), *Who,
				FVector::Dist(Aimed.LeftInRight, Body.LeftTarget())),
			FVector::Dist(Aimed.LeftInRight, Body.LeftTarget()) < 2.0);

		// Whether the left hand is on the fore-grip is FitsEveryBody's, against the skin (task 225): the wrist's distance
		// from the socket, checked here before, depends on the size of the hand, and the orc's is 16.5 cm across.

		// A shot from the rifle already up (piece 3): its flash and light at once, the flash gone in 0.06 s and the light
		// in 0.1, and the shroud's heat building on the first shot's.
		const double HeatBefore = Body.Rifle->GetHeat();

		Body.Rifle->Fired();
		Body.Frame(*Scoped.World);

		AddInfo(FString::Printf(TEXT("%s, second shot: flash %s, light %.2f cd, heat %.3f from %.3f."), *Who,
			Body.Rifle->IsMuzzleFlashing() ? TEXT("showing") : TEXT("not showing"), Body.Rifle->GetMuzzleLightCandela(),
			Body.Rifle->GetHeat(), HeatBefore));
		TestTrue(*(Who + TEXT("'s shot from a raised rifle flashes")), Body.Rifle->IsMuzzleFlashing());

		// Its size and place as drawn: the core is 6 cm in the rifle's units, shrinking to 40% over its life, at the
		// muzzle. Read from its world scale on the engine's 100 cm sphere: the bounds of a sphere turned to a random roll
		// are up to 1.4 times wider, which made the check pass or fail by the roll.
		if (Body.Rifle->GetMuzzleFlashParts().Num() > 0)
		{
			const UStaticMeshComponent* const FlashCore = Body.Rifle->GetMuzzleFlashParts()[0];
			const double Across = FlashCore->GetComponentScale().GetMax() * 100.0 / Body.Rifle->GetComponentScale().X;
			const double FromMuzzle = FVector::Dist(FlashCore->Bounds.Origin, Body.Rifle->GetSocketLocation(SpaceMMO::Rifle::MuzzleSocket));

			AddInfo(FString::Printf(TEXT("%s, muzzle flash core: %.1f cm across in the rifle's units, %.1f cm from the muzzle; "
					"its world scale %s, the rifle's %s."), *Who, Across, FromMuzzle,
				*FlashCore->GetComponentScale().ToCompactString(), *Body.Rifle->GetComponentScale().ToCompactString()));
			TestTrue(*FString::Printf(TEXT("%s's flash core is its 6 cm (%.1f)"), *Who, Across), Across > 2.0 && Across < 6.01);
			TestTrue(*FString::Printf(TEXT("%s's flash is at the muzzle (%.1f cm)"), *Who, FromMuzzle), FromMuzzle < 5.0);
		}
		TestTrue(*(Who + TEXT("'s muzzle lights up")), Body.Rifle->GetMuzzleLightCandela() > 0.0f);
		TestTrue(*(Who + TEXT("'s shroud heats with a second shot")), Body.Rifle->GetHeat() > HeatBefore + 0.1);

		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		TestFalse(*(Who + TEXT("'s flash is over in a twentieth of a second")), Body.Rifle->IsMuzzleFlashing());

		for (int32 Frame = 0; Frame < 2; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		TestEqual(*(Who + TEXT("'s muzzle light is out in a tenth")), Body.Rifle->GetMuzzleLightCandela(), 0.0f);

		// Joe's 20 s: still up a second before, on the back after, and the upper body down within the lower.
		FBody::Skip(*Scoped.World, 18.0f);
		Body.Frame(*Scoped.World);
		TestEqual(*(Who + TEXT("'s rifle is still in the hands at 19 s")), Body.Look().HangsFrom, SpaceMMO::Rifle::HandBone);

		FBody::Skip(*Scoped.World, 1.5f);

		// A second past the 20 s, after the second shot's 0.12: past the holster and the 0.4 s the upper body takes down.
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		const FLook Later = Body.Look();

		TestEqual(*(Who + TEXT("'s rifle goes on the back after 20 s")), Later.HangsFrom, SpaceMMO::Rifle::BackBone);
		TestEqual(*(Who + TEXT("'s upper body comes down")), Later.Raise, 0.0f);
		TestFalse(*(Who + TEXT(" faces travel again")), Body.Pawn->FacesAim());

		Body.Pawn->Destroy();
	}

	return true;
}

#if WITH_EDITORONLY_DATA

/*
 * Task 225: how the rifle sits on each body, measured against the skin rather than the bones. Joe saw the rifle inside
 * the orc's back and the human's left hand off the rifle, while HeldOnEveryBody, measuring bones, passed both.
 *
 * The body is skinned here by hand, from its imported model and the pose the blueprint left, and the rifle read from
 * its render data: what is drawn, not what configures it.
 */
namespace SpaceMMORifleFit
{
	/** Triangles in the world, each with which way is out. */
	struct FSurface
	{
		TArray<FVector> Points;
		TArray<int32> Corners;

		/** The bone that moves each point most; for a rifle, none. */
		TArray<FName> Bones;

		/** +1 if the winding's normal points out of the solid, -1 if in: decided once, from the whole mesh. */
		double Outward = 1.0;

		int32 NumTriangles() const { return Corners.Num() / 3; }

		FVector Normal(const int32 Triangle) const
		{
			const FVector& A = Points[Corners[Triangle * 3]];
			return Outward * FVector::CrossProduct(Points[Corners[Triangle * 3 + 1]] - A, Points[Corners[Triangle * 3 + 2]] - A);
		}

		void DecideOutward()
		{
			FVector Middle = FVector::ZeroVector;

			for (const FVector& Point : Points)
			{
				Middle += Point;
			}

			Middle /= FMath::Max(1, Points.Num());
			Outward = 1.0;

			double Sum = 0.0;

			for (int32 Triangle = 0; Triangle < NumTriangles(); ++Triangle)
			{
				const FVector Centre = (Points[Corners[Triangle * 3]] + Points[Corners[Triangle * 3 + 1]] + Points[Corners[Triangle * 3 + 2]]) / 3.0;
				Sum += FVector::DotProduct(Normal(Triangle), Centre - Middle);
			}

			Outward = Sum >= 0.0 ? 1.0 : -1.0;
		}

		/**
		 * How far a point is from the surface: negative inside. The nearest triangle's side decides it, and where several
		 * are nearest (an edge, a corner) the one facing the point most squarely.
		 */
		double SignedDistance(const FVector& Point, const TArray<int32>& Triangles) const
		{
			double Best = TNumericLimits<double>::Max();
			double BestFacing = -1.0;
			double Sign = 1.0;

			for (const int32 Triangle : Triangles)
			{
				const FVector Closest = FMath::ClosestPointOnTriangleToPoint(Point,
					Points[Corners[Triangle * 3]], Points[Corners[Triangle * 3 + 1]], Points[Corners[Triangle * 3 + 2]]);
				const double Distance = FVector::Dist(Point, Closest);

				if (Distance > Best + 0.01)
				{
					continue;
				}

				const FVector Away = Point - Closest;
				const FVector N = Normal(Triangle).GetSafeNormal();
				const double Facing = Away.IsNearlyZero() ? 1.0 : FMath::Abs(FVector::DotProduct(Away.GetSafeNormal(), N));

				if (Distance < Best - 0.01 || Facing > BestFacing)
				{
					Best = FMath::Min(Best, Distance);
					BestFacing = Facing;
					Sign = Away.IsNearlyZero() || FVector::DotProduct(Away, N) >= 0.0 ? 1.0 : -1.0;
				}
			}

			return Sign * Best;
		}

		/** Triangles by the 4 cm cells their bounds touch, so a point asks only those near it. */
		static constexpr double CellCentimetres = 4.0;
		TMap<FIntVector, TArray<int32>> Cells;

		static FIntVector CellOf(const FVector& Point)
		{
			return FIntVector(FMath::FloorToInt(Point.X / CellCentimetres), FMath::FloorToInt(Point.Y / CellCentimetres),
				FMath::FloorToInt(Point.Z / CellCentimetres));
		}

		void BuildCells()
		{
			Cells.Reset();

			for (int32 Triangle = 0; Triangle < NumTriangles(); ++Triangle)
			{
				FBox Bounds(ForceInit);

				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					Bounds += Points[Corners[Triangle * 3 + Corner]];
				}

				const FIntVector Low = CellOf(Bounds.Min);
				const FIntVector High = CellOf(Bounds.Max);

				for (int32 X = Low.X; X <= High.X; ++X)
				{
					for (int32 Y = Low.Y; Y <= High.Y; ++Y)
					{
						for (int32 Z = Low.Z; Z <= High.Z; ++Z)
						{
							Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(Triangle);
						}
					}
				}
			}
		}

		/**
		 * SignedDistance against the triangles within Reach of the point; Reach, as outside, if there are none. A point
		 * deeper inside than Reach reads as outside: the measures here look for skin crossing the rifle, which always
		 * leaves points just inside it.
		 */
		double SignedDistanceNear(const FVector& Point, const double Reach) const
		{
			const FIntVector Low = CellOf(Point - FVector(Reach));
			const FIntVector High = CellOf(Point + FVector(Reach));
			TArray<int32> Near;

			for (int32 X = Low.X; X <= High.X; ++X)
			{
				for (int32 Y = Low.Y; Y <= High.Y; ++Y)
				{
					for (int32 Z = Low.Z; Z <= High.Z; ++Z)
					{
						if (const TArray<int32>* const Found = Cells.Find(FIntVector(X, Y, Z)))
						{
							Near.Append(*Found);
						}
					}
				}
			}

			if (Near.IsEmpty())
			{
				return Reach;
			}

			Near.Sort();
			Near.SetNum(Algo::Unique(Near));

			return FMath::Min(SignedDistance(Point, Near), Reach);
		}

		TArray<int32> All() const
		{
			TArray<int32> Out;

			for (int32 Triangle = 0; Triangle < NumTriangles(); ++Triangle)
			{
				Out.Add(Triangle);
			}

			return Out;
		}

		/** The triangles with a corner inside a box. */
		TArray<int32> Within(const FBox& Box) const
		{
			TArray<int32> Out;

			for (int32 Triangle = 0; Triangle < NumTriangles(); ++Triangle)
			{
				if (Box.IsInside(Points[Corners[Triangle * 3]]) || Box.IsInside(Points[Corners[Triangle * 3 + 1]])
					|| Box.IsInside(Points[Corners[Triangle * 3 + 2]]))
				{
					Out.Add(Triangle);
				}
			}

			return Out;
		}
	};

	/**
	 * The rifle's signed distance on a grid, its sign from a flood fill: every cell the outside can reach without crossing
	 * the surface is outside, the rest inside. The nearest triangle's side alone said "6 cm outside" for a point deeper
	 * in than the search reached, and a solve against that buried the fingers in the receiver.
	 */
	struct FRifleField
	{
		FVector Centre = FVector::ZeroVector;
		double Spacing = 0.5;
		int32 Half = 0;
		int32 Side = 1;
		TArray<float> Values;

		int32 Cell(const int32 X, const int32 Y, const int32 Z) const { return (X * Side + Y) * Side + Z; }

		void Build(const FSurface& Rifle, const FVector& InCentre, const double InSpacing, const int32 InHalf)
		{
			Centre = InCentre;
			Spacing = InSpacing;
			Half = InHalf;
			Side = Half * 2 + 1;

			const double Reach = 3.0;
			TArray<float> Unsigned;
			Unsigned.SetNumUninitialized(Side * Side * Side);
			Values.SetNumUninitialized(Side * Side * Side);

			for (int32 X = 0; X < Side; ++X)
			{
				for (int32 Y = 0; Y < Side; ++Y)
				{
					for (int32 Z = 0; Z < Side; ++Z)
					{
						const FVector At = Centre + FVector(X - Half, Y - Half, Z - Half) * Spacing;
						const double Near = Rifle.SignedDistanceNear(At, Reach);
						Unsigned[Cell(X, Y, Z)] = static_cast<float>(FMath::Abs(Near));
						Values[Cell(X, Y, Z)] = static_cast<float>(Near);
					}
				}
			}

			// A cell within half a step of the surface is a wall: a straight step between two cell centres that crosses
			// the surface passes within half a step of one of them.
			const float Wall = static_cast<float>(Spacing * 0.5);
			TArray<uint8> Outside;
			Outside.SetNumZeroed(Side * Side * Side);
			TArray<FIntVector> Open;

			for (int32 X = 0; X < Side; ++X)
			{
				for (int32 Y = 0; Y < Side; ++Y)
				{
					for (int32 Z = 0; Z < Side; ++Z)
					{
						const bool bEdge = X == 0 || Y == 0 || Z == 0 || X == Side - 1 || Y == Side - 1 || Z == Side - 1;

						if (bEdge && Unsigned[Cell(X, Y, Z)] > Wall)
						{
							Outside[Cell(X, Y, Z)] = 1;
							Open.Add(FIntVector(X, Y, Z));
						}
					}
				}
			}

			const FIntVector Steps[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

			while (!Open.IsEmpty())
			{
				const FIntVector From = Open.Pop(EAllowShrinking::No);

				for (const FIntVector& Step : Steps)
				{
					const FIntVector To = From + Step;

					if (To.X < 0 || To.Y < 0 || To.Z < 0 || To.X >= Side || To.Y >= Side || To.Z >= Side)
					{
						continue;
					}

					const int32 Index = Cell(To.X, To.Y, To.Z);

					if (Outside[Index] == 0 && Unsigned[Index] > Wall)
					{
						Outside[Index] = 1;
						Open.Add(To);
					}
				}
			}

			// Walls keep the nearest triangle's side, which is right that close to it; everything else takes the fill's.
			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				if (Unsigned[Index] > Wall)
				{
					Values[Index] = Outside[Index] != 0 ? Unsigned[Index] : -Unsigned[Index];
				}
			}
		}

		/** Trilinear; a point off the grid reads as the nearest edge's value. */
		double Sample(const FVector& World) const
		{
			const FVector G = (World - Centre) / Spacing + FVector(Half);
			const int32 X = FMath::Clamp(FMath::FloorToInt(G.X), 0, Side - 2);
			const int32 Y = FMath::Clamp(FMath::FloorToInt(G.Y), 0, Side - 2);
			const int32 Z = FMath::Clamp(FMath::FloorToInt(G.Z), 0, Side - 2);
			const double FX = FMath::Clamp(G.X - X, 0.0, 1.0);
			const double FY = FMath::Clamp(G.Y - Y, 0.0, 1.0);
			const double FZ = FMath::Clamp(G.Z - Z, 0.0, 1.0);
			auto At = [&](const int32 I, const int32 J, const int32 K) { return static_cast<double>(Values[Cell(X + I, Y + J, Z + K)]); };

			return FMath::Lerp(FMath::Lerp(FMath::Lerp(At(0, 0, 0), At(1, 0, 0), FX), FMath::Lerp(At(0, 1, 0), At(1, 1, 0), FX), FY),
				FMath::Lerp(FMath::Lerp(At(0, 0, 1), At(1, 0, 1), FX), FMath::Lerp(At(0, 1, 1), At(1, 1, 1), FX), FY), FZ);
		}
	};

	/** The body's skin as posed now: linear blend skinning of its imported model with the component's bone transforms. */
	FSurface Skin(const USkeletalMeshComponent& Mesh)
	{
		FSurface Out;
		const USkeletalMesh* const Asset = Mesh.GetSkeletalMeshAsset();
		const FSkeletalMeshModel* const Model = Asset != nullptr ? Asset->GetImportedModel() : nullptr;

		if (Model == nullptr || Model->LODModels.Num() == 0)
		{
			return Out;
		}

		const FSkeletalMeshLODModel& Lod = Model->LODModels[0];
		const TArray<FMatrix44f>& RefInverse = Asset->GetRefBasesInvMatrix();
		const TArray<FTransform>& Pose = Mesh.GetComponentSpaceTransforms();
		const FTransform ToWorld = Mesh.GetComponentTransform();

		Out.Points.SetNumZeroed(Lod.NumVertices);
		Out.Bones.SetNum(Lod.NumVertices);

		for (const FSkelMeshSection& Section : Lod.Sections)
		{
			for (int32 Index = 0; Index < Section.SoftVertices.Num(); ++Index)
			{
				const FSoftSkinVertex& Vertex = Section.SoftVertices[Index];
				FVector Skinned = FVector::ZeroVector;
				double Total = 0.0;
				double Heaviest = 0.0;
				FName Bone;

				for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
				{
					const double Weight = Vertex.InfluenceWeights[Influence];

					if (Weight <= 0.0 || !Section.BoneMap.IsValidIndex(Vertex.InfluenceBones[Influence]))
					{
						continue;
					}

					const int32 MeshBone = Section.BoneMap[Vertex.InfluenceBones[Influence]];

					if (!Pose.IsValidIndex(MeshBone) || !RefInverse.IsValidIndex(MeshBone))
					{
						continue;
					}

					const FMatrix Bind = FMatrix(RefInverse[MeshBone]) * Pose[MeshBone].ToMatrixWithScale();
					Skinned += Weight * Bind.TransformPosition(FVector(Vertex.Position));
					Total += Weight;

					if (Weight > Heaviest)
					{
						Heaviest = Weight;
						Bone = Mesh.GetBoneName(MeshBone);
					}
				}

				const int32 Global = Section.BaseVertexIndex + Index;

				if (Out.Points.IsValidIndex(Global) && Total > 0.0)
				{
					Out.Points[Global] = ToWorld.TransformPosition(Skinned / Total);
					Out.Bones[Global] = Bone;
				}
			}
		}

		for (const uint32 Corner : Lod.IndexBuffer)
		{
			Out.Corners.Add(static_cast<int32>(Corner));
		}

		Out.DecideOutward();
		Out.BuildCells();

		return Out;
	}

	/** The rifle as drawn: its render data's first LOD, in the world. */
	FSurface Solid(const UStaticMeshComponent& Part)
	{
		FSurface Out;
		const UStaticMesh* const Asset = Part.GetStaticMesh();

		if (Asset == nullptr || Asset->GetRenderData() == nullptr || Asset->GetRenderData()->LODResources.Num() == 0)
		{
			return Out;
		}

		const FStaticMeshLODResources& Lod = Asset->GetRenderData()->LODResources[0];
		const FTransform ToWorld = Part.GetComponentTransform();

		for (uint32 Index = 0; Index < Lod.VertexBuffers.PositionVertexBuffer.GetNumVertices(); ++Index)
		{
			Out.Points.Add(ToWorld.TransformPosition(FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(Index))));
		}

		for (int32 Index = 0; Index < Lod.IndexBuffer.GetNumIndices(); ++Index)
		{
			Out.Corners.Add(static_cast<int32>(Lod.IndexBuffer.GetIndex(Index)));
		}

		Out.DecideOutward();
		Out.BuildCells();

		return Out;
	}

	/** The nearest any skin of these bones comes to the rifle: negative is into it. */
	double Nearest(const FSurface& Body, const FSurface& Rifle, const TArray<int32>& RifleTriangles,
		const TFunctionRef<bool(const FString&)> Wanted, int32& OutCount)
	{
		double Best = TNumericLimits<double>::Max();
		OutCount = 0;

		for (int32 Index = 0; Index < Body.Points.Num(); ++Index)
		{
			if (!Wanted(Body.Bones[Index].ToString()))
			{
				continue;
			}

			++OutCount;
			Best = FMath::Min(Best, Rifle.SignedDistanceNear(Body.Points[Index], 20.0));
		}

		return Best;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleFitsEveryBodyTest,
	"SpaceMMO.Rifle.FitsEveryBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleFitsEveryBodyTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORifleTests;
	using namespace SpaceMMORifleFit;

	const TArray<FSpaceMMOCharacterBody>& Bodies = GetDefault<ASpaceMMOCharacterPawn>()->GetRaceBodies();
	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* Planet = nullptr;

	for (TActorIterator<ASpaceMMOPlanetActor> It(Scoped.World); It; ++It)
	{
		Planet = *It;
	}

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	// Solving rather than checking: prints each body's placements as well as measuring them (task 225).
	const bool bSolve = FPlatformMisc::GetEnvironmentVariable(TEXT("SPACEMMO_SOLVE_RIFLE_FIT")) == TEXT("1");
	AddInfo(bSolve ? TEXT("Solving each body's rifle placements (SPACEMMO_SOLVE_RIFLE_FIT=1).")
		: TEXT("Checking the placements; SPACEMMO_SOLVE_RIFLE_FIT=1 solves them for a new body."));

	for (const FSpaceMMOCharacterBody& Race : Bodies)
	{
		FBody Body = Spawn(*Scoped.World, *Planet, Race.Race, TEXT("laser_rifle"));
		const FString Who = FString::Printf(TEXT("Race %d"), Race.Race);

		if (!TestNotNull(*(Who + TEXT(" carries a held weapon")), Body.Rifle))
		{
			continue;
		}

		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		// On the back: the rifle's points against the skin near it.
		{
			const FSurface Skinned = Skin(*Body.Pawn->GetBodyMesh());
			const FSurface Rifle = Solid(*Body.Rifle);

			if (!TestTrue(*(Who + TEXT("'s skin and rifle are readable")), Skinned.NumTriangles() > 0 && Rifle.NumTriangles() > 0))
			{
				continue;
			}

			double Deepest = 0.0;
			double Clearest = TNumericLimits<double>::Max();
			int32 Inside = 0;

			for (const FVector& Point : Rifle.Points)
			{
				const double Distance = Skinned.SignedDistanceNear(Point, 8.0);
				Clearest = FMath::Min(Clearest, Distance);

				if (Distance < 0.0)
				{
					++Inside;
					Deepest = FMath::Max(Deepest, -Distance);
				}
			}

			// The solve that set each body's RifleOnBackOffset: the rifle moved straight out of the back, in spine_05's
			// space, from where it hangs now, until it is 0.5 cm clear of the skin. Paste the sum of the two.
			if (bSolve)
			{
				const USkeletalMeshComponent* const Mesh = Body.Pawn->GetBodyMesh();
				const FTransform Spine = Mesh->GetSocketTransform(SpaceMMO::Rifle::BackBone);
				const FVector Out = Spine.InverseTransformVectorNoScale(-Body.Pawn->GetActorForwardVector()).GetSafeNormal();
				const FVector Start = Body.Rifle->GetRelativeLocation();

				for (double Step = 0.0; Step <= 30.0; Step += 0.5)
				{
					Body.Rifle->SetRelativeLocation(Start + Out * Step);
					Body.Rifle->UpdateComponentToWorld();

					const FSurface Moved = Solid(*Body.Rifle);
					double Clear = TNumericLimits<double>::Max();

					for (const FVector& Point : Moved.Points)
					{
						Clear = FMath::Min(Clear, Skinned.SignedDistanceNear(Point, 8.0));
					}

					if (Clear >= 0.5)
					{
						AddInfo(FString::Printf(TEXT("%s, SOLVED back: move %s further (in spine_05's space) onto RifleOnBackOffset; %.2f cm clear."),
							*Who, *(Out * Step).ToCompactString(), Clear));
						break;
					}
				}

				Body.Rifle->SetRelativeLocation(Start);
				Body.Rifle->UpdateComponentToWorld();
			}

			AddInfo(FString::Printf(TEXT("%s, holstered: %d of the rifle's %d points inside the body, the deepest %.1f cm; "
					"nearest point %.1f cm from the skin (%d skin triangles, %d in the rifle; body scale %.2f)."),
				*Who, Inside, Rifle.Points.Num(), Deepest, Clearest, Skinned.NumTriangles(), Rifle.NumTriangles(),
				Body.Pawn->GetBodyMesh()->GetComponentScale().X));

			// Clear of the back, and on it rather than floating off it: the nearest point within 2 cm of the skin.
			TestEqual(*(Who + TEXT("'s rifle on the back is nowhere inside the body")), Inside, 0);
			TestTrue(*FString::Printf(TEXT("%s's rifle rests on the back (nearest %.1f cm)"), *Who, Clearest),
				Clearest >= 0.0 && Clearest <= 2.0);
		}

		Body.Rifle->Fired();

		for (int32 Frame = 0; Frame < 46; ++Frame)
		{
			Body.Frame(*Scoped.World);
		}

		// Drawn: each part of each hand against the rifle.
		{
			const FSurface Skinned = Skin(*Body.Pawn->GetBodyMesh());
			const FSurface Rifle = Solid(*Body.Rifle);
			const TArray<int32> All = Rifle.All();

			// The left hand against a field with a true inside (FRifleField); the right, for reference, by nearest triangle.
			FRifleField LeftField;
			LeftField.Build(Rifle, Body.Pawn->GetBodyMesh()->GetSocketLocation(TEXT("hand_l")), 0.75, 36);

			auto Least = [&Skinned, &Rifle, &All, &LeftField](const FString& Suffix, const TFunctionRef<bool(const FString&)> Wanted,
				int32& OutCount)
			{
				if (Suffix != TEXT("_l"))
				{
					return Nearest(Skinned, Rifle, All, Wanted, OutCount);
				}

				double Best = TNumericLimits<double>::Max();
				OutCount = 0;

				for (int32 Index = 0; Index < Skinned.Points.Num(); ++Index)
				{
					if (Wanted(Skinned.Bones[Index].ToString()))
					{
						++OutCount;
						Best = FMath::Min(Best, LeftField.Sample(Skinned.Points[Index]));
					}
				}

				return Best;
			};

			FString Line;

			for (const TCHAR* const Side : {TEXT("_l"), TEXT("_r")})
			{
				const FString Suffix(Side);
				int32 Count = 0;

				const double Palm = Least(Suffix, [&Suffix](const FString& Bone)
				{
					return Bone == TEXT("hand") + Suffix || (Bone.Contains(TEXT("metacarpal")) && Bone.EndsWith(Suffix));
				}, Count);

				Line += FString::Printf(TEXT(" %s palm %.1f (%d)"), *Suffix, Palm, Count);

				// The left hand on the fore-grip: the palm and each finger touching it, none sunk in further than skin gives on
				// a grip. Joe saw the human's palm 3 cm under it; each body's grip was solved to within half a centimetre.
				if (Suffix == TEXT("_l"))
				{
					TestTrue(*FString::Printf(TEXT("%s's left palm is on the rifle (%.1f cm)"), *Who, Palm), Palm >= -1.5 && Palm <= 1.0);
				}

				for (const TCHAR* const Finger : {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")})
				{
					const FString Name(Finger);
					const double Nearer = Least(Suffix, [&Name, &Suffix](const FString& Bone)
					{
						return Bone.StartsWith(Name + TEXT("_")) && !Bone.Contains(TEXT("metacarpal")) && Bone.EndsWith(Suffix);
					}, Count);

					Line += FString::Printf(TEXT(", %s %.1f"), Finger, Nearer);

					if (Suffix == TEXT("_l"))
					{
						TestTrue(*FString::Printf(TEXT("%s's left %s is on the rifle (%.1f cm)"), *Who, Finger, Nearer),
							Nearer >= -1.5 && Nearer <= 1.0);
					}
				}

				Line += TEXT(";");
			}

			AddInfo(FString::Printf(TEXT("%s, drawn, nearest each hand part comes to the rifle in cm (negative is into it):%s"), *Who, *Line));

			// Where the left palm is, and which way it faces, in the rifle's own space: X along the barrel.
			{
				const FTransform RifleFrame = Body.Rifle->GetComponentTransform();
				const USkeletalMeshComponent* const Mesh = Body.Pawn->GetBodyMesh();
				FVector Palm = FVector::ZeroVector;
				int32 Count = 0;

				for (int32 Index = 0; Index < Skinned.Points.Num(); ++Index)
				{
					const FString Bone = Skinned.Bones[Index].ToString();

					if (Bone == TEXT("hand_l") || (Bone.Contains(TEXT("metacarpal")) && Bone.EndsWith(TEXT("_l"))))
					{
						Palm += Skinned.Points[Index];
						++Count;
					}
				}

				Palm /= FMath::Max(1, Count);

				const FTransform Hand = Mesh->GetSocketTransform(TEXT("hand_l"));
				const FTransform Right = Mesh->GetSocketTransform(SpaceMMO::Rifle::HandBone);
				const FVector Target = Right.TransformPosition(Body.LeftTarget());
				const FVector Socket = Body.Rifle->GetSocketLocation(SpaceMMO::Rifle::LeftHandSocket);
				const FVector Shoulder = Mesh->GetSocketLocation(TEXT("upperarm_l"));

				// On the fore-grip, not the receiver behind it: rifle_export.py measured it from 32.3 to 53.2 cm along the rifle.
				const double Along = RifleFrame.InverseTransformPosition(Palm).X;
				TestTrue(*FString::Printf(TEXT("%s's left palm is on the fore-grip (its middle %.1f cm along the rifle)"), *Who, Along),
					Along >= 33.0 && Along <= 53.2);

				AddInfo(FString::Printf(TEXT("%s, drawn, left hand in the rifle's space: palm middle %s, wrist %s, target %s, socket %s; "
						"hand X %s Y %s Z %s; wrist %.1f cm from the target, shoulder %.1f from it; hand mesh %.1f cm across."),
					*Who, *RifleFrame.InverseTransformPosition(Palm).ToCompactString(),
					*RifleFrame.InverseTransformPosition(Hand.GetLocation()).ToCompactString(),
					*RifleFrame.InverseTransformPosition(Target).ToCompactString(),
					*RifleFrame.InverseTransformPosition(Socket).ToCompactString(),
					*RifleFrame.InverseTransformVectorNoScale(Hand.GetUnitAxis(EAxis::X)).ToCompactString(),
					*RifleFrame.InverseTransformVectorNoScale(Hand.GetUnitAxis(EAxis::Y)).ToCompactString(),
					*RifleFrame.InverseTransformVectorNoScale(Hand.GetUnitAxis(EAxis::Z)).ToCompactString(),
					FVector::Dist(Hand.GetLocation(), Target), FVector::Dist(Shoulder, Target),
					FVector::Dist(Mesh->GetSocketLocation(TEXT("index_01_l")), Mesh->GetSocketLocation(TEXT("pinky_01_l")))));

				auto InHand = [&Mesh, &Hand](const TCHAR* Bone)
				{
					return Hand.InverseTransformPosition(Mesh->GetSocketLocation(Bone)).ToCompactString();
				};

				// The solve that set each body's RifleLeftHandAt and RifleLeftHandTurn, kept for the next body: with
				// SPACEMMO_SOLVE_RIFLE_FIT=1 it prints the values to paste into RaceBodies. The left hand moved rigidly, wrist
				// and turn, by a pattern search from each race's turn, to put the palm and every finger 0.3 cm from the rifle,
				// nothing sunk more than 1 cm, the palm's middle on the fore-grip, within the arm's reach at 7% stretch.
				if (bSolve)
				{
					enum EGroup { GPalm, GThumb, GIndex, GMiddle, GRing, GPinky, NumGroups };
					TArray<FVector> Local;
					TArray<int32> Group;

					for (int32 Point = 0; Point < Skinned.Points.Num(); ++Point)
					{
						const FString Bone = Skinned.Bones[Point].ToString();

						if (!Bone.EndsWith(TEXT("_l")))
						{
							continue;
						}

						int32 G = INDEX_NONE;

						if (Bone == TEXT("hand_l") || Bone.Contains(TEXT("metacarpal"))) { G = GPalm; }
						else if (Bone.StartsWith(TEXT("thumb_"))) { G = GThumb; }
						else if (Bone.StartsWith(TEXT("index_"))) { G = GIndex; }
						else if (Bone.StartsWith(TEXT("middle_"))) { G = GMiddle; }
						else if (Bone.StartsWith(TEXT("ring_"))) { G = GRing; }
						else if (Bone.StartsWith(TEXT("pinky_"))) { G = GPinky; }

						if (G != INDEX_NONE)
						{
							Local.Add(Hand.InverseTransformPosition(Skinned.Points[Point]));
							Group.Add(G);
						}
					}

					// The arm at rest, from the reference skeleton: as drawn it is already stretched by the IK.
					const FReferenceSkeleton& Reference = Mesh->GetSkinnedAsset()->GetRefSkeleton();
					const double Arm = Reference.GetRefBonePose()[Reference.FindBoneIndex(TEXT("lowerarm_l"))].GetLocation().Size()
						+ Reference.GetRefBonePose()[Reference.FindBoneIndex(TEXT("hand_l"))].GetLocation().Size();

					struct FScore { double Cost = 0.0; double Mins[NumGroups] = {}; double Deepest = 0.0; };

					auto Score = [&](const FTransform& Try)
					{
						FScore Out;

						for (double& M : Out.Mins) { M = 100.0; }

						double Deep = 0.0;
						FVector PalmMiddle = FVector::ZeroVector;
						int32 PalmPoints = 0;

						for (int32 Point = 0; Point < Local.Num(); ++Point)
						{
							const FVector World = Try.TransformPosition(Local[Point]);
							const double D = LeftField.Sample(World);

							if (Group[Point] == GPalm)
							{
								PalmMiddle += World;
								++PalmPoints;
							}

							Out.Mins[Group[Point]] = FMath::Min(Out.Mins[Group[Point]], D);
							Out.Deepest = FMath::Min(Out.Deepest, D);
							Deep += D < -1.0 ? FMath::Square(-1.0 - D) : 0.0;
						}

						Out.Cost = 0.5 * Deep;

						// The palm's middle at least a centimetre onto the fore-grip, which starts 32.3 cm along the rifle.
						const double Along = RifleFrame.InverseTransformPosition(PalmMiddle / FMath::Max(1, PalmPoints)).X;
						Out.Cost += 10.0 * FMath::Square(FMath::Max(0.0, 33.3 - Along));

						for (int32 G = 0; G < NumGroups; ++G)
						{
							Out.Cost += (G == GPalm ? 4.0 : 1.0) * FMath::Square(FMath::Max(0.0, Out.Mins[G] - 0.3));
						}

						const double Over = FVector::Dist(Shoulder, Try.GetLocation()) - Arm * 1.07;
						Out.Cost += Over > 0.0 ? 100.0 * FMath::Square(Over) : 0.0;

						return Out;
					};

					const FQuat Axes = RifleFrame.GetRotation();
					const FScore Before = Score(Hand);
					FTransform Winner = Hand;
					FScore WinnerScore = Before;

					for (const FRotator& Seed : {Hand.GetRelativeTransform(Right).Rotator(), FRotator(-35.37, -176.00, 140.70),
							 FRotator(-46.82, -166.65, 149.88), FRotator(-34.76, -160.25, 149.43), FRotator(-22.02, 176.71, 146.73),
							 FRotator(-51.55, -176.63, 150.13), FRotator(-40.73, -129.14, 140.02)})
					{
						FTransform Best(Right.GetRotation() * Seed.Quaternion(), Hand.GetLocation());
						FScore Current = Score(Best);

						for (double Move = 2.0, Turn = 8.0; Move > 0.05; Move *= 0.5, Turn *= 0.5)
						{
							for (bool bBetter = true; bBetter;)
							{
								bBetter = false;

								for (int32 Param = 0; Param < 6; ++Param)
								{
									for (const double Sign : {-1.0, 1.0})
									{
										FTransform Try = Best;
										FVector Axis = FVector::ZeroVector;
										Axis[Param % 3] = 1.0;
										Axis = Axes.RotateVector(Axis);

										if (Param < 3)
										{
											Try.AddToTranslation(Axis * Sign * Move);
										}
										else
										{
											Try.SetRotation(FQuat(Axis, FMath::DegreesToRadians(Sign * Turn)) * Try.GetRotation());
										}

										const FScore Tried = Score(Try);

										if (Tried.Cost < Current.Cost - 1e-6)
										{
											Best = Try;
											Current = Tried;
											bBetter = true;
										}
									}
								}
							}
						}

						if (Current.Cost < WinnerScore.Cost)
						{
							Winner = Best;
							WinnerScore = Current;
						}
					}

					const FTransform InRight = Winner.GetRelativeTransform(Right);
					const FScore& W = WinnerScore;

					AddInfo(FString::Printf(TEXT("%s, SOLVED left hand: RifleLeftHandAt=%s,RifleLeftHandTurn=(Pitch=%.2f,Yaw=%.2f,Roll=%.2f); "
							"cost %.2f (as drawn %.2f); palm %.1f thumb %.1f index %.1f middle %.1f ring %.1f pinky %.1f, deepest %.1f; "
							"as drawn palm %.1f thumb %.1f index %.1f middle %.1f ring %.1f pinky %.1f deepest %.1f; shoulder %.1f of arm %.1f."),
						*Who, *FString::Printf(TEXT("(X=%.2f,Y=%.2f,Z=%.2f)"), InRight.GetLocation().X, InRight.GetLocation().Y, InRight.GetLocation().Z),
						InRight.Rotator().Pitch, InRight.Rotator().Yaw, InRight.Rotator().Roll, W.Cost, Before.Cost,
						W.Mins[GPalm], W.Mins[GThumb], W.Mins[GIndex], W.Mins[GMiddle], W.Mins[GRing], W.Mins[GPinky], W.Deepest,
						Before.Mins[GPalm], Before.Mins[GThumb], Before.Mins[GIndex], Before.Mins[GMiddle], Before.Mins[GRing],
						Before.Mins[GPinky], Before.Deepest, FVector::Dist(Shoulder, Winner.GetLocation()), Arm));
				}

				AddInfo(FString::Printf(TEXT("%s, the left hand's own space: middle_01 %s index_01 %s pinky_01 %s thumb_01 %s; "
						"its turn from the right hand %s."),
					*Who, *InHand(TEXT("middle_01_l")), *InHand(TEXT("index_01_l")), *InHand(TEXT("pinky_01_l")),
					*InHand(TEXT("thumb_01_l")), *Hand.GetRelativeTransform(Right).Rotator().ToCompactString()));
			}
		}
	}

	return true;
}

#endif

/*
 * Task 232: somebody else's charge, seen coming. Read off the rifle's own material as it is drawn, since a glow worked
 * out right and never written to the material looks exactly like one that works: the shroud's Glow and GlowColour
 * parameters on its dynamic copy, frame by frame, with the charge arriving as the server sends it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleAChargeGlowsOnTheShroudTest,
	"SpaceMMO.Rifle.AChargeGlowsOnTheShroud",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleAChargeGlowsOnTheShroudTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORifleTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* Planet = nullptr;

	for (TActorIterator<ASpaceMMOPlanetActor> It(Scoped.World); It; ++It)
	{
		Planet = *It;
	}

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	FBody Body = Spawn(*Scoped.World, *Planet, 0, TEXT("laser_rifle"));

	if (!TestNotNull(TEXT("A body holds a rifle"), Body.Rifle))
	{
		return false;
	}

	USpaceMMOCombatComponent* const Combat = Body.Pawn->FindComponentByClass<USpaceMMOCombatComponent>();

	for (int32 Frame = 0; Frame < 3; ++Frame)
	{
		Body.Frame(*Scoped.World);
	}

	const UMaterialInstanceDynamic* const Shroud = Cast<UMaterialInstanceDynamic>(Body.Rifle->GetMaterial(0));

	if (!TestNotNull(TEXT("The rifle draws with its own copy of its material"), Shroud) || !TestNotNull(TEXT("It has a combat component"), Combat))
	{
		return false;
	}

	FLinearColor RestColour;
	Shroud->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("GlowColour")), RestColour);

	const auto Glow = [Shroud]()
	{
		float Value = -1.0f;
		Shroud->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Glow")), Value);

		return static_cast<double>(Value);
	};

	const auto Colour = [Shroud]()
	{
		FLinearColor Value;
		Shroud->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("GlowColour")), Value);

		return Value;
	};

	// As the server sends it: this body is nobody's on this machine, so the rifle reads the replicated record, by the
	// world's clock, which is the server's clock in a world without a game state.
	FStructProperty* const TellProperty = FindFProperty<FStructProperty>(USpaceMMOCombatComponent::StaticClass(), TEXT("ChargeTell"));

	if (!TestNotNull(TEXT("The charge is a property the server can send"), TellProperty))
	{
		return false;
	}

	const auto Send = [Combat, TellProperty](const FSpaceMMOChargeTell& Tell)
	{
		*TellProperty->ContainerPtrToValuePtr<FSpaceMMOChargeTell>(Combat) = Tell;
	};

	// The muzzle's light as drawn: a part's diameter in the world, its glow colour off its custom primitive data, and
	// whether any of it shows.
	const auto Diameter = [](const UStaticMeshComponent* Part) { return Part->GetComponentScale().X * 100.0; };
	const auto Drawn = [](const UStaticMeshComponent* Part)
	{
		const TArray<float>& Data = Part->GetCustomPrimitiveData().Data;

		return Data.Num() >= 5 ? FLinearColor(Data[1], Data[2], Data[3], Data[4]) : FLinearColor(-1, -1, -1, -1);
	};
	const auto MuzzleShows = [&Body]()
	{
		bool bAny = false;

		for (const UStaticMeshComponent* Part : Body.Rifle->GetChargeMuzzleParts())
		{
			bAny |= Part->IsVisible();
		}

		for (const UStaticMeshComponent* Mote : Body.Rifle->GetChargeMotes())
		{
			bAny |= Mote->IsVisible();
		}

		return bAny;
	};

	TestTrue(TEXT("The light the muzzle gathers starts as the shroud's own orange"),
		SpaceMMO::Rifle::ChargeRisingColour().Equals(RestColour, 0.001f));

	AddInfo(FString::Printf(TEXT("At rest, on the back: glow %.2f, colour %s, from %s."), Glow(), *Colour().ToString(),
		*Body.Rifle->GetAttachSocketName().ToString()));
	TestEqual(TEXT("At rest the rifle is on the back"), Body.Rifle->GetAttachSocketName(), SpaceMMO::Rifle::BackBone);
	TestTrue(TEXT("At rest the shroud glows faintly"), FMath::IsNearlyEqual(Glow(), SpaceMMO::Rifle::RestingGlow, 0.01));
	TestFalse(TEXT("At rest the muzzle shows nothing"), MuzzleShows());
	TestTrue(TEXT("Its own colour is a warm one"), RestColour.R > RestColour.B);

	FSpaceMMOHeavyRates Rates;
	Rates.ChargeSeconds = 1.5f;

	const double Pressed = Scoped.World->GetTimeSeconds();
	Send(FSpaceMMOCharge::Tell(Rates, Pressed, -1.0));

	// A tap's length: nothing yet, for anyone.
	Body.Frame(*Scoped.World);
	TestTrue(TEXT("Within a tap's length of the press the shroud shows nothing"), FMath::IsNearlyEqual(Glow(), SpaceMMO::Rifle::RestingGlow, 0.01));
	TestFalse(TEXT("Within a tap's length the muzzle shows nothing"), MuzzleShows());

	// Half charged: up in the hands, glowing brighter, still its own orange.
	FBody::Skip(*Scoped.World, static_cast<float>(0.75 - SpaceMMO::Rifle::RaiseSeconds));
	for (int32 Frame = 0; Frame < 12; ++Frame)
	{
		Body.Frame(*Scoped.World);
	}

	const double Half = Glow();
	AddInfo(FString::Printf(TEXT("Half charged: glow %.2f, colour %s, from %s, raised %.2f."), Half, *Colour().ToString(),
		*Body.Rifle->GetAttachSocketName().ToString(), Body.Rifle->GetRaise()));
	TestEqual(TEXT("A charge brings the rifle to the hands"), Body.Rifle->GetAttachSocketName(), SpaceMMO::Rifle::HandBone);
	TestTrue(TEXT("Half charged, the shroud glows brighter"), Half > SpaceMMO::Rifle::RestingGlow + 2.5 && Half < SpaceMMO::Rifle::RestingGlow + 6.0);
	TestTrue(TEXT("Half charged, it is still its own colour"), Colour().Equals(RestColour, 0.001f));

	// The muzzle, half charged: three nested lights on the muzzle itself, in orange, sized as the rule says, with the
	// motes coming in across the barrel.
	const TArray<TObjectPtr<UStaticMeshComponent>>& Lights = Body.Rifle->GetChargeMuzzleParts();
	const TArray<TObjectPtr<UStaticMeshComponent>>& Motes = Body.Rifle->GetChargeMotes();

	if (!TestEqual(TEXT("The muzzle has a core, a glow and a halo"), Lights.Num(), 3)
		|| !TestEqual(TEXT("And its motes"), Motes.Num(), SpaceMMO::Rifle::ChargeMotes))
	{
		return false;
	}

	const FVector Muzzle = Body.Rifle->GetSocketLocation(SpaceMMO::Rifle::MuzzleSocket);
	const FVector Barrel = Body.Rifle->GetSocketTransform(SpaceMMO::Rifle::MuzzleSocket).GetUnitAxis(EAxis::X);
	const double HalfCore = Diameter(Lights[0]);
	const double HalfHalo = Diameter(Lights[2]);
	const double Charged = FSpaceMMOCharge::TellFraction(*TellProperty->ContainerPtrToValuePtr<FSpaceMMOChargeTell>(Combat), Scoped.World->GetTimeSeconds());
	const SpaceMMO::Rifle::FChargeMuzzle Expected = SpaceMMO::Rifle::ChargeMuzzle(Charged, 0.0, false);
	const USkeletalMeshComponent* const BodyMesh = Body.Pawn->GetBodyMesh();
	const double ToHead = BodyMesh != nullptr ? FVector::Dist(Muzzle, BodyMesh->GetSocketLocation(TEXT("head"))) : -1.0;

	AddInfo(FString::Printf(TEXT("Half charged (%.2f): core %.1f cm %s, glow %.1f cm %s, halo %.1f cm %s; the muzzle %.0f cm from the head."),
		Charged, HalfCore, *Drawn(Lights[0]).ToString(), Diameter(Lights[1]), *Drawn(Lights[1]).ToString(), HalfHalo,
		*Drawn(Lights[2]).ToString(), ToHead));

	for (int32 Index = 0; Index < Lights.Num(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("Half charged, muzzle light %d shows"), Index), Lights[Index]->IsVisible());
		TestTrue(FString::Printf(TEXT("Half charged, muzzle light %d sits on the muzzle"), Index),
			FVector::Dist(Lights[Index]->GetComponentLocation(), Muzzle) < 0.5);
	}

	TestTrue(TEXT("Half charged, the core is the size the rule gives (world centimetres)"), FMath::IsNearlyEqual(HalfCore, Expected.CoreCentimetres, 0.3));
	TestTrue(TEXT("Half charged, the halo is the size the rule gives"), FMath::IsNearlyEqual(HalfHalo, Expected.HaloCentimetres, 1.0));
	TestTrue(TEXT("Half charged, the glow is orange"), Drawn(Lights[1]).R > 2.0f * Drawn(Lights[1]).B && Drawn(Lights[1]).A > 0.0f);
	TestTrue(TEXT("Half charged, the halo clears the head"), ToHead < 0.0 || HalfHalo * 0.5 < ToHead);

	int32 MotesShown = 0;

	for (const UStaticMeshComponent* Mote : Motes)
	{
		const FVector From = Mote->GetComponentLocation() - Muzzle;

		MotesShown += Mote->IsVisible() ? 1 : 0;
		TestTrue(TEXT("A mote is within its start of the muzzle"), From.Size() <= SpaceMMO::Rifle::ChargeMoteFromCentimetres + 0.5);
		TestTrue(TEXT("A mote comes in across the barrel"), FMath::Abs(FVector::DotProduct(From, Barrel)) < 0.5);
	}

	TestEqual(TEXT("Half charged, every mote shows"), MotesShown, SpaceMMO::Rifle::ChargeMotes);

	// Full: ice, pulsing round its brightness.
	double Lowest = 1e9;
	double Highest = -1e9;

	FBody::Skip(*Scoped.World, 1.0f);
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		Body.Frame(*Scoped.World);
		Lowest = FMath::Min(Lowest, Glow());
		Highest = FMath::Max(Highest, Glow());
	}

	const FLinearColor Full = Colour();
	AddInfo(FString::Printf(TEXT("Fully charged: glow from %.2f to %.2f over half a second, colour %s."), Lowest, Highest, *Full.ToString()));
	TestTrue(TEXT("At full the shroud turns ice blue"), Full.Equals(SpaceMMO::Rifle::ChargeFullColour(), 0.001f));
	TestTrue(TEXT("At full it is brighter than half"), Lowest > Half);
	TestTrue(TEXT("At full it pulses"), Highest - Lowest > SpaceMMO::Rifle::ChargeGlowFull * SpaceMMO::Rifle::ChargePulse);

	AddInfo(FString::Printf(TEXT("Fully charged at the muzzle: core %.1f cm %s, glow %s, halo %.1f cm."), Diameter(Lights[0]),
		*Drawn(Lights[0]).ToString(), *Drawn(Lights[1]).ToString(), Diameter(Lights[2])));
	TestTrue(TEXT("At full the muzzle's glow is ice"), Drawn(Lights[1]).B > Drawn(Lights[1]).R && Drawn(Lights[1]).A > 0.0f);
	TestTrue(TEXT("At full the muzzle's light is bigger than half"), Diameter(Lights[2]) > HalfHalo && Diameter(Lights[0]) > HalfCore);
	TestTrue(TEXT("At full the motes stop"), !Motes[0]->IsVisible());

	// Seen from inside its own head -- first person hides the body and the rifle -- the light goes with them.
	USkeletalMeshComponent* const Hidden = Body.Pawn->GetBodyMesh();
	Hidden->SetVisibility(false);
	Body.Frame(*Scoped.World);
	TestFalse(TEXT("With the body hidden the muzzle shows nothing"), MuzzleShows());
	Hidden->SetVisibility(true);
	Body.Frame(*Scoped.World);
	TestTrue(TEXT("Shown again, so is the light"), Lights[0]->IsVisible());

	// Released, or ended by a dodge: the record clears, and the shroud is its own again at once.
	Send(FSpaceMMOChargeTell());
	Body.Frame(*Scoped.World);

	AddInfo(FString::Printf(TEXT("Ended: glow %.2f, colour %s, from %s."), Glow(), *Colour().ToString(),
		*Body.Rifle->GetAttachSocketName().ToString()));
	TestTrue(TEXT("Ended, the shroud is back to its resting glow"), FMath::IsNearlyEqual(Glow(), SpaceMMO::Rifle::RestingGlow, 0.01));
	TestTrue(TEXT("Ended, it is its own colour again"), Colour().Equals(RestColour, 0.001f));
	TestFalse(TEXT("Ended, the muzzle shows nothing"), MuzzleShows());

	// And the rifle stays up as after a shot, rather than dropping to the back between the charge and its bolt.
	FBody::Skip(*Scoped.World, 5.0f);
	Body.Frame(*Scoped.World);
	TestEqual(TEXT("After a charge the rifle stays in the hands as after a shot"), Body.Rifle->GetAttachSocketName(), SpaceMMO::Rifle::HandBone);

	return true;
}

/*
 * Task 232: the charge's light at the muzzle, as a rule. Nothing for no charge; growing with the charge in the shroud's
 * orange, with motes coming in; ice, bigger and pulsing at full with the motes stopped; and dimmed for its owner, who
 * would otherwise have it over the target beside the crosshair.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleTheChargeLightsTheMuzzleTest,
	"SpaceMMO.Rifle.TheChargeLightsTheMuzzle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORifleTheChargeLightsTheMuzzleTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMO::Rifle;

	const FChargeMuzzle None = ChargeMuzzle(-1.0, 0.0, false);
	TestTrue(TEXT("No charge, no light"), None.CoreCentimetres == 0.0 && None.HaloCentimetres == 0.0 && !None.bMotes);

	const FChargeMuzzle Low = ChargeMuzzle(0.4, 0.0, false);
	const FChargeMuzzle High = ChargeMuzzle(0.8, 0.0, false);
	AddInfo(FString::Printf(TEXT("40%%: core %.1f cm %s, glow %.1f, halo %.1f. 80%%: core %.1f cm, glow %.1f, halo %.1f."),
		Low.CoreCentimetres, *Low.Core.ToString(), Low.GlowCentimetres, Low.HaloCentimetres, High.CoreCentimetres,
		High.GlowCentimetres, High.HaloCentimetres));
	TestTrue(TEXT("It grows with the charge"), High.CoreCentimetres > Low.CoreCentimetres && High.HaloCentimetres > Low.HaloCentimetres);
	TestTrue(TEXT("And brightens"), High.Core.G > Low.Core.G && High.Glow.R > Low.Glow.R);
	TestTrue(TEXT("Rising, it is the shroud's orange"), Low.Glow.R > 5.0f * Low.Glow.B && Low.Glow.A > 0.0f);
	TestTrue(TEXT("The core is white-hot: every channel bright"), Low.Core.B > 1.0f && Low.Core.A == 1.0f);
	TestTrue(TEXT("Nested: core inside glow inside halo"), Low.CoreCentimetres < Low.GlowCentimetres && Low.GlowCentimetres < Low.HaloCentimetres);
	TestTrue(TEXT("Rising, the motes come in"), Low.bMotes);

	// Through one trip a mote comes in from its start to the muzzle, and fades in as it leaves.
	const FVector3d Start = ChargeMote(0, 0.0, false);
	const FVector3d Late = ChargeMote(0, ChargeMoteSeconds * 0.9, false);
	TestTrue(TEXT("A mote starts at its distance, unseen"), FMath::IsNearlyEqual(FVector2d(Start.X, Start.Y).Size(), ChargeMoteFromCentimetres, 0.01) && Start.Z == 0.0);
	TestTrue(TEXT("And ends near the muzzle, seen"), FVector2d(Late.X, Late.Y).Size() < 0.15 * ChargeMoteFromCentimetres && Late.Z == 1.0);
	TestTrue(TEXT("The six are spread round"), FVector2d(ChargeMote(0, 0.1, false).X, ChargeMote(0, 0.1, false).Y)
		.Equals(FVector2d(ChargeMote(3, 0.1, false).X, ChargeMote(3, 0.1, false).Y), 1.0) == false);

	double Smallest = 1e9;
	double Largest = -1e9;

	for (int32 Step = 0; Step < 40; ++Step)
	{
		const FChargeMuzzle Full = ChargeMuzzle(1.0, Step / 120.0, false);
		Smallest = FMath::Min(Smallest, static_cast<double>(Full.Glow.B));
		Largest = FMath::Max(Largest, static_cast<double>(Full.Glow.B));
	}

	const FChargeMuzzle Full = ChargeMuzzle(1.0, 0.0, false);
	TestTrue(TEXT("At full it is ice"), Full.Glow.B > Full.Glow.R);
	TestTrue(TEXT("At full it is bigger than nearly full"), Full.HaloCentimetres > ChargeMuzzle(0.99, 0.0, false).HaloCentimetres);
	TestTrue(TEXT("At full the motes stop"), !Full.bMotes);

	// A see-through shell dimmer than the ground behind it can only darken it: the first build's grey discs. Every
	// shell, for anyone, at any charge and either end of the pulse, is brighter than sunlit ground.
	const auto Luminance = [](const FLinearColor& In) { return 0.2126 * In.R + 0.7152 * In.G + 0.0722 * In.B; };
	double Dimmest = 1e9;

	for (const bool bOwner : {false, true})
	{
		for (const double Charge : {0.0, 0.13, 0.5, 0.99, 1.0})
		{
			for (const double At : {0.0, 0.25 / ChargePulseHertz, 0.75 / ChargePulseHertz})
			{
				const FChargeMuzzle Light = ChargeMuzzle(Charge, At, bOwner);
				Dimmest = FMath::Min(Dimmest, FMath::Min(Luminance(Light.Core), FMath::Min(Luminance(Light.Glow), Luminance(Light.Halo))));
			}
		}
	}

	AddInfo(FString::Printf(TEXT("The dimmest shell anywhere: %.2f, against sunlit ground's %.1f."), Dimmest, SunlitGroundGlow));
	TestTrue(TEXT("Every shell is brighter than sunlit ground"), Dimmest > SunlitGroundGlow);
	TestTrue(TEXT("And faint by its opacity: the halo barely covers what is behind it"), Full.Halo.A < 0.1f && Full.Glow.A < 0.3f);
	TestTrue(TEXT("At full it pulses with the shroud"), Largest - Smallest > 0.5 * ChargePulse * Full.Glow.B);

	// Its owner's: the glow and halo half the size and half as strong, the core as big and half as bright.
	const FChargeMuzzle Own = ChargeMuzzle(1.0, 0.0, true);
	AddInfo(FString::Printf(TEXT("Full, others: core %.1f cm, halo %.1f cm, glow %s. Its owner: core %.1f cm, halo %.1f cm, glow %s."),
		Full.CoreCentimetres, Full.HaloCentimetres, *Full.Glow.ToString(), Own.CoreCentimetres, Own.HaloCentimetres, *Own.Glow.ToString()));
	TestTrue(TEXT("Its owner's halo is half the size"), FMath::IsNearlyEqual(Own.HaloCentimetres, Full.HaloCentimetres * ChargeMuzzleOwnerSize, 0.01));
	TestTrue(TEXT("Its owner's glow is dimmed by its opacity"), FMath::IsNearlyEqual(Own.Glow.A, Full.Glow.A * static_cast<float>(ChargeMuzzleOwnerGlow), 0.001f)
		&& FMath::IsNearlyEqual(Own.Halo.A, Full.Halo.A * static_cast<float>(ChargeMuzzleOwnerGlow), 0.001f));
	TestTrue(TEXT("Its owner's core is the same size, half as bright"), Own.CoreCentimetres == Full.CoreCentimetres
		&& FMath::IsNearlyEqual(Own.Core.G, Full.Core.G * static_cast<float>(ChargeMuzzleOwnerCore), 0.001f));
	TestTrue(TEXT("Its owner's motes come in from half as far"), FMath::IsNearlyEqual(FVector2d(ChargeMote(0, 0.0, true).X,
		ChargeMote(0, 0.0, true).Y).Size(), ChargeMoteFromCentimetres * ChargeMuzzleOwnerSize, 0.01));

	return true;
}

#endif
