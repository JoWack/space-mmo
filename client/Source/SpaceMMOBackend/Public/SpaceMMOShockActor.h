#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SpaceMMOCoordinates.h"

#include "SpaceMMOShockActor.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class USkeletalMeshComponent;
class USpaceMMOCombatComponent;
class USpaceMMOShockArcs;
class UStaticMeshComponent;

/**
 * What a Disruptor bolt leaves on somebody (task 231), as Joe chose it from the mock on 18 December, in ice: arcs crawling
 * over them and along the ground at their feet for as long as they are slowed, fewer as it runs out, with a soft pool of
 * light under them. And, when it stopped a charge, the charge bursting at the muzzle: its orange coming apart in arcs, and
 * smoke.
 *
 * Drawn by each client for itself and never replicated. The slow's is made and kept by what carries the slow, from the
 * end the server sent with it, so one who comes into sight halfway sees what is left; the burst comes with the server's
 * word that they were interrupted.
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOShockActor : public AActor
{
	GENERATED_BODY()

public:
	ASpaceMMOShockActor();

	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Every machine that draws, each frame: puts the arcs on somebody slowed who has none yet. They take themselves off.
	 * Look is whose they are, kept by the caller.
	 */
	static void FollowSlow(AActor& Slowed, USkeletalMeshComponent* Body, TWeakObjectPtr<ASpaceMMOShockActor>& Look);

	/** A charge this full bursting at somebody's muzzle. Null when the rifle is not drawn to this machine's eyes. */
	static ASpaceMMOShockActor* BurstCharge(USpaceMMOCombatComponent& Combat, float Charge);

	/** How often the arcs over a body jump, and how long they are thicker and more of them, as it lands. */
	static constexpr double CrawlJumpsPerSecond = 14.0;
	static constexpr double FreshSeconds = 0.35;

	/** How many arcs over a body with this much of its slow left. */
	static int32 ArcsOver(double SecondsLeft);

	/** The burst: its light and its arcs gone by the first, its smoke by the last. */
	static constexpr double BurstSeconds = 0.22;
	static constexpr double BurstGoneSeconds = 1.5;
	static constexpr double BurstJumpsPerSecond = 25.0;

	/** As drawn, for tests. */
	const USpaceMMOShockArcs* GetArcs() const { return Arcs; }
	const UDecalComponent* GetPool() const { return Pool; }
	const UStaticMeshComponent* GetGlow() const { return Glow; }
	UNiagaraComponent* GetSmoke() const { return Smoke; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<USpaceMMOShockArcs> Arcs;

	/** The bursting charge's light. */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UStaticMeshComponent> Glow;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UStaticMeshComponent> Halo;

	/** The light on the ground under somebody slowed. */
	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Pool;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PoolLook;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Smoke;

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> PoolMaterial;

	UPROPERTY()
	TObjectPtr<class UNiagaraSystem> SmokeSystem;

private:
	void BeginSlow(AActor& Slowed, USkeletalMeshComponent* InBody);
	void BeginBurst(const FVector& MuzzleWorld, const FVector& Up, float InCharge);

	void DrawSlow();
	void DrawBurst();

	/** Whom it is over, and the body its arcs run between the bones of. */
	TWeakObjectPtr<AActor> Over;
	TWeakObjectPtr<USkeletalMeshComponent> Body;

	/** The bones it uses, found once. */
	TArray<FName> Bones;

	/** A burst's place, and how full the charge was; negative for a slow's arcs. */
	FSystemCoordinate BurstPosition;
	float Charge = -1.0f;

	/** Seconds since it began, on the shot effects' clock. */
	double Elapsed = 0.0;
};
