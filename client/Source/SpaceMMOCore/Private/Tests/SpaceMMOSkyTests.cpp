#include "Misc/AutomationTest.h"
#include "SpaceMMOSkySubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 212: one sun, and every place anyone starts gets a day and a night from it. Borlash stands on the Capital's north
 * pole, +Z, and the homeworlds' starts face -X (data/universe/origin.json). A sun that turned about Z, the obvious axis,
 * would stand still over Borlash for ever: this is the test that says so.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOSunGivesEveryStartADayAndANightTest,
	"SpaceMMO.Sky.SunGivesEveryStartADayAndANight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOSunGivesEveryStartADayAndANightTest::RunTest(const FString& Parameters)
{
	const FVector Borlash = FVector::UpVector;

	// The first homeworld's start, as the data has it.
	const FVector Homeworld = FVector(-0.999516, 0.029985, 0.008245).GetSafeNormal();

	for (const FVector& Place : {Borlash, Homeworld})
	{
		double Brightest = 0.0;
		double Darkest = 1.0;

		for (int32 Hour = 0; Hour < 24; ++Hour)
		{
			const double Light = FSpaceMMOSun::Daylight(Place, FSpaceMMOSun::TowardSun(Hour));
			Brightest = FMath::Max(Brightest, Light);
			Darkest = FMath::Min(Darkest, Light);
		}

		TestEqual(FString::Printf(TEXT("Full day at some hour over %s"), *Place.ToString()), Brightest, 1.0);
		TestEqual(FString::Printf(TEXT("Full night at some hour over %s"), *Place.ToString()), Darkest, 0.0);
	}

	// The hour is Borlash's: noon is the sun at its highest there, and midnight its lowest.
	double HighestHour = -1.0;
	double Highest = -2.0;

	for (double Hour = 0.0; Hour < 24.0; Hour += 0.25)
	{
		const double Height = FSpaceMMOSun::TowardSun(Hour) | Borlash;

		if (Height > Highest)
		{
			Highest = Height;
			HighestHour = Hour;
		}
	}

	TestEqual(TEXT("Noon at Borlash is at 12"), HighestHour, 12.0);
	TestTrue(TEXT("The noon sun is high but not straight overhead"), Highest > 0.85 && Highest < 0.99);
	TestEqual(TEXT("Midnight at Borlash is dark"), FSpaceMMOSun::Daylight(Borlash, FSpaceMMOSun::TowardSun(0.0)), 0.0);

	// A day comes round to where it began, and the direction is a direction.
	TestTrue(TEXT("Hour 24 is hour 0"), FSpaceMMOSun::TowardSun(24.0).Equals(FSpaceMMOSun::TowardSun(0.0), 1e-9));
	TestTrue(TEXT("Unit length"), FMath::IsNearlyEqual(FSpaceMMOSun::TowardSun(7.3).Size(), 1.0, 1e-9));

	return true;
}

#endif
