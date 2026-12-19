#include "Misc/AutomationTest.h"
#include "SpaceMMOWalkModel.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 231: being shoved, as the walk model steps it, on the server and on the owner's machine alike. What begins one is
 * Vent's, in SpaceMMOBackend's tests; how the owner is told of one is the pawn's, there too.
 */
namespace SpaceMMOShoveTests
{
	constexpr double Gravity = 981.0;

	struct FWalker
	{
		FWalkConfig Config;
		FWalkState State;
		FVector Gone = FVector::ZeroVector;

		explicit FWalker(const FWalkConfig& InConfig)
			: Config(InConfig)
		{
			State.Stamina = Config.StaminaMax;
		}

		void Step(const FWalkInput& Input, const double Seconds, const bool bOnGround = true)
		{
			State = FCharacterWalkModel::Step(State, Input, Config, FVector::UpVector, FVector(0.0, 0.0, -Gravity), bOnGround, Seconds);
			Gone += State.Velocity * Seconds;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWalkShoveTest,
	"SpaceMMO.Walk.AShoveCarriesThem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWalkShoveTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOShoveTests;

	const FWalkConfig Config;

	// The same three metres whatever the frame rate, since the server's and the owner's differ.
	for (const double Rate : {30.0, 60.0, 144.0})
	{
		FWalker Walker(Config);
		FCharacterWalkModel::BeginShove(Walker.State, FVector(1.0, 0.0, 0.0), 300.0);

		// Everything pressed against it, the whole way.
		FWalkInput Against;
		Against.Move = FVector2D(-1.0, 0.0);
		Against.bSprint = true;
		Against.bJump = true;
		Against.DodgePresses = 1;

		const double Stamina = Walker.State.Stamina;
		double Seconds = 0.0;
		double HalfWay = -1.0;

		while (FCharacterWalkModel::IsShoved(Walker.State) && Seconds < 2.0)
		{
			Walker.Step(Against, 1.0 / Rate);
			Seconds += 1.0 / Rate;

			if (HalfWay < 0.0 && Walker.Gone.X >= 150.0)
			{
				HalfWay = Seconds;
			}
		}

		TestEqual(*FString::Printf(TEXT("At %.0f a second it carries them its three metres"), Rate), Walker.Gone.X, 300.0, 0.5);
		TestTrue(*FString::Printf(TEXT("Along the ground, not up it by a jump (%.2f cm)"), Walker.Gone.Z), FMath::Abs(Walker.Gone.Z) < 10.0);
		TestTrue(*FString::Printf(TEXT("In about 0.45 s (%.3f)"), Seconds), Seconds >= 0.449 && Seconds <= 0.45 + 1.0 / Rate + 1e-6);
		TestTrue(*FString::Printf(TEXT("Fast at first: half of it in the first third (%.3f s)"), HalfWay), HalfWay > 0.0 && HalfWay < 0.18);
		TestTrue(TEXT("The dodge pressed in it did not begin"), Walker.State.Dodge == EWalkDodge::None);
		TestEqual(TEXT("And cost nothing"), Walker.State.Stamina, Stamina, 1e-6);

		// Nor is it saved up for when they land.
		const double Was = Walker.Gone.X;
		FWalkInput Still;
		Still.DodgePresses = 1;
		Walker.Step(Still, 1.0 / Rate);
		TestTrue(TEXT("Nor after it"), Walker.State.Dodge == EWalkDodge::None);

		for (double More = 0.0; More < 0.5; More += 1.0 / Rate)
		{
			Walker.Step(Still, 1.0 / Rate);
		}

		TestTrue(*FString::Printf(TEXT("And it leaves them standing, not sliding (%.1f cm more)"), Walker.Gone.X - Was),
			FMath::Abs(Walker.Gone.X - Was) < 10.0);
	}

	// It ends a dodge.
	{
		FWalker Walker(Config);
		FWalkInput Press;
		Press.DodgePresses = 1;
		Walker.Step(Press, 0.05);
		TestTrue(TEXT("Dodging"), Walker.State.Dodge != EWalkDodge::None);

		FCharacterWalkModel::BeginShove(Walker.State, FVector(1.0, 0.0, 0.0), 300.0);
		TestTrue(TEXT("Shoved, they are not"), Walker.State.Dodge == EWalkDodge::None);
		TestEqual(TEXT("And it is counted"), static_cast<int32>(Walker.State.ShovesStarted), 1);
	}

	// None of nothing, and none of one called off.
	{
		FWalker Walker(Config);
		FCharacterWalkModel::BeginShove(Walker.State, FVector(1.0, 0.0, 0.0), 0.0);
		TestEqual(TEXT("No distance is no shove"), static_cast<int32>(Walker.State.ShovesStarted), 0);

		FCharacterWalkModel::BeginShove(Walker.State, FVector(1.0, 0.0, 0.0), 300.0);
		FCharacterWalkModel::EndShove(Walker.State);
		TestFalse(TEXT("Ended, it is over"), FCharacterWalkModel::IsShoved(Walker.State));
	}

	return true;
}

#endif
