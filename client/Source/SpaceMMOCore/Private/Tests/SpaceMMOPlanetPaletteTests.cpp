#include "Components/DynamicMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOPlanetActor.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 211: a planet is drawn in its own colours, whichever of its palette and its BeginPlay comes first. In every
 * networked game the palette came first and BeginPlay put the unpainted material back over it, so five worlds were all
 * drawn in the colours the material was first made with. The log said each had been painted, and each had.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPlanetPaletteTest,
	"SpaceMMO.Terrain.PaletteReachesTheGroundInEitherOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPlanetPaletteTest::RunTest(const FString& Parameters)
{
	// No colour any material here starts with.
	const FLinearColor Low(0.11f, 0.22f, 0.33f, 1.0f);

	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOPlanetPaletteTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	for (const bool bPaintedFirst : {true, false})
	{
		const TCHAR* const Order = bPaintedFirst ? TEXT("painted before it begins play") : TEXT("painted after");

		ASpaceMMOPlanetActor* const Planet = World->SpawnActor<ASpaceMMOPlanetActor>();

		const auto Paint = [Planet, &Low]()
		{
			Planet->SetTerrainPalette(Low, FLinearColor::Green, FLinearColor::Blue, FVector4(0.1, 0.2, 0.3, 0.4));
		};

		if (bPaintedFirst)
		{
			Paint();
		}

		// By hand: a world with no game mode begins play for nobody.
		Planet->DispatchBeginPlay();

		if (!bPaintedFirst)
		{
			Paint();
		}

		TInlineComponentArray<UDynamicMeshComponent*> Meshes(Planet);
		TestEqual(FString::Printf(TEXT("%s: the globe and the ground underfoot"), Order), Meshes.Num(), 2);

		for (const UDynamicMeshComponent* const Mesh : Meshes)
		{
			const FString What = FString::Printf(TEXT("%s: %s"), Order, *Mesh->GetName());

			FLinearColor Drawn = FLinearColor::Black;

			// Asked of the material actually drawn with, which answers false if it has no such colour to set: an
			// instance of the engine's placeholder takes any parameter without complaint and draws none of them.
			TestTrue(What + TEXT(" draws with a terrain material"),
				Mesh->GetMaterial(0) != nullptr
					&& Mesh->GetMaterial(0)->GetBaseMaterial()->GetVectorParameterValue(
						FName(TEXT("LowColour")), Drawn));

			TestTrue(What + TEXT(" draws in the colour it was given"),
				Mesh->GetMaterial(0) != nullptr
					&& Mesh->GetMaterial(0)->GetVectorParameterValue(FName(TEXT("LowColour")), Drawn)
					&& Drawn.Equals(Low));
		}

		Planet->Destroy();
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);

	return true;
}

#endif
