#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORifle.h"
#include "SpaceMMOWalkModel.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 224 piece 1b: the legs while the rifle is up. With the body turned to the aim, a sidestep played the forward
 * walk cycle moving sideways. The rifle's own walk and jog, eight directions each, now play by direction against the
 * aim, each at the rate that carries the body at its speed.
 *
 * Measured off the pose each body draws, as SpaceMMO.Character.EachRaceSprintsOnItsOwnFeet does it: a planted foot
 * slides across the body's own space at the body's speed, the opposite way.
 */
namespace SpaceMMOStrafeTests
{
	// Drawn at 120 frames a second, as a client draws, and as the sprint is measured.
	constexpr float TickSeconds = 1.0f / 120.0f;

	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOStrafeTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FScopedWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};

	const ASpaceMMOPlanetActor* PlanetOf(UWorld& World)
	{
		const ASpaceMMOPlanetActor* Planet = nullptr;

		for (TActorIterator<ASpaceMMOPlanetActor> It(&World); It; ++It)
		{
			Planet = *It;
		}

		return Planet;
	}

	/** The balls of both feet over a stretch, in the body's own space as drawn, centimetres. */
	struct FFeet
	{
		TArray<FVector> Left;
		TArray<FVector> Right;
		double Scale = 1.0;

		void Record(const USkeletalMeshComponent& Mesh)
		{
			Scale = Mesh.GetComponentScale().X;
			Left.Add(Mesh.GetBoneTransform(Mesh.GetBoneIndex(TEXT("ball_l")), FTransform::Identity).GetLocation());
			Right.Add(Mesh.GetBoneTransform(Mesh.GetBoneIndex(TEXT("ball_r")), FTransform::Identity).GetLocation());
		}

		/**
		 * How a planted foot moves across the ground, centimetres a second in the body's space: the median, across and fore
		 * and aft each, of the steps between frames with the ball within 2.5 cm of the lowest it gets. Also how many such
		 * steps. Each axis's own median: the step of median length alone came out 16-45 degrees off on a walk whose feet
		 * pivot a little as they roll.
		 */
		TPair<FVector2D, int32> PlantedSlide() const
		{
			TArray<double> Across;
			TArray<double> Ahead;

			for (const TArray<FVector>* Track : {&Left, &Right})
			{
				double Lowest = TNumericLimits<double>::Max();

				for (const FVector& At : *Track)
				{
					Lowest = FMath::Min(Lowest, At.Z);
				}

				for (int32 Index = 1; Index < Track->Num(); ++Index)
				{
					const FVector& Before = (*Track)[Index - 1];
					const FVector& Now = (*Track)[Index];

					if (Before.Z - Lowest < 2.5 && Now.Z - Lowest < 2.5)
					{
						Across.Add((Now.X - Before.X) * Scale / TickSeconds);
						Ahead.Add((Now.Y - Before.Y) * Scale / TickSeconds);
					}
				}
			}

			if (Across.IsEmpty())
			{
				return {FVector2D::ZeroVector, 0};
			}

			Across.Sort();
			Ahead.Sort();

			return {FVector2D(Across[Across.Num() / 2], Ahead[Ahead.Num() / 2]), Across.Num()};
		}
	};

	/** Degrees from the body's forward (+Y in its own space) to Way, clockwise seen from above: right (-X) is +90. */
	double Bearing(const FVector2D& Way)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(-Way.X, Way.Y));
	}

	/** Spawns a body of this race carrying the rifle, as the server hands it one; bCopy, as another player's copy. */
	ASpaceMMOCharacterPawn* Spawn(UWorld& World, const ASpaceMMOPlanetActor& Planet, const int32 Race, const bool bCopy)
	{
		ASpaceMMOCharacterPawn* const Pawn = World.SpawnActorDeferred<ASpaceMMOCharacterPawn>(ASpaceMMOCharacterPawn::StaticClass(),
			FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

		if (Pawn == nullptr)
		{
			return nullptr;
		}

		if (bCopy)
		{
			Pawn->SetRole(ROLE_SimulatedProxy);
		}

		Pawn->FinishSpawning(FTransform::Identity);

		USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Pawn, TEXT("Combat"));
		Combat->RegisterComponent();
		FindFProperty<FStrProperty>(USpaceMMOCombatComponent::StaticClass(), TEXT("HeldWeaponKey"))
			->SetPropertyValue_InContainer(Combat, FString(TEXT("laser_rifle")));

		// Begun by hand: a world with no game mode begins play for nobody.
		Pawn->DispatchBeginPlay();

		if (!bCopy)
		{
			Pawn->SetBodyRace(Race);
			Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(
				Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), FVector(0.3, 1.0, 0.2).GetSafeNormal()));
		}

		return Pawn;
	}

	/** A client's input reaching the server: the RPC itself, run as the net driver runs it. */
	void Send(ASpaceMMOCharacterPawn& Walker, const FWalkInput& Input)
	{
		FWalkInput Parameters = Input;
		Walker.ProcessEvent(Walker.FindFunctionChecked(TEXT("ServerSendWalkInput")), &Parameters);
	}

	/** Replication reaching another client's copy: the property written whole, then its notify, as the engine does. */
	void Replicate(const ASpaceMMOCharacterPawn& From, ASpaceMMOCharacterPawn& To, const TCHAR* Property, const TCHAR* Notify)
	{
		FindFProperty<FProperty>(ASpaceMMOCharacterPawn::StaticClass(), Property)->CopyCompleteValue_InContainer(&To, &From);

		if (Notify != nullptr)
		{
			To.ProcessEvent(To.FindFunctionChecked(Notify), nullptr);
		}
	}

	/** What one stretch of moving with the rifle up measured on one body, all in its own space as drawn. */
	struct FStep
	{
		/** How the body moved across the ground, cm/s. */
		FVector2D Moved = FVector2D::ZeroVector;

		/** How a planted foot moved under it, cm/s, and from how many frames. */
		FVector2D Slide = FVector2D::ZeroVector;
		int32 Planted = 0;

		double Raise = 0.0;

		/** How far the rifle is lowered for a sprint, and how much of the legs are the strafe's, at the end. */
		double Lowered = 0.0;
		double StrafeAlpha = 0.0;

		/** How far above the body's level the barrel points, degrees, as drawn at the end. */
		double BarrelPitch = 0.0;

		/** How far the planted foot is from keeping up with the body: zero when it slides back exactly as the body goes. */
		double Miss() const { return (Slide + Moved).Size(); }
	};

	/** One body ticked as its machine ticks it, and what it measured. */
	struct FBody
	{
		ASpaceMMOCharacterPawn* Pawn = nullptr;
		USpaceMMOHeldWeapon* Rifle = nullptr;
		FFeet Feet;
		FVector Travel = FVector::ZeroVector;

		explicit FBody(ASpaceMMOCharacterPawn* InPawn)
			: Pawn(InPawn), Rifle(InPawn != nullptr ? InPawn->FindComponentByClass<USpaceMMOHeldWeapon>() : nullptr)
		{
		}

		bool IsValid() const { return Rifle != nullptr && Pawn->GetBodyMesh() != nullptr; }

		void Tick(const bool bMeasure)
		{
			USkeletalMeshComponent* const Mesh = Pawn->GetBodyMesh();
			const FVector Before = Pawn->GetActorLocation();

			Pawn->Tick(TickSeconds);
			Rifle->TickComponent(TickSeconds, LEVELTICK_All, nullptr);
			Mesh->TickAnimation(TickSeconds, false);
			Mesh->RefreshBoneTransforms();

			if (bMeasure)
			{
				// Into the body's own space, as the feet are read: its facing is drawn, the pawn's is not.
				Travel += Mesh->GetComponentTransform().InverseTransformVectorNoScale(Pawn->GetActorLocation() - Before);
				Feet.Record(*Mesh);
			}
		}

		FStep Measured(const int32 Frames) const
		{
			const TPair<FVector2D, int32> Slide = Feet.PlantedSlide();
			FStep Out;

			Out.Moved = FVector2D(Travel) / (Frames * TickSeconds);
			Out.Slide = Slide.Key;
			Out.Planted = Slide.Value;
			Out.Raise = Rifle->GetRaise();
			Out.Lowered = Rifle->GetLowered();

			const FVector Barrel = Pawn->GetBodyMesh()->GetComponentTransform().InverseTransformVectorNoScale(
				Rifle->GetComponentTransform().GetUnitAxis(EAxis::X));
			Out.BarrelPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Barrel.Z, -1.0, 1.0)));

			if (const USpaceMMOBodyAnimInstance* const Anim = Cast<USpaceMMOBodyAnimInstance>(Pawn->GetBodyMesh()->GetAnimInstance()))
			{
				Out.StrafeAlpha = Anim->StrafeAlpha;
			}

			return Out;
		}
	};

	/**
	 * The walker with its rifle up, the stick held at Move, for two seconds and then measured for a second and a half; and
	 * another player's copy of it, handed the walker's replicated state each frame. Each saw the rifle fire, as the bolt
	 * tells every machine, so each has it in the hands.
	 */
	TPair<FStep, FStep> Strafe(UWorld& World, ASpaceMMOCharacterPawn& WalkerPawn, ASpaceMMOCharacterPawn& CopyPawn,
		const FVector2D& Move, const bool bSprint)
	{
		FBody Walker(&WalkerPawn);
		FBody Copy(&CopyPawn);

		if (!Walker.IsValid() || !Copy.IsValid())
		{
			return {};
		}

		Walker.Rifle->Fired();
		Copy.Rifle->Fired();

		FWalkInput Input;
		Input.Move = Move;
		Input.bSprint = bSprint;

		const int32 Warmup = FMath::RoundToInt32(2.0f / TickSeconds);
		const int32 Window = FMath::RoundToInt32(1.5f / TickSeconds);

		for (int32 Frame = 0; Frame < Warmup + Window; ++Frame)
		{
			World.TimeSeconds += TickSeconds;
			World.RealTimeSeconds += TickSeconds;
			Send(WalkerPawn, Input);
			Walker.Tick(Frame >= Warmup);
			Replicate(WalkerPawn, CopyPawn, TEXT("NetState"), nullptr);
			Copy.Tick(Frame >= Warmup);
		}

		return {Walker.Measured(Window), Copy.Measured(Window)};
	}

	const TCHAR* const Gaits[] = {TEXT("Walk"), TEXT("Jog")};

	/** Each clip's direction by name, and its bearing: as SpaceMMOBuildRifle places them in the gaits' blend spaces. */
	struct FWay
	{
		const TCHAR* Name;
		double Bearing;
	};

	const FWay Ways[] = {
		{TEXT("Fwd"), 0.0}, {TEXT("Fwd_Right"), 45.0}, {TEXT("Right"), 90.0}, {TEXT("Bwd_Right"), 135.0}, {TEXT("Bwd"), 180.0},
		{TEXT("Bwd_Left"), -135.0}, {TEXT("Left"), -90.0}, {TEXT("Fwd_Left"), -45.0},
	};

	UAnimSequence* Clip(const TCHAR* Gait, const TCHAR* Way)
	{
		const FString Name = FString::Printf(TEXT("MF_Rifle_%s_%s"), Gait, Way);

		return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Characters/Shared/Rifle/%s.%s"), *Name, *Name));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOStrafeClipsTest,
	"SpaceMMO.Strafe.Clips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * The numbers the strafe is built from, read off the shipped clips on each body: that each clip goes the way its name
 * says, at the speed SpaceMMO::Rifle puts its gait at on the Humanoid man; that each race's RifleStrideScale is how much
 * further the clips carry it; and that every clip has its feet's landings marked, alternating, for the gaits to keep
 * step by.
 */
bool FSpaceMMOStrafeClipsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOStrafeTests;

	const TArray<FSpaceMMOCharacterBody>& Bodies = GetDefault<ASpaceMMOCharacterPawn>()->GetRaceBodies();
	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = PlanetOf(*Scoped.World);

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	// Each clip's speed on the Humanoid man, then each race's against it.
	TMap<FString, double> HumanSpeeds;

	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (const FSpaceMMOCharacterBody& Race : Bodies)
		{
			if ((Race.Race == 0) != (Pass == 0))
			{
				continue;
			}

			ASpaceMMOCharacterPawn* const Pawn = Spawn(*Scoped.World, *Planet, Race.Race, false);
			USkeletalMeshComponent* const Mesh = Pawn != nullptr ? Pawn->GetBodyMesh() : nullptr;

			if (!TestNotNull(*FString::Printf(TEXT("Race %d has a body"), Race.Race), Mesh))
			{
				continue;
			}

			FString Line;
			double RatioSum = 0.0;
			int32 Ratios = 0;

			for (const TCHAR* const Gait : Gaits)
			{
				double GaitSum = 0.0;

				for (const FWay& Way : Ways)
				{
					UAnimSequence* const Sequence = Clip(Gait, Way.Name);
					const FString Name = FString::Printf(TEXT("%s_%s"), Gait, Way.Name);

					if (!TestNotNull(*FString::Printf(TEXT("MF_Rifle_%s is copied"), *Name), Sequence))
					{
						continue;
					}

					Mesh->PlayAnimation(Sequence, true);

					FFeet Feet;
					const int32 Frames = FMath::CeilToInt32(2.0f * Sequence->GetPlayLength() / TickSeconds);

					for (int32 Frame = 0; Frame < Frames; ++Frame)
					{
						Mesh->TickAnimation(TickSeconds, false);
						Mesh->RefreshBoneTransforms();
						Feet.Record(*Mesh);
					}

					// The body goes the other way from its planted foot.
					const FVector2D Carried = -Feet.PlantedSlide().Key;
					const double Speed = Carried.Size();

					Line += FString::Printf(TEXT(" %s %.0f cm/s at %.0f deg;"), *Name, Speed, Bearing(Carried));
					GaitSum += Speed;

					if (Pass == 0)
					{
						HumanSpeeds.Add(Name, Speed);

						TestTrue(*FString::Printf(TEXT("MF_Rifle_%s goes the way it is named: %.0f deg against %.0f"), *Name,
								Bearing(Carried), Way.Bearing),
							FMath::Abs(FRotator::NormalizeAxis(Bearing(Carried) - Way.Bearing)) <= 10.0);

						// Its feet's landings, as SpaceMMOBuildRifle marks them: L and R in turn, at least one of each.
						FString Marks;
						bool bAlternate = Sequence->AuthoredSyncMarkers.Num() >= 2;

						for (int32 Index = 0; Index < Sequence->AuthoredSyncMarkers.Num(); ++Index)
						{
							const FName Marker = Sequence->AuthoredSyncMarkers[Index].MarkerName;

							Marks += FString::Printf(TEXT(" %s@%.2f"), *Marker.ToString(), Sequence->AuthoredSyncMarkers[Index].Time);
							bAlternate &= (Marker == TEXT("L") || Marker == TEXT("R"))
								&& (Index == 0 || Marker != Sequence->AuthoredSyncMarkers[Index - 1].MarkerName);
						}

						TestTrue(*FString::Printf(TEXT("MF_Rifle_%s's landings are marked in turn:%s"), *Name, *Marks), bAlternate);
					}
					else if (const double* const Human = HumanSpeeds.Find(Name))
					{
						RatioSum += Speed / *Human;
						++Ratios;
					}
				}

				if (Pass == 0)
				{
					const double Wanted = FCString::Strcmp(Gait, TEXT("Walk")) == 0 ? SpaceMMO::Rifle::StrafeWalkSpeed
						: SpaceMMO::Rifle::StrafeJogSpeed;
					const double Mean = GaitSum / UE_ARRAY_COUNT(Ways);

					TestTrue(*FString::Printf(TEXT("The Humanoid man's %s clips carry him %.0f cm/s, which the strafe plays them "
							"as: %.0f"), Gait, Mean, Wanted),
						FMath::Abs(Mean - Wanted) <= 0.03 * Wanted);
				}
			}

			AddInfo(FString::Printf(TEXT("Race %d, each rifle clip as its body plays it:%s"), Race.Race, *Line));

			if (Pass == 1 && Ratios > 0)
			{
				const double Measured = RatioSum / Ratios;

				TestTrue(*FString::Printf(TEXT("Race %d's RifleStrideScale %.2f is how much further the clips carry it: %.3f"),
						Race.Race, Race.RifleStrideScale, Measured),
					FMath::Abs(Race.RifleStrideScale - Measured) <= 0.03 * Measured);
			}
			else if (Pass == 0)
			{
				TestEqual(TEXT("The Humanoid man's RifleStrideScale is 1, the measure"), Race.RifleStrideScale, 1.0);
			}

			Pawn->Destroy();
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOStrafeFeetTest,
	"SpaceMMO.Strafe.EachRaceStrafesOnItsFeet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * With the rifle up the body faces the aim whichever way it goes, so a planted foot must slide under it the opposite way
 * to the body, at its speed: forward, sideways, back and between, at a walk, a run and between, and sprinting; on the
 * walker and on another player's copy of it. Before piece 1b the legs played the forward cycle whatever the direction,
 * and a sidestep's planted foot slid backwards while the body went right: 225-855 cm/s off.
 */
bool FSpaceMMOStrafeFeetTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOStrafeTests;

	const TArray<FSpaceMMOCharacterBody>& Bodies = GetDefault<ASpaceMMOCharacterPawn>()->GetRaceBodies();
	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = PlanetOf(*Scoped.World);

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	struct FStick
	{
		const TCHAR* Name;
		FVector2D Way;
	};

	const FStick Sticks[] = {
		{TEXT("forward"), FVector2D(1.0, 0.0)},
		{TEXT("right"), FVector2D(0.0, 1.0)},
		{TEXT("back"), FVector2D(-1.0, 0.0)},
		{TEXT("left"), FVector2D(0.0, -1.0)},
		{TEXT("back and right"), FVector2D(-1.0, 1.0).GetSafeNormal()},
		{TEXT("forward and left"), FVector2D(1.0, -1.0).GetSafeNormal()},
	};

	// The stick at a third is the walk's 2 m/s; all the way, the 6 m/s run. Between, the walk gives way to the jog.
	const double Throttles[] = {1.0 / 3.0, 0.55, 0.75, 1.0};

	for (const FSpaceMMOCharacterBody& Race : Bodies)
	{
		ASpaceMMOCharacterPawn* const Walker = Spawn(*Scoped.World, *Planet, Race.Race, false);
		ASpaceMMOCharacterPawn* const Copy = Spawn(*Scoped.World, *Planet, Race.Race, true);

		if (!TestNotNull(*FString::Printf(TEXT("Race %d has a body"), Race.Race), Walker)
			|| !TestNotNull(*FString::Printf(TEXT("Race %d has a copy"), Race.Race), Copy))
		{
			continue;
		}

		// The server takes the owning client's word for the race (182); the copy gets it by replication.
		Replicate(*Walker, *Copy, TEXT("BodyRace"), TEXT("OnRep_BodyRace"));

		const auto Check = [this, &Race](const FString& What, const FStep& Step)
		{
			const double Speed = Step.Moved.Size();

			AddInfo(FString::Printf(TEXT("Race %d, rifle up, %s: moves %.0f cm/s at %.0f deg, its planted foot slides %.0f cm/s at "
					"%.0f deg (%d frames), %.0f cm/s off; raised %.2f."),
				Race.Race, *What, Speed, Bearing(Step.Moved), Step.Slide.Size(), Bearing(Step.Slide), Step.Planted, Step.Miss(),
				Step.Raise));

			TestTrue(*FString::Printf(TEXT("Race %d's rifle is up, %s"), Race.Race, *What), Step.Raise >= 1.0);
			TestTrue(*FString::Printf(TEXT("Race %d's barrel is near level, %s: %.0f deg"), Race.Race, *What, Step.BarrelPitch),
				FMath::Abs(Step.BarrelPitch) <= 20.0);
			TestTrue(*FString::Printf(TEXT("Race %d's legs are the strafe's, %s"), Race.Race, *What),
				Step.Lowered <= 0.0 && Step.StrafeAlpha >= 0.99);
			TestTrue(*FString::Printf(TEXT("Race %d moves, %s"), Race.Race, *What), Speed > 100.0);
			TestTrue(*FString::Printf(TEXT("Race %d plants a foot, %s"), Race.Race, *What), Step.Planted >= 20);

			// Within 12% of the body's speed, which is direction and speed at once: 7 degrees off is 12%. The worst
			// measured, 10%, is the orc's backward jog, whose stride is 9% shorter than its forward one.
			TestTrue(*FString::Printf(TEXT("Race %d's planted foot keeps up with it, %s: %.0f cm/s off its %.0f"), Race.Race,
					*What, Step.Miss(), Speed),
				Step.Miss() <= 0.12 * Speed);
		};

		for (const double Throttle : Throttles)
		{
			for (const FStick& Stick : Sticks)
			{
				const TPair<FStep, FStep> Steps = Strafe(*Scoped.World, *Walker, *Copy, Stick.Way * Throttle, false);
				const FString What = FString::Printf(TEXT("%s at %.2f"), Stick.Name, Throttle);

				Check(What, Steps.Key);
				Check(What + TEXT(", another player's copy"), Steps.Value);
			}
		}

		// Sprinting lowers the rifle (task 230): the body turns to where it runs, on the locomotion's sprint, the rifle in
		// the hands pointing down. Before, the strafe's jog was played at nearly twice its rate.
		for (const FStick& Stick : {Sticks[1], Sticks[2]})
		{
			const TPair<FStep, FStep> Steps = Strafe(*Scoped.World, *Walker, *Copy, Stick.Way, true);

			for (const TPair<const TCHAR*, const FStep*>& Seen :
				{TPair<const TCHAR*, const FStep*>(TEXT(""), &Steps.Key), TPair<const TCHAR*, const FStep*>(TEXT(", another player's copy"), &Steps.Value)})
			{
				const FStep& Step = *Seen.Value;
				const FString What = FString::Printf(TEXT("%s sprinting%s"), Stick.Name, Seen.Key);
				const double Speed = Step.Moved.Size();

				AddInfo(FString::Printf(TEXT("Race %d, %s: moves %.0f cm/s at %.0f deg of its facing, its planted foot %.0f cm/s off "
						"(%d frames); lowered %.2f, strafe %.2f, the barrel %.0f deg from level."),
					Race.Race, *What, Speed, Bearing(Step.Moved), Step.Miss(), Step.Planted, Step.Lowered, Step.StrafeAlpha,
					Step.BarrelPitch));

				TestTrue(*FString::Printf(TEXT("Race %d sprints, %s"), Race.Race, *What), Speed > 900.0);
				TestTrue(*FString::Printf(TEXT("Race %d's rifle is in the hands, lowered, %s"), Race.Race, *What),
					Step.Raise >= 1.0 && Step.Lowered >= 1.0);
				TestTrue(*FString::Printf(TEXT("Race %d's rifle points at the ground, %s: %.0f deg from level"), Race.Race, *What,
						Step.BarrelPitch),
					Step.BarrelPitch <= -30.0);
				TestTrue(*FString::Printf(TEXT("Race %d's legs are the sprint's, not the strafe's, %s"), Race.Race, *What),
					Step.StrafeAlpha <= 0.0);
				TestTrue(*FString::Printf(TEXT("Race %d faces where it runs, %s: %.0f deg off"), Race.Race, *What, Bearing(Step.Moved)),
					FMath::Abs(Bearing(Step.Moved)) <= 10.0);
				TestTrue(*FString::Printf(TEXT("Race %d's planted foot keeps up with its sprint, %s: %.0f cm/s off its %.0f"),
						Race.Race, *What, Step.Miss(), Speed),
					Step.Planted >= 20 && Step.Miss() <= 0.12 * Speed);
			}
		}

		// Off the sprint, the rifle comes back up and the strafe's legs with it.
		{
			const TPair<FStep, FStep> Steps = Strafe(*Scoped.World, *Walker, *Copy, Sticks[1].Way, false);

			Check(TEXT("right, after sprinting"), Steps.Key);
			Check(TEXT("right, after sprinting, another player's copy"), Steps.Value);
		}

		Walker->Destroy();
		Copy->Destroy();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleDrawnByChoiceTest,
	"SpaceMMO.Rifle.DrawnByChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * Z draws and stows the weapon (task 230), on the walker and on another player's copy handed the server's state: drawn
 * by choice it stays up past the 20 s a shot gives; stowing puts away a rifle a shot drew, on a copy that saw the shot
 * too; a shot after the stow draws it again; and the owner sees its own choice before the server has it.
 */
bool FSpaceMMORifleDrawnByChoiceTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOStrafeTests;

	FScopedWorld Scoped;
	UWorld& World = *Scoped.World;
	const ASpaceMMOPlanetActor* const Planet = PlanetOf(World);

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	ASpaceMMOCharacterPawn* const WalkerPawn = Spawn(World, *Planet, 0, false);
	ASpaceMMOCharacterPawn* const CopyPawn = Spawn(World, *Planet, 0, true);
	FBody Walker(WalkerPawn);
	FBody Copy(CopyPawn);

	if (!TestTrue(TEXT("Both bodies carry the rifle"), WalkerPawn != nullptr && CopyPawn != nullptr && Walker.IsValid() && Copy.IsValid()))
	{
		return false;
	}

	USpaceMMOCombatComponent* const Server = WalkerPawn->FindComponentByClass<USpaceMMOCombatComponent>();
	USpaceMMOCombatComponent* const Seen = CopyPawn->FindComponentByClass<USpaceMMOCombatComponent>();

	// The server's state reaching the copy, as replication writes it.
	const auto Replicate = [Server, Seen]()
	{
		for (const TCHAR* const Name : {TEXT("bDrawnByChoice"), TEXT("DrawChoiceServerSeconds"), TEXT("DrawChoiceSerial"),
				 TEXT("LastShotServerSeconds")})
		{
			FindFProperty<FProperty>(USpaceMMOCombatComponent::StaticClass(), Name)->CopyCompleteValue_InContainer(Seen, Server);
		}
	};

	// A shot the server took, which every machine also saw as a bolt.
	const auto Shoot = [&World, &Walker, &Copy, Server, &Replicate]()
	{
		FindFProperty<FDoubleProperty>(USpaceMMOCombatComponent::StaticClass(), TEXT("LastShotServerSeconds"))
			->SetPropertyValue_InContainer(Server, World.GetTimeSeconds());
		Replicate();
		Walker.Rifle->Fired();
		Copy.Rifle->Fired();
	};

	const auto Run = [&World, &Walker, &Copy](const float Seconds)
	{
		for (int32 Frame = 0; Frame < FMath::RoundToInt32(Seconds / TickSeconds); ++Frame)
		{
			World.TimeSeconds += TickSeconds;
			World.RealTimeSeconds += TickSeconds;
			Walker.Tick(false);
			Copy.Tick(false);
		}
	};

	const auto Expect = [this, &Walker, &Copy](const TCHAR* What, const bool bUp)
	{
		for (const TPair<const TCHAR*, const FBody*>& Body :
			{TPair<const TCHAR*, const FBody*>(TEXT("the walker"), &Walker), TPair<const TCHAR*, const FBody*>(TEXT("the copy"), &Copy)})
		{
			const USpaceMMOHeldWeapon& Rifle = *Body.Value->Rifle;

			TestEqual(*FString::Printf(TEXT("%s: %s's rifle is %s"), What, Body.Key, bUp ? TEXT("up") : TEXT("down")),
				Rifle.IsUp() && Rifle.IsInHands() && Rifle.GetRaise() >= 1.0f, bUp);
			TestEqual(*FString::Printf(TEXT("%s: %s faces the aim only while it is up"), What, Body.Key), Body.Value->Pawn->FacesAim(), bUp);
		}
	};

	Run(0.5f);
	Expect(TEXT("At first"), false);

	Server->ChooseDrawnOnServer(true, 1);
	Replicate();
	Run(0.5f);
	Expect(TEXT("Drawn with Z"), true);

	Run(25.0f);
	Expect(TEXT("Drawn with Z, 25 s on"), true);

	Server->ChooseDrawnOnServer(false, 2);
	Replicate();
	Run(1.0f);
	Expect(TEXT("Stowed with Z"), false);

	Shoot();
	Run(1.0f);
	Expect(TEXT("A shot from the back"), true);

	Server->ChooseDrawnOnServer(false, 3);
	Replicate();
	Run(1.0f);
	Expect(TEXT("Stowed with Z a second after the shot"), false);

	Shoot();
	Run(1.0f);
	Expect(TEXT("A shot after the stow"), true);

	Run(20.0f);
	Expect(TEXT("21 s after that shot"), false);

	// The owner's own choice, before the server has it, and once it has.
	const uint8 Serial = Walker.Rifle->ChooseDrawn(true);
	Run(0.5f);
	TestTrue(TEXT("The owner sees its own draw before the server has it"), Walker.Rifle->IsUp() && Walker.Rifle->IsInHands());
	TestFalse(TEXT("Nobody else does"), Copy.Rifle->IsUp());

	Server->ChooseDrawnOnServer(true, Serial);
	Replicate();
	Run(0.5f);
	Expect(TEXT("Once the server has the draw"), true);

	Walker.Rifle->ChooseDrawn(false);
	Run(0.5f);
	TestFalse(TEXT("The owner sees its own stow while the server still says drawn"), Walker.Rifle->IsUp() || Walker.Rifle->IsInHands());

	WalkerPawn->Destroy();
	CopyPawn->Destroy();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMORifleUpRuleTest,
	"SpaceMMO.Rifle.UpRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** The rule each machine draws by (task 230), case by case. */
bool FSpaceMMORifleUpRuleTest::RunTest(const FString& Parameters)
{
	using SpaceMMO::Rifle::IsUp;

	TestFalse(TEXT("Never drawn, never fired"), IsUp(false, -1.0, -1.0));
	TestTrue(TEXT("Fired 5 s ago, no choice yet"), IsUp(false, -1.0, 5.0));
	TestFalse(TEXT("Fired 21 s ago, no choice yet"), IsUp(false, -1.0, 21.0));
	TestTrue(TEXT("Drawn by choice an hour ago"), IsUp(true, 3600.0, -1.0));
	TestFalse(TEXT("Stowed 1 s after a shot"), IsUp(false, 1.0, 2.0));
	TestTrue(TEXT("Fired 1 s after a stow"), IsUp(false, 2.0, 1.0));

	TestFalse(TEXT("A run is not a sprint"), SpaceMMO::Rifle::IsSprintPace(600.0, 600.0));
	TestTrue(TEXT("A sprint is"), SpaceMMO::Rifle::IsSprintPace(1080.0, 600.0));

	return true;
}

#endif
