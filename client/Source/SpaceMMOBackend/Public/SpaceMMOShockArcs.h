#pragma once

#include "Components/InstancedStaticMeshComponent.h"
#include "CoreMinimal.h"

#include "SpaceMMOShockArcs.generated.h"

/** One arc of electricity: a jagged line between two places in the world, in centimetres. */
struct FSpaceMMOShockArc
{
	FVector From = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;

	/** How far it strays either way, as a share of its length. */
	double Jag = 0.25;

	/** How wide its glow is. Its white core is about a quarter of that. */
	double WidthCentimetres = 6.0;
};

/**
 * Jagged arcs, for Disruptor bolt (task 231): round the bolt, out of its landing, over whoever it slowed. Each is a run of
 * thin strips turned to the eye, all of them instances of one plane, so any number of arcs is one draw.
 *
 * <strong>They are pulled toward the eye.</strong> An arc over a body goes between its bones, which are inside it; drawn
 * there it would show only where it strayed out of the skin. Drawn a forearm's length nearer along the same line of sight
 * it is in the same place on the screen and in front of them, whichever side they are seen from.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOShockArcs : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	USpaceMMOShockArcs(const FObjectInitializer& ObjectInitializer);

	/** Strips to an arc, and the most arcs drawn at once; past that the rest are left out. */
	static constexpr int32 Pieces = 7;
	static constexpr int32 MostArcs = 16;

	/** How far toward the eye they are pulled. */
	static constexpr double TowardEyeCentimetres = 35.0;

	/** The narrowest an arc is drawn, as a share of how far off it is, so one across a fight is not lost between pixels. */
	static constexpr double LeastWidthShare = 0.0045;

	/**
	 * Draws these and no others, as seen from Eye, each in a shape of its own that is the same for the same Shape: a new one
	 * is an arc's jump. Strength is how solid they are, nothing to one.
	 */
	void Draw(const TArray<FSpaceMMOShockArc>& Arcs, const FVector& Eye, int32 Shape, float Strength);

	/** An arc's corners, from one end to the other. Pure, for the tests. */
	static TArray<FVector> Corners(const FSpaceMMOShockArc& Arc, int32 Shape);

	/** Arcs out of one place every way across the eye's view of it, between half of Reach and all of it long. */
	static TArray<FSpaceMMOShockArc> Star(const FVector& Middle, const FVector& Eye, int32 Count, double Reach);

	/** Nothing to one, the same for the same numbers: which way an arc strays, and which bones it is between. */
	static double Chance(int32 Shape, int32 Which);

	/** Where this machine's player looks from; false with nobody looking, as on a server. */
	static bool EyeOf(const UWorld* World, FVector& OutEye);

	/** As last drawn, for tests and the log. */
	int32 GetArcsDrawn() const { return ArcsDrawn; }
	float GetStrength() const { return DrawnStrength; }

private:
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> Look;

	int32 ArcsDrawn = 0;
	float DrawnStrength = 0.0f;
};
