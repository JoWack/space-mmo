#pragma once

#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"

#include "SpaceMMOHeldWeapon.generated.h"

class USpaceMMOCombatComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;

/**
 * The weapon a character carries, drawn (task 224): on the back until it shoots, in the hands while it is fighting,
 * back again 20 s after its last shot (SpaceMMO::Rifle); or drawn and stowed with Z (task 230), and lowered for a
 * sprint. Made by the combat component on every machine that draws
 * anything, never replicated: each machine reads the combat component's replicated weapon and last shot and draws
 * its own. Pushes the body's animation values (USpaceMMOBodyAnimInstance) and turns the body to the aim while up.
 */
UCLASS(ClassGroup = (SpaceMMO))
class SPACEMMOBACKEND_API USpaceMMOHeldWeapon : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	USpaceMMOHeldWeapon();

	virtual void TickComponent(
		float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** A shot, on this machine: up at once whatever the replicated state says yet, the recoil, and the heat flare. */
	void Fired();

	/**
	 * Vent, on this machine (task 231): up at once as for a shot, with no recoil and no flash, and the shroud swelling
	 * till the blast takes its heat. Heat is what is let go, nothing to one. Called off, the glow goes at once.
	 */
	void Vented(double VentedHeat);
	void EndVent() { VentedRealSeconds = -1.0; }

	/** The middle of the shroud, where the heat is, in world space; false with no weapon in the hands. */
	bool ShroudLocation(FVector& OutWorld) const;

	/** Where a bolt leaves, in world space; false with no weapon drawn. */
	bool MuzzleLocation(FVector& OutWorld) const;

	/** Whether it is in the hands now, as drawn on this machine. */
	bool IsInHands() const { return bInHands; }

	/** How far the upper body is into the aim, 0 to 1. */
	float GetRaise() const { return Raise; }

	/** Whether it is up now, drawn or fighting, as this machine sees it: lowered for a sprint still counts. */
	bool IsUp() const { return bUp; }

	/** How far it is lowered for a sprint, 0 to 1 (task 230). */
	float GetLowered() const { return Lowered; }

	/** Whether the rifle is up and pointing where the shot goes: raised, and not lowered for a sprint. */
	bool IsAiming() const { return Raise >= 1.0f && Lowered <= 0.0f; }

	/**
	 * The owner's draw-or-stow choice (Z, task 230), shown here at once rather than a round trip later; the server's
	 * word takes over when it has this choice. Returns the choice's serial, for the server to echo.
	 */
	uint8 ChooseDrawn(bool bDrawn);

	/** Whether the muzzle flash is showing now, and how bright its light is, in candela: for tests. */
	bool IsMuzzleFlashing() const;
	float GetMuzzleLightCandela() const;

	/** The flash's parts, the core first, for measuring what is drawn. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetMuzzleFlashParts() const { return FlashParts; }

	/** The charge's light at the muzzle (task 232): the core, the glow and the halo, then the motes; for measuring. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetChargeMuzzleParts() const { return ChargeParts; }
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetChargeMotes() const { return ChargeMotes; }

	/** The shroud's heat now, 0 to 1, built by steady fire. */
	double GetHeat() const;

protected:
	virtual void BeginPlay() override;

private:
	USpaceMMOCombatComponent* Combat() const;

	/** Shows the model for an item key, or nothing; loads it the first time. */
	void ShowWeapon(const FString& ItemKey);

	/** On the back or in the hand, whichever it should be, if it is not there already. */
	void Hang(bool bHands);

	/** Makes the muzzle flash's star and light the first time this rifle fires. */
	void MakeMuzzleFlash();

	/** Shows the flash and its light as they are this long after the shot, on the shot's clock. */
	void ShowMuzzleFlash(double SinceShot);

	/** Makes the charge's light at the muzzle the first time a charge is seen in the hands. */
	void MakeChargeMuzzle();

	/** Shows the charge's light as SpaceMMO::Rifle::ChargeMuzzle has it, or hides it for no charge (negative). */
	void ShowChargeMuzzle(double Charge, double Seconds, bool bOwner);

	/** Seconds since this machine's last Fired, on the shot effects' clock; negative before any. */
	double SinceOwnShot() const;

	FString ShownKey;

	bool bInHands = false;

	bool bHung = false;

	/** The race it was hung for: a body changed under it is hung again, by that body's measure. */
	int32 HungRace = INDEX_NONE;

	float Raise = 0.0f;

	/** How far the feet are on the ground, 0 to 1 over StrafeGroundSeconds: the strafe legs give way to the jump. */
	float OnGround = 1.0f;

	bool bUp = false;

	/** How far it is lowered for a sprint, 0 to 1 over LoweredSeconds. */
	float Lowered = 0.0f;

	/** This machine's own last choice, made by its player: whether to draw, its serial, and its real seconds. */
	bool bOwnChoiceDrawn = false;
	uint8 OwnChoiceSerial = 0;
	double OwnChoiceRealSeconds = -1.0;

	/** Real seconds of this machine's last Fired, for the flare and for being up before the server says so. */
	double FiredRealSeconds = -1.0;

	/** The same of the last Vented, and how much heat it let go, nothing to one. */
	double VentedRealSeconds = -1.0;
	double VentHeat = 0.0;

	/** Seconds since it, on the shot effects' clock; negative for none. */
	double SinceVent() const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Heat;

	/** The flash's parts hang from this, at the muzzle, turned a random way round the barrel for each shot. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FlashRoot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FlashParts;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> MuzzleLight;

	/** Whether the last shot flashes: only one fired with the rifle all the way up, as only those leave the muzzle. */
	bool bShotFlashes = false;

	/** The heat as it was just after the last shot; it cools from then. */
	double HeatAtShot = 0.0;

	/** The shroud's own glow colour, read off its material, put back whenever a full charge is not showing. */
	FLinearColor RestGlowColour = FLinearColor::Black;

	/** Real seconds this machine last saw a charge held (task 232): it brings the rifle up as a shot does. */
	double ChargeSeenRealSeconds = -1.0;

	/** What the shroud shows of a charge, for saying so when it changes: 0 none, 1 rising, 2 full. */
	int32 ShownCharge = 0;

	/** The charge's light, at the muzzle: the core, glow and halo hang from it, and the motes. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> ChargeRoot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ChargeParts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ChargeMotes;

	/** What the muzzle shows, for saying so when it changes: 0 nothing, 1 to everyone, 2 dimmed for its owner. */
	int32 ShownMuzzleCharge = 0;
};
