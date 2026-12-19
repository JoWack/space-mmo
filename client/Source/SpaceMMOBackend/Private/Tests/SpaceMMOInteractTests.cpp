#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/InputSettings.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOBoarding.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOInteract.h"
#include "SpaceMMOShipPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

// Task 231: E is the one interact key on foot, and the nearest thing in reach is what it works.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOInteractNearestWinsTest,
	"SpaceMMO.Interact.TheNearestThingInReachWins",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOInteractNearestWinsTest::RunTest(const FString& Parameters)
{
	constexpr double None = FSpaceMMOInteract::NotInReach;
	using E = ESpaceMMOInteraction;

	TestEqual(TEXT("Nothing in reach"), FSpaceMMOInteract::Choose(None, None, None), E::Nothing);
	TestEqual(TEXT("Only a ship"), FSpaceMMOInteract::Choose(None, None, 12.0), E::Ship);
	TestEqual(TEXT("Only a deposit"), FSpaceMMOInteract::Choose(None, 6.0, None), E::Deposit);
	TestEqual(TEXT("Only a crate"), FSpaceMMOInteract::Choose(3.0, None, None), E::Crate);

	// Standing at a rock with the ship parked behind: the rock.
	TestEqual(TEXT("A deposit nearer than the ship"), FSpaceMMOInteract::Choose(None, 2.0, 9.0), E::Deposit);
	// Walked back to the ship, the rock still in its 8 m: the ship.
	TestEqual(TEXT("The ship nearer than a deposit"), FSpaceMMOInteract::Choose(None, 7.5, 4.0), E::Ship);
	TestEqual(TEXT("A crate nearer than the ship"), FSpaceMMOInteract::Choose(1.0, None, 6.0), E::Crate);
	TestEqual(TEXT("The ship nearer than a crate"), FSpaceMMOInteract::Choose(4.5, None, 3.0), E::Ship);
	TestEqual(TEXT("All three, the deposit nearest"), FSpaceMMOInteract::Choose(4.0, 1.0, 5.0), E::Deposit);

	// Ties go to the smaller thing: crate, then deposit, then ship.
	TestEqual(TEXT("Crate and deposit tied"), FSpaceMMOInteract::Choose(3.0, 3.0, None), E::Crate);
	TestEqual(TEXT("Deposit and ship tied"), FSpaceMMOInteract::Choose(None, 5.0, 5.0), E::Deposit);
	TestEqual(TEXT("At zero metres it is still in reach"), FSpaceMMOInteract::Choose(None, None, 0.0), E::Ship);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOInteractKeysTest,
	"SpaceMMO.Interact.KeysAsBound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOInteractKeysTest::RunTest(const FString& Parameters)
{
	// Read from the project's real input settings, not built by hand: two actions on one key both fire, and a press
	// that gathers and boards at once is the fault this guards.
	const UInputSettings* Settings = GetDefault<UInputSettings>();

	if (!TestNotNull(TEXT("Input settings"), Settings))
	{
		return false;
	}

	auto ActionsOn = [Settings](const FKey& Key)
	{
		TArray<FString> Names;

		for (const FInputActionKeyMapping& Mapping : Settings->GetActionMappings())
		{
			if (Mapping.Key == Key && !Mapping.bShift && !Mapping.bCtrl && !Mapping.bAlt && !Mapping.bCmd)
			{
				Names.AddUnique(Mapping.ActionName.ToString());
			}
		}

		Names.Sort();

		return FString::Join(Names, TEXT(", "));
	};

	TestEqual(TEXT("E's actions"), ActionsOn(EKeys::E), FString(TEXT("Interact")));
	TestEqual(TEXT("Q's actions: the first ability, where a ship rolls by an axis of its own"), ActionsOn(EKeys::Q), FString(TEXT("Ability1")));
	TestEqual(TEXT("R's: the second"), ActionsOn(EKeys::R), FString(TEXT("Ability2")));
	TestEqual(TEXT("F's: the third, and leaving a ship, where E rolls it and nobody has abilities"), ActionsOn(EKeys::F), FString(TEXT("Ability3, Disembark")));

	// One array each: GetActionMappingByName adds to what it is given, so a shared one counted Board's under Gather.
	TArray<FInputActionKeyMapping> Board;
	Settings->GetActionMappingByName(TEXT("Board"), Board);
	TestEqual(TEXT("No Board action left"), Board.Num(), 0);

	TArray<FInputActionKeyMapping> Gather;
	Settings->GetActionMappingByName(TEXT("Gather"), Gather);
	TestEqual(TEXT("No Gather action left"), Gather.Num(), 0);

	return true;
}

namespace
{
	/** A game world for one test, torn down however the test leaves: the rifle tests' arrangement. */
	struct FScopedInteractWorld
	{
		UWorld* World = nullptr;

		FScopedInteractWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOInteractTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FScopedInteractWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOInteractShipInReachTest,
	"SpaceMMO.Interact.AShipInReachTakesE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOInteractShipInReachTest::RunTest(const FString& Parameters)
{
	FScopedInteractWorld Scope;

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ASpaceMMOCharacterPawn* const Character = Scope.World->SpawnActor<ASpaceMMOCharacterPawn>(Spawn);
	ASpaceMMOShipPawn* const Ship = Scope.World->SpawnActor<ASpaceMMOShipPawn>(Spawn);

	if (!TestNotNull(TEXT("Character"), Character) || !TestNotNull(TEXT("Ship"), Ship))
	{
		return false;
	}

	// Positions in system space, the measure the server's ServerEmbark uses. Nothing else is in this world: no crate,
	// no deposit, no gathering or loot component.
	const FVector Here(5000.0, 0.0, 0.0);
	const double Range = FBoarding::DefaultBoardingRangeKilometres;
	Character->SetSystemPosition(FSystemCoordinate(Here));

	Ship->SetSystemPosition(FSystemCoordinate(Here + FVector(0.0, Range * 0.6, 0.0)));

	double Metres = 0.0;
	TestEqual(TEXT("The ship in reach is found"), FSpaceMMOInteract::ShipInReach(Character, &Metres),
		static_cast<const ASpaceMMOShipPawn*>(Ship));
	TestEqual(TEXT("At its distance, in metres"), Metres, Range * 0.6 * 1000.0, 0.01);
	TestEqual(TEXT("E boards it"), FSpaceMMOInteract::ForPawn(Character), ESpaceMMOInteraction::Ship);

	Ship->SetSystemPosition(FSystemCoordinate(Here + FVector(0.0, Range * 1.4, 0.0)));

	TestNull(TEXT("Out of reach"), FSpaceMMOInteract::ShipInReach(Character, &Metres));
	TestEqual(TEXT("And no distance"), Metres, FSpaceMMOInteract::NotInReach);
	TestEqual(TEXT("E does nothing"), FSpaceMMOInteract::ForPawn(Character), ESpaceMMOInteraction::Nothing);

	TestEqual(TEXT("A ship is not a character on foot"), FSpaceMMOInteract::ForPawn(Ship), ESpaceMMOInteraction::Nothing);

	return true;
}

#endif
