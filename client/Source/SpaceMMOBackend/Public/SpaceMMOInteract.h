#pragma once

#include "CoreMinimal.h"

class APawn;
class ASpaceMMOLootCrateActor;
class ASpaceMMOShipPawn;

/** What the interact key would do now, on foot. */
enum class ESpaceMMOInteraction : uint8
{
	Nothing,

	/** Open a dropped crate's window beside the inventory (task 103). */
	Crate,

	/** Gather from a deposit. */
	Deposit,

	/** Climb into a ship. */
	Ship,
};

/**
 * The interact key, E: one key for everything in reach on foot, as is the standard (Joe, 17 December, task 231).
 * Boarding a ship was F until then, and F is the third ability key now.
 *
 * <para>
 * <strong>The nearest thing in reach is what E works</strong>, as it already was between a crate and a deposit (Joe,
 * 19 October): the player chooses by walking up to it. Each thing keeps its own reach -- a crate 5 m, a deposit 8 m, a
 * ship 15 m from its centre -- and is only a candidate inside it.
 * </para>
 * <para>
 * Asked on the client, by the key and by every prompt, so a prompt never names a thing E will not work. <strong>The
 * server still decides</strong>: it finds its own deposit, crate or ship and checks the range, as it did before; this
 * only chooses which request to send.
 * </para>
 */
struct SPACEMMOBACKEND_API FSpaceMMOInteract
{
	/** For a thing not in reach, in place of a distance. */
	static constexpr double NotInReach = -1.0;

	/**
	 * The nearest of the three, each a distance in metres or NotInReach. A tie goes to the crate, then the deposit, then
	 * the ship: the smaller thing, which is the harder one to stand nearer to. Pure, for the tests.
	 */
	static ESpaceMMOInteraction Choose(double CrateMetres, double DepositMetres, double ShipMetres);

	/**
	 * What E would do for this pawn now. OutCrate is set when it is a crate. Nothing for anything but a character on
	 * foot.
	 */
	static ESpaceMMOInteraction ForPawn(const APawn* Pawn, ASpaceMMOLootCrateActor** OutCrate = nullptr);

	/**
	 * The nearest ship this character could climb into, measured as the server measures it (FBoarding::CanEmbark,
	 * system positions), or null. A ship somebody is flying is skipped: the server skips it too, and the client knows
	 * it by its player state, since controllers do not replicate.
	 */
	static const ASpaceMMOShipPawn* ShipInReach(const APawn* Pawn, double* OutMetres = nullptr);
};
