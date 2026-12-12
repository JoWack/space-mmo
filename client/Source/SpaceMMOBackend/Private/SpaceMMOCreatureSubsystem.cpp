#include "SpaceMMOCreatureSubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOTerrainPaintSubsystem.h"

namespace SpaceMMOCreatures
{
	USpaceMMOBackendClient* BackendOf(const UWorld* World)
	{
		const UGameInstance* const GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

		return GameInstance != nullptr ? GameInstance->GetSubsystem<USpaceMMOBackendClient>() : nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs PlayCommand(
		TEXT("SpaceMMO.Creature.Play"),
		TEXT("Plays a clip on every creature this machine has: Idle, Walk, Run, Rake, Pounce, Bite, Hurt, Die."),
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

	// A client is sent the server's.
	if (InWorld.GetNetMode() == NM_Client)
	{
		return;
	}

	USpaceMMOBackendClient* const Backend = SpaceMMOCreatures::BackendOf(&InWorld);

	if (Backend == nullptr)
	{
		return;
	}

	if (USpaceMMOTerrainPaintSubsystem* const Paint = InWorld.GetSubsystem<USpaceMMOTerrainPaintSubsystem>())
	{
		Paint->OnPlanetsPainted.AddDynamic(this, &USpaceMMOCreatureSubsystem::HandlePlanetsPainted);
	}

	Backend->OnCreaturesLoaded.AddUObject(this, &USpaceMMOCreatureSubsystem::HandleCreaturesLoaded);
	Backend->FetchCreatures();
}

void USpaceMMOCreatureSubsystem::HandlePlanetsPainted()
{
	SpawnWhenReady();
}

void USpaceMMOCreatureSubsystem::HandleCreaturesLoaded()
{
	SpawnWhenReady();
}

void USpaceMMOCreatureSubsystem::SpawnWhenReady()
{
	UWorld* const World = GetWorld();
	const USpaceMMOBackendClient* const Backend = SpaceMMOCreatures::BackendOf(World);
	const USpaceMMOTerrainPaintSubsystem* const Paint =
		World != nullptr ? World->GetSubsystem<USpaceMMOTerrainPaintSubsystem>() : nullptr;

	if (bSpawned || World == nullptr || Backend == nullptr || Paint == nullptr || !Paint->HavePlanetsSettled()
		|| Backend->GetCreatureZones().Num() == 0)
	{
		return;
	}

	bSpawned = true;

	int32 Spawned = 0;

	for (const FBackendCreatureZone& Zone : Backend->GetCreatureZones())
	{
		const FBackendCreatureKind* const Kind = Backend->GetCreatureKinds().FindByPredicate(
			[&Zone](const FBackendCreatureKind& Each) { return Each.Key == Zone.CreatureKey; });

		const ASpaceMMOPlanetActor* Planet = nullptr;

		for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
		{
			if (It->BodyKey == Zone.BodyKey)
			{
				Planet = *It;
				break;
			}
		}

		if (Kind == nullptr || Planet == nullptr)
		{
			// Said, because a zone that spawns nothing looks exactly like one nobody authored.
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creature: zone %s has %s; nothing spawned there."), *Zone.Key,
				Kind == nullptr ? *FString::Printf(TEXT("no creature '%s'"), *Zone.CreatureKey)
					: *FString::Printf(TEXT("no planet '%s' in this world"), *Zone.BodyKey));
			continue;
		}

		const double RadiusMetres = Planet->GetPlanetConfig().RadiusKilometres * 1000.0;
		const FCreatureZoneShape Shape{Zone.Direction, Zone.RadiusMetres};

		// Seeded by the zone's key, so where they start is the same every run: a playtest reads the same log twice.
		FRandomStream Placing(static_cast<int32>(GetTypeHash(Zone.Key)));

		for (int32 Index = 0; Index < Zone.Count; ++Index)
		{
			const FVector Start = FCreatureBrain::PointInZone(Shape, RadiusMetres, Placing);

			ASpaceMMOCreatureActor* const Creature = World->SpawnActorDeferred<ASpaceMMOCreatureActor>(
				ASpaceMMOCreatureActor::StaticClass(), FTransform::Identity, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

			if (Creature == nullptr)
			{
				continue;
			}

			Creature->StartOnServer(*Kind, Zone, Index, Start, Placing.RandHelper(MAX_int32));
			Creature->FinishSpawning(FTransform::Identity);
			++Spawned;
		}
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creature: spawned %d in %d zone(s)."), Spawned,
		Backend->GetCreatureZones().Num());
}

int32 USpaceMMOCreatureSubsystem::PlayOnAll(const FString& Clip)
{
	int32 Took = 0;

	for (TActorIterator<ASpaceMMOCreatureActor> It(GetWorld()); It; ++It)
	{
		if (It->Play(Clip))
		{
			++Took;
		}
	}

	return Took;
}
