#include "SpaceMMOBackendProtocol.h"

#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	/** Largest integer a double represents exactly: 2^53 - 1. */
	constexpr int64 MaxExactJsonInteger = 9007199254740991LL;

	/** Parses a JSON document into an object, or returns null. */
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);

		return FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid() ? Object : nullptr;
	}

	/** Parses a JSON document into an array. */
	bool ParseArray(const FString& Json, TArray<TSharedPtr<FJsonValue>>& OutValues)
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);

		return FJsonSerializer::Deserialize(Reader, OutValues);
	}

	/** Clamps an integer to a valid enum member, so an unknown value cannot index off the end. */
	template <typename EnumType>
	EnumType ToEnum(const int64 Value, const EnumType Fallback, const int64 MaxValue)
	{
		return Value >= 0 && Value <= MaxValue ? static_cast<EnumType>(Value) : Fallback;
	}
}

FString FSpaceMMOBackendProtocol::JoinUrl(const FString& BaseUrl, const FString& Path)
{
	FString Base = BaseUrl;
	FString Tail = Path;

	// Trim both sides and put back exactly one slash. Doubling it produces a URL that some servers
	// route and others 404, which is a miserable class of bug to chase.
	while (Base.EndsWith(TEXT("/")))
	{
		Base.LeftChopInline(1);
	}

	while (Tail.StartsWith(TEXT("/")))
	{
		Tail.RightChopInline(1);
	}

	return Tail.IsEmpty() ? Base : Base + TEXT("/") + Tail;
}

FString FSpaceMMOBackendProtocol::MakeCredentialsBody(const FString& Email, const FString& Password)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	// Built through the writer rather than by string concatenation, so a password containing a
	// quote or a backslash produces valid JSON instead of a malformed body and a baffling 400.
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("email"), Email);
	Writer->WriteValue(TEXT("password"), Password);
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeCreateCharacterBody(const FString& Name, const EBackendRace Race)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("name"), Name);
	Writer->WriteValue(TEXT("race"), static_cast<int32>(Race));
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

bool FSpaceMMOBackendProtocol::ParseMyOrders(
	const FString& Json, TArray<FBackendMyOrder>& OutOrders)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutOrders.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendMyOrder Order;

		// An order with no id cannot be withdrawn, and every row here offers a cancel.
		if (!Object.IsValid() || !ReadInt64(Object, TEXT("orderId"), Order.OrderId)
			|| Order.OrderId <= 0)
		{
			continue;
		}

		Object->TryGetStringField(TEXT("stationName"), Order.StationName);
		Object->TryGetStringField(TEXT("itemName"), Order.ItemName);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("stationId"), Scratch))
		{
			Order.StationId = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("itemDefId"), Scratch))
		{
			Order.ItemDefId = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("side"), Scratch))
		{
			Order.Side = ToEnum(Scratch, EBackendOrderSide::Buy, 1);
		}

		ReadInt64(Object, TEXT("priceMinorUnits"), Order.PriceMinorUnits);
		ReadInt64(Object, TEXT("escrowedMinorUnits"), Order.EscrowedMinorUnits);

		if (ReadInt64(Object, TEXT("quantityRemaining"), Scratch))
		{
			Order.QuantityRemaining = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("reservedQuantity"), Scratch))
		{
			Order.ReservedQuantity = static_cast<int32>(Scratch);
		}

		// Null for a buy order, which takes any style; left Common, and the row says "any style" by side.
		if (ReadInt64(Object, TEXT("style"), Scratch))
		{
			Order.Style = ToEnum(Scratch, EBackendItemStyle::Common, 4);
		}

		OutOrders.Add(Order);
	}

	return true;
}

FString FSpaceMMOBackendProtocol::MakeSummonShipBody(
	const int32 CharacterId, const int64 HullItemInstanceId)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("characterId"), CharacterId);
	Writer->WriteValue(TEXT("hullItemInstanceId"), HullItemInstanceId);
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeCancelOrderBody(const int32 CharacterId, const int64 OrderId)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("characterId"), CharacterId);
	Writer->WriteValue(TEXT("orderId"), OrderId);
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

bool FSpaceMMOBackendProtocol::ParseMarketListings(
	const FString& Json, TArray<FBackendMarketListing>& OutListings)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutListings.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendMarketListing Listing;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("itemKey"), Listing.ItemKey))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Listing.Name);

		int64 Number = 0;

		if (ReadInt64(Object, TEXT("itemDefId"), Number))
		{
			Listing.ItemDefId = static_cast<int32>(Number);
		}

		// Null for an item nobody is trading, which is most of the catalogue — and null is not zero.
		// Zero is a legal price, so a sentinel would make "free" and "nobody is offering" the same
		// thing on screen.
		Listing.bHasAsk = ReadInt64(Object, TEXT("bestAskMinorUnits"), Listing.BestAskMinorUnits);
		Listing.bHasBid = ReadInt64(Object, TEXT("bestBidMinorUnits"), Listing.BestBidMinorUnits);

		if (ReadInt64(Object, TEXT("quantityForSale"), Number))
		{
			Listing.QuantityForSale = static_cast<int32>(Number);
		}

		Listing.bHasGuaranteed =
			ReadInt64(Object, TEXT("guaranteedPriceMinorUnits"), Listing.GuaranteedPriceMinorUnits);

		OutListings.Add(Listing);
	}

	return true;
}

FString FSpaceMMOBackendProtocol::MakeTransferBody(
	const int64 FromInventoryId,
	const int64 ToInventoryId,
	const int32 ItemDefId,
	const int32 Quantity,
	const EBackendItemStyle Style)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("fromInventoryId"), FromInventoryId);
	Writer->WriteValue(TEXT("toInventoryId"), ToInventoryId);
	Writer->WriteValue(TEXT("itemDefId"), ItemDefId);
	Writer->WriteValue(TEXT("quantity"), Quantity);

	// Which stack (task 187). Sent as the row shows it, a raw material's world included: the server
	// finds a raw material's one stack whatever is named.
	Writer->WriteValue(TEXT("style"), static_cast<int32>(Style));
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeTransferInstanceBody(
	const int64 ItemInstanceId, const int64 ToInventoryId)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("itemInstanceId"), ItemInstanceId);
	Writer->WriteValue(TEXT("toInventoryId"), ToInventoryId);
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeEquipBody(
	const int64 ItemInstanceId, const TOptional<EBackendEquipmentSlot> Slot)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("itemInstanceId"), ItemInstanceId);

	// Left out rather than sent as null when none is named: the server's default is "wherever it fits".
	if (Slot.IsSet())
	{
		Writer->WriteValue(TEXT("slot"), static_cast<int32>(Slot.GetValue()));
	}

	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeWeaponBuildApplyBody(
	const TArray<FString>& Take, const TOptional<TArray<FString>>& Equipped)
{
	FString Output;

	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("take"), Take);

	if (Equipped.IsSet())
	{
		Writer->WriteArrayStart(TEXT("equipped"));

		for (const FString& Key : Equipped.GetValue())
		{
			// Null and not "": the API reads an empty key as the name of an ability nobody has.
			if (Key.IsEmpty())
			{
				Writer->WriteNull();
			}
			else
			{
				Writer->WriteValue(Key);
			}
		}

		Writer->WriteArrayEnd();
	}

	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

FString FSpaceMMOBackendProtocol::MakeUnequipBody(const EBackendEquipmentSlot Slot, const int64 ToInventoryId)
{
	FString Output;

	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("slot"), static_cast<int32>(Slot));

	if (ToInventoryId != 0)
	{
		Writer->WriteValue(TEXT("toInventoryId"), ToInventoryId);
	}

	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

bool FSpaceMMOBackendProtocol::ReadInt64(
	const TSharedPtr<FJsonObject>& Object, const FString& Field, int64& OutValue)
{
	if (!Object.IsValid())
	{
		return false;
	}

	// Dispatched on the value's actual JSON type, not through TryGetStringField.
	//
	// That accessor *coerces*: asked for a string, it will happily stringify a number. So a
	// numeric field took the string path, was parsed with full precision from an already-rounded
	// double, and skipped the exactness check below entirely — which is exactly the bug this
	// function exists to prevent, and the LargeNumbers test caught it.
	const TSharedPtr<FJsonValue> Value = Object->TryGetField(Field);

	if (!Value.IsValid())
	{
		return false;
	}

	// A string is accepted as well as a number, so the server can send values beyond the exact
	// double range without the client having to guess.
	if (Value->Type == EJson::String)
	{
		return LexTryParseString(OutValue, *Value->AsString());
	}

	if (Value->Type != EJson::Number)
	{
		return false;
	}

	const double AsDouble = Value->AsNumber();

	if (FMath::Abs(AsDouble) > static_cast<double>(MaxExactJsonInteger)
		|| AsDouble != FMath::TruncToDouble(AsDouble))
	{
		// Past 2^53 a double cannot represent consecutive integers, so accepting this would be
		// accepting a number that is quietly not the one the server sent.
		return false;
	}

	OutValue = static_cast<int64>(AsDouble);

	return true;
}

bool FSpaceMMOBackendProtocol::ParseSession(const FString& Json, FBackendSession& OutSession)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	int64 AccountId = 0;
	FString Token;

	if (!ReadInt64(Object, TEXT("accountId"), AccountId)
		|| !Object->TryGetStringField(TEXT("token"), Token)
		|| Token.IsEmpty())
	{
		return false;
	}

	OutSession.AccountId = static_cast<int32>(AccountId);
	OutSession.Token = Token;

	// Expiry is informational — the server decides what is expired. A missing or unparseable one
	// must not fail the login, or a date-format change locks every player out.
	FString ExpiresAt;

	if (Object->TryGetStringField(TEXT("expiresAt"), ExpiresAt))
	{
		FDateTime::ParseIso8601(*ExpiresAt, OutSession.ExpiresAt);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseCharacter(
	const TSharedPtr<FJsonObject>& Object, FBackendCharacter& OutCharacter)
{
	if (!Object.IsValid())
	{
		return false;
	}

	int64 Id = 0;
	FString Name;

	if (!ReadInt64(Object, TEXT("id"), Id) || !Object->TryGetStringField(TEXT("name"), Name))
	{
		return false;
	}

	OutCharacter.Id = static_cast<int32>(Id);
	OutCharacter.Name = Name;

	int64 Race = 0;
	int64 Faction = 0;
	int64 HomeBodyId = 0;

	if (ReadInt64(Object, TEXT("race"), Race))
	{
		OutCharacter.Race = ToEnum(Race, EBackendRace::Humanoid, 3);
	}

	if (ReadInt64(Object, TEXT("faction"), Faction))
	{
		OutCharacter.Faction = ToEnum(Faction, EBackendFaction::A, 1);
	}

	if (ReadInt64(Object, TEXT("homeBodyId"), HomeBodyId))
	{
		OutCharacter.HomeBodyId = static_cast<int32>(HomeBodyId);
	}

	ReadInt64(Object, TEXT("balanceMinorUnits"), OutCharacter.BalanceMinorUnits);

	// Absent or null both leave it zero, which is the same answer: no ship. A character who has
	// never crafted a hull is the ordinary case for the whole of the opening.
	ReadInt64(Object, TEXT("activeShipItemInstanceId"), OutCharacter.ActiveShipItemInstanceId);

	// For the character select screen's grey line (task 110). Null for a character who has never
	// played, and TryGetStringField leaves a null as empty, which is the same answer.
	Object->TryGetStringField(TEXT("lastSeenWorld"), OutCharacter.LastSeenWorld);
	Object->TryGetBoolField(TEXT("lastSeenFlying"), OutCharacter.bLastSeenFlying);
	Object->TryGetStringField(TEXT("lastSeenShip"), OutCharacter.LastSeenShip);

	return true;
}

bool FSpaceMMOBackendProtocol::ParseCreatedCharacter(const FString& Json, FBackendCharacter& OutCharacter)
{
	return ParseCharacter(ParseObject(Json), OutCharacter);
}

bool FSpaceMMOBackendProtocol::ParseRaces(const FString& Json, TArray<FBackendRace>& OutRaces)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutRaces.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		int64 Race = -1;

		if (!Object.IsValid() || !ReadInt64(Object, TEXT("race"), Race))
		{
			continue;
		}

		// Dropped rather than clamped. A race the server added and this build does not know would
		// otherwise arrive as a second Humanoid row, and creating from it would make the wrong thing.
		if (Race < 0 || Race > static_cast<int64>(EBackendRace::SpaceOrc))
		{
			continue;
		}

		FBackendRace Parsed;
		Parsed.Race = static_cast<EBackendRace>(Race);

		int64 Faction = 0;

		if (ReadInt64(Object, TEXT("faction"), Faction))
		{
			Parsed.Faction = ToEnum(Faction, EBackendFaction::A, 1);
		}

		Object->TryGetStringField(TEXT("name"), Parsed.Name);
		Object->TryGetStringField(TEXT("factionName"), Parsed.FactionName);
		Object->TryGetStringField(TEXT("homeBodyKey"), Parsed.HomeBodyKey);
		Object->TryGetStringField(TEXT("homeBodyName"), Parsed.HomeBodyName);

		OutRaces.Add(Parsed);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseCharacterList(
	const FString& Json, TArray<FBackendCharacter>& OutCharacters)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutCharacters.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		FBackendCharacter Character;

		if (Value.IsValid() && ParseCharacter(Value->AsObject(), Character))
		{
			OutCharacters.Add(Character);
		}
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseSkills(const FString& Json, TArray<FBackendSkill>& OutSkills)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutSkills.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendSkill Skill;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Skill.Key))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Skill.Name);

		int64 Category = 0;
		int64 Level = 1;

		if (ReadInt64(Object, TEXT("category"), Category))
		{
			Skill.Category = ToEnum(Category, EBackendSkillCategory::Life, 2);
		}

		ReadInt64(Object, TEXT("xp"), Skill.Xp);

		if (ReadInt64(Object, TEXT("level"), Level))
		{
			Skill.Level = static_cast<int32>(Level);
		}

		ReadInt64(Object, TEXT("xpToNextLevel"), Skill.XpToNextLevel);
		Object->TryGetBoolField(TEXT("hasTree"), Skill.bHasTree);

		// Left at its sentinel when absent, so a server too old to send it produces a skills screen
		// with no bars rather than one where every skill claims to have just started its level.
		double Progress = 0.0;

		if (Object->TryGetNumberField(TEXT("progressToNextLevel"), Progress))
		{
			Skill.ProgressToNextLevel = static_cast<float>(Progress);
		}

		OutSkills.Add(Skill);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseInventory(
	const FString& Json,
	TArray<FBackendInventoryItem>& OutItems,
	TArray<FBackendItemInstance>& OutInstances,
	TArray<FBackendInventoryContainer>& OutContainers)
{
	OutItems.Reset();
	OutInstances.Reset();
	OutContainers.Reset();

	// An object with two lists, where this used to be a bare array of stacks. Anything that does
	// not stack -- a tool, a weapon, a hull -- was simply absent before, so a player could craft
	// the mining laser the questline gives them and find nothing in their own inventory.
	const TSharedPtr<FJsonObject> Envelope = ParseObject(Json);

	if (!Envelope.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* StackValues = nullptr;

	if (!Envelope->TryGetArrayField(TEXT("stacks"), StackValues) || StackValues == nullptr)
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Values = *StackValues;

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendInventoryItem Item;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("itemKey"), Item.ItemKey))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Item.Name);

		int64 ItemDefId = 0;
		int64 Quantity = 0;

		ReadInt64(Object, TEXT("inventoryId"), Item.InventoryId);

		if (ReadInt64(Object, TEXT("itemDefId"), ItemDefId))
		{
			Item.ItemDefId = static_cast<int32>(ItemDefId);
		}

		if (ReadInt64(Object, TEXT("quantity"), Quantity))
		{
			Item.Quantity = static_cast<int32>(Quantity);
		}

		// Absent or null for anything no faction buys, which is most of the catalog. Left at zero,
		// which the client reads as "not sellable" — content forbids a zero price on an item that is
		// bought, so nothing real is hidden by the collapse.
		int64 FactionPrice = 0;

		if (ReadInt64(Object, TEXT("factionBuyPriceMinorUnits"), FactionPrice))
		{
			Item.FactionBuyPriceMinorUnits = FactionPrice;
		}

		int64 Where = 0;

		if (ReadInt64(Object, TEXT("kind"), Where))
		{
			Item.Kind = ToEnum(Where, EBackendInventoryKind::CharacterCarried, 3);
		}

		// Absent for a ship hold, which has no station. Zero reads as "not at a station", which is
		// what the market needs to know and the only distinction it acts on.
		if (ReadInt64(Object, TEXT("stationId"), Where))
		{
			Item.StationId = static_cast<int32>(Where);
		}

		// Absent from a server older than task 187, which knew no styles: Common, shown untagged.
		if (ReadInt64(Object, TEXT("style"), Where))
		{
			Item.Style = ToEnum(Where, EBackendItemStyle::Common, 4);
		}

		OutItems.Add(Item);
	}

	// Absent rather than empty is tolerated: an older server that still answers with only stacks
	// leaves a client with no tools rather than no inventory at all, which is the milder failure.
	const TArray<TSharedPtr<FJsonValue>>* InstanceValues = nullptr;

	if (Envelope->TryGetArrayField(TEXT("items"), InstanceValues) && InstanceValues != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Value : *InstanceValues)
		{
			const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

			FBackendItemInstance Instance;

			if (!Object.IsValid() || !Object->TryGetStringField(TEXT("itemKey"), Instance.ItemKey))
			{
				continue;
			}

			Object->TryGetStringField(TEXT("name"), Instance.Name);

			int64 Number = 0;

			ReadInt64(Object, TEXT("inventoryId"), Instance.InventoryId);

			if (ReadInt64(Object, TEXT("id"), Number))
			{
				Instance.Id = Number;
			}

			if (ReadInt64(Object, TEXT("itemDefId"), Number))
			{
				Instance.ItemDefId = static_cast<int32>(Number);
			}

			if (ReadInt64(Object, TEXT("condition"), Number))
			{
				Instance.Condition = static_cast<int32>(Number);
			}

			if (ReadInt64(Object, TEXT("kind"), Number))
			{
				Instance.Kind = ToEnum(Number, EBackendInventoryKind::CharacterCarried, 3);
			}

			if (ReadInt64(Object, TEXT("stationId"), Number))
			{
				Instance.StationId = static_cast<int32>(Number);
			}

			if (ReadInt64(Object, TEXT("category"), Number))
			{
				Instance.Category = ToEnum(Number, EBackendItemCategory::Raw, 8);
			}

			Object->TryGetBoolField(TEXT("deployed"), Instance.bDeployed);

			if (ReadInt64(Object, TEXT("style"), Number))
			{
				Instance.Style = ToEnum(Number, EBackendItemStyle::Common, 4);
			}

			// Null when not worn, and a number the server has not taught this client yet means not worn as far as
			// this client can tell: placing it in a slot it does not have would show it in the wrong box.
			if (ReadInt64(Object, TEXT("equippedSlot"), Number) && Number >= 0 && Number <= 5)
			{
				Instance.bEquipped = true;
				Instance.EquippedSlot = static_cast<EBackendEquipmentSlot>(Number);
			}

			if (ReadInt64(Object, TEXT("equipsAs"), Number) && Number >= 0 && Number <= 4)
			{
				Instance.bEquippable = true;
				Instance.EquipsAs = static_cast<EBackendEquipKind>(Number);
			}

			OutInstances.Add(Instance);
		}
	}

	// Absent rather than empty is tolerated for the same reason as instances: an older server leaves
	// a client that can see its goods but not move them, rather than one that sees nothing.
	const TArray<TSharedPtr<FJsonValue>>* ContainerValues = nullptr;

	if (Envelope->TryGetArrayField(TEXT("containers"), ContainerValues) && ContainerValues != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Value : *ContainerValues)
		{
			const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

			FBackendInventoryContainer Container;

			if (!Object.IsValid()
				|| !ReadInt64(Object, TEXT("inventoryId"), Container.InventoryId))
			{
				// An id is the whole point of a container here: it is what a transfer is addressed
				// by, and one without an id is a destination nothing can name.
				continue;
			}

			int64 Number = 0;

			if (ReadInt64(Object, TEXT("kind"), Number))
			{
				Container.Kind = ToEnum(Number, EBackendInventoryKind::CharacterCarried, 3);
			}

			if (ReadInt64(Object, TEXT("stationId"), Number))
			{
				Container.StationId = static_cast<int32>(Number);
			}

			OutContainers.Add(Container);
		}
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseRecipes(
	const FString& Json, TArray<FBackendRecipe>& OutRecipes)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutRecipes.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendRecipe Recipe;

		// Dropped rather than defaulted. The key is the only name for a recipe that means the same
		// thing in two differently-seeded databases; without it there is nothing to refer to.
		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Recipe.Key))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("outputItemKey"), Recipe.OutputItemKey);
		Object->TryGetStringField(TEXT("outputName"), Recipe.OutputName);
		Object->TryGetStringField(TEXT("skillKey"), Recipe.SkillKey);
		Object->TryGetStringField(TEXT("skillName"), Recipe.SkillName);

		// Absent when the recipe needs no tool, which is the ordinary case rather than an error.
		Object->TryGetStringField(TEXT("requiredToolName"), Recipe.RequiredToolName);

		// Null for a recipe that makes Common goods (task 187), which leaves it empty.
		Object->TryGetStringField(TEXT("mainInputKey"), Recipe.MainInputKey);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("id"), Scratch))
		{
			Recipe.Id = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("outputQuantity"), Scratch))
		{
			Recipe.OutputQuantity = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("requiredLevel"), Scratch))
		{
			Recipe.RequiredLevel = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("jobSeconds"), Scratch))
		{
			Recipe.JobSeconds = static_cast<int32>(Scratch);
		}

		const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;

		if (Object->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
			{
				const TSharedPtr<FJsonObject> InputObject =
					InputValue.IsValid() ? InputValue->AsObject() : nullptr;

				FBackendRecipeInput Input;

				if (!InputObject.IsValid()
					|| !InputObject->TryGetStringField(TEXT("itemKey"), Input.ItemKey))
				{
					continue;
				}

				InputObject->TryGetStringField(TEXT("name"), Input.Name);

				if (ReadInt64(InputObject, TEXT("itemDefId"), Scratch))
				{
					Input.ItemDefId = static_cast<int32>(Scratch);
				}

				if (ReadInt64(InputObject, TEXT("quantity"), Scratch))
				{
					Input.Quantity = static_cast<int32>(Scratch);
				}

				if (ReadInt64(InputObject, TEXT("style"), Scratch))
				{
					Input.Style = ToEnum(Scratch, EBackendItemStyle::Common, 4);
				}

				Recipe.Inputs.Add(Input);
			}
		}

		OutRecipes.Add(Recipe);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseIndustryJobs(
	const FString& Json, TArray<FBackendIndustryJob>& OutJobs)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutJobs.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendIndustryJob Job;

		int64 Id = 0;

		// A job with no id cannot be claimed, so it is worse than useless to display: it would
		// show a player something to collect and then refuse every attempt.
		if (!Object.IsValid() || !ReadInt64(Object, TEXT("id"), Id) || Id <= 0)
		{
			continue;
		}

		Job.Id = Id;

		Object->TryGetStringField(TEXT("recipeKey"), Job.RecipeKey);
		Object->TryGetStringField(TEXT("outputName"), Job.OutputName);
		Object->TryGetBoolField(TEXT("isClaimable"), Job.bIsClaimable);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("outputQuantityTotal"), Scratch))
		{
			Job.OutputQuantityTotal = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("runs"), Scratch))
		{
			Job.Runs = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("secondsRemaining"), Scratch))
		{
			Job.SecondsRemaining = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("outputStyle"), Scratch))
		{
			Job.OutputStyle = ToEnum(Scratch, EBackendItemStyle::Common, 4);
		}

		OutJobs.Add(Job);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseJournal(
	const FString& Json, TArray<FBackendJournalEntry>& OutEntries)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutEntries.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendJournalEntry Entry;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("questKey"), Entry.QuestKey))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Entry.Name);

		// Absent on a quest with no active step, which is an ordinary state rather than a gap.
		Object->TryGetStringField(TEXT("stepDescription"), Entry.StepDescription);
		Object->TryGetStringField(TEXT("stepTargetKey"), Entry.StepTargetKey);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("state"), Scratch))
		{
			Entry.State = ToEnum(Scratch, EBackendQuestState::InProgress, 3);
		}

		if (ReadInt64(Object, TEXT("stepObjective"), Scratch))
		{
			Entry.StepObjective = ToEnum(Scratch, EBackendObjective::Gather, 5);
		}

		if (ReadInt64(Object, TEXT("stepProgress"), Scratch))
		{
			Entry.StepProgress = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("stepRequired"), Scratch))
		{
			Entry.StepRequired = static_cast<int32>(Scratch);
		}

		ReadInt64(Object, TEXT("rewardMinorUnits"), Entry.RewardMinorUnits);

		OutEntries.Add(Entry);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseAvailableQuests(
	const FString& Json, TArray<FBackendAvailableQuest>& OutQuests)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutQuests.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendAvailableQuest Quest;

		// Dropped without a key, because the key is what accepting names. An entry that can be
		// listed but never taken is worse than one that is missing.
		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("questKey"), Quest.QuestKey))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Quest.Name);
		Object->TryGetStringField(TEXT("description"), Quest.Description);
		ReadInt64(Object, TEXT("rewardMinorUnits"), Quest.RewardMinorUnits);

		OutQuests.Add(Quest);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseBook(
	const FString& Json, TArray<FBackendBookEntry>& OutEntries)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutEntries.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendBookEntry Entry;

		int64 OrderId = 0;

		// An order with no id cannot be acted on, and a book is a list of things to act on.
		if (!Object.IsValid() || !ReadInt64(Object, TEXT("orderId"), OrderId) || OrderId <= 0)
		{
			continue;
		}

		Entry.OrderId = OrderId;

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("side"), Scratch))
		{
			Entry.Side = ToEnum(Scratch, EBackendOrderSide::Buy, 1);
		}

		ReadInt64(Object, TEXT("priceMinorUnits"), Entry.PriceMinorUnits);

		if (ReadInt64(Object, TEXT("quantityRemaining"), Scratch))
		{
			Entry.QuantityRemaining = static_cast<int32>(Scratch);
		}

		Object->TryGetBoolField(TEXT("isYours"), Entry.bIsYours);

		OutEntries.Add(Entry);
	}

	return true;
}

FString FSpaceMMOBackendProtocol::MakePlaceOrderBody(
	const int32 CharacterId,
	const int32 StationId,
	const int32 ItemDefId,
	const EBackendOrderSide Side,
	const int64 LimitPriceMinorUnits,
	const int32 Quantity,
	const TOptional<EBackendItemStyle> Style)
{
	// A buy order names no style: it takes whatever the sellers hold (ADR-0008, one book).
	const FString StylePart = Side == EBackendOrderSide::Sell && Style.IsSet()
		? FString::Printf(TEXT(",\"style\":%d"), static_cast<int32>(Style.GetValue()))
		: FString();

	return FString::Printf(
		TEXT("{\"characterId\":%d,\"stationId\":%d,\"itemDefId\":%d,\"side\":%d,")
		TEXT("\"limitPriceMinorUnits\":%lld,\"quantity\":%d%s}"),
		CharacterId,
		StationId,
		ItemDefId,
		static_cast<int32>(Side),
		LimitPriceMinorUnits,
		Quantity,
		*StylePart);
}

FString FSpaceMMOBackendProtocol::MakeAcceptQuestBody(
	const int32 CharacterId, const FString& QuestKey)
{
	return FString::Printf(
		TEXT("{\"characterId\":%d,\"questKey\":\"%s\"}"), CharacterId, *QuestKey);
}

FString FSpaceMMOBackendProtocol::MakeStartJobBody(
	const int32 CharacterId,
	const int32 RecipeId,
	const int32 StationId,
	const int32 Runs,
	const TOptional<EBackendItemStyle> MainInputStyle)
{
	const FString StylePart = MainInputStyle.IsSet()
		? FString::Printf(TEXT(",\"mainInputStyle\":%d"), static_cast<int32>(MainInputStyle.GetValue()))
		: FString();

	return FString::Printf(
		TEXT("{\"characterId\":%d,\"recipeId\":%d,\"stationId\":%d,\"runs\":%d%s}"),
		CharacterId, RecipeId, StationId, Runs, *StylePart);
}

FString FSpaceMMOBackendProtocol::MakeClaimJobBody(const int32 CharacterId, const int64 JobId)
{
	return FString::Printf(
		TEXT("{\"characterId\":%d,\"jobId\":%lld}"), CharacterId, JobId);
}

FString FSpaceMMOBackendProtocol::MakeRepairBody(
	const int32 CharacterId, const int32 StationId, const int64 ItemInstanceId)
{
	return FString::Printf(
		TEXT("{\"characterId\":%d,\"stationId\":%d,\"itemInstanceId\":%lld}"), CharacterId, StationId, ItemInstanceId);
}

bool FSpaceMMOBackendProtocol::ParseRepairQuotes(const FString& Json, TArray<FBackendRepairQuote>& OutQuotes)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutQuotes.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendRepairQuote Quote;

		if (!Object.IsValid() || !ReadInt64(Object, TEXT("itemInstanceId"), Quote.ItemInstanceId)
			|| Quote.ItemInstanceId <= 0)
		{
			continue;
		}

		Object->TryGetStringField(TEXT("itemKey"), Quote.ItemKey);
		Object->TryGetStringField(TEXT("name"), Quote.Name);
		Object->TryGetBoolField(TEXT("wornOut"), Quote.bWornOut);
		Object->TryGetBoolField(TEXT("priced"), Quote.bPriced);

		ReadInt64(Object, TEXT("creditsMinorUnits"), Quote.CreditsMinorUnits);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("itemDefId"), Scratch))
		{
			Quote.ItemDefId = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("category"), Scratch))
		{
			Quote.Category = ToEnum(Scratch, EBackendItemCategory::Raw, 8);
		}

		if (ReadInt64(Object, TEXT("style"), Scratch))
		{
			Quote.Style = ToEnum(Scratch, EBackendItemStyle::Common, 4);
		}

		if (ReadInt64(Object, TEXT("kind"), Scratch))
		{
			Quote.Kind = ToEnum(Scratch, EBackendInventoryKind::CharacterCarried, 3);
		}

		if (ReadInt64(Object, TEXT("condition"), Scratch))
		{
			Quote.Condition = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("maxConditionHundredths"), Scratch))
		{
			Quote.MaxConditionHundredths = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("conditionAfter"), Scratch))
		{
			Quote.ConditionAfter = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("maxConditionAfterHundredths"), Scratch))
		{
			Quote.MaxConditionAfterHundredths = static_cast<int32>(Scratch);
		}

		const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;

		if (Object->TryGetArrayField(TEXT("materials"), Materials) && Materials != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Entry : *Materials)
			{
				const TSharedPtr<FJsonObject> Fields = Entry.IsValid() ? Entry->AsObject() : nullptr;

				if (!Fields.IsValid())
				{
					continue;
				}

				FBackendRepairMaterial Material;

				Fields->TryGetStringField(TEXT("itemKey"), Material.ItemKey);
				Fields->TryGetStringField(TEXT("name"), Material.Name);

				if (ReadInt64(Fields, TEXT("itemDefId"), Scratch))
				{
					Material.ItemDefId = static_cast<int32>(Scratch);
				}

				if (ReadInt64(Fields, TEXT("units"), Scratch))
				{
					Material.Units = static_cast<int32>(Scratch);
				}

				if (ReadInt64(Fields, TEXT("held"), Scratch))
				{
					Material.Held = static_cast<int32>(Scratch);
				}

				if (ReadInt64(Fields, TEXT("owedAfterTenThousandths"), Scratch))
				{
					Material.OwedAfterTenThousandths = static_cast<int32>(Scratch);
				}

				Quote.Materials.Add(Material);
			}
		}

		OutQuotes.Add(Quote);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseRepairResult(const FString& Json, FBackendRepairResult& OutResult)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid() || !ReadInt64(Object, TEXT("itemInstanceId"), OutResult.ItemInstanceId))
	{
		return false;
	}

	Object->TryGetBoolField(TEXT("destroyed"), OutResult.bDestroyed);

	ReadInt64(Object, TEXT("creditsMinorUnits"), OutResult.CreditsMinorUnits);

	int64 Scratch = 0;

	if (ReadInt64(Object, TEXT("condition"), Scratch))
	{
		OutResult.Condition = static_cast<int32>(Scratch);
	}

	if (ReadInt64(Object, TEXT("maxConditionHundredths"), Scratch))
	{
		OutResult.MaxConditionHundredths = static_cast<int32>(Scratch);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseFactionSale(
	const FString& Json, int32& OutQuantitySold, int64& OutPaidMinorUnits)
{
	OutQuantitySold = 0;
	OutPaidMinorUnits = 0;

	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	int64 Sold = 0;

	if (ReadInt64(Object, TEXT("quantitySold"), Sold))
	{
		OutQuantitySold = static_cast<int32>(Sold);
	}

	ReadInt64(Object, TEXT("paidMinorUnits"), OutPaidMinorUnits);

	return true;
}

FString FSpaceMMOBackendProtocol::FormatCredits(const int64 MinorUnits)
{
	// Minor units are hundredths, so the split is exact rather than a division that loses a
	// fraction. Formatting a balance through a double is how a credit goes missing.
	const int64 Whole = MinorUnits / 100;
	const int64 Fraction = FMath::Abs(MinorUnits % 100);

	FString Digits = FString::Printf(TEXT("%lld"), FMath::Abs(Whole));

	FString Grouped;

	for (int32 Index = 0; Index < Digits.Len(); ++Index)
	{
		if (Index > 0 && (Digits.Len() - Index) % 3 == 0)
		{
			Grouped.AppendChar(TEXT(','));
		}

		Grouped.AppendChar(Digits[Index]);
	}

	const FString Sign = MinorUnits < 0 ? TEXT("-") : TEXT("");

	return FString::Printf(TEXT("%s%s.%02lld"), *Sign, *Grouped, Fraction);
}

bool FSpaceMMOBackendProtocol::ParseCredits(const FString& Text, int64& OutMinorUnits)
{
	OutMinorUnits = 0;

	// Whatever a player types around the number: thousands separators from copying a figure off the
	// screen, a trailing unit, spaces. None of it changes what they meant.
	FString Clean = Text;
	Clean.TrimStartAndEndInline();
	Clean.ReplaceInline(TEXT(","), TEXT(""));
	Clean.ReplaceInline(TEXT(" "), TEXT(""));

	if (Clean.EndsWith(TEXT("cr"), ESearchCase::IgnoreCase))
	{
		Clean.LeftChopInline(2);
	}

	if (Clean.IsEmpty())
	{
		return false;
	}

	const bool bNegative = Clean.StartsWith(TEXT("-"));

	if (bNegative || Clean.StartsWith(TEXT("+")))
	{
		Clean.RightChopInline(1);
	}

	FString Whole;
	FString Fraction;

	if (!Clean.Split(TEXT("."), &Whole, &Fraction))
	{
		Whole = Clean;
	}

	// Parsed digit by digit rather than through a float. "20.10" as a double is not twenty and a
	// tenth, and multiplying that by a hundred is how an order goes in a unit under what was typed.
	auto DigitsOnly = [](const FString& Part)
	{
		for (const TCHAR Character : Part)
		{
			if (!FChar::IsDigit(Character))
			{
				return false;
			}
		}

		return true;
	};

	if (!DigitsOnly(Whole) || !DigitsOnly(Fraction) || (Whole.IsEmpty() && Fraction.IsEmpty()))
	{
		return false;
	}

	// Padded to hundredths, and anything finer is refused rather than rounded away: a player who
	// typed three decimals meant something this cannot express, and quietly charging them a
	// different price is worse than saying so.
	if (Fraction.Len() > 2)
	{
		return false;
	}

	while (Fraction.Len() < 2)
	{
		Fraction.AppendChar(TEXT('0'));
	}

	const int64 WholeUnits = Whole.IsEmpty() ? 0 : FCString::Atoi64(*Whole);

	OutMinorUnits = WholeUnits * 100 + FCString::Atoi64(*Fraction);

	if (bNegative)
	{
		OutMinorUnits = -OutMinorUnits;
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseActiveShip(
	const FString& Json, FBackendActiveShip& OutShip)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	// Null for somebody with no ship, which is most of the opening. Absent and null both leave the
	// id at zero, and zero is the answer -- "you have no ship" is a state, not a fault.
	int64 HullId = 0;

	if (ReadInt64(Object, TEXT("hullItemInstanceId"), HullId))
	{
		OutShip.HullItemInstanceId = HullId;
	}

	int64 StationId = 0;

	if (ReadInt64(Object, TEXT("stationId"), StationId))
	{
		OutShip.StationId = static_cast<int32>(StationId);
	}

	Object->TryGetStringField(TEXT("name"), OutShip.Name);
	Object->TryGetBoolField(TEXT("aboard"), OutShip.bAboard);
	Object->TryGetBoolField(TEXT("deployed"), OutShip.bDeployed);

	// Read only when the flag says there is one. Absent and null both leave these at zero, and zero
	// is a real place -- the centre of the star system -- so a position read without the flag would
	// put a ship there and look exactly like an answer (the same trap task 147 documented for a
	// character who has never been anywhere).
	if (OutShip.bDeployed)
	{
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;

		Object->TryGetNumberField(TEXT("systemX"), X);
		Object->TryGetNumberField(TEXT("systemY"), Y);
		Object->TryGetNumberField(TEXT("systemZ"), Z);

		OutShip.PositionKilometres = FVector(X, Y, Z);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseResolvedCharacter(
	const FString& Json, FBackendResolvedCharacter& OutResolved)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	int64 AccountId = 0;
	int64 CharacterId = 0;

	// A zero or missing character id is a failure, not a default. Treating it as "character 0"
	// would hand the caller an identity the backend never granted.
	if (!ReadInt64(Object, TEXT("characterId"), CharacterId) || CharacterId <= 0)
	{
		return false;
	}

	if (ReadInt64(Object, TEXT("accountId"), AccountId))
	{
		OutResolved.AccountId = static_cast<int32>(AccountId);
	}

	OutResolved.CharacterId = static_cast<int32>(CharacterId);

	// Null for anybody in flight, which is most of the time. Absent reads as zero -- "put them
	// wherever they spawn" -- rather than as a station, because a sentinel here would land every
	// new character at whichever station happened to hold it.
	int64 Docked = 0;

	if (ReadInt64(Object, TEXT("dockedStationId"), Docked))
	{
		OutResolved.DockedStationId = static_cast<int32>(Docked);
	}

	Object->TryGetStringField(TEXT("characterName"), OutResolved.CharacterName);

	// Where the world last saw them (task 147). All three or none: the server sends null for a
	// character who has never been anywhere, and a position assembled from two of them plus an
	// implied zero is a point in space indistinguishable from a real one. The flag is what the
	// caller reads; the vector on its own cannot say whether the origin is an answer or an absence.
	double LastX = 0.0;
	double LastY = 0.0;
	double LastZ = 0.0;

	if (Object->TryGetNumberField(TEXT("lastSystemX"), LastX)
		&& Object->TryGetNumberField(TEXT("lastSystemY"), LastY)
		&& Object->TryGetNumberField(TEXT("lastSystemZ"), LastZ))
	{
		OutResolved.bHasLastPosition = true;
		OutResolved.LastPositionKilometres = FVector(LastX, LastY, LastZ);
	}

	// Read regardless, because it is false without a position anyway and a flag that is only
	// populated on one branch is one more thing to be wrong about later.
	Object->TryGetBoolField(TEXT("lastSeenFlying"), OutResolved.bLastSeenFlying);

	// Task 145. Absent or zero both mean "no home to go to", and the caller then leaves the character
	// where they spawned, which is what happened before this field existed.
	int64 Home = 0;

	if (ReadInt64(Object, TEXT("homeBodyId"), Home))
	{
		OutResolved.HomeBodyId = static_cast<int32>(Home);
	}

	return true;
}

FString FSpaceMMOBackendProtocol::MakeHitBody(
	const int32 AttackerCharacterId,
	const int32 TargetCharacterId,
	const EBackendHitZone Zone,
	const EBackendHitFacing Facing,
	const FVector& PositionKilometres)
{
	// Nine decimal places, as whereabouts sends them: the position decides which half of the system the shot was
	// fired in, and %f's six would put a shot tens of centimetres from where it was -- harmless here, but a
	// position is a position, and the two should be written the same way.
	return FString::Printf(
		TEXT("{\"attackerCharacterId\":%d,\"targetCharacterId\":%d,\"zone\":%d,\"facing\":%d,\"x\":%.9f,\"y\":%.9f,\"z\":%.9f}"),
		AttackerCharacterId,
		TargetCharacterId,
		static_cast<int32>(Zone),
		static_cast<int32>(Facing),
		PositionKilometres.X,
		PositionKilometres.Y,
		PositionKilometres.Z);
}

bool FSpaceMMOBackendProtocol::ParseHitResult(const FString& Json, FBackendHitResult& OutResult)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid() || !Object->TryGetBoolField(TEXT("landed"), OutResult.bLanded))
	{
		return false;
	}

	Object->TryGetStringField(TEXT("refusal"), OutResult.Refusal);
	Object->TryGetStringField(TEXT("weaponSkillKey"), OutResult.WeaponSkillKey);
	Object->TryGetBoolField(TEXT("killed"), OutResult.bKilled);

	int64 Number = 0;

	if (ReadInt64(Object, TEXT("damage"), Number))
	{
		OutResult.Damage = static_cast<int32>(Number);
	}

	if (ReadInt64(Object, TEXT("targetHealth"), Number))
	{
		OutResult.TargetHealth = static_cast<int32>(Number);
	}

	if (ReadInt64(Object, TEXT("targetMaxHealth"), Number))
	{
		OutResult.TargetMaxHealth = static_cast<int32>(Number);
	}

	ReadInt64(Object, TEXT("weaponXp"), OutResult.WeaponXp);

	return true;
}

namespace
{
	/** An array of keys, a null among them as an empty one, so each keeps its place. */
	TArray<FString> ReadKeys(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<FString> Keys;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;

		if (Object->TryGetArrayField(Field, Values) && Values != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				FString Key;

				if (Value.IsValid() && !Value->IsNull())
				{
					Value->TryGetString(Key);
				}

				Keys.Add(Key);
			}
		}

		return Keys;
	}
}

bool FSpaceMMOBackendProtocol::ParseWeaponBuild(const FString& Json, FBackendWeaponBuild& OutBuild)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);
	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	int64 Number = 0;

	if (!Object.IsValid() || !Object->TryGetStringField(TEXT("skillKey"), OutBuild.SkillKey)
		|| !Object->TryGetArrayField(TEXT("nodes"), Nodes) || Nodes == nullptr)
	{
		return false;
	}

	Object->TryGetStringField(TEXT("name"), OutBuild.Name);
	OutBuild.Level = ReadInt64(Object, TEXT("level"), Number) ? static_cast<int32>(Number) : 0;
	OutBuild.Points = ReadInt64(Object, TEXT("points"), Number) ? static_cast<int32>(Number) : 0;
	OutBuild.PointCount = ReadInt64(Object, TEXT("pointCount"), Number) ? static_cast<int32>(Number) : 0;
	OutBuild.NextPointLevel = ReadInt64(Object, TEXT("nextPointLevel"), Number) ? static_cast<int32>(Number) : 0;
	OutBuild.PointsBeforeCapstone = ReadInt64(Object, TEXT("pointsBeforeCapstone"), Number) ? static_cast<int32>(Number) : 0;
	OutBuild.ResetMinorUnits = ReadInt64(Object, TEXT("resetMinorUnits"), Number) ? Number : 0;
	OutBuild.Taken = ReadKeys(Object, TEXT("taken"));
	OutBuild.Equipped = ReadKeys(Object, TEXT("equipped"));
	OutBuild.Nodes.Reset();

	for (const TSharedPtr<FJsonValue>& Value : *Nodes)
	{
		const TSharedPtr<FJsonObject>* Read = nullptr;

		if (!Value.IsValid() || !Value->TryGetObject(Read) || Read == nullptr)
		{
			continue;
		}

		FBackendWeaponNode& Node = OutBuild.Nodes.AddDefaulted_GetRef();
		(*Read)->TryGetStringField(TEXT("key"), Node.Key);
		(*Read)->TryGetStringField(TEXT("name"), Node.Name);
		(*Read)->TryGetStringField(TEXT("treeKey"), Node.TreeKey);
		(*Read)->TryGetStringField(TEXT("treeName"), Node.TreeName);
		(*Read)->TryGetStringField(TEXT("upgrades"), Node.Upgrades);
		(*Read)->TryGetStringField(TEXT("effect"), Node.Effect);
		(*Read)->TryGetStringField(TEXT("treeTheme"), Node.TreeTheme);
		Node.CooldownSeconds = ReadInt64(*Read, TEXT("cooldownSeconds"), Number) ? static_cast<int32>(Number) : 0;

		if (ReadInt64(*Read, TEXT("kind"), Number))
		{
			Node.Kind = static_cast<EBackendWeaponNodeKind>(Number);
		}
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseCombatStatus(const FString& Json, FBackendCombatStatus& OutStatus)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	int64 Number = 0;

	if (!Object.IsValid() || !ReadInt64(Object, TEXT("maxHealth"), Number))
	{
		return false;
	}

	OutStatus.MaxHealth = static_cast<int32>(Number);

	if (ReadInt64(Object, TEXT("characterId"), Number))
	{
		OutStatus.CharacterId = static_cast<int32>(Number);
	}

	if (ReadInt64(Object, TEXT("health"), Number))
	{
		OutStatus.Health = static_cast<int32>(Number);
	}

	// Null for never: health was never touched, and there is no fight to wait out.
	if (!Object->TryGetNumberField(TEXT("secondsSinceCombat"), OutStatus.SecondsSinceCombat))
	{
		OutStatus.SecondsSinceCombat = -1.0;
	}

	// Null when Weapon 1 is empty or broken: no weapon, rather than a weapon of zeroes.
	const TSharedPtr<FJsonObject>* Weapon = nullptr;

	OutStatus.bHasWeapon = Object->TryGetObjectField(TEXT("weapon"), Weapon) && Weapon != nullptr && Weapon->IsValid();

	if (OutStatus.bHasWeapon)
	{
		const TSharedPtr<FJsonObject>& W = *Weapon;

		ReadInt64(W, TEXT("itemInstanceId"), OutStatus.Weapon.ItemInstanceId);
		W->TryGetStringField(TEXT("itemKey"), OutStatus.Weapon.ItemKey);
		W->TryGetStringField(TEXT("name"), OutStatus.Weapon.Name);
		W->TryGetStringField(TEXT("skillKey"), OutStatus.Weapon.SkillKey);

		if (ReadInt64(W, TEXT("damage"), Number))
		{
			OutStatus.Weapon.Damage = static_cast<int32>(Number);
		}

		if (ReadInt64(W, TEXT("cooldownMs"), Number))
		{
			OutStatus.Weapon.CooldownMs = static_cast<int32>(Number);
		}

		if (ReadInt64(W, TEXT("rangeMetres"), Number))
		{
			OutStatus.Weapon.RangeMetres = static_cast<int32>(Number);
		}

		OutStatus.Weapon.Abilities = ReadKeys(W, TEXT("abilities"));

		// Heat and the heavy attack (task 232): objects, or null for a weapon without them, as with the weapon itself.
		const TSharedPtr<FJsonObject>* HeatObject = nullptr;

		if (W->TryGetObjectField(TEXT("heat"), HeatObject) && HeatObject != nullptr && HeatObject->IsValid())
		{
			const TSharedPtr<FJsonObject>& H = *HeatObject;
			FSpaceMMOHeatRates& Rates = OutStatus.Weapon.Heat;

			Rates.PerShot = ReadInt64(H, TEXT("perShot"), Number) ? static_cast<float>(Number) : 0.0f;
			Rates.DrainPerSecond = ReadInt64(H, TEXT("drainPerSecond"), Number) ? static_cast<float>(Number) : 0.0f;
			Rates.DrainDelaySeconds = ReadInt64(H, TEXT("drainDelayMs"), Number) ? Number / 1000.0f : 0.0f;
			Rates.OverheatSeconds = ReadInt64(H, TEXT("overheatMs"), Number) ? Number / 1000.0f : 0.0f;
			Rates.RestartAt = ReadInt64(H, TEXT("restartAt"), Number) ? static_cast<float>(Number) : 0.0f;
		}

		const TSharedPtr<FJsonObject>* HeavyObject = nullptr;

		if (W->TryGetObjectField(TEXT("heavy"), HeavyObject) && HeavyObject != nullptr && HeavyObject->IsValid())
		{
			const TSharedPtr<FJsonObject>& V = *HeavyObject;
			FSpaceMMOHeavyRates& Heavy = OutStatus.Weapon.Heavy;

			Heavy.ChargeSeconds = ReadInt64(V, TEXT("chargeMs"), Number) ? Number / 1000.0f : 0.0f;
			Heavy.DamagePercent = ReadInt64(V, TEXT("damagePercent"), Number) ? static_cast<int32>(Number) : 100;
			Heavy.Heat = ReadInt64(V, TEXT("heat"), Number) ? static_cast<float>(Number) : 0.0f;
			Heavy.Pierces = ReadInt64(V, TEXT("pierces"), Number) ? static_cast<int32>(Number) : 0;
		}
	}

	// Missing from an API older than task 101: 0, which the caller reads as "leave the pool as it is".
	if (ReadInt64(Object, TEXT("maxStamina"), Number))
	{
		OutStatus.MaxStamina = static_cast<int32>(Number);
	}

	// What judging their fights needs (task 205). Faction is the C# enum's number; an unknown one is A's, which only
	// an API newer than this client could send.
	if (ReadInt64(Object, TEXT("faction"), Number))
	{
		OutStatus.Faction = ToEnum(Number, EBackendFaction::A, static_cast<int64>(EBackendFaction::B));
	}

	Object->TryGetBoolField(TEXT("protected"), OutStatus.bProtected);

	OutStatus.RecentAttacks.Reset();

	const TArray<TSharedPtr<FJsonValue>>* Attacks = nullptr;

	if (Object->TryGetArrayField(TEXT("recentAttacks"), Attacks) && Attacks != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Attacks)
		{
			const TSharedPtr<FJsonObject>* Attack = nullptr;
			FBackendRecentAttack Read;
			int64 Attacker = 0;
			int64 Target = 0;

			if (Value.IsValid() && Value->TryGetObject(Attack) && Attack != nullptr
				&& ReadInt64(*Attack, TEXT("attackerCharacterId"), Attacker)
				&& ReadInt64(*Attack, TEXT("targetCharacterId"), Target)
				&& (*Attack)->TryGetNumberField(TEXT("secondsAgo"), Read.SecondsAgo))
			{
				Read.AttackerCharacterId = static_cast<int32>(Attacker);
				Read.TargetCharacterId = static_cast<int32>(Target);
				OutStatus.RecentAttacks.Add(Read);
			}
		}
	}

	return true;
}

FString FSpaceMMOBackendProtocol::MakeStaminaSpentBody(const int32 CharacterId, const int32 Spent, const FGuid& ReportId)
{
	return ReportId.IsValid()
		? FString::Printf(TEXT("{\"characterId\":%d,\"spent\":%d,\"reportId\":\"%s\"}"),
			CharacterId, Spent, *ReportId.ToString(EGuidFormats::DigitsWithHyphensLower))
		: FString::Printf(TEXT("{\"characterId\":%d,\"spent\":%d}"), CharacterId, Spent);
}

bool FSpaceMMOBackendProtocol::ParseCombatRules(const FString& Json, FBackendCombatRules& OutRules)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	const TArray<TSharedPtr<FJsonValue>>* Capital = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Direction = nullptr;

	if (!Object.IsValid()
		|| !Object->TryGetArrayField(TEXT("capital"), Capital) || Capital == nullptr || Capital->Num() != 3
		|| !Object->TryGetArrayField(TEXT("factionADirection"), Direction) || Direction == nullptr || Direction->Num() != 3
		|| !Object->TryGetNumberField(TEXT("safeRadiusKm"), OutRules.SafeRadiusKilometres)
		|| !Object->TryGetNumberField(TEXT("contestedRadiusKm"), OutRules.ContestedRadiusKilometres)
		|| !ReadInt64(Object, TEXT("retaliationTicks"), OutRules.RetaliationTicks))
	{
		return false;
	}

	OutRules.CapitalKilometres = FVector((*Capital)[0]->AsNumber(), (*Capital)[1]->AsNumber(), (*Capital)[2]->AsNumber());
	OutRules.FactionADirection =
		FVector((*Direction)[0]->AsNumber(), (*Direction)[1]->AsNumber(), (*Direction)[2]->AsNumber());

	return true;
}

FString FSpaceMMOBackendProtocol::MakeFightReportBody(const FBackendFightReport& Report)
{
	FString Output;

	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);

	// Times to the millisecond in UTC with a Z, which DateTimeOffset reads as UTC whatever the API machine's zone.
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("id"), Report.Id.ToString(EGuidFormats::DigitsWithHyphensLower));

	Writer->WriteArrayStart(TEXT("hits"));

	for (const FBackendFightReportHit& Hit : Report.Hits)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("attackerCharacterId"), Hit.AttackerCharacterId);
		Writer->WriteValue(TEXT("targetCharacterId"), Hit.TargetCharacterId);
		Writer->WriteValue(TEXT("weaponSkillKey"), Hit.WeaponSkillKey);
		Writer->WriteValue(TEXT("damage"), Hit.Damage);
		Writer->WriteValue(TEXT("killed"), Hit.bKilled);
		Writer->WriteValue(TEXT("at"), Hit.At.ToIso8601());
		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();
	Writer->WriteArrayStart(TEXT("fighters"));

	for (const FBackendFightReportFighter& Fighter : Report.Fighters)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("characterId"), Fighter.CharacterId);
		Writer->WriteValue(TEXT("health"), Fighter.Health);
		Writer->WriteValue(TEXT("lastCombatAt"), Fighter.LastCombatAt.ToIso8601());
		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();
	Writer->WriteArrayStart(TEXT("creatureKills"));

	for (const FBackendFightReportCreatureKill& Kill : Report.CreatureKills)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("creatureKey"), Kill.CreatureKey);
		Writer->WriteValue(TEXT("at"), Kill.At.ToIso8601());
		Writer->WriteArrayStart(TEXT("payees"));

		for (const FBackendFightReportPayee& Payee : Kill.Payees)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("characterId"), Payee.CharacterId);
			Writer->WriteValue(TEXT("weaponSkillKey"), Payee.WeaponSkillKey);
			Writer->WriteObjectEnd();
		}

		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();
	Writer->WriteArrayStart(TEXT("killedByCreatures"));

	for (const FBackendFightReportKilledByCreature& Killed : Report.KilledByCreatures)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("characterId"), Killed.CharacterId);
		Writer->WriteValue(TEXT("creatureKey"), Killed.CreatureKey);
		Writer->WriteValue(TEXT("at"), Killed.At.ToIso8601());
		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd();
	Writer->Close();

	return Output;
}

bool FSpaceMMOBackendProtocol::ParseFightReportAnswer(const FString& Json, FBackendFightReportAnswer& OutAnswer)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	FString Id;
	const TArray<TSharedPtr<FJsonValue>>* Fighters = nullptr;

	if (!Object.IsValid() || !Object->TryGetStringField(TEXT("id"), Id) || !FGuid::Parse(Id, OutAnswer.Id)
		|| !Object->TryGetArrayField(TEXT("fighters"), Fighters) || Fighters == nullptr)
	{
		return false;
	}

	Object->TryGetBoolField(TEXT("repeat"), OutAnswer.bRepeat);

	OutAnswer.MaxHealthByCharacter.Reset();

	for (const TSharedPtr<FJsonValue>& Value : *Fighters)
	{
		const TSharedPtr<FJsonObject>* Fighter = nullptr;
		int64 Character = 0;
		int64 Max = 0;

		if (Value.IsValid() && Value->TryGetObject(Fighter) && Fighter != nullptr
			&& ReadInt64(*Fighter, TEXT("characterId"), Character) && ReadInt64(*Fighter, TEXT("maxHealth"), Max))
		{
			OutAnswer.MaxHealthByCharacter.Add(static_cast<int32>(Character), static_cast<int32>(Max));
		}
	}

	const auto ReadIds = [&Object](const TCHAR* Field, TArray<int32>& Out)
	{
		Out.Reset();

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;

		if (Object->TryGetArrayField(Field, Values) && Values != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(static_cast<int32>(Value->AsNumber()));
			}
		}
	};

	ReadIds(TEXT("deaths"), OutAnswer.Deaths);
	ReadIds(TEXT("unknown"), OutAnswer.Unknown);

	OutAnswer.UnknownCreatures.Reset();

	const TArray<TSharedPtr<FJsonValue>>* Creatures = nullptr;

	if (Object->TryGetArrayField(TEXT("unknownCreatures"), Creatures) && Creatures != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Creatures)
		{
			FString Key;

			if (Value.IsValid() && Value->TryGetString(Key))
			{
				OutAnswer.UnknownCreatures.Add(Key);
			}
		}
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseStaminaSpent(const FString& Json, FBackendStaminaSpent& OutSpent)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	int64 Number = 0;

	if (!Object.IsValid() || !ReadInt64(Object, TEXT("maxStamina"), Number))
	{
		return false;
	}

	OutSpent.MaxStamina = static_cast<int32>(Number);

	if (ReadInt64(Object, TEXT("characterId"), Number))
	{
		OutSpent.CharacterId = static_cast<int32>(Number);
	}

	if (ReadInt64(Object, TEXT("level"), Number))
	{
		OutSpent.Level = static_cast<int32>(Number);
	}

	ReadInt64(Object, TEXT("xpAwarded"), OutSpent.XpAwarded);

	return true;
}

bool FSpaceMMOBackendProtocol::ParseRespawn(const FString& Json, FBackendRespawn& OutRespawn)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	int64 Number = 0;

	if (!Object.IsValid() || !ReadInt64(Object, TEXT("stationId"), Number))
	{
		return false;
	}

	OutRespawn.StationId = static_cast<int32>(Number);
	Object->TryGetStringField(TEXT("stationKey"), OutRespawn.StationKey);

	if (ReadInt64(Object, TEXT("health"), Number))
	{
		OutRespawn.Health = static_cast<int32>(Number);
	}

	if (ReadInt64(Object, TEXT("maxHealth"), Number))
	{
		OutRespawn.MaxHealth = static_cast<int32>(Number);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseGatherResult(
	const FString& Json, FBackendGatherResult& OutResult)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	int64 ItemDefId = 0;
	int64 Quantity = 0;
	int64 XpAwarded = 0;
	int64 NodeRemaining = 0;

	if (ReadInt64(Object, TEXT("itemDefId"), ItemDefId))
	{
		OutResult.ItemDefId = static_cast<int32>(ItemDefId);
	}

	if (ReadInt64(Object, TEXT("quantity"), Quantity))
	{
		OutResult.Quantity = static_cast<int32>(Quantity);
	}

	// Through ReadInt64 rather than a double, like every other quantity that accumulates without
	// bound. XP reaches 13,034,431 at level 99 today, which is comfortably exact — but the guard
	// belongs on the field, not on the value it happens to hold this year.
	if (ReadInt64(Object, TEXT("xpAwarded"), XpAwarded))
	{
		OutResult.XpAwarded = XpAwarded;
	}

	if (ReadInt64(Object, TEXT("nodeRemaining"), NodeRemaining))
	{
		OutResult.NodeRemaining = static_cast<int32>(NodeRemaining);
	}

	Object->TryGetBoolField(TEXT("depleted"), OutResult.bDepleted);
	Object->TryGetBoolField(TEXT("noRoom"), OutResult.bNoRoom);

	return true;
}

namespace
{
	/**
	 * Reads a colour authored as "r,g,b" in 0..1, or returns false.
	 *
	 * Three numbers in a string rather than three fields, because a palette is read and edited by a
	 * person: "0.35,0.12,0.07" on one line is legible in a diff in a way three keys are not. Parsed
	 * strictly -- a malformed colour is a content mistake worth noticing, not something to guess at.
	 */
	bool ParseColour(
		const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FLinearColor& OutColour)
	{
		FString Text;

		if (!Object.IsValid() || !Object->TryGetStringField(Field, Text) || Text.IsEmpty())
		{
			return false;
		}

		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","));

		if (Parts.Num() != 3)
		{
			return false;
		}

		OutColour = FLinearColor(
			FCString::Atof(*Parts[0].TrimStartAndEnd()),
			FCString::Atof(*Parts[1].TrimStartAndEnd()),
			FCString::Atof(*Parts[2].TrimStartAndEnd()),
			1.0f);

		return true;
	}
}

bool FSpaceMMOBackendProtocol::ParseBodies(const FString& Json, TArray<FBackendBody>& OutBodies)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutBodies.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendBody Body;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Body.Key))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Body.Name);
		Object->TryGetNumberField(TEXT("radiusKm"), Body.RadiusKilometres);

		// All three together, and only then. A body the server has not placed sends nulls, and
		// reading them into a zero vector would put that planet at the centre of the star system
		// -- which is a position, not an absence, and nothing downstream could tell the difference.
		// Two of three is a malformed row rather than an unplaced body; the content validator
		// refuses it at load, and treating it as unplaced here is the safe reading either way.
		{
			double X = 0.0;
			double Y = 0.0;
			double Z = 0.0;

			Body.bHasSystemPosition =
				Object->TryGetNumberField(TEXT("systemX"), X)
				&& Object->TryGetNumberField(TEXT("systemY"), Y)
				&& Object->TryGetNumberField(TEXT("systemZ"), Z);

			if (Body.bHasSystemPosition)
			{
				Body.SystemPositionKilometres = FVector(X, Y, Z);
			}
		}

		// Where its new characters start (task 145): all three or none, for the same reason, and a
		// zero direction is no direction.
		{
			double X = 0.0;
			double Y = 0.0;
			double Z = 0.0;

			Body.bHasStart =
				Object->TryGetNumberField(TEXT("startX"), X)
				&& Object->TryGetNumberField(TEXT("startY"), Y)
				&& Object->TryGetNumberField(TEXT("startZ"), Z)
				&& !FVector(X, Y, Z).IsNearlyZero();

			if (Body.bHasStart)
			{
				Body.StartDirection = FVector(X, Y, Z);
			}
		}

		// All or nothing. A half-authored palette -- two colours and no third -- would blend toward
		// whatever the default happened to be and look deliberate, so a body counts as painted only
		// when every colour arrived.
		Body.bHasAppearance =
			ParseColour(Object, TEXT("lowColour"), Body.LowColour)
			&& ParseColour(Object, TEXT("highColour"), Body.HighColour)
			&& ParseColour(Object, TEXT("rockColour"), Body.RockColour);

		if (Body.bHasAppearance)
		{
			double Scratch = 0.0;

			if (Object->TryGetNumberField(TEXT("heightFrom"), Scratch))
			{
				Body.HeightFrom = static_cast<float>(Scratch);
			}

			if (Object->TryGetNumberField(TEXT("heightTo"), Scratch))
			{
				Body.HeightTo = static_cast<float>(Scratch);
			}

			if (Object->TryGetNumberField(TEXT("slopeFrom"), Scratch))
			{
				Body.SlopeFrom = static_cast<float>(Scratch);
			}

			if (Object->TryGetNumberField(TEXT("slopeTo"), Scratch))
			{
				Body.SlopeTo = static_cast<float>(Scratch);
			}
		}

		// Shape is independent of palette: a body may be painted before anybody has decided how
		// rugged it is, or shaped before anybody has decided its colour. All three are required
		// together, because a seed without a frequency would build a landscape nobody authored.
		double Elevation = 0.0;
		double Frequency = 0.0;

		Body.bHasTerrain =
			ReadInt64(Object, TEXT("terrainSeed"), Body.TerrainSeed)
			&& Object->TryGetNumberField(TEXT("maxElevationKm"), Elevation)
			&& Object->TryGetNumberField(TEXT("baseFrequency"), Frequency);

		if (Body.bHasTerrain)
		{
			Body.MaxElevationKilometres = Elevation;
			Body.BaseFrequency = Frequency;
		}

		// Levelled ground (task 168). A pad missing any of its numbers is dropped whole rather than
		// read with a zero in it: a zero radius is no pad, but a zero elevation is a pit to sea level
		// where a city was meant to stand.
		const TArray<TSharedPtr<FJsonValue>>* Pads = nullptr;

		if (Object->TryGetArrayField(TEXT("terrainPads"), Pads) && Pads != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& PadValue : *Pads)
			{
				const TSharedPtr<FJsonObject>* PadObject = nullptr;

				if (!PadValue.IsValid() || !PadValue->TryGetObject(PadObject) || PadObject == nullptr)
				{
					continue;
				}

				FBackendTerrainPad Pad;
				double DX = 0.0;
				double DY = 0.0;
				double DZ = 0.0;

				const bool bComplete =
					(*PadObject)->TryGetStringField(TEXT("stationKey"), Pad.StationKey)
					&& (*PadObject)->TryGetNumberField(TEXT("directionX"), DX)
					&& (*PadObject)->TryGetNumberField(TEXT("directionY"), DY)
					&& (*PadObject)->TryGetNumberField(TEXT("directionZ"), DZ)
					&& (*PadObject)->TryGetNumberField(TEXT("flatRadiusKm"), Pad.FlatRadiusKilometres)
					&& (*PadObject)->TryGetNumberField(TEXT("blendKm"), Pad.BlendKilometres)
					&& (*PadObject)->TryGetNumberField(TEXT("elevationKm"), Pad.ElevationKilometres);

				// Not logged here -- this file only parses. The paint pass names every pad it applies,
				// so one dropped here shows up there as a city standing on unlevelled ground.
				if (!bComplete)
				{
					continue;
				}

				Pad.Direction = FVector(DX, DY, DZ);
				Body.TerrainPads.Add(Pad);
			}
		}

		int64 Id = 0;
		int64 StarSystemId = 0;

		if (ReadInt64(Object, TEXT("id"), Id))
		{
			Body.Id = static_cast<int32>(Id);
		}

		if (ReadInt64(Object, TEXT("starSystemId"), StarSystemId))
		{
			Body.StarSystemId = static_cast<int32>(StarSystemId);
		}

		OutBodies.Add(Body);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseDockedStation(
	const FString& Json, int32& OutStationId)
{
	OutStationId = 0;

	const TSharedPtr<FJsonObject> Object = ParseObject(Json);

	if (!Object.IsValid())
	{
		return false;
	}

	// A null station is the ordinary answer for anybody in flight, so it is read as zero rather
	// than as a parse failure. Treating it as an error would log a complaint every couple of
	// seconds for the whole time somebody is travelling.
	int64 Station = 0;

	if (ReadInt64(Object, TEXT("stationId"), Station))
	{
		OutStationId = static_cast<int32>(Station);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseStations(
	const FString& Json, TArray<FBackendStation>& OutStations)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutStations.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;

		FBackendStation Station;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Station.Key))
		{
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Station.Name);
		Object->TryGetStringField(TEXT("kind"), Station.Kind);

		int64 Scratch = 0;

		if (ReadInt64(Object, TEXT("id"), Scratch))
		{
			Station.Id = static_cast<int32>(Scratch);
		}

		if (ReadInt64(Object, TEXT("bodyId"), Scratch))
		{
			Station.BodyId = static_cast<int32>(Scratch);
		}

		Object->TryGetNumberField(TEXT("dockingRangeKm"), Station.DockingRangeKilometres);

		// Placed one way or the other, never both, and unplaced is allowed. The server refuses to
		// serve both, so reading the direction first and only falling through to a system
		// position means a row that somehow carried both would be drawn on its body rather than
		// in two places at once.
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;

		if (Object->TryGetNumberField(TEXT("directionX"), X)
			&& Object->TryGetNumberField(TEXT("directionY"), Y)
			&& Object->TryGetNumberField(TEXT("directionZ"), Z))
		{
			const FVector Direction(X, Y, Z);

			// A zero direction names no point on the sphere and normalising it gives a NaN, which
			// would be a station at no position rather than a visible mistake.
			if (!Direction.IsNearlyZero())
			{
				Station.Direction = Direction.GetSafeNormal();
				Station.bOnBody = true;
				Station.bPlaced = true;
			}
		}
		else if (Object->TryGetNumberField(TEXT("systemX"), X)
			&& Object->TryGetNumberField(TEXT("systemY"), Y)
			&& Object->TryGetNumberField(TEXT("systemZ"), Z))
		{
			Station.Position = FSystemCoordinate(FVector(X, Y, Z));
			Station.bOnBody = false;
			Station.bPlaced = true;
		}

		// A station on a body with no direction, or one in deep space with no coordinate, stays
		// unplaced rather than being dropped. It exists, it is listed, and nothing can dock at it.
		OutStations.Add(Station);
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseCreatures(
	const FString& Json, TArray<FBackendCreatureKind>& OutKinds, TArray<FBackendCreatureZone>& OutZones)
{
	OutKinds.Reset();
	OutZones.Reset();

	TSharedPtr<FJsonObject> Root;

	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Kinds = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Zones = nullptr;

	if (!Root->TryGetArrayField(TEXT("creatures"), Kinds) || !Root->TryGetArrayField(TEXT("zones"), Zones))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Kinds)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
		FBackendCreatureKind Kind;
		FString Temper;

		if (!Object.IsValid()
			|| !Object->TryGetStringField(TEXT("key"), Kind.Key)
			|| !Object->TryGetStringField(TEXT("asset"), Kind.Asset) || Kind.Asset.IsEmpty()
			|| !Object->TryGetStringField(TEXT("temper"), Temper))
		{
			continue;
		}

		if (Temper == TEXT("Hostile"))
		{
			Kind.Temper = EBackendCreatureTemper::Hostile;
		}
		else if (Temper == TEXT("Neutral"))
		{
			Kind.Temper = EBackendCreatureTemper::Neutral;
		}
		else if (Temper == TEXT("Skittish"))
		{
			Kind.Temper = EBackendCreatureTemper::Skittish;
		}
		else
		{
			// A newer API's temper this client has no behaviour for: not guessed at as one it has.
			continue;
		}

		Object->TryGetStringField(TEXT("name"), Kind.Name);
		Object->TryGetNumberField(TEXT("health"), Kind.Health);
		Object->TryGetNumberField(TEXT("walkMetresPerSecond"), Kind.WalkMetresPerSecond);
		Object->TryGetNumberField(TEXT("runMetresPerSecond"), Kind.RunMetresPerSecond);
		Object->TryGetNumberField(TEXT("noticeMetres"), Kind.NoticeMetres);
		Object->TryGetNumberField(TEXT("chaseMetres"), Kind.ChaseMetres);
		Object->TryGetNumberField(TEXT("respawnSeconds"), Kind.RespawnSeconds);
		Object->TryGetStringField(TEXT("attackClip"), Kind.AttackClip);
		Object->TryGetNumberField(TEXT("attackDamage"), Kind.AttackDamage);
		Object->TryGetNumberField(TEXT("attackEverySeconds"), Kind.AttackEverySeconds);

		OutKinds.Add(MoveTemp(Kind));
	}

	for (const TSharedPtr<FJsonValue>& Value : *Zones)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
		FBackendCreatureZone Zone;
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;

		if (!Object.IsValid()
			|| !Object->TryGetStringField(TEXT("key"), Zone.Key)
			|| !Object->TryGetStringField(TEXT("bodyKey"), Zone.BodyKey)
			|| !Object->TryGetStringField(TEXT("creatureKey"), Zone.CreatureKey)
			|| !Object->TryGetNumberField(TEXT("count"), Zone.Count)
			|| !Object->TryGetNumberField(TEXT("radiusMetres"), Zone.RadiusMetres)
			|| !Object->TryGetNumberField(TEXT("directionX"), X)
			|| !Object->TryGetNumberField(TEXT("directionY"), Y)
			|| !Object->TryGetNumberField(TEXT("directionZ"), Z))
		{
			continue;
		}

		Zone.Direction = FVector(X, Y, Z);

		if (Zone.Direction.IsNearlyZero() || Zone.Count <= 0 || Zone.RadiusMetres <= 0.0)
		{
			continue;
		}

		Zone.Direction.Normalize();
		OutZones.Add(MoveTemp(Zone));
	}

	return true;
}

bool FSpaceMMOBackendProtocol::ParseResourceNodes(
	const FString& Json, TArray<FBackendResourceNode>& OutNodes)
{
	TArray<TSharedPtr<FJsonValue>> Values;

	if (!ParseArray(Json, Values))
	{
		return false;
	}

	OutNodes.Reset();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		if (!Value.IsValid())
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		FBackendResourceNode Node;

		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("key"), Node.Key))
		{
			continue;
		}

		// The direction is required, and required to be usable. Everything else about a deposit
		// can be missing and still leave something drawable; without a direction there is nowhere
		// to draw it. Read before anything else is stored, so a bad one costs nothing.
		double DirectionX = 0.0;
		double DirectionY = 0.0;
		double DirectionZ = 0.0;

		if (!Object->TryGetNumberField(TEXT("directionX"), DirectionX)
			|| !Object->TryGetNumberField(TEXT("directionY"), DirectionY)
			|| !Object->TryGetNumberField(TEXT("directionZ"), DirectionZ))
		{
			continue;
		}

		Node.Direction = FVector(DirectionX, DirectionY, DirectionZ);

		if (Node.Direction.IsNearlyZero())
		{
			continue;
		}

		// Normalised on arrival even though the server normalises on load and a check constraint
		// stands behind that. It costs one square root per deposit per session, and the failure it
		// prevents — every deposit on the planet displaced by a common factor — would look like a
		// terrain bug rather than a parsing one.
		Node.Direction = Node.Direction.GetSafeNormal();

		Object->TryGetStringField(TEXT("itemKey"), Node.ItemKey);
		Object->TryGetStringField(TEXT("itemName"), Node.ItemName);
		Object->TryGetStringField(TEXT("skillKey"), Node.SkillKey);

		// Absent for a bare-handed deposit, and null rather than missing for a gated one whose tool
		// has somehow gone: TryGetStringField leaves the string empty either way, which is the
		// answer that matters.
		Object->TryGetStringField(TEXT("requiredToolKey"), Node.RequiredToolKey);
		Object->TryGetStringField(TEXT("requiredToolName"), Node.RequiredToolName);

		int64 Id = 0;
		int64 BodyId = 0;
		int64 RequiredLevel = 0;
		int64 QuantityMax = 0;

		if (ReadInt64(Object, TEXT("id"), Id))
		{
			Node.Id = Id;
		}

		if (ReadInt64(Object, TEXT("bodyId"), BodyId))
		{
			Node.BodyId = static_cast<int32>(BodyId);
		}

		if (ReadInt64(Object, TEXT("requiredLevel"), RequiredLevel))
		{
			Node.RequiredLevel = static_cast<int32>(RequiredLevel);
		}

		if (ReadInt64(Object, TEXT("quantityMax"), QuantityMax))
		{
			Node.QuantityMax = static_cast<int32>(QuantityMax);
		}

		OutNodes.Add(Node);
	}

	return true;
}

FString FSpaceMMOBackendProtocol::ExtractErrorMessage(const FString& Body)
{
	const TSharedPtr<FJsonObject> Object = ParseObject(Body);

	if (!Object.IsValid())
	{
		return FString();
	}

	FString Message;

	if (Object->TryGetStringField(TEXT("error"), Message))
	{
		return Message;
	}

	// A validation problem keeps its useful words under "errors", field by field, and its title is
	// "One or more validation errors occurred." -- true, and no help to somebody choosing a name.
	// The first message of the first field, since every one of these the server writes has one.
	const TSharedPtr<FJsonObject>* Errors = nullptr;

	if (Object->TryGetObjectField(TEXT("errors"), Errors) && Errors != nullptr && Errors->IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : (*Errors)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* Messages = nullptr;

			if (Field.Value.IsValid() && Field.Value->TryGetArray(Messages) && Messages != nullptr)
			{
				for (const TSharedPtr<FJsonValue>& Entry : *Messages)
				{
					if (Entry.IsValid() && Entry->TryGetString(Message) && !Message.IsEmpty())
					{
						return Message;
					}
				}
			}
		}
	}

	// RFC 7807 problem details, which is what AddProblemDetails produces. Detail is the specific
	// one, title the general — prefer the specific.
	if (Object->TryGetStringField(TEXT("detail"), Message) && !Message.IsEmpty())
	{
		return Message;
	}

	Object->TryGetStringField(TEXT("title"), Message);

	return Message;
}

FBackendFailure FSpaceMMOBackendProtocol::ClassifyFailure(const int32 HttpStatus, const FString& Body)
{
	FBackendFailure Failure;
	Failure.HttpStatus = HttpStatus;
	Failure.Message = ExtractErrorMessage(Body);

	if (const TSharedPtr<FJsonObject> Object = ParseObject(Body))
	{
		Object->TryGetStringField(TEXT("reason"), Failure.Reason);
	}

	if (HttpStatus == 0)
	{
		Failure.Error = EBackendError::Transport;
		Failure.Message = TEXT("Could not reach the server.");

		return Failure;
	}

	if (HttpStatus >= 200 && HttpStatus < 300)
	{
		Failure.Error = EBackendError::None;

		return Failure;
	}

	if (HttpStatus == 401)
	{
		Failure.Error = EBackendError::Unauthenticated;
	}
	else if (HttpStatus == 404)
	{
		Failure.Error = EBackendError::NotFound;
	}
	else if (HttpStatus >= 400 && HttpStatus < 500)
	{
		Failure.Error = EBackendError::Rejected;
	}
	else
	{
		Failure.Error = EBackendError::Server;
	}

	if (Failure.Message.IsEmpty())
	{
		Failure.Message = FString::Printf(TEXT("Request failed with status %d."), HttpStatus);
	}

	return Failure;
}

FString FBackendCharacter::FormatBalance() const
{
	const int64 Whole = BalanceMinorUnits / 100;
	const int64 Fraction = FMath::Abs(BalanceMinorUnits % 100);

	// Integer arithmetic throughout. Formatting a balance through a float is how a display ends up
	// one credit short of the number the ledger holds.
	return FString::Printf(TEXT("%s.%02lld"), *FText::AsNumber(Whole).ToString(), Fraction);
}
