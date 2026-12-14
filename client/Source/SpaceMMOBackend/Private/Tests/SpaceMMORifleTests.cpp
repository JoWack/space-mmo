#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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
			Out.ShoulderToTarget = FVector::Dist(Shoulder, Right.TransformPosition(SpaceMMO::Rifle::LeftHandInHand()));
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
			*Aimed.LeftInRight.ToCompactString(), *SpaceMMO::Rifle::LeftHandInHand().ToCompactString(), Aimed.LeftToSocket));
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
				FVector::Dist(Aimed.LeftInRight, SpaceMMO::Rifle::LeftHandInHand())),
			FVector::Dist(Aimed.LeftInRight, SpaceMMO::Rifle::LeftHandInHand()) < 2.0);

		// The wrist bone, not the palm: 11.6 cm from the fore-grip's socket is the hand on it.
		TestTrue(*(Who + TEXT("'s left hand is at the fore-grip")), Aimed.LeftToSocket < 15.0);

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

#endif
