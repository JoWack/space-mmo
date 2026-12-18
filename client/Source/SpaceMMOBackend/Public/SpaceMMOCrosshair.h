#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"

#include "SpaceMMOCrosshair.generated.h"

/**
 * The reticle, and where the ship is actually going.
 *
 * <strong>Drawn rather than assembled.</strong> Every other element of this HUD is a Widget
 * Blueprint of rows and text, and this one is four ticks and two rings whose positions are computed
 * every frame. Laying that out in UMG would put half the reasoning in an asset nobody can diff and
 * the other half in code that reaches into it by name.
 *
 * The Widget Blueprint still exists and is still named in DefaultGame.ini, for the same reason as
 * the others: it is how the thing gets a class to instantiate and a place to hold its style. It is
 * empty of widgets.
 *
 * <strong>It says nothing the simulation reads.</strong> design-bible.md §8: "the camera is a client
 * concern only — it must never affect server-side validation, which is why interaction range is
 * checked against the pawn, never the camera." A crosshair is the most tempting thing on a HUD to
 * quietly promote into an aiming rule, and it is not one.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOCrosshair : public UUserWidget
{
	GENERATED_BODY()

public:
	USpaceMMOCrosshair(const FObjectInitializer& ObjectInitializer);

	/** Half the length of each tick, in pixels. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float TickLength = 7.0f;

	/** The gap between the centre and where each tick begins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float CentreGap = 7.0f;

	/** How thick the lines are drawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float Thickness = 1.5f;

	/** Radius of the ring that shows where the ship is going. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float MarkerRadius = 9.0f;

	/**
	 * How far from the centre the marker may be pinned, as a fraction of the smaller half-dimension.
	 *
	 * Short of the edge rather than on it, so a pinned marker is still a marker rather than a line
	 * along the border.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float MarkerMaxRadiusFraction = 0.8f;

	/**
	 * Below this speed the marker is not drawn, in metres per second.
	 *
	 * A ship barely moving has a velocity direction dominated by whatever it drifted last, so the
	 * marker would wander the screen while sitting still and mean nothing while doing it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float MarkerMinimumSpeedMetresPerSecond = 2.0f;

	/**
	 * The line colour, and the outline behind it.
	 *
	 * <strong>Two passes, because one colour cannot be seen everywhere.</strong> White vanishes
	 * against the ore deposits and against sunlit terrain; black vanishes against space. A dark line
	 * drawn thicker underneath a light one reads against both, which is what every game does and why.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor LineColour = FLinearColor(1.0f, 1.0f, 1.0f, 0.85f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor OutlineColour = FLinearColor(0.0f, 0.0f, 0.0f, 0.55f);

	/** How long the crosshair takes to fade out when the camera is swung, and back when released. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float FadeSeconds = 0.15f;

	/**
	 * The colour station chevrons are drawn in (task 160).
	 *
	 * <strong>A different colour from the reticle on purpose.</strong> The ring already on screen
	 * says where the ship is going and these say where a place is; two marks in the same white would
	 * read as two of the same kind of thing, and a pilot would spend the first minute working out
	 * which was which.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor StationColour = FLinearColor(0.45f, 0.85f, 1.0f, 0.9f);

	/** Size of a station chevron, in pixels from apex to wingtip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float StationChevronSize = 10.0f;

	/** The font station labels are drawn in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FSlateFontInfo StationFont;

	/**
	 * Heat (task 232), as Joe approved in 231's mock on 17 December: an orange arc on the right of the crosshair,
	 * filling from the bottom, hidden while cold; overheated, it pales and pulses and "OVERHEATED" sits under it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float HeatRadius = 37.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float HeatThickness = 4.0f;

	/** How far above and below level the arc reaches, in degrees: the mock's arc runs from 66.7 below to 66.7 above. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float HeatHalfSpanDegrees = 66.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor HeatColour = FLinearColor::FromSRGBColor(FColor(255, 122, 40));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor OverheatedColour = FLinearColor::FromSRGBColor(FColor(255, 170, 90));

	/** How far under the centre "OVERHEATED" sits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float OverheatedTextOffset = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FSlateFontInfo OverheatedFont;

	/**
	 * The heavy attack's charge (task 232), as Joe approved in 231's mock: a white ring round the crosshair, inside the
	 * heat's arc, filling clockwise from the top over the charge, ice blue once full. Not drawn for a tap.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float ChargeRadius = 27.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	float ChargeThickness = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor ChargeColour = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SpaceMMO|Crosshair")
	FLinearColor ChargeFullColour = FLinearColor::FromSRGBColor(FColor(143, 216, 255));

protected:
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;

	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& Geometry,
		const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements,
		int32 LayerId,
		const FWidgetStyle& Style,
		bool bParentEnabled) const override;

private:
	/** Where the velocity marker goes this frame, in pixels from the centre. */
	FVector2D MarkerOffset = FVector2D::ZeroVector;

	/** Whether there is a marker to draw at all. */
	bool bMarkerVisible = false;

	/** One station chevron, already projected to the screen. */
	struct FStationMark
	{
		FVector2D Offset = FVector2D::ZeroVector;

		FString Name;

		FString Distance;
	};

	/**
	 * The chevrons to draw this frame.
	 *
	 * Rebuilt each tick rather than kept, because a station's screen position changes with every
	 * movement of the ship and every turn of the camera; there is nothing here worth remembering
	 * between frames.
	 */
	TArray<FStationMark> StationMarks;

	/** 0 while the camera is swung, 1 otherwise, eased between. */
	float Opacity = 1.0f;

	/**
	 * How much of a hit's flash is left, 1 just after a hit to 0 (task 194): the ticks brighten, thicken and spread,
	 * white for a hit and red for a kill, as Joe approved on 16 October.
	 */
	float HitFlash = 0.0f;

	bool bFlashKill = false;

	/** Whether the weapon in hand heats, on foot (task 232): the arc is drawn only then. */
	bool bHeatShown = false;

	/** Its heat now, 0 to 1, and whether it is overheated. */
	float Heat = 0.0f;
	bool bOverheated = false;

	/** The heavy attack's charge now, 0 to 1; negative while nothing is charging. */
	float Charge = -1.0f;

	/** Real seconds, for the overheated arc's pulse. */
	double PulseSeconds = 0.0;

public:
	/** How long a hit's flash lasts. */
	static constexpr float HitFlashSeconds = 0.18f;
};
