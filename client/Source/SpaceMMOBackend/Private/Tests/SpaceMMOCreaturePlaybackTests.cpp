#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOWalkModel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SpaceMMOCreaturePlaybackTests
{
	/** Every creature data/creatures authors, as written: the numbers the server will run them at. */
	TArray<TSharedPtr<FJsonObject>> AuthoredCreatures(FAutomationTestBase& Test)
	{
		const FString DataDirectory = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("data"), TEXT("creatures"));
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(DataDirectory, TEXT("*.json")), true, false);

		TArray<TSharedPtr<FJsonObject>> Out;

		for (const FString& File : Files)
		{
			FString Text;
			TSharedPtr<FJsonObject> Root;
			const TArray<TSharedPtr<FJsonValue>>* Creatures = nullptr;

			if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(DataDirectory, File))
				|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
			{
				Test.AddError(FString::Printf(TEXT("data/creatures/%s does not read as JSON."), *File));
				continue;
			}

			if (Root->TryGetArrayField(TEXT("creatures"), Creatures))
			{
				for (const TSharedPtr<FJsonValue>& Each : *Creatures)
				{
					Out.Add(Each->AsObject());
				}
			}
		}

		return Out;
	}
}

/**
 * A hostile creature runs faster than a player walks and slower than one sprints: walking away from a Predator does not
 * lose it (Joe, 13 December), and sprinting does (Claude's pick, the same day, to be played). At 6 m/s each it trailed
 * a walking player at exactly arm's length for ever. Read from the authored files and the walk model's own numbers, so changing either side is caught here.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureHostilesOutrunAWalkerTest, "SpaceMMO.Creature.HostilesOutrunAWalker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureHostilesOutrunAWalkerTest::RunTest(const FString& Parameters)
{
	const FWalkConfig Walk;
	const double Walking = Walk.TopSpeed(false) / 100.0;
	const double Sprinting = Walk.TopSpeed(true) / 100.0;
	int32 Hostiles = 0;

	for (const TSharedPtr<FJsonObject>& Creature : SpaceMMOCreaturePlaybackTests::AuthoredCreatures(*this))
	{
		if (Creature->GetStringField(TEXT("temper")) != TEXT("Hostile"))
		{
			continue;
		}

		++Hostiles;

		const FString Key = Creature->GetStringField(TEXT("key"));
		const double Run = Creature->GetNumberField(TEXT("runMetresPerSecond"));

		TestTrue(FString::Printf(TEXT("%s runs (%.1f m/s) faster than a player walks (%.1f)"), *Key, Run, Walking),
			Run > Walking);
		TestTrue(FString::Printf(TEXT("%s runs (%.1f m/s) slower than a player sprints (%.1f)"), *Key, Run, Sprinting),
			Run < Sprinting);
	}

	TestTrue(TEXT("There is a hostile creature to check"), Hostiles > 0);

	return true;
}

/**
 * The speeds the actor plays clips against are the ones the clips were made at: predator_animate.py's CLIPS, read from
 * the file. A clip re-authored at another speed without the table following would slide its feet by the difference,
 * which nothing headless can see.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureClipSpeedsAreTheAuthoredOnesTest, "SpaceMMO.Creature.ClipSpeedsAreTheAuthoredOnes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureClipSpeedsAreTheAuthoredOnesTest::RunTest(const FString& Parameters)
{
	FString Script;

	if (!TestTrue(TEXT("predator_animate.py is there"), FFileHelper::LoadFileToString(Script,
		*FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("tools"), TEXT("creatures"), TEXT("predator_animate.py")))))
	{
		return false;
	}

	// "Run": (0.6, True, 6.0, {}),
	FRegexMatcher Clips(FRegexPattern(TEXT("\"(\\w+)\": \\(([0-9.]+), (True|False), ([0-9.]+),")), Script);
	int32 Read = 0;
	int32 Travelling = 0;

	while (Clips.FindNext())
	{
		const FString Clip = Clips.GetCaptureGroup(1);
		const double Authored = FCString::Atod(*Clips.GetCaptureGroup(4));
		const double Played = ASpaceMMOCreatureActor::ClipMetresPerSecond(TEXT("RooftopPredator"), Clip);

		++Read;
		Travelling += Authored > 0.0 ? 1 : 0;

		TestTrue(FString::Printf(TEXT("The Predator's %s is played against %.2f m/s, the speed it was made at (%.2f)"),
			*Clip, Played, Authored), FMath::IsNearlyEqual(Played, Authored, 1e-6));
	}

	TestTrue(FString::Printf(TEXT("The clips were read (%d)"), Read), Read >= 3);
	TestTrue(FString::Printf(TEXT("and some of them travel (%d)"), Travelling), Travelling >= 2);

	return true;
}

/**
 * A gait's clip plays at the speed the creature moves over the speed it was made for: the Predator's authored run is
 * played a third faster, and as made when it keeps pace with a walking player at arm's length.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureGaitPlaysAtItsSpeedTest, "SpaceMMO.Creature.GaitPlaysAtItsSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureGaitPlaysAtItsSpeedTest::RunTest(const FString& Parameters)
{
	const FString Predator = TEXT("RooftopPredator");

	for (const TSharedPtr<FJsonObject>& Creature : SpaceMMOCreaturePlaybackTests::AuthoredCreatures(*this))
	{
		if (Creature->GetStringField(TEXT("asset")) != Predator)
		{
			continue;
		}

		const double Run = Creature->GetNumberField(TEXT("runMetresPerSecond"));
		const double Walk = Creature->GetNumberField(TEXT("walkMetresPerSecond"));
		const float RunRate = ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Run"), Run);
		const float WalkRate = ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Walk"), Walk);

		TestTrue(FString::Printf(TEXT("Running at its authored %.1f m/s, its Run plays at %.3fx, the speed over 6"), Run, RunRate),
			FMath::IsNearlyEqual(RunRate, static_cast<float>(Run / 6.0), 1e-4f));
		TestTrue(FString::Printf(TEXT("within the rates it may play at (%.3f)"), RunRate),
			RunRate > ASpaceMMOCreatureActor::MinPlayRate && RunRate < ASpaceMMOCreatureActor::MaxPlayRate);
		TestTrue(FString::Printf(TEXT("Walking at its authored %.1f m/s, its Walk plays at %.3fx"), Walk, WalkRate),
			RunRate > 0.0f && WalkRate > ASpaceMMOCreatureActor::MinPlayRate && WalkRate < ASpaceMMOCreatureActor::MaxPlayRate);
	}

	// Keeping pace with a walking player: running, at 6 m/s, which is what the Run was made for.
	TestEqual(TEXT("At 6 m/s the Run plays as made"), ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Run"), 6.0), 1.0f);

	// Just setting off: slowed, never frozen.
	TestEqual(TEXT("Setting off, it is not drawn frozen mid-stride"),
		ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Run"), 0.0), ASpaceMMOCreatureActor::MinPlayRate);

	// Clips that do not travel, and creatures nobody has listed, play as made.
	TestEqual(TEXT("Idle plays as made, however it moves"), ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Idle"), 8.0), 1.0f);
	TestEqual(TEXT("so do the attacks"), ASpaceMMOCreatureActor::GaitPlayRate(Predator, TEXT("Rake"), 8.0), 1.0f);
	TestEqual(TEXT("and an unlisted creature's Run"), ASpaceMMOCreatureActor::GaitPlayRate(TEXT("Nobody"), TEXT("Run"), 8.0), 1.0f);

	return true;
}

#endif
