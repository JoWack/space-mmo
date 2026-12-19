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

	/**
	 * The charge others see coming (task 232; Joe, 18 December: "Maybe the rifle glows as it's charging?"): the shroud's
	 * glow builds in its own orange as the Focused beam charges, up to ChargeGlowRising, and at full turns ice blue --
	 * the ring's and the beam's colour at full -- and pulses ChargePulse either way of ChargeGlowFull, ChargePulseHertz
	 * times a second, so a full charge reads as ready, not just bright.
	 */
	constexpr double ChargeGlowRising = 8.0;
	constexpr double ChargeGlowFull = 12.0;
	constexpr double ChargePulse = 0.3;
	constexpr double ChargePulseHertz = 3.0;

	/**
	 * Vent's flare (task 231): the shroud swells from its resting glow to VentGlowFull over the flare, quickest at its
	 * end, and has let go of it VentGoneSeconds' time after the blast. Nothing before the press (negative Seconds).
	 */
	constexpr double VentGlowFull = 22.0;
	constexpr double VentGoneSeconds = 0.12;

	inline double VentGlow(const double Seconds, const double OverSeconds, const double Heat)
	{
		if (Seconds < 0.0 || OverSeconds <= 0.0)
		{
			return 0.0;
		}

		const double Peak = VentGlowFull * (0.4 + 0.6 * FMath::Clamp(Heat, 0.0, 1.0));

		return Seconds < OverSeconds
			? Peak * FMath::Square(Seconds / OverSeconds)
			: Peak * FMath::Exp(-(Seconds - OverSeconds) / VentGoneSeconds);
	}

	/** The shroud's colour at full charge: the ring's ice blue (143, 216, 255), in linear terms. */
	inline FLinearColor ChargeFullColour()
	{
		return FLinearColor(0.27f, 0.69f, 1.0f, 1.0f);
	}

	/** What a charge adds to the shroud's glow, Seconds into it; nothing for no charge (negative). */
	inline double ChargeGlow(const double Charge, const double Seconds)
	{
		if (Charge < 0.0)
		{
			return 0.0;
		}

		if (Charge >= 1.0)
		{
			return ChargeGlowFull * (1.0 + ChargePulse * FMath::Sin(2.0 * UE_DOUBLE_PI * ChargePulseHertz * Seconds));
		}

		return ChargeGlowRising * Charge;
	}

	/**
	 * The charge's light at the muzzle (task 232), the end every target faces: the shroud's glow is behind the muzzle
	 * and the hands from the front, and at 12 m half and full charge were the same picture. Joe chose it from a mock
	 * painted on those pictures (18 December, "build it with the dimmed version"). A core, a glow round it and a faint
	 * halo round that, nested spheres in the prototyping kit's glow, growing with the charge in the shroud's orange,
	 * with motes drawn in to it; at full the motes stop, it grows a little, turns ice and pulses with the shroud.
	 * Its owner sees it dimmed -- the glow and halo half the size and half as strong, the core half as bright --
	 * because from behind the shoulder the whole light covers the target beside the crosshair, and the ring already
	 * tells the shooter the charge. The mock had a quarter, but it painted over the rifle, which from behind hides
	 * the core: at a quarter the playtest showed only a white rim, at twice that a small light like the mock's. Sizes are diameters in centimetres; colours are the glow's, linear, the alpha its
	 * opacity.
	 *
	 * <para>
	 * <strong>Every shell is brighter than the ground behind it, and faint by its opacity, not its colour.</strong> The
	 * glow is see-through: it draws its colour at its opacity over whatever is behind, so a shell dimmer than that
	 * can only darken it. The first build took the mock's numbers, which were screen units, and drew grey discs over
	 * the sand in the playtest's pictures -- 40 % darker inside the halo than out, no colour at all -- with only the
	 * core, at 2 to 8, showing. The exposure is fixed for a 25 lux sun (SpaceMMOWorldSubsystem), which puts sunlit
	 * ground near SunlitGroundGlow; the shroud's 8 to 12 and the bolt's 6 were sized against the same scene.
	 * </para>
	 */
	struct FChargeMuzzle
	{
		double CoreCentimetres = 0.0;
		FLinearColor Core = FLinearColor::Transparent;
		double GlowCentimetres = 0.0;
		FLinearColor Glow = FLinearColor::Transparent;
		double HaloCentimetres = 0.0;
		FLinearColor Halo = FLinearColor::Transparent;
		bool bMotes = false;
	};

	/** The shroud's own orange, MI_LaserRifle's GlowColour: the light's colour while it rises. */
	inline FLinearColor ChargeRisingColour()
	{
		return FLinearColor(1.0f, 0.32f, 0.06f, 1.0f);
	}

	/** Sunlit ground in the glow's units at the game's exposure: about 30 lux on sand, over pi. An estimate; the
	 * playtest's pictures are the measurement, the halo brighter than the sand round it. */
	constexpr double SunlitGroundGlow = 5.0;

	constexpr double ChargeMuzzleOwnerSize = 0.5;
	constexpr double ChargeMuzzleOwnerGlow = 0.5;
	constexpr double ChargeMuzzleOwnerCore = 0.5;

	/** Motes: how many, how far out they start, how long each takes to come in, and their size. */
	constexpr int32 ChargeMotes = 6;
	constexpr double ChargeMoteFromCentimetres = 30.0;
	constexpr double ChargeMoteSeconds = 0.35;
	constexpr double ChargeMoteCentimetres = 1.5;

	/** The light at the muzzle for a charge, Seconds into it on the shroud's clock; none (all zero) for no charge. */
	inline FChargeMuzzle ChargeMuzzle(const double Charge, const double Seconds, const bool bOwner)
	{
		FChargeMuzzle Out;

		if (Charge < 0.0)
		{
			return Out;
		}

		const bool bFull = Charge >= 1.0;
		const double C = FMath::Min(Charge, 1.0);
		const FLinearColor Colour = bFull ? ChargeFullColour() : ChargeRisingColour();
		const double Pulse = bFull ? 1.0 + ChargePulse * FMath::Sin(2.0 * UE_DOUBLE_PI * ChargePulseHertz * Seconds) : 1.0;
		const double Size = bOwner ? ChargeMuzzleOwnerSize : 1.0;
		// Dimmed by opacity: a shell made darker than the ground would turn grey, as the first build's did.
		const double Dim = bOwner ? ChargeMuzzleOwnerGlow : 1.0;
		const auto Lit = [](const FLinearColor& In, const double Bright, const double Alpha)
		{
			return FLinearColor(static_cast<float>(In.R * Bright), static_cast<float>(In.G * Bright),
				static_cast<float>(In.B * Bright), static_cast<float>(Alpha));
		};

		// The core white-hot, a third of the way to the colour: the mock's, and the bolt's core over its sheath.
		const FLinearColor CoreColour = FLinearColor::White * 0.65f + Colour * 0.35f;
		const double Spread = 5.0 + 12.0 * C + (bFull ? 3.0 : 0.0);

		Out.CoreCentimetres = 3.0 + 5.0 * C + (bFull ? 1.0 : 0.0);
		Out.Core = Lit(CoreColour, (14.0 + 10.0 * C) * Pulse * (bOwner ? ChargeMuzzleOwnerCore : 1.0), 1.0);
		Out.GlowCentimetres = 2.0 * Spread * Size;
		Out.Glow = Lit(Colour, (15.0 + 25.0 * C) * Pulse, 0.2 * Dim);
		Out.HaloCentimetres = 4.0 * Spread * Size;
		Out.Halo = Lit(Colour, (12.0 + 18.0 * C) * Pulse, 0.06 * Dim);
		Out.bMotes = !bFull;

		return Out;
	}

	/**
	 * Where a mote is, across the barrel from the muzzle in centimetres (X right, Y up), and how faint (its alpha, 0
	 * to 1): each comes in from ChargeMoteFromCentimetres over ChargeMoteSeconds, curling as it comes, the six spread
	 * evenly round and through the trip.
	 */
	inline FVector3d ChargeMote(const int32 Index, const double Seconds, const bool bOwner)
	{
		const double Phase = FMath::Frac(Seconds / ChargeMoteSeconds + static_cast<double>(Index) / ChargeMotes);
		const double Out = ChargeMoteFromCentimetres * (1.0 - Phase) * (bOwner ? ChargeMuzzleOwnerSize : 1.0);
		const double Angle = 2.0 * UE_DOUBLE_PI * Index / ChargeMotes + 1.2 * Phase;

		return FVector3d(Out * FMath::Cos(Angle), Out * FMath::Sin(Angle), FMath::Min(1.0, 3.0 * Phase));
	}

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
	 * Whether a rifle is up, given the owner's last draw-or-stow choice (Z, task 230) and the last shot:
	 * drawn by choice, it stays up until stowed; otherwise a shot since that choice brings it up for HolsterAfterSeconds. Seconds are since each happened, negative for never. Stowing puts away a rifle a shot drew.
	 */
	inline bool IsUp(const bool bChosenDrawn, const double SinceChoice, const double SinceShot)
	{
		if (bChosenDrawn)
		{
			return true;
		}

		const bool bShotSinceChoice = SinceChoice < 0.0 || (SinceShot >= 0.0 && SinceShot < SinceChoice);

		return bShotSinceChoice && IsDrawn(SinceShot);
	}

	/**
	 * Sprinting lowers the rifle (Joe, 15 December: "lower the rifle when sprinting"): above this many times the walk
	 * speed the body runs facing where it goes, on the locomotion's legs, the rifle held pointing down. Read from the
	 * ground speed, which every machine has, so another player's copy lowers with them; the sprint's ground acceleration
	 * takes it past this in a twentieth of a second.
	 */
	constexpr double SprintPaceOfWalk = 1.08;

	/** How far below level the barrel points while lowered, and how long it takes to go down and come back up. */
	constexpr double LoweredAimDegrees = -50.0;
	constexpr double LoweredSeconds = 0.2;

	/** Whether a body moving at GroundCentimetres sprints, for a walk speed of WalkCentimetres. */
	inline bool IsSprintPace(const double GroundCentimetres, const double WalkCentimetres)
	{
		return GroundCentimetres > WalkCentimetres * SprintPaceOfWalk;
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
	 * Task 224 piece 1b: the legs while the rifle is up, Epic's rifle walk and jog in eight directions each, each gait a
	 * blend space by direction against the aim, played at the rate that carries the body at its speed. Built by
	 * SpaceMMOBuildRifle. The speeds the clips carry the Humanoid man at, measured off his body (SpaceMMO.Strafe.Clips):
	 * the walks 283-287 cm/s, the jogs 566-588.
	 *
	 * Not one blend space by speed as well, which was tried first: synced by their steps, a walk and a jog mixed take the
	 * cadence of whichever weighs more, and the feet slid 21% slow to 10% fast between them, where the Martian and the
	 * elf run.
	 */
	inline const TCHAR* StrafeWalkSpace = TEXT("/Game/Characters/Shared/Rifle/BS_Rifle_Walk.BS_Rifle_Walk");
	inline const TCHAR* StrafeJogSpace = TEXT("/Game/Characters/Shared/Rifle/BS_Rifle_Jog.BS_Rifle_Jog");
	constexpr double StrafeWalkSpeed = 285.0;
	constexpr double StrafeJogSpeed = 580.0;

	/** Between these speeds on the Humanoid man's stride the walk gives way to the jog: round their geometric mean. */
	constexpr double StrafeGaitLow = 380.0;
	constexpr double StrafeGaitHigh = 440.0;

	/** How long the legs take to go from the strafe to the jump and back, as the feet leave and meet the ground. */
	constexpr double StrafeGroundSeconds = 0.12;

	/**
	 * Standing, the legs are the locomotion's idle; moving, the strafe's. Between these ground speeds, cm/s, one gives way
	 * to the other. The strafe has no idle of its own: blended with a walk, the rifle idle's wide stance turned the planted
	 * foot 10-45 degrees off its line at a walking pace. Below its own speed the walk is played slower instead.
	 */
	constexpr double StrafeStillSpeed = 20.0;
	constexpr double StrafeMovingSpeed = 100.0;

	/** How much of the strafe is the jog's, at StrafeInputSpeed: 0 a walk, 1 a jog. */
	inline double StrafeGait(const double InputSpeed)
	{
		return FMath::Clamp((InputSpeed - StrafeGaitLow) / (StrafeGaitHigh - StrafeGaitLow), 0.0, 1.0);
	}

	/** The rate a gait whose clips carry the Humanoid man at ClipSpeed is played at, for StrafeInputSpeed. */
	inline double StrafeRate(const double InputSpeed, const double ClipSpeed)
	{
		return InputSpeed / ClipSpeed;
	}

	/** How much of the legs are the strafe's for the rifle's raise, the feet's hold on the ground and the ground speed. */
	inline double StrafeWeight(const double Raise, const double OnGround, const double GroundCentimetres)
	{
		return Raise * OnGround
			* FMath::Clamp((GroundCentimetres - StrafeStillSpeed) / (StrafeMovingSpeed - StrafeStillSpeed), 0.0, 1.0);
	}

	/**
	 * The strafe's speed for a body moving at GroundCentimetres: the speed the Humanoid man would have to move for the
	 * clips to carry him as they carry this body. A Martian's longer stride carries him 1.34 times as far a cycle, so at
	 * 6 m/s he plays what the Humanoid plays at 4.5.
	 */
	inline double StrafeInputSpeed(const double GroundCentimetres, const double StrideScale)
	{
		return StrideScale > UE_DOUBLE_SMALL_NUMBER ? GroundCentimetres / StrideScale : GroundCentimetres;
	}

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
