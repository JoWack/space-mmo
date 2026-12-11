#include "SpaceMMOStationOverlay.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOInventoryScreen.h"
#include "SpaceMMOItemStyleTag.h"
#include "SpaceMMOPlayerController.h"
#include "SpaceMMOShipPawn.h"

namespace
{
	/** What kind the station a player is docked at is, or empty if they are docked nowhere. */
	FString KindOfStation(const USpaceMMOBackendClient& Client, const int32 StationId)
	{
		if (StationId == 0)
		{
			return FString();
		}

		for (const FBackendStation& Station : Client.GetStations())
		{
			if (Station.Id == StationId)
			{
				return Station.Kind;
			}
		}

		return FString();
	}

	/** The hull the selected character flies, or zero. */
	int64 ActiveHullOf(const USpaceMMOBackendClient& Client)
	{
		const int32 Selected = Client.GetSelectedCharacterId();

		for (const FBackendCharacter& Character : Client.GetCharacters())
		{
			if (Character.Id == Selected)
			{
				return Character.ActiveShipItemInstanceId;
			}
		}

		return 0;
	}
}

void USpaceMMOTextRow::SetLine(const FString& Line)
{
	if (LineText != nullptr)
	{
		LineText->SetText(FText::FromString(Line));
	}

	RequestRestyle();
}

void USpaceMMOTextRow::SetHeading(const FString& Heading)
{
	Role = SpaceMMO::Style::ETextRole::Group;

	SetLine(Heading);
}

void USpaceMMOTextRow::SetNote(const FString& Note)
{
	Role = SpaceMMO::Style::ETextRole::Note;

	SetLine(Note);
}

SpaceMMO::Style::ERowLook USpaceMMOTextRow::Look() const
{
	// A heading's spacing: air above, none below, so it sits on the rows it names.
	return Role == SpaceMMO::Style::ETextRole::Group ? SpaceMMO::Style::ERowLook::Heading : Super::Look();
}

void USpaceMMOTextRow::StyleTexts(const SpaceMMO::Style::ERowLook InLook)
{
	SpaceMMO::PanelLook::Apply(LineText, Role);

	// The text row has no RowFrame, so a heading's air above it is set on the text.
	if (LineText != nullptr)
	{
		LineText->SetMargin(Role == SpaceMMO::Style::ETextRole::Group ? FMargin(4.0f, 16.0f, 4.0f, 4.0f) : FMargin(4.0f, 2.0f));
	}
}

namespace
{
	/** A price, or a dash where none exists. Zero is a legal price, so blank must not mean zero. */
	FString PriceOrDash(const bool bHas, const int64 MinorUnits)
	{
		return bHas
			? FString::Printf(TEXT("%s cr"), *FSpaceMMOBackendProtocol::FormatCredits(MinorUnits))
			: FString(TEXT("—"));
	}
}

void USpaceMMOMarketRow::SetRow(const FSpaceMMOMarketRowText& InRow)
{
	Row = InRow;

	auto Set = [](UTextBlock* Block, const FString& Value)
	{
		if (Block != nullptr)
		{
			Block->SetText(FText::FromString(Value));
		}
	};

	Set(NameText, Row.Name);
	Set(SellText, Row.Sell);
	Set(BuyText, Row.Buy);
	Set(QuantityText, Row.Quantity);

	bTraded = Row.bTraded;

	RequestRestyle();
}

SpaceMMO::Style::ERowLook USpaceMMOMarketRow::Look() const
{
	return bSelected ? SpaceMMO::Style::ERowLook::Selected : Super::Look();
}

void USpaceMMOMarketRow::StyleTexts(const SpaceMMO::Style::ERowLook InLook)
{
	using namespace SpaceMMO;

	// An item nobody trades here is still listed, so it can be offered; it is just quieter.
	PanelLook::Apply(NameText, bTraded ? Style::ETextRole::Body : Style::ETextRole::Dimmed);
	PanelLook::ApplyFigure(SellText, Style::ETextRole::Figure);
	PanelLook::ApplyFigure(BuyText, Style::ETextRole::Figure);
	PanelLook::ApplyFigure(QuantityText, Style::ETextRole::Figure);
}

FReply USpaceMMOMarketRow::NativeOnMouseButtonDown(
	const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (USpaceMMOStationOverlay* Overlay = OwningOverlay.Get())
	{
		Overlay->SelectMarketItem(Row.ItemDefId);

		return FReply::Handled();
	}

	return FReply::Unhandled();
}

void USpaceMMOBookRow::SetRow(const FSpaceMMOBookRowText& InRow)
{
	Row = InRow;

	auto Set = [](UTextBlock* Block, const FString& Value)
	{
		if (Block != nullptr)
		{
			Block->SetText(FText::FromString(Value));
		}
	};

	Set(HeadingText, Row.Heading);
	Set(QuantityText, Row.Quantity);
	Set(PriceText, Row.Price);
	Set(ActionText, Row.ActionLabel);

	bIsHeading = Row.bIsHeading;
	bCanTake = Row.bCanTake;

	RequestRestyle();
}

SpaceMMO::Style::ERowLook USpaceMMOBookRow::Look() const
{
	return bIsHeading ? SpaceMMO::Style::ERowLook::Heading : Super::Look();
}

void USpaceMMOBookRow::StyleTexts(const SpaceMMO::Style::ERowLook InLook)
{
	using namespace SpaceMMO;

	// Both figures right-aligned in their own columns. Left-aligned, the quantity ran into the price beside
	// it and "4" and "20.00 cr" read as "420.00 cr" (3 October's look at the panels).
	PanelLook::Apply(HeadingText, bIsHeading ? Style::ETextRole::Group : Style::ETextRole::Body);
	PanelLook::ApplyFigure(QuantityText, Style::ETextRole::Figure, 90.0f);
	PanelLook::ApplyFigure(PriceText, Style::ETextRole::Body);
	PanelLook::Apply(ActionText, Style::ETextRole::ButtonSmall);
}

void USpaceMMOBookRow::Take()
{
	if (USpaceMMOStationOverlay* Overlay = OwningOverlay.Get(); Overlay != nullptr && bCanTake)
	{
		Overlay->TakeBookOrder(Row.OrderId);
	}
}

TArray<FSpaceMMOBookRowText> USpaceMMOStationOverlay::BuildBookRows(
	const TArray<FBackendBookEntry>& Book, const bool bLoaded)
{
	if (!bLoaded)
	{
		FSpaceMMOBookRowText Waiting;
		Waiting.bIsHeading = true;
		Waiting.Heading = TEXT("loading...");

		return { Waiting };
	}

	TArray<FBackendBookEntry> Asks = Book.FilterByPredicate(
		[](const FBackendBookEntry& E) { return E.Side == EBackendOrderSide::Sell; });

	TArray<FBackendBookEntry> Bids = Book.FilterByPredicate(
		[](const FBackendBookEntry& E) { return E.Side == EBackendOrderSide::Buy; });

	// Cheapest ask and richest bid first: each side leads with the price nearest the spread, which
	// is the one somebody deciding whether to trade would actually get.
	Asks.Sort([](const FBackendBookEntry& A, const FBackendBookEntry& B)
		{ return A.PriceMinorUnits < B.PriceMinorUnits; });

	Bids.Sort([](const FBackendBookEntry& A, const FBackendBookEntry& B)
		{ return A.PriceMinorUnits > B.PriceMinorUnits; });

	TArray<FSpaceMMOBookRowText> Rows;

	auto AppendSide = [&Rows](
		const TCHAR* Heading,
		const TCHAR* Verb,
		const TArray<FBackendBookEntry>& Entries)
	{
		FSpaceMMOBookRowText HeadingRow;
		HeadingRow.bIsHeading = true;
		HeadingRow.Heading = Heading;

		Rows.Add(HeadingRow);

		if (Entries.Num() == 0)
		{
			// Worded rather than left blank. An empty gap under a heading reads as a request that
			// failed, and "nobody is selling this" is a thing a buyer needs told.
			FSpaceMMOBookRowText Empty;
			Empty.bIsHeading = true;
			Empty.Heading = TEXT("   none");

			Rows.Add(Empty);

			return;
		}

		for (const FBackendBookEntry& Entry : Entries)
		{
			FSpaceMMOBookRowText Row;
			Row.OrderId = Entry.OrderId;
			Row.Quantity = ASpaceMMOPlayerController::GroupDigits(Entry.QuantityRemaining);

			Row.Price = FString::Printf(
				TEXT("%s cr"), *FSpaceMMOBackendProtocol::FormatCredits(Entry.PriceMinorUnits));

			// Sized to this row, because taking it fills exactly this much.
			Row.ActionLabel = FString::Printf(
				TEXT("%s %s"), Verb, *ASpaceMMOPlayerController::GroupDigits(Entry.QuantityRemaining));

			// Not your own. Matching refuses a self-trade, so taking one would place an order that
			// cannot cross and simply rests -- which is how an ask at 0.01 and a bid at 20.00 came
			// to sit on one book looking like a broken market.
			Row.bCanTake = !Entry.bIsYours;

			Rows.Add(Row);
		}
	};

	// A resting sell order is something you buy from, and a resting buy order is something you sell
	// into. The verb on the button is what the player would be doing, not what the order is.
	AppendSide(TEXT("SELLING"), TEXT("Buy"), Asks);
	AppendSide(TEXT("BUYING"), TEXT("Sell"), Bids);

	return Rows;
}

void USpaceMMOStationOverlay::TakeBookOrder(const int64 OrderId)
{
	ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	USpaceMMOBackendClient* Client = MarketClient();

	if (Controller == nullptr || Client == nullptr)
	{
		return;
	}

	const FBackendBookEntry* Entry = Client->GetBook().FindByPredicate(
		[OrderId](const FBackendBookEntry& E) { return E.OrderId == OrderId; });

	if (Entry == nullptr || Entry->bIsYours || Entry->QuantityRemaining <= 0)
	{
		return;
	}

	// The book on screen might be another item's if a request is still in flight. Trading against
	// the wrong one would spend real credits on something the player never looked at.
	if (Client->GetBookItemDefId() != SelectedItemDefId || SelectedItemDefId == 0)
	{
		Controller->ShowTransientMessage(TEXT("Book still loading"), ESpaceMMOMessageTone::Warning);

		return;
	}

	// A limit at this order's price rather than a market order. It crosses immediately, and if
	// somebody takes it first this rests rather than chasing the price -- which is what a market
	// order would do and is never what anybody meant.
	Client->PlaceOrder(
		Controller->GetCharacterId(),
		Controller->DockedStationId(),
		SelectedItemDefId,
		Entry->Side == EBackendOrderSide::Sell ? EBackendOrderSide::Buy : EBackendOrderSide::Sell,
		Entry->PriceMinorUnits,
		Entry->QuantityRemaining);
}

void USpaceMMOMyOrderRow::SetRow(const FSpaceMMOMyOrderRowText& InRow)
{
	Row = InRow;

	auto Set = [](UTextBlock* Block, const FString& Value)
	{
		if (Block != nullptr)
		{
			Block->SetText(FText::FromString(Value));
		}
	};

	Set(SideText, Row.Side);
	Set(ItemText, Row.Item);
	Set(QuantityText, Row.Quantity);
	Set(PriceText, Row.Price);
	Set(StationText, Row.Station);

	bElsewhere = Row.bElsewhere;

	RequestRestyle();
}

namespace SpaceMMOMyOrderStyle
{
	/** A sell's tag, or "any style" in a note's grey on a buy: the arrangement Joe approved (task 187). */
	void Apply(UTextBlock* Tag, const FSpaceMMOMyOrderRowText& Row)
	{
		if (Tag == nullptr)
		{
			return;
		}

		if (!Row.bAnyStyle)
		{
			SpaceMMO::ItemStyleTag::Apply(Tag, Row.Style);

			return;
		}

		Tag->SetText(FText::FromString(TEXT("any style")));
		SpaceMMO::PanelLook::Apply(Tag, SpaceMMO::Style::ETextRole::Note);
		Tag->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

SpaceMMO::Style::ERowLook USpaceMMOMyOrderRow::Look() const
{
	return Super::Look();
}

void USpaceMMOMyOrderRow::StyleTexts(const SpaceMMO::Style::ERowLook InLook)
{
	using namespace SpaceMMO;

	PanelLook::Apply(SideText, Style::ETextRole::Figure);
	PanelLook::Apply(ItemText, Style::ETextRole::Body);
	PanelLook::ApplyFigure(QuantityText, Style::ETextRole::Figure, 90.0f);
	PanelLook::ApplyFigure(PriceText, Style::ETextRole::Body);

	// An order resting somewhere else is the one worth finding, so its station is the line that stands
	// out -- in white, not red: it is not an error.
	PanelLook::Apply(StationText, Style::ETextRole::Note,
		bElsewhere ? TOptional<FLinearColor>(Style::TextPrimary()) : TOptional<FLinearColor>());

	SpaceMMOMyOrderStyle::Apply(StyleTagText, Row);
}

void USpaceMMOMyOrderRow::Cancel()
{
	if (USpaceMMOStationOverlay* Overlay = OwningOverlay.Get())
	{
		Overlay->CancelRestingOrder(Row.OrderId);
	}
}

TArray<FSpaceMMOMyOrderRowText> USpaceMMOStationOverlay::BuildMyOrderRows(
	const TArray<FBackendMyOrder>& Orders, const int32 HereStationId)
{
	TArray<FSpaceMMOMyOrderRowText> Rows;

	Rows.Reserve(Orders.Num());

	for (const FBackendMyOrder& Order : Orders)
	{
		FSpaceMMOMyOrderRowText Row;
		Row.OrderId = Order.OrderId;

		// The player's words rather than the book's. The domain says ask and bid throughout and is
		// right to, but somebody looking at their own orders is asking "am I buying or selling this".
		Row.Side = Order.Side == EBackendOrderSide::Sell ? TEXT("SELL") : TEXT("BUY");
		Row.Item = Order.ItemName;

		// A sell holds goods of one style; a buy takes whatever the sellers hold (ADR-0008, task 187).
		Row.bAnyStyle = Order.Side == EBackendOrderSide::Buy;
		Row.Style = Row.bAnyStyle ? EBackendItemStyle::Common : Order.Style;

		Row.Quantity = ASpaceMMOPlayerController::GroupDigits(Order.QuantityRemaining);

		Row.Price = FString::Printf(
			TEXT("%s cr"), *FSpaceMMOBackendProtocol::FormatCredits(Order.PriceMinorUnits));

		Row.Station = Order.StationName;

		// Marked rather than hidden or filtered out. An order somewhere else is the one a player has
		// forgotten, which is the whole reason this list is not scoped to where they are standing.
		Row.bElsewhere = HereStationId != 0 && Order.StationId != HereStationId;

		Rows.Add(Row);
	}

	return Rows;
}

TArray<EBackendItemStyle> USpaceMMOStationOverlay::SellableStyles(
	const TArray<FBackendInventoryItem>& Inventory, const int32 ItemDefId, const int32 StationId)
{
	TArray<EBackendItemStyle> Styles;

	for (int32 Each = static_cast<int32>(EBackendItemStyle::Common); Each <= static_cast<int32>(EBackendItemStyle::Grimhold);
		 ++Each)
	{
		const EBackendItemStyle Style = static_cast<EBackendItemStyle>(Each);

		if (SellableQuantity(Inventory, ItemDefId, StationId, Style) > 0)
		{
			Styles.Add(Style);
		}
	}

	return Styles;
}

int32 USpaceMMOStationOverlay::SellableQuantity(
	const TArray<FBackendInventoryItem>& Inventory,
	const int32 ItemDefId,
	const int32 StationId,
	const EBackendItemStyle Style)
{
	int32 Held = 0;

	for (const FBackendInventoryItem& Stack : Inventory)
	{
		if (Stack.ItemDefId != ItemDefId || Stack.Style != Style)
		{
			continue;
		}

		// Pockets travel with the character, so they count wherever they are docked. A hold or another
		// station's hangar does not: the server would not reach into either.
		const bool bInThisHangar = Stack.Kind == EBackendInventoryKind::StationHangar && Stack.StationId == StationId;
		const bool bInPockets = Stack.Kind == EBackendInventoryKind::CharacterCarried;

		if (bInThisHangar || bInPockets)
		{
			Held += Stack.Quantity;
		}
	}

	return Held;
}

TOptional<EBackendItemStyle> USpaceMMOStationOverlay::OpeningSellStyle(
	const TArray<FBackendInventoryItem>& Inventory,
	const int32 ItemDefId,
	const int32 StationId,
	const TOptional<EBackendItemStyle> Dragged)
{
	if (Dragged.IsSet())
	{
		return Dragged;
	}

	TOptional<EBackendItemStyle> Most;
	int32 MostHeld = 0;

	// In style order, and only a larger stack takes over, so ties go to the earlier style as the
	// server's ItemStyles.MostHeld does.
	for (const EBackendItemStyle Style : SellableStyles(Inventory, ItemDefId, StationId))
	{
		const int32 Held = SellableQuantity(Inventory, ItemDefId, StationId, Style);

		if (Held > MostHeld)
		{
			Most = Style;
			MostHeld = Held;
		}
	}

	return Most;
}

FString USpaceMMOStationOverlay::BuildMyOrdersFooter(const TArray<FBackendMyOrder>& Orders)
{
	if (Orders.Num() == 0)
	{
		return TEXT("Nothing resting");
	}

	int64 Locked = 0;
	int32 Reserved = 0;

	for (const FBackendMyOrder& Order : Orders)
	{
		Locked += Order.EscrowedMinorUnits;
		Reserved += Order.ReservedQuantity;
	}

	FString Line = FString::Printf(
		TEXT("%d resting"), Orders.Num());

	// Only the halves that are actually holding something. A player with no buy orders does not
	// need telling that nothing is escrowed, and a line of zeroes buries the figure that matters.
	if (Locked > 0)
	{
		Line += FString::Printf(
			TEXT(" · %s cr locked"), *FSpaceMMOBackendProtocol::FormatCredits(Locked));
	}

	if (Reserved > 0)
	{
		Line += FString::Printf(
			TEXT(" · %s units reserved"), *ASpaceMMOPlayerController::GroupDigits(Reserved));
	}

	return Line;
}

void USpaceMMOStationOverlay::CancelRestingOrder(const int64 OrderId)
{
	ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	USpaceMMOBackendClient* Client = MarketClient();

	if (Controller == nullptr || Client == nullptr || OrderId <= 0)
	{
		return;
	}

	// No confirmation. Nothing is destroyed -- the escrow returns to the balance and the goods to
	// the hangar -- so the worst a misclick costs is queue position, and a prompt on every
	// withdrawal would be noise on the common case.
	Client->CancelOrder(Controller->GetCharacterId(), OrderId);
}

TArray<FSpaceMMOMarketRowText> USpaceMMOStationOverlay::BuildMarketRows(
	const TArray<FBackendMarketListing>& Listings)
{
	TArray<FSpaceMMOMarketRowText> Rows;

	Rows.Reserve(Listings.Num());

	for (const FBackendMarketListing& Listing : Listings)
	{
		FSpaceMMOMarketRowText Row;
		Row.ItemDefId = Listing.ItemDefId;
		Row.Name = Listing.Name;
		Row.Sell = PriceOrDash(Listing.bHasAsk, Listing.BestAskMinorUnits);
		Row.Buy = PriceOrDash(Listing.bHasBid, Listing.BestBidMinorUnits);

		// Blank rather than "0" where nothing is for sale: a zero in a quantity column reads as a
		// stock level somebody is maintaining, rather than as an absence.
		Row.Quantity = Listing.QuantityForSale > 0
			? ASpaceMMOPlayerController::GroupDigits(Listing.QuantityForSale)
			: FString();

		// Whether anybody trades this here at all. Most of the catalogue will not be, and those rows
		// are there to be found and ordered against rather than read.
		Row.bTraded = Listing.bHasAsk || Listing.bHasBid;

		Rows.Add(Row);
	}

	return Rows;
}

void USpaceMMOStationOverlay::SelectMarketItem(const int32 ItemDefId)
{
	SelectedItemDefId = ItemDefId;

	if (MarketListingRows != nullptr)
	{
		for (UWidget* Child : MarketListingRows->GetAllChildren())
		{
			if (USpaceMMOMarketRow* Row = Cast<USpaceMMOMarketRow>(Child))
			{
				Row->bSelected = Row->GetRow().ItemDefId == ItemDefId;
			}
		}
	}

	// The book is fetched per item, so choosing a row is what makes one appear. Asked for rather
	// than filtered locally: depth changes whenever anyone trades, and a stale book is a price a
	// player would act on.
	const ASpaceMMOPlayerController* Controller =
		Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	if (USpaceMMOBackendClient* Client = MarketClient())
	{
		Client->FetchBook(Controller != nullptr ? Controller->DockedStationId() : 0, ItemDefId);
	}
}

void USpaceMMOStationOverlay::SetMarketSearch(const FString& Search)
{
	if (MarketSearch == Search)
	{
		return;
	}

	MarketSearch = Search;

	RefreshMarketListings();
}

USpaceMMOBackendClient* USpaceMMOStationOverlay::MarketClient() const
{
	const UGameInstance* GameInstance = GetGameInstance();

	return GameInstance != nullptr
		? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
		: nullptr;
}

void USpaceMMOStationOverlay::RefreshMarketListings()
{
	const ASpaceMMOPlayerController* Controller =
		Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	if (USpaceMMOBackendClient* Client = MarketClient(); Client != nullptr && Controller != nullptr)
	{
		Client->FetchMarketListings(Controller->DockedStationId(), MarketSearch);
	}
}

FString USpaceMMOStationOverlay::RefuseSellDrop(
	const FSpaceMMOInventoryLine& Line, const bool bInCatalogue)
{
	if (Line.bIsHeading)
	{
		return TEXT("Drag a stack, not a whole container");
	}

	// An instance is one object with its own condition -- a hull, a mining laser -- and the book
	// moves quantities rather than objects. Listing one would be offering something no order could
	// fill. This is the same line the catalogue is drawn on.
	if (Line.InstanceId != 0 || Line.ItemDefId == 0 || Line.Quantity <= 0)
	{
		return TEXT("The market only trades stackable goods");
	}

	// The rule the API enforces rather than a guess at it, and the same one that dims the row.


	// The rule the API enforces rather than a guess at it, and the same one that dims the row.
	if (!Line.bReachable)
	{
		return TEXT("Those goods are at another station");
	}

	if (!bInCatalogue)
	{
		return TEXT("Nothing here trades that");
	}

	return FString();
}

bool USpaceMMOStationOverlay::NativeOnDrop(
	const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const USpaceMMOInventoryDrag* Drag = Cast<USpaceMMOInventoryDrag>(Operation);

	// Only onto the market. The other tabs have their own meaning for a drop or none at all, and
	// swallowing it here would lose the stack somewhere the player was not looking.
	if (Drag == nullptr || !bMarketTab)
	{
		return false;
	}

	ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	const USpaceMMOBackendClient* Client = MarketClient();

	if (Controller == nullptr || Client == nullptr)
	{
		return false;
	}

	const bool bInCatalogue = Client->GetMarketListings().ContainsByPredicate(
		[&Drag](const FBackendMarketListing& L) { return L.ItemDefId == Drag->Line.ItemDefId; });

	if (const FString Refusal = RefuseSellDrop(Drag->Line, bInCatalogue); !Refusal.IsEmpty())
	{
		// Said rather than swallowed. A refused drop and a missed one look identical.
		Controller->ShowTransientMessage(Refusal, ESpaceMMOMessageTone::Warning);

		return true;
	}

	// The same two steps a player would take by hand: pick the item, then open the sell prompt --
	// which is where the price is decided, because a drop says what and how many but never at what.
	// The dragged stack's style comes with it: dragging Martian plate sells Martian plate (task 187).
	SelectMarketItem(Drag->Line.ItemDefId);

	OpenOrderPrompt(true, Drag->Line.Quantity, Drag->Line.Style);

	return true;
}

void USpaceMMOStationOverlay::BeginOrder(const bool bSell)
{
	// Nothing dragged, so the prompt starts on everything they could back.
	OpenOrderPrompt(bSell, 0);
}

void USpaceMMOStationOverlay::OpenOrderPrompt(
	const bool bSell, const int32 StartingQuantity, const TOptional<EBackendItemStyle> Style)
{
	const USpaceMMOBackendClient* Client = MarketClient();

	if (Client == nullptr || SelectedItemDefId == 0)
	{
		return;
	}

	const FBackendMarketListing* Listing = Client->GetMarketListings().FindByPredicate(
		[this](const FBackendMarketListing& L) { return L.ItemDefId == SelectedItemDefId; });

	if (Listing == nullptr)
	{
		return;
	}

	// What they could actually back a sell order with: goods in this station's hangar and goods in
	// their pockets, because the server moves the pocketed ones across before it fills. Counting
	// only the hangar greyed Sell out for somebody standing in the station holding the ore, which
	// reads as a broken button rather than as a rule.
	int32 Held = 0;

	const ASpaceMMOPlayerController* Controller =
		Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	const int32 Station = Controller != nullptr ? Controller->DockedStationId() : 0;

	// A sell takes one style of the goods, so what it can back is that style's (task 187). A buy takes
	// any style and backs itself with credits, so it counts everything, as it always did.
	const TArray<EBackendItemStyle> Styles = SellableStyles(Client->GetInventory(), SelectedItemDefId, Station);

	PendingOrderStyle = bSell
		? OpeningSellStyle(Client->GetInventory(), SelectedItemDefId, Station, Style)
		: TOptional<EBackendItemStyle>();

	if (PendingOrderStyle.IsSet())
	{
		Held = SellableQuantity(Client->GetInventory(), SelectedItemDefId, Station, PendingOrderStyle.GetValue());
	}
	else
	{
		for (const EBackendItemStyle Each : Styles)
		{
			Held += SellableQuantity(Client->GetInventory(), SelectedItemDefId, Station, Each);
		}
	}

	ShowPromptStyle(bSell, Styles.Num());

	PendingOrderItemDefId = SelectedItemDefId;

	// Selling matches what others are asking; buying matches what others are bidding. Each side is
	// suggested the price it would actually have to beat.
	const bool bHasMarket = bSell ? Listing->bHasAsk : Listing->bHasBid;

	const int64 MarketPrice = bSell ? Listing->BestAskMinorUnits : Listing->BestBidMinorUnits;

	// What the prompt opens on: the stack that was dragged, clamped to what could actually back the
	// order, or everything when it was opened from a button. Dragging 120 out of a hangar while
	// carrying 40 more offers 120 and lets it be raised -- the drag said which stack, not a limit.
	const int32 Starting = StartingQuantity > 0 ? FMath::Min(StartingQuantity, Held) : Held;

	// Sell side only. A standing order buys raw material; it does not sell any, so there is no
	// guaranteed price to pay when placing a buy order.
	OnOrderRequested(
		Listing->Name,
		bSell,
		Held > 0,
		Held,
		Starting,
		MarketPrice,
		bHasMarket,
		Listing->GuaranteedPriceMinorUnits,
		bSell && Listing->bHasGuaranteed);
}

void USpaceMMOStationOverlay::CancelOrder()
{
	PendingOrderItemDefId = 0;
	PendingOrderStyle.Reset();

	ShowPromptStyle(false, 0);
}

void USpaceMMOStationOverlay::StepPromptStyle(const int32 Direction)
{
	const USpaceMMOBackendClient* Client = MarketClient();

	const ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	// A sell prompt only: a buy has no style to step through.
	if (Client == nullptr || Controller == nullptr || PendingOrderItemDefId == 0 || !PendingOrderStyle.IsSet())
	{
		return;
	}

	const TOptional<EBackendItemStyle> Next = FSpaceMMOStationWork::StepStyle(
		SellableStyles(Client->GetInventory(), PendingOrderItemDefId, Controller->DockedStationId()),
		PendingOrderStyle,
		Direction);

	// Asked again rather than adjusted: the amount the prompt offers is that style's, and the prompt's
	// graph is the Blueprint's, so the one way to tell it is the way it was told the first time.
	OpenOrderPrompt(true, 0, Next);
}

void USpaceMMOStationOverlay::ShowPromptStyle(const bool bSell, const int32 StylesHeld)
{
	const bool bShown = bSell && PendingOrderStyle.IsSet()
		&& (SpaceMMO::ItemStyleTag::IsShown(PendingOrderStyle.GetValue()) || StylesHeld > 1);

	if (PromptStyleBox != nullptr)
	{
		PromptStyleBox->SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	SpaceMMO::ItemStyleTag::Apply(PromptStyleTag, PendingOrderStyle.Get(EBackendItemStyle::Common));

	// Common held beside a world's style still needs saying, or the line would be two arrows and no tag.
	if (PromptStyleTag != nullptr && bShown && !SpaceMMO::ItemStyleTag::IsShown(PendingOrderStyle.GetValue()))
	{
		PromptStyleTag->SetText(FText::FromString(TEXT("common")));
		SpaceMMO::PanelLook::Apply(PromptStyleTag, SpaceMMO::Style::ETextRole::Note);
		PromptStyleTag->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	for (UButton* Arrow : {PromptStylePrevious.Get(), PromptStyleNext.Get()})
	{
		if (Arrow != nullptr)
		{
			Arrow->SetVisibility(bShown && StylesHeld > 1 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		}
	}
}

FString USpaceMMOStationOverlay::CreditsText(const int64 MinorUnits)
{
	return FSpaceMMOBackendProtocol::FormatCredits(MinorUnits);
}

void USpaceMMOStationOverlay::ConfirmOrderInCredits(
	const bool bSell, const FString& Price, const int32 Quantity)
{
	// Nothing pending, so there is nothing to price. ConfirmOrder already ignores this case and
	// says nothing; complaining about the price first turned a stray call into a message about a
	// market, which is how flying along pressing a key produced "'0' is not a price".
	if (PendingOrderItemDefId == 0)
	{
		return;
	}

	int64 MinorUnits = 0;

	if (!FSpaceMMOBackendProtocol::ParseCredits(Price, MinorUnits) || MinorUnits <= 0)
	{
		// Said rather than swallowed. A price box that quietly does nothing is indistinguishable
		// from a dead button, and the pending order is deliberately left standing so the player can
		// correct the number rather than starting again.
		if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
		{
			Controller->ShowTransientMessage(
				FString::Printf(TEXT("'%s' is not a price"), *Price),
				ESpaceMMOMessageTone::Warning);
		}

		return;
	}

	ConfirmOrder(bSell, MinorUnits, Quantity);
}

void USpaceMMOStationOverlay::ConfirmOrder(
	const bool bSell, const int64 PriceMinorUnits, const int32 Quantity)
{
	const int32 ItemDefId = PendingOrderItemDefId;
	const TOptional<EBackendItemStyle> Style = PendingOrderStyle;

	// Cleared first, so a prompt that somehow answers twice cannot place two orders.
	CancelOrder();

	ASpaceMMOPlayerController* Controller =
		Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	USpaceMMOBackendClient* Client = MarketClient();

	if (Controller == nullptr || Client == nullptr || ItemDefId == 0 || Quantity <= 0)
	{
		return;
	}

	// Floored at a minor unit rather than sent as typed. Asks are floored server-side anyway
	// (economy-design §: "the lowest a price can go is 0.01 cr"), and an order at zero would be
	// refused after the player had already been told it was placed.
	const int64 Price = FMath::Max(PriceMinorUnits, 1LL);

	// The style the prompt showed, so the order sells what its tag said (task 187).
	Client->PlaceOrderInStyle(
		Controller->GetCharacterId(),
		Controller->DockedStationId(),
		ItemDefId,
		bSell ? EBackendOrderSide::Sell : EBackendOrderSide::Buy,
		Price,
		Quantity,
		bSell ? Style : TOptional<EBackendItemStyle>());

	Controller->ShowTransientMessage(
		FString::Printf(
			TEXT("%s %d at %s cr"),
			bSell ? TEXT("Selling") : TEXT("Buying"),
			Quantity,
			*FSpaceMMOBackendProtocol::FormatCredits(Price)),
		ESpaceMMOMessageTone::Positive);
}

void USpaceMMOStationOverlay::SetTab(const ESpaceMMOStationTab Tab)
{
	ActiveTab = Tab;

	bMarketTab = Tab == ESpaceMMOStationTab::Market;
	bIndustryTab = Tab == ESpaceMMOStationTab::Industry;
	bQuestsTab = Tab == ESpaceMMOStationTab::Quests;
	bMyOrdersTab = Tab == ESpaceMMOStationTab::MyOrders;
	bShipsTab = Tab == ESpaceMMOStationTab::Ships;

	// Asked for again every time the tab is opened, not once ever. A bool that latched was exactly
	// the bug the catalogue had at a different station: the list is only wrong while somebody is
	// looking at a stale copy of it, and opening the tab is when they start.
	if (bMyOrdersTab)
	{
		bRequestedMyOrders = false;
	}

	if (bIndustryTab)
	{
		RepairsAskedStationId = 0;
	}
	else if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->CancelRepairConfirm();
	}
}

void USpaceMMOStationOverlay::NativeConstruct()
{
	Super::NativeConstruct();

	// AddUnique, not a bool guard: a widget can be constructed again, and a guard cannot tell "already
	// bound" from "bound to a button that is gone" -- the G key's lesson (CLAUDE.md).
	if (RunsLess != nullptr)
	{
		RunsLess->OnClicked.AddUniqueDynamic(this, &USpaceMMOStationOverlay::FewerRuns);
	}

	if (RunsMore != nullptr)
	{
		RunsMore->OnClicked.AddUniqueDynamic(this, &USpaceMMOStationOverlay::MoreRuns);
	}

	if (StartButton != nullptr)
	{
		StartButton->OnClicked.AddUniqueDynamic(this, &USpaceMMOStationOverlay::StartSelected);
	}

	if (PromptStylePrevious != nullptr)
	{
		PromptStylePrevious->OnClicked.AddUniqueDynamic(this, &USpaceMMOStationOverlay::PreviousPromptStyle);
	}

	if (PromptStyleNext != nullptr)
	{
		PromptStyleNext->OnClicked.AddUniqueDynamic(this, &USpaceMMOStationOverlay::NextPromptStyle);
	}

	// Hidden until a sell prompt has a style to show.
	ShowPromptStyle(false, 0);
}

void USpaceMMOStationOverlay::PreviousPromptStyle()
{
	StepPromptStyle(-1);
}

void USpaceMMOStationOverlay::NextPromptStyle()
{
	StepPromptStyle(1);
}

void USpaceMMOStationOverlay::FillStationWork(const ASpaceMMOPlayerController& Controller)
{
	TArray<FSpaceMMORecipeRowText> Recipes;
	TArray<FSpaceMMOJobRowText> Jobs;
	TArray<FSpaceMMORepairRowText> Repairs;
	bool bRepairsAnswered = false;
	TArray<FSpaceMMOQuestRowText> Quests;
	FSpaceMMOStartBarText Bar;

	Controller.GetStationWork(Recipes, Jobs, Repairs, bRepairsAnswered, Quests, Bar);

	auto Heading = [this](UPanelWidget* Container, const FString& Text, const bool bNote)
	{
		if (USpaceMMOTextRow* Row = CreateWidget<USpaceMMOTextRow>(GetOwningPlayer(), RowClass))
		{
			if (bNote)
			{
				Row->SetNote(Text);
			}
			else
			{
				Row->SetHeading(Text);
			}

			Container->AddChild(Row);
		}
	};

	// Rebuilt only when the wording changed. A job counts down every second, so most frames still
	// have nothing new to say, and tearing a list down on each one would show as a stutter.
	if (IndustryRows != nullptr)
	{
		FString Signature;

		for (const FSpaceMMORecipeRowText& Row : Recipes)
		{
			Signature += Row.Title + Row.Time + Row.Skill + Row.Tool + (Row.bSelected ? TEXT("*") : TEXT(""));

			for (const FSpaceMMORecipeInputText& Input : Row.Inputs)
			{
				// The style and whether it can be picked are part of what the line says (task 187): a pick
				// that leaves the counts unchanged must still redraw the tag.
				Signature += FString::Printf(TEXT("%s%d/%d%s%d%s"), *Input.Name, Input.Held, Input.Needed,
					Input.bMain ? TEXT("m") : TEXT(""), static_cast<int32>(Input.Style), Input.bCanPick ? TEXT("p") : TEXT(""));
			}

			Signature += TEXT("|");
		}

		Signature += TEXT("#");

		for (const FSpaceMMOJobRowText& Row : Jobs)
		{
			Signature += FString::Printf(TEXT("%lld%s%s%d%d|"), Row.JobId, *Row.Remaining, Row.bReady ? TEXT("R") : TEXT(""),
				FMath::RoundToInt(Row.Progress * 100.0f), static_cast<int32>(Row.Style));
		}

		Signature += bRepairsAnswered ? TEXT("#answered") : TEXT("#");

		for (const FSpaceMMORepairRowText& Row : Repairs)
		{
			Signature += FString::Printf(TEXT("%lld%s%d%s%s%s%s%s"), Row.ItemInstanceId, *Row.Name, static_cast<int32>(Row.Style),
				*Row.Place, *Row.Condition, Row.bSelected ? TEXT("*") : TEXT(""), *Row.Detail, *Row.Credits);

			for (const FSpaceMMORecipeInputText& Material : Row.Materials)
			{
				Signature += FString::Printf(TEXT("%s%d/%d"), *Material.Name, Material.Held, Material.Needed);
			}

			Signature += TEXT("|");
		}

		if (Signature != IndustrySignature)
		{
			IndustrySignature = Signature;

			IndustryRows->ClearChildren();

			Heading(IndustryRows, TEXT("Recipes"), false);

			if (Recipes.Num() == 0)
			{
				Heading(IndustryRows, TEXT("no recipes loaded"), true);
			}

			for (const FSpaceMMORecipeRowText& Row : Recipes)
			{
				if (USpaceMMORecipeRow* Widget = CreateWidget<USpaceMMORecipeRow>(GetOwningPlayer(), RecipeRowClass))
				{
					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					IndustryRows->AddChild(Widget);
				}
			}

			Heading(IndustryRows, TEXT("Jobs"), false);

			if (Jobs.Num() == 0)
			{
				Heading(IndustryRows, TEXT("none running"), true);
			}

			for (const FSpaceMMOJobRowText& Row : Jobs)
			{
				if (USpaceMMOJobRow* Widget = CreateWidget<USpaceMMOJobRow>(GetOwningPlayer(), JobRowClass))
				{
					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					IndustryRows->AddChild(Widget);
				}
			}

			Heading(IndustryRows, TEXT("Repairs"), false);

			// Told apart, because the two want opposite conclusions (BuildBookRows says so of a market).
			if (!bRepairsAnswered)
			{
				Heading(IndustryRows, TEXT("checking"), true);
			}
			else if (Repairs.Num() == 0)
			{
				Heading(IndustryRows, TEXT("nothing damaged"), true);
			}

			for (const FSpaceMMORepairRowText& Row : Repairs)
			{
				if (USpaceMMORepairRow* Widget = CreateWidget<USpaceMMORepairRow>(GetOwningPlayer(), RepairRowClass))
				{
					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					IndustryRows->AddChild(Widget);
				}
			}
		}

#if !UE_BUILD_SHIPPING
		// Every tick rather than on a rebuild: the end is only known once the new rows have been laid out.
		if (bLookScrollIndustry)
		{
			if (UScrollBox* List = Cast<UScrollBox>(IndustryRows->GetParent()))
			{
				List->ScrollToEnd();
			}
		}
#endif
	}

	if (QuestRows != nullptr)
	{
		FString Signature;

		for (const FSpaceMMOQuestRowText& Row : Quests)
		{
			Signature += FString::Printf(TEXT("%s%d%s%s%s|"), *Row.QuestKey, static_cast<int32>(Row.Kind), *Row.Progress,
				*Row.Description, *Row.Reward);
		}

		if (Signature != QuestSignature)
		{
			QuestSignature = Signature;

			QuestRows->ClearChildren();

			// Held and offered under their own headings: without them a quest already yours and one you
			// could take read the same, which is how a quest at 0/10 once looked broken (7 September).
			const bool bAnyHeld = Quests.ContainsByPredicate(
				[](const FSpaceMMOQuestRowText& Row) { return Row.Kind != ESpaceMMOQuestRowKind::Offered; });

			Heading(QuestRows, TEXT("Active"), false);

			if (!bAnyHeld)
			{
				Heading(QuestRows, TEXT("none active"), true);
			}

			bool bOffersHeaded = false;

			for (const FSpaceMMOQuestRowText& Row : Quests)
			{
				if (Row.Kind == ESpaceMMOQuestRowKind::Offered && !bOffersHeaded)
				{
					Heading(QuestRows, TEXT("Available"), false);

					bOffersHeaded = true;
				}

				if (USpaceMMOQuestRow* Widget = CreateWidget<USpaceMMOQuestRow>(GetOwningPlayer(), QuestRowClass))
				{
					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					QuestRows->AddChild(Widget);
				}
			}
		}
	}

	// The bar is cheap to set every frame, and shows on the Industry tab only.
	if (StartBar != nullptr)
	{
		StartBar->SetVisibility(bIndustryTab && (Bar.bHasRecipe || Bar.bRepair)
			? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (RunsBox != nullptr)
	{
		RunsBox->SetVisibility(Bar.bRepair ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}

	if (StartButton != nullptr)
	{
		StartButton->SetIsEnabled(Bar.bCanPress);

		if (bStartButtonPlain != Bar.bDestroys)
		{
			bStartButtonPlain = Bar.bDestroys;

			StartButton->SetStyle(SpaceMMO::Style::ButtonStyle(!Bar.bDestroys));
		}
	}

	if (StartNote != nullptr)
	{
		StartNote->SetText(FText::FromString(Bar.Note));
		SpaceMMO::PanelLook::Apply(StartNote, SpaceMMO::Style::ETextRole::Note,
			Bar.bShort ? TOptional<FLinearColor>(SpaceMMO::Style::ErrorRed()) : TOptional<FLinearColor>());
	}

	if (RunsText != nullptr)
	{
		RunsText->SetText(FText::AsNumber(Bar.Runs));
	}

	if (StartText != nullptr)
	{
		StartText->SetText(FText::FromString(Bar.Label));
	}

	if (RunsLess != nullptr)
	{
		RunsLess->SetIsEnabled(Bar.Runs > 1);
	}

	if (RunsMore != nullptr)
	{
		RunsMore->SetIsEnabled(Bar.Runs < Bar.MostRuns);
	}
}

void USpaceMMOStationOverlay::FewerRuns()
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->StepRuns(-1);
	}
}

void USpaceMMOStationOverlay::MoreRuns()
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->StepRuns(1);
	}
}

void USpaceMMOStationOverlay::StartSelected()
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->PressStartBar();
	}
}

void USpaceMMOStationOverlay::SelectRepair(const int64 ItemInstanceId)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->SelectRepair(ItemInstanceId);
	}
}

void USpaceMMOStationOverlay::SelectRecipe(const int32 Index)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->SelectRecipe(Index);
	}
}

void USpaceMMOStationOverlay::StepMainInputStyle(const int32 Direction)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->StepMainInputStyle(Direction);
	}
}

void USpaceMMOStationOverlay::ClaimJob(const int64 JobId)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->ClaimJob(JobId);
	}
}

void USpaceMMOStationOverlay::HandInQuest(const FString& QuestKey, const FString& QuestName)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->HandInQuest(QuestKey, QuestName);
	}
}

void USpaceMMOStationOverlay::AcceptQuest(const FString& QuestKey)
{
	if (ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->AcceptQuest(QuestKey);
	}
}

void USpaceMMOStationOverlay::StyleTabs()
{
	if (StyledTab.IsSet() && StyledTab.GetValue() == ActiveTab)
	{
		return;
	}

	StyledTab = ActiveTab;

	struct FTab
	{
		ESpaceMMOStationTab Tab;
		UBorder* Frame;
		UTextBlock* Text;
	};

	const FTab Tabs[] = {
		{ESpaceMMOStationTab::Market, MarketTabFrame.Get(), MarketTabText.Get()},
		{ESpaceMMOStationTab::Industry, IndustryTabFrame.Get(), IndustryTabText.Get()},
		{ESpaceMMOStationTab::Quests, QuestsTabFrame.Get(), QuestsTabText.Get()},
		{ESpaceMMOStationTab::MyOrders, MyOrdersTabFrame.Get(), MyOrdersTabText.Get()},
		{ESpaceMMOStationTab::Ships, ShipsTabFrame.Get(), ShipsTabText.Get()},
	};

	for (const FTab& Each : Tabs)
	{
		const bool bShowing = Each.Tab == ActiveTab;

		if (Each.Frame != nullptr)
		{
			Each.Frame->SetBrush(SpaceMMO::Style::TabBrush(bShowing));
		}

		SpaceMMO::PanelLook::Apply(Each.Text, SpaceMMO::Style::ETextRole::Button,
			bShowing ? SpaceMMO::Style::TextPrimary() : SpaceMMO::Style::TextSecondary());
	}
}

void USpaceMMOStationOverlay::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	StyleTabs();

	// Never call SetVisibility on this widget from here — see the note on
	// USpaceMMOFlightReadout::NativeTick. UpdateHudContext owns the Tab toggle.
	const ASpaceMMOPlayerController* Controller =
		Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	if (Controller == nullptr)
	{
		return;
	}

	if (RowClass == nullptr || RecipeRowClass == nullptr || JobRowClass == nullptr || RepairRowClass == nullptr
		|| QuestRowClass == nullptr || (IndustryRows == nullptr && QuestRows == nullptr))
	{
		// Warned once rather than per tick: it is a wiring mistake, not an event. Without this a
		// station overlay that opens completely empty is indistinguishable from a station with
		// nothing for sale, no recipes and no quests.
		if (!bWarnedAboutWiring)
		{
			bWarnedAboutWiring = true;

			UE_LOG(LogSpaceMMOBackend, Warning,
				TEXT("HUD: the station overlay shows nothing — %s. Set them in the Widget "
					"Blueprint; IndustryRows and QuestRows are bound by name, and RowClass, "
					"RecipeRowClass, JobRowClass, RepairRowClass and QuestRowClass are Class Defaults "
					"(SpaceMMOStylePanels sets them)."),
				RowClass == nullptr || RecipeRowClass == nullptr || JobRowClass == nullptr || RepairRowClass == nullptr
					|| QuestRowClass == nullptr
					? TEXT("a row class is not set")
					: TEXT("neither IndustryRows nor QuestRows is bound"));
		}

		return;
	}

	if (StationNameText != nullptr)
	{
		StationNameText->SetText(FText::FromString(Controller->DockedStationName()));
	}

	// All three are filled rather than only the visible one. They are cheap while unchanged, and a
	// tab that rebuilt on being switched to would flicker on every switch — which is the moment a
	// player is looking straight at it.

	// The book under the catalogue. Rows rather than lines, because each one carries a button.
	if (BookRows != nullptr && BookRowClass != nullptr)
	{
		if (const USpaceMMOBackendClient* Client = MarketClient())
		{
			// Only when the book in hand is the selected item's. A fetch is in flight for a frame or
			// two after a click, and rendering the previous item's orders under a new name offers a
			// button that would trade the wrong thing.
			const bool bMine =
				SelectedItemDefId != 0 && Client->GetBookItemDefId() == SelectedItemDefId;

			// Nothing at all until an item is picked; "loading..." once one is, until its book lands.
			const TArray<FSpaceMMOBookRowText> Rows = SelectedItemDefId != 0
				? BuildBookRows(Client->GetBook(), bMine)
				: TArray<FSpaceMMOBookRowText>();

			FString Signature;

			for (const FSpaceMMOBookRowText& Row : Rows)
			{
				Signature += Row.Heading + Row.Quantity + Row.Price + Row.ActionLabel
					+ (Row.bCanTake ? TEXT("+") : TEXT("-")) + TEXT("|");
			}

			if (Signature != BookSignature)
			{
				BookSignature = Signature;

				BookRows->ClearChildren();

				for (const FSpaceMMOBookRowText& Row : Rows)
				{
					USpaceMMOBookRow* Widget =
						CreateWidget<USpaceMMOBookRow>(GetOwningPlayer(), BookRowClass);

					if (Widget == nullptr)
					{
						continue;
					}

					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					BookRows->AddChild(Widget);
				}
			}
		}
	}

	// The fleet. Built from what the character already owns rather than from a request of its own:
	// the inventory is fetched whenever anything moves, and every field a ship row needs -- name,
	// condition, which station it sits at, and now its category -- is already in that answer.
	if (ShipRows != nullptr && ShipRowClass != nullptr)
	{
		if (USpaceMMOBackendClient* Client = MarketClient())
		{
			const ASpaceMMOPlayerController* Owner =
				Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

			const int32 Here = Owner != nullptr ? Owner->DockedStationId() : 0;

			const TArray<FSpaceMMOShipRowText> Rows = BuildShipRows(
				Client->GetItemInstances(),
				Here,
				StationHandlesShips(KindOfStation(*Client, Here)),
				ActiveHullOf(*Client),

				// Read off the pawn the player is in rather than asked of the backend. Whether
				// somebody is sitting in a ship is a fact about this machine, and the copy the
				// server keeps is one round trip behind every time they climb in or out.
				Cast<ASpaceMMOShipPawn>(Owner != nullptr ? Owner->GetPawn() : nullptr) != nullptr);

			FString Signature;

			for (const FSpaceMMOShipRowText& Row : Rows)
			{
				Signature += Row.Name + Row.Where + Row.Condition + Row.Refusal
					+ (Row.bCanSummon ? TEXT("1") : TEXT("0")) + TEXT("|");
			}

			if (Signature != ShipsSignature)
			{
				ShipsSignature = Signature;

				ShipRows->ClearChildren();

				for (const FSpaceMMOShipRowText& Row : Rows)
				{
					USpaceMMOShipRow* Widget =
						CreateWidget<USpaceMMOShipRow>(GetOwningPlayer(), ShipRowClass);

					if (Widget == nullptr)
					{
						continue;
					}

					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					ShipRows->AddChild(Widget);
				}

				if (ShipsFooterText != nullptr)
				{
					ShipsFooterText->SetText(FText::FromString(BuildShipsFooter(
						Client->GetItemInstances(),
						StationHandlesShips(KindOfStation(*Client, Here)))));
				}
			}
		}
	}

	// The resting-order list. Asked for when the tab is first opened rather than on a timer: it
	// changes when the player places or withdraws something, and both of those already refetch.
	if (MyOrderRows != nullptr && MyOrderRowClass != nullptr)
	{
		if (USpaceMMOBackendClient* Client = MarketClient())
		{
			const ASpaceMMOPlayerController* Owner =
				Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

			if (ActiveTab == ESpaceMMOStationTab::MyOrders && !bRequestedMyOrders && Owner != nullptr)
			{
				bRequestedMyOrders = true;

				Client->FetchMyOrders(Owner->GetCharacterId());
			}

			const TArray<FSpaceMMOMyOrderRowText> Rows = BuildMyOrderRows(
				Client->GetMyOrders(), Owner != nullptr ? Owner->DockedStationId() : 0);

			FString Signature;

			for (const FSpaceMMOMyOrderRowText& Row : Rows)
			{
				Signature += Row.Side + Row.Item + Row.Quantity + Row.Price + Row.Station
					+ FString::FromInt(static_cast<int32>(Row.Style)) + TEXT("|");
			}

			if (Signature != MyOrdersSignature)
			{
				MyOrdersSignature = Signature;

				MyOrderRows->ClearChildren();

				for (const FSpaceMMOMyOrderRowText& Row : Rows)
				{
					USpaceMMOMyOrderRow* Widget =
						CreateWidget<USpaceMMOMyOrderRow>(GetOwningPlayer(), MyOrderRowClass);

					if (Widget == nullptr)
					{
						continue;
					}

					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);

					MyOrderRows->AddChild(Widget);
				}

				if (MyOrdersFooterText != nullptr)
				{
					MyOrdersFooterText->SetText(
						FText::FromString(BuildMyOrdersFooter(Client->GetMyOrders())));
				}
			}
		}
	}

	// The catalogue above the book. Asked for once when the overlay first has a station to ask
	// about, and again whenever the search changes -- not every tick, because a request per frame
	// would hammer the API for a list that changes when somebody trades.
	if (MarketListingRows != nullptr && MarketRowClass != nullptr)
	{
		if (USpaceMMOBackendClient* Client = MarketClient())
		{
			const ASpaceMMOPlayerController* Docked =
				Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

			const int32 Station = Docked != nullptr ? Docked->DockedStationId() : 0;

			// Forgotten on undocking, so returning to the same station asks again rather than
			// showing whatever the book looked like before the player went away and traded.
			if (Station != ListedStationId)
			{
				ListedStationId = Station;

				if (Station != 0)
				{
					RefreshMarketListings();
				}
			}

			const TArray<FSpaceMMOMarketRowText> Listings =
				BuildMarketRows(Client->GetMarketListings());

			FString Signature;

			for (const FSpaceMMOMarketRowText& Row : Listings)
			{
				Signature += Row.Name + Row.Sell + Row.Buy + Row.Quantity + TEXT("|");
			}

			if (Signature != ListingSignature)
			{
				ListingSignature = Signature;

				MarketListingRows->ClearChildren();

				for (const FSpaceMMOMarketRowText& Row : Listings)
				{
					USpaceMMOMarketRow* Widget =
						CreateWidget<USpaceMMOMarketRow>(GetOwningPlayer(), MarketRowClass);

					if (Widget == nullptr)
					{
						continue;
					}

					Widget->SetOwningOverlay(this);
					Widget->SetRow(Row);
					Widget->bSelected = Row.ItemDefId == SelectedItemDefId;

					MarketListingRows->AddChild(Widget);
				}
			}
		}
	}
	// Asked on opening the tab, and on arriving somewhere with it open. After that the poll keeps it fresh.
	const int32 RepairStation = bIndustryTab ? Controller->DockedStationId() : 0;

	if (RepairStation != RepairsAskedStationId)
	{
		RepairsAskedStationId = RepairStation;

		USpaceMMOBackendClient* Client = MarketClient();

		if (RepairStation != 0 && Client != nullptr && Controller->GetCharacterId() != 0)
		{
			Client->FetchRepairs(Controller->GetCharacterId(), RepairStation);
		}
	}

	FillStationWork(*Controller);
}

TArray<FSpaceMMOShipRowText> USpaceMMOStationOverlay::BuildShipRows(
	const TArray<FBackendItemInstance>& Owned,
	const int32 DockedStationId,
	const bool bStationHandlesShips,
	const int64 ActiveHullId,
	const bool bAboard)
{
	TArray<FSpaceMMOShipRowText> Rows;

	for (const FBackendItemInstance& Instance : Owned)
	{
		// By category, not by key. `hull_shuttle` and `shuttle_hull_section` are one prefix match
		// away from listing a component as a ship, and both are already shipped.
		if (Instance.Category != EBackendItemCategory::Hull)
		{
			continue;
		}

		FSpaceMMOShipRowText Row;

		Row.HullId = Instance.Id;
		Row.Name = Instance.Name;
		Row.Condition = FString::Printf(TEXT("%d%%"), Instance.Condition);
		Row.bIsActive = ActiveHullId != 0 && Instance.Id == ActiveHullId;

		// <strong>Whether it is inside a building is a separate question from which building.</strong>
		// A hull summoned to this station and a hull docked at it are the same row -- both sit in
		// this station's hangar -- and until docking removed pawns they were the same world too.
		// Reading the station alone is what made the Ships tab refuse to summon a ship that had been
		// put away, saying it was "already here": it was, invisibly, and the button was the only way
		// to get it back (task 155).
		const bool bHangaredHere = DockedStationId != 0 && Instance.StationId == DockedStationId;

		if (Row.bIsActive && bAboard)
		{
			Row.Where = TEXT("You are flying it");
		}
		else if (Instance.bDeployed)
		{
			// Standing in the world. Beside this station if its hangar is the one holding it,
			// somewhere else entirely if not -- which is a ship left on a hillside, and the case
			// summoning exists to recover.
			Row.Where = bHangaredHere ? TEXT("Outside") : TEXT("Parked away");
		}
		else if (bHangaredHere)
		{
			Row.Where = TEXT("In the hangar");
		}
		else
		{
			Row.Where = TEXT("At another station");
		}

		// The reasons, in the order a player can act on them. Standing somewhere ships are not
		// handled is worth saying before "it is already yours to fly", because one of them sends
		// somebody walking and the other is not a problem.
		if (Row.bIsActive && bAboard)
		{
			Row.Refusal = TEXT("Already yours");
		}
		else if (Instance.bDeployed && bHangaredHere)
		{
			// Already standing outside, so the button would do nothing anybody could see.
			Row.Refusal = TEXT("Already out");
		}
		else if (bHangaredHere)
		{
			// <strong>Always summonable, whatever kind of station this is.</strong> Fetching back
			// what you parked here is not the same act as having one brought, and a gate that
			// refused would leave somebody on foot at a trading hub with their only ship locked in
			// the building in front of them. The server enforces the same distinction.
			Row.bCanSummon = true;
		}
		else if (Instance.bDeployed)
		{
			// <strong>Parked away, and therefore always recoverable (task 161).</strong>
			//
			// It is standing in the world rather than inside a building, so nothing about this
			// station's kind is being asked to handle it. Refusing stranded people: Terra has no
			// spaceport, so a shuttle left anywhere on Terra could only be walked back to.
			//
			// The server applies the same exemption. A button that offers what the server refuses
			// is worse than one that is greyed out.
			Row.bCanSummon = true;
		}
		else if (!bStationHandlesShips)
		{
			Row.Refusal = TEXT("Not a shipyard");
		}
		else
		{
			Row.bCanSummon = true;
		}

		Rows.Add(Row);
	}

	return Rows;
}

FString USpaceMMOStationOverlay::BuildShipsFooter(
	const TArray<FBackendItemInstance>& Owned, const bool bStationHandlesShips)
{
	int32 Hulls = 0;

	for (const FBackendItemInstance& Instance : Owned)
	{
		if (Instance.Category == EBackendItemCategory::Hull)
		{
			++Hulls;
		}
	}

	// An empty list is the ordinary state for most of the opening, so it says what to do next rather
	// than reporting that there is nothing. "No ships" alone is a dead end wearing a label.
	if (Hulls == 0)
	{
		return TEXT("No ships yet. Craft a hull to fly one.");
	}

	return bStationHandlesShips
		? FString::Printf(TEXT("%d ship(s)."), Hulls)
		: FString::Printf(TEXT("%d ship(s). Ships are summoned at a spaceport."), Hulls);
}

void USpaceMMOShipRow::SetRow(const FSpaceMMOShipRowText& InRow)
{
	Row = InRow;

	bCanSummon = Row.bCanSummon;
	bIsActive = Row.bIsActive;

	auto Set = [](UTextBlock* Block, const FString& Value)
	{
		if (Block != nullptr)
		{
			Block->SetText(FText::FromString(Value));
		}
	};

	Set(NameText, Row.Name);
	Set(WhereText, Row.Where);
	Set(ConditionText, Row.Condition);
	Set(RefusalText, Row.Refusal);

	RequestRestyle();
}

SpaceMMO::Style::ERowLook USpaceMMOShipRow::Look() const
{
	// The hull this character is flying is the selected one: the same outline, the same meaning.
	return bIsActive ? SpaceMMO::Style::ERowLook::Selected : Super::Look();
}

void USpaceMMOShipRow::StyleTexts(const SpaceMMO::Style::ERowLook InLook)
{
	using namespace SpaceMMO;

	PanelLook::Apply(NameText, Style::ETextRole::Body);
	PanelLook::Apply(WhereText, Style::ETextRole::Figure);
	PanelLook::ApplyFigure(ConditionText, Style::ETextRole::Figure, 100.0f);
	PanelLook::Apply(RefusalText, Style::ETextRole::Note);
}

void USpaceMMOShipRow::Summon()
{
	// Checked here as well as on the server, and neither is redundant. The server's refusal is the
	// one that decides; this one stops a button that is already saying "Not a shipyard" from firing
	// a request whose only possible answer is the sentence already on screen.
	if (!bCanSummon)
	{
		return;
	}

	if (USpaceMMOStationOverlay* Overlay = OwningOverlay.Get())
	{
		Overlay->SummonShip(Row.HullId, Row.Name);
	}
}

void USpaceMMOStationOverlay::SummonShip(
	const int64 HullItemInstanceId, const FString& ShipName)
{
	ASpaceMMOPlayerController* Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	USpaceMMOBackendClient* Client = MarketClient();

	if (Controller == nullptr || Client == nullptr || HullItemInstanceId <= 0)
	{
		return;
	}

	// No confirmation. Summoning costs nothing and moves a ship the player already owns, so the
	// worst a misclick does is bring a hull to a station it was going to be brought to eventually.
	Client->SummonShip(Controller->GetCharacterId(), HullItemInstanceId, ShipName);
}

bool USpaceMMOStationOverlay::StationHandlesShips(const FString& StationKind)
{
	// The same two kinds the server allows, by the names the world endpoint sends. A spaceport is
	// documented as "ship docking, refitting, and industry facilities" and the capital as
	// "everything".
	return StationKind == TEXT("Spaceport") || StationKind == TEXT("Capital");
}
