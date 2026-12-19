#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOCharge.h"
#include "SpaceMMOHeat.h"
#include "SpaceMMOBackendTypes.generated.h"

/**
 * A logged-in session.
 *
 * The token is a bearer credential: anything holding it can act as this account until it expires.
 * It lives in memory only and is deliberately never written to a save game or a config file.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendSession
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 AccountId = 0;

	/** Not exposed to Blueprint. A bearer token in a Blueprint graph is a token in a log line. */
	FString Token;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FDateTime ExpiresAt;

	bool IsValid() const { return AccountId > 0 && !Token.IsEmpty(); }
};

/**
 * Races, mirroring the server's enum.
 *
 * <strong>The numeric values are the contract.</strong> They are persisted server-side and sent
 * across the wire as integers, so reordering these silently turns every Space Orc into a Martian.
 */
UENUM(BlueprintType)
enum class EBackendRace : uint8
{
	Humanoid = 0,
	Martian = 1,
	SpaceElf = 2,
	SpaceOrc = 3,
};

/**
 * The two factions, matching the server's stored values.
 *
 * A is Humanity United and B is Tusk and Thorn (design bible section 1). Those display names come from
 * <c>GET /world/races</c> rather than living here, so a rename on the server cannot leave a stale
 * copy on this side.
 */
UENUM(BlueprintType)
enum class EBackendFaction : uint8
{
	A = 0,
	B = 1,
};

/**
 * A playable race, with the names the creation screen shows for it (task 110).
 *
 * Served by <c>GET /world/races</c>. The race-to-faction rule and the home worlds belong to the
 * server's <c>Races</c>; this is a read of them, never a second copy.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRace
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendRace Race = EBackendRace::Humanoid;

	/** "Space Elf", not "SpaceElf". */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendFaction Faction = EBackendFaction::A;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString FactionName;

	/** By key, to join against the bodies list for the world's palette. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString HomeBodyKey;

	/** Empty when the server has no such body seeded. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString HomeBodyName;
};

/**
 * A character as the server describes it.
 *
 * A read-only mirror. The client renders this and never edits it — every field here is a
 * consequence of something the server decided.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendCharacter
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendRace Race = EBackendRace::Humanoid;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendFaction Faction = EBackendFaction::A;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 HomeBodyId = 0;

	/**
	 * Balance in minor units. 100 minor units is one credit.
	 *
	 * int64, never a float. A double loses whole credits somewhere past nine quadrillion minor
	 * units, and an economy that runs for years is exactly the thing that gets there — so the
	 * client mirrors the server's representation rather than converting on receipt.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 BalanceMinorUnits = 0;

	/** Formatted for display, e.g. 1234567 minor units as "12,345.67". */
	FString FormatBalance() const;

	/**
	 * The hull this character flies, or zero for somebody on foot with no ship (ADR-0012).
	 *
	 * Zero rather than an optional, matching how every other absent id travels here: the server
	 * sends null and there is no id zero, so the two agree without a second field to say whether
	 * the first means anything.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 ActiveShipItemInstanceId = 0;

	/**
	 * The world nearest where this character was last seen, or empty for one who has never played.
	 *
	 * Worked out by the server from the position it records (task 110). Nearest by surface, so a pilot
	 * skimming a moon is reported at the moon.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString LastSeenWorld;

	/** Whether they were flying when last seen. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bLastSeenFlying = false;

	/**
	 * The owned hull they were sitting in, e.g. "Shuttle", or empty.
	 *
	 * Empty while flying is a real answer, not a missing one: the unowned prop ship has no name to give.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString LastSeenShip;
};

/** Skill categories, mirroring the server. */
UENUM(BlueprintType)
enum class EBackendSkillCategory : uint8
{
	Life = 0,
	Combat = 1,
	Pilot = 2,
};

/**
 * Where a panel sits when it is sharing the viewport.
 *
 * The station overlay and the inventory screen take a side each when both are open, and the middle
 * when either is alone. Here rather than beside the widgets for the same reason the message tone is:
 * the player controller's public header names it, and that header must not pull UMG in.
 */
UENUM(BlueprintType)
enum class ESpaceMMOPanelSide : uint8
{
	Centre,
	Left,
	Right,
};

/**
 * How a transient message should feel, without saying what colour it is.
 *
 * The tone is a fact about the message — a yield went well, a refusal did not — and the colour it
 * becomes is a decision for the Widget Blueprint. Naming it this way keeps that split, and lets
 * combat add a third tone later without touching anything that renders one.
 *
 * Here rather than beside the widget that draws it, because the player controller's public header
 * names it and that header must not drag UMG in: UMG is a private dependency of this module, and a
 * public header including it would break any module that later includes this one.
 */
UENUM(BlueprintType)
enum class ESpaceMMOMessageTone : uint8
{
	/** Something was gained. */
	Positive,

	/** Nothing was gained, and the player is being told why. */
	Warning,
};

/**
 * One skill's progress.
 *
 * Level arrives from the server rather than being derived here. The XP curve is game rules, and
 * a second implementation of it on the client is a second implementation that can disagree.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendSkill
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendSkillCategory Category = EBackendSkillCategory::Life;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 Xp = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Level = 1;

	/** XP still needed for the next level, or 0 at the cap. Served, for the same reason Level is. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 XpToNextLevel = 0;

	/**
	 * How far through the current level, 0 to 1.
	 *
	 * Negative when the server did not send it, which is not the same as zero: zero is a level just
	 * begun and draws an empty bar, while "not sent" must draw no bar at all. An older server
	 * omitting the field would otherwise have every skill on screen claiming no progress.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	float ProgressToNextLevel = -1.0f;

	/** Whether it is a weapon with a tree to spend points in (task 231): its row opens that. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasTree = false;

	/** Whether the server sent progress figures at all. */
	bool HasProgress() const { return ProgressToNextLevel >= 0.0f; }
};

/**
 * Where a stack lives, mirroring InventoryKind on the server.
 *
 * The numbers are the wire contract and a server-side test pins them, because nothing here can
 * tell a wrong value from a right one — a mismatch does not fail, it just quietly matches the
 * wrong stacks.
 */
UENUM(BlueprintType)
enum class EBackendInventoryKind : uint8
{
	/** On the character's person, and with them when they die. */
	CharacterCarried = 0,

	/** A ship's cargo hold: with the player rather than at the market. */
	ShipHold = 1,

	/** Rented storage at a station. The only place goods can back a market order. */
	StationHangar = 2,

	/**
	 * Worn (task 193): what is in the character's slots. Listed with the other containers, and never a
	 * place to drag goods into: the server refuses a transfer either way, and equipping is its own call.
	 */
	Equipped = 3,
};

/**
 * Which world's look a good has, mirroring ItemStyle on the server (task 187).
 *
 * Crafted goods take the style of their recipe's main input; a raw material's is its world's; anything
 * made from shared materials alone is Common, which shows no tag. The numbers are the wire contract,
 * pinned by the server's WireContractTests.
 */
UENUM(BlueprintType)
enum class EBackendItemStyle : uint8
{
	Common = 0,
	Terran = 1,
	Martian = 2,
	Verdant = 3,
	Grimhold = 4,
};

/**
 * A place on a character an item is worn in, mirroring EquipmentSlot on the server (task 193).
 *
 * Two weapons, armour for the three hit zones, and one slot for each tool type. The numbers are the wire
 * contract, pinned by the server's WireContractTests. Append only.
 */
UENUM(BlueprintType)
enum class EBackendEquipmentSlot : uint8
{
	Weapon1 = 0,
	Weapon2 = 1,
	Head = 2,
	Body = 3,
	Legs = 4,
	MiningTool = 5,
};

/**
 * What sort of slot an item goes in, mirroring EquipKind on the server (task 193).
 *
 * Not the same enum as the slot, and not the same numbers: a weapon goes in either of two slots. MiningTool
 * is 5 as a slot and 4 as a kind, and a client that read one as the other would put a laser in Weapon 2.
 */
UENUM(BlueprintType)
enum class EBackendEquipKind : uint8
{
	Weapon = 0,
	Head = 1,
	Body = 2,
	Legs = 3,
	MiningTool = 4,
};

/**
 * One container a character owns, whether or not anything is in it.
 *
 * Listed separately from contents because contents cannot describe an empty container, and a
 * transfer is addressed by inventory id — so a container a client cannot name is one it cannot move
 * goods into. The first haul anybody makes goes into a hold that is empty by definition.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendInventoryContainer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 InventoryId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendInventoryKind Kind = EBackendInventoryKind::CharacterCarried;

	/** Which station holds it, or zero for anything not at one. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StationId = 0;
};

/** One stack in a character's inventory. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendInventoryItem
{
	GENERATED_BODY()

	/** Which container it sits in. A transfer is addressed by this, not by kind and station. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 InventoryId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Quantity = 0;

	/**
	 * Minor units a faction standing order pays per unit, or zero if none buys it.
	 *
	 * Zero rather than an optional, because "nobody buys this" and "this is worth nothing" are the
	 * same instruction to a client deciding whether to offer the sale — and content forbids a zero
	 * price on anything a faction does buy, so the two cannot be confused.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 FactionBuyPriceMinorUnits = 0;

	/**
	 * Where the stack is.
	 *
	 * A market order can only be placed against goods sitting at the station it is placed at, so a
	 * client that could not tell a hold from a hangar would offer to sell cargo that is with the
	 * player rather than at the market.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendInventoryKind Kind = EBackendInventoryKind::CharacterCarried;

	/** Which station holds it, or zero for anything not at one. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StationId = 0;

	/**
	 * Which world's look these goods have (task 187). Part of what a stack is: one container holds
	 * Terran and Martian plate as two stacks. For a raw material, the world it comes from.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendItemStyle Style = EBackendItemStyle::Common;
};

/**
 * A station, and whichever way it is placed.
 *
 * <strong>Two ways to be somewhere, and never both.</strong> A station on a body is placed by
 * direction from that body's centre, exactly like a deposit, and carries no altitude — how far
 * out the ground is at that direction is a question <c>FPlanetTerrain::SurfacePosition</c>
 * already answers identically on both machines. A station that orbits nothing has no centre for
 * a direction to be relative to, so it carries a system coordinate instead.
 *
 * A station may also be placed no way at all, which the server allows so that one can be
 * authored before anybody decides where it stands. Nothing is drawn for it and nothing can dock
 * at it, which is a station visibly missing rather than one that accepts docking from anywhere.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendStation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Id = 0;

	/** Stable content key, e.g. <c>station_capital_hub</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	/** The body it stands on, or zero for a station that orbits nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 BodyId = 0;

	/** What it is for: TradingHub, Spaceport, Housing, Social, Capital. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Kind;

	/** False when the server has no position for it. Nothing is drawn and nothing may dock. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bPlaced = false;

	/** True when <see cref="Direction"/> is the answer, false when <see cref="Position"/> is. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bOnBody = false;

	/** Direction from the body's centre. Meaningful only when <c>bOnBody</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector Direction = FVector::ZeroVector;

	/** System-space position. Meaningful only when <c>bPlaced</c> and not <c>bOnBody</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FSystemCoordinate Position;

	/** A hundred metres, matching the server's default. Authored per station in data/universe/. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double DockingRangeKilometres = 0.1;
};

/** Which side of the order book, mirroring the server. */
UENUM(BlueprintType)
enum class EBackendOrderSide : uint8
{
	/** A bid: somebody wants to buy at or below their price. */
	Buy = 0,

	/** An ask: somebody wants to sell at or above their price. */
	Sell = 1,
};

/**
 * One resting order on the book.
 *
 * Prices are int64 minor units the whole way, never a float. A price that survives a round trip
 * through JSON as 12.34 can come back as 12.339999999999999, and in a market that eventually
 * becomes a real credit somebody is owed.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendBookEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 OrderId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	EBackendOrderSide Side = EBackendOrderSide::Buy;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 PriceMinorUnits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 QuantityRemaining = 0;

	/**
	 * Whether this is the player's own order.
	 *
	 * A flag rather than a name: who placed an order is nobody's business, and the only thing the
	 * client needs is whether taking it would be a self-trade. Matching refuses those, so a buy
	 * placed against your own ask cannot cross it and simply rests -- leaving a crossed book that
	 * reads as a broken market rather than as a rule.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	bool bIsYours = false;
};

/**
 * One tradeable item, and what a station's market is doing with it.
 *
 * <strong>The whole tradeable catalogue, not only what is for sale.</strong> A player who wants
 * ferrite and holds none could not previously discover that a market for it existed (task 105), and
 * somebody placing a buy order needs to find an item precisely because nobody is selling it.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendMarketListing
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	FString Name;

	/**
	 * Cheapest anyone will sell for, and whether anybody is.
	 *
	 * A flag rather than a sentinel price, because zero is a legal price — asks are floored at one
	 * minor unit but a bid of nothing is expressible, and "free" must never be confused with
	 * "nobody is offering".
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 BestAskMinorUnits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	bool bHasAsk = false;

	/** Most anyone will pay, and whether anybody will. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 BestBidMinorUnits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	bool bHasBid = false;

	/** How much is actually available to buy right now. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 QuantityForSale = 0;

	/**
	 * What a standing order will always pay, and whether one exists.
	 *
	 * The floor a player can always sell into. Worth showing beside a market price precisely because
	 * it is there when no market price is — an item nobody is trading yet still has a number.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 GuaranteedPriceMinorUnits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	bool bHasGuaranteed = false;
};

/**
 * One of your own orders, still resting on a book somewhere.
 *
 * <strong>Every station, not only the one being stood in.</strong> Placing an order needs a place
 * (ADR-0008); finding one you have forgotten is the opposite case, and it is the case that matters,
 * because a resting order holds goods or credits the player cannot otherwise reach.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendMyOrder
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 OrderId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 StationId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	FString StationName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	FString ItemName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	EBackendOrderSide Side = EBackendOrderSide::Buy;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 PriceMinorUnits = 0;

	/** What is left, not what was placed: a partly filled order is the one that would mislead. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 QuantityRemaining = 0;

	/** Credits locked against it. Zero for a sell order. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int64 EscrowedMinorUnits = 0;

	/** Goods held against it. Zero for a buy order. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	int32 ReservedQuantity = 0;

	/** A sell order's goods' style (task 187). A buy order takes any, and leaves this Common. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Market")
	EBackendItemStyle Style = EBackendItemStyle::Common;
};

/** One material a recipe consumes, per run. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRecipeInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Quantity = 0;

	/** A raw material's world, so a refine's ore is tagged before any is held. Common for anything crafted. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendItemStyle Style = EBackendItemStyle::Common;
};

/**
 * A recipe as the server describes it.
 *
 * <strong>Carries keys as well as ids.</strong> Ids are assigned by the database and differ between
 * any two seeded environments, so a client that remembered one would break the day the database was
 * rebuilt in a different order — and it would break by quietly building something else rather than
 * by failing. Same reasoning as looking bodies up by content key.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRecipe
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString OutputItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString OutputName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 OutputQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString SkillKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString SkillName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 RequiredLevel = 1;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 JobSeconds = 0;

	/** Empty when the recipe needs no tool. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString RequiredToolName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	TArray<FBackendRecipeInput> Inputs;

	/**
	 * The input whose style the output takes, or empty for a recipe that makes Common goods (task 187).
	 * The one input the industry panel offers a style picker on.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString MainInputKey;
};

/**
 * A job in progress.
 *
 * <strong>Whether it is finished is the server's answer, not a subtraction done here.</strong>
 * <c>bIsClaimable</c> and <c>SecondsRemaining</c> both arrive computed against the server clock. A
 * client that worked them out locally would disagree the moment the two clocks drifted, and it is
 * the server that decides — so the disagreement would show up as a claim button that does nothing.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendIndustryJob
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString RecipeKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString OutputName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 OutputQuantityTotal = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Runs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bIsClaimable = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 SecondsRemaining = 0;

	/** The style the output will have, decided when the job started (task 187). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendItemStyle OutputStyle = EBackendItemStyle::Common;
};

/**
 * Where a quest has got to, mirroring the server.
 *
 * <strong>The numeric values are the contract</strong>, as with races: they are persisted and sent
 * as integers, so reordering these silently turns finished quests into abandoned ones.
 */
UENUM(BlueprintType)
enum class EBackendQuestState : uint8
{
	InProgress = 0,
	Completed = 1,
	Abandoned = 2,

	/** Every objective met, reward not yet collected. */
	ReadyToTurnIn = 3,
};

/** What a quest step asks for, mirroring the server. */
UENUM(BlueprintType)
enum class EBackendObjective : uint8
{
	Gather = 0,
	Craft = 1,
	Refine = 2,
	Travel = 3,
	Dock = 4,
	Talk = 5,
};

/**
 * One quest in the journal, including what it currently wants.
 *
 * The step fields are empty on a quest with no active step — finished, or waiting to be handed in.
 * A journal that carried only a step number would tell a player which numbered step they were on
 * and nothing about what it asked of them.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendJournalEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString QuestKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	EBackendQuestState State = EBackendQuestState::InProgress;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString StepDescription;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	EBackendObjective StepObjective = EBackendObjective::Gather;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString StepTargetKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	int32 StepProgress = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	int32 StepRequired = 0;

	/** What handing it in pays, in minor units. Zero from a server older than task 173. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	int64 RewardMinorUnits = 0;
};

/** A quest the character could accept now. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendAvailableQuest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString QuestKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString Name;

	/** What the quest asks first, so an offer says what accepting commits to (task 173). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	FString Description;

	/** What it pays when handed in, in minor units. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Quests")
	int64 RewardMinorUnits = 0;
};

/** Who the backend says a connecting player is entitled to be. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendResolvedCharacter
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 AccountId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 CharacterId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString CharacterName;

	/**
	 * Where this character was left docked, or 0.
	 *
	 * Carried on identity because that is the moment it is needed: a docked character has to be put
	 * back at their station rather than at a default spawn, or the record and the world disagree and
	 * a restart becomes a free trip to a market they are nowhere near (task 114).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 DockedStationId = 0;

	/**
	 * Whether the backend had a position for this character at all.
	 *
	 * <strong>A flag rather than a zero test, and this is the whole of it.</strong> A character who
	 * has never been anywhere has no position; the origin is a real place, at the centre of the
	 * star system, and reading "no answer" as that place is how a new character gets teleported
	 * into the middle of nowhere on their first sign-in. The parse sets this only when the server
	 * sent all three coordinates — two and an implied zero is a point in space that looks exactly
	 * like a real one (task 147).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasLastPosition = false;

	/** Where the world last saw them, in system kilometres. Meaningless without the flag above. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector LastPositionKilometres = FVector::ZeroVector;

	/**
	 * Whether they were flying when it did, rather than stood on something.
	 *
	 * Decides which pawn they wake up in. Not the same question as whether they own a hull, which
	 * stays true while they are stood on a planet beside it.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bLastSeenFlying = false;

	/**
	 * The character's home world, or 0 (task 145). A character with no last position is stood on it,
	 * at that body's start, rather than left wherever the connection spawned.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 HomeBodyId = 0;
};

/**
 * Which hull is a character's, where it is parked, and whether they are sitting in it.
 *
 * What the game server asks so it can put a ship in the world (ADR-0012, task 115). Summoning
 * records the hull and moves it into a hangar; nothing about that puts a pawn anywhere, and the
 * party that can is the simulation.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendActiveShip
{
	GENERATED_BODY()

	/** The hull instance, or 0 for somebody who owns no ship. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 HullItemInstanceId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	/** Where it is parked, or 0 when it is not in a hangar at all. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StationId = 0;

	/** Whether the character is currently sitting in it. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bAboard = false;

	/**
	 * Whether a pawn belongs in the world for it (task 155).
	 *
	 * The flag that decides whether signing in puts a ship outside. A hull in a hangar has none, and
	 * reading the station instead is what spawned a ship somebody had deliberately docked.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bDeployed = false;

	/** Where it stands, in system kilometres. Meaningful only when <c>bDeployed</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector PositionKilometres = FVector::ZeroVector;
};

/**
 * Ground a station levels under itself, as the server sends it with that station's body (task 168).
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendTerrainPad
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString StationKey;

	/** The station's direction from the body's centre. Not necessarily unit length as served. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector Direction = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double FlatRadiusKilometres = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double BlendKilometres = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double ElevationKilometres = 0.0;
};

/** A planet or moon, as the server describes it. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendBody
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Id = 0;

	/** Stable content key, e.g. <c>body_capital</c>. What the client looks a body up by. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StarSystemId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double RadiusKilometres = 0.0;

	/**
	 * Where the body is in its system, and whether anybody has placed it.
	 *
	 * <strong>The flag is not decoration.</strong> Zero is a real place — the centre of the star
	 * system — so a position read without knowing one was sent puts a planet inside the star and
	 * looks exactly like an answer. The same trap a deployed ship's position carries a comment
	 * about, and the one task 147 documented for a character who has never been anywhere.
	 *
	 * <strong>Not in the same scale as <c>RadiusKilometres</c>.</strong> Every body is drawn at the
	 * compiled-in radius <c>USpaceMMOWorldSubsystem::StartingPlanet()</c> carries — 20 km — and
	 * these distances are authored to suit that. <c>RadiusKilometres</c> is the 1:10 figure and
	 * drives nothing here.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasSystemPosition = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector SystemPositionKilometres = FVector::ZeroVector;

	/**
	 * Where a new character of this body's race first stands, as a direction from its centre, and
	 * whether content says (task 145). Unset for a body that is nobody's home, the Capital among them.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasStart = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector StartDirection = FVector::ZeroVector;

	/**
	 * What this body's ground looks like, and whether anybody has said.
	 *
	 * A planet's look is content, the same as its radius: Ares is red oxide and Grimhold is black
	 * slag because somebody decided and wrote it down in <c>data/universe/origin.json</c>. Unpainted
	 * is a working state -- the client keeps whatever material it was configured with.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasAppearance = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FLinearColor LowColour = FLinearColor::Black;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FLinearColor HighColour = FLinearColor::White;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FLinearColor RockColour = FLinearColor::Gray;

	/** Where the height blend starts and finishes, in fractions of the body's maximum relief. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	float HeightFrom = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	float HeightTo = 1.0f;

	/** And where rock begins and finishes covering, as the sine of the slope angle. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	float SlopeFrom = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	float SlopeTo = 1.0f;

	/**
	 * The shape of this body's ground, and whether anybody has authored one.
	 *
	 * Separate from the palette because they answer different questions: the palette says what a
	 * world is made of, this says whether it is swells, hills or crags. Two planets sharing a
	 * palette and differing here read as different places.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasTerrain = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 TerrainSeed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double MaxElevationKilometres = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double BaseFrequency = 0.0;

	/**
	 * Ground this body's stations level under themselves (task 168), as served: kilometres along the
	 * surface. The paint pass turns them into angles against the radius the planet is drawn at.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	TArray<FBackendTerrainPad> TerrainPads;
};

/**
 * One owned item that does not stack — a tool, a weapon, a hull.
 *
 * Separate from FBackendInventoryItem because these are not stacks: two lasers at different
 * condition are two things, and a quantity of two would say they were one. Kept apart on the wire
 * for the same reason (ADR-0006 insures each instance against its own acquisition value).
 */
/**
 * What kind of thing an item is, mirroring <c>SpaceMMO.Domain.Items.ItemCategory</c>.
 *
 * <strong>The numbers are the contract.</strong> They arrive over the wire as integers, so a value
 * inserted in the middle on the server silently reclassifies everything after it here — a Hull
 * becoming a Weapon reads as a ship you cannot summon and a gun you cannot fire, with nothing in the
 * payload looking wrong. Append only.
 */
UENUM(BlueprintType)
enum class EBackendItemCategory : uint8
{
	Raw = 0,
	Refined = 1,
	Component = 2,
	Consumable = 3,
	Tool = 4,
	Module = 5,
	Armor = 6,
	Weapon = 7,
	Hull = 8,
};

/**
 * One material a repair takes (task 196), against what this station's hangar and the character's pockets
 * hold together, which is where a repair takes it from.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRepairMaterial
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	FString Name;

	/** Whole units this repair charges. Zero is common: a top-up's share stays on the item's tab. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 Units = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 Held = 0;

	/** What stays on the item's tab after, in ten-thousandths of a unit. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 OwedAfterTenThousandths = 0;
};

/**
 * One damaged item at this station, what repairing it does and what it costs (task 196).
 *
 * <strong>Every number is the server's.</strong> The maximum's fall, the tab's carried fractions and the
 * rounding of the credits are rules a client would have to copy exactly to show the right price, and a
 * copy that drifted would be a button that charges something else.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRepairQuote
{
	GENERATED_BODY()

	/** What the repair names. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int64 ItemInstanceId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	EBackendItemCategory Category = EBackendItemCategory::Raw;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	EBackendItemStyle Style = EBackendItemStyle::Common;

	/** Where it is: Equipped (worn), CharacterCarried (pockets) or StationHangar (this station's). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	EBackendInventoryKind Kind = EBackendInventoryKind::CharacterCarried;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 Condition = 0;

	/** Kept finer than whole points so a small repair is not rounded away: 9820 is a maximum of 98.20. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 MaxConditionHundredths = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 ConditionAfter = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 MaxConditionAfterHundredths = 0;

	/** This repair destroys the item instead, and charges nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	bool bWornOut = false;

	/** False when nothing makes the item, so nothing prices its repair and the server refuses it. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	bool bPriced = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	TArray<FBackendRepairMaterial> Materials;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int64 CreditsMinorUnits = 0;
};

/** What a repair did: the server's answer, which is what the player is told. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRepairResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int64 ItemInstanceId = 0;

	/** Worn out: the item is gone and nothing was charged. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	bool bDestroyed = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 Condition = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int32 MaxConditionHundredths = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Industry")
	int64 CreditsMinorUnits = 0;
};

USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendItemInstance
{
	GENERATED_BODY()

	/** Which container it sits in. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 InventoryId = 0;

	/** Server-side id. What a transfer names. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemKey;

	/** What to call it to a player, e.g. "Crude Mining Laser". */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	/** 0 to 100. Below a threshold the item is unusable until repaired. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Condition = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendInventoryKind Kind = EBackendInventoryKind::CharacterCarried;

	/** Set for a station hangar; zero for anything that travels with its owner. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StationId = 0;

	/**
	 * For a hull, whether it is standing in the world rather than put away (task 155).
	 *
	 * <strong>Not implied by <see cref="StationId"/>, which is the whole reason it exists.</strong>
	 * A ship summoned to a station and a ship docked at one are the same row — both sit in that
	 * station's hangar — and until docking removed pawns the two were the same world as well. The
	 * Ships tab read the station alone and so refused to summon a ship that had been put away,
	 * saying it was "already here"; it was, in a building, invisible.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bDeployed = false;

	/**
	 * What kind of thing this is, so a hull can be told from a tool.
	 *
	 * The key looks like it would do the job and does not: <c>hull_shuttle</c> against
	 * <c>shuttle_hull_section</c> is one Component away from a prefix match being wrong, and it is
	 * already shipped.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendItemCategory Category = EBackendItemCategory::Raw;

	/** Which world's look it has, decided when it was made (task 187). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendItemStyle Style = EBackendItemStyle::Common;

	/** Whether it is in a slot (task 193). When false, EquippedSlot means nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bEquipped = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendEquipmentSlot EquippedSlot = EBackendEquipmentSlot::Weapon1;

	/** Whether it is worn at all: a weapon, armour or a tool. When false, EquipsAs means nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bEquippable = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendEquipKind EquipsAs = EBackendEquipKind::Weapon;
};

/**
 * A deposit on a body, as the server describes it.
 *
 * <strong>A direction, never a position.</strong> The server says which way the deposit lies from
 * the body's centre and stops there, because how far out the ground is at that direction is a
 * question <c>FPlanetTerrain::SurfacePosition</c> already answers identically on both machines. A
 * transmitted position would be a second answer, free to disagree the moment terrain configuration
 * changed — and the deposit would end up buried or floating with nothing in the payload looking
 * wrong.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendResourceNode
{
	GENERATED_BODY()

	/** Server-side id. What a gather request names. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 Id = 0;

	/** Stable content key, e.g. <c>node_terra_ferrite_a</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 BodyId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemKey;

	/** What to call it in the world, e.g. "Ferrite Ore". */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemName;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString SkillKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 RequiredLevel = 1;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 QuantityMax = 0;

	/** Unit vector from the body's centre. Normalised server-side on content load. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FVector Direction = FVector::ZeroVector;

	/** Tool this deposit needs, empty for bare hands. Machine-readable half. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString RequiredToolKey;

	/**
	 * What to call that tool to a player, e.g. "Crude Mining Laser".
	 *
	 * Carried so a deposit can say what it wants before it is swung at. The refusal is correct but
	 * it arrives afterwards, and knowing you need a laser is only useful while there is still time
	 * to go and craft one.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString RequiredToolName;

	/** Whether working this deposit needs a tool at all. */
	bool NeedsTool() const { return !RequiredToolKey.IsEmpty(); }
};

/**
 * Where on a body a hit landed, mirroring HitZone on the server (task 194).
 *
 * Sent by the dedicated server to the API as a number; pinned by the server's WireContractTests. Append only.
 */
UENUM(BlueprintType)
enum class EBackendHitZone : uint8
{
	Head = 0,
	Body = 1,
	Legs = 2,
};

/** Which side of the target a shot came from, mirroring HitFacing on the server. */
UENUM(BlueprintType)
enum class EBackendHitFacing : uint8
{
	Front = 0,
	Side = 1,
	Back = 2,
};

/**
 * Why this window's time on the server is over (task 199). Held for the rest of the run: a client that has lost its
 * server shows why, and never carries on as an offline game of its own.
 */
UENUM(BlueprintType)
enum class ESpaceMMOSessionEnd : uint8
{
	None = 0,

	/** The same account signed in from another window or computer, and the newest sign-in wins. */
	SignedInElsewhere = 1,

	/** Any other way of losing the server: stopped, crashed, unreachable. */
	LostConnection = 2,
};

/** The weapon a character would fire: what is in Weapon 1 (task 194). */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendWeapon
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 ItemInstanceId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString ItemKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Name;

	/** The skill it levels: <c>laser_rifle</c>. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString SkillKey;

	/** A basic attack's damage on the body from the front, before armour. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Damage = 0;

	/** The least time between two basic attacks. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 CooldownMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 RangeMetres = 0;

	/** How it heats (task 232); every rate zero for a weapon without heat. */
	FSpaceMMOHeatRates Heat;

	/** Its heavy attack (task 232), the click held; a charge time of zero for a weapon without one. */
	FSpaceMMOHeavyRates Heavy;

	/** The abilities its holder has on Q, R and F, by tree node key, empty for none (task 231). None from an older API. */
	TArray<FString> Abilities;
};

/** What a place in a weapon's tree is: the C#'s <c>WeaponNodeKind</c>, number for number. */
enum class EBackendWeaponNodeKind : uint8
{
	Active = 0,
	Upgrade = 1,
	Passive = 2,
	Capstone = 3,
};

/** A place in a weapon's tree, from /characters/{id}/weapons/{skill}/tree (task 231). */
struct SPACEMMOBACKEND_API FBackendWeaponNode
{
	FString Key;
	FString Name;
	FString TreeKey;
	FString TreeName;

	/** What the tree is about, beside its name: "Every shot counts". */
	FString TreeTheme;

	EBackendWeaponNodeKind Kind = EBackendWeaponNodeKind::Passive;

	/** The key of the active an upgrade belongs to; empty for every other kind. */
	FString Upgrades;

	/** What it does, for the player. */
	FString Effect;

	/** How long an active waits between uses, for the player to read; nothing for every other kind. */
	int32 CooldownSeconds = 0;
};

/** A weapon's trees, and what this character has taken and equipped (task 231). */
struct SPACEMMOBACKEND_API FBackendWeaponBuild
{
	/** Abilities equipped at a time: Q, R and F. */
	static constexpr int32 SlotCount = 3;

	FString SkillKey;
	FString Name;
	int32 Level = 0;

	/** Points its level has given, spent or not. One is spent for each node taken. */
	int32 Points = 0;

	/** Points the weapon gives in all, and the level of the next; nothing once it has given them all. */
	int32 PointCount = 0;
	int32 NextPointLevel = 0;

	/** Points in a tree, other than the capstone's own, before its capstone opens. */
	int32 PointsBeforeCapstone = 0;

	TArray<FString> Taken;

	/** By node key, empty for none. */
	TArray<FString> Equipped;

	/** What taking every point back costs now. */
	int64 ResetMinorUnits = 0;

	/** In the order to draw them, one tree after the other. */
	TArray<FBackendWeaponNode> Nodes;
};

/** An attack on record, as a game server a character joins is told of it (task 205). */
struct FBackendRecentAttack
{
	int32 AttackerCharacterId = 0;
	int32 TargetCharacterId = 0;

	/** By the API's clock when it answered. */
	double SecondsAgo = 0.0;
};

/** A character's health now, and what they would fire, as the game server reads it (task 194). */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendCombatStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 CharacterId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Health = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 MaxHealth = 0;

	/** Whether Weapon 1 holds a weapon that works. When false, Weapon means nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bHasWeapon = false;

	/** How long ago they last dealt or took damage; negative for never. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	double SecondsSinceCombat = -1.0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FBackendWeapon Weapon;

	/** The stamina pool their stamina level gives them (task 101); 0 when the answer did not say. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 MaxStamina = 0;

	/** Their side, from their race: what a game server judging their fights needs (task 205). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendFaction Faction = EBackendFaction::A;

	/** Whether new-player protection covers them (ADR-0008). */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bProtected = false;

	/** Attacks by or on them still inside the retaliation window, and how long ago each was. */
	TArray<FBackendRecentAttack> RecentAttacks;
};

/**
 * The system's faction space, as <c>/combat/rules</c> serves it for a game server to judge hits by (ADR-0018, task
 * 205). The window is .NET ticks, which are FTimespan's.
 */
struct FBackendCombatRules
{
	FVector CapitalKilometres = FVector::ZeroVector;
	double SafeRadiusKilometres = 0.0;
	double ContestedRadiusKilometres = 0.0;
	FVector FactionADirection = FVector::ZeroVector;
	int64 RetaliationTicks = 0;
};

/** One hit the game server decided and applied, for its report. Damage is what it took off. */
struct FBackendFightReportHit
{
	int32 AttackerCharacterId = 0;
	int32 TargetCharacterId = 0;
	FString WeaponSkillKey;
	int32 Damage = 0;
	bool bKilled = false;

	/** UTC. */
	FDateTime At;
};

/** A fighter's health as the game server holds it, as of LastCombatAt (UTC). */
struct FBackendFightReportFighter
{
	int32 CharacterId = 0;
	int32 Health = 0;
	FDateTime LastCombatAt;
};

/**
 * What a game server's fight did since its last report (ADR-0018 point 3), under the id it gave it: sent again with
 * the same id, it is applied once.
 */
/** Someone a creature's kill pays, and the weapon skill they last hurt it with (task 218). */
struct FBackendFightReportPayee
{
	int32 CharacterId = 0;
	FString WeaponSkillKey;

	bool operator==(const FBackendFightReportPayee& Other) const
	{
		return CharacterId == Other.CharacterId && WeaponSkillKey == Other.WeaponSkillKey;
	}
};

/**
 * A creature killed (task 218): its kind, when (UTC), and everyone who hurt it since it was last whole. The API pays
 * each the kind's kill XP; how much is content's, not the game server's to say.
 */
struct FBackendFightReportCreatureKill
{
	FString CreatureKey;
	FDateTime At;
	TArray<FBackendFightReportPayee> Payees;
};

/** A character a creature killed (task 218), when (UTC). */
struct FBackendFightReportKilledByCreature
{
	int32 CharacterId = 0;
	FString CreatureKey;
	FDateTime At;
};

struct FBackendFightReport
{
	FGuid Id;
	TArray<FBackendFightReportHit> Hits;
	TArray<FBackendFightReportFighter> Fighters;
	TArray<FBackendFightReportCreatureKill> CreatureKills;
	TArray<FBackendFightReportKilledByCreature> KilledByCreatures;
};

/** What a report did: each fighter's maximum health after it, and the deaths it recorded. */
struct FBackendFightReportAnswer
{
	FGuid Id;

	/** It had been applied already, and this is the first answer. */
	bool bRepeat = false;

	TMap<int32, int32> MaxHealthByCharacter;

	/** Characters it recorded dead, by another's hand or a creature's. */
	TArray<int32> Deaths;

	TArray<int32> Unknown;

	/** Kinds of creature it named that the API's content does not have, whose kills paid nothing (task 218). */
	TArray<FString> UnknownCreatures;
};

/** What stamina a character spent earned, and the pool their stamina level now gives them (task 101). */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendStaminaSpent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 CharacterId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 XpAwarded = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Level = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 MaxStamina = 0;
};

/**
 * What a hit did, or why it did nothing (task 194).
 *
 * A refusal is an ordinary answer -- the rules said no (<c>not_allowed</c>), the shooter holds nothing that fires
 * (<c>no_weapon</c>), or the target was already dead -- and arrives as a 200 with Refusal set.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendHitResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bLanded = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Refusal;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Damage = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 TargetHealth = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 TargetMaxHealth = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bKilled = false;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString WeaponSkillKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 WeaponXp = 0;
};

/** Where a character came back after dying (task 194). */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendRespawn
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 StationId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString StationKey;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Health = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 MaxHealth = 0;
};

/**
 * What one gathering attempt actually yielded.
 *
 * A zero quantity is a success, not a failure: it means too little time has passed since this
 * character last gathered, or the deposit is spent. Both are ordinary states to render — "nothing
 * yet" rather than "something went wrong" — which is why they arrive as a 200 with an empty result
 * instead of an error.
 */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendGatherResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 ItemDefId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 Quantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int64 XpAwarded = 0;

	/** What the deposit still holds. Zero means this attempt exhausted it. */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 NodeRemaining = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bDepleted = false;

	/**
	 * True if the swing was stopped by a full pack rather than by time or by an empty deposit.
	 *
	 * The three reasons a gather yields nothing are not interchangeable, and two of them are worth
	 * waiting out while this one never is.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	bool bNoRoom = false;
};

/**
 * Why a request failed.
 *
 * Distinguished because the client should react differently to each: a transport failure is worth
 * retrying, an authentication failure means logging in again, and a rejection means showing the
 * player what the server said.
 */
UENUM(BlueprintType)
enum class EBackendError : uint8
{
	/** No error. */
	None = 0,

	/** Never reached the server — no connection, DNS failure, timeout. */
	Transport = 1,

	/** 401. The token is missing, expired, or forged. */
	Unauthenticated = 2,

	/** 404. Either genuinely absent, or somebody else's and deliberately indistinguishable. */
	NotFound = 3,

	/** 4xx the server explained: validation failure, conflict, a rule the request broke. */
	Rejected = 4,

	/** 5xx, or a body that did not parse. The server is wrong, not the caller. */
	Server = 5,
};

/** A failed request, with whatever the server was willing to say about it. */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FBackendFailure
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	EBackendError Error = EBackendError::None;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	int32 HttpStatus = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Message;

	/**
	 * What a refusal says for code, "not_docked" or "insufficient_items", where the server gave one.
	 * Empty otherwise. Message is often written for a log, with ids in it; this is what a client can act on.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Backend")
	FString Reason;
};

/** How a creature treats a player who comes near (task 216). C#'s CreatureTemper; served by name. */
enum class EBackendCreatureTemper : uint8
{
	Hostile = 0,
	Neutral = 1,
	Skittish = 2,
};

/** A kind of creature, from /world/creatures (task 216). */
struct SPACEMMOBACKEND_API FBackendCreatureKind
{
	FString Key;
	FString Name;

	/** The folder its mesh and clips are in: /Game/Creatures/&lt;Asset&gt;/. */
	FString Asset;

	EBackendCreatureTemper Temper = EBackendCreatureTemper::Neutral;
	int32 Health = 0;
	double WalkMetresPerSecond = 0.0;
	double RunMetresPerSecond = 0.0;

	/** How near a player has to come before it notices them. */
	double NoticeMetres = 0.0;

	/** How far past the edge of its zone it follows before giving up. */
	double ChaseMetres = 0.0;

	int32 RespawnSeconds = 0;

	/**
	 * Its plain attack (task 218): the clip, what each blow takes off and seconds from the start of one to the next.
	 * When each blow lands is the clip's (ASpaceMMOCreatureActor::ClipBlowSeconds).
	 */
	FString AttackClip;
	int32 AttackDamage = 0;
	double AttackEverySeconds = 0.0;
};

/** Where creatures of one kind live, from /world/creatures (task 216). */
struct SPACEMMOBACKEND_API FBackendCreatureZone
{
	FString Key;

	/** The body, by the key its planet actor holds. */
	FString BodyKey;

	FString CreatureKey;
	int32 Count = 0;
	double RadiusMetres = 0.0;

	/** The zone's centre, a unit direction from the body's centre. */
	FVector Direction = FVector::ZeroVector;
};

