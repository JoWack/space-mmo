#include "Misc/AutomationTest.h"
#include "SpaceMMOPlaytestDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 210: the playtest driver's steering. Its signs are the part that can be wrong in silence: a bot that turns away
 * from what it is sent to never arrives, and what that looks like is a game nobody can walk around.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPlaytestSteeringTest,
	"SpaceMMO.Playtest.SteersTowardWhatItIsSentTo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPlaytestSteeringTest::RunTest(const FString& Parameters)
{
	const FVector Ahead = FVector::ForwardVector;
	const FVector Up = FVector::UpVector;

	// Against the engine's own idea of right, not this file's.
	TestEqual(TEXT("a thing on the right is a turn to the right"),
		FPlaytestSteering::TurnDegrees(Ahead, Up, FVector::RightVector * 500.0), 90.0, 0.01);
	TestEqual(TEXT("on the left, to the left"),
		FPlaytestSteering::TurnDegrees(Ahead, Up, FVector::RightVector * -500.0), -90.0, 0.01);
	TestEqual(TEXT("dead ahead, none"), FPlaytestSteering::TurnDegrees(Ahead, Up, FVector(900.0, 0.0, 400.0)), 0.0, 0.01);
	TestEqual(TEXT("straight overhead, none"), FPlaytestSteering::TurnDegrees(Ahead, Up, Up * 100.0), 0.0, 0.01);

	TestEqual(TEXT("a thing above is a raise"),
		FPlaytestSteering::RaiseDegrees(Ahead, Up, FVector(100.0, 0.0, 100.0)), 45.0, 0.01);
	TestEqual(TEXT("looking up at it already, none"),
		FPlaytestSteering::RaiseDegrees(FVector(1.0, 0.0, 1.0), Up, FVector(100.0, 0.0, 100.0)), 0.0, 0.01);

	// The far side of a planet, where up is world down: the same body frame, turned over as a whole.
	const FQuat Over(FVector::ForwardVector, PI);
	TestEqual(TEXT("right is still right upside down"),
		FPlaytestSteering::TurnDegrees(
			Over.RotateVector(Ahead), Over.RotateVector(Up), Over.RotateVector(FVector::RightVector)),
		90.0, 0.01);

	return true;
}

#endif
