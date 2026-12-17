#include "Misc/AutomationTest.h"
#include "SpaceMMOHeat.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Task 232: heat, by the Laser Rifle's draft rates (weapons/laser-rifle.md) -- a bolt adds 8, it drains 20 a second from
 * a second after the last shot, and at 100 it locks for 2 s and starts again at 50. The parser's test reads the same
 * numbers off the API's own JSON; these are the rule's, given them.
 */
namespace SpaceMMOHeatTests
{
	FSpaceMMOHeatRates Rifle()
	{
		FSpaceMMOHeatRates Rates;
		Rates.PerShot = 8.0f;
		Rates.DrainPerSecond = 20.0f;
		Rates.DrainDelaySeconds = 1.0f;
		Rates.OverheatSeconds = 2.0f;
		Rates.RestartAt = 50.0f;

		return Rates;
	}

	/** Shots every Interval seconds from Start; returns the state after the last and when it was fired. */
	FSpaceMMOHeatState Fire(const FSpaceMMOHeatRates& Rates, int32 Shots, double Start, double Interval, double& OutLast)
	{
		FSpaceMMOHeatState State;
		OutLast = Start;

		for (int32 Shot = 0; Shot < Shots; ++Shot)
		{
			OutLast = Start + Shot * Interval;
			State = FSpaceMMOHeat::AfterShot(Rates, State, OutLast, Rates.PerShot);
		}

		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOHeatRisesAndDrainsTest,
	"SpaceMMO.Heat.RisesAndDrains",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOHeatRisesAndDrainsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOHeatTests;

	const FSpaceMMOHeatRates Rates = Rifle();
	double Last = 0.0;

	TestFalse(TEXT("A weapon without rates does not heat"), FSpaceMMOHeatRates().Heats());
	TestTrue(TEXT("The rifle does"), Rates.Heats());
	TestEqual(TEXT("Cold, never fired"), FSpaceMMOHeat::At(Rates, FSpaceMMOHeatState(), 100.0), 0.0);

	const FSpaceMMOHeatState Three = Fire(Rates, 3, 10.0, 0.5, Last);

	TestEqual(TEXT("Three bolts, 24"), FSpaceMMOHeat::At(Rates, Three, Last), 24.0, 1e-6);
	TestEqual(TEXT("Nothing drains for the first second"), FSpaceMMOHeat::At(Rates, Three, Last + 0.99), 24.0, 1e-6);
	TestEqual(TEXT("Then 20 a second"), FSpaceMMOHeat::At(Rates, Three, Last + 1.5), 14.0, 1e-6);
	TestEqual(TEXT("And never below nothing"), FSpaceMMOHeat::At(Rates, Three, Last + 60.0), 0.0);

	// A shot while draining adds to what is left, and puts the drain off again.
	const FSpaceMMOHeatState Again = FSpaceMMOHeat::AfterShot(Rates, Three, Last + 1.5, Rates.PerShot);

	TestEqual(TEXT("A shot while draining adds to what is left"), FSpaceMMOHeat::At(Rates, Again, Last + 1.5), 22.0, 1e-6);
	TestEqual(TEXT("and puts the drain off"), FSpaceMMOHeat::At(Rates, Again, Last + 2.4), 22.0, 1e-6);
	TestFalse(TEXT("None of that is overheated"), FSpaceMMOHeat::IsOverheated(Again, Last + 1.5));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOHeatOverheatsTest,
	"SpaceMMO.Heat.OverheatsAndRecovers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOHeatOverheatsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOHeatTests;

	const FSpaceMMOHeatRates Rates = Rifle();
	double Last = 0.0;

	// At the rifle's cooldown nothing drains, so twelve bolts are 96 and the thirteenth, 6 s in, overheats it.
	const FSpaceMMOHeatState Twelve = Fire(Rates, 12, 0.0, 0.5, Last);

	TestFalse(TEXT("Twelve bolts are not too many"), FSpaceMMOHeat::IsOverheated(Twelve, Last));
	TestEqual(TEXT("Twelve bolts are 96"), FSpaceMMOHeat::At(Rates, Twelve, Last), 96.0, 1e-6);

	const FSpaceMMOHeatState Thirteen = Fire(Rates, 13, 0.0, 0.5, Last);

	TestEqual(TEXT("The thirteenth is 6 s in"), Last, 6.0);
	TestTrue(TEXT("and overheats it"), FSpaceMMOHeat::IsOverheated(Thirteen, Last));
	TestEqual(TEXT("Full while locked"), FSpaceMMOHeat::At(Rates, Thirteen, Last + 1.0), 100.0);
	TestTrue(TEXT("Still locked just short of 2 s"), FSpaceMMOHeat::IsOverheated(Thirteen, Last + 1.999));
	TestFalse(TEXT("Free at 2 s"), FSpaceMMOHeat::IsOverheated(Thirteen, Last + 2.0));
	TestEqual(TEXT("Starting again at 50"), FSpaceMMOHeat::At(Rates, Thirteen, Last + 2.0), 50.0, 1e-6);

	// The drain's second had passed long before the lock ended, so it drains from the moment it is free.
	TestEqual(TEXT("and draining at once"), FSpaceMMOHeat::At(Rates, Thirteen, Last + 2.5), 40.0, 1e-6);

	// Exactly a hundred overheats too: "reaches 100".
	FSpaceMMOHeatRates Big = Rates;
	Big.PerShot = 50.0f;
	const FSpaceMMOHeatState Two = Fire(Big, 2, 0.0, 0.5, Last);

	TestTrue(TEXT("Exactly a hundred overheats"), FSpaceMMOHeat::IsOverheated(Two, Last));

	// A drain slower to start than the lock: the restart heat holds until the drain's own delay is up.
	FSpaceMMOHeatRates Slow = Rates;
	Slow.DrainDelaySeconds = 3.0f;
	const FSpaceMMOHeatState Locked = Fire(Slow, 13, 0.0, 0.5, Last);

	TestEqual(TEXT("Free at 2 s, at 50"), FSpaceMMOHeat::At(Slow, Locked, Last + 2.5), 50.0, 1e-6);
	TestEqual(TEXT("draining from 3 s"), FSpaceMMOHeat::At(Slow, Locked, Last + 3.5), 40.0, 1e-6);

	return true;
}

#endif
