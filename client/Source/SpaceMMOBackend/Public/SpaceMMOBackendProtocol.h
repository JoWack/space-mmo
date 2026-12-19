#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOBackendTypes.h"

/**
 * Turning bytes into game state, and back.
 *
 * Pure functions over strings, knowing nothing about HTTP, sockets, or the engine's request
 * machinery. That is deliberate: parsing is where a protocol actually goes wrong, and this way
 * every failure mode — a truncated body, a missing field, a number that does not fit, a hostile
 * response — can be tested without a server, a socket, or a running game.
 *
 * The transport is thin enough to read in one sitting; this is the part with the bugs in it.
 */
class SPACEMMOBACKEND_API FSpaceMMOBackendProtocol
{
public:
	/** Joins a base URL and a path with exactly one slash between them. */
	static FString JoinUrl(const FString& BaseUrl, const FString& Path);

	/** JSON body for a register or login request. */
	static FString MakeCredentialsBody(const FString& Email, const FString& Password);

	/** JSON body for character creation. */
	static FString MakeCreateCharacterBody(const FString& Name, EBackendRace Race);

	/**
	 * Parses a session response.
	 *
	 * @return False if any required field is missing or the token is empty. A session without a
	 *         usable token would otherwise be stored and every later request would 401 for
	 *         reasons that appear to have nothing to do with logging in.
	 */
	static bool ParseSession(const FString& Json, FBackendSession& OutSession);

	/** Parses one character object. */
	static bool ParseCharacter(const TSharedPtr<class FJsonObject>& Object, FBackendCharacter& OutCharacter);

	/** Parses a JSON array of characters. */
	static bool ParseCharacterList(const FString& Json, TArray<FBackendCharacter>& OutCharacters);

	/** Parses <c>GET /world/races</c>. A race the client has no enum value for is dropped. */
	static bool ParseRaces(const FString& Json, TArray<FBackendRace>& OutRaces);

	/** Parses the single character a successful creation returns, for its id. */
	static bool ParseCreatedCharacter(const FString& Json, FBackendCharacter& OutCharacter);

	/** Parses a JSON array of skills. */
	static bool ParseSkills(const FString& Json, TArray<FBackendSkill>& OutSkills);

	/** Parses a JSON array of inventory stacks. */
	/**
	 * Reads the inventory envelope: stacks and instances, which are different shapes of owning.
	 *
	 * One call rather than two, because a caller that fetched only stacks would show half a
	 * player's possessions and believe it was finished — which is the bug this shape replaced.
	 */
	static bool ParseInventory(
		const FString& Json,
		TArray<FBackendInventoryItem>& OutItems,
		TArray<FBackendItemInstance>& OutInstances,
		TArray<FBackendInventoryContainer>& OutContainers);

	/** Parses a resolved identity. Fails if the character id is missing or zero. */
	/**
	 * Reads which ship a character has and where it is.
	 *
	 * A hull id of zero is the ordinary answer for most of the opening rather than a failure, so
	 * this returns true for it: ADR-0012 has nobody starting with a ship, and a parse that failed
	 * on "you have none" would make the common case indistinguishable from a broken response.
	 */
	static bool ParseActiveShip(const FString& Json, FBackendActiveShip& OutShip);

	static bool ParseResolvedCharacter(const FString& Json, FBackendResolvedCharacter& OutResolved);

	/** Parses one gathering result. */
	static bool ParseGatherResult(const FString& Json, FBackendGatherResult& OutResult);

	/**
	 * A hit for the API to judge (task 194): who, whom, where on the body, from which side, and where the shot was
	 * fired from in system kilometres. Zone and facing go as the numbers the server's enums pin.
	 */
	static FString MakeHitBody(
		int32 AttackerCharacterId,
		int32 TargetCharacterId,
		EBackendHitZone Zone,
		EBackendHitFacing Facing,
		const FVector& PositionKilometres);

	/** Parses what a hit did. False for a body that is not a hit result at all. */
	static bool ParseHitResult(const FString& Json, FBackendHitResult& OutResult);

	/** Parses a character's health and weapon. */
	static bool ParseCombatStatus(const FString& Json, FBackendCombatStatus& OutStatus);

	/**
	 * The body of <c>POST /combat/stamina</c>: whole points a character spent since the last report (task 101), under
	 * the report's id (task 203). An invalid id sends none.
	 */
	static FString MakeStaminaSpentBody(int32 CharacterId, int32 Spent, const FGuid& ReportId = FGuid());

	/** Parses <c>/combat/rules</c>: the faction space hits are judged by (task 205). */
	static bool ParseCombatRules(const FString& Json, FBackendCombatRules& OutRules);

	/** The body of <c>POST /combat/reports</c>: a game server's fight since its last report (ADR-0018, task 205). */
	static FString MakeFightReportBody(const FBackendFightReport& Report);

	/** Parses what a fight report did. False for a body that is not one. */
	static bool ParseFightReportAnswer(const FString& Json, FBackendFightReportAnswer& OutAnswer);

	/** Parses what stamina spent earned, and the pool it left. False for a body that is not one. */
	static bool ParseStaminaSpent(const FString& Json, FBackendStaminaSpent& OutSpent);

	/** Parses where a respawned character came back. */
	static bool ParseRespawn(const FString& Json, FBackendRespawn& OutRespawn);

	/** Parses a JSON array of bodies. */
	static bool ParseBodies(const FString& Json, TArray<FBackendBody>& OutBodies);

	/**
	 * Parses the recipe catalog.
	 *
	 * A recipe with no key is dropped. The key is how the client refers to a recipe across two
	 * differently-seeded databases, and one without it could only be named by an id that means
	 * nothing anywhere else.
	 */
	static bool ParseRecipes(const FString& Json, TArray<FBackendRecipe>& OutRecipes);

	/** Parses a JSON array of industry jobs. */
	static bool ParseIndustryJobs(const FString& Json, TArray<FBackendIndustryJob>& OutJobs);

	/**
	 * Parses the REPAIRS list (task 196). An item with no instance id is dropped: a repair names one, so a
	 * row without it would offer a button that could only ever be refused.
	 */
	static bool ParseRepairQuotes(const FString& Json, TArray<FBackendRepairQuote>& OutQuotes);

	/** Reads what a repair did. False when the answer has no item in it. */
	static bool ParseRepairResult(const FString& Json, FBackendRepairResult& OutResult);

	/** Parses one station's order book for one item. */
	static bool ParseBook(const FString& Json, TArray<FBackendBookEntry>& OutEntries);

	/**
	 * JSON body for placing an order. Prices are minor units, never a decimal.
	 *
	 * A sell order may name the style of the goods it sells (task 187); unset, the server sells the style
	 * held most of. A buy order takes any and never sends one.
	 */
	static FString MakePlaceOrderBody(
		int32 CharacterId,
		int32 StationId,
		int32 ItemDefId,
		EBackendOrderSide Side,
		int64 LimitPriceMinorUnits,
		int32 Quantity,
		TOptional<EBackendItemStyle> Style = TOptional<EBackendItemStyle>());

	/** Parses the quest journal, including each quest's active step. */
	static bool ParseJournal(const FString& Json, TArray<FBackendJournalEntry>& OutEntries);

	/** Parses the list of quests a character could accept. */
	static bool ParseAvailableQuests(const FString& Json, TArray<FBackendAvailableQuest>& OutQuests);

	/** JSON body for accepting a quest. */
	static FString MakeAcceptQuestBody(int32 CharacterId, const FString& QuestKey);

	/**
	 * JSON body for starting a job, with the style of the main input to make it from when the panel's
	 * picker chose one (task 187). Unset leaves the server to take the style held most of.
	 */
	static FString MakeStartJobBody(
		int32 CharacterId,
		int32 RecipeId,
		int32 StationId,
		int32 Runs,
		TOptional<EBackendItemStyle> MainInputStyle = TOptional<EBackendItemStyle>());

	/** Moving a quantity of a stackable item, of one style, between two of one character's containers. */
	static FString MakeTransferBody(
		int64 FromInventoryId,
		int64 ToInventoryId,
		int32 ItemDefId,
		int32 Quantity,
		EBackendItemStyle Style = EBackendItemStyle::Common);

	/**
	 * Moving one non-stackable item.
	 *
	 * No quantity and no source: an instance is itself, and the server knows where it is. Sending a
	 * source would be the client asserting something it read a moment ago and the server owns.
	 */
	static FString MakeTransferInstanceBody(int64 ItemInstanceId, int64 ToInventoryId);

	/**
	 * Putting an item in a slot (task 193). No slot named means wherever it fits first, which is what a
	 * double-click asks for; a drop onto a slot names it.
	 */
	static FString MakeEquipBody(int64 ItemInstanceId, TOptional<EBackendEquipmentSlot> Slot);

	/** A character's weapon trees, and what they have of them (task 231). False for a body that is not one. */
	static bool ParseWeaponBuild(const FString& Json, FBackendWeaponBuild& OutBuild);

	/**
	 * Spending points and choosing abilities, in one go (task 231). Equipped is three node keys, empty for none on that
	 * key; unset leaves the keys as they are, which is not the same as emptying them.
	 */
	static FString MakeWeaponBuildApplyBody(const TArray<FString>& Take, const TOptional<TArray<FString>>& Equipped);

	/**
	 * Taking an item out of a slot. A destination of zero names none, and the server puts it in the
	 * pockets, or the docked hangar when they are full; a drag onto a container names that one.
	 */
	static FString MakeUnequipBody(EBackendEquipmentSlot Slot, int64 ToInventoryId);

	/** JSON body for claiming a job. */
	static FString MakeClaimJobBody(int32 CharacterId, int64 JobId);

	/** JSON body for repairing one item at a station (task 196). */
	static FString MakeRepairBody(int32 CharacterId, int32 StationId, int64 ItemInstanceId);

	/**
	 * Reads what a faction standing order actually took and paid.
	 *
	 * Both out-parameters are the server's answer, not the request. The daily faucet budget can cut
	 * a sale short, so a client that assumed it sold what it asked to sell would tell the player
	 * they had parted with material still sitting in their hangar.
	 */
	static bool ParseFactionSale(const FString& Json, int32& OutQuantitySold, int64& OutPaidMinorUnits);

	/** Renders int64 minor units as credits, e.g. 123456 as "1,234.56". */
	static FString FormatCredits(int64 MinorUnits);

	/**
	 * Reads what a player typed as credits, e.g. "1,234.56" as 123456. False if it is not a price.
	 *
	 * The inverse of FormatCredits, and it exists so that no part of the interface has to know money
	 * is stored in hundredths. It was left to the Widget Blueprint to multiply by a hundred, and the
	 * first order placed through it went in at a hundredth of the intended price -- which is exactly
	 * the failure this class of conversion produces: no error, a plausible number, real money.
	 */
	static bool ParseCredits(const FString& Text, int64& OutMinorUnits);

	/** Every order a character has resting, at any station. */
	static bool ParseMyOrders(const FString& Json, TArray<FBackendMyOrder>& OutOrders);

	/** The body for withdrawing one. */
	static FString MakeCancelOrderBody(int32 CharacterId, int64 OrderId);

	/** The body of a summon: which character, and which hull of theirs. */
	static FString MakeSummonShipBody(int32 CharacterId, int64 HullItemInstanceId);

	/** Every tradeable item at a station, with whatever the market is doing with each. */
	static bool ParseMarketListings(
		const FString& Json, TArray<FBackendMarketListing>& OutListings);

	/**
	 * Parses a JSON array of resource deposits.
	 *
	 * A deposit whose direction is missing, unparseable, or the zero vector is dropped rather than
	 * defaulted. There is no sensible default for "which way from the centre" — a zero vector names
	 * no point on the sphere at all — and the alternative to dropping it is a deposit sitting at the
	 * planet's core where nobody can reach it and no error was ever reported.
	 */
	static bool ParseResourceNodes(const FString& Json, TArray<FBackendResourceNode>& OutNodes);

	/**
	 * Reads /world/creatures (task 216): every kind and every zone.
	 *
	 * A kind with an unknown temper, or no asset, is dropped, as is a zone with no usable direction, no creatures or
	 * no size: each would spawn something that behaves or stands nowhere sensible, and the log says how many came.
	 * False only when the answer is not the object it should be.
	 */
	static bool ParseCreatures(
		const FString& Json, TArray<FBackendCreatureKind>& OutKinds, TArray<FBackendCreatureZone>& OutZones);

	/**
	 * Reads the station list, including stations the server has no position for.
	 *
	 * Unplaced stations are kept rather than dropped, because "this station exists and cannot be
	 * reached" is a different thing to say than nothing at all, and a client that silently omits
	 * them makes unfinished content look like missing content.
	 */
	static bool ParseStations(const FString& Json, TArray<FBackendStation>& OutStations);

	/**
	 * Reads which station a character is docked at, or zero.
	 *
	 * A null station is the ordinary answer for anyone in flight, so it reads as zero rather than
	 * as a failure — this is polled, and treating "travelling" as an error would complain every
	 * couple of seconds for the whole journey.
	 */
	static bool ParseDockedStation(const FString& Json, int32& OutStationId);

	/**
	 * Classifies a response.
	 *
	 * @param HttpStatus Zero when the request never reached the server.
	 *
	 * Status alone decides the category; the body only supplies a message. A server that returns
	 * 200 with an error in the body would be a server bug, and treating the body as authoritative
	 * would hide it.
	 */
	static FBackendFailure ClassifyFailure(int32 HttpStatus, const FString& Body);

	/**
	 * Pulls a human-readable message out of an error body.
	 *
	 * Handles both shapes the API returns: <c>{"error": "..."}</c> from explicit conflicts, and
	 * RFC 7807 problem details, which use <c>title</c> and <c>detail</c>.
	 */
	static FString ExtractErrorMessage(const FString& Body);

private:
	/**
	 * Reads an int64 from a JSON field.
	 *
	 * JSON numbers are doubles, and a double holds only 53 bits of integer exactly. Balances are
	 * int64 minor units, so a large enough balance would silently round on the way in. Numbers
	 * beyond the exact range are therefore rejected rather than quietly mangled, and the server
	 * is free to send them as strings when it comes to that.
	 */
	static bool ReadInt64(const TSharedPtr<FJsonObject>& Object, const FString& Field, int64& OutValue);
};
