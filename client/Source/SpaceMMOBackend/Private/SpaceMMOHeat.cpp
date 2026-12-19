#include "SpaceMMOHeat.h"

bool FSpaceMMOHeat::IsOverheated(const FSpaceMMOHeatState& State, const double NowSeconds)
{
	return NowSeconds < State.LockedUntilSeconds;
}

double FSpaceMMOHeat::At(const FSpaceMMOHeatRates& Rates, const FSpaceMMOHeatState& State, const double NowSeconds)
{
	if (IsOverheated(State, NowSeconds))
	{
		return FSpaceMMOHeatRates::Max;
	}

	const double Draining = FMath::Max(0.0, NowSeconds - State.DrainFromSeconds);

	return FMath::Clamp(State.Heat - Rates.DrainPerSecond * Draining, 0.0, FSpaceMMOHeatRates::Max);
}

FSpaceMMOHeatState FSpaceMMOHeat::AfterShot(
	const FSpaceMMOHeatRates& Rates, const FSpaceMMOHeatState& State, const double NowSeconds, const double Added)
{
	const double Heat = At(Rates, State, NowSeconds) + Added;

	FSpaceMMOHeatState After;
	After.DrainFromSeconds = NowSeconds + Rates.DrainDelaySeconds;

	if (Heat < FSpaceMMOHeatRates::Max)
	{
		After.Heat = static_cast<float>(Heat);

		return After;
	}

	// Overheated: a hundred until the lock ends, then the restart heat, draining from whichever comes later -- the
	// lock's end or the drain's ordinary delay after this, the last shot.
	After.LockedUntilSeconds = NowSeconds + Rates.OverheatSeconds;
	After.Heat = Rates.RestartAt;
	After.DrainFromSeconds = FMath::Max(After.LockedUntilSeconds, After.DrainFromSeconds);

	return After;
}

FSpaceMMOHeatState FSpaceMMOHeat::Dumped(const double NowSeconds)
{
	FSpaceMMOHeatState After;
	After.DrainFromSeconds = NowSeconds;

	return After;
}
