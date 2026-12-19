#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "SpaceMMOPlaytestDriver.generated.h"

class AActor;
class APlayerController;
class FJsonObject;
class SWidget;
struct FPointerEvent;

/**
 * The geometry a playtest steers by. Pure, so the signs can be tested without a game: a bot that turns the wrong way
 * never arrives, and reads as a game that cannot be walked around.
 */
struct SPACEMMOBACKEND_API FPlaytestSteering
{
	/** Degrees to turn about Up to face Offset. Positive is to the right. Zero when Offset is straight up or down. */
	static double TurnDegrees(const FVector& Forward, const FVector& Up, const FVector& Offset);

	/** Degrees to raise Forward by to look along Offset. Positive is up. */
	static double RaiseDegrees(const FVector& Forward, const FVector& Up, const FVector& Offset);
};

/**
 * Plays the game from outside it (task 210), so a test of what a player sees and presses need not wait for a player.
 *
 * Exists only when the client is started with -PlaytestDir=, and never in a shipping build or on a server. Reads
 * numbered command files from <dir>/in and answers each in <dir>/out, one at a time, in order.
 *
 * <strong>It presses keys; it does not call functions.</strong> Keys and clicks go in through Slate, where the
 * keyboard and mouse do, so a key bound to a dead input component or a button under another widget fails here as it
 * fails for a person. It cheats only at seeing: it can ask where things are, which a person reads off the screen.
 * tools/playtest/playtest.py is the other end.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOPlaytestDriver : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	virtual void Deinitialize() override;

	virtual void Tick(float DeltaSeconds) override;

	virtual TStatId GetStatId() const override;

	virtual bool IsTickable() const override { return !Directory.IsEmpty(); }

	/** The class default object is a tickable too, and must not be one: it would answer every command first. */
	virtual ETickableTickType GetTickableTickType() const override
	{
		return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional;
	}

	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }

	virtual bool IsTickableWhenPaused() const override { return true; }

private:
	/** Picks up the next command, if its file has arrived. */
	void TakeCommand();

	/** One frame of the command in hand. True when it is over, with its answer in Reply. */
	bool Step(double DeltaSeconds);

	bool StepState();
	bool StepKey();
	bool StepLook();
	bool StepGoto(double DeltaSeconds, bool bWalk);
	bool StepPointer();
	bool StepShot();

	/** Lets go of the mouse a picture was taken with. */
	void StopHovering();

	void Answer();

	bool Fail(const FString& Why);

	APlayerController* Controller() const;

	double Elapsed() const;

	FString Text(const TCHAR* Field) const;

	double Number(const TCHAR* Field, double Default) const;

	/** Where a command points: "text" naming something on screen, or "x" and "y" in the game's own pixels. */
	bool FindPoint(const FString& Prefix, FVector2D& OutAbsolute, FString& OutWhy) const;

	/** "deposit", "station:Borlash", "ship", "player:Name", "crate": the nearest one that matches. */
	AActor* FindTarget(const FString& Spec, FString& OutWhy) const;

	void SendKey(const FKey& Key, bool bDown) const;

	void SendMouseAxis(const FKey& Axis, double Units) const;

	FPointerEvent PointerAt(const FVector2D& Where, bool bHeld, const FKey& Button) const;

	FString Directory;

	/** Holds the mouse still over something while its picture is taken. */
	FDelegateHandle HoverHandle;

	int32 NextCommand = 1;

	double NextPollSeconds = 0.0;

	/** Null when there is none in hand. */
	TSharedPtr<FJsonObject> Command;

	TSharedPtr<FJsonObject> Reply;

	double StartedSeconds = 0.0;

	/** Frames since the command began, which is what separates a press from its release. */
	int32 Frames = 0;

	/** For "goto": the nearest it has been, and when, so being stuck against a wall is said rather than timed out. */
	double NearestMetres = 0.0;

	double NearestSeconds = 0.0;

	bool bWalking = false;

	FVector2D PointFrom = FVector2D::ZeroVector;

	FVector2D PointTo = FVector2D::ZeroVector;

	FString ShotPath;
};
