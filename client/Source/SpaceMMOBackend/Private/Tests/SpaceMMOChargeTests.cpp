#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCharge.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOShot.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 232, piece 2: the heavy attack. The rule alone, as the game server decides by it and the owner draws by it; and
 * the pierce, against people stood in a test world's own planet, since that is where the trace that used to stop at
 * the first person was reworked.
 */
namespace SpaceMMOChargeTests
{
	/** The Laser Rifle's, as data/items has them on 17 December. */
	FSpaceMMOHeavyRates Rifle()
	{
		FSpaceMMOHeavyRates Rates;
		Rates.ChargeSeconds = 1.5f;
		Rates.DamagePercent = 300;
		Rates.Heat = 25.0f;
		Rates.Pierces = 1;

		return Rates;
	}

	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOChargeTest"));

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

		const ASpaceMMOPlanetActor* Planet() const
		{
			for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
			{
				return *It;
			}

			return nullptr;
		}
	};

	template <typename T>
	void SetPrivate(USpaceMMOCombatComponent* Combat, const TCHAR* Name, const T& Value)
	{
		FProperty* const Property = FindFProperty<FProperty>(USpaceMMOCombatComponent::StaticClass(), Name);

		check(Property != nullptr && Property->GetElementSize() == sizeof(T));

		*Property->ContainerPtrToValuePtr<T>(Combat) = Value;
	}

	/** Somebody standing on the planet, Metres along the ground from the spot, on a side, with a 150 m weapon. */
	ASpaceMMOCharacterPawn* Stand(UWorld& World, const ASpaceMMOPlanetActor& Planet, const FVector& Spot,
		const FVector& Across, const double Metres, const EBackendFaction Side)
	{
		ASpaceMMOCharacterPawn* const Pawn = World.SpawnActorDeferred<ASpaceMMOCharacterPawn>(
			ASpaceMMOCharacterPawn::StaticClass(), FTransform::Identity, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

		if (Pawn == nullptr)
		{
			return nullptr;
		}

		Pawn->FinishSpawning(FTransform::Identity);

		// The server adds it and the API fills it; here, by hand.
		USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Pawn, TEXT("Combat"));
		Combat->RegisterComponent();
		SetPrivate<EBackendFaction>(Combat, TEXT("Faction"), Side);
		SetPrivate<int32>(Combat, TEXT("WeaponRangeMetres"), 150);

		// Begun by hand: a world with no game mode begins play for nobody.
		Pawn->DispatchBeginPlay();
		Pawn->SetBodyRace(0);

		// Round the planet from its centre, which need not be the system's origin.
		const FVector Centre = Planet.GetPlanetConfig().Centre.Kilometres;
		const FVector Direction = (Spot - Centre + Across * Metres / 1000.0).GetSafeNormal();
		Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), Direction));

		return Pawn;
	}

	/** Where the muzzle of somebody standing there is: the chest height every shot starts from. */
	FVector Chest(const ASpaceMMOCharacterPawn& Pawn)
	{
		return Pawn.GetSystemPosition().Kilometres + Pawn.GetSurfaceNormal().GetSafeNormal()
			* (Pawn.GetBodyHeightCentimetres() / 100.0 * SpaceMMO::Shot::MuzzleHeightFraction) / 1000.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOChargeRuleTest,
	"SpaceMMO.Charge.Rule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOChargeRuleTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOChargeTests;

	const FSpaceMMOHeavyRates Rates = Rifle();

	// What counts as charged: from the press, unless the weapon was not ready yet.
	TestEqual(TEXT("Ready already: from the press"), FSpaceMMOCharge::ChargedSeconds(10.0, -1.0, 11.0), 1.0, 1e-9);
	TestEqual(TEXT("Pressed in the cooldown: from its end"), FSpaceMMOCharge::ChargedSeconds(10.0, 10.4, 11.0), 0.6, 1e-9);
	TestEqual(TEXT("Not ready yet: nothing"), FSpaceMMOCharge::ChargedSeconds(10.0, 12.0, 11.0), 0.0, 1e-9);

	// How full.
	TestEqual(TEXT("Nothing at nothing"), FSpaceMMOCharge::Fraction(Rates, 0.0), 0.0, 1e-9);
	TestEqual(TEXT("Half at 0.75 s"), FSpaceMMOCharge::Fraction(Rates, 0.75), 0.5, 1e-9);
	TestEqual(TEXT("Full at 1.5 s"), FSpaceMMOCharge::Fraction(Rates, 1.5), 1.0, 1e-9);
	TestEqual(TEXT("And no fuller for holding on"), FSpaceMMOCharge::Fraction(Rates, 4.0), 1.0, 1e-9);
	TestTrue(TEXT("1.45 s is not full on the owner's screen"), FSpaceMMOCharge::Fraction(Rates, 1.45) < 1.0);
	TestEqual(TEXT("but is on the server, within its tolerance"),
		FSpaceMMOCharge::Fraction(Rates, 1.45, FSpaceMMOCharge::FullToleranceSeconds), 1.0, 1e-9);
	TestEqual(TEXT("1.35 s is not, even there"),
		FSpaceMMOCharge::Fraction(Rates, 1.35, FSpaceMMOCharge::FullToleranceSeconds), 0.9, 1e-9);
	TestEqual(TEXT("A weapon without a heavy attack never charges"),
		FSpaceMMOCharge::Fraction(FSpaceMMOHeavyRates(), 3.0, FSpaceMMOCharge::FullToleranceSeconds), 0.0, 1e-9);

	// What it does: a bolt's at nothing, the draft's at full, evenly between.
	TestEqual(TEXT("Damage at nothing is a bolt's"), FSpaceMMOCharge::Damage(55, Rates, 0.0), 55);
	TestEqual(TEXT("At half, twice a bolt's"), FSpaceMMOCharge::Damage(55, Rates, 0.5), 110);
	TestEqual(TEXT("At full, three bolts'"), FSpaceMMOCharge::Damage(55, Rates, 1.0), 165);
	TestEqual(TEXT("Heat at nothing is a bolt's"), FSpaceMMOCharge::Heat(8.0, Rates, 0.0), 8.0, 1e-9);
	TestEqual(TEXT("At half, between"), FSpaceMMOCharge::Heat(8.0, Rates, 0.5), 16.5, 1e-9);
	TestEqual(TEXT("At full, the full charge's"), FSpaceMMOCharge::Heat(8.0, Rates, 1.0), 25.0, 1e-9);
	TestEqual(TEXT("No pierce short of full"), FSpaceMMOCharge::Pierces(Rates, 0.999), 0);
	TestEqual(TEXT("One at full"), FSpaceMMOCharge::Pierces(Rates, 1.0), 1);

	// The trade, which counting from the weapon being ready is for: charging never beats tapping for damage over
	// time. A bolt each 0.5 s cooldown is 110 a second; a charge of t seconds takes the cooldown and then t.
	for (double Held = FSpaceMMOCharge::TapSeconds; Held <= 1.5; Held += 0.05)
	{
		const int32 Damage = FSpaceMMOCharge::Damage(55, Rates, FSpaceMMOCharge::Fraction(Rates, Held));
		const double PerSecond = Damage / (0.5 + Held);

		if (!TestTrue(*FString::Printf(TEXT("Charged %.2f s: %.1f a second, under tapping's 110"), Held, PerSecond),
			PerSecond < 110.0))
		{
			break;
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOChargePierceTest,
	"SpaceMMO.Charge.PierceReachesTheNextInLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOChargePierceTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOChargeTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FVector Up = FVector(0.3, 1.0, 0.2).GetSafeNormal();

	// A spot on the ground: SurfacePosition takes a direction from the planet's centre.
	const FVector Spot = FPlanetTerrain::SurfacePosition(Planet->GetPlanetConfig(), Planet->GetTerrainConfig(), Up).Kilometres;
	const FVector Across = FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal();

	ASpaceMMOCharacterPawn* const Shooter = Stand(*Scoped.World, *Planet, Spot, Across, 0.0, EBackendFaction::A);
	ASpaceMMOCharacterPawn* const Near = Stand(*Scoped.World, *Planet, Spot, Across, 5.0, EBackendFaction::B);
	ASpaceMMOCharacterPawn* const Far = Stand(*Scoped.World, *Planet, Spot, Across, 10.0, EBackendFaction::B);

	if (!TestNotNull(TEXT("The shooter"), Shooter) || !TestNotNull(TEXT("The near one"), Near)
		|| !TestNotNull(TEXT("The far one"), Far))
	{
		return false;
	}

	const USpaceMMOCombatComponent* const Combat = Shooter->FindComponentByClass<USpaceMMOCombatComponent>();

	// Stood where meant, give or take the ground's relief: the wall below goes between them, at 7.5 m.
	const double NearMetres = FVector::Distance(Chest(*Near), Chest(*Shooter)) * 1000.0;
	const double FarMetres = FVector::Distance(Chest(*Far), Chest(*Shooter)) * 1000.0;

	TestTrue(*FString::Printf(TEXT("The near one 5 m off (%.2f)"), NearMetres), FMath::IsNearlyEqual(NearMetres, 5.0, 0.5));
	TestTrue(*FString::Printf(TEXT("The far one 10 m off (%.2f)"), FarMetres), FMath::IsNearlyEqual(FarMetres, 10.0, 0.5));

	// At the far one's chest, through the near one's.
	const FVector Aim = Chest(*Far);

	const TArray<const UObject*> Bolt = Combat->ReachedForTest(Aim, 0);
	const TArray<const UObject*> Beam = Combat->ReachedForTest(Aim, 1);

	AddInfo(FString::Printf(TEXT("A bolt reached %d; a full charge %d."), Bolt.Num(), Beam.Num()));

	TestTrue(TEXT("A bolt stops in the near one"), Bolt.Num() == 1 && Bolt[0] == Near);
	TestTrue(TEXT("A full charge goes through the near one to the far one"),
		Beam.Num() == 2 && Beam[0] == Near && Beam[1] == Far);
	TestEqual(TEXT("And a second pierce finds nobody more"), Combat->ReachedForTest(Aim, 2).Num(), 2);

	// Cover between the two: the beam goes through people, not walls.
	{
		const USpaceMMORenderOriginSubsystem* const Origin = Scoped.World->GetSubsystem<USpaceMMORenderOriginSubsystem>();

		if (!TestNotNull(TEXT("The world has a render origin"), Origin))
		{
			return false;
		}

		const FVector Line = (Aim - Chest(*Shooter)).GetSafeNormal();
		const FVector BlockAt = Origin->ToWorldLocation(FSystemCoordinate(Chest(*Shooter) + Line * 7.5 / 1000.0));

		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		AStaticMeshActor* const Block = Scoped.World->SpawnActor<AStaticMeshActor>(
			BlockAt, FRotationMatrix::MakeFromX(-Line).Rotator(), Spawn);

		UStaticMeshComponent* const Mesh = Block->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));

		const TArray<const UObject*> Walled = Combat->ReachedForTest(Aim, 1);

		ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Air;
		const double Clear = Combat->ClearDistanceMetres(Chest(*Shooter), Line, 150.0, &StoppedBy);

		AddInfo(FString::Printf(TEXT("With the wall: reached %d; the line is clear %.2f m, stopped by %s; near %.2f m, far %.2f m."),
			Walled.Num(), Clear, LexToString(StoppedBy), FVector::Distance(Chest(*Near), Chest(*Shooter)) * 1000.0,
			FVector::Distance(Chest(*Far), Chest(*Shooter)) * 1000.0));

		TestTrue(TEXT("With a wall between them, a full charge stops after the near one"),
			Walled.Num() == 1 && Walled[0] == Near);
	}

	return true;
}

/*
 * Task 232: the charge others see, and a dodge ending it. The tell as a rule, and then the game server's own record of a
 * press, on a body in a test world: begun by the press's message, ended by the body's dodge or its death without any
 * word from the owner, since the server steps the dodge itself.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOChargeOthersSeeItAndADodgeEndsItTest,
	"SpaceMMO.Charge.OthersSeeItAndADodgeEndsIt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOChargeOthersSeeItAndADodgeEndsItTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOChargeTests;

	const FSpaceMMOHeavyRates Rates = Rifle();

	// Pressed at 10 with the weapon ready since 9.
	const FSpaceMMOChargeTell Tell = FSpaceMMOCharge::Tell(Rates, 10.0, 9.0);

	TestTrue(TEXT("A press on a weapon with a heavy attack is a charge to show"), Tell.IsCharging());
	TestTrue(TEXT("Within a tap's length nobody sees it"), FSpaceMMOCharge::TellFraction(Tell, 10.19) < 0.0);
	TestEqual(TEXT("Half way is half"), FSpaceMMOCharge::TellFraction(Tell, 10.75), 0.5, 1e-9);
	TestEqual(TEXT("Full at the charge time"), FSpaceMMOCharge::TellFraction(Tell, 11.5), 1.0, 1e-9);
	TestEqual(TEXT("And held there"), FSpaceMMOCharge::TellFraction(Tell, 30.0), 1.0, 1e-9);

	// Pressed during a cooldown ending at 12: seen, but empty, until it counts.
	const FSpaceMMOChargeTell Waiting = FSpaceMMOCharge::Tell(Rates, 10.0, 12.0);
	TestEqual(TEXT("Held through a cooldown, it shows nothing charged"), FSpaceMMOCharge::TellFraction(Waiting, 11.0), 0.0, 1e-9);
	TestEqual(TEXT("And charges from the cooldown's end, as the server counts it"), FSpaceMMOCharge::TellFraction(Waiting, 12.75), 0.5, 1e-9);

	TestFalse(TEXT("A weapon without a heavy attack shows no charge"), FSpaceMMOCharge::Tell(FSpaceMMOHeavyRates(), 10.0, 9.0).IsCharging());
	TestTrue(TEXT("Nor does no record at all"), FSpaceMMOCharge::TellFraction(FSpaceMMOChargeTell(), 10.0) < 0.0);

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FVector Up = FVector(0.3, 1.0, 0.2).GetSafeNormal();
	const FVector Spot = FPlanetTerrain::SurfacePosition(Planet->GetPlanetConfig(), Planet->GetTerrainConfig(), Up).Kilometres;
	ASpaceMMOCharacterPawn* const Pawn = Stand(*Scoped.World, *Planet, Spot, FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal(),
		0.0, EBackendFaction::A);
	USpaceMMOCombatComponent* const Combat = Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

	if (!TestNotNull(TEXT("Somebody stands there to charge"), Combat))
	{
		return false;
	}

	SetPrivate<FSpaceMMOHeavyRates>(Combat, TEXT("HeavyRates"), Rates);

	Combat->BeginChargeForTest();
	Combat->WatchChargeForTest();
	TestTrue(TEXT("The press's message begins a charge on the server"), Combat->IsChargingOnServerForTest());
	TestTrue(TEXT("And a record of it to send everyone"), Combat->GetChargeTellForTest().IsCharging());

	Pawn->CountDodgeForTest();
	Combat->WatchChargeForTest();
	TestFalse(TEXT("A dodge ends it on the server"), Combat->IsChargingOnServerForTest());
	TestFalse(TEXT("And everyone stops seeing it"), Combat->GetChargeTellForTest().IsCharging());

	// A dodge before the press is no part of it.
	Combat->BeginChargeForTest();
	Combat->WatchChargeForTest();
	TestTrue(TEXT("A press after the dodge charges"), Combat->IsChargingOnServerForTest());

	SetPrivate<bool>(Combat, TEXT("bDead"), true);
	Combat->WatchChargeForTest();
	TestFalse(TEXT("Dying ends it"), Combat->IsChargingOnServerForTest());
	TestFalse(TEXT("And everyone stops seeing it then too"), Combat->GetChargeTellForTest().IsCharging());

	return true;
}

#endif
