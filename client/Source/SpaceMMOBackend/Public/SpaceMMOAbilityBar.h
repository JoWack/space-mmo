#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"

#include "SpaceMMOAbilityBar.generated.h"

/**
 * The ability bar (task 231 step 4), bottom centre, as Joe approved the mock on 17 December: the two weapons, then what is
 * on Q, R and F. A cooldown is a dark sweep with the seconds left on it; an ability ready again flashes ice once; overheated,
 * all three go dim under orange.
 *
 * Painted, as the crosshair and the marks are, and made by the combat HUD over the same canvas.
 *
 * <strong>The weapons carry no 1 and 2 yet</strong>, where the mock has them: nothing switches to Weapon 2 so far, and a key
 * shown on a bar is a promise that it does something.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOAbilityBar : public UUserWidget
{
	GENERATED_BODY()

public:
	USpaceMMOAbilityBar(const FObjectInitializer& ObjectInitializer);

	static constexpr int32 KeyCount = 3;

	/** How far above the bottom of the screen the bar's top is, and where the health and stamina above it end. */
	static constexpr double TopAboveBottom = 120.0;
	static constexpr double HealthAboveBottom = 146.0;

	/** How long a key flashes once its ability is ready again. */
	static constexpr double ReadyFlashSeconds = 0.35;

	/** "12" until the last second, then "0.4"; nothing for ready. Never less than is left, so it is ready when it says so. */
	static FString SecondsLine(double SecondsLeft);

	/**
	 * The dark over a cooling slot: from twelve o'clock, clockwise, as much of the way round as Left is of the whole. Its
	 * corners, the slot's middle first; nothing for nothing left. The slot's corners are rounded by Radius.
	 */
	static TArray<FVector2D> Sweep(const FVector2D& At, double Size, double Radius, double Left);

	/** Whether an ability has just come ready: it was cooling a moment ago, and it is the same one. Pure, for the tests. */
	static bool JustReady(const FString& WasOn, double WasLeft, const FString& IsOn, double IsLeft);

protected:
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	struct FOnKey
	{
		FString NodeKey;
		FName Icon;
		bool bUsable = false;
		double SecondsLeft = 0.0;
		double CooldownSeconds = 0.0;
		double ReadyAt = -1.0;
	};

	FOnKey Keys[KeyCount];

	/** Weapon 1, which is the one held, and Weapon 2. */
	FName Weapons[2];

	bool bShown = false;
	bool bOverheated = false;

	/** Said to the log when what is on it changes: a bar that shows nothing and one never made look the same there. */
	FString Said;

	FSlateFontInfo SecondsFont;
	FSlateFontInfo KeyFont;
	FSlateBrush SlotBrush;
	FSlateBrush HeldBrush;
	FSlateBrush HeldRing;
	FSlateBrush OtherBrush;
	FSlateBrush BlockedBrush;
	FSlateBrush KeyBrush;
};
