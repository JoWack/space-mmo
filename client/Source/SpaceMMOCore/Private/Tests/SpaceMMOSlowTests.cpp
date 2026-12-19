#include "Misc/AutomationTest.h"
#include "SpaceMMOWalkModel.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 231: being slowed, as the walk model steps it, on the server and on the owner's machine alike. What slows somebody
 * is Disruptor bolt's, in SpaceMMOBackend's tests.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWalkSlowTest,
	"SpaceMMO.Walk.ASlowSlowsTheirLegsOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWalkSlowTest::RunTest(const FString& Parameters)
{
	const FWalkConfig Config;

	const auto Run = [&Config](const double Factor, const FWalkInput& First, const FWalkInput& Then, const double Seconds)
	{
		FWalkState State;
		State.Stamina = Config.StaminaMax;
		State.SpeedFactor = Factor;
		double Gone = 0.0;

		for (int32 Frame = 0; Frame < FMath::RoundToInt32(Seconds * 60.0); ++Frame)
		{
			State = FCharacterWalkModel::Step(State, Frame == 0 ? First : Then, Config, FVector::UpVector,
				FVector(0.0, 0.0, -981.0), true, 1.0 / 60.0);
			Gone += State.Velocity.Size() / 60.0;
		}

		return TPair<double, double>(State.Velocity.Size(), Gone);
	};

	FWalkInput Walk;
	Walk.Move = FVector2D(1.0, 0.0);
	FWalkInput Sprint = Walk;
	Sprint.bSprint = true;

	for (const FWalkInput& Input : {Walk, Sprint})
	{
		const double Free = Run(1.0, Input, Input, 2.0).Key;
		const double Slowed = Run(0.7, Input, Input, 2.0).Key;
		const TCHAR* const How = Input.bSprint ? TEXT("Sprinting") : TEXT("Running");

		TestEqual(*FString::Printf(TEXT("%s, they go at their speed"), How), Free, Config.TopSpeed(Input.bSprint), 1.0);
		TestEqual(*FString::Printf(TEXT("%s slowed, at seven tenths of it"), How), Slowed, Config.TopSpeed(Input.bSprint) * 0.7, 1.0);
	}

	// A roll is the way out of it, and goes as far as ever.
	FWalkInput Roll;
	Roll.DodgePresses = 1;
	const double FreeRoll = Run(1.0, Roll, FWalkInput(), 0.6).Value;
	const double SlowRoll = Run(0.7, Roll, FWalkInput(), 0.6).Value;
	AddInfo(FString::Printf(TEXT("A roll goes %.0f cm free and %.0f slowed."), FreeRoll, SlowRoll));
	TestTrue(TEXT("A roll goes somewhere"), FreeRoll > 100.0);
	TestEqual(TEXT("And as far slowed"), SlowRoll, FreeRoll, 1.0);

	// And a shove throws them as far.
	for (const double Factor : {1.0, 0.7})
	{
		FWalkState State;
		State.Stamina = Config.StaminaMax;
		State.SpeedFactor = Factor;
		FCharacterWalkModel::BeginShove(State, FVector(1.0, 0.0, 0.0), 300.0);
		double Gone = 0.0;

		for (int32 Frame = 0; Frame < 40; ++Frame)
		{
			State = FCharacterWalkModel::Step(
				State, FWalkInput(), Config, FVector::UpVector, FVector(0.0, 0.0, -981.0), true, 1.0 / 60.0);
			Gone += State.Velocity.X / 60.0;
		}

		TestEqual(*FString::Printf(TEXT("A shove throws them three metres at %.1f"), Factor), Gone, 300.0, 10.0);
	}

	return true;
}

#endif
