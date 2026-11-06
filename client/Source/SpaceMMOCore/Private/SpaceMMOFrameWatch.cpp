#include "SpaceMMOFrameWatch.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreDelegates.h"
#include "SpaceMMOLog.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
	/**
	 * A console variable, for the reasons SpaceMMO.LogCharacterDraw is one. 100 ms is three frames of a 30 Hz server: past
	 * anything ordinary, and under every stall the fight of 6 November showed.
	 */
	TAutoConsoleVariable<int32> CVarFrameWatchMs(
		TEXT("SpaceMMO.FrameWatchMs"),
		100,
		TEXT("Log any frame slower than this many milliseconds, stage by stage, and a summary every ten seconds. 0 is off."),
		ECVF_Default);

	constexpr int32 StageCount = static_cast<int32>(EFrameStage::Count);

	double Milliseconds(const double Seconds)
	{
		return Seconds * 1000.0;
	}

	double Percent(const double Fraction)
	{
		return Fraction * 100.0;
	}

	double BusyBetween(const FFrameInstant& From, const FFrameInstant& To)
	{
		const double Machine = To.MachineSeconds - From.MachineSeconds;

		return Machine > 0.0 ? (To.MachineBusySeconds - From.MachineBusySeconds) / Machine : 0.0;
	}
}

FFrameInstant FFrameInstant::Now(const bool bWithMachine)
{
	FFrameInstant Instant;
	Instant.Seconds = FPlatformTime::Seconds();

#if PLATFORM_WINDOWS
	const auto ToSeconds = [](const FILETIME& Time)
	{
		return static_cast<double>((static_cast<uint64>(Time.dwHighDateTime) << 32) | Time.dwLowDateTime) * 1.0e-7;
	};

	FILETIME Created;
	FILETIME Exited;
	FILETIME Kernel;
	FILETIME User;

	if (::GetThreadTimes(::GetCurrentThread(), &Created, &Exited, &Kernel, &User))
	{
		Instant.ThreadSeconds = ToSeconds(Kernel) + ToSeconds(User);
	}

	FILETIME Idle;

	if (bWithMachine && ::GetSystemTimes(&Idle, &Kernel, &User))
	{
		// Every core's. The kernel's includes the idle time, which is why it comes off.
		Instant.MachineSeconds = ToSeconds(Kernel) + ToSeconds(User);
		Instant.MachineBusySeconds = Instant.MachineSeconds - ToSeconds(Idle);
	}
#endif

	return Instant;
}

FString FFrameReport::Line(const double LimitSeconds) const
{
	const auto Stage = [this](const EFrameStage Which) -> const FFrameCost&
	{
		return Stages[static_cast<int32>(Which)];
	};

	const FFrameCost& Waiting = Stage(EFrameStage::Waiting);
	const FFrameCost& Receiving = Stage(EFrameStage::Receiving);
	const FFrameCost& Acting = Stage(EFrameStage::Acting);
	const FFrameCost& Sending = Stage(EFrameStage::Sending);
	const FFrameCost& After = Stage(EFrameStage::After);

	return FString::Printf(
		TEXT("FRAME: %.0f ms, over the %.0f ms limit; the game thread ran %.0f ms of it, the machine %.0f%% busy. ")
		TEXT("By the clock / running, in ms: waiting %.0f / %.0f, receiving %.0f / %.0f, actors %.0f / %.0f, ")
		TEXT("sending %.0f / %.0f, after %.0f / %.0f."),
		Milliseconds(Frame.Seconds), Milliseconds(LimitSeconds), Milliseconds(Frame.ThreadSeconds), Percent(MachineBusy),
		Milliseconds(Waiting.Seconds), Milliseconds(Waiting.ThreadSeconds),
		Milliseconds(Receiving.Seconds), Milliseconds(Receiving.ThreadSeconds),
		Milliseconds(Acting.Seconds), Milliseconds(Acting.ThreadSeconds),
		Milliseconds(Sending.Seconds), Milliseconds(Sending.ThreadSeconds),
		Milliseconds(After.Seconds), Milliseconds(After.ThreadSeconds));
}

FString FFrameSummary::Line(const double LimitSeconds) const
{
	const double PerFrame = Frames > 0 ? 1.0 / Frames : 0.0;

	const auto Each = [this, PerFrame](const EFrameStage Which)
	{
		return Milliseconds(Stages[static_cast<int32>(Which)].Seconds * PerFrame);
	};

	return FString::Printf(
		TEXT("FRAMES: %d in %.1f s, %.1f ms each, worst %.0f ms, %d over %.0f ms; the game thread ran %.0f%% of the time, ")
		TEXT("the machine %.0f%% busy. In ms a frame: waiting %.1f, receiving %.1f, actors %.1f, sending %.1f, after %.1f."),
		Frames, Total.Seconds, Milliseconds(Total.Seconds * PerFrame), Milliseconds(WorstSeconds), Slow,
		Milliseconds(LimitSeconds), Percent(Total.Seconds > 0.0 ? Total.ThreadSeconds / Total.Seconds : 0.0),
		Percent(MachineBusy), Each(EFrameStage::Waiting), Each(EFrameStage::Receiving), Each(EFrameStage::Acting),
		Each(EFrameStage::Sending), Each(EFrameStage::After));
}

void FFrameWatch::Charge(const FFrameInstant& Now)
{
	FFrameCost& Cost = Current.Stages[static_cast<int32>(Stage)];

	Cost.Seconds += Now.Seconds - Mark.Seconds;
	Cost.ThreadSeconds += Now.ThreadSeconds - Mark.ThreadSeconds;

	Mark = Now;
}

bool FFrameWatch::Begin(const FFrameInstant& Now, const double LimitSeconds, FFrameReport& OutSlow)
{
	bool bSlow = false;

	if (bOpen)
	{
		Charge(Now);

		Current.Frame.Seconds = Now.Seconds - FrameStart.Seconds;
		Current.Frame.ThreadSeconds = Now.ThreadSeconds - FrameStart.ThreadSeconds;
		Current.MachineBusy = BusyBetween(FrameStart, Now);

		bSlow = LimitSeconds > 0.0 && Current.Frame.Seconds > LimitSeconds;

		++Building.Frames;
		Building.Slow += bSlow ? 1 : 0;
		Building.WorstSeconds = FMath::Max(Building.WorstSeconds, Current.Frame.Seconds);
		Building.Total.Seconds += Current.Frame.Seconds;
		Building.Total.ThreadSeconds += Current.Frame.ThreadSeconds;

		for (int32 Index = 0; Index < StageCount; ++Index)
		{
			Building.Stages[Index].Seconds += Current.Stages[Index].Seconds;
			Building.Stages[Index].ThreadSeconds += Current.Stages[Index].ThreadSeconds;
		}

		if (bSlow)
		{
			OutSlow = Current;
		}
	}
	else
	{
		SummaryStart = Now;
	}

	bOpen = true;
	Stage = EFrameStage::Waiting;
	Current = FFrameReport();
	FrameStart = Now;
	Mark = Now;

	return bSlow;
}

void FFrameWatch::Enter(const EFrameStage NewStage, const FFrameInstant& Now)
{
	if (!bOpen)
	{
		return;
	}

	Charge(Now);
	Stage = NewStage;
}

bool FFrameWatch::TakeSummary(FFrameSummary& OutSummary)
{
	if (!bOpen || FrameStart.Seconds - SummaryStart.Seconds < SummarySeconds)
	{
		return false;
	}

	OutSummary = Building;
	OutSummary.MachineBusy = BusyBetween(SummaryStart, FrameStart);

	Building = FFrameSummary();
	SummaryStart = FrameStart;

	return true;
}

bool USpaceMMOFrameWatchSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void USpaceMMOFrameWatchSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	FCoreDelegates::OnBeginFrame.AddUObject(this, &USpaceMMOFrameWatchSubsystem::BeginFrame);
	FWorldDelegates::OnWorldTickStart.AddUObject(this, &USpaceMMOFrameWatchSubsystem::OnWorldTickStart);
	FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &USpaceMMOFrameWatchSubsystem::OnWorldPostActorTick);

	PostTickDispatchHandle = InWorld.OnPostTickDispatch().AddUObject(
		this, &USpaceMMOFrameWatchSubsystem::EnterStage, EFrameStage::Acting);
	PostTickFlushHandle = InWorld.OnPostTickFlush().AddUObject(
		this, &USpaceMMOFrameWatchSubsystem::EnterStage, EFrameStage::After);
}

void USpaceMMOFrameWatchSubsystem::Deinitialize()
{
	FCoreDelegates::OnBeginFrame.RemoveAll(this);
	FWorldDelegates::OnWorldTickStart.RemoveAll(this);
	FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);

	if (UWorld* const World = GetWorld())
	{
		World->OnPostTickDispatch().Remove(PostTickDispatchHandle);
		World->OnPostTickFlush().Remove(PostTickFlushHandle);
	}

	Super::Deinitialize();
}

void USpaceMMOFrameWatchSubsystem::BeginFrame()
{
	const int32 LimitMs = CVarFrameWatchMs.GetValueOnGameThread();

	if (LimitMs <= 0)
	{
		Watch = FFrameWatch();

		return;
	}

	const double Limit = LimitMs / 1000.0;

	FFrameReport Slow;

	if (Watch.Begin(FFrameInstant::Now(true), Limit, Slow))
	{
		UE_LOG(LogSpaceMMO, Log, TEXT("%s"), *Slow.Line(Limit));
	}

	FFrameSummary Summary;

	if (Watch.TakeSummary(Summary))
	{
		UE_LOG(LogSpaceMMO, Log, TEXT("%s"), *Summary.Line(Limit));
	}
}

void USpaceMMOFrameWatchSubsystem::EnterStage(const EFrameStage Stage)
{
	Watch.Enter(Stage, FFrameInstant::Now(false));
}

void USpaceMMOFrameWatchSubsystem::OnWorldTickStart(UWorld* World, ELevelTick, float)
{
	if (World == GetWorld())
	{
		EnterStage(EFrameStage::Receiving);
	}
}

void USpaceMMOFrameWatchSubsystem::OnWorldPostActorTick(UWorld* World, ELevelTick, float)
{
	if (World == GetWorld())
	{
		EnterStage(EFrameStage::Sending);
	}
}
