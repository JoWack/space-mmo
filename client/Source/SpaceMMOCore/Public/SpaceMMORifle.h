#pragma once

#include "CoreMinimal.h"

/**
 * How a held rifle is drawn (task 224): where it hangs on the body, when it is in the hands, and where its pieces are.
 * Presentation only. The server decides every shot from the body's centre line exactly as before (SpaceMMOShot.h);
 * none of this can change what a shot hits.
 *
 * Every transform below was worked out on 14 December from Epic's own rifle clips (the third person template's, in
 * /Game/Characters/Mannequins/Anims/Rifle) and from SM_LaserRifle's measured sockets, and is recorded in
 * docs/tasks.md task 224 with how. The mannequin faces +Y in its own space, its right side at -X.
 */
namespace SpaceMMO::Rifle
{
	/** Joe, 14 December: "come to the hands on the first shot, then go back after about 20 seconds without firing". */
	constexpr double HolsterAfterSeconds = 20.0;

	/** How long the upper body takes to come up into the aim, and to go back down. */
	constexpr double RaiseSeconds = 0.15;
	constexpr double LowerSeconds = 0.4;

	/** How long a shot's heat flare in the shroud takes to fade, and how bright it starts over the resting glow. */
	constexpr double FlareSeconds = 0.35;
	constexpr double FlareGlow = 10.0;
	constexpr double RestingGlow = 0.6;

	/**
	 * Heat that builds with steady fire (task 224, piece 3), on top of each shot's flare: each shot adds HeatPerShot, up
	 * to 1, and it cools away over HeatCoolSeconds; at 1 the shroud glows HeatGlow brighter. At the rifle's two shots a
	 * second it is full in about three seconds (0.2 a shot took six, SpaceMMO.ShotEffects.Heat measured).
	 */
	constexpr double HeatPerShot = 0.3;
	constexpr double HeatCoolSeconds = 2.5;
	constexpr double HeatGlow = 4.0;

	/** Heat left after cooling for some seconds. */
	inline double CooledHeat(const double Heat, const double Seconds)
	{
		return Heat * FMath::Exp(-FMath::Max(0.0, Seconds) / HeatCoolSeconds);
	}

	/** Heat just after a shot, from what was left of it. */
	inline double HeatAfterShot(const double Left)
	{
		return FMath::Min(1.0, Left + HeatPerShot);
	}

	/**
	 * The muzzle flash: a white-hot core and a four-pointed orange star round the barrel's end, one forward spike, for
	 * MuzzleFlashSeconds; and an orange light there, fading over MuzzleLightSeconds. The light's candela are sized
	 * against the planet's 25 lux sun: about 45 lux on the hands 30 cm away, a faint tint on the ground.
	 */
	constexpr double MuzzleFlashSeconds = 0.06;
	constexpr double MuzzleLightSeconds = 0.1;
	constexpr double MuzzleLightCandela = 4.0;
	constexpr double MuzzleLightRadiusCentimetres = 300.0;

	/** The bone the rifle is held by and the bone it hangs from on the back. */
	inline const FName HandBone(TEXT("hand_r"));
	inline const FName BackBone(TEXT("spine_05"));

	/** SM_LaserRifle's sockets (tools/weapons/rifle_export.py). */
	inline const FName MuzzleSocket(TEXT("Muzzle"));
	inline const FName LeftHandSocket(TEXT("LeftHand"));

	/** Whether a rifle is up, given how long since its last shot. Negative is never. */
	inline bool IsDrawn(const double SecondsSinceShot)
	{
		return SecondsSinceShot >= 0.0 && SecondsSinceShot < HolsterAfterSeconds;
	}

	/**
	 * The rifle in the right hand: its grip (its origin) on the template's HandGrip_R point, turned so the barrel runs
	 * level and straight ahead, sight up, in the pose the game draws: Epic's aiming idle with the aim offset on it, which
	 * holds the hand as the offset's centre pose does, not as the idle alone does. First solved on the idle alone and
	 * measured 14 degrees to the left in the game (SpaceMMO.Rifle.HeldOnEveryBody); re-solved on the hand as drawn.
	 */
	inline FTransform InHand()
	{
		return FTransform(FRotator(-14.72, 177.16, 15.46), FVector(-7.01, 2.05, 0.0));
	}

	/**
	 * The rifle across the back, from spine_05: the grip at the lower right of the back 18 cm behind the spine, the
	 * muzzle rising over the left shoulder to 12 cm above the head, the sight facing out. Worked out on the unarmed
	 * idle (MM_Idle).
	 */
	inline FTransform OnBack()
	{
		return FTransform(FRotator(-30.73, -15.5, 26.82), FVector(-26.94, -11.6, 20.4));
	}

	/**
	 * Where the left hand's bone goes, in the right hand's space, so the left palm lands under the fore-grip: Epic's
	 * clips were made for a shorter rifle, with the palms 28 to 34 cm apart where this one's are 39. Turned with the
	 * rifle when InHand was re-solved, then slid 5 cm back along the barrel, still on the fore-grip, because the human
	 * body's arm stopped 3.4 cm short of it: 37 cm from the right hand's bone, where the human reached 38.6. The IK
	 * node keeps the hand's turn relative to the right hand as the clip has it.
	 */
	inline FVector LeftHandInHand()
	{
		return FVector(-36.07, 8.42, -2.40);
	}

	/**
	 * How the left hand is turned in the right hand's space, for a body that has not had its own measured (task 225):
	 * the Martian's and the elf's, which sat on the fore-grip as the clip left them. Each race's is solved in
	 * SpaceMMO.Rifle.FitsEveryBody and set in RaceBodies, with where its wrist goes.
	 */
	inline FRotator LeftHandTurn()
	{
		return FRotator(-35.0, -165.0, 145.0);
	}

	/** Which model a weapon's item key is drawn as; empty for one that has none yet. */
	inline FString MeshFor(const FString& ItemKey)
	{
		return ItemKey == TEXT("laser_rifle") ? TEXT("/Game/Weapons/LaserRifle/SM_LaserRifle.SM_LaserRifle") : FString();
	}

	/** Epic's clips moved onto the bodies' skeleton by SpaceMMOBuildRifle. */
	inline const TCHAR* FireClip = TEXT("/Game/Characters/Shared/Rifle/MM_Rifle_Fire.MM_Rifle_Fire");

	/**
	 * Epic's aim offset (AO_Rifle) takes its pitch on an unnamed axis, not in degrees, with its up pose at 0.9888 and its
	 * down pose at -0.9799 rather than the ends (read off the asset by SpaceMMOBuildRifle, which fails if they move).
	 * Measured on 14 December by putting this rifle in the right hand of each pose: the centre pose holds the barrel 3.5
	 * degrees below level, the up pose 77.5 above that and the down pose 70.8 below; the aiming idle it is added to holds
	 * it 5 below level.
	 */
	constexpr double AimRestDegrees = -5.0;
	constexpr double AimUpDegrees = 77.5;
	constexpr double AimDownDegrees = 70.8;
	constexpr double AimUpInput = 0.9888;
	constexpr double AimDownInput = -0.9799;

	/** The aim offset's input that points the barrel this far above level. */
	inline double AimOffsetInput(const double PitchDegrees)
	{
		const double FromRest = PitchDegrees - AimRestDegrees;
		const double Input = FromRest >= 0.0 ? FromRest / AimUpDegrees * AimUpInput : FromRest / AimDownDegrees * -AimDownInput;

		return FMath::Clamp(Input, AimDownInput, AimUpInput);
	}

	/** How far above level a direction points, against the local up, in degrees. */
	inline double PitchDegrees(const FVector& Direction, const FVector& Up)
	{
		const FVector Unit = Direction.GetSafeNormal();
		const FVector UpUnit = Up.GetSafeNormal();

		return Unit.IsNearlyZero() || UpUnit.IsNearlyZero()
			? 0.0
			: FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Unit, UpUnit), -1.0, 1.0)));
	}
}
