#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMOHudPlacement.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 232's beam playtest: the box round an unarmed character, which places the bar over their head, took in their
 * empty held weapon wherever it had been made, 54 m off. Both halves of the fix are measured on a real character in a
 * test world with a planet: the weapon goes with the body, and an empty part is no part of the box.
 */
namespace SpaceMMOHudPlacementTests
{
	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOHudPlacementTest"));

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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOHudUnarmedBoxTest,
	"SpaceMMO.Hud.AnUnarmedCharactersBoxIsTheirOwn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOHudUnarmedBoxTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOHudPlacementTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	ASpaceMMOCharacterPawn* const Pawn = Scoped.World->SpawnActorDeferred<ASpaceMMOCharacterPawn>(
		ASpaceMMOCharacterPawn::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!TestNotNull(TEXT("A character"), Pawn))
	{
		return false;
	}

	Pawn->FinishSpawning(FTransform::Identity);

	// Unarmed: no weapon key, so its held weapon has no model.
	USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Pawn, TEXT("Combat"));
	Combat->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Pawn->SetBodyRace(3);

	// Somewhere, then 50 m round the planet from there: the playtest's rejoin, which is where it was left behind.
	const FPlanetConfig& Config = Planet->GetPlanetConfig();
	const FVector First = FVector(0.3, 1.0, 0.2).GetSafeNormal();
	const FVector Across = FVector::CrossProduct(First, FVector::UpVector).GetSafeNormal();
	const FVector Second = (First * Config.RadiusKilometres + Across * 0.05).GetSafeNormal();

	Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(Config, Planet->GetTerrainConfig(), First));
	Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(Config, Planet->GetTerrainConfig(), Second));

	const USpaceMMOHeldWeapon* const Held = Pawn->FindComponentByClass<USpaceMMOHeldWeapon>();

	if (!TestNotNull(TEXT("It has a held weapon, as every character on a machine that draws does"), Held))
	{
		return false;
	}

	const double HeldOff = FVector::Distance(Held->GetComponentLocation(), Pawn->GetActorLocation()) / 100.0;

	FVector Origin;
	FVector Extent;
	SpaceMMO::Hud::VisibleBounds(Pawn, Origin, Extent);

	const double BoxOff = FVector::Distance(Origin, Pawn->GetActorLocation()) / 100.0;

	AddInfo(FString::Printf(TEXT("The empty weapon %.2f m from the body; the box's middle %.2f m, %.2f m across."),
		HeldOff, BoxOff, Extent.GetMax() * 2.0 / 100.0));

	TestTrue(*FString::Printf(TEXT("The empty weapon goes with the body (%.2f m off)"), HeldOff), HeldOff < 2.0);
	TestTrue(*FString::Printf(TEXT("The box is round the body (%.2f m off)"), BoxOff), BoxOff < 2.0);
	TestTrue(*FString::Printf(TEXT("and the size of one (%.2f m)"), Extent.GetMax() * 2.0 / 100.0), Extent.GetMax() < 300.0);

	// An empty part left far away, as the weapon was: no part of the box.
	UStaticMeshComponent* const Stray = NewObject<UStaticMeshComponent>(Pawn, TEXT("Stray"));
	Stray->RegisterComponent();
	Stray->SetWorldLocation(Pawn->GetActorLocation() + FVector(5000.0, 0.0, 0.0));
	Stray->UpdateBounds();

	SpaceMMO::Hud::VisibleBounds(Pawn, Origin, Extent);

	TestTrue(TEXT("An empty part 50 m off does not pull the box"),
		FVector::Distance(Origin, Pawn->GetActorLocation()) < 200.0);

	return true;
}

#endif
