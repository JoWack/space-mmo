#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceMMOFrameWatch.generated.h"

/** Where a frame's time goes, in the order the engine spends it (task 208). */
enum class EFrameStage : uint8
{
	/** Before the world ticks: on a server, the wait that holds it to its tick rate. */
	Waiting,

	/** Packets read and RPCs run: shots and input arrive here. */
	Receiving,

	/** Every actor's tick, and physics. */
	Acting,

	/** Replication going out. */
	Sending,

	/** Everything after the world: HTTP answers and, on a client, drawing. */
	After,

	Count
};

/** How long, by the clock, and how much of that the game thread actually spent running. */
struct FFrameCost
{
	double Seconds = 0.0;
	double ThreadSeconds = 0.0;
};

/**
 * What the clocks read at one moment: the time, and how much work has been done by it.
 *
 * The thread's and the machine's are what make a slow frame mean something. A frame that took 400 ms and ran 400 ms was
 * the server's own work; one that ran 5 ms on a busy machine was waiting for a core; one that ran 5 ms on an idle machine
 * was blocked on something else. The clock alone says the same thing about all three.
 */
struct SPACEMMOCORE_API FFrameInstant
{
	double Seconds = 0.0;

	/** The calling thread's CPU time. Windows charges it at clock ticks, so it is good to about 16 ms. */
	double ThreadSeconds = 0.0;

	/** Every core's time added up, and how much of that was not idle. */
	double MachineSeconds = 0.0;
	double MachineBusySeconds = 0.0;

	/**
	 * Reads them now, for the calling thread.
	 *
	 * @param bWithMachine Whether to read the machine's too, which costs more: a frame boundary needs it, a stage does not.
	 */
	static FFrameInstant Now(bool bWithMachine);
};

/** One frame, stage by stage. */
struct SPACEMMOCORE_API FFrameReport
{
	FFrameCost Frame;
	FFrameCost Stages[static_cast<int32>(EFrameStage::Count)];

	/** How busy the machine's cores were over it, 0 to 1. */
	double MachineBusy = 0.0;

	/** The log line for a frame over the limit. */
	FString Line(double LimitSeconds) const;
};

/** Every frame since the last summary. */
struct SPACEMMOCORE_API FFrameSummary
{
	int32 Frames = 0;
	int32 Slow = 0;
	double WorstSeconds = 0.0;
	FFrameCost Total;
	FFrameCost Stages[static_cast<int32>(EFrameStage::Count)];
	double MachineBusy = 0.0;

	/** The log line, written however quiet the frames were: it is what says the watch ran. */
	FString Line(double LimitSeconds) const;
};

/**
 * Times every frame by stage, and says which ran over a limit (task 208). Pure: it is handed the clocks, so a test can
 * walk it through a frame by hand.
 */
class SPACEMMOCORE_API FFrameWatch
{
public:
	/** How often a summary falls due. */
	static constexpr double SummarySeconds = 10.0;

	/**
	 * Opens a frame, closing the one before.
	 *
	 * @param LimitSeconds Slower than this is reported.
	 * @param OutSlow Filled with the frame just closed, if it was.
	 * @return Whether it was.
	 */
	bool Begin(const FFrameInstant& Now, double LimitSeconds, FFrameReport& OutSlow);

	/** Everything since the last call belongs to the stage that was running; from here it is this one's. */
	void Enter(EFrameStage Stage, const FFrameInstant& Now);

	/** Hands over the frames since the last summary, once SummarySeconds have gone by. Call after Begin. */
	bool TakeSummary(FFrameSummary& OutSummary);

private:
	void Charge(const FFrameInstant& Now);

	bool bOpen = false;
	EFrameStage Stage = EFrameStage::Waiting;
	FFrameInstant FrameStart;
	FFrameInstant Mark;
	FFrameInstant SummaryStart;
	FFrameReport Current;
	FFrameSummary Building;
};

/**
 * Logs every frame over SpaceMMO.FrameWatchMs, stage by stage, and a summary every ten seconds, on the server and on
 * every client (task 208).
 *
 * A diagnostic that stays in, because it costs almost nothing and the summary is what says it ran. The server's frames
 * stalled 100 to 525 ms in a fight, and nothing could say whether it was working, waiting for a core or blocked.
 */
UCLASS()
class SPACEMMOCORE_API USpaceMMOFrameWatchSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void BeginFrame();
	void EnterStage(EFrameStage Stage);
	void OnWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void OnWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);

	FFrameWatch Watch;
	FDelegateHandle PostTickDispatchHandle;
	FDelegateHandle PostTickFlushHandle;
};
