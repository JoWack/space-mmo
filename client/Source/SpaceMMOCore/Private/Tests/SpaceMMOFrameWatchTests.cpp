#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOFrameWatch.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 208: where a slow frame's time went. Walked through by hand, then against the real clocks, because the whole
 * point of the watch is that a thread waiting and a thread working read differently.
 */
namespace SpaceMMOFrameWatchTests
{
	FFrameInstant At(const double Seconds, const double ThreadSeconds = 0.0, const double Busy = 0.0, const double Machine = 0.0)
	{
		FFrameInstant Instant;
		Instant.Seconds = Seconds;
		Instant.ThreadSeconds = ThreadSeconds;
		Instant.MachineBusySeconds = Busy;
		Instant.MachineSeconds = Machine;

		return Instant;
	}

	const FFrameCost& Stage(const FFrameReport& Report, const EFrameStage Which)
	{
		return Report.Stages[static_cast<int32>(Which)];
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFrameWatchSlowFrameTest,
	"SpaceMMO.FrameWatch.ASlowFrameSaysWhereItsTimeWent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFrameWatchSlowFrameTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFrameWatchTests;

	FFrameWatch Watch;
	FFrameReport Slow;

	TestFalse(TEXT("Nothing to close on the first frame"), Watch.Begin(At(100.0, 5.0, 40.0, 80.0), 0.1, Slow));

	// 10 ms before the world ticks, then 400 ms reading packets, of which the thread ran 4.
	Watch.Enter(EFrameStage::Receiving, At(100.010, 5.001));
	Watch.Enter(EFrameStage::Acting, At(100.410, 5.005));
	Watch.Enter(EFrameStage::Sending, At(100.420, 5.010));
	Watch.Enter(EFrameStage::After, At(100.425, 5.011));

	// Eight cores for 0.43 s: 3.44 s of machine, 3.2 of it busy.
	TestTrue(TEXT("430 ms is over 100"), Watch.Begin(At(100.430, 5.012, 43.2, 83.44), 0.1, Slow));

	TestEqual(TEXT("The frame, by the clock"), Slow.Frame.Seconds, 0.430, 0.0001);
	TestEqual(TEXT("The frame, running"), Slow.Frame.ThreadSeconds, 0.012, 0.0001);
	TestEqual(TEXT("Before the world"), Stage(Slow, EFrameStage::Waiting).Seconds, 0.010, 0.0001);
	TestEqual(TEXT("Receiving, by the clock"), Stage(Slow, EFrameStage::Receiving).Seconds, 0.400, 0.0001);
	TestEqual(TEXT("Receiving, running"), Stage(Slow, EFrameStage::Receiving).ThreadSeconds, 0.004, 0.0001);
	TestEqual(TEXT("Actors"), Stage(Slow, EFrameStage::Acting).Seconds, 0.010, 0.0001);
	TestEqual(TEXT("Sending"), Stage(Slow, EFrameStage::Sending).Seconds, 0.005, 0.0001);
	TestEqual(TEXT("After, closed by the next frame"), Stage(Slow, EFrameStage::After).Seconds, 0.005, 0.0001);
	TestEqual(TEXT("How busy the machine was"), Slow.MachineBusy, 3.2 / 3.44, 0.0001);

	// The line is what gets read.
	const FString Line = Slow.Line(0.1);
	TestTrue(*FString::Printf(TEXT("The frame: %s"), *Line), Line.StartsWith(TEXT("FRAME: 430 ms, over the 100 ms limit")));
	TestTrue(*FString::Printf(TEXT("Running: %s"), *Line), Line.Contains(TEXT("the game thread ran 12 ms of it, the machine 93% busy")));
	TestTrue(*FString::Printf(TEXT("The stage: %s"), *Line), Line.Contains(TEXT("receiving 400 / 4,")));

	// A frame of no interest says nothing, and the next is charged from nothing.
	FFrameReport Quiet;
	TestFalse(TEXT("33 ms is under 100"), Watch.Begin(At(100.463, 5.020, 43.4, 83.7), 0.1, Quiet));
	TestEqual(TEXT("Left unfilled"), Quiet.Frame.Seconds, 0.0, 0.0001);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFrameWatchSummaryTest,
	"SpaceMMO.FrameWatch.ASummaryComesEveryTenSecondsHoweverQuiet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFrameWatchSummaryTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFrameWatchTests;

	FFrameWatch Watch;
	FFrameReport Slow;
	FFrameSummary Summary;

	double Now = 50.0;
	double Thread = 1.0;
	double Machine = 0.0;
	double Busy = 0.0;

	const auto Frame = [&](const double Seconds, const double Ran)
	{
		Now += Seconds;
		Thread += Ran;
		Machine += Seconds * 8.0;
		Busy += Seconds * 2.0;

		return Watch.Begin(At(Now, Thread, Busy, Machine), 0.1, Slow);
	};

	Watch.Begin(At(Now, Thread), 0.1, Slow);

	// Nine seconds of 30 ms frames running 10 ms each: not due yet.
	for (int32 Index = 0; Index < 300; ++Index)
	{
		Frame(0.030, 0.010);
	}

	TestFalse(TEXT("Not at 9 s"), Watch.TakeSummary(Summary));

	// One 250 ms frame, and on to ten seconds.
	TestTrue(TEXT("The stall"), Frame(0.250, 0.010));

	for (int32 Index = 0; Index < 25; ++Index)
	{
		Frame(0.030, 0.010);
	}

	if (TestTrue(TEXT("Due by 10 s"), Watch.TakeSummary(Summary)))
	{
		TestEqual(TEXT("Every frame"), Summary.Frames, 326);
		TestEqual(TEXT("One over"), Summary.Slow, 1);
		TestEqual(TEXT("Its length"), Summary.WorstSeconds, 0.250, 0.0001);
		TestEqual(TEXT("The total"), Summary.Total.Seconds, 0.030 * 325 + 0.250, 0.0001);
		TestEqual(TEXT("A quarter of the machine"), Summary.MachineBusy, 0.25, 0.0001);

		const FString Line = Summary.Line(0.1);
		TestTrue(*FString::Printf(TEXT("The line: %s"), *Line), Line.StartsWith(TEXT("FRAMES: 326 in 10.0 s, 30.7 ms each, worst 250 ms, 1 over 100 ms")));
		TestTrue(*FString::Printf(TEXT("How much it ran: %s"), *Line), Line.Contains(TEXT("ran 33% of the time, the machine 25% busy")));
	}

	TestFalse(TEXT("Once, not every frame after"), Watch.TakeSummary(Summary));

	Frame(0.030, 0.010);
	TestFalse(TEXT("Started over"), Watch.TakeSummary(Summary));

	// With no frame ever opened there is nothing to summarise, and a stage has nowhere to go.
	FFrameWatch Unopened;
	Unopened.Enter(EFrameStage::Acting, At(1.0));
	TestFalse(TEXT("Not opened"), Unopened.TakeSummary(Summary));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFrameWatchRealClocksTest,
	"SpaceMMO.FrameWatch.AWaitingThreadReadsAsNotRunning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFrameWatchRealClocksTest::RunTest(const FString& Parameters)
{
	// The measurement itself. A wait and a spin both take a quarter of a second by the clock; if they read alike, every
	// FRAME line is worthless. Loose, because this runs on a machine doing other things and the clock is good to 16 ms.
	const FFrameInstant BeforeWait = FFrameInstant::Now(true);
	FPlatformProcess::Sleep(0.25f);
	const FFrameInstant AfterWait = FFrameInstant::Now(true);

	const double Waited = AfterWait.Seconds - BeforeWait.Seconds;
	const double RanWaiting = AfterWait.ThreadSeconds - BeforeWait.ThreadSeconds;

	TestTrue(FString::Printf(TEXT("A quarter of a second went by (%.3f)"), Waited), Waited >= 0.2);
	TestTrue(FString::Printf(TEXT("Waiting ran almost nothing (%.3f)"), RanWaiting), RanWaiting < 0.05);

	const FFrameInstant BeforeSpin = FFrameInstant::Now(true);
	double Sum = 0.0;

	while (FPlatformTime::Seconds() - BeforeSpin.Seconds < 0.25)
	{
		Sum += FMath::Sqrt(Sum + 1.0);
	}

	const FFrameInstant AfterSpin = FFrameInstant::Now(true);
	const double RanSpinning = AfterSpin.ThreadSeconds - BeforeSpin.ThreadSeconds;

	TestTrue(FString::Printf(TEXT("Spinning ran most of it (%.3f, sum %.0f)"), RanSpinning, Sum), RanSpinning > 0.1);

	// The machine's counters move, and busy never exceeds the whole.
	const double Machine = AfterSpin.MachineSeconds - BeforeWait.MachineSeconds;
	const double Busy = AfterSpin.MachineBusySeconds - BeforeWait.MachineBusySeconds;

	TestTrue(FString::Printf(TEXT("The machine's time moved (%.3f)"), Machine), Machine > 0.4);
	TestTrue(FString::Printf(TEXT("Busy is part of it (%.3f of %.3f)"), Busy, Machine), Busy > 0.0 && Busy <= Machine);

	return true;
}

#endif
