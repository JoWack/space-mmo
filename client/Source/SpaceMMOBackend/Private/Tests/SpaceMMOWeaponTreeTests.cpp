#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SpaceMMOAbilityBar.h"
#include "SpaceMMOAbilityIcons.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCombatTestWorld.h"
#include "SpaceMMOWeaponTreePlan.h"
#include "SpaceMMOWeaponTreeScreen.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * The weapon tree screen and the ability bar (task 231 step 4), from the answers the API's own suite writes: level 30 with
 * eight points, Pinpoint and its first upgrade taken, Pinpoint on R. How any of it looks is the playtest's to show.
 */
namespace SpaceMMOWeaponTreeTests
{
	bool Load(FAutomationTestBase& Test, const TCHAR* Name, FString& Out)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Source/SpaceMMOBackend/Private/Tests/Cases"), Name);

		return Test.TestTrue(*FString::Printf(TEXT("%s is there: services/SpaceMMO.Api.Tests writes it"), Name),
			FFileHelper::LoadFileToString(Out, *Path));
	}

	bool LoadBuild(FAutomationTestBase& Test, FBackendWeaponBuild& Out)
	{
		FString Text;

		return Load(Test, TEXT("WeaponBuildAnswer.json"), Text)
			&& Test.TestTrue(TEXT("The build reads"), FSpaceMMOBackendProtocol::ParseWeaponBuild(Text, Out));
	}

	/** The first nodes of a tree that a point may go on, planned until there are this many of it. */
	void PlanUpTo(FSpaceMMOWeaponTreePlan& Plan, const FString& Tree, const int32 Points)
	{
		for (const FBackendWeaponNode& Node : Plan.GetBuild().Nodes)
		{
			if (Node.TreeKey == Tree && Node.Kind != EBackendWeaponNodeKind::Capstone && Plan.PointsIn(Tree, false) < Points
				&& Plan.StateOf(Node.Key) == ESpaceMMOTreeNodeState::Open)
			{
				Plan.Toggle(Node.Key);
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponTreeAnswerTest,
	"SpaceMMO.WeaponTree.TheScreensWordsCrossTheWire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponTreeAnswerTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOWeaponTreeTests;

	FBackendWeaponBuild Build;

	if (!LoadBuild(*this, Build))
	{
		return false;
	}

	TestEqual(TEXT("The points there are to earn"), Build.PointCount, 20);
	TestEqual(TEXT("The level of the next"), Build.NextPointLevel, 32);
	TestEqual(TEXT("The points before a capstone"), Build.PointsBeforeCapstone, 10);

	for (const FBackendWeaponNode& Node : Build.Nodes)
	{
		TestFalse(*FString::Printf(TEXT("%s's tree says what it is for"), *Node.Key), Node.TreeTheme.IsEmpty());
		TestEqual(*FString::Printf(TEXT("%s has a cooldown if it is an active, and only then"), *Node.Key),
			Node.CooldownSeconds > 0, Node.Kind == EBackendWeaponNodeKind::Active);
		TestTrue(*FString::Printf(TEXT("%s has a picture"), *Node.Key),
			SpaceMMO::AbilityIcons::IsDrawn(SpaceMMO::AbilityIcons::ForNode(Node)));

		// The words are content and the ability is code: nothing else holds them together.
		if (Node.Key == TEXT("pinpoint"))
		{
			TestEqual(TEXT("Pinpoint's cooldown reads as it is"), static_cast<double>(Node.CooldownSeconds),
				FSpaceMMOPinpoint::CooldownSeconds, 1e-6);
			TestTrue(TEXT("So does its mark's length"),
				Node.Effect.Contains(FString::Printf(TEXT("for %.0f s"), FSpaceMMOPinpoint::MarkSeconds)));
		}
	}

	TestTrue(TEXT("The rifle has a picture"), SpaceMMO::AbilityIcons::IsDrawn(SpaceMMO::AbilityIcons::ForWeapon(TEXT("laser_rifle"))));
	TestFalse(TEXT("An ability nobody drew has none"), SpaceMMO::AbilityIcons::IsDrawn(SpaceMMO::AbilityIcons::ForAbility(TEXT("nonesuch"))));

	FString Text;
	TArray<FBackendSkill> Skills;

	if (!Load(*this, TEXT("SkillsAnswer.json"), Text)
		|| !TestTrue(TEXT("The skills read"), FSpaceMMOBackendProtocol::ParseSkills(Text, Skills)))
	{
		return false;
	}

	for (const FBackendSkill& Skill : Skills)
	{
		TestEqual(*FString::Printf(TEXT("%s has a tree if it is the rifle's"), *Skill.Key), Skill.bHasTree,
			Skill.Key == TEXT("laser_rifle"));
	}

	TestTrue(TEXT("The rifle's is among them"),
		Skills.ContainsByPredicate([](const FBackendSkill& Skill) { return Skill.Key == TEXT("laser_rifle"); }));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponTreePlanTest,
	"SpaceMMO.WeaponTree.APlanFollowsTheRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponTreePlanTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOWeaponTreeTests;
	using EState = ESpaceMMOTreeNodeState;

	FBackendWeaponBuild Build;

	if (!LoadBuild(*this, Build))
	{
		return false;
	}

	FSpaceMMOWeaponTreePlan Plan;
	Plan.SetBuild(Build);

	TestTrue(TEXT("What is taken is learned"), Plan.StateOf(TEXT("pinpoint")) == EState::Learned);
	TestTrue(TEXT("Its other upgrade is open"), Plan.StateOf(TEXT("pinpoint_shared_aim")) == EState::Open);
	TestTrue(TEXT("An upgrade of what is not is locked"), Plan.StateOf(TEXT("sweep_wide_arc")) == EState::Locked);
	TestTrue(TEXT("A capstone is locked"), Plan.StateOf(TEXT("killshot")) == EState::Locked);
	TestEqual(TEXT("Six points left"), Plan.PointsLeft(), 6);

	// Planning, and taking back.
	TestFalse(TEXT("A learned one is not taken back by a click"), Plan.Toggle(TEXT("pinpoint")));
	TestFalse(TEXT("Nor a locked one planned"), Plan.Toggle(TEXT("sweep_wide_arc")));
	TestTrue(TEXT("An open one is planned"), Plan.Toggle(TEXT("sweep")));
	TestTrue(TEXT("Which opens its upgrade"), Plan.Toggle(TEXT("sweep_wide_arc")));
	TestEqual(TEXT("Four left"), Plan.PointsLeft(), 4);
	TestEqual(TEXT("Sent in that order"), FString::Join(Plan.GetPending(), TEXT("|")), FString(TEXT("sweep|sweep_wide_arc")));
	TestEqual(TEXT("Two to apply"), Plan.ApplyLine(), FString(TEXT("Apply 2 points")));
	TestTrue(TEXT("Taking the ability back"), Plan.Toggle(TEXT("sweep")));
	TestEqual(TEXT("takes its upgrade with it"), Plan.GetPending().Num(), 0);
	TestEqual(TEXT("None to apply"), Plan.ApplyLine(), FString(TEXT("Apply")));

	// Out of points.
	PlanUpTo(Plan, TEXT("thermal"), 99);
	TestEqual(TEXT("No more can be planned than there are"), Plan.PointsLeft(), 0);
	TestEqual(TEXT("Six were"), Plan.GetPending().Num(), 6);
	TestFalse(TEXT("And then no other"), Plan.Toggle(TEXT("long_sight")));

	if (const FBackendWeaponNode* const Sight = Plan.Find(TEXT("long_sight")); TestNotNull(TEXT("Long sight"), Sight))
	{
		TestEqual(TEXT("It says why"), Plan.StateLine(*Sight), FString(TEXT("No points to spend")));
	}

	// The API's answer to that: what it took is learned, and no longer planned.
	const TArray<FString> Sent = Plan.GetPending();
	FBackendWeaponBuild After = Build;
	After.Taken.Append(Sent);
	Plan.SetBuild(After);
	TestEqual(TEXT("Applied, nothing is planned"), Plan.GetPending().Num(), 0);
	TestTrue(TEXT("and it is learned"), Plan.StateOf(Sent[0]) == EState::Learned);

	// A plan made with more points than there turn out to be.
	Plan.SetBuild(Build);
	PlanUpTo(Plan, TEXT("thermal"), 4);
	FBackendWeaponBuild Fewer = Build;
	Fewer.Points = 4;
	Plan.SetBuild(Fewer);
	TestEqual(TEXT("A plan is cut to the points there are"), Plan.GetPending().Num(), 2);

	// The capstone, which wants ten points of its own tree, not counting itself.
	FBackendWeaponBuild Rich = Build;
	Rich.Points = 20;
	Plan = FSpaceMMOWeaponTreePlan();
	Plan.SetBuild(Rich);
	PlanUpTo(Plan, TEXT("marksman"), 9);
	TestTrue(TEXT("At nine it is locked"), Plan.StateOf(TEXT("killshot")) == EState::Locked);
	TestEqual(TEXT("and says how far it is"), Plan.CapstoneLine(TEXT("marksman")),
		FString(TEXT("Needs 10 points in Marksman \u00B7 9 / 10")));
	PlanUpTo(Plan, TEXT("marksman"), 10);
	TestTrue(TEXT("At ten it may be had"), Plan.Toggle(TEXT("killshot")));
	TestEqual(TEXT("It says so"), Plan.CapstoneLine(TEXT("marksman")), FString(TEXT("Open")));
	TestEqual(TEXT("Its tree counts it"), Plan.PointsLine(TEXT("marksman")), FString(TEXT("11 points in this tree")));

	const FString LastPlanned = Plan.GetPending().Last(1);
	TestTrue(TEXT("Taking one of the ten back"), Plan.Toggle(LastPlanned));
	TestFalse(TEXT("takes the capstone with it"), Plan.GetPending().Contains(TEXT("killshot")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponTreeKeysTest,
	"SpaceMMO.WeaponTree.AbilitiesGoOnKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponTreeKeysTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOWeaponTreeTests;

	FBackendWeaponBuild Build;

	if (!LoadBuild(*this, Build))
	{
		return false;
	}

	Build.Taken.Add(TEXT("vent"));

	FSpaceMMOWeaponTreePlan Plan;
	Plan.SetBuild(Build);
	Plan.Toggle(TEXT("sweep"));

	const auto With = [&Plan](const TCHAR* Node, const int32 KeySlot)
	{
		const TOptional<TArray<FString>> Keys = Plan.EquippedWith(Node, KeySlot);

		return Keys.IsSet() ? FString::Join(Keys.GetValue(), TEXT("|")) : FString(TEXT("refused"));
	};

	TestEqual(TEXT("It is on R"), Plan.KeyOf(TEXT("pinpoint")), FString(TEXT("R")));
	TestEqual(TEXT("Moved to Q, it leaves R"), With(TEXT("pinpoint"), 0), FString(TEXT("pinpoint||")));
	TestEqual(TEXT("Put where it is, nothing is sent"), With(TEXT("pinpoint"), 1), FString(TEXT("refused")));
	TestEqual(TEXT("Another on R takes its place"), With(TEXT("vent"), 1), FString(TEXT("|vent|")));
	TestEqual(TEXT("A passive goes on none"), With(TEXT("long_sight"), 0), FString(TEXT("refused")));
	TestEqual(TEXT("Nor an upgrade, learned or not"), With(TEXT("pinpoint_exposed"), 0), FString(TEXT("refused")));
	TestEqual(TEXT("Nor one only planned"), With(TEXT("sweep"), 0), FString(TEXT("refused")));

	Build.Equipped = {TEXT("vent"), TEXT("pinpoint"), FString()};
	Plan.SetBuild(Build);
	TestEqual(TEXT("Put on each other's, they change places"), With(TEXT("vent"), 1), FString(TEXT("pinpoint|vent|")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponTreeWordsTest,
	"SpaceMMO.WeaponTree.ItSaysHowThingsStand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponTreeWordsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOWeaponTreeTests;

	FBackendWeaponBuild Build;

	if (!LoadBuild(*this, Build))
	{
		return false;
	}

	FSpaceMMOWeaponTreePlan Plan;
	Plan.SetBuild(Build);

	const auto Kind = [&Plan](const TCHAR* Key) { return Plan.KindLine(*Plan.Find(Key)); };
	const auto State = [&Plan](const TCHAR* Key) { return Plan.StateLine(*Plan.Find(Key)); };

	TestEqual(TEXT("An ability"), Kind(TEXT("pinpoint")), FString(TEXT("Active \u00B7 12 s cooldown")));
	TestEqual(TEXT("An upgrade"), Kind(TEXT("sweep_wide_arc")), FString(TEXT("Upgrade to Sweep")));
	TestEqual(TEXT("A passive"), Kind(TEXT("scorch")), FString(TEXT("Passive")));
	TestEqual(TEXT("A capstone"), Kind(TEXT("meltdown")), FString(TEXT("Capstone")));

	TestEqual(TEXT("On a key"), State(TEXT("pinpoint")), FString(TEXT("Learned \u00B7 equipped on R")));
	TestEqual(TEXT("Learned, and nothing to drag"), State(TEXT("pinpoint_exposed")), FString(TEXT("Learned")));
	TestEqual(TEXT("Open"), State(TEXT("sweep")), FString(TEXT("Click to learn: 1 point")));
	TestEqual(TEXT("Behind its ability"), State(TEXT("sweep_wide_arc")), FString(TEXT("Learn Sweep first")));
	TestEqual(TEXT("Behind its tree"), State(TEXT("meltdown")), FString(TEXT("Needs 10 points in this tree")));

	TestEqual(TEXT("The level"), Plan.LevelLine(0.649f), FString(TEXT("Level 30 \u00B7 64% to 31 \u00B7 next point at level 32")));
	TestEqual(TEXT("What is spent"), Plan.SpentLine(), FString(TEXT("2 spent \u00B7 8 of 20 earned")));
	TestEqual(TEXT("Under its key"), Plan.OnKeyLine(*Plan.Find(TEXT("pinpoint"))), FString(TEXT("Marksman \u00B7 12 s")));
	TestTrue(TEXT("A reset names its price before it is made"), Plan.ResetLine(true).Contains(TEXT("1,000")));
	TestEqual(TEXT("And not before it is pressed"), Plan.ResetLine(false), FString(TEXT("Reset all points")));

	FBackendFailure Failure;
	Failure.Message = TEXT("Something else.");
	TestEqual(TEXT("A refusal in the API's words"), USpaceMMOWeaponTreeScreen::RefusedLine(Failure), Failure.Message);
	Failure.Reason = TEXT("in_combat");
	TestTrue(TEXT("Or in better ones"), USpaceMMOWeaponTreeScreen::RefusedLine(Failure).StartsWith(TEXT("Not while fighting")));

	// Where the trees' nodes stand: none over another, and all within the tree.
	for (const FString& Tree : Plan.Trees())
	{
		const TArray<FSpaceMMOWeaponTreePlan::FPlace> Places = Plan.PlacesIn(Tree);
		int32 InTree = 0;

		for (const FBackendWeaponNode& Node : Build.Nodes)
		{
			InTree += Node.TreeKey == Tree ? 1 : 0;
		}

		TestEqual(*FString::Printf(TEXT("Every node of %s has a place"), *Tree), Places.Num(), InTree);

		for (int32 One = 0; One < Places.Num(); ++One)
		{
			const double Half = Places[One].Size * 0.5;
			TestTrue(*FString::Printf(TEXT("%s is inside its tree"), *Places[One].Node->Key),
				Places[One].Centre.X - Half >= 0.0 && Places[One].Centre.X + Half <= FSpaceMMOWeaponTreePlan::TreeWidth);

			for (int32 Other = One + 1; Other < Places.Num(); ++Other)
			{
				TestTrue(*FString::Printf(TEXT("%s is clear of %s"), *Places[One].Node->Key, *Places[Other].Node->Key),
					FVector2D::Distance(Places[One].Centre, Places[Other].Centre) > Half + Places[Other].Size * 0.5);
			}
		}
	}

	TestTrue(TEXT("A tip goes to the right of its node"), USpaceMMOWeaponTreeScreen::TipAt(FVector2D(300.0, 400.0), 82.0).X > 341.0);
	TestTrue(TEXT("And to the left where there is no room"),
		USpaceMMOWeaponTreeScreen::TipAt(FVector2D(1600.0, 400.0), 82.0).X + 360.0 < 1559.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponTreeScreenTest,
	"SpaceMMO.WeaponTree.TheScreenShowsTheBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponTreeScreenTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOWeaponTreeTests;

	SpaceMMOCombatTestWorld::FScopedWorld Scoped;
	FBackendWeaponBuild Build;

	USpaceMMOWeaponTreeScreen* const Screen =
		CreateWidget<USpaceMMOWeaponTreeScreen>(Scoped.World, USpaceMMOWeaponTreeScreen::StaticClass());

	if (!LoadBuild(*this, Build) || !TestNotNull(TEXT("The screen is made"), Screen))
	{
		return false;
	}

	// As the viewport makes it.
	const TSharedRef<SWidget> Kept = Screen->TakeWidget();

	const auto Said = [Screen]()
	{
		TArray<FString> Lines;

		Screen->WidgetTree->ForEachWidget([&Lines](UWidget* Widget)
		{
			if (const UTextBlock* const Text = Cast<UTextBlock>(Widget))
			{
				Lines.Add(Text->GetText().ToString());
			}
			else if (const USpaceMMOTreeNodeWidget* const Node = Cast<USpaceMMOTreeNodeWidget>(Widget))
			{
				Lines.Add(Node->Spoken());
			}
			else if (const USpaceMMOAbilityKeyWidget* const Key = Cast<USpaceMMOAbilityKeyWidget>(Widget))
			{
				Lines.Add(Key->Spoken());
			}
		});

		return Lines;
	};

	const auto Nodes = [&Said]() { return Said().FilterByPredicate([](const FString& Line) { return Line.StartsWith(TEXT("[node:")); }).Num(); };
	const auto Says = [this, &Said](const TCHAR* Line)
	{
		const TArray<FString> Lines = Said();
		TestTrue(*FString::Printf(TEXT("It says %s, among: %s"), Line, *FString::Join(Lines, TEXT(" / "))), Lines.Contains(Line));
	};

	AddExpectedMessagePlain(TEXT("Weapon tree: nobody is signed in here."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	Screen->Open(TEXT("pistol"));
	Screen->ShowBuild(Build);
	TestEqual(TEXT("An answer for another weapon is not shown"), Nodes(), 0);

	Screen->Open(TEXT("laser_rifle"));
	Screen->ShowBuild(Build);
	TestEqual(TEXT("Every node is there"), Nodes(), Build.Nodes.Num());
	Says(TEXT("[node: Pinpoint, learned, R]"));
	Says(TEXT("[node: Shared aim, open]"));
	Says(TEXT("[node: Killshot, locked]"));
	Says(TEXT("[key: R, pinpoint]"));
	Says(TEXT("[key: Q, nothing]"));
	Says(TEXT("MARKSMAN"));
	Says(TEXT("2 points in this tree"));
	Says(TEXT("0 points in this tree"));
	Says(TEXT("2 spent \u00B7 8 of 20 earned"));
	Says(TEXT("Marksman \u00B7 12 s"));
	Says(TEXT("Apply"));

	Screen->Clicked(TEXT("sweep"));
	Says(TEXT("[node: Sweep, pending]"));
	Says(TEXT("[node: Wide arc, open]"));
	Says(TEXT("Apply 1 point"));

	// The same trees again, and then another shape of them.
	Screen->ShowBuild(Build);
	TestEqual(TEXT("Shown again, there is one of each"), Nodes(), Build.Nodes.Num());
	Says(TEXT("[node: Sweep, pending]"));

	Build.Nodes.RemoveAll([](const FBackendWeaponNode& Node) { return Node.TreeKey == TEXT("thermal"); });
	Screen->ShowBuild(Build);
	TestEqual(TEXT("A tree taken from the content is taken from the screen"), Nodes(), Build.Nodes.Num());

	Screen->Closed();
	TestEqual(TEXT("Closed, it forgets what was not applied"), Screen->GetPlan().GetPending().Num(), 0);

	// Enter presses a focused button in Slate, and here it is Apply.
	int32 Buttons = 0;

	Screen->WidgetTree->ForEachWidget([this, &Buttons](UWidget* Widget)
	{
		// The calls above are what a click makes, and a user widget lets clicks through it unless told otherwise: the first
		// of these could be neither clicked nor dragged.
		if (Widget->IsA<USpaceMMOTreeNodeWidget>() || Widget->IsA<USpaceMMOAbilityKeyWidget>())
		{
			TestTrue(*FString::Printf(TEXT("The mouse reaches %s"), *Widget->GetName()),
				Widget->TakeWidget()->GetVisibility().IsHitTestVisible());
		}

		if (const UButton* const Button = Cast<UButton>(Widget))
		{
			++Buttons;
			TestFalse(TEXT("No button takes the keyboard"), Button->GetIsFocusable());
		}
	});

	TestTrue(TEXT("There are buttons"), Buttons >= 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOAbilityBarTest,
	"SpaceMMO.AbilityBar.SaysWhenAnAbilityIsReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOAbilityBarTest::RunTest(const FString& Parameters)
{
	using FBar = USpaceMMOAbilityBar;

	TestEqual(TEXT("Ready says nothing"), FBar::SecondsLine(0.0), FString());
	TestEqual(TEXT("Whole seconds, and never fewer than there are"), FBar::SecondsLine(11.2), FString(TEXT("12")));
	TestEqual(TEXT("Just used"), FBar::SecondsLine(12.0), FString(TEXT("12")));
	TestEqual(TEXT("The last second in tenths"), FBar::SecondsLine(0.94), FString(TEXT("1.0")));
	TestEqual(TEXT("To the end"), FBar::SecondsLine(0.01), FString(TEXT("0.1")));

	TestTrue(TEXT("Its cooldown over, it flashes"), FBar::JustReady(TEXT("vent"), 0.1, TEXT("vent"), 0.0));
	TestFalse(TEXT("Once"), FBar::JustReady(TEXT("vent"), 0.0, TEXT("vent"), 0.0));
	TestFalse(TEXT("Not while it cools"), FBar::JustReady(TEXT("vent"), 2.0, TEXT("vent"), 1.0));
	TestFalse(TEXT("Nor for another put on the key"), FBar::JustReady(TEXT("vent"), 2.0, TEXT("sweep"), 0.0));
	TestFalse(TEXT("Nor for one taken off it"), FBar::JustReady(TEXT("vent"), 2.0, FString(), 0.0));

	// The dark over a cooling slot, by its area.
	const FVector2D At(10.0, 20.0);
	constexpr double Size = 68.0;

	const auto Area = [&At](const double Left)
	{
		const TArray<FVector2D> Points = FBar::Sweep(At, Size, 0.0, Left);
		double Twice = 0.0;

		for (int32 Index = 1; Index + 1 < Points.Num(); ++Index)
		{
			Twice += FVector2D::CrossProduct(Points[Index] - Points[0], Points[Index + 1] - Points[0]);
		}

		return FMath::Abs(Twice) * 0.5 / (Size * Size);
	};

	TestEqual(TEXT("All of it when just used"), Area(1.0), 1.0, 0.01);
	TestEqual(TEXT("Half at half"), Area(0.5), 0.5, 0.01);
	TestEqual(TEXT("A quarter at a quarter"), Area(0.25), 0.25, 0.01);
	TestEqual(TEXT("None when ready"), FBar::Sweep(At, Size, 6.0, 0.0).Num(), 0);

	for (const FVector2D& Point : FBar::Sweep(At, Size, 6.0, 0.25))
	{
		TestTrue(TEXT("The last quarter is the one after twelve o'clock, and inside the slot"),
			Point.X >= At.X + Size * 0.5 - 0.01 && Point.X <= At.X + Size + 0.01
				&& Point.Y >= At.Y - 0.01 && Point.Y <= At.Y + Size * 0.5 + 0.01);
	}

	return true;
}

#endif
