#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SpaceMMOCoordinates.h"

#include "SpaceMMOBoltActor.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;

/** What a shot stopped on (task 224): the server's trace knows, and every machine draws its landing from it. */
UENUM()
enum class ESpaceMMOBoltEnd : uint8
{
	/** Out of range with nothing in the way: no landing at all. */
	Air,

	/** The planet's ground: a flash, sparks, a puff of dust and a scorch. */
	Ground,

	/** A building, a ship, anything with collision that is not a person: a flash and sparks. */
	Cover,

	/** A character or a creature: a flash and sparks. */
	Somebody,
};

/** Its name in a log line. */
SPACEMMOBACKEND_API const TCHAR* LexToString(ESpaceMMOBoltEnd End);

namespace SpaceMMO::ShotEffects
{
	/**
	 * How fast the shot's effects play, 1 normally: SpaceMMO.ShotEffects.Speed, so a playtest picture can catch a
	 * 0.06 s flash. Visual only; the server's shot is untouched.
	 */
	SPACEMMOBACKEND_API float Speed();
}

/**
 * A laser bolt in flight (task 194) and where it lands (task 224): a short, bright streak with a white-hot core from
 * the muzzle to where the shot stopped, then, on anything but open air, a flash; on a surface, sparks; on the ground, a
 * puff of dust and a scorch that cools and fades. Joe chose the bolt over an instant beam, 16 October, and the landing,
 * toned down from its concept, 14 December.
 *
 * Drawn on every client and never replicated: the server multicasts the two ends and what the shot met, and each
 * machine draws its own. Held in system space and placed against the render origin every frame, so a rebase mid-flight
 * cannot strand it. It lives until the last of its landing is gone; at most MaxScorches scorches are kept in a world,
 * the oldest giving way.
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOBoltActor : public AActor
{
	GENERATED_BODY()

public:
	ASpaceMMOBoltActor();

	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Sends it on its way.
	 *
	 * @param EndedOn What the shot stopped on.
	 * @param Normal The surface's, facing out, where it stopped on one; ignored in the air.
	 * @param Up The planet's up there, which the sparks fall against.
	 */
	void Launch(const FSystemCoordinate& Start, const FSystemCoordinate& End, ESpaceMMOBoltEnd EndedOn,
		const FVector& Normal, const FVector& Up);

	/** How fast the streak travels, in metres a second: about a fifth of a second across the rifle's 150 m. */
	static constexpr double SpeedMetresPerSecond = 750.0;

	/** How long the streak is. */
	static constexpr double StreakMetres = 3.0;

	/** How long the flash lasts where it lands, white going orange. */
	static constexpr double FlashSeconds = 0.12;

	/** The longest a spark lives (NS_BoltSparks); the dust's (NS_BoltDust). */
	static constexpr double SparksSeconds = 0.6;
	static constexpr double DustSeconds = 1.1;

	/** A scorch's middle glows for this long, it is whole until ScorchSeconds - ScorchFadeSeconds, then fades out. */
	static constexpr double ScorchGlowSeconds = 1.0;
	static constexpr double ScorchSeconds = 5.0;
	static constexpr double ScorchFadeSeconds = 2.0;

	/** How wide a scorch is. */
	static constexpr double ScorchCentimetres = 40.0;

	/** The most scorches a world keeps: two players firing steadily make about this many in five seconds. */
	static constexpr int32 MaxScorches = 16;

	/** The landing as drawn, for tests: what it met, and whether each part exists now. */
	ESpaceMMOBoltEnd GetEndedOn() const { return EndedOn; }
	bool HasLanded() const { return bLanded; }
	UNiagaraComponent* GetSparks() const { return Sparks; }
	UNiagaraComponent* GetDust() const { return Dust; }
	UDecalComponent* GetScorch() const { return Scorch; }
	bool IsFlashing() const;
	const UStaticMeshComponent* GetFlash() const { return Flash; }

	/** Removes this bolt's scorch now; the cap's way of making room. */
	void EndScorch();

protected:
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Streak;

	/** The white-hot middle of the streak, drawn over it. */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Core;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Flash;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Sparks;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Dust;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Scorch;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScorchLook;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> SparksSystem;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> DustSystem;

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> ScorchMaterial;

private:
	void Place();

	/** The moment it arrives: starts whatever its landing is. */
	void Land(const FVector& EndWorld);

	UNiagaraComponent* Burst(UNiagaraSystem* System, const FVector& EndWorld);

	/** Seconds since it arrived; negative while it is still flying. */
	double SinceLanded() const;

	FSystemCoordinate StartPosition;

	FSystemCoordinate EndPosition;

	FVector SurfaceNormal = FVector::UpVector;

	FVector PlanetUp = FVector::UpVector;

	ESpaceMMOBoltEnd EndedOn = ESpaceMMOBoltEnd::Air;

	double LengthMetres = 0.0;

	double Elapsed = 0.0;

	/** World time the scorch was made, so the cap can find the oldest. */
	double ScorchMadeSeconds = 0.0;

	bool bLaunched = false;

	bool bLanded = false;
};
