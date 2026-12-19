#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOCoordinates.h"

#include "SpaceMMOVentActor.generated.h"

class ASpaceMMOCharacterPawn;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UStaticMeshComponent;
class USpaceMMOCombatComponent;

/**
 * Vent as it looks (task 231): hot air and dust, not a ring of fire, which Joe chose from the mock on 18 December --
 * flames on the ground should mean burning ground, and Vent burns nobody.
 *
 * For FSpaceMMOVent::FlareSeconds the rifle's shroud swells with light, wherever the rifle goes. Then, where its user
 * stands at that moment, the heat goes out along the ground: a hot edge and a ring of dust running out to the blast's
 * reach, the ground lit orange, jets off the shroud and steam after them. Everything is stronger with more heat, but the
 * ring always runs to FSpaceMMOVent::ReachMetres, because that is always how far the blast reaches.
 *
 * Drawn on every client from the server's multicast, and by its owner on the press; never replicated. The flare follows
 * the body; the rest is held in system space, as a bolt's landing is. If they die in the flare there is no blast, here
 * as on the server.
 */
UCLASS()
class SPACEMMOBACKEND_API ASpaceMMOVentActor : public AActor
{
	GENERATED_BODY()

public:
	ASpaceMMOVentActor();

	virtual void Tick(float DeltaSeconds) override;

	/** Starts the flare on somebody's rifle. Heat is what is let go, nothing to one. */
	void Begin(USpaceMMOCombatComponent& Of, float InHeat);

	/** The server refused it: gone, wherever it had got to. */
	void CallOff();

	/** How long after the blast the ring gets to its reach, its hot edge lasts, the ground stays lit, and all is gone. */
	static constexpr double RingSeconds = 0.32;
	static constexpr double EdgeSeconds = 0.4;
	static constexpr double GroundGlowSeconds = 0.45;
	static constexpr double JetGlowSeconds = 0.5;
	static constexpr double GoneSeconds = 1.8;

	/** Where the hot edge is this long after the blast: quick at first, and at the blast's reach by RingSeconds. */
	static double RingMetres(double Seconds);

	/** How bright all of it is for the heat let go, nothing to one: about a third with next to none. */
	static float Strength(const float Heat) { return 0.35f + 0.65f * FMath::Clamp(Heat, 0.0f, 1.0f); }

	/** As drawn, for tests. */
	bool HasBlasted() const { return bBlasted; }
	float GetHeat() const { return Heat; }
	const UStaticMeshComponent* GetFlare() const { return Glow; }
	const UPointLightComponent* GetLight() const { return Light; }
	const UDecalComponent* GetRing() const { return Ring; }
	UNiagaraComponent* GetDust() const { return Dust; }
	const FSystemCoordinate& GetBlastPosition() const { return BlastPosition; }

protected:
	/** The swelling light at the shroud: a white-hot core in a glow in a halo, as the charge's is at the muzzle. */
	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UStaticMeshComponent> Core;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UStaticMeshComponent> Glow;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UStaticMeshComponent> Halo;

	UPROPERTY(VisibleAnywhere, Category = "SpaceMMO|Combat")
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Ring;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingLook;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Dust;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Jets;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Steam;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> DustSystem;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> JetsSystem;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> SteamSystem;

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> RingMaterial;

private:
	/** The shroud's place in the world, or the hands' with no rifle in them; false for no body. */
	bool RiflePlace(FVector& OutWorld) const;

	/** Whether the rifle is drawn to this machine's eyes: not in first person, where nothing hangs in front of them. */
	bool IsRifleSeen() const;

	/** The moment it goes. */
	void Blast();

	UNiagaraComponent* Burst(UNiagaraSystem* System, const FVector& World, const FLinearColor& Tint);

	/** The shroud's light, Share of the way into its swell and Fade of it left. */
	void ShowFlare(double Share, double Fade);

	TWeakObjectPtr<USpaceMMOCombatComponent> Combat;
	TWeakObjectPtr<ASpaceMMOCharacterPawn> Pawn;

	/** Where it went off: the feet, the shroud then, and which way was up. */
	FSystemCoordinate BlastPosition;
	FSystemCoordinate ShroudPosition;
	FVector Up = FVector::UpVector;

	float Heat = 0.0f;

	/** Seconds since the press, on the shot effects' clock. */
	double Elapsed = 0.0;

	bool bBegun = false;
	bool bBlasted = false;
};
