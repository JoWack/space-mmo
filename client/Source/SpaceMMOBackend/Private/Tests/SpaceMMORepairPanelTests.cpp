#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDeviceRedirector.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOPlayerController.h"
#include "SpaceMMOStationWork.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * The REPAIRS section of the Industry tab (task 196).
 *
 * The first tests feed in what the server sends, captured from the real endpoints, and follow it through
 * to the words on the row and the button. A market panel once filtered on a value the server never sent,
 * past five green tests that had each built their input by hand.
 */
namespace SpaceMMORepairPanelTests
{
	/** GET /industry/repairs for a broken mining laser, as RepairEndpointTests wrote it out (task 196). */
	const TCHAR* const RealQuote = TEXT(
		R"([{"itemInstanceId":1,"itemDefId":2,"itemKey":"crude_mining_laser","name":"Crude Mining Laser","category":4,)"
		R"("style":0,"kind":0,"condition":0,"maxConditionHundredths":10000,"conditionAfter":82,"maxConditionAfterHundredths":)"
		R"(8200,"wornOut":false,"priced":true,"materials":[{"itemDefId":1,"itemKey":"scrap_alloy","name":"Scrap Alloy",)"
		R"("units":2,"held":5,"owedAfterTenThousandths":0}],"creditsMinorUnits":1500}])");

	/** POST /industry/repairs: its answer. */
	const TCHAR* const RealResult = TEXT(
		R"({"itemInstanceId":1,"destroyed":false,"condition":82,"maxConditionHundredths":8200,"charged":[{"itemDefId":1,)"
		R"("units":2}],"creditsMinorUnits":1500})");

	/** GET /industry/repairs for a laser its repair would destroy, captured 6 November. Note conditionAfter: 9, and no materials. */
	const TCHAR* const RealWornOutQuote = TEXT(
		R"([{"itemInstanceId":1,"itemDefId":2,"itemKey":"crude_mining_laser","name":"Crude Mining Laser","category":4,)"
		R"("style":0,"kind":0,"condition":0,"maxConditionHundredths":1100,"conditionAfter":9,"maxConditionAfterHundredths":902,)"
		R"("wornOut":true,"priced":true,"materials":[],"creditsMinorUnits":0}])");

	/** POST /industry/repairs on it. */
	const TCHAR* const RealDestroyed = TEXT(
		R"({"itemInstanceId":1,"destroyed":true,"condition":0,"maxConditionHundredths":902,"charged":[],"creditsMinorUnits":0})");

	/** Refusals as the API sends them, captured 6 November: sentences for a log, and the reason beside them. */
	const TCHAR* const RealNotDocked = TEXT(R"({"error":"Character 1 is not docked at station 1.","reason":"not_docked"})");
	const TCHAR* const RealNotDamaged =
		TEXT(R"({"error":"Crude Mining Laser is at 82, its maximum: nothing to repair.","reason":"not_damaged"})");
	const TCHAR* const RealShort =
		TEXT(R"({"error":"Inventory holds 1 of item 1 but 2 were requested.","reason":"insufficient_items"})");

	/** A damaged, priced item. */
	FBackendRepairQuote MakeQuote(
		const int64 Id, const TCHAR* Name, const int32 Condition, const int32 MaxHundredths, const int32 MaxAfterHundredths,
		const int64 Credits)
	{
		FBackendRepairQuote Quote;
		Quote.ItemInstanceId = Id;
		Quote.Name = Name;
		Quote.Condition = Condition;
		Quote.MaxConditionHundredths = MaxHundredths;
		Quote.ConditionAfter = MaxAfterHundredths / 100;
		Quote.MaxConditionAfterHundredths = MaxAfterHundredths;
		Quote.bPriced = true;
		Quote.CreditsMinorUnits = Credits;

		return Quote;
	}

	void AddMaterial(FBackendRepairQuote& Quote, const TCHAR* Name, const int32 Units, const int32 Held)
	{
		FBackendRepairMaterial Material;
		Material.Name = Name;
		Material.Units = Units;
		Material.Held = Held;

		Quote.Materials.Add(Material);
	}

	/** Lines the log took while this lives, for what only a log line says happened. */
	struct FLogWatch : public FOutputDevice
	{
		TArray<FString> Lines;

		FLogWatch() { GLog->AddOutputDevice(this); }

		virtual ~FLogWatch() override { GLog->RemoveOutputDevice(this); }

		virtual void Serialize(const TCHAR* Message, const ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			Lines.Add(Message);
		}

		bool Heard(const TCHAR* Words) const
		{
			GLog->Flush();

			return Lines.ContainsByPredicate([Words](const FString& Line) { return Line.Contains(Words); });
		}
	};

	/** A world with a controller in it. Play never begins: the controller's own BeginPlay builds the whole HUD. */
	struct FScopedController
	{
		UWorld* World = nullptr;
		ASpaceMMOPlayerController* Controller = nullptr;

		FScopedController()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMORepairTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			Controller = World->SpawnActor<ASpaceMMOPlayerController>();
		}

		~FScopedController()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};
}

/** The list as the API sends it, read into the fields the row and the bar are built from. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsParseTheRealListTest,
	"SpaceMMO.Repairs.ParseTheRealList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsParseTheRealListTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	TArray<FBackendRepairQuote> Quotes;

	TestTrue(TEXT("It parses"), FSpaceMMOBackendProtocol::ParseRepairQuotes(RealQuote, Quotes));

	if (!TestEqual(TEXT("One item"), Quotes.Num(), 1))
	{
		return false;
	}

	const FBackendRepairQuote& Quote = Quotes[0];

	TestEqual(TEXT("Its id, which the repair names"), Quote.ItemInstanceId, static_cast<int64>(1));
	TestEqual(TEXT("Its definition"), Quote.ItemDefId, 2);
	TestEqual(TEXT("Its key"), Quote.ItemKey, FString(TEXT("crude_mining_laser")));
	TestEqual(TEXT("Its name"), Quote.Name, FString(TEXT("Crude Mining Laser")));
	TestEqual(TEXT("A tool"), Quote.Category, EBackendItemCategory::Tool);
	TestEqual(TEXT("Common"), Quote.Style, EBackendItemStyle::Common);
	TestEqual(TEXT("In the pockets"), Quote.Kind, EBackendInventoryKind::CharacterCarried);
	TestEqual(TEXT("Broken"), Quote.Condition, 0);
	TestEqual(TEXT("A new maximum"), Quote.MaxConditionHundredths, 10000);
	TestEqual(TEXT("Comes back to 82"), Quote.ConditionAfter, 82);
	TestEqual(TEXT("At a maximum of 82"), Quote.MaxConditionAfterHundredths, 8200);
	TestFalse(TEXT("Not worn out"), Quote.bWornOut);
	TestTrue(TEXT("Priced"), Quote.bPriced);
	TestEqual(TEXT("For 15 credits"), Quote.CreditsMinorUnits, static_cast<int64>(1500));

	if (TestEqual(TEXT("One material"), Quote.Materials.Num(), 1))
	{
		const FBackendRepairMaterial& Material = Quote.Materials[0];

		TestEqual(TEXT("Its definition"), Material.ItemDefId, 1);
		TestEqual(TEXT("Its key"), Material.ItemKey, FString(TEXT("scrap_alloy")));
		TestEqual(TEXT("Its name"), Material.Name, FString(TEXT("Scrap Alloy")));
		TestEqual(TEXT("Two of them"), Material.Units, 2);
		TestEqual(TEXT("Five held"), Material.Held, 5);
		TestEqual(TEXT("Nothing left on the tab"), Material.OwedAfterTenThousandths, 0);
	}

	// A row with nothing to name could only ever be refused.
	TArray<FBackendRepairQuote> Nameless;

	FSpaceMMOBackendProtocol::ParseRepairQuotes(TEXT(R"([{"name":"Ghost"},{"itemInstanceId":0,"name":"Ghost"}])"), Nameless);

	TestEqual(TEXT("An item with no id is dropped"), Nameless.Num(), 0);

	return true;
}

/** The same JSON, all the way to what the player reads. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsRealListReachesTheScreenTest,
	"SpaceMMO.Repairs.RealListReachesTheScreen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsRealListReachesTheScreenTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	TArray<FBackendRepairQuote> Quotes;

	FSpaceMMOBackendProtocol::ParseRepairQuotes(RealQuote, Quotes);

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 1);

	if (!TestEqual(TEXT("One row"), Rows.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Named"), Rows[0].Name, FString(TEXT("Crude Mining Laser")));
	TestEqual(TEXT("Kind 0 is the pockets"), Rows[0].Place, FString(TEXT("pockets")));
	TestEqual(TEXT("Condition against the whole maximum"), Rows[0].Condition, FString(TEXT("0 / 100")));
	TestTrue(TEXT("Says BROKEN"), Rows[0].bBroken);
	TestEqual(TEXT("An empty bar"), Rows[0].Fraction, 0.0f);
	TestTrue(TEXT("Open"), Rows[0].bSelected);
	TestEqual(TEXT("What it costs"), Rows[0].Credits, FString(TEXT("15 cr")));
	TestEqual(TEXT("Nothing to explain"), Rows[0].Detail, FString());

	if (TestEqual(TEXT("One material"), Rows[0].Materials.Num(), 1))
	{
		TestEqual(TEXT("Named"), Rows[0].Materials[0].Name, FString(TEXT("Scrap Alloy")));
		TestEqual(TEXT("Held here"), Rows[0].Materials[0].Held, 5);
		TestEqual(TEXT("Needed"), Rows[0].Materials[0].Needed, 2);
		TestFalse(TEXT("Not short"), Rows[0].Materials[0].IsShort());
	}

	const FSpaceMMOStartBarText Bar = FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, false, false);

	TestTrue(TEXT("The bar is the repair's"), Bar.bRepair);
	TestEqual(TEXT("The button, without a runs count"), Bar.Label, FString(TEXT("Repair Crude Mining Laser 15 cr")));
	TestEqual(TEXT("The note, from what the API sent"), Bar.Note, FString(TEXT("max 100 → 82")));
	TestTrue(TEXT("Pressable"), Bar.bCanPress);
	TestFalse(TEXT("Not short"), Bar.bShort);
	TestFalse(TEXT("Destroys nothing"), Bar.bDestroys);

	return true;
}

/** What a repair said, as the server said it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsRealAnswerSaysWhatHappenedTest,
	"SpaceMMO.Repairs.RealAnswerSaysWhatHappened",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsRealAnswerSaysWhatHappenedTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairResult Result;

	TestTrue(TEXT("It parses"), FSpaceMMOBackendProtocol::ParseRepairResult(RealResult, Result));
	TestEqual(TEXT("Which item"), Result.ItemInstanceId, static_cast<int64>(1));
	TestFalse(TEXT("Not destroyed"), Result.bDestroyed);
	TestEqual(TEXT("Its condition"), Result.Condition, 82);
	TestEqual(TEXT("Its maximum"), Result.MaxConditionHundredths, 8200);
	TestEqual(TEXT("What it cost"), Result.CreditsMinorUnits, static_cast<int64>(1500));

	const FBackendRepairQuote Laser = MakeQuote(1, TEXT("Crude Mining Laser"), 0, 10000, 8200, 1500);

	TestEqual(TEXT("Told from the answer"), FSpaceMMOStationWork::RepairDoneLine(Laser, Result),
		FString(TEXT("Repaired Crude Mining Laser: 82 / 82")));

	// The server's numbers, not the quote's, which is what was hoped for rather than what happened.
	FBackendRepairResult Different = Result;
	Different.Condition = 70;
	Different.MaxConditionHundredths = 7199;

	TestEqual(TEXT("And the whole maximum"), FSpaceMMOStationWork::RepairDoneLine(Laser, Different),
		FString(TEXT("Repaired Crude Mining Laser: 70 / 71")));

	FBackendRepairResult Gone;

	FSpaceMMOBackendProtocol::ParseRepairResult(RealDestroyed, Gone);

	TestTrue(TEXT("Destroyed"), Gone.bDestroyed);
	TestEqual(TEXT("Says it has gone"), FSpaceMMOStationWork::RepairDoneLine(Laser, Gone),
		FString(TEXT("Crude Mining Laser wore out and is gone")));

	FBackendRepairResult Nothing;

	TestFalse(TEXT("An answer with no item is not an answer"), FSpaceMMOBackendProtocol::ParseRepairResult(TEXT("{}"), Nothing));

	TestEqual(TEXT("The request names all three"), FSpaceMMOBackendProtocol::MakeRepairBody(7, 3, 41),
		FString(TEXT(R"({"characterId":7,"stationId":3,"itemInstanceId":41})")));

	return true;
}

/** Worn, pockets, hangar: the numbers on the wire, through the parser. A wrong place would look entirely plausible. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsSayWhereTheItemIsTest,
	"SpaceMMO.Repairs.SayWhereTheItemIs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsSayWhereTheItemIsTest::RunTest(const FString& Parameters)
{
	TArray<FBackendRepairQuote> Quotes;

	FSpaceMMOBackendProtocol::ParseRepairQuotes(
		TEXT(R"([{"itemInstanceId":1,"kind":3},{"itemInstanceId":2,"kind":0},{"itemInstanceId":3,"kind":2}])"), Quotes);

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 0);

	if (TestEqual(TEXT("Three rows"), Rows.Num(), 3))
	{
		TestEqual(TEXT("Kind 3 is worn"), Rows[0].Place, FString(TEXT("worn")));
		TestEqual(TEXT("Kind 0 is the pockets"), Rows[1].Place, FString(TEXT("pockets")));
		TestEqual(TEXT("Kind 2 is the hangar"), Rows[2].Place, FString(TEXT("hangar")));
	}

	return true;
}

/** "40 / 98": the whole part of the maximum, which is a division and never a rounding. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsConditionReadsAgainstTheWholeMaximumTest,
	"SpaceMMO.Repairs.ConditionReadsAgainstTheWholeMaximum",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsConditionReadsAgainstTheWholeMaximumTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	const TArray<FBackendRepairQuote> Quotes{
		MakeQuote(1, TEXT("Laser Rifle"), 40, 9820, 8776, 900),
		MakeQuote(2, TEXT("Laser Rifle"), 40, 9899, 8855, 900),
		MakeQuote(3, TEXT("Laser Rifle"), 1, 10000, 8218, 1500),
		MakeQuote(4, TEXT("Laser Rifle"), 0, 0, 0, 0),
	};

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 0);

	TestEqual(TEXT("98.20 reads 98"), Rows[0].Condition, FString(TEXT("40 / 98")));
	TestEqual(TEXT("98.99 reads 98 too, not 99"), Rows[1].Condition, FString(TEXT("40 / 98")));

	// Against 98, as it reads, not against 100.
	TestEqual(TEXT("The bar is what the figures say"), Rows[0].Fraction, 40.0f / 98.0f);

	TestFalse(TEXT("One point left is not broken"), Rows[2].bBroken);
	TestTrue(TEXT("Nothing left is"), Rows[3].bBroken);
	TestEqual(TEXT("A maximum of nothing draws an empty bar rather than dividing by it"), Rows[3].Fraction, 0.0f);

	return true;
}

/** What a repair takes is on the open row only, for the reason a recipe's inputs are. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsOnlyTheOpenRowSaysWhatItTakesTest,
	"SpaceMMO.Repairs.OnlyTheOpenRowSaysWhatItTakes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsOnlyTheOpenRowSaysWhatItTakesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	TArray<FBackendRepairQuote> Quotes{
		MakeQuote(1, TEXT("Laser Rifle"), 0, 10000, 8200, 1500),
		MakeQuote(2, TEXT("Crude Mining Laser"), 0, 10000, 8200, 1500),
	};

	AddMaterial(Quotes[0], TEXT("Scrap Alloy"), 2, 5);
	AddMaterial(Quotes[1], TEXT("Scrap Alloy"), 2, 5);

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 2);

	TestFalse(TEXT("The first is shut"), Rows[0].bSelected);
	TestEqual(TEXT("And lists nothing"), Rows[0].Materials.Num(), 0);
	TestEqual(TEXT("And prices nothing"), Rows[0].Credits, FString());
	TestEqual(TEXT("And explains nothing"), Rows[0].Detail, FString());

	TestTrue(TEXT("The second is open"), Rows[1].bSelected);
	TestEqual(TEXT("And says what it takes"), Rows[1].Materials.Num(), 1);
	TestEqual(TEXT("And what it costs"), Rows[1].Credits, FString(TEXT("15 cr")));

	TestEqual(TEXT("None open when none is selected"),
		FSpaceMMOStationWork::BuildRepairRows(Quotes, 0).FilterByPredicate(
			[](const FSpaceMMORepairRowText& Row) { return Row.bSelected; }).Num(), 0);

	return true;
}

/**
 * A top-up costs no whole materials, which is what Joe's rifle at 90 / 100 will show first: its share stays
 * on the item's tab. Joe, 6 November: say so rather than list zeroes, and say free rather than 0 cr.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsTopUpSaysNoMaterialsTest,
	"SpaceMMO.Repairs.TopUpSaysNoMaterials",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsTopUpSaysNoMaterialsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairQuote TopUp = MakeQuote(1, TEXT("Laser Rifle"), 90, 10000, 9820, 200);

	AddMaterial(TopUp, TEXT("Ferrite Plate"), 0, 12);
	AddMaterial(TopUp, TEXT("Scrap Alloy"), 0, 5);

	const TArray<FBackendRepairQuote> Quotes{ TopUp };
	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 1);

	TestEqual(TEXT("Nothing listed"), Rows[0].Materials.Num(), 0);
	TestEqual(TEXT("Said instead"), Rows[0].Detail, FString(TEXT("no materials this time")));
	TestEqual(TEXT("Its price"), Rows[0].Credits, FString(TEXT("2 cr")));

	// One due, one on the tab: only the one that is charged.
	FBackendRepairQuote Mixed = MakeQuote(2, TEXT("Laser Rifle"), 0, 10000, 8200, 1500);

	AddMaterial(Mixed, TEXT("Ferrite Plate"), 1, 12);
	AddMaterial(Mixed, TEXT("Scrap Alloy"), 0, 5);

	const TArray<FBackendRepairQuote> Both{ Mixed };
	const TArray<FSpaceMMORepairRowText> Charged = FSpaceMMOStationWork::BuildRepairRows(Both, 2);

	if (TestEqual(TEXT("Only what is charged"), Charged[0].Materials.Num(), 1))
	{
		TestEqual(TEXT("Which is the plate"), Charged[0].Materials[0].Name, FString(TEXT("Ferrite Plate")));
	}

	TestEqual(TEXT("And no words in their place"), Charged[0].Detail, FString());

	// Three points or fewer: nothing at all.
	const TArray<FBackendRepairQuote> Free{ MakeQuote(3, TEXT("Laser Rifle"), 96, 9890, 9854, 0) };

	TestEqual(TEXT("The row says free"), FSpaceMMOStationWork::BuildRepairRows(Free, 3)[0].Credits, FString(TEXT("free")));
	TestEqual(TEXT("So does the button"), FSpaceMMOStationWork::BuildRepairBar(Free, 3, false, false).Label,
		FString(TEXT("Repair Laser Rifle free")));

	return true;
}

/** The mock's "15 cr", not the market's "15.00 cr". */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsCreditsAreWholeTest,
	"SpaceMMO.Repairs.CreditsAreWhole",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsCreditsAreWholeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Nothing is free"), FSpaceMMOStationWork::RepairCredits(0), FString(TEXT("free")));
	TestEqual(TEXT("Two credits"), FSpaceMMOStationWork::RepairCredits(200), FString(TEXT("2 cr")));
	TestEqual(TEXT("Grouped, as every price"), FSpaceMMOStationWork::RepairCredits(150000), FString(TEXT("1,500 cr")));

	// A rule change that stopped rounding must not read as a lower price.
	TestEqual(TEXT("A fraction is shown, not dropped"), FSpaceMMOStationWork::RepairCredits(1550), FString(TEXT("15.50 cr")));

	return true;
}

/** "max 100 → 82", and hundredths only where whole numbers would claim it did not move. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsNoteSaysWhatTheMaximumFallsToTest,
	"SpaceMMO.Repairs.NoteSaysWhatTheMaximumFallsTo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsNoteSaysWhatTheMaximumFallsToTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Whole numbers"), FSpaceMMOStationWork::MaximumFall(10000, 8200), FString(TEXT("max 100 → 82")));
	TestEqual(TEXT("The whole part, never rounded up"), FSpaceMMOStationWork::MaximumFall(9899, 9720), FString(TEXT("max 98 → 97")));
	TestEqual(TEXT("Hundredths when it stays at 98"), FSpaceMMOStationWork::MaximumFall(9890, 9854), FString(TEXT("max 98.90 → 98.54")));
	TestEqual(TEXT("And padded"), FSpaceMMOStationWork::MaximumFall(9805, 9801), FString(TEXT("max 98.05 → 98.01")));

	return true;
}

/**
 * Short is said in red and the button stays pressable, as Start does when short: the server decides. Named
 * for one or two, which is what the recipe bar does, and "materials" past that.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsShortIsSaidNotDecidedTest,
	"SpaceMMO.Repairs.ShortIsSaidNotDecided",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsShortIsSaidNotDecidedTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairQuote One = MakeQuote(1, TEXT("Laser Rifle"), 0, 10000, 8200, 1500);

	AddMaterial(One, TEXT("Ferrite Plate"), 1, 1);
	AddMaterial(One, TEXT("Scrap Alloy"), 2, 0);

	const TArray<FBackendRepairQuote> Short{ One };
	const FSpaceMMOStartBarText Bar = FSpaceMMOStationWork::BuildRepairBar(Short, 1, false, false);

	TestEqual(TEXT("The maximum, then what is short"), Bar.Note, FString(TEXT("max 100 → 82  ·  short of Scrap Alloy")));
	TestTrue(TEXT("Red"), Bar.bShort);
	TestTrue(TEXT("And still pressable"), Bar.bCanPress);
	TestEqual(TEXT("The button is unchanged"), Bar.Label, FString(TEXT("Repair Laser Rifle 15 cr")));

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Short, 1);

	TestFalse(TEXT("Enough plate is not red"), Rows[0].Materials[0].IsShort());
	TestTrue(TEXT("No scrap is"), Rows[0].Materials[1].IsShort());

	FBackendRepairQuote Two = One;
	Two.Materials[0].Held = 0;

	TestEqual(TEXT("Two are named"), FSpaceMMOStationWork::BuildRepairBar({ Two }, 1, false, false).Note,
		FString(TEXT("max 100 → 82  ·  short of Ferrite Plate and Scrap Alloy")));

	FBackendRepairQuote Three = Two;

	AddMaterial(Three, TEXT("Crude Lens"), 1, 0);

	TestEqual(TEXT("Three are not"), FSpaceMMOStationWork::BuildRepairBar({ Three }, 1, false, false).Note,
		FString(TEXT("max 100 → 82  ·  short of materials")));

	return true;
}

/**
 * The repair that destroys says so, and is not priced: Joe chose its words and its two presses on 6 November.
 * "Last repair" was offered and turned down, since the press destroys the item and gives nothing back.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsWornOutSaysDestroyTest,
	"SpaceMMO.Repairs.WornOutSaysDestroy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsWornOutSaysDestroyTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	TArray<FBackendRepairQuote> Quotes;

	FSpaceMMOBackendProtocol::ParseRepairQuotes(RealWornOutQuote, Quotes);

	if (!TestEqual(TEXT("One item, as the API sends it"), Quotes.Num(), 1))
	{
		return false;
	}

	TestTrue(TEXT("Worn out"), Quotes[0].bWornOut);

	const FSpaceMMOStartBarText First = FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, false, false);

	TestEqual(TEXT("The note warns"), First.Note, FString(TEXT("worn out: this destroys it")));
	TestTrue(TEXT("In red"), First.bShort);
	TestEqual(TEXT("The button says what it does, with no price"), First.Label, FString(TEXT("Destroy Crude Mining Laser")));
	TestTrue(TEXT("Plain, not ice"), First.bDestroys);
	TestTrue(TEXT("Pressable"), First.bCanPress);

	const FSpaceMMOStartBarText Second = FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, true, false);

	TestEqual(TEXT("After the first press it asks"), Second.Label, FString(TEXT("Click again to destroy")));
	TestEqual(TEXT("The note stays"), Second.Note, FString(TEXT("worn out: this destroys it")));
	TestTrue(TEXT("Still plain"), Second.bDestroys);

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 1);

	TestEqual(TEXT("Its condition, against the maximum it has now"), Rows[0].Condition, FString(TEXT("0 / 11")));
	TestEqual(TEXT("The open row says why"), Rows[0].Detail, FString(TEXT("worn out: it cannot be repaired again")));
	TestEqual(TEXT("And prices nothing, not even free"), Rows[0].Credits, FString());
	TestEqual(TEXT("And lists nothing"), Rows[0].Materials.Num(), 0);

	// An item that still works can be worn out too: its condition says nothing about it.
	FBackendRepairQuote Working = MakeQuote(2, TEXT("Laser Rifle"), 5, 1050, 960, 0);
	Working.bWornOut = true;

	TestEqual(TEXT("5 / 10 is warned of all the same"), FSpaceMMOStationWork::BuildRepairBar({ Working }, 2, false, false).Label,
		FString(TEXT("Destroy Laser Rifle")));

	return true;
}

/** Two presses for the one that destroys, one for the rest, and none while one is on its way. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsDestroyTakesTwoPressesTest,
	"SpaceMMO.Repairs.DestroyTakesTwoPresses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsDestroyTakesTwoPressesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairQuote Ordinary = MakeQuote(1, TEXT("Laser Rifle"), 40, 9820, 8776, 900);

	FBackendRepairQuote WornOut = Ordinary;
	WornOut.bWornOut = true;

	FBackendRepairQuote Unpriced = Ordinary;
	Unpriced.bPriced = false;

	TestEqual(TEXT("An ordinary repair goes at once"),
		FSpaceMMOStationWork::RepairPress(Ordinary, false, false), ESpaceMMORepairPress::Send);
	TestEqual(TEXT("The first press on one that destroys only asks"),
		FSpaceMMOStationWork::RepairPress(WornOut, false, false), ESpaceMMORepairPress::AskToConfirm);
	TestEqual(TEXT("The second sends it"),
		FSpaceMMOStationWork::RepairPress(WornOut, true, false), ESpaceMMORepairPress::Send);
	TestEqual(TEXT("Nothing prices this one"),
		FSpaceMMOStationWork::RepairPress(Unpriced, false, false), ESpaceMMORepairPress::Nothing);

	TestEqual(TEXT("Nothing while one is on its way"),
		FSpaceMMOStationWork::RepairPress(Ordinary, false, true), ESpaceMMORepairPress::Nothing);
	TestEqual(TEXT("Not even the second press"),
		FSpaceMMOStationWork::RepairPress(WornOut, true, true), ESpaceMMORepairPress::Nothing);

	const TArray<FBackendRepairQuote> Quotes{ Ordinary };

	TestFalse(TEXT("And the button says so"), FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, false, true).bCanPress);

	return true;
}

/** An item nothing makes: listed, explained, and greyed, which is the server's verdict rather than a copy of one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsUnpricedIsExplainedTest,
	"SpaceMMO.Repairs.UnpricedIsExplained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsUnpricedIsExplainedTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairQuote Quote = MakeQuote(1, TEXT("Relic Blade"), 40, 10000, 8920, 0);
	Quote.bPriced = false;

	const TArray<FBackendRepairQuote> Quotes{ Quote };

	const FSpaceMMOStartBarText Bar = FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, false, false);

	TestEqual(TEXT("The note"), Bar.Note, FString(TEXT("cannot be repaired")));
	TestEqual(TEXT("The button keeps its word, with no price"), Bar.Label, FString(TEXT("Repair Relic Blade")));
	TestFalse(TEXT("Greyed"), Bar.bCanPress);
	TestFalse(TEXT("Destroys nothing"), Bar.bDestroys);

	const TArray<FSpaceMMORepairRowText> Rows = FSpaceMMOStationWork::BuildRepairRows(Quotes, 1);

	TestEqual(TEXT("Still listed, with its condition"), Rows[0].Condition, FString(TEXT("40 / 100")));
	TestEqual(TEXT("The open row says why"), Rows[0].Detail, FString(TEXT("nothing makes this, so no repair can be priced")));
	TestEqual(TEXT("And prices nothing"), Rows[0].Credits, FString());

	// The server destroys before it looks for a recipe, so an item that is both is the first.
	FBackendRepairQuote Both = Quote;
	Both.bWornOut = true;

	const TArray<FBackendRepairQuote> Worn{ Both };

	TestEqual(TEXT("Worn out comes first"), FSpaceMMOStationWork::BuildRepairBar(Worn, 1, false, false).Label,
		FString(TEXT("Destroy Relic Blade")));
	TestEqual(TEXT("On the row too"), FSpaceMMOStationWork::BuildRepairRows(Worn, 1)[0].Detail,
		FString(TEXT("worn out: it cannot be repaired again")));
	TestEqual(TEXT("And in what a press does"),
		FSpaceMMOStationWork::RepairPress(Both, false, false), ESpaceMMORepairPress::AskToConfirm);

	return true;
}

/** Every reason the server gives, in the words Joe approved on 6 November, from the body it sends. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsRefusalsAreInThePlayersWordsTest,
	"SpaceMMO.Repairs.RefusalsAreInThePlayersWords",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsRefusalsAreInThePlayersWordsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRepairQuote Quote = MakeQuote(1, TEXT("Mining Laser"), 0, 10000, 8200, 1500);

	AddMaterial(Quote, TEXT("Scrap Alloy"), 2, 1);
	AddMaterial(Quote, TEXT("Ferrite Plate"), 1, 4);

	auto Refusal = [&Quote](const TCHAR* Reason)
	{
		const FString Body = FString::Printf(TEXT(R"({"error":"Written for a log, id 41.","reason":"%s"})"), Reason);

		return FSpaceMMOStationWork::RepairRefusalLine(Quote, FSpaceMMOBackendProtocol::ClassifyFailure(409, Body));
	};

	TestEqual(TEXT("not_docked"), Refusal(TEXT("not_docked")), FString(TEXT("Dock at a station to repair")));
	TestEqual(TEXT("not_here"), Refusal(TEXT("not_here")), FString(TEXT("Mining Laser is not here any more")));
	TestEqual(TEXT("not_damaged"), Refusal(TEXT("not_damaged")), FString(TEXT("Mining Laser needs no repair")));
	TestEqual(TEXT("no_recipe"), Refusal(TEXT("no_recipe")), FString(TEXT("Nothing makes Mining Laser, so it cannot be priced")));
	TestEqual(TEXT("insufficient_items names what is short, and only that"), Refusal(TEXT("insufficient_items")),
		FString(TEXT("Short of Scrap Alloy for this repair")));
	TestEqual(TEXT("insufficient_funds"), Refusal(TEXT("insufficient_funds")),
		FString(TEXT("Not enough credits: this repair costs 15 cr")));

	// A list gone stale: the row says enough is held, and the server knows otherwise.
	Quote.Materials[0].Held = 2;

	TestEqual(TEXT("With nothing to name"), Refusal(TEXT("insufficient_items")),
		FString(TEXT("Short of materials for this repair")));

	TestEqual(TEXT("A reason this client does not know falls back to the server's sentence"), Refusal(TEXT("new_rule")),
		FString(TEXT("Written for a log, id 41.")));

	TestEqual(TEXT("And with no sentence either, says something"),
		FSpaceMMOStationWork::RepairRefusalLine(Quote, FSpaceMMOBackendProtocol::ClassifyFailure(500, TEXT(""))),
		FString(TEXT("Request failed with status 500.")));

	// As the API sends them, through the classifier the client's every failure goes through.
	Quote.Materials[0].Held = 1;

	auto Real =[&Quote](const TCHAR* Body)
	{
		return FSpaceMMOStationWork::RepairRefusalLine(Quote, FSpaceMMOBackendProtocol::ClassifyFailure(409, Body));
	};

	TestEqual(TEXT("A real not_docked, with no ids in it"), Real(RealNotDocked), FString(TEXT("Dock at a station to repair")));
	TestEqual(TEXT("A real not_damaged"), Real(RealNotDamaged), FString(TEXT("Mining Laser needs no repair")));
	TestEqual(TEXT("A real insufficient_items"), Real(RealShort), FString(TEXT("Short of Scrap Alloy for this repair")));

	TestEqual(TEXT("The reason is read from the body"),
		FSpaceMMOBackendProtocol::ClassifyFailure(409, RealNotDocked).Reason, FString(TEXT("not_docked")));

	TestEqual(TEXT("A failure with no reason has none"),
		FSpaceMMOBackendProtocol::ClassifyFailure(409, TEXT(R"({"error":"No."})")).Reason, FString());

	return true;
}

/** One row open on the tab, and the bar about that one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsOpenRowShutsTheRecipeTest,
	"SpaceMMO.Repairs.OpenRowShutsTheRecipe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsOpenRowShutsTheRecipeTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	FBackendRecipeInput Input;
	Input.ItemKey = TEXT("ferrite_ore");
	Input.Name = TEXT("Ferrite Ore");
	Input.Quantity = 10;

	FBackendRecipe Recipe;
	Recipe.Key = TEXT("ferrite_plate");
	Recipe.OutputName = TEXT("Ferrite Plate");
	Recipe.OutputQuantity = 2;
	Recipe.RequiredToolName = TEXT("Crude Mining Laser");
	Recipe.Inputs.Add(Input);

	const TArray<FBackendRecipe> Recipes{ Recipe };

	TArray<FSpaceMMORecipeRowText> Rows = FSpaceMMOStationWork::BuildRecipeRows(Recipes, {}, 5, 0, 1);

	TestTrue(TEXT("The recipe starts open"), Rows[0].bSelected && Rows[0].Inputs.Num() == 1 && !Rows[0].Tool.IsEmpty());

	FSpaceMMOStationWork::CloseRecipeRows(Rows);

	TestFalse(TEXT("Shut"), Rows[0].bSelected);
	TestEqual(TEXT("With no inputs"), Rows[0].Inputs.Num(), 0);
	TestEqual(TEXT("And no tool"), Rows[0].Tool, FString());
	TestEqual(TEXT("But still a recipe"), Rows[0].Title, FString(TEXT("Ferrite Plate ×2")));

	// A repaired item leaves the list. The bar must not go on being about it.
	const TArray<FBackendRepairQuote> Quotes{ MakeQuote(1, TEXT("Laser Rifle"), 40, 9820, 8776, 900) };

	TestTrue(TEXT("A row in the list has the bar"), FSpaceMMOStationWork::BuildRepairBar(Quotes, 1, false, false).bRepair);
	TestFalse(TEXT("One that has left does not"), FSpaceMMOStationWork::BuildRepairBar(Quotes, 2, false, false).bRepair);
	TestFalse(TEXT("Nor does no row at all"), FSpaceMMOStationWork::BuildRepairBar(Quotes, 0, false, false).bRepair);

	return true;
}

/**
 * Clicking a recipe shuts an open repair, including the recipe that was selected all along, which
 * SelectRecipe otherwise treats as nothing to do. And any of it takes back a first press on Destroy.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsSelectionFollowsTheClicksTest,
	"SpaceMMO.Repairs.SelectionFollowsTheClicks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsSelectionFollowsTheClicksTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	const FScopedController Scope;

	ASpaceMMOPlayerController* const Controller = Scope.Controller;

	if (!TestNotNull(TEXT("A controller"), Controller))
	{
		return false;
	}

	TestEqual(TEXT("None open to start with"), Controller->GetSelectedRepair(), static_cast<int64>(0));

	Controller->SelectRepair(41);

	TestEqual(TEXT("Clicking a row opens it"), Controller->GetSelectedRepair(), static_cast<int64>(41));

	Controller->SelectRecipe(0);

	TestEqual(TEXT("Clicking a recipe shuts it"), Controller->GetSelectedRepair(), static_cast<int64>(0));

	// A button that has asked "click again" stops asking once the player looks at something else.
	Controller->SelectRepair(41);
	Controller->ArmDestroyConfirm(41);

	TestTrue(TEXT("The first press is held"), Controller->IsConfirmingDestroy());

	Controller->SelectRepair(41);

	TestTrue(TEXT("Clicking the same row keeps it"), Controller->IsConfirmingDestroy());

	Controller->SelectRepair(42);

	TestFalse(TEXT("Choosing another row cancels it"), Controller->IsConfirmingDestroy());

	Controller->ArmDestroyConfirm(42);
	Controller->SelectRecipe(0);

	TestFalse(TEXT("So does choosing a recipe"), Controller->IsConfirmingDestroy());

	return true;
}

/**
 * What follows a repair: the row shuts and the game server is asked to read the loadout, or a repaired rifle
 * stays silent until the next sign-in. Watched in the log, which is the only thing that call leaves behind
 * without a server to answer it; the playtest is what shows the rifle firing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORepairsAskForTheLoadoutAgainTest,
	"SpaceMMO.Repairs.AskForTheLoadoutAgain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMORepairsAskForTheLoadoutAgainTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMORepairPanelTests;

	const FScopedController Scope;

	ASpaceMMOPlayerController* const Controller = Scope.Controller;

	if (!TestNotNull(TEXT("A controller"), Controller))
	{
		return false;
	}

	FBackendRepairResult Result;
	Result.ItemInstanceId = 41;
	Result.Condition = 82;
	Result.MaxConditionHundredths = 8200;

	const FBackendRepairQuote Rifle = MakeQuote(41, TEXT("Laser Rifle"), 0, 10000, 8200, 1500);

	// Docked with nowhere to step out: the ship has no combat component, and the pawn after it reads for itself.
	APawn* const Ship = Scope.World->SpawnActor<APawn>();

	Controller->SetPawn(Ship);
	Controller->SelectRepair(41);

	{
		FLogWatch Log;

		Controller->HandleRepaired(Rifle, Result);

		TestTrue(TEXT("A pawn that does not fight says so"), Log.Heard(TEXT("will read the loadout")));
		TestFalse(TEXT("And has nobody to ask"), Log.Heard(TEXT("asked the game server")));
	}

	TestEqual(TEXT("The row shuts"), Controller->GetSelectedRepair(), static_cast<int64>(0));

	// On foot.
	APawn* const Pilot = Scope.World->SpawnActor<APawn>();

	USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Pilot, TEXT("Combat"));

	Combat->RegisterComponent();

	Controller->SetPawn(Pilot);

	// Another row opened while the repair was on its way stays open.
	Controller->SelectRepair(42);

	{
		FLogWatch Log;

		Controller->HandleRepaired(Rifle, Result);

		TestTrue(TEXT("The game server is asked"), Log.Heard(TEXT("asked the game server to read the loadout again")));
	}

	TestEqual(TEXT("Only the row repaired shuts"), Controller->GetSelectedRepair(), static_cast<int64>(42));

	// A destroyed rifle is a change of loadout too.
	FBackendRepairResult Gone;
	Gone.ItemInstanceId = 41;
	Gone.bDestroyed = true;

	{
		FLogWatch Log;

		Controller->HandleRepaired(Rifle, Gone);

		TestTrue(TEXT("So it asks then as well"), Log.Heard(TEXT("asked the game server to read the loadout again")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
