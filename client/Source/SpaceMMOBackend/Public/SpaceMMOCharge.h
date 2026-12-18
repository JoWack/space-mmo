#pragma once

#include "CoreMinimal.h"

#include "SpaceMMOCharge.generated.h"

/**
 * A weapon's heavy attack (task 232): for the Laser Rifle, the Focused beam. From data/items, carried to the game
 * server with the weapon, and to the owner, who draws the charge round the crosshair.
 */
USTRUCT()
struct SPACEMMOBACKEND_API FSpaceMMOHeavyRates
{
	GENERATED_BODY()

	/** How long a full charge takes. */
	UPROPERTY()
	float ChargeSeconds = 0.0f;

	/** A full charge's damage, in percent of a basic attack's. */
	UPROPERTY()
	int32 DamagePercent = 100;

	/** The heat a full charge adds; a part charge adds between a basic attack's and this. */
	UPROPERTY()
	float Heat = 0.0f;

	/** How many people a full charge goes through, to reach the next one in line. */
	UPROPERTY()
	int32 Pierces = 0;

	/** Whether the weapon has a heavy attack at all: one without leaves it all at zero and fires on the press. */
	bool Has() const { return ChargeSeconds > 0.0f; }
};

/**
 * The rule (task 232, weapons/laser-rifle.md). Pure: the game server decides by it, and the owner draws by it.
 *
 * A press shorter than TapSeconds is a basic attack, fired on the release; a longer one is the heavy attack, released
 * with the button. The charge counts from the press, or from when the weapon is next ready if that is later -- the end
 * of the cooldown, or of an overheat -- so holding through a cooldown gains nothing, and the heavy attack trades time
 * for damage rather than adding to it: three bolts' damage for three bolts' time at full charge.
 */
struct SPACEMMOBACKEND_API FSpaceMMOCharge
{
	/** Shorter than this is a tap: the standard split of one button between a light and a heavy attack. */
	static constexpr double TapSeconds = 0.2;

	/**
	 * How much short of full the game server still counts as full. The server times the charge from the press's
	 * message to the release's, and the two can arrive a few hundredths apart differently from how they were sent;
	 * a player who waited for the ring to turn must not be refused the pierce by jitter.
	 */
	static constexpr double FullToleranceSeconds = 0.1;

	/** Seconds charged at NowSeconds: from the press, or from ReadySeconds if later; never below zero. */
	static double ChargedSeconds(double PressSeconds, double ReadySeconds, double NowSeconds);

	/**
	 * How full the charge is, nothing to one: one once it is within ToleranceSeconds of the weapon's charge time.
	 * Nothing for a weapon without a heavy attack.
	 */
	static double Fraction(const FSpaceMMOHeavyRates& Rates, double ChargedSeconds, double ToleranceSeconds = 0.0);

	/** A hit's weapon damage at this charge: a basic attack's at nothing, rising evenly to the full charge's. */
	static int32 Damage(int32 WeaponDamage, const FSpaceMMOHeavyRates& Rates, double Fraction);

	/** The heat it adds: a basic attack's at nothing, rising evenly to the full charge's. */
	static double Heat(double PerShot, const FSpaceMMOHeavyRates& Rates, double Fraction);

	/** How many people it goes through: the weapon's pierce at full charge only. */
	static int32 Pierces(const FSpaceMMOHeavyRates& Rates, double Fraction);
};
