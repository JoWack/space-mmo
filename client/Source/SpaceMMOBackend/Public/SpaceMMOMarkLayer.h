#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"

#include "SpaceMMOMarkLayer.generated.h"

class USpaceMMOCombatComponent;

/**
 * Pinpoint's mark, drawn (task 233), as Joe approved the mock on 18 December: an ice diamond over everyone marked, seen
 * by everybody, emptying from the top as its six seconds run; four brackets that snap onto whoever your own Pinpoint
 * marks, and fade; and MARKED with the seconds left, above your own health, when it is you.
 *
 * <strong>A marked target behind cover shows no diamond.</strong> Showing the mark through walls is what the Exposed
 * upgrade is to buy (docs/weapons/laser-rifle.md), so the plain mark must not.
 *
 * Painted rather than built of widgets, as the crosshair is: every part of it is lines and one shape. Made by the combat
 * HUD over its own canvas of bars and numbers, so both measure the screen the same way.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOMarkLayer : public UUserWidget
{
	GENERATED_BODY()

public:
	USpaceMMOMarkLayer(const FObjectInitializer& ObjectInitializer);

	/** What MARKED stands on: the health panel. */
	void StandOn(class UWidget* Panel) { HealthPanel = Panel; }

	/** How long the brackets take to snap on, and how long until they have faded. */
	static constexpr double SnapSeconds = 0.12;
	static constexpr double BracketSeconds = 0.7;

	/** How far a diamond is seen: past the rifle's reach, short of a screen full of them. */
	static constexpr double SeenMetres = 200.0;

	/**
	 * The brackets a moment after they were asked for: how far out they stand as a multiple of where they settle, and how
	 * solid they are, nothing once gone. Pure, for the tests.
	 */
	static void BracketsAt(double SecondsSince, float& OutSpread, float& OutOpacity);

	/**
	 * What is left of a diamond filled from the bottom, Left of the way up: its corners, in order round it. Nothing for an
	 * empty one. Half its height is HalfHeight; it is 0.72 as wide. Pure, for the tests.
	 */
	static TArray<FVector2D> DiamondFill(const FVector2D& Centre, double HalfHeight, double Left);

	/** "3 s": whole seconds, rounded up, so it never says 0 while the mark is on. */
	static FString SecondsLine(double SecondsLeft);

protected:
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;

	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	struct FDiamond
	{
		FVector2D Centre = FVector2D::ZeroVector;
		double Left = 0.0;
	};

	/** Whether any of them can be seen from here past buildings and ground: the top of them, or the middle. */
	bool InSight(const USpaceMMOCombatComponent& Mine, const AActor& Target) const;

	/** Where somebody's body is on this screen. False when it is not. */
	bool BodyOnScreen(const AActor& Target, FVector2D& OutLow, FVector2D& OutHigh) const;

	/** Says once when a diamond appears here and once when it goes, so a log tells what was on screen. */
	void SayWhatChanged(const TSet<FString>& NowShown);

	TArray<FDiamond> Diamonds;

	bool bBrackets = false;
	FVector2D BracketsLow = FVector2D::ZeroVector;
	FVector2D BracketsHigh = FVector2D::ZeroVector;
	float BracketsOpacity = 0.0f;

	/** Seconds of this player's own mark; nothing for none. */
	double OwnSecondsLeft = 0.0;
	FVector2D OwnAt = FVector2D::ZeroVector;

	TSet<FString> Shown;

	UPROPERTY()
	TObjectPtr<class UWidget> HealthPanel;

	FSlateBrush ChipBrush;
	FSlateFontInfo WordFont;
	FSlateFontInfo SecondsFont;
};
