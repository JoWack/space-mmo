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
 * The Focused beam (task 232) is drawn by the same actor: not flying but there at once from the muzzle to the end, its
 * width following the charge, orange, and white round ice blue at a full charge -- the colour the crosshair's ring turns
 * then, so the shooter and whoever is hit can both tell the charge that pierces. Joe chose that look, "ice at full", from
 * the mock on 17 December. Where it went through somebody, a smaller flash and sparks come out of their far side.
 *
 * Disruptor bolt (task 231) flies as the bolt does, in ice, with arcs round it, and bursts in arcs where it lands. Joe
 * chose ice over violet on 18 December.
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

	/**
	 * The heavy attack's beam instead of a bolt (task 232).
	 *
	 * @param Charge Nothing to one; one is the full charge, drawn in ice.
	 * @param Through Where it went into anybody it pierced, on the way to End.
	 */
	void LaunchBeam(const FSystemCoordinate& Start, const FSystemCoordinate& End, ESpaceMMOBoltEnd EndedOn,
		const FVector& Normal, const FVector& Up, float Charge, const TArray<FSystemCoordinate>& Through);

	/** Disruptor bolt (task 231): a bolt in ice, with arcs round it and out of its landing. */
	void LaunchDisruptor(const FSystemCoordinate& Start, const FSystemCoordinate& End, ESpaceMMOBoltEnd EndedOn,
		const FVector& Normal, const FVector& Up);

	/**
	 * A shot's look in one byte, for the multicast: 0 a bolt, 1 a Disruptor bolt, otherwise the beam, its charge in the
	 * rest. A full charge comes back as exactly one, as the ice depends on it.
	 */
	static uint8 PackLook(bool bBeam, double Charge);
	static constexpr uint8 DisruptorLook = 1;
	static bool IsBeamLook(uint8 Look) { return Look > DisruptorLook; }
	static float BeamChargeOf(uint8 Look);

	/** The beam is bright this long, thins and fades by BeamGoneSeconds, and leaves a faint thread till BeamThreadSeconds. */
	static constexpr double BeamBrightSeconds = 0.06;
	static constexpr double BeamGoneSeconds = 0.3;
	static constexpr double BeamThreadSeconds = 0.5;

	/** A Disruptor bolt's landing: how long its light and arcs last, how many there are, how far they go, how often they jump. */
	static constexpr double ShockSeconds = 0.3;
	static constexpr int32 ShockArcs = 7;
	static constexpr double ShockArcCentimetres = 55.0;
	static constexpr double ShockJumpsPerSecond = 25.0;

	/** Its glow across, and its white core's, at no charge and at full: 8 to 18 cm round 2 to 4. */
	static double BeamSheathCentimetres(float Charge) { return 8.0 + 10.0 * FMath::Clamp(Charge, 0.0f, 1.0f); }
	static double BeamCoreCentimetres(float Charge) { return 2.0 + 2.0 * FMath::Clamp(Charge, 0.0f, 1.0f); }

	/**
	 * How far past where it went into somebody its exit burst is: about a body's depth. The trace knows where a shot
	 * went in, not where it came out; this is a picture of the far side, not a measurement of it.
	 */
	static constexpr double ExitDepthCentimetres = 30.0;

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

	/** The beam as drawn, for tests: whether it is one, its charge and colour, its two parts, and its exit flashes. */
	bool IsBeam() const { return BeamCharge >= 0.0f; }
	float GetBeamCharge() const { return BeamCharge; }
	FLinearColor GetShotColour() const;
	const UStaticMeshComponent* GetStreak() const { return Streak; }
	const UStaticMeshComponent* GetCore() const { return Core; }
	const UStaticMeshComponent* GetInner() const { return Inner; }
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetExitFlashes() const { return ExitFlashes; }
	const TArray<TObjectPtr<UNiagaraComponent>>& GetExitSparks() const { return ExitSparks; }

	/** Whether it is a Disruptor bolt, and its arcs as drawn. */
	bool IsDisruptor() const { return bDisruptor; }
	const class USpaceMMOShockArcs* GetArcs() const { return Arcs; }

	/** Removes this bolt's scorch now; the cap's way of making room. */
	void EndScorch();

protected:
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Streak;

	/** The white-hot middle of the streak, drawn over it. */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Core;

	/**
	 * A beam's brighter inner glow, half its width, so its edge falls off in steps: the glow alone, one opacity right
	 * across, drew close up as a flat tube with hard edges (the first playtest picture from beside it, 17 December).
	 */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Inner;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<class UStaticMeshComponent> Flash;

	/** A Disruptor bolt's only. */
	UPROPERTY(Transient)
	TObjectPtr<class USpaceMMOShockArcs> Arcs;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Sparks;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Dust;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Scorch;

	/** Out of the far side of anybody the beam went through. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ExitFlashes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> ExitSparks;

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

	/** The moment it arrives: starts whatever its landing is, and a beam's exits. */
	void Land(const FVector& EndWorld, const FVector& Direction);

	UNiagaraComponent* Burst(UNiagaraSystem* System, const FVector& EndWorld, const FVector& Facing);

	/** The beam's two parts, from the muzzle to the end, as bright and as wide as this moment of it. */
	void PlaceBeam(const FVector& Direction);

	/** How long the flash where it lands lasts: a bolt's, longer with a beam's charge. */
	double FlashLifeSeconds() const;

	/** The landing flash's largest size across. */
	double FlashSizeCentimetres() const;

	/** Where it came out of each one it went through, in system space. */
	TArray<FSystemCoordinate> ExitPositions;

	/** A Disruptor bolt's arcs: round it as it flies, from Tail to Travelled metres along; out of the landing after. */
	void DrawArcs(const FVector& Start, const FVector& End, double Tail, double Travelled);

	bool bDisruptor = false;

	/** Negative for a bolt; the charge for a beam. */
	float BeamCharge = -1.0f;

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
