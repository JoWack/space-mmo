#include "SpaceMMOCreatureSubsystem.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOShipPawn.h"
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

	/** Where the local player is in system space: on foot or at a helm. False with neither. */
	bool PlayerPosition(const APlayerController* Controller, FSystemCoordinate& Out)
	{
		if (const ASpaceMMOCharacterPawn* const Character = Cast<ASpaceMMOCharacterPawn>(Controller->GetPawn()))
		{
			Out = Character->GetSystemPosition();
			return true;
		}

		if (const ASpaceMMOShipPawn* const Ship = Cast<ASpaceMMOShipPawn>(Controller->GetPawn()))
		{
			Out = Ship->GetSystemPosition();
			return true;
		}

		return false;
	}

	FAutoConsoleCommandWithWorldArgsAndOutputDevice WhereCommand(
		TEXT("SpaceMMO.Creature.Where"),
		TEXT("Says how far each creature is from you along the ground, which way to turn to face it, and whether this ")
		TEXT("machine is drawing it where it should be."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
		{
			// To the console, for whoever typed it. A console's output device writes the log as well (FConsoleOutputDevice
			// forwards to GLog), so a UE_LOG here as well wrote every line twice.
			auto Say = [&Ar](const FString& Line)
			{
				Ar.Log(LogSpaceMMOBackend.GetCategoryName(), ELogVerbosity::Log, Line);
			};

			APlayerController* const Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
			FSystemCoordinate Here;

			if (Controller == nullptr || !PlayerPosition(Controller, Here))
			{
				Say(TEXT("Creature: Where: there is no player here to measure from."));
				return;
			}

			FVector ViewLocation;
			FRotator ViewRotation;
			Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

			int32 Count = 0;

			for (TActorIterator<ASpaceMMOCreatureActor> It(World); It; ++It)
			{
				const ASpaceMMOPlanetActor* const Planet = It->FindPlanet();
				++Count;

				if (Planet == nullptr)
				{
					Say(FString::Printf(TEXT("Creature: Where: %s %d on %s: this machine has no such planet, so it is not drawn."),
						*It->GetKind(), Count, *It->GetBodyKey()));
					continue;
				}

				const FPlanetConfig Config = Planet->GetPlanetConfig();
				const double RadiusMetres = Config.RadiusKilometres * 1000.0;
				const FVector Up = (Here.Kilometres - Config.Centre.Kilometres).GetSafeNormal();
				const double Ground = FCreatureBrain::GroundMetres(Up, It->GetDirection(), RadiusMetres);

				// Which way to turn: the angle from where the camera looks to the creature, about the ground's up. System
				// axes are the world's, the render origin only shifting them, and a positive angle is a turn right.
				// Measured from the camera to the drawn mesh where there is one: the camera sits over the shoulder, and
				// from the pawn a Predator under the crosshair at arm's length read "turn 10 degrees right".
				const USkeletalMeshComponent* const Body = It->GetBody();
				const bool bDrawn = Body != nullptr && !It->IsHidden() && Body->GetSkeletalMeshAsset() != nullptr;
				const FVector Looking = FVector::VectorPlaneProject(ViewRotation.Vector(), Up).GetSafeNormal();
				const FVector Toward = bDrawn
					? FVector::VectorPlaneProject(Body->GetComponentLocation() - ViewLocation, Up).GetSafeNormal()
					: FCreatureBrain::TangentToward(Up, It->GetDirection());
				const double Turn = FMath::RadiansToDegrees(FMath::Atan2((Looking ^ Toward) | Up, Looking | Toward));
				const FString Way = FMath::Abs(Turn) < 10.0 ? FString(TEXT("ahead"))
					: FMath::Abs(Turn) > 170.0 ? FString(TEXT("behind you"))
					: FString::Printf(TEXT("turn %.0f degrees %s"), FMath::Abs(Turn), Turn > 0.0 ? TEXT("right") : TEXT("left"));

				// What is drawn, measured against where the pawn is drawn: far from the ground distance means drawn wrong.
				const APawn* const Pawn = Controller->GetPawn();
				const double Drawn = Body != nullptr && Pawn != nullptr
					? FVector::Dist(Body->GetComponentLocation(), Pawn->GetActorLocation()) / 100.0
					: -1.0;

				static const TCHAR* const Gaits[] = {TEXT("standing"), TEXT("walking"), TEXT("running")};
				const int32 GaitIndex = static_cast<int32>(It->GetGait());

				Say(FString::Printf(
					TEXT("Creature: Where: %s %d is %.0f m away along the ground, %s; %s. Drawn: %s, mesh %s, %.0f m from you, ")
					TEXT("moving %.1f m/s, %s at %.2fx."),
					*It->GetKind(), Count, Ground, *Way,
					GaitIndex >= 0 && GaitIndex < UE_ARRAY_COUNT(Gaits) ? Gaits[GaitIndex] : TEXT("?"),
					It->IsHidden() ? TEXT("HIDDEN") : TEXT("shown"),
					Body != nullptr && Body->GetSkeletalMeshAsset() != nullptr ? TEXT("set") : TEXT("MISSING"),
					Drawn, It->GetDrawnMetresPerSecond(), It->GetClip().IsEmpty() ? TEXT("no clip") : *It->GetClip(),
					It->GetPlayRate()));
			}

			if (Count == 0)
			{
				Say(TEXT("Creature: Where: this machine has no creatures. On a client, none have replicated; standalone, ")
					TEXT("none spawned -- look for 'Creature: spawned' in the log."));
			}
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
