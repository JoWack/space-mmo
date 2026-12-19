#pragma once

#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCharge.h"
#include "SpaceMMOCombatRules.h"
#include "SpaceMMOCombatTestWorld.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOFightSubsystem.h"
#include "SpaceMMOHeat.h"
#include "SpaceMMOPlayerState.h"

/** People with abilities and a Laser Rifle, and a creature, in the combat tests' world: what the abilities' tests share. */
namespace SpaceMMOAbilityTestWorld
{
	using namespace SpaceMMOCombatTestWorld;

	constexpr int32 Plenty = 5000;

	inline FSpaceMMOHeavyRates Heavy()
	{
		FSpaceMMOHeavyRates Rates;
		Rates.ChargeSeconds = 1.5f;
		Rates.DamagePercent = 300;
		Rates.Heat = 25.0f;
		Rates.Pierces = 1;

		return Rates;
	}

	inline FSpaceMMOHeatRates Heat()
	{
		FSpaceMMOHeatRates Rates;
		Rates.PerShot = 8.0f;
		Rates.DrainPerSecond = 20.0f;
		Rates.DrainDelaySeconds = 0.6f;
		Rates.OverheatSeconds = 3.0f;

		return Rates;
	}

	/** Somebody stood there with a player behind them, so with abilities, and a Laser Rifle. */
	struct FPerson
	{
		ASpaceMMOCharacterPawn* Pawn = nullptr;
		USpaceMMOCombatComponent* Combat = nullptr;
		USpaceMMOAbilitySystemComponent* Abilities = nullptr;

		bool IsWhole() const { return Pawn != nullptr && Combat != nullptr && Abilities != nullptr; }
	};

	inline FPerson Join(UWorld& World, const ASpaceMMOPlanetActor& Planet, const FVector& Spot, const FVector& Across,
		const double Metres, const EBackendFaction Side, const int32 CharacterId)
	{
		FPerson Person;
		Person.Pawn = Stand(World, Planet, Spot, Across, Metres, Side);

		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		APlayerController* const Controller = World.SpawnActor<APlayerController>(Spawn);
		Spawn.Owner = Controller;
		ASpaceMMOPlayerState* const Player = World.SpawnActor<ASpaceMMOPlayerState>(Spawn);

		if (Person.Pawn == nullptr || Controller == nullptr || Player == nullptr)
		{
			return Person;
		}

		Controller->PlayerState = Player;

		// Possession may turn or move them, so they are put back where they were stood.
		const FSystemCoordinate Stood = Person.Pawn->GetSystemPosition();
		Controller->Possess(Person.Pawn);
		Person.Pawn->ResumeAt(Stood);

		// Somebody at this machine's keyboard: without one, and with no network, the engine calls a controller nobody's
		// own, and GAS lets only a player's own machine press a predicted ability.
		Controller->Player = NewObject<ULocalPlayer>(GEngine);

		Person.Combat = Person.Pawn->FindComponentByClass<USpaceMMOCombatComponent>();
		Person.Abilities = USpaceMMOAbilitySystemComponent::Of(Person.Pawn);
		Person.Combat->ArmForTest(CharacterId, TEXT("laser_rifle"), 55, Plenty, Heavy(), Heat());

		return Person;
	}

	/** Faction A's space, where they stand: A may shoot first there, and whoever was shot may answer. */
	inline void AllowFighting(UWorld& World)
	{
		FSpaceMMOFactionSpace Space;
		Space.Capital = FSystemCoordinate(FVector(1.0e6, 0.0, 0.0));
		Space.SafeRadiusKilometres = 1.0;
		Space.ContestedRadiusKilometres = 2.0;
		Space.FactionADirection = FVector(-1.0, 0.0, 0.0);
		Space.RetaliationWindow = FTimespan::FromSeconds(300.0);

		World.GetSubsystem<USpaceMMOFightSubsystem>()->SetSpaceForTest(Space);
	}

	struct FSpot
	{
		FVector At;
		FVector Across;
	};

	inline FSpot OnThePlanet(const ASpaceMMOPlanetActor& Planet)
	{
		const FVector Up = FVector(0.3, 1.0, 0.2).GetSafeNormal();

		return {FPlanetTerrain::SurfacePosition(Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), Up).Kilometres,
			FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal()};
	}

	/** A Rooftop Predator with all the health it could need, so many metres along from the spot. */
	inline ASpaceMMOCreatureActor* Beast(UWorld& World, const ASpaceMMOPlanetActor& Planet, const FSpot& Spot, const double Metres)
	{
		FBackendCreatureKind Kind;
		Kind.Key = TEXT("creature_rooftop_predator");
		Kind.Name = TEXT("Rooftop Predator");
		Kind.Asset = TEXT("RooftopPredator");
		Kind.Health = Plenty;
		Kind.WalkMetresPerSecond = 0.8;
		Kind.RunMetresPerSecond = 8.0;
		Kind.NoticeMetres = 20.0;
		Kind.ChaseMetres = 60.0;

		const FVector There =
			(Spot.At + Spot.Across * Metres / 1000.0 - Planet.GetPlanetConfig().Centre.Kilometres).GetSafeNormal();

		FBackendCreatureZone Zone;
		Zone.Key = TEXT("test_zone");
		Zone.BodyKey = Planet.BodyKey;
		Zone.CreatureKey = Kind.Key;
		Zone.Count = 1;
		Zone.RadiusMetres = 50.0;
		Zone.Direction = There;

		ASpaceMMOCreatureActor* const Made = World.SpawnActorDeferred<ASpaceMMOCreatureActor>(
			ASpaceMMOCreatureActor::StaticClass(), FTransform::Identity, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

		if (Made != nullptr)
		{
			Made->StartOnServer(Kind, Zone, 0, There, 1);
			Made->FinishSpawning(FTransform::Identity);
		}

		return Made;
	}
}
