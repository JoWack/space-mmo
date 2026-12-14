#include "Engine/SkeletalMesh.h"
#include "Internationalization/Regex.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMOShot.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Fighting a creature (task 218): whom it is angry at, when it attacks, when its blows land, and where it can be shot.
 * The brain's part is pure and driven with no world, as task 216's tests are.
 */
namespace SpaceMMOCreatureFightTests
{
	constexpr double Radius = 20'000.0;
	constexpr double Tick = 1.0 / 30.0;

	/** The Rooftop Predator as data/creatures authors it, attack and all. */
	FBackendCreatureKind Kind(const EBackendCreatureTemper Temper = EBackendCreatureTemper::Hostile)
	{
		FBackendCreatureKind Out;
		Out.Key = TEXT("creature_test");
		Out.Asset = TEXT("RooftopPredator");
		Out.Temper = Temper;
		Out.Health = 900;
		Out.WalkMetresPerSecond = 0.8;
		Out.RunMetresPerSecond = 8.0;
		Out.NoticeMetres = 20.0;
		Out.ChaseMetres = 60.0;
		Out.RespawnSeconds = 300;
		Out.AttackClip = TEXT("Rake");
		Out.AttackDamage = 50;
		Out.AttackEverySeconds = 1.4;
		return Out;
	}

	FCreatureZoneShape Zone()
	{
		FCreatureZoneShape Out;
		Out.Centre = FVector(-0.03, 0.0, 1.0).GetSafeNormal();
		Out.RadiusMetres = 120.0;
		return Out;
	}

	FVector East(const double Metres)
	{
		const FVector Centre = Zone().Centre;
		return FCreatureBrain::MoveAlong(Centre, FCreatureBrain::TangentToward(Centre, FVector::ForwardVector), Metres, Radius);
	}

	FCreatureMind StandingAt(const FVector& Where)
	{
		FCreatureMind Mind;
		Mind.Direction = Where;
		Mind.SecondsLeft = 5.0;
		return Mind;
	}
}

/** Whom it is angry at is whoever has hurt it most of those it can see; its kill pays everyone who hurt it, once. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureWoundsKnowWhoHurtItTest, "SpaceMMO.Creature.WoundsKnowWhoHurtIt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureWoundsKnowWhoHurtItTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureFightTests;

	FCreatureWounds Wounds;
	const TArray<FCreatureSighting> Both = {{1, East(5.0)}, {2, East(8.0)}};
	const TArray<FCreatureSighting> OnlyFirst = {{1, East(5.0)}};

	TestEqual(TEXT("Unhurt, it is angry at nobody"), Wounds.Angriest(Both), 0u);

	Wounds.Add(1, 101, TEXT("laser_rifle"), 100);
	Wounds.Add(2, 102, TEXT("laser_pistol"), 60);
	TestEqual(TEXT("100 against 60: the first"), Wounds.Angriest(Both), 1u);

	Wounds.Add(2, 102, TEXT("laser_rifle"), 60);
	TestEqual(TEXT("100 against 120: the second, who has now hurt it most"), Wounds.Angriest(Both), 2u);
	TestEqual(TEXT("unless it cannot see them"), Wounds.Angriest(OnlyFirst), 1u);

	Wounds.Add(1, 101, TEXT("laser_pistol"), 20);
	TestEqual(TEXT("A tie goes to whoever hurt it first"), Wounds.Angriest(Both), 1u);

	const TArray<FBackendFightReportPayee> Payees = Wounds.Payees();

	TestEqual(TEXT("Its kill pays two"), Payees.Num(), 2);
	TestTrue(TEXT("each in the weapon they last hurt it with"),
		Payees.Contains(FBackendFightReportPayee{101, TEXT("laser_pistol")})
		&& Payees.Contains(FBackendFightReportPayee{102, TEXT("laser_rifle")}));

	Wounds.Forget();
	TestEqual(TEXT("Forgotten, it pays nobody"), Wounds.Payees().Num(), 0);

	return true;
}

/** Hurt, it goes for whoever did it: a neutral one fights back, a hostile one comes from beyond its notice. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureHurtGoesForWhoeverDidItTest, "SpaceMMO.Creature.HurtGoesForWhoeverDidIt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureHurtGoesForWhoeverDidItTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureFightTests;

	// 40 m off: twice the Predator's notice.
	const TArray<FCreatureSighting> Shooter = {{7, East(40.0)}};

	for (const EBackendCreatureTemper Temper :
		{EBackendCreatureTemper::Hostile, EBackendCreatureTemper::Neutral, EBackendCreatureTemper::Skittish})
	{
		const TCHAR* const Name = Temper == EBackendCreatureTemper::Hostile ? TEXT("hostile")
			: Temper == EBackendCreatureTemper::Neutral ? TEXT("neutral") : TEXT("skittish");

		FCreatureMind Mind = StandingAt(Zone().Centre);
		FRandomStream Random(218);

		TestEqual(*FString::Printf(TEXT("Unhurt, a %s one ignores somebody 40 m off"), Name),
			static_cast<uint8>(FCreatureBrain::Step(Mind, Zone(), Kind(Temper), Radius, Shooter, {}, Random, Tick)),
			static_cast<uint8>(ECreatureEvent::None));

		Mind.AngryAt = 7;

		TestEqual(*FString::Printf(TEXT("Hurt by them, a %s one is angered"), Name),
			static_cast<uint8>(FCreatureBrain::Step(Mind, Zone(), Kind(Temper), Radius, Shooter, {}, Random, Tick)),
			static_cast<uint8>(ECreatureEvent::Angered));
		TestEqual(*FString::Printf(TEXT("and has them in mind (%s)"), Name), Mind.TargetId, 7u);
		TestTrue(*FString::Printf(TEXT("and goes for them, or runs if it is skittish (%s)"), Name),
			Mind.Mode == (Temper == EBackendCreatureTemper::Skittish ? ECreatureMode::Flee : ECreatureMode::Chase));
	}

	return true;
}

/** Chasing one player, it turns on another who hurts it more; going home, it is angry at nobody. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureTurnsOnWhoeverHurtsItMostTest, "SpaceMMO.Creature.TurnsOnWhoeverHurtsItMost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureTurnsOnWhoeverHurtsItMostTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureFightTests;

	const TArray<FCreatureSighting> Two = {{1, East(10.0)}, {2, East(30.0)}};
	FCreatureMind Mind = StandingAt(Zone().Centre);
	FRandomStream Random(218);

	TestEqual(TEXT("It notices the nearer"),
		static_cast<uint8>(FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, Two, {}, Random, Tick)),
		static_cast<uint8>(ECreatureEvent::Noticed));
	TestEqual(TEXT("player 1"), Mind.TargetId, 1u);

	Mind.AngryAt = 2;

	TestEqual(TEXT("Hurt most by the further, it turns on them"),
		static_cast<uint8>(FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, Two, {}, Random, Tick)),
		static_cast<uint8>(ECreatureEvent::Angered));
	TestEqual(TEXT("player 2"), Mind.TargetId, 2u);

	// Player 1 gone, still chasing the one it is angry at, rather than giving up.
	const TArray<FCreatureSighting> OnlySecond = {{2, East(30.0)}};
	FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, OnlySecond, {}, Random, Tick);
	TestTrue(TEXT("It keeps after them"), Mind.Mode == ECreatureMode::Chase && Mind.TargetId == 2u);

	// Past the leash, it gives up, and anger does not bring it back until it is home.
	Mind.Direction = East(185.0);
	TestEqual(TEXT("Past its leash it gives up"),
		static_cast<uint8>(FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, {{2, East(190.0)}}, {}, Random, Tick)),
		static_cast<uint8>(ECreatureEvent::GaveUp));

	Mind.AngryAt = 2;
	FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, {{2, East(190.0)}}, {}, Random, Tick);
	TestTrue(TEXT("Going home, being angry changes nothing"), Mind.Mode == ECreatureMode::Return);

	return true;
}

/**
 * In reach of its quarry it attacks every AttackEverySeconds, standing still while it does; out of reach, never. A
 * creature with no attack never attacks.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureAttacksInReachTest, "SpaceMMO.Creature.AttacksInReach",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureAttacksInReachTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureFightTests;

	const TArray<FCreatureSighting> Player = {{1, East(15.0)}};
	FCreatureMind Mind = StandingAt(Zone().Centre);
	FRandomStream Random(218);

	int32 Attacks = 0;
	int32 AttacksOutOfReach = 0;
	int32 MovedWhileHeld = 0;
	double FirstAttackSeconds = -1.0;

	for (int32 Frame = 0; Frame < 30 * 20; ++Frame)
	{
		const FVector Before = Mind.Direction;
		const bool bHeld = Mind.SecondsHeld > 0.0;
		const ECreatureEvent Event = FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, Player, {}, Random, Tick);

		MovedWhileHeld += bHeld && FCreatureBrain::GroundMetres(Before, Mind.Direction, Radius) > 1e-6 ? 1 : 0;

		if (Event == ECreatureEvent::Attack)
		{
			++Attacks;
			AttacksOutOfReach += FCreatureBrain::GroundMetres(Mind.Direction, Player[0].Direction, Radius)
				> FCreatureBrain::AttackReachMetres ? 1 : 0;
			FirstAttackSeconds = FirstAttackSeconds < 0.0 ? Frame * Tick : FirstAttackSeconds;

			// What the actor does on the event: stand through Rake's second.
			Mind.SecondsHeld = 1.0;
		}
	}

	// 15 m at 8 m/s is under two seconds; then one every 1.4 s of the 18 left.
	TestTrue(FString::Printf(TEXT("It reaches them and attacks within two seconds (%.2f s)"), FirstAttackSeconds),
		FirstAttackSeconds > 0.0 && FirstAttackSeconds < 2.0);
	TestTrue(FString::Printf(TEXT("then every 1.4 s: %d attacks in 20 s"), Attacks), Attacks >= 12 && Attacks <= 14);
	TestEqual(TEXT("None out of reach"), AttacksOutOfReach, 0);
	TestEqual(TEXT("It stands still through each"), MovedWhileHeld, 0);

	// A player beyond reach, standing still, a creature already beside them: no attack.
	FCreatureMind Far = StandingAt(East(10.0));
	Far.Mode = ECreatureMode::Chase;
	Far.TargetId = 1;
	Far.Gait = ECreatureGait::Still;

	const TArray<FCreatureSighting> JustOut = {{1, East(10.0 + FCreatureBrain::AttackReachMetres + 0.2)}};
	TestTrue(TEXT("A step beyond its reach, it does not attack"),
		FCreatureBrain::Step(Far, Zone(), Kind(), Radius, JustOut, {}, Random, Tick) != ECreatureEvent::Attack);

	FBackendCreatureKind Harmless = Kind();
	Harmless.AttackEverySeconds = 0.0;
	FCreatureMind Beside = StandingAt(East(10.0));
	Beside.Mode = ECreatureMode::Chase;
	Beside.TargetId = 1;

	TestTrue(TEXT("With no attack, it never attacks"),
		FCreatureBrain::Step(Beside, Zone(), Harmless, Radius, {{1, East(11.0)}}, {}, Random, Tick) != ECreatureEvent::Attack);

	return true;
}

/** When each blow lands, and each clip's length, are the numbers the clips were made with. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureClipTimesAreTheAuthoredOnesTest, "SpaceMMO.Creature.ClipTimesAreTheAuthoredOnes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureClipTimesAreTheAuthoredOnesTest::RunTest(const FString& Parameters)
{
	FString Script;

	if (!TestTrue(TEXT("predator_animate.py is there"), FFileHelper::LoadFileToString(Script,
		*FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("tools"), TEXT("creatures"), TEXT("predator_animate.py")))))
	{
		return false;
	}

	// "Rake": (1.0, False, 0.0, {"hit_left": 0.30, "hit_right": 0.55}),
	FRegexMatcher Clips(FRegexPattern(TEXT("\"(\\w+)\": \\(([0-9.]+), (?:True|False), [0-9.]+, \\{([^}]*)\\}\\)")), Script);
	int32 Read = 0;
	int32 Blows = 0;

	while (Clips.FindNext())
	{
		const FString Clip = Clips.GetCaptureGroup(1);
		const double Length = FCString::Atod(*Clips.GetCaptureGroup(2));

		++Read;

		TestTrue(FString::Printf(TEXT("The Predator's %s is %.2f s long, as made (%.2f)"),
			*Clip, ASpaceMMOCreatureActor::ClipSeconds(TEXT("RooftopPredator"), Clip), Length),
			FMath::IsNearlyEqual(ASpaceMMOCreatureActor::ClipSeconds(TEXT("RooftopPredator"), Clip), Length, 1e-6));

		// Every event named hit, in the order authored.
		TArray<double> Authored;
		FRegexMatcher Hits(FRegexPattern(TEXT("\"hit\\w*\": ([0-9.]+)")), Clips.GetCaptureGroup(3));

		while (Hits.FindNext())
		{
			Authored.Add(FCString::Atod(*Hits.GetCaptureGroup(1)));
		}

		const TArray<double> Played = ASpaceMMOCreatureActor::ClipBlowSeconds(TEXT("RooftopPredator"), Clip);
		bool bSame = Played.Num() == Authored.Num();

		for (int32 Each = 0; bSame && Each < Played.Num(); ++Each)
		{
			bSame = FMath::IsNearlyEqual(Played[Each], Authored[Each], 1e-6);
		}

		Blows += Authored.Num();

		TestTrue(FString::Printf(TEXT("The Predator's %s lands %d blows when it was made to (%d)"),
			*Clip, Played.Num(), Authored.Num()), bSame);
	}

	TestTrue(FString::Printf(TEXT("The clips were read (%d)"), Read), Read >= 8);
	TestTrue(FString::Printf(TEXT("and some land blows (%d)"), Blows), Blows >= 3);

	return true;
}

/**
 * Where the Predator can be shot is where it is: the capsule runs from its rump to its head along the imported
 * skeleton, at the height of its body, and no higher than it stands. Measured off the asset, turned as the actor turns
 * it, because a capsule tuned by eye in a table says nothing about the mesh it is meant to cover.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureShotShapeFitsThePredatorTest, "SpaceMMO.Creature.ShotShapeFitsThePredator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureShotShapeFitsThePredatorTest::RunTest(const FString& Parameters)
{
	const USkeletalMesh* const Mesh =
		LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Creatures/RooftopPredator/SK_RooftopPredator.SK_RooftopPredator"));
	FCreatureShotShape Shape;

	if (!TestNotNull(TEXT("SK_RooftopPredator loads"), Mesh)
		|| !TestTrue(TEXT("The Predator has a shape"), ASpaceMMOCreatureActor::ShotShapeOf(TEXT("RooftopPredator"), Shape)))
	{
		return false;
	}

	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();

	const auto Bone = [&Skeleton](const FName Name)
	{
		FTransform Accumulated = FTransform::Identity;

		for (int32 Index = Skeleton.FindBoneIndex(Name); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Accumulated = Accumulated * Skeleton.GetRefBonePose()[Index];
		}

		return Accumulated.GetLocation();
	};

	// Turned as UseMesh turns it, so +X is the way it faces; in metres.
	const FVector Facing = (Bone(TEXT("head")) - Bone(TEXT("tail_06"))).GetSafeNormal2D();
	const FRotator Turn(0.0, -FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X)), 0.0);
	const auto Along = [&Turn](const FVector& Centimetres) { return Turn.RotateVector(Centimetres) / 100.0; };

	const FVector Head = Along(Bone(TEXT("head")));
	const FVector Pelvis = Along(Bone(TEXT("pelvis")));
	const FBox Box = Mesh->GetBounds().GetBox();
	const double Tall = Box.Max.Z / 100.0;

	// Its snout: the furthest forward any of it reaches, turned. The box's corners, since the turn is a quarter.
	double Snout = -TNumericLimits<double>::Max();

	for (const FVector& Corner : {Box.Min, Box.Max, FVector(Box.Min.X, Box.Max.Y, 0.0), FVector(Box.Max.X, Box.Min.Y, 0.0)})
	{
		Snout = FMath::Max(Snout, Along(Corner).X);
	}

	AddInfo(FString::Printf(TEXT("Head bone at %.2f m forward, %.2f up; snout %.2f; pelvis at %.2f forward, %.2f up; %.2f m tall."),
		Head.X, Head.Z, Snout, Pelvis.X, Pelvis.Z, Tall));

	const double Nose = Shape.FrontMetres + Shape.RadiusMetres;
	const double Rump = -(Shape.BackMetres + Shape.RadiusMetres);

	TestTrue(FString::Printf(TEXT("Its front covers the head, up to the snout (%.2f m: head bone %.2f, snout %.2f)"),
		Nose, Head.X, Snout), Nose > Head.X + 0.2 && Nose <= Snout + 0.05);
	TestTrue(FString::Printf(TEXT("Its back reaches the rump, behind the pelvis and short of the tail (%.2f m against %.2f)"),
		Rump, Pelvis.X), Rump <= Pelvis.X - 0.1 && Rump >= Pelvis.X - 0.3);
	TestTrue(FString::Printf(TEXT("Its axis is at the body's height, between the pelvis and the head (%.2f m)"), Shape.HeightMetres),
		Shape.HeightMetres >= FMath::Min(Pelvis.Z, Head.Z) - 0.15 && Shape.HeightMetres <= FMath::Max(Pelvis.Z, Head.Z) + 0.15);
	TestTrue(FString::Printf(TEXT("and no higher than it stands (%.2f m against %.2f)"),
		Shape.HeightMetres + Shape.RadiusMetres, Tall), Shape.HeightMetres + Shape.RadiusMetres <= Tall + 0.05);

	// A ray at chest height from 10 m in front meets it; one a metre over its back does not.
	const FVector Middle(0.0, 0.0, Shape.HeightMetres);
	const FVector Back = Middle - FVector(Shape.BackMetres, 0.0, 0.0);
	const FVector Front = Middle + FVector(Shape.FrontMetres, 0.0, 0.0);
	const FVector From(10.0, 0.0, Shape.HeightMetres);

	TestTrue(TEXT("A shot from the front at its chest meets it"),
		SpaceMMO::Shot::RayMeetsCapsule(FVector(-1.0, 0.0, 0.0), Back - From, Front - From, Shape.RadiusMetres) > 0.0);
	TestTrue(TEXT("one over its back misses"),
		SpaceMMO::Shot::RayMeetsCapsule(FVector(-1.0, 0.0, 0.0), Back - (From + FVector(0, 0, 1.0)),
			Front - (From + FVector(0, 0, 1.0)), Shape.RadiusMetres) < 0.0);

	return true;
}

#endif
