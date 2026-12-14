#include "Misc/AutomationTest.h"
#include "SpaceMMOCreatureBrain.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SpaceMMOCreatureBrainTests
{
	/** The Capital as drawn, in metres. */
	constexpr double Radius = 20'000.0;

	/** The server's rate. */
	constexpr double Tick = 1.0 / 30.0;

	FBackendCreatureKind Kind(const EBackendCreatureTemper Temper = EBackendCreatureTemper::Hostile)
	{
		// The Rooftop Predator's numbers, as data/creatures authors them.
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
		return Out;
	}

	FCreatureZoneShape Zone()
	{
		FCreatureZoneShape Out;
		Out.Centre = FVector(-0.03, 0.0, 1.0).GetSafeNormal();
		Out.RadiusMetres = 120.0;
		return Out;
	}

	/** A point Metres east (+X along the ground) of the zone's centre. */
	FVector East(const double Metres)
	{
		const FVector Centre = Zone().Centre;
		return FCreatureBrain::MoveAlong(Centre, FCreatureBrain::TangentToward(Centre, FVector::ForwardVector), Metres, Radius);
	}

	FCreatureMind StandingAt(const FVector& Where)
	{
		FCreatureMind Mind;
		Mind.Direction = Where;
		Mind.SecondsLeft = 1.0;
		return Mind;
	}

	double Apart(const FVector& A, const FVector& B) { return FCreatureBrain::GroundMetres(A, B, Radius); }
}

/** Measurements on the sphere: what every rule below is built from. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureGroundIsMeasuredTest, "SpaceMMO.Creature.GroundIsMeasured",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureGroundIsMeasuredTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	const FVector Centre = Zone().Centre;

	for (const double Metres : {0.05, 2.5, 120.0, 1'000.0})
	{
		const FVector There = FCreatureBrain::MoveAlong(Centre, FCreatureBrain::TangentToward(Centre, FVector::RightVector), Metres, Radius);

		TestTrue(*FString::Printf(TEXT("%.2f m along the ground measures %.6f m"), Metres, Apart(Centre, There)),
			FMath::IsNearlyEqual(Apart(Centre, There), Metres, 1e-6));
	}

	FRandomStream Random(216);
	double Farthest = 0.0;

	for (int32 Each = 0; Each < 2'000; ++Each)
	{
		Farthest = FMath::Max(Farthest, Apart(Centre, FCreatureBrain::PointInZone(Zone(), Radius, Random)));
	}

	TestTrue(*FString::Printf(TEXT("Every point in the zone is in it, and they reach its edge (%.2f m)"), Farthest),
		Farthest <= 120.0 + 1e-6 && Farthest > 115.0);

	return true;
}

/** Left alone it strolls about its zone at walking pace, stands about between, and never leaves. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureWandersItsZoneTest, "SpaceMMO.Creature.WandersItsZone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureWandersItsZoneTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FCreatureMind Mind = StandingAt(Zone().Centre);
	FRandomStream Random(216);

	double Farthest = 0.0;
	double FastestMetresPerSecond = 0.0;
	int32 Walking = 0;
	int32 Standing = 0;

	for (int32 Frame = 0; Frame < 30 * 60 * 20; ++Frame)
	{
		const FVector Before = Mind.Direction;

		TestTrue(TEXT("Nothing happens with nobody about"),
			FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, {}, {}, Random, Tick) == ECreatureEvent::None);

		Farthest = FMath::Max(Farthest, Apart(Mind.Direction, Zone().Centre));
		FastestMetresPerSecond = FMath::Max(FastestMetresPerSecond, Apart(Before, Mind.Direction) / Tick);
		(Mind.Gait == ECreatureGait::Walk ? Walking : Standing) += Mind.Gait == ECreatureGait::Run ? 0 : 1;

		if (Mind.Gait == ECreatureGait::Run)
		{
			AddError(TEXT("It ran, with nobody about."));
			break;
		}
	}

	TestTrue(*FString::Printf(TEXT("Twenty minutes and it never left its zone (%.1f m from the centre at most)"), Farthest),
		Farthest <= 120.0 + 0.01);
	TestTrue(*FString::Printf(TEXT("It went most of the way out (%.1f m)"), Farthest), Farthest > 60.0);
	TestTrue(*FString::Printf(TEXT("At walking pace (%.3f m/s at most)"), FastestMetresPerSecond), FastestMetresPerSecond <= 0.8 + 1e-6);
	TestTrue(*FString::Printf(TEXT("Both strolling and standing about (%d, %d frames)"), Walking, Standing),
		Walking > 30 * 60 && Standing > 30 * 60);

	return true;
}

/** A hostile one notices a player within 20 m, runs at them, and stands over them at arm's length. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureHostileChasesTest, "SpaceMMO.Creature.HostileChases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureHostileChasesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);

	{
		FCreatureMind Mind = StandingAt(Zone().Centre);
		const FCreatureSighting Far{7, East(21.0)};

		TestTrue(TEXT("21 m away is not near enough to be noticed"),
			FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Far, 1), {}, Random, Tick) == ECreatureEvent::None
			&& Mind.Mode != ECreatureMode::Chase);
	}

	FCreatureMind Mind = StandingAt(Zone().Centre);
	const FCreatureSighting Near{7, East(19.0)};

	TestTrue(TEXT("19 m away is noticed at once"),
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Near, 1), {}, Random, Tick) == ECreatureEvent::Noticed);
	TestTrue(TEXT("and run at"), Mind.Mode == ECreatureMode::Chase && Mind.Gait == ECreatureGait::Run && Mind.TargetId == 7);

	double Elapsed = 0.0;

	while (Apart(Mind.Direction, Near.Direction) > FCreatureBrain::ArmsLengthMetres + 0.01 && Elapsed < 10.0)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Near, 1), {}, Random, Tick);
		Elapsed += Tick;
	}

	// 16.5 m at its running speed.
	const double Expected = (19.0 - FCreatureBrain::ArmsLengthMetres) / Kind().RunMetresPerSecond;

	TestTrue(*FString::Printf(TEXT("It gets there in about %.2f s (%.2f s)"), Expected, Elapsed),
		Elapsed > Expected - 0.1 && Elapsed < Expected + 0.25);

	double Settling = 0.0;

	while (Mind.Gait == ECreatureGait::Run && Settling < 10.0)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Near, 1), {}, Random, Tick);
		Settling += Tick;
	}

	TestTrue(*FString::Printf(TEXT("and stands once it has had nothing to do for %.1f s (%.2f s)"),
		FCreatureBrain::SettleSeconds, Settling),
		Settling >= FCreatureBrain::SettleSeconds - Tick && Settling <= FCreatureBrain::SettleSeconds + 2.0 * Tick);
	TestTrue(*FString::Printf(TEXT("and stands at arm's length (%.3f m)"), Apart(Mind.Direction, Near.Direction)),
		FMath::IsNearlyEqual(Apart(Mind.Direction, Near.Direction), FCreatureBrain::ArmsLengthMetres, 0.02));
	TestTrue(TEXT("facing them"),
		(Mind.Heading | FCreatureBrain::TangentToward(Mind.Direction, Near.Direction)) > 0.999);

	for (int32 Frame = 0; Frame < 30 * 5; ++Frame)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Near, 1), {}, Random, Tick);
	}

	TestTrue(TEXT("It stays over them, still"), Mind.Mode == ECreatureMode::Chase && Mind.Gait == ECreatureGait::Still);

	return true;
}

/**
 * Followed, it runs and stands once each, not sixty times a second. A Predator that has caught a walking player keeps
 * pace with them at arm's length; with arriving as the only test, it arrived and did not on alternate frames and
 * swapped Run and Idle every frame (Joe's playtest, 12 December, when it ran at 6 m/s, as fast as they walked). The
 * player's position also reaches the brain unevenly -- on one tick not moved yet, on the next twice as far -- which
 * this walk reproduces.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureFollowsWithoutFlickeringTest, "SpaceMMO.Creature.FollowsWithoutFlickering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureFollowsWithoutFlickeringTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);
	FCreatureMind Mind = StandingAt(Zone().Centre);
	double PlayerEast = 19.0;
	FCreatureSighting Player{7, East(PlayerEast)};

	for (int32 Frame = 0; Frame < 30 * 5; ++Frame)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);
	}

	TestTrue(TEXT("It ran up and stands beside them"),
		Mind.Mode == ECreatureMode::Chase && Mind.Gait == ECreatureGait::Still);

	// A shuffle: a little beyond its reach, but not enough to set it running again.
	const FVector Stood = Mind.Direction;
	PlayerEast += FCreatureBrain::RejoinMetres * 0.8;
	Player.Direction = East(PlayerEast);

	for (int32 Frame = 0; Frame < 30 * 2; ++Frame)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);

		if (Mind.Gait != ECreatureGait::Still)
		{
			AddError(TEXT("A shuffle within its rejoin margin set it running."));
			break;
		}
	}

	TestTrue(*FString::Printf(TEXT("and it stays put (%.3f m)"), Apart(Stood, Mind.Direction)), Apart(Stood, Mind.Direction) < 0.01);

	// They walk away at 6 m/s for 5 s, the position arriving every other tick.
	int32 Changes = 0;
	ECreatureGait Was = Mind.Gait;
	double Widest = 0.0;

	for (int32 Frame = 0; Frame < 30 * 5; ++Frame)
	{
		PlayerEast += Frame % 2 == 0 ? 0.0 : 2.0 * 6.0 * Tick;
		Player.Direction = East(PlayerEast);

		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);

		Changes += Mind.Gait != Was ? 1 : 0;
		Was = Mind.Gait;
		Widest = FMath::Max(Widest, Apart(Mind.Direction, Player.Direction));
	}

	TestEqual(TEXT("Walked away from, it starts running once"), Changes, 1);
	TestTrue(TEXT("and is running"), Mind.Gait == ECreatureGait::Run && Mind.Mode == ECreatureMode::Chase);
	TestTrue(*FString::Printf(TEXT("and keeps up (%.2f m at most)"), Widest),
		Widest < FCreatureBrain::ArmsLengthMetres + FCreatureBrain::RejoinMetres + 0.5);

	// Faster than they walk, so walking away does not lose it: by the end it is back at arm's length, not trailing at
	// the distance it set off from, as it did at 6 m/s (Joe, 13 December).
	TestTrue(*FString::Printf(TEXT("and catches them up (%.2f m)"), Apart(Mind.Direction, Player.Direction)),
		Apart(Mind.Direction, Player.Direction) < FCreatureBrain::ArmsLengthMetres + 0.25);

	// Slower, at 3 m/s: it catches up and follows at arm's length, where every tick with no new position leaves it
	// nothing to do -- the tick on which a one-frame rule would stand it still.
	for (int32 Frame = 0; Frame < 30 * 5; ++Frame)
	{
		PlayerEast += Frame % 2 == 0 ? 0.0 : 2.0 * 3.0 * Tick;
		Player.Direction = East(PlayerEast);

		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);

		Changes += Mind.Gait != Was ? 1 : 0;
		Was = Mind.Gait;
	}

	TestEqual(TEXT("Caught up with, it keeps running beside them"), Changes, 1);
	TestTrue(*FString::Printf(TEXT("at arm's length (%.3f m)"), Apart(Mind.Direction, Player.Direction)),
		Apart(Mind.Direction, Player.Direction) < FCreatureBrain::ArmsLengthMetres + 0.25);

	// They stop -- as a character does, creeping on at 2 cm/s once its keys are released (the playtester measured 0.3
	// to 3). A Predator following the creep, with "moved at all" as the test, ran on the spot beside them.
	for (int32 Frame = 0; Frame < 30 * 2; ++Frame)
	{
		PlayerEast += 0.02 * Tick;
		Player.Direction = East(PlayerEast);

		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);

		Changes += Mind.Gait != Was ? 1 : 0;
		Was = Mind.Gait;
	}

	TestEqual(TEXT("When they stop, it stands, once"), Changes, 2);
	TestTrue(*FString::Printf(TEXT("about arm's length (%.3f m)"), Apart(Mind.Direction, Player.Direction)),
		FMath::IsNearlyEqual(Apart(Mind.Direction, Player.Direction), FCreatureBrain::ArmsLengthMetres, 0.1)
		&& Mind.Gait == ECreatureGait::Still);

	return true;
}

/**
 * The leash: chased past its zone and 60 m more, it gives up, runs home noticing nobody, and stands about again.
 * A fight cannot be won by running, or dragged into the city.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureGivesUpAtItsLeashTest, "SpaceMMO.Creature.GivesUpAtItsLeash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureGivesUpAtItsLeashTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);
	FCreatureMind Mind = StandingAt(East(100.0));

	// A player 15 m further out, running away east at a sprint's 10.8 m/s.
	double PlayerMetres = 115.0;
	FCreatureSighting Player{9, East(PlayerMetres)};

	TestTrue(TEXT("It notices them"),
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick) == ECreatureEvent::Noticed);

	ECreatureEvent Event = ECreatureEvent::None;
	double GaveUpAt = 0.0;

	for (int32 Frame = 0; Frame < 30 * 60 && Event != ECreatureEvent::GaveUp; ++Frame)
	{
		PlayerMetres += 10.8 * Tick;
		Player.Direction = East(PlayerMetres);
		Event = FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);
		GaveUpAt = Apart(Mind.Direction, Zone().Centre);
	}

	TestTrue(TEXT("It gave up"), Event == ECreatureEvent::GaveUp);
	TestTrue(*FString::Printf(TEXT("just past 180 m from home (%.2f m)"), GaveUpAt), GaveUpAt > 180.0 && GaveUpAt < 180.3);

	// Home, past someone standing in its way, whom it ignores.
	const FCreatureSighting InTheWay{11, East(90.0)};
	bool bNoticedOnTheWay = false;
	double Elapsed = 0.0;

	while (Event != ECreatureEvent::Home && Elapsed < 60.0)
	{
		Event = FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&InTheWay, 1), {}, Random, Tick);
		bNoticedOnTheWay |= Event == ECreatureEvent::Noticed;
		Elapsed += Tick;

		if (Mind.Mode == ECreatureMode::Return && Mind.Gait != ECreatureGait::Run)
		{
			AddError(TEXT("It went home at something other than a run."));
			break;
		}
	}

	TestTrue(TEXT("It got home"), Event == ECreatureEvent::Home);
	TestFalse(TEXT("noticing nobody on the way"), bNoticedOnTheWay);
	// 180 m back to within a body's length of the centre, at its running speed.
	const double HomeIn = (GaveUpAt - FCreatureBrain::PersonalSpaceMetres) / Kind().RunMetresPerSecond;

	TestTrue(*FString::Printf(TEXT("in about %.1f s at a run (%.1f s)"), HomeIn, Elapsed),
		Elapsed > HomeIn - 1.0 && Elapsed < HomeIn + 1.0);
	TestTrue(TEXT("and stands about"), Mind.Mode == ECreatureMode::Pause && Mind.Gait == ECreatureGait::Still);
	TestTrue(*FString::Printf(TEXT("within a body's length of the centre (%.2f m)"), Apart(Mind.Direction, Zone().Centre)),
		FMath::IsNearlyEqual(Apart(Mind.Direction, Zone().Centre), FCreatureBrain::PersonalSpaceMetres, 0.05));

	return true;
}

/** Someone it was chasing who is no longer there to see (dead, gone to space, logged out) sends it home. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureGoesHomeWhenItsTargetIsGoneTest, "SpaceMMO.Creature.GoesHomeWhenItsTargetIsGone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureGoesHomeWhenItsTargetIsGoneTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);
	FCreatureMind Mind = StandingAt(Zone().Centre);
	const FCreatureSighting Player{3, East(10.0)};

	FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Player, 1), {}, Random, Tick);
	TestTrue(TEXT("It chases"), Mind.Mode == ECreatureMode::Chase);

	// Someone else is about, but not the one it was after.
	const FCreatureSighting Other{4, East(60.0)};

	TestTrue(TEXT("The one it chased is gone: it says so"),
		FCreatureBrain::Step(Mind, Zone(), Kind(), Radius, MakeArrayView(&Other, 1), {}, Random, Tick) == ECreatureEvent::LostThem);
	TestTrue(TEXT("and goes home"), Mind.Mode == ECreatureMode::Return);

	return true;
}

/**
 * Two of a zone chasing one player, then going home, stay a body's length apart: without it they close on one line,
 * and the first playtest with two had them give up and get home in the same millisecond, one mesh inside the other.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureKeepsApartFromItsKinTest, "SpaceMMO.Creature.KeepsApartFromItsKin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureKeepsApartFromItsKinTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);

	// Side by side, half a metre apart, the player 15 m east of them both.
	const FVector Centre = Zone().Centre;
	const FVector North = FCreatureBrain::TangentToward(Centre, FVector::RightVector);

	FCreatureMind Minds[2] = {
		StandingAt(FCreatureBrain::MoveAlong(Centre, North, 0.25, Radius)),
		StandingAt(FCreatureBrain::MoveAlong(Centre, -North, 0.25, Radius)),
	};

	FCreatureSighting Player{1, East(15.0)};

	bool bHome[2] = {false, false};

	const auto StepBoth = [&Minds, &Player, &Random, &bHome](const bool bPlayerThere)
	{
		for (int32 Which = 0; Which < 2; ++Which)
		{
			const FVector Other = Minds[1 - Which].Direction;

			bHome[Which] |= FCreatureBrain::Step(Minds[Which], Zone(), Kind(), Radius,
				bPlayerThere ? MakeArrayView(&Player, 1) : TConstArrayView<FCreatureSighting>(),
				MakeArrayView(&Other, 1), Random, Tick) == ECreatureEvent::Home;
		}
	};

	double Closest = TNumericLimits<double>::Max();

	for (int32 Frame = 0; Frame < 30 * 8; ++Frame)
	{
		StepBoth(true);

		if (Frame > 30)
		{
			Closest = FMath::Min(Closest, Apart(Minds[0].Direction, Minds[1].Direction));
		}
	}

	TestTrue(TEXT("Both chased"), Minds[0].Mode == ECreatureMode::Chase && Minds[1].Mode == ECreatureMode::Chase);
	TestTrue(*FString::Printf(TEXT("Chasing, they kept apart after the first second (%.2f m at closest)"), Closest),
		Closest > FCreatureBrain::PersonalSpaceMetres - 0.25);

	for (const FCreatureMind& Mind : Minds)
	{
		TestTrue(*FString::Printf(TEXT("and each still stands over the player (%.2f m)"), Apart(Mind.Direction, Player.Direction)),
			Apart(Mind.Direction, Player.Direction) < FCreatureBrain::ArmsLengthMetres + 1.5);
	}

	// The player goes: both run home, to the one centre. Measured the moment the second gets there; a few seconds on,
	// they stroll off again.
	double Elapsed = 0.0;

	while (!(bHome[0] && bHome[1]) && Elapsed < 20.0)
	{
		StepBoth(false);
		Elapsed += Tick;
	}

	TestTrue(*FString::Printf(TEXT("Both got home, the second in %.1f s, not running in place against the first"), Elapsed),
		bHome[0] && bHome[1] && Elapsed < 5.0);
	TestTrue(*FString::Printf(TEXT("and are not on one spot (%.2f m apart)"), Apart(Minds[0].Direction, Minds[1].Direction)),
		Apart(Minds[0].Direction, Minds[1].Direction) > FCreatureBrain::PersonalSpaceMetres - 0.25);

	return true;
}

/** A skittish one runs from whoever comes near, until they are well behind it; a neutral one pays nobody any mind. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCreatureTempersDifferTest, "SpaceMMO.Creature.TempersDiffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCreatureTempersDifferTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCreatureBrainTests;

	FRandomStream Random(216);

	{
		FCreatureMind Mind = StandingAt(Zone().Centre);
		const FCreatureSighting Player{5, East(1.0)};

		for (int32 Frame = 0; Frame < 30 * 30; ++Frame)
		{
			if (FCreatureBrain::Step(Mind, Zone(), Kind(EBackendCreatureTemper::Neutral), Radius,
				MakeArrayView(&Player, 1), {}, Random, Tick) != ECreatureEvent::None || Mind.Gait == ECreatureGait::Run)
			{
				AddError(TEXT("A neutral creature reacted to someone a metre away."));
				break;
			}
		}
	}

	FCreatureMind Mind = StandingAt(Zone().Centre);
	const FCreatureSighting Player{5, East(10.0)};

	TestTrue(TEXT("A skittish one is startled at 10 m"),
		FCreatureBrain::Step(Mind, Zone(), Kind(EBackendCreatureTemper::Skittish), Radius,
			MakeArrayView(&Player, 1), {}, Random, Tick) == ECreatureEvent::Startled);

	double Elapsed = 0.0;

	while (Mind.Mode == ECreatureMode::Flee && Elapsed < 10.0)
	{
		FCreatureBrain::Step(Mind, Zone(), Kind(EBackendCreatureTemper::Skittish), Radius,
			MakeArrayView(&Player, 1), {}, Random, Tick);
		Elapsed += Tick;
	}

	// From 10 m to 30 m, running.
	TestTrue(*FString::Printf(TEXT("It ran until 30 m away (%.2f m, %.2f s)"), Apart(Mind.Direction, Player.Direction), Elapsed),
		Apart(Mind.Direction, Player.Direction) > 30.0 && Apart(Mind.Direction, Player.Direction) < 30.3);
	TestTrue(TEXT("directly away: further from the player and from home, west"),
		Apart(Mind.Direction, Zone().Centre) > 19.0);
	TestTrue(TEXT("then stood about"), Mind.Mode == ECreatureMode::Pause);

	return true;
}

#endif
