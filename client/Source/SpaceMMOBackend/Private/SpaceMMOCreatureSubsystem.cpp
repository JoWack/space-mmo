#include "SpaceMMOCreatureSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOTerrainPaintSubsystem.h"

namespace SpaceMMOCreatures
{
	/** The Capital, and its landing spot by Borlash, on its +Z pole (origin.json gives it no other start). */
	const TCHAR* const CapitalKey = TEXT("body_capital");
	const FVector LandingDirection(0.0, 0.0, 1.0);

	/** How far from the landing spot the Predator stands, in kilometres: near enough to see, far enough to step round. */
	constexpr double PredatorOffsetKilometres = 0.025;

	FAutoConsoleCommandWithWorldAndArgs PlayCommand(
		TEXT("SpaceMMO.Creature.Play"),
		TEXT("Plays a clip on every creature: Idle, Walk, Run, Rake, Pounce, Bite, Hurt, Die."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USpaceMMOCreatureSubsystem* const Creatures =
				World != nullptr ? World->GetSubsystem<USpaceMMOCreatureSubsystem>() : nullptr;

			if (Creatures == nullptr || Args.Num() != 1)
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: usage SpaceMMO.Creature.Play <Clip>."));

				return;
			}

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: %d took %s."), Creatures->PlayOnAll(Args[0]), *Args[0]);
		}));
}

bool USpaceMMOCreatureSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);

	return World != nullptr && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void USpaceMMOCreatureSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	if (USpaceMMOTerrainPaintSubsystem* const Paint = InWorld.GetSubsystem<USpaceMMOTerrainPaintSubsystem>())
	{
		Paint->OnPlanetsPainted.AddDynamic(this, &USpaceMMOCreatureSubsystem::HandlePlanetsPainted);
	}

	PlaceWhenReady();
}

void USpaceMMOCreatureSubsystem::HandlePlanetsPainted()
{
	PlaceWhenReady();
}

void USpaceMMOCreatureSubsystem::PlaceWhenReady()
{
	UWorld* const World = GetWorld();

	const USpaceMMOTerrainPaintSubsystem* const Paint =
		World != nullptr ? World->GetSubsystem<USpaceMMOTerrainPaintSubsystem>() : nullptr;

	if (bPlaced || World == nullptr || Paint == nullptr || !Paint->HavePlanetsSettled())
	{
		return;
	}

	const ASpaceMMOPlanetActor* Capital = nullptr;

	for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
	{
		if (It->BodyKey == SpaceMMOCreatures::CapitalKey)
		{
			Capital = *It;
			break;
		}
	}

	if (Capital == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: no planet is '%s'; nothing placed."),
			SpaceMMOCreatures::CapitalKey);

		return;
	}

	bPlaced = true;

	const FPlanetConfig Planet = Capital->GetPlanetConfig();
	const FPlanetTerrainConfig Terrain = Capital->GetTerrainConfig();

	// An angle from the pole, so the offset is the same distance along the ground whatever the radius.
	const double Angle = SpaceMMOCreatures::PredatorOffsetKilometres / Planet.RadiusKilometres;
	const FVector Direction(FMath::Sin(Angle), 0.0, FMath::Cos(Angle));

	ASpaceMMOCreatureActor* const Predator = World->SpawnActorDeferred<ASpaceMMOCreatureActor>(
		ASpaceMMOCreatureActor::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (Predator == nullptr)
	{
		return;
	}

	Predator->Configure(TEXT("RooftopPredator"), Planet, Terrain, Direction, SpaceMMOCreatures::LandingDirection);
	Predator->FinishSpawning(FTransform::Identity);

	Placed.Add(Predator);
}

int32 USpaceMMOCreatureSubsystem::PlayOnAll(const FString& Clip)
{
	int32 Took = 0;

	for (ASpaceMMOCreatureActor* const Creature : Placed)
	{
		if (Creature != nullptr && Creature->Play(Clip))
		{
			++Took;
		}
	}

	return Took;
}
