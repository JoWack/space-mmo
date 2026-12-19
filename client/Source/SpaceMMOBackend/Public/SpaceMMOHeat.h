#pragma once

#include "CoreMinimal.h"

#include "SpaceMMOHeat.generated.h"

/**
 * How a weapon heats (task 232): the Laser family's resource, each weapon at its own rates, from data/items.
 *
 * Out of a hundred for every weapon (ContentValidator.MaxHeat). Replicated to the owner, who draws it at the crosshair.
 */
USTRUCT()
struct SPACEMMOBACKEND_API FSpaceMMOHeatRates
{
	GENERATED_BODY()

	/** Where every weapon overheats. */
	static constexpr double Max = 100.0;

	/** What a basic attack adds. */
	UPROPERTY()
	float PerShot = 0.0f;

	/** What is lost each second once it is draining. */
	UPROPERTY()
	float DrainPerSecond = 0.0f;

	/** How long after the last shot draining begins. */
	UPROPERTY()
	float DrainDelaySeconds = 0.0f;

	/** How long an overheated weapon is locked. */
	UPROPERTY()
	float OverheatSeconds = 0.0f;

	/** Where heat stands when the lock ends. */
	UPROPERTY()
	float RestartAt = 0.0f;

	/** Whether the weapon heats at all: a weapon without heat leaves every rate at zero. */
	bool Heats() const { return PerShot > 0.0f; }
};

/**
 * A weapon's heat as a curve on the server's clock, not a number that has to be sent every frame.
 *
 * Heat stands at Heat until DrainFromSeconds, then falls at the drain rate to nothing. While LockedUntilSeconds is
 * ahead, the weapon is overheated whatever Heat says, and Heat is where it will stand when the lock ends. So one
 * message after each shot lets the owner draw the arc emptying smoothly, and both sides agree on every moment of it.
 */
USTRUCT()
struct SPACEMMOBACKEND_API FSpaceMMOHeatState
{
	GENERATED_BODY()

	UPROPERTY()
	float Heat = 0.0f;

	/** Server seconds when it begins to drain. */
	UPROPERTY()
	double DrainFromSeconds = 0.0;

	/** Server seconds when an overheat ends; at or before now, it is not overheated. */
	UPROPERTY()
	double LockedUntilSeconds = -1.0;

	bool operator==(const FSpaceMMOHeatState& Other) const
	{
		return Heat == Other.Heat && DrainFromSeconds == Other.DrainFromSeconds
			&& LockedUntilSeconds == Other.LockedUntilSeconds;
	}
};

/** The rule (task 232, weapons/laser-rifle.md). Pure: the game server decides by it, and the owner draws by it. */
struct SPACEMMOBACKEND_API FSpaceMMOHeat
{
	/** Whether it is overheated at NowSeconds, and may not fire. */
	static bool IsOverheated(const FSpaceMMOHeatState& State, double NowSeconds);

	/** Its heat at NowSeconds, out of a hundred: the whole hundred while overheated. */
	static double At(const FSpaceMMOHeatRates& Rates, const FSpaceMMOHeatState& State, double NowSeconds);

	/**
	 * After a shot at NowSeconds that adds Added. Reaching a hundred overheats it: locked for the weapon's time, after
	 * which it starts again at the restart heat and drains at once if the drain's delay has passed by then.
	 *
	 * The caller asks IsOverheated first: an overheated weapon does not fire, so it has no shot to add.
	 */
	static FSpaceMMOHeatState AfterShot(
		const FSpaceMMOHeatRates& Rates, const FSpaceMMOHeatState& State, double NowSeconds, double Added);

	/** After letting all of it go at NowSeconds (Vent, task 231): cold, and any lock over with it. */
	static FSpaceMMOHeatState Dumped(double NowSeconds);
};
