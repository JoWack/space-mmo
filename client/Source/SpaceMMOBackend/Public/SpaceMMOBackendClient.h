#pragma once

#include "CoreMinimal.h"
#include "Net/Core/Connection/NetEnums.h"
#include "SpaceMMOBackendTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SpaceMMOBackendClient.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBackendSessionChanged, bool, bIsSignedIn);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBackendFailed, const FBackendFailure&, Failure);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendCharactersLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendRacesLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBackendCharacterCreated, int32, CharacterId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBackendCharacterRefused, const FString&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendCharacterStateLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendDepositsLoaded);
DECLARE_MULTICAST_DELEGATE(FOnBackendCreaturesLoaded);

/**
 * A summon the server accepted, and the name of the ship that arrived.
 *
 * Carries the name so the message a player reads says which ship it was. The name comes from the
 * row they pressed rather than from a second request: it is display text on a decision that has
 * already been made, and the server's answer to "which hull is now yours" is the id, which is the
 * part that has to be right.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBackendShipSummoned, const FString&, ShipName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendBodiesLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendStationsLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnBackendGathered, int32, CharacterId, const FBackendGatherResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnBackendIndustryChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnBackendIndustryMessage, const FString&, Message, bool, bSucceeded);

/**
 * The client's connection to the game server.
 *
 * A game instance subsystem, so the session survives level transitions — travelling to a new map
 * must not log the player out — while still being torn down cleanly when the game ends.
 *
 * <strong>Everything here is a request, never an assertion.</strong> The client asks the server
 * for state and renders what comes back. There is no method to set a balance, award XP, or
 * complete a quest, because the client is not permitted to know those things before the server
 * does (ADR-0003).
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOBackendClient : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	virtual void Deinitialize() override;

	/**
	 * Records that this window's session on the server is over, and why (task 199). The first reason holds: the
	 * server says "signed in elsewhere" before the connection drops, and the drop must not overwrite it.
	 */
	void EndSession(ESpaceMMOSessionEnd Reason);

	/** Why the session ended, or None while it has not. Survives the map change that follows a disconnect. */
	ESpaceMMOSessionEnd GetSessionEnd() const { return SessionEnd; }

	/**
	 * Whether a network failure means this machine lost its server (task 199): a client's game connection, or the one
	 * it was making. A server's failures are other people's connections, and a beacon or a replay is not the game.
	 */
	static bool LosesTheServer(bool bDriverIsServer, FName DriverName);

	/** Where the API lives. Defaults to the local development server. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void SetBaseUrl(const FString& InBaseUrl);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	FString GetBaseUrl() const { return BaseUrl; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	bool IsSignedIn() const { return Session.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	int32 GetAccountId() const { return Session.AccountId; }

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void Register(const FString& Email, const FString& Password);

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void LogIn(const FString& Email, const FString& Password);

	/**
	 * Writes the current session to disk so the next launch does not ask again.
	 *
	 * <strong>A bearer token in a plain file.</strong> That is a real cost and it is the reason this
	 * is a choice rather than something done automatically: anything that can read the file can act
	 * as this account until the token expires. It goes in <c>Saved/</c> rather than beside the
	 * source, so it is neither committed nor synced.
	 *
	 * The alternative was retyping a password on every launch of a game somebody plays on their own
	 * machine, which is worse for a hobby project and better for a shipped one. Revisit when there
	 * is a shipped one.
	 */
	void RememberSession() const;

	/**
	 * Restores a session written by RememberSession, if one is there and has not expired.
	 *
	 * @return True when a usable session was restored, so the caller can skip asking.
	 */
	bool RestoreRememberedSession();

	/** Forgets a remembered session and signs out. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Identity")
	void SignOut();

	/** Forgets the session locally. The token stays valid server-side until it expires. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void LogOut();

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchCharacters();

	/**
	 * Asks the server for a new character, and answers on OnCharacterCreated or OnCharacterRefused.
	 *
	 * <strong>Its own two delegates, not OnFailed.</strong> A refused name belongs to the screen the
	 * name was typed on, which shows it verbatim under the list (task 110); OnFailed after sign-in is
	 * the transient notice line, which is the wrong place and disappears.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void CreateCharacter(const FString& Name, EBackendRace Race);

	/** Loads every playable race, named. Unauthenticated: an account with no character needs them. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchRaces();

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendRace>& GetRaces() const { return Races; }

	/** Loads skills and inventory for a character. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void SelectCharacter(int32 CharacterId);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendCharacter>& GetCharacters() const { return Characters; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendSkill>& GetSkills() const { return Skills; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendInventoryItem>& GetInventory() const { return Inventory; }

	/**
	 * Owned items that do not stack — tools, weapons, hulls.
	 *
	 * Held apart from the stacks because they are apart on the wire and apart in the database, and
	 * flattening them here would lose the condition that makes each one itself.
	 */
	const TArray<FBackendItemInstance>& GetItemInstances() const { return ItemInstances; }

	/**
	 * Every container the character owns, whether or not anything is in it.
	 *
	 * Needed because a transfer is addressed by inventory id and contents cannot describe an empty
	 * container — which is where a first haul goes.
	 */
	const TArray<FBackendInventoryContainer>& GetContainers() const { return Containers; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	int32 GetSelectedCharacterId() const { return SelectedCharacterId; }

	/**
	 * Gathers on behalf of a character, as the game server rather than as that player.
	 *
	 * <strong>Only ever call this with authority.</strong> It presents the game server's service
	 * credential, which lets it act for any character — the whole point being that the server has
	 * already checked the player is standing next to the deposit, which is a fact no client can be
	 * trusted to report. Called from a client it would still be refused, because a client has no
	 * secret to present, but it has no business being called there at all.
	 *
	 * @param StationId Where the ore is stored.
	 */
	DECLARE_DELEGATE_OneParam(FOnGatherComplete, const FBackendGatherResult&);

	/**
	 * A refused gather, handed back to whoever asked for it.
	 *
	 * Needed because gathering is a <em>service</em> call: the dedicated server makes it, so the
	 * refusal arrives on the server and OnFailed broadcasts there, where there is no player to tell.
	 * On a listen server or in standalone the same machine is both and the notice appeared anyway,
	 * which is exactly why this was believed to work.
	 */
	DECLARE_DELEGATE_OneParam(FOnGatherFailed, const FBackendFailure&);

	void GatherAsServer(
		int32 CharacterId,
		int64 ResourceNodeId,
		FOnGatherComplete OnComplete = FOnGatherComplete(),
		FOnGatherFailed OnRefused = FOnGatherFailed());

	/**
	 * Reports a hit the game server traced, for the API to judge (task 194). Service only: a hit is a fact about
	 * where two bodies were, which only the simulation knows.
	 */
	void HitAsServer(
		int32 AttackerCharacterId,
		int32 TargetCharacterId,
		EBackendHitZone Zone,
		EBackendHitFacing Facing,
		const FVector& PositionKilometres,
		TFunction<void(const FBackendHitResult&)> OnResult,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Reads a character's health and the weapon in Weapon 1, for the server to replicate and fire with. */
	void FetchCombatStatusAsServer(
		int32 CharacterId,
		TFunction<void(const FBackendCombatStatus&)> OnStatus,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Tells the API how much stamina a character spent since the last report, in whole points, for stamina XP; the
	 * answer carries the pool their level now gives them (task 101). Service only, as hits are.
	 *
	 * @return False when nothing was sent (no service secret, no character, a negative count), so a caller holding
	 *         a report in flight knows no answer is coming.
	 */
	bool ReportStaminaSpentAsServer(
		int32 CharacterId,
		int32 Spent,
		TFunction<void(const FBackendStaminaSpent&)> OnSpent,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr,
		const FGuid& ReportId = FGuid());

	/** Reads the faction space hits are judged by (ADR-0018, task 205). Service only. */
	void FetchCombatRulesAsServer(
		TFunction<void(const FBackendCombatRules&)> OnRules,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Sends a fight's report (ADR-0018 point 3, task 205): applied once by its id, so the same report may be sent again
	 * after a failure. Service only.
	 *
	 * @return False when nothing was sent (no service secret), so a caller holding a report knows no answer is coming.
	 */
	bool ReportFightAsServer(
		const FBackendFightReport& Report,
		TFunction<void(const FBackendFightReportAnswer&)> OnAnswer,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Brings a dead character back at the station they last docked at (ADR-0016). */
	void RespawnAsServer(
		int32 CharacterId,
		TFunction<void(const FBackendRespawn&)> OnRespawn,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Takes what a character's death costs (task 103), with the dropped half's crate where the body fell. Service
	 * only, as hits are. Defined in SpaceMMOBackendClientDeaths.cpp.
	 */
	void CostDeathAsServer(
		int32 CharacterId,
		const FVector& CratePositionKilometres,
		TFunction<void(const struct FBackendDeathCosts&)> OnCosts,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Every crate that can still be looted, for a game server putting them in the world. */
	void FetchLootContainersAsServer(
		TFunction<void(const TArray<struct FBackendLootContainer>&)> OnContainers,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Takes from a crate into a character's pockets: the stacks named, or everything that fits when none are. */
	void LootAsServer(
		int64 ContainerId,
		int32 CharacterId,
		const TArray<struct FBackendLootItem>& Wanted,
		TFunction<void(const struct FBackendLootResult&)> OnResult,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** True if a service secret was found, so the server can actually act. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	bool HasServiceSecret() const { return !ServiceSecret.IsEmpty(); }

	/** The session token, so the client can present it to the game server. Never logged. */
	FString GetSessionToken() const { return Session.Token; }

	/**
	 * Reports a resolved identity, or a character id of zero when the backend refused.
	 *
	 * Carries the whole answer rather than a parameter per field. It grew a fourth on task 114 and
	 * three more on 147, and every one of them is a fact about a connecting player that something
	 * downstream has to place — which is a struct.
	 */
	DECLARE_DELEGATE_OneParam(FOnCharacterResolved, const FBackendResolvedCharacter& /*Resolved*/);

	/**
	 * Asks the backend whether a token really entitles its bearer to a character.
	 *
	 * Server-side only: it presents the service credential, because this is the game server's
	 * question. See ResolveCharacterAsync on the API for why it is not a player's to ask.
	 */
	void ResolveCharacterAsServer(
		const FString& Token, int32 ClaimedCharacterId, FOnCharacterResolved OnResolved);

	/**
	 * Records where a character is now, so signing back in puts them there (task 147).
	 *
	 * <strong>Server-side only, and that is the design rather than a detail.</strong> It presents
	 * the service credential because it is stating a position, and a client that could state its
	 * own position could state any of them — which would turn "you come back where you left off"
	 * into a teleport to anywhere in the game. The API refuses a player token here for the same
	 * reason it refuses one on docking.
	 *
	 * Fire and forget: a lost write costs the last few seconds of travel, and there is nothing
	 * useful to do about one that a later write does not already do.
	 */
	void RecordWhereaboutsAsServer(
		int32 CharacterId, const FVector& PositionKilometres, bool bFlying);

	/** Reports which hull a character has and where it is parked. */
	DECLARE_DELEGATE_OneParam(FOnActiveShipResolved, const FBackendActiveShip& /*Ship*/);

	/**
	 * Asks which ship this character has, so the server can put a pawn where it is parked.
	 *
	 * Service credential, because the caller is the simulation deciding what exists in the world.
	 * The same question with a player's own token answers a screen; with this one it answers
	 * "what do I have to spawn".
	 */
	void FetchActiveShipAsServer(int32 CharacterId, FOnActiveShipResolved OnResolved);

	/**
	 * Records that a character has climbed into one of their hulls, or stepped out (ADR-0012).
	 *
	 * <strong>Service credential, unlike summoning, and the difference decides a rule.</strong>
	 * Summoning is a request whose every fact the server can check from its own rows. Being aboard
	 * is a fact about where a body is in the world, which only the simulation knows — and it opens
	 * a hold, so a client that could assert it could open its own cargo from anywhere in the game.
	 */
	void BoardAsServer(int32 CharacterId, int64 HullItemInstanceId);

	void DisembarkAsServer(int32 CharacterId);

	/**
	 * Parks the hull a character is aboard in a station's hangar, and steps them out of it.
	 *
	 * <strong>Sent only when the pawn actually left the world (task 153).</strong> ADR-0012 says a
	 * parked ship's inventory <em>is</em> the station hangar it was left in, so this is the record
	 * catching up with a ship that is no longer standing on the apron. Sending it for a dock that
	 * left the ship where it was -- a station with no ground to step out onto -- would put a hull
	 * inside a building it is parked beside, which is the disagreement this exists to remove.
	 */
	void StowAsServer(int32 CharacterId, int64 HullItemInstanceId, int32 StationId);

	/** Writes down where a hull is standing in the world, in system kilometres (task 155). */
	void RecordShipWhereaboutsAsServer(
		int32 CharacterId, int64 HullItemInstanceId, const FVector& Kilometres);

	/** Loads every body in the starting system. Unauthenticated, like the deposits. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchBodies();

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendBody>& GetBodies() const { return Bodies; }

	/**
	 * Finds a body by its content key, e.g. <c>body_capital</c>.
	 *
	 * By key rather than by id, because ids are assigned by the database and differ between any two
	 * seeded environments. A hard-coded id works until the day the database is rebuilt in a
	 * different order, and then places the world's deposits on the wrong planet.
	 *
	 * @return False if no such body has been loaded.
	 */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	bool FindBodyByKey(const FString& Key, FBackendBody& OutBody) const;

	/**
	 * Loads every deposit in the system, each naming the body it is on.
	 *
	 * All of them at once rather than per body, the way stations are. It took a body id until
	 * 13 September, and the world had ore on exactly one world because of it: this was called
	 * once, for the configured starting body, and the other four -- reachable since task 157 --
	 * arrived with a station and nothing to mine (task 158). The dedicated server hosts every
	 * player on every body at once, so the natural unit is the system, and one response cannot
	 * race itself the way five filling one list would.
	 *
	 * Unauthenticated, and deliberately so — the endpoint is public, which means the dedicated
	 * server can call it without holding any player's token. The server is not a player and has no
	 * business having a session; if placing the world required one, it would need credentials of
	 * its own purely to ask where the ore is.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchDeposits();

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendResourceNode>& GetDeposits() const { return Deposits; }

	/** Fetches /world/creatures (task 216): what lives where, for the game server to spawn. Public, like deposits. */
	void FetchCreatures();

	const TArray<FBackendCreatureKind>& GetCreatureKinds() const { return CreatureKinds; }

	const TArray<FBackendCreatureZone>& GetCreatureZones() const { return CreatureZones; }

	/** After FetchCreatures's answer is read, whatever it held. */
	FOnBackendCreaturesLoaded OnCreaturesLoaded;

	/**
	 * Loads every station in the system, wherever it is.
	 *
	 * All of them at once rather than per body, because the stations that matter most to a pilot
	 * are the ones attached to no body at all, and a route keyed by body could never return those.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchStations();

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	const TArray<FBackendStation>& GetStations() const { return Stations; }

	/**
	 * Records that a character has docked, as the game server.
	 *
	 * Service-credential only, like gathering. Where a ship is is the simulation's to know, and a
	 * client asking to be docked is a client asserting a position (ADR-0003).
	 */
	void DockAsServer(int32 CharacterId, int32 StationId);

	void UndockAsServer(int32 CharacterId);

	/** Reads where this character is docked. A player's own token, since it is their business. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void FetchDockedStation(int32 CharacterId);

	/** The station last reported, or zero when not docked. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Backend")
	int32 GetDockedStationId() const { return DockedStationId; }

#if !UE_BUILD_SHIPPING
	/**
	 * Fills what the panels read with a made-up character -- holdings, skills, a market and two orders --
	 * docked at Borlash, for looking at the panels without a server (task 173).
	 *
	 * A look, not a session: nothing is sent, the next real response replaces it, and it is never in a
	 * shipping build. Said in the log, so a screenshot of sample data cannot pass for a real one.
	 */
	void UseSampleDataForLook();

	/** REPAIRS with nothing in it (task 196): nothing damaged, or not answered yet. */
	void ClearRepairsForLook(bool bAnswered);
#endif

	/**
	 * Loads the recipe catalog. Unauthenticated, like bodies and deposits.
	 *
	 * What can be built is authored content, identical for everyone, so requiring a token would
	 * only mean everyone reads it with one.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Industry")
	void FetchRecipes();

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Industry")
	const TArray<FBackendRecipe>& GetRecipes() const { return Recipes; }

	/** Loads this character's running jobs. Needs the player's own token. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Industry")
	void FetchJobs(int32 CharacterId);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Industry")
	const TArray<FBackendIndustryJob>& GetJobs() const { return Jobs; }

	/**
	 * Starts a job, as the player rather than as the game server.
	 *
	 * <strong>Unlike gathering, this needs no help from the game server.</strong> Gathering had to
	 * be relayed because "is this player standing next to that deposit" is a fact only the game
	 * server knows. Crafting has no such precondition today: the backend already checks ownership,
	 * skill, tools, materials and funds, and it checks them against its own state rather than
	 * against anything the client says.
	 *
	 * That changes the day docking exists. The station should then come from the server's view of
	 * where the player is, not from this call.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Industry")
	void StartJob(int32 CharacterId, int32 RecipeId, int32 StationId, int32 Runs);

	/**
	 * Starts a job making its main input from one style, as the industry panel's picker chose (task 187).
	 * Unset leaves the server to take the style held most of, which is what StartJob does.
	 */
	void StartJobInStyle(
		int32 CharacterId, int32 RecipeId, int32 StationId, int32 Runs, TOptional<EBackendItemStyle> MainInputStyle);

	/**
	 * Moves goods between two of this character's own containers.
	 *
	 * <strong>Every rule lives on the server.</strong> Ownership of both containers, presence at any
	 * station hangar involved, and the cost basis travelling with the goods are all enforced there
	 * (task 99) — so a refusal is the normal way to learn a move was not allowed, and its reason is
	 * worth showing rather than swallowing.
	 *
	 * Inventory is refetched on success rather than adjusted locally. A client that moved its own
	 * copy would be right nearly always, and "nearly" is how a display starts disagreeing with the
	 * database.
	 */
	void TransferStack(
		int32 CharacterId,
		int64 FromInventoryId,
		int64 ToInventoryId,
		int32 ItemDefId,
		int32 Quantity,
		EBackendItemStyle Style,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Moves one non-stackable item. It carries its own condition, so it moves whole. */
	void TransferInstance(
		int32 CharacterId,
		int64 ItemInstanceId,
		int64 ToInventoryId,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Puts an item in a slot (task 193): the one named, or wherever it fits first. What was there comes out
	 * to where the new one came from; the server decides that, and the refreshed inventory shows it.
	 */
	void Equip(
		int32 CharacterId,
		int64 ItemInstanceId,
		TOptional<EBackendEquipmentSlot> Slot,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr,
		TFunction<void()> OnEquipped = nullptr);

	/** Reads a weapon's trees and what this player's character has of them (task 231). */
	void FetchWeaponBuild(
		int32 CharacterId,
		const FString& SkillKey,
		TFunction<void(const FBackendWeaponBuild&)> OnBuild,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Spends a point on each node, and puts abilities on Q, R and F when Equipped is set: all of it or none. The answer is
	 * the whole build as it is now. The game server knows nothing of it until asked to read the loadout again.
	 */
	void ApplyWeaponBuild(
		int32 CharacterId,
		const FString& SkillKey,
		const TArray<FString>& Take,
		const TOptional<TArray<FString>>& Equipped,
		TFunction<void(const FBackendWeaponBuild&)> OnBuild,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Takes every point of a weapon back, for the price the player was shown: refused if it is another by now. */
	void ResetWeaponBuild(
		int32 CharacterId,
		const FString& SkillKey,
		int64 PriceMinorUnits,
		TFunction<void(const FBackendWeaponBuild&)> OnBuild,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/** Takes an item out of a slot, into the container named, or the pockets when it is zero. */
	void Unequip(
		int32 CharacterId,
		EBackendEquipmentSlot Slot,
		int64 ToInventoryId,
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Industry")
	void ClaimJob(int32 CharacterId, int64 JobId);

	/**
	 * Asks for what could be repaired at a station (task 196): every damaged item worn, carried or in its
	 * hangar, priced.
	 *
	 * <strong>A refusal is not shown.</strong> The list is polled while the Industry tab is open, so a
	 * refusal here means the player undocked between two polls, not that they did anything to be told about.
	 * It empties the list; the station it was for no longer applies.
	 */
	void FetchRepairs(int32 CharacterId, int32 StationId);

	/** The last list. Read with GetRepairQuotesStationId: an answer about one station is not another's. */
	const TArray<FBackendRepairQuote>& GetRepairQuotes() const { return RepairQuotes; }

	/** Which station the list was answered for, or 0 while nothing has been. */
	int32 GetRepairQuotesStationId() const { return RepairQuotesStationId; }

	/**
	 * Repairs one item, or destroys it when worn out. Ignored while another is on its way.
	 *
	 * Takes its callbacks rather than broadcasting, because the words want the row the player pressed --
	 * the answer has no name in it -- and the caller has that. The list is asked for again either way, so a
	 * refusal over a stale row corrects the row.
	 */
	void RepairItem(
		int32 CharacterId,
		int32 StationId,
		int64 ItemInstanceId,
		TFunction<void(const FBackendRepairResult&)> OnRepaired,
		TFunction<void(const FBackendFailure&)> OnRefused);

	/**
	 * Whether a repair is waiting on the server, or on the list that follows it. A second press in that gap
	 * would be refused as not_damaged, straight after the line saying it had worked.
	 */
	bool IsRepairInFlight() const { return bRepairInFlight; }

	/**
	 * Sells raw material to a faction standing order — the way back from an empty balance.
	 *
	 * Deliberately the worst deal available. It exists so that a player holding nothing but ore is
	 * never stuck, not as a way to make money: selling to another player should always beat it.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Industry")
	void SellToFaction(int32 CharacterId, int32 StationId, int32 ItemDefId, int32 Quantity);

	/** Loads one station's order book for one item. Unauthenticated: a book is public. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Market")
	void FetchBook(int32 StationId, int32 ItemDefId);

	/**
	 * Loads every tradeable item at a station, optionally filtered.
	 *
	 * Filtered by the server rather than here: the catalogue grows with content and a client that
	 * fetched all of it to search locally would be shipping the whole item list to filter three
	 * rows out of it.
	 */
	void FetchMarketListings(int32 StationId, const FString& Search);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Market")
	const TArray<FBackendMarketListing>& GetMarketListings() const { return MarketListings; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Market")
	const TArray<FBackendBookEntry>& GetBook() const { return Book; }

	/** Which item the loaded book is for, so a stale one is not read as the wrong item's. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Market")
	int32 GetBookItemDefId() const { return BookItemDefId; }

	/**
	 * Places an order.
	 *
	 * The server escrows, matches and settles; this only asks. A sell needs the goods at that
	 * station and a buy needs the credits, and both are checked there rather than here.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Market")
	void PlaceOrder(
		int32 CharacterId,
		int32 StationId,
		int32 ItemDefId,
		EBackendOrderSide Side,
		int64 LimitPriceMinorUnits,
		int32 Quantity);

	/**
	 * Places a sell order for one style of the goods, as the order prompt chose (task 187). Unset, or on
	 * a buy, it is PlaceOrder: the server sells the style held most of, and a buy takes any.
	 */
	void PlaceOrderInStyle(
		int32 CharacterId,
		int32 StationId,
		int32 ItemDefId,
		EBackendOrderSide Side,
		int64 LimitPriceMinorUnits,
		int32 Quantity,
		TOptional<EBackendItemStyle> Style);

	/**
	 * Loads every order this character has resting, at every station.
	 *
	 * Not scoped to where they are standing. Placing an order needs a place (ADR-0008) and finding
	 * one you have forgotten is the opposite problem — the order is holding goods or credits, and
	 * working out which station you left it at is the thing you needed the list for.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Market")
	void FetchMyOrders(int32 CharacterId);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Market")
	const TArray<FBackendMyOrder>& GetMyOrders() const { return MyOrders; }

	/** Withdraws one, returning its escrow or its goods. Refreshes the list and the character. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Market")
	void CancelOrder(int32 CharacterId, int64 OrderId);

	/**
	 * Brings a hull this character owns to the station they are docked at (ADR-0012).
	 *
	 * <strong>The refusals are the interesting half</strong>, and they arrive as a 409 with a
	 * sentence written to be shown: standing at a market, owning nothing, being undocked. They go to
	 * the same transient message channel as everything else a player is told no about.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Backend")
	void SummonShip(int32 CharacterId, int64 HullItemInstanceId, const FString& ShipName);

	/** Fires on a summon the server accepted. */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendShipSummoned OnShipSummoned;

	/** Loads the journal and the list of quests that could be taken. */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Quests")
	void FetchQuests(int32 CharacterId);

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Quests")
	const TArray<FBackendJournalEntry>& GetJournal() const { return Journal; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Quests")
	const TArray<FBackendAvailableQuest>& GetAvailableQuests() const { return AvailableQuests; }

	/**
	 * Accepts a quest.
	 *
	 * <strong>The only thing about a quest a player gets to assert.</strong> Progress is a
	 * consequence of what they actually did, recorded by whichever service did it; there is no way
	 * from here to claim a step is finished, and there should never be one.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Quests")
	void AcceptQuest(int32 CharacterId, const FString& QuestKey);

	/**
	 * Hands in a quest whose objectives are done, and collects the reward.
	 *
	 * The server refuses anything it has not already moved to <c>ReadyToTurnIn</c>, so this is a
	 * player choosing to collect rather than a client claiming to have finished. Asking is safe
	 * even when the answer is no.
	 */
	UFUNCTION(BlueprintCallable, Category = "SpaceMMO|Quests")
	void TurnInQuest(int32 CharacterId, const FString& QuestKey);

	/** Fires when the catalog or the job list changes. */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Industry")
	FOnBackendIndustryChanged OnIndustryChanged;

	/** Carries a line worth showing the player: what was started, claimed, or refused. */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Industry")
	FOnBackendIndustryMessage OnIndustryMessage;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendSessionChanged OnSessionChanged;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendFailed OnFailed;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendCharactersLoaded OnCharactersLoaded;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendRacesLoaded OnRacesLoaded;

	/** Broadcast once the list has been refetched, so the new character is in it. */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendCharacterCreated OnCharacterCreated;

	/** The server's own words, e.g. "That character name is taken." */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendCharacterRefused OnCharacterRefused;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendCharacterStateLoaded OnCharacterStateLoaded;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendDepositsLoaded OnDepositsLoaded;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendBodiesLoaded OnBodiesLoaded;

	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendStationsLoaded OnStationsLoaded;

	/** Fires on the server, where gathering is decided. */
	UPROPERTY(BlueprintAssignable, Category = "SpaceMMO|Backend")
	FOnBackendGathered OnGathered;

private:
	/** A client's connection to its server failed: recorded so the map it falls back to shows why (task 199). */
	void HandleNetworkFailure(
		UWorld* World, class UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error);

	ESpaceMMOSessionEnd SessionEnd = ESpaceMMOSessionEnd::None;

	FDelegateHandle NetworkFailureHandle;

	/**
	 * Drives login → characters → skills and inventory from the command line, logging each step.
	 *
	 * Exists because the protocol layer is tested against fixtures and the API against its own
	 * integration suite, and neither proves the two agree. This walks the real client code across
	 * a real socket to a real server, which is the only thing that does.
	 *
	 * Runs only when <c>-BackendSmokeTest</c> is passed, so a normal session never touches it.
	 */
	void BeginSmokeTest();

	UFUNCTION()
	void OnSmokeSessionChanged(bool bIsSignedIn);

	UFUNCTION()
	void OnSmokeCharactersLoaded();

	UFUNCTION()
	void OnSmokeCharacterStateLoaded();

	UFUNCTION()
	void OnSmokeFailed(const FBackendFailure& Failure);

	/** True once a character's state has been requested, so the summary is logged only once. */
	bool bSmokeStateRequested = false;

	/** Called with the response body once a request succeeds. */
	using FOnBody = TFunction<void(const FString&)>;

	/**
	 * Issues a request.
	 *
	 * @param bAuthenticated Attaches the bearer token. A request that needs one and has none is
	 *                       failed locally rather than sent, since the server would only 401.
	 *
	 * The completion handler captures a weak pointer to this subsystem. An in-flight request whose
	 * response arrives after the game instance is gone must not call into freed memory, and during
	 * shutdown that is not a rare case.
	 */
	/**
	 * @param OnFailure Called instead of broadcasting OnFailed, when a caller wants to handle its
	 *                  own refusal. A request that handles its failure is not also an unhandled
	 *                  one, and broadcasting as well would show a standalone player the same
	 *                  message twice -- once from the global handler and once from its own path.
	 */
	void Send(
		const FString& Verb,
		const FString& Path,
		const FString& Body,
		bool bAuthenticated,
		FOnBody OnSuccess,
		const FString& ServiceCredential = FString(),
		TFunction<void(const FBackendFailure&)> OnFailure = nullptr);

	/**
	 * Loads the game server's credential, if this machine has one.
	 *
	 * Read from a file outside version control rather than compiled in or passed on a command
	 * line, since a command line is visible to every process on the box. Empty on a player's
	 * machine, which is correct: only the server should hold this.
	 */
	void LoadServiceSecret();

	/** Empty unless this machine is running the game server. */
	FString ServiceSecret;

	void HandleSession(const FString& Body);

	/**
	 * Matches the port scripts\api.bat actually serves on.
	 *
	 * This was 5000 — Kestrel's default, but not the one this project uses. Nothing noticed while
	 * the backend was only reached by the opt-in smoke test, and it would have gone on unnoticed:
	 * a world that fetches its deposits from the wrong port simply has no deposits in it, which
	 * looks like a placement bug rather than a configuration one.
	 */
	FString BaseUrl = TEXT("http://localhost:5080");

	FBackendSession Session;

	UPROPERTY()
	TArray<FBackendCharacter> Characters;

	TArray<FBackendRace> Races;

	UPROPERTY()
	TArray<FBackendSkill> Skills;

	UPROPERTY()
	TArray<FBackendInventoryItem> Inventory;

	TArray<FBackendItemInstance> ItemInstances;

	TArray<FBackendInventoryContainer> Containers;

	UPROPERTY()
	TArray<FBackendResourceNode> Deposits;

	TArray<FBackendCreatureKind> CreatureKinds;

	TArray<FBackendCreatureZone> CreatureZones;

	UPROPERTY()
	TArray<FBackendBody> Bodies;

	UPROPERTY()
	TArray<FBackendStation> Stations;

	/** Where this client's character is docked, or zero. */
	int32 DockedStationId = 0;

	UPROPERTY()
	TArray<FBackendRecipe> Recipes;

	UPROPERTY()
	TArray<FBackendIndustryJob> Jobs;

	UPROPERTY()
	TArray<FBackendRepairQuote> RepairQuotes;

	int32 RepairQuotesStationId = 0;

	/** Counts the lists asked for, so only the newest answer is kept. */
	int32 RepairsAsked = 0;

	bool bRepairInFlight = false;

	/**
	 * The server has answered the repair, so the next list is the one that settles it. Without this a poll
	 * answering while the repair was still out would let a second press through.
	 */
	bool bRepairAnswered = false;

	/** A list has come back: if it is the one following a repair, the repair is over. */
	void SettleRepair();

	UPROPERTY()
	TArray<FBackendJournalEntry> Journal;

	UPROPERTY()
	TArray<FBackendAvailableQuest> AvailableQuests;

	UPROPERTY()
	TArray<FBackendBookEntry> Book;

	TArray<FBackendMarketListing> MarketListings;

	TArray<FBackendMyOrder> MyOrders;

	/** Which item Book holds orders for. Zero until one has been read. */
	int32 BookItemDefId = 0;

	int32 SelectedCharacterId = 0;
};
