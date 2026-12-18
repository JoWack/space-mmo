#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMOShot.h"
#include "UObject/UnrealType.h"

/** A world with its planet, and people stood on it to be shot: what the charge and ability tests share. */
namespace SpaceMMOCombatTestWorld
{
	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOCombatTest"));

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
	inline ASpaceMMOCharacterPawn* Stand(UWorld& World, const ASpaceMMOPlanetActor& Planet, const FVector& Spot,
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
	inline FVector Chest(const ASpaceMMOCharacterPawn& Pawn)
	{
		return Pawn.GetSystemPosition().Kilometres + Pawn.GetSurfaceNormal().GetSafeNormal()
			* (Pawn.GetBodyHeightCentimetres() / 100.0 * SpaceMMO::Shot::MuzzleHeightFraction) / 1000.0;
	}
}
