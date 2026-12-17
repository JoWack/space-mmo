#include "SpaceMMOInteract.h"

#include "EngineUtils.h"
#include "SpaceMMOBoarding.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMODepositActor.h"
#include "SpaceMMOGatheringComponent.h"
#include "SpaceMMOLootComponent.h"
#include "SpaceMMOShipPawn.h"

ESpaceMMOInteraction FSpaceMMOInteract::Choose(
	const double CrateMetres, const double DepositMetres, const double ShipMetres)
{
	ESpaceMMOInteraction Best = ESpaceMMOInteraction::Nothing;
	double BestMetres = TNumericLimits<double>::Max();

	// In this order, and only a strictly nearer one replaces the best: that is what gives a tie to the earlier.
	const TPair<ESpaceMMOInteraction, double> Candidates[] = {
		{ESpaceMMOInteraction::Crate, CrateMetres},
		{ESpaceMMOInteraction::Deposit, DepositMetres},
		{ESpaceMMOInteraction::Ship, ShipMetres},
	};

	for (const TPair<ESpaceMMOInteraction, double>& Candidate : Candidates)
	{
		if (Candidate.Value >= 0.0 && Candidate.Value < BestMetres)
		{
			Best = Candidate.Key;
			BestMetres = Candidate.Value;
		}
	}

	return Best;
}

const ASpaceMMOShipPawn* FSpaceMMOInteract::ShipInReach(const APawn* Pawn, double* OutMetres)
{
	const ASpaceMMOCharacterPawn* Character = Cast<ASpaceMMOCharacterPawn>(Pawn);
	UWorld* World = Character != nullptr ? Character->GetWorld() : nullptr;

	if (World == nullptr)
	{
		return nullptr;
	}

	const FSystemCoordinate Here = Character->GetSystemPosition();
	const ASpaceMMOShipPawn* Best = nullptr;
	double BestKilometres = TNumericLimits<double>::Max();

	for (TActorIterator<ASpaceMMOShipPawn> It(World); It; ++It)
	{
		const ASpaceMMOShipPawn* Ship = *It;

		// Somebody is flying it. GetController() would do on the server, which is what ServerEmbark asks; on a client
		// another player's controller does not exist, but their player state does.
		if (Ship == nullptr || Ship->GetController() != nullptr || Ship->GetPlayerState() != nullptr)
		{
			continue;
		}

		const double Kilometres = (Here.Kilometres - Ship->GetSystemPosition().Kilometres).Size();

		if (Kilometres < BestKilometres && FBoarding::CanEmbark(Here, Ship->GetSystemPosition()))
		{
			Best = Ship;
			BestKilometres = Kilometres;
		}
	}

	if (OutMetres != nullptr)
	{
		*OutMetres = Best != nullptr ? BestKilometres * 1000.0 : NotInReach;
	}

	return Best;
}

ESpaceMMOInteraction FSpaceMMOInteract::ForPawn(const APawn* Pawn, ASpaceMMOLootCrateActor** OutCrate)
{
	if (OutCrate != nullptr)
	{
		*OutCrate = nullptr;
	}

	const ASpaceMMOCharacterPawn* Character = Cast<ASpaceMMOCharacterPawn>(Pawn);

	if (Character == nullptr)
	{
		return ESpaceMMOInteraction::Nothing;
	}

	const FVector Here = Character->GetSystemPosition().Kilometres;

	double CrateMetres = NotInReach;
	ASpaceMMOLootCrateActor* Crate = nullptr;

	if (const USpaceMMOLootComponent* Loot = Character->FindComponentByClass<USpaceMMOLootComponent>())
	{
		double Metres = 0.0;
		Crate = Loot->FindCrateInRange(&Metres);
		CrateMetres = Crate != nullptr ? Metres : NotInReach;
	}

	double DepositMetres = NotInReach;

	if (const USpaceMMOGatheringComponent* Gathering = Character->FindComponentByClass<USpaceMMOGatheringComponent>())
	{
		if (const ASpaceMMODepositActor* Deposit = Gathering->FindDepositInRange())
		{
			DepositMetres = FVector::Distance(Deposit->GetSurfacePosition().Kilometres, Here) * 1000.0;
		}
	}

	double ShipMetres = NotInReach;
	ShipInReach(Character, &ShipMetres);

	const ESpaceMMOInteraction Choice = Choose(CrateMetres, DepositMetres, ShipMetres);

	if (OutCrate != nullptr && Choice == ESpaceMMOInteraction::Crate)
	{
		*OutCrate = Crate;
	}

	return Choice;
}
