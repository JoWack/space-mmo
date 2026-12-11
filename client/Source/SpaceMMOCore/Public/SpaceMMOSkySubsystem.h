#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceMMOSkySubsystem.generated.h"

/**
 * Where the sun is (task 212).
 *
 * One sun for the whole system, so one direction for every world, and the hour is Borlash's: noon is when it is highest
 * over the Capital's north pole, which Borlash stands on. The homeworlds' starting places are a quarter of a turn round
 * from that, so the same sun gives them another hour.
 */
struct SPACEMMOCORE_API FSpaceMMOSun
{
	/** The way to the sun, from anywhere in the system, at this hour of 24. */
	static FVector TowardSun(double Hour);

	/** Nought at night, one by day, and between the two while the sun is near this place's horizon. */
	static double Daylight(const FVector& Up, const FVector& TowardSun);
};

/**
 * The air over whichever world the viewer is nearest to: blue, with a sun in it, and clouds (task 212).
 *
 * The engine draws one sky at a time, so it goes to the nearest body, which is no loss: they are two hundred kilometres
 * apart and twenty across. It is centred on the planet rather than stood on the ground, so up is wherever the viewer is
 * standing, and from space it is the planet's blue edge.
 */
UCLASS()
class SPACEMMOCORE_API USpaceMMOSkySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void Tick(float DeltaTime) override;

	virtual TStatId GetStatId() const override
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(USpaceMMOSkySubsystem, STATGROUP_Tickables);
	}

	/** Whether there is a sky at all: SpaceMMO.Sky. */
	bool IsOn() const { return Atmosphere != nullptr; }

	FVector GetTowardSun() const { return Sun; }

	/** How much of the day's ambient light to show where the viewer is. */
	double GetDaylight() const { return Daylight; }

private:
	void Raise();

	void Lower();

	UPROPERTY()
	TObjectPtr<class ASkyAtmosphere> Atmosphere;

	UPROPERTY()
	TObjectPtr<class AVolumetricCloud> Clouds;

	UPROPERTY()
	TObjectPtr<class UMaterialInstanceDynamic> CloudMaterial;

	/** The body it was last put over, and the origin that was measured from. */
	FString OverBody;

	int32 OverRevision = INDEX_NONE;

	FVector Sun = FVector::UpVector;

	double Daylight = 1.0;
};
