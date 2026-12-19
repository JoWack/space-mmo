#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Animation/AnimSequence.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "SpaceMMOAbilityTestWorld.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMORifle.h"
#include "SpaceMMOVentAbility.h"
#include "SpaceMMOVentActor.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 231, step 5: Vent, used through GAS as its key uses it, among people and a creature stood on a test world's planet.
 * A test world is both the player's machine and the server; what crosses the network is the playtest's to show
 * (tools/playtest/scenarios/vent.py).
 */
namespace SpaceMMOVentTests
{
	using namespace SpaceMMOAbilityTestWorld;

	const TArray<FString> OnQ = {TEXT("vent"), FString(), FString()};

	void Heated(const FPerson& Person, const double Heat)
	{
		FSpaceMMOHeatState State;
		State.Heat = Heat;

		// Not draining while the test looks at it.
		State.DrainFromSeconds = 1.0e6;
		SetPrivate<FSpaceMMOHeatState>(Person.Combat, TEXT("HeatState"), State);
	}

	void Ready(const FPerson& Person)
	{
		Person.Abilities->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(SpaceMMO::AbilityTags::CooldownVent));
	}

	/** The server's clock to the far side of the flare, and its look at whether it is due. */
	void Blast(UWorld& World, const FPerson& Person)
	{
		World.TimeSeconds += FSpaceMMOVent::FlareSeconds + 0.01;
		Person.Combat->WatchVentForTest();
	}

	/**
	 * Which way, in the world, the middle of a burst's cone points: where the component is turned, and then where the
	 * asset's own module turns it, which is what nobody had read (the bolt's sparks flew along the wall for it).
	 */
	FVector ConeAxis(const UNiagaraComponent& Burst)
	{
		TArray<UObject*> Inside;
		GetObjectsWithOuter(Burst.GetAsset(), Inside, EGetObjectsFlags::IncludeNestedObjects);

		for (const UObject* const Each : Inside)
		{
			if (!Each->GetClass()->GetName().EndsWith(TEXT("_AddVelocity")))
			{
				continue;
			}

			const FStructProperty* const Turn = FindFProperty<FStructProperty>(Each->GetClass(), TEXT("ConeRotation"));
			const FStructProperty* const Least = Turn != nullptr ? FindFProperty<FStructProperty>(Turn->Struct, TEXT("Min")) : nullptr;

			if (Least != nullptr)
			{
				const FRotator3f Turned = *Least->ContainerPtrToValuePtr<FRotator3f>(Turn->ContainerPtrToValuePtr<void>(Each));

				return Burst.GetComponentQuat().RotateVector(FQuat(FRotator(Turned)).RotateVector(FVector::UpVector));
			}
		}

		return FVector::ZeroVector;
	}

	/** Metres along the ground between two places. */
	double Between(const FSystemCoordinate& One, const FSystemCoordinate& Other)
	{
		return (One.Kilometres - Other.Kilometres).Size() * 1000.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOVentRulesTest,
	"SpaceMMO.Vent.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOVentRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("A hundred heat is twice a bolt"), FSpaceMMOVent::Damage(55, 100.0), 110);
	TestEqual(TEXT("Fifty, a bolt"), FSpaceMMOVent::Damage(55, 50.0), 55);
	TestEqual(TEXT("And what it least lets go, still something"), FSpaceMMOVent::Damage(55, FSpaceMMOVent::LeastHeat), 6);
	TestEqual(TEXT("A hundred shoves three metres"), FSpaceMMOVent::Shove(100.0), 3.0, 1e-9);
	TestEqual(TEXT("None, about one"), FSpaceMMOVent::Shove(0.0), 1.05, 1e-9);

	// To a body, not to its feet: 1.8 m tall and 0.4 m round, stood five and a half metres off.
	const FVector Blast(-120.0, 60.0, 0.0013);
	const FVector Foot = FVector(-120.0 + 0.0055, 60.0, 0.0004);
	const FVector Top = FVector(-120.0 + 0.0055, 60.0, 0.0014);
	TestEqual(TEXT("To the nearest of them"), FSpaceMMOVent::MetresTo(Blast, Foot, Top, 0.4), 5.1, 1e-6);
	TestEqual(TEXT("Nothing to somebody in it"), FSpaceMMOVent::MetresTo(Foot, Foot, Top, 0.4), 0.0, 1e-9);

	// The heat, all of it and the lock with it.
	FSpaceMMOHeatRates Rates;
	Rates.PerShot = 8.0f;
	Rates.DrainPerSecond = 20.0f;
	Rates.DrainDelaySeconds = 0.6f;
	Rates.OverheatSeconds = 3.0f;

	const FSpaceMMOHeatState After = FSpaceMMOHeat::Dumped(10.0);
	TestEqual(TEXT("Let go, it is cold"), FSpaceMMOHeat::At(Rates, After, 10.0), 0.0, 1e-9);
	TestFalse(TEXT("And not overheated"), FSpaceMMOHeat::IsOverheated(After, 10.0));

	// The glow: up through the flare to its most at the blast, and gone soon after.
	using SpaceMMO::Rifle::VentGlow;
	TestEqual(TEXT("No glow before"), VentGlow(-1.0, 0.25, 1.0), 0.0);
	TestTrue(TEXT("Rising"), VentGlow(0.1, 0.25, 1.0) > 0.0 && VentGlow(0.2, 0.25, 1.0) > VentGlow(0.1, 0.25, 1.0));
	TestEqual(TEXT("Most at the blast"), VentGlow(0.25, 0.25, 1.0), SpaceMMO::Rifle::VentGlowFull, 1e-6);
	TestTrue(TEXT("Less with less heat"), VentGlow(0.25, 0.25, 0.2) < VentGlow(0.25, 0.25, 1.0) * 0.6);
	TestTrue(TEXT("Gone half a second after"), VentGlow(0.75, 0.25, 1.0) < 0.5);

	// The ring drawn is the blast's reach, with any heat.
	TestEqual(TEXT("The ring ends where the blast does"), ASpaceMMOVentActor::RingMetres(ASpaceMMOVentActor::RingSeconds), FSpaceMMOVent::ReachMetres, 1e-9);
	TestTrue(TEXT("And is under way before"), ASpaceMMOVentActor::RingMetres(0.1) > 1.5 && ASpaceMMOVentActor::RingMetres(0.1) < 4.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOVentBlastsTest,
	"SpaceMMO.Vent.BlastsWhoeverIsInReach",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOVentBlastsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOVentTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	AllowFighting(World);

	// Along one line: an ally and an enemy behind, and in front one enemy close, one at the edge, and one past it.
	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson User = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	const FPerson Near = Join(World, *Planet, Spot.At, Spot.Across, 2.0, EBackendFaction::B, 2);
	const FPerson Edge = Join(World, *Planet, Spot.At, Spot.Across, 5.1, EBackendFaction::B, 3);
	const FPerson Past = Join(World, *Planet, Spot.At, Spot.Across, 6.5, EBackendFaction::B, 4);
	const FPerson Ally = Join(World, *Planet, Spot.At, Spot.Across, -2.0, EBackendFaction::A, 5);
	const FPerson Roller = Join(World, *Planet, Spot.At, Spot.Across, -3.5, EBackendFaction::B, 6);

	for (const FPerson* const Each : {&User, &Near, &Edge, &Past, &Ally, &Roller})
	{
		if (!TestTrue(TEXT("Everyone stands there with abilities"), Each->IsWhole()))
		{
			return false;
		}
	}

	const auto Took = [](const FPerson& Person) { return Plenty - Person.Combat->GetHealth(); };

	TestFalse(TEXT("Without it equipped, it is not used"), User.Combat->UseVentForTest());
	User.Combat->EquipForTest(OnQ);
	TestTrue(TEXT("Equipped, they have it"), User.Combat->AbilityOn(0).bGranted);

	// With next to no heat there is nothing to let go, and nothing is spent on it.
	Heated(User, FSpaceMMOVent::LeastHeat - 1.0);
	TestFalse(TEXT("Cold, it is refused"), User.Combat->UseVentForTest());
	TestEqual(TEXT("And stays ready"), static_cast<double>(User.Combat->AbilityOn(0).SecondsLeft), 0.0, 1e-6);

	// The press: the heat goes at once, and nobody is hurt until the flare is over.
	Heated(User, 100.0);
	TestTrue(TEXT("Hot, it is used"), User.Combat->UseVentForTest());
	TestEqual(TEXT("The heat goes with the press"), static_cast<double>(User.Combat->HeatNow()), 0.0, 1e-3);
	TestEqual(TEXT("It waits sixteen seconds"), static_cast<double>(User.Combat->AbilityOn(0).SecondsLeft), 16.0, 1e-3);
	User.Combat->WatchVentForTest();
	TestTrue(TEXT("In the flare, nothing yet"), User.Combat->IsVentingForTest() && Took(Near) == 0);

	// One of them rolls as it goes: the first of a roll cannot be touched.
	Roller.Pawn->PressDodgeForTest();
	World.TimeSeconds += 0.15;
	Roller.Pawn->StepForTest(0.05);
	TestTrue(TEXT("The roller is untouchable"), Roller.Pawn->IsUntouchable());

	const FSystemCoordinate Stood = Near.Pawn->GetSystemPosition();
	Blast(World, User);

	const int32 Whole = Took(Near);
	AddInfo(FString::Printf(TEXT("At a hundred heat the near one took %d and the one at the edge %d."), Whole, Took(Edge)));
	TestTrue(TEXT("The near one is hurt, as by two bolts"), Whole >= 100);
	TestEqual(TEXT("The one at the edge as much: no falloff in five metres"), Took(Edge), Whole);
	TestEqual(TEXT("The one past it is not"), Took(Past), 0);
	TestEqual(TEXT("Nor the ally"), Took(Ally), 0);
	TestEqual(TEXT("Nor the one rolling"), Took(Roller), 0);
	TestEqual(TEXT("Nor they themselves"), Took(User), 0);
	TestTrue(TEXT("Those hit are shoved, and nobody else"), Near.Pawn->IsShoved() && Edge.Pawn->IsShoved()
		&& !Past.Pawn->IsShoved() && !Ally.Pawn->IsShoved() && !Roller.Pawn->IsShoved() && !User.Pawn->IsShoved());

	User.Combat->WatchVentForTest();
	TestEqual(TEXT("It goes off once"), Took(Near), Whole);

	// Three metres, away.
	const double Was = Between(Near.Pawn->GetSystemPosition(), User.Pawn->GetSystemPosition());
	FCharacterNetState Half;

	for (int32 Frame = 0; Frame < 40; ++Frame)
	{
		World.TimeSeconds += 1.0 / 60.0;
		Near.Pawn->StepForTest(1.0 / 60.0);

		if (Frame == 8)
		{
			Half = Near.Pawn->GetNetStateForTest();
		}
	}

	AddInfo(FString::Printf(TEXT("The near one went %.2f m, from %.2f m away to %.2f."), Between(Stood, Near.Pawn->GetSystemPosition()),
		Was, Between(Near.Pawn->GetSystemPosition(), User.Pawn->GetSystemPosition())));
	TestEqual(TEXT("They are thrown three metres"), Between(Stood, Near.Pawn->GetSystemPosition()), 3.0, 0.1);
	TestEqual(TEXT("Straight away from whoever did it"),
		Between(Near.Pawn->GetSystemPosition(), User.Pawn->GetSystemPosition()) - Was, 3.0, 0.1);
	TestFalse(TEXT("And are free again"), Near.Pawn->IsShoved());

	// What the server sent part-way through it, as the owner's machine takes it: the rest of the same shove, once.
	const FPerson Owner = Join(World, *Planet, Spot.At, Spot.Across, 20.0, EBackendFaction::B, 7);
	TestTrue(TEXT("The server's state carries the shove"), Half.ShoveCentimetres > 0.0f && Half.ShoveSeconds > 0.1f && Half.ShovesStarted == 1);
	Owner.Pawn->TakeNetStateForTest(Half, 1.0 / 60.0);
	TestTrue(TEXT("The owner's machine takes it up"), Owner.Pawn->IsShoved() && Owner.Pawn->GetShovesStarted() == 1);

	for (int32 Frame = 0; Frame < 40; ++Frame)
	{
		Owner.Pawn->StepForTest(1.0 / 60.0);
	}

	TestFalse(TEXT("Carries it to its end"), Owner.Pawn->IsShoved());
	Half.ServerTimeSeconds += 0.01;
	Owner.Pawn->TakeNetStateForTest(Half, 1.0 / 60.0);
	TestFalse(TEXT("And does not begin it again at the server's next word"), Owner.Pawn->IsShoved());

	// Half the heat, half the damage, and a shorter shove.
	Ready(User);
	Near.Pawn->ResumeAt(Stood);
	Heated(User, 50.0);
	const int32 Before = Took(Near);
	TestTrue(TEXT("Used at half heat"), User.Combat->UseVentForTest());
	Blast(World, User);
	TestTrue(*FString::Printf(TEXT("It does half as much (%d)"), Took(Near) - Before), FMath::Abs((Took(Near) - Before) - Whole * 0.5) <= 1.0);
	Near.Pawn->StepForTest(1.0 / 60.0);
	TestEqual(TEXT("And shoves two metres"), static_cast<double>(Near.Pawn->GetNetStateForTest().ShoveCentimetres), 202.5, 0.1);

	// Overheated, it may be used, counts as full, and ends the lock.
	Ready(User);
	Near.Pawn->ResumeAt(Stood);
	FSpaceMMOHeatState Locked;
	Locked.LockedUntilSeconds = World.TimeSeconds + 1000.0;
	SetPrivate<FSpaceMMOHeatState>(User.Combat, TEXT("HeatState"), Locked);
	TestTrue(TEXT("Overheated"), User.Combat->IsOverheatedNow());
	const int32 Then = Took(Near);
	TestTrue(TEXT("It may be used"), User.Combat->UseVentForTest());
	TestFalse(TEXT("Which ends the overheat"), User.Combat->IsOverheatedNow());
	Blast(World, User);
	TestEqual(TEXT("And it does what a hundred does"), Took(Near) - Then, Whole);

	// Behind a wall, nobody is reached.
	Ready(User);
	Near.Pawn->ResumeAt(Stood);
	Heated(User, 100.0);

	const USpaceMMORenderOriginSubsystem* const Origin = World.GetSubsystem<USpaceMMORenderOriginSubsystem>();
	const FVector From = Chest(*User.Pawn);
	const FVector Line = (Chest(*Near.Pawn) - From).GetSafeNormal(1e-24);

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AStaticMeshActor* const Wall = World.SpawnActor<AStaticMeshActor>(
		Origin->ToWorldLocation(FSystemCoordinate(From + Line * 1.0 / 1000.0)), FRotationMatrix::MakeFromX(-Line).Rotator(), Spawn);

	UStaticMeshComponent* const Mesh = Wall->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Wall->SetActorScale3D(FVector(0.2, 3.0, 3.0));

	const int32 Covered = Took(Near);
	TestTrue(TEXT("Used behind a wall"), User.Combat->UseVentForTest());
	Blast(World, User);
	TestEqual(TEXT("It does not go through it"), Took(Near), Covered);
	Wall->Destroy();

	// One it kills is not thrown about.
	Ready(User);
	Heated(User, 100.0);
	SetPrivate<int32>(Near.Combat, TEXT("StoredHealth"), 10);
	const int32 Shoves = Near.Pawn->GetShovesStarted();
	TestTrue(TEXT("Used on somebody nearly dead"), User.Combat->UseVentForTest());
	Blast(World, User);
	TestTrue(TEXT("It kills them"), Near.Combat->IsDeadForTest());
	TestEqual(TEXT("And does not shove the dead"), static_cast<int32>(Near.Pawn->GetShovesStarted()), Shoves);

	// And killed while it flared, its user's goes nowhere.
	Ready(User);
	Heated(User, 100.0);
	const int32 EdgeTook = Took(Edge);
	Edge.Pawn->ResumeAt(Stood);
	TestTrue(TEXT("Used again"), User.Combat->UseVentForTest());
	SetPrivate<bool>(User.Combat, TEXT("bDead"), true);
	Blast(World, User);
	TestFalse(TEXT("Dead before the blast, there is none"), User.Combat->IsVentingForTest());
	TestEqual(TEXT("And nobody is hurt by it"), Took(Edge), EdgeTook);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOVentShovesACreatureTest,
	"SpaceMMO.Vent.ShovesACreature",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOVentShovesACreatureTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOVentTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	const FSpot Spot = OnThePlanet(*Planet);
	const double Radius = Planet->GetPlanetConfig().RadiusKilometres * 1000.0;
	const FPerson User = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	ASpaceMMOCreatureActor* const Predator = Beast(World, *Planet, Spot, 4.0);

	if (!TestTrue(TEXT("The user stands there"), User.IsWhole()) || !TestNotNull(TEXT("And a Predator"), Predator))
	{
		return false;
	}

	User.Combat->EquipForTest(OnQ);
	Heated(User, 100.0);

	const FVector Stood = Predator->GetDirection();
	const FVector Me = (User.Pawn->GetSystemPosition().Kilometres - Planet->GetPlanetConfig().Centre.Kilometres).GetSafeNormal();
	const double Was = FCreatureBrain::GroundMetres(Me, Stood, Radius);

	TestTrue(TEXT("Vent is used on it"), User.Combat->UseVentForTest());
	Blast(World, User);

	const int32 Took = Plenty - Predator->GetHealth();
	TestTrue(*FString::Printf(TEXT("It is hurt (%d)"), Took), Took >= 100);
	TestTrue(TEXT("And shoved"), Predator->IsShoved());

	// Angry now, and close: left to itself it would come straight at them, not go back.
	for (int32 Frame = 0; Frame < 30 && Predator->IsShoved(); ++Frame)
	{
		World.TimeSeconds += 1.0 / 60.0;
		Predator->Tick(1.0f / 60.0f);
		TestTrue(TEXT("It does not walk while it is thrown"), Predator->GetGait() == ECreatureGait::Still);
	}

	const double Now = FCreatureBrain::GroundMetres(Me, Predator->GetDirection(), Radius);
	AddInfo(FString::Printf(TEXT("It went from %.2f m away to %.2f."), Was, Now));
	TestFalse(TEXT("It comes to rest"), Predator->IsShoved());
	TestEqual(TEXT("Three metres"), FCreatureBrain::GroundMetres(Stood, Predator->GetDirection(), Radius), 3.0, 0.05);
	TestEqual(TEXT("Straight away"), Now - Was, 3.0, 0.05);

	// And then it comes.
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		World.TimeSeconds += 1.0 / 60.0;
		Predator->Tick(1.0f / 60.0f);
	}

	TestTrue(TEXT("And comes back at them"), FCreatureBrain::GroundMetres(Me, Predator->GetDirection(), Radius) < Now - 1.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOVentLookTest,
	"SpaceMMO.Vent.AsDrawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOVentLookTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOVentTests;

	// What it loads, read from the assets and not from the builder's word.
	const UMaterial* const RingLook = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_VentRing.M_VentRing"));

	if (TestNotNull(TEXT("The ring's material exists"), RingLook))
	{
		TestEqual(TEXT("It is a decal"), RingLook->MaterialDomain.GetValue(), MD_DeferredDecal);

		for (const TCHAR* const Name : {TEXT("Radius"), TEXT("Edge"), TEXT("Ground")})
		{
			float Value = -1.0f;
			TestTrue(*FString::Printf(TEXT("It has %s, which the game drives"), Name),
				RingLook->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), Value));
		}
	}

	const UMaterial* const PuffLook = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_VentPuff.M_VentPuff"));

	if (TestNotNull(TEXT("The dust's material exists"), PuffLook))
	{
		TestTrue(TEXT("It is lit, so dark at night as the ground is"), PuffLook->GetShadingModels().HasShadingModel(MSM_DefaultLit));
		TestTrue(TEXT("And may be drawn on Niagara sprites"), PuffLook->bUsedWithNiagaraSprites != 0);
	}

	for (const TCHAR* const Path : {TEXT("/Game/Weapons/LaserRifle/FX/NS_VentDust.NS_VentDust"),
		TEXT("/Game/Weapons/LaserRifle/FX/NS_VentJets.NS_VentJets"), TEXT("/Game/Weapons/LaserRifle/FX/NS_VentSteam.NS_VentSteam")})
	{
		const UNiagaraSystem* const System = LoadObject<UNiagaraSystem>(nullptr, Path);

		if (TestNotNull(*FString::Printf(TEXT("%s exists"), Path), System))
		{
			TestTrue(*FString::Printf(TEXT("%s takes the heat let go from the game"), Path),
				System->GetExposedParameters().IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Tint"))) != INDEX_NONE);
		}
	}

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson User = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);

	if (!TestTrue(TEXT("The user stands there"), User.IsWhole()))
	{
		return false;
	}

	// The staggers, on the skeleton the bodies have: one that is not would play nothing.
	for (const FSoftObjectPath& Path : {User.Pawn->GetShovedBackClip(), User.Pawn->GetShovedForwardClip()})
	{
		const UAnimSequence* const Clip = Cast<UAnimSequence>(Path.TryLoad());

		if (TestNotNull(*FString::Printf(TEXT("The stagger %s loads"), *Path.ToString()), Clip))
		{
			const USkeleton* const Bodies = Cast<UAnimSequence>(User.Pawn->GetDodgeRollClip().TryLoad())->GetSkeleton();

			TestEqual(TEXT("On the bodies' skeleton"), static_cast<const USkeleton*>(Clip->GetSkeleton()), Bodies);

			// Laid over whatever they were doing, so the rifle stays in their hands: the difference from a standing pose,
			// which must be on the same skeleton or it is the difference from something else.
			AddInfo(FString::Printf(TEXT("%s: additive type %d, against %s."), *Clip->GetName(),
				static_cast<int32>(Clip->AdditiveAnimType.GetValue()), *GetPathNameSafe(Clip->RefPoseSeq)));
			TestTrue(TEXT("It is added to what the body is doing"), Clip->IsValidAdditive());
			TestTrue(TEXT("As a difference from a pose of theirs"), Clip->RefPoseSeq == nullptr || Clip->RefPoseSeq->GetSkeleton() == Bodies);
		}
	}

	User.Combat->EquipForTest(OnQ);

	const auto Look = [&World]() -> ASpaceMMOVentActor*
	{
		for (TActorIterator<ASpaceMMOVentActor> It(&World); It; ++It)
		{
			if (!It->IsActorBeingDestroyed())
			{
				return *It;
			}
		}

		return nullptr;
	};

	const auto Run = [&World](ASpaceMMOVentActor& Actor, const double Seconds)
	{
		for (double Done = 0.0; Done < Seconds && !Actor.IsActorBeingDestroyed(); Done += 0.01)
		{
			World.TimeSeconds += 0.01;
			Actor.Tick(0.01f);
		}
	};

	Heated(User, 100.0);
	TestTrue(TEXT("It is used"), User.Combat->UseVentForTest());

	ASpaceMMOVentActor* const Drawn = Look();

	if (!TestNotNull(TEXT("Its user sees it on the press"), Drawn))
	{
		return false;
	}

	TestEqual(TEXT("With all its heat"), Drawn->GetHeat(), 1.0f);
	TestEqual(TEXT("And the arc still full"), static_cast<double>(User.Combat->HeatShown()), 100.0, 1e-3);

	Run(*Drawn, 0.2);
	TestFalse(TEXT("No blast in the flare"), Drawn->HasBlasted());
	TestTrue(TEXT("The shroud lights what is near"), Drawn->GetLight()->IsVisible() && Drawn->GetLight()->Intensity > 5.0f);

	TestFalse(TEXT("What is drawn on the ground is not drawn on them"), User.Pawn->GetBodyMesh()->bReceivesDecals);

	// They walk on: it goes off where they are, not where they pressed.
	const FSystemCoordinate There(User.Pawn->GetSystemPosition().Kilometres + Spot.Across * 1.0 / 1000.0);
	User.Pawn->ResumeAt(There);
	Run(*Drawn, 0.1);

	TestTrue(TEXT("Then the blast"), Drawn->HasBlasted());
	TestTrue(TEXT("Where they stand by then"), Between(Drawn->GetBlastPosition(), User.Pawn->GetSystemPosition()) < 0.01);

	if (TestNotNull(TEXT("With its ring"), Drawn->GetRing()) && TestNotNull(TEXT("And its dust"), Drawn->GetDust()))
	{
		const FVector Up = User.Pawn->GetSurfaceNormal();
		TestTrue(TEXT("The ring looks into the ground"), FVector::DotProduct(Drawn->GetRing()->GetForwardVector(), -Up) > 0.999);
		TestTrue(TEXT("The dust goes out level: round the planet's up"), FVector::DotProduct(ConeAxis(*Drawn->GetDust()), Up) > 0.999);
		TestTrue(TEXT("The ring's box holds the whole reach"), Drawn->GetRing()->DecalSize.Y >= FSpaceMMOVent::ReachMetres * 100.0
			&& Drawn->GetRing()->DecalSize.Z >= FSpaceMMOVent::ReachMetres * 100.0);

		// What the material is told: the hot edge, in shares of that box, at the blast's reach when it has got there.
		Run(*Drawn, ASpaceMMOVentActor::RingSeconds);

		const UMaterialInstanceDynamic* const Told = Cast<UMaterialInstanceDynamic>(Drawn->GetRing()->GetDecalMaterial());
		float Radius = 0.0f;

		if (TestNotNull(TEXT("The ring's material is its own"), Told))
		{
			Told->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Radius")), Radius);
			TestEqual(TEXT("The hot edge runs to five metres"), Radius * Drawn->GetRing()->DecalSize.Y / 100.0, 5.0, 0.02);
		}
	}

	Run(*Drawn, 3.0);
	TestTrue(TEXT("And it cleans itself up"), Drawn->IsActorBeingDestroyed());

	// Killed in the flare: no blast, here as on the server.
	Ready(User);
	Heated(User, 60.0);
	TestTrue(TEXT("Used again"), User.Combat->UseVentForTest());

	if (ASpaceMMOVentActor* const Second = Look(); TestNotNull(TEXT("Drawn again"), Second))
	{
		Run(*Second, 0.1);
		SetPrivate<bool>(User.Combat, TEXT("bDead"), true);
		Run(*Second, 0.3);
		TestTrue(TEXT("Dead, it is called off"), !Second->HasBlasted() && Second->IsActorBeingDestroyed());
		SetPrivate<bool>(User.Combat, TEXT("bDead"), false);
	}

	// Refused by the server: gone from its user's screen, which alone had it.
	Ready(User);
	Heated(User, 60.0);
	TestTrue(TEXT("And again"), User.Combat->UseVentForTest());

	if (const ASpaceMMOVentActor* const Third = Look(); TestNotNull(TEXT("Drawn a third time"), Third))
	{
		User.Combat->AbilityRejected(TEXT("Vent"), User.Combat->GetVentShotForTest());
		TestTrue(TEXT("Refused, it is gone"), Third->IsActorBeingDestroyed());
		TestEqual(TEXT("And the arc says what there is"), static_cast<double>(User.Combat->HeatShown()), User.Combat->HeatNow(), 1e-3);
	}

	return true;
}

/* The bolt's sparks and dust where it lands, which are made of the same template. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOBoltBurstsFlyOffTest,
	"SpaceMMO.ShotEffects.BurstsFlyOffWhatTheyHit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOBoltBurstsFlyOffTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOVentTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FSpot Spot = OnThePlanet(*Planet);
	const FVector Up = (Spot.At - Planet->GetPlanetConfig().Centre.Kilometres).GetSafeNormal();

	// Not the planet's up: a wall, leaning.
	const FVector Facing = (Up * 0.3 - Spot.Across).GetSafeNormal();

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ASpaceMMOBoltActor* const Bolt = Scoped.World->SpawnActor<ASpaceMMOBoltActor>(Spawn);
	Bolt->Launch(FSystemCoordinate(Spot.At + (Up * 1.5 - Spot.Across * 10.0) / 1000.0), FSystemCoordinate(Spot.At),
		ESpaceMMOBoltEnd::Ground, Facing, Up);

	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		Scoped.World->TimeSeconds += 1.0 / 60.0;
		Bolt->Tick(1.0f / 60.0f);
	}

	TInlineComponentArray<UNiagaraComponent*> Bursts(Bolt);
	TestTrue(*FString::Printf(TEXT("It bursts where it lands (%d)"), Bursts.Num()), Bursts.Num() > 0);

	for (const UNiagaraComponent* const Burst : Bursts)
	{
		TestTrue(*FString::Printf(TEXT("%s flies off the surface"), *GetNameSafe(Burst->GetAsset())),
			FVector::DotProduct(ConeAxis(*Burst), Facing) > 0.999);
	}

	return true;
}

#endif
