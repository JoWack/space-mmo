#include "SpaceMMOCreatureBrain.h"

namespace SpaceMMOCreatureBrain
{
	const FCreatureSighting* Find(TConstArrayView<FCreatureSighting> Sightings, const uint32 Id)
	{
		for (const FCreatureSighting& Each : Sightings)
		{
			if (Each.Id == Id)
			{
				return &Each;
			}
		}

		return nullptr;
	}

	/** The nearest player within Metres, or null. */
	const FCreatureSighting* Nearest(
		TConstArrayView<FCreatureSighting> Sightings, const FVector& Here, const double Metres, const double Radius)
	{
		const FCreatureSighting* Best = nullptr;
		double BestMetres = Metres;

		for (const FCreatureSighting& Each : Sightings)
		{
			const double Apart = FCreatureBrain::GroundMetres(Here, Each.Direction, Radius);

			if (Apart <= BestMetres)
			{
				Best = &Each;
				BestMetres = Apart;
			}
		}

		return Best;
	}

	/** Gives up on whatever it was doing and runs home, with as long to get there as a clear run and more. */
	void GoHome(FCreatureMind& Mind, const FCreatureZoneShape& Zone, const FBackendCreatureKind& Kind, const double Radius)
	{
		Mind.Mode = ECreatureMode::Return;
		Mind.Gait = ECreatureGait::Run;
		Mind.TargetId = 0;
		Mind.SecondsLeft = FCreatureBrain::GroundMetres(Mind.Direction, Zone.Centre, Radius)
			/ FMath::Max(Kind.RunMetresPerSecond, 0.1) * 1.5 + 5.0;
	}

	void Pause(FCreatureMind& Mind, FRandomStream& Random)
	{
		Mind.Mode = ECreatureMode::Pause;
		Mind.Gait = ECreatureGait::Still;
		Mind.SecondsLeft = Random.FRandRange(FCreatureBrain::PauseMinSeconds, FCreatureBrain::PauseMaxSeconds);
		Mind.TargetId = 0;
	}

	/**
	 * Moves toward To at Speed, no further than To (less Short metres), facing the way it goes. True on arriving.
	 * Moved, if given, is how far it went.
	 */
	bool Go(FCreatureMind& Mind, const FVector& To, const double Speed, const double Short, const double Radius,
		const double DeltaSeconds, double* const Moved = nullptr)
	{
		const double Apart = FCreatureBrain::GroundMetres(Mind.Direction, To, Radius);
		const FVector Along = FCreatureBrain::TangentToward(Mind.Direction, To);

		if (!Along.IsZero())
		{
			Mind.Heading = Along;
		}

		const double Step = FMath::Min(Speed * DeltaSeconds, FMath::Max(0.0, Apart - Short));

		if (Step > 0.0 && !Along.IsZero())
		{
			Mind.Direction = FCreatureBrain::MoveAlong(Mind.Direction, Along, Step, Radius);
		}

		if (Moved != nullptr)
		{
			*Moved = Along.IsZero() ? 0.0 : Step;
		}

		return Apart - Step <= Short + 0.01;
	}
}

void FCreatureWounds::Add(const uint32 Id, const int32 CharacterId, const FString& WeaponSkillKey, const int32 Damage)
{
	FWound* const Known = Wounds.FindByPredicate([Id](const FWound& Each) { return Each.Id == Id; });
	FWound& Wound = Known != nullptr ? *Known : Wounds.AddDefaulted_GetRef();

	Wound.Id = Id;
	Wound.CharacterId = CharacterId;
	Wound.WeaponSkillKey = WeaponSkillKey;
	Wound.Damage += FMath::Max(0, Damage);
}

uint32 FCreatureWounds::Angriest(const TConstArrayView<FCreatureSighting> Sightings) const
{
	const FWound* Best = nullptr;

	for (const FWound& Each : Wounds)
	{
		if ((Best == nullptr || Each.Damage > Best->Damage) && SpaceMMOCreatureBrain::Find(Sightings, Each.Id) != nullptr)
		{
			Best = &Each;
		}
	}

	return Best != nullptr ? Best->Id : 0;
}

TArray<FBackendFightReportPayee> FCreatureWounds::Payees() const
{
	TArray<FBackendFightReportPayee> Paid;

	for (const FWound& Each : Wounds)
	{
		if (Each.CharacterId != 0
			&& !Paid.ContainsByPredicate([&Each](const FBackendFightReportPayee& P) { return P.CharacterId == Each.CharacterId; }))
		{
			Paid.Add({Each.CharacterId, Each.WeaponSkillKey});
		}
	}

	return Paid;
}

double FCreatureBrain::GroundMetres(const FVector& A, const FVector& B, const double BodyRadiusMetres)
{
	// atan2 of the cross and dot products rather than acos of the dot: exact for points a few centimetres apart on a
	// 20 km sphere, where acos of a number that close to 1 has no digits left.
	const FVector UnitA = A.GetSafeNormal();
	const FVector UnitB = B.GetSafeNormal();

	return FMath::Atan2((UnitA ^ UnitB).Size(), UnitA | UnitB) * BodyRadiusMetres;
}

FVector FCreatureBrain::TangentToward(const FVector& From, const FVector& To)
{
	const FVector Up = From.GetSafeNormal();

	// A tolerance for unit directions on a 20 km sphere. GetSafeNormal's default calls anything shorter than 1e-4 zero,
	// which is 2 m of ground: the first tests had every stroll stall 2 m short of its goal, never arriving.
	return FVector::VectorPlaneProject(To.GetSafeNormal(), Up).GetSafeNormal(1e-24);
}

FVector FCreatureBrain::MoveAlong(const FVector& From, const FVector& Along, const double Metres, const double BodyRadiusMetres)
{
	const FVector Up = From.GetSafeNormal();
	const FVector Axis = (Up ^ Along).GetSafeNormal();

	if (Axis.IsZero() || BodyRadiusMetres <= 0.0)
	{
		return Up;
	}

	return FQuat(Axis, Metres / BodyRadiusMetres).RotateVector(Up).GetSafeNormal();
}

FVector FCreatureBrain::PointInZone(const FCreatureZoneShape& Zone, const double BodyRadiusMetres, FRandomStream& Random)
{
	const FVector Centre = Zone.Centre.GetSafeNormal();

	// Any direction along the ground, then a distance whose square is uniform, so the middle is not crowded.
	FVector Side = FVector::VectorPlaneProject(FVector::ForwardVector, Centre).GetSafeNormal();

	if (Side.IsZero())
	{
		Side = FVector::VectorPlaneProject(FVector::RightVector, Centre).GetSafeNormal();
	}

	const FVector Along = FQuat(Centre, Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI)).RotateVector(Side);

	return MoveAlong(Centre, Along, Zone.RadiusMetres * FMath::Sqrt(Random.GetFraction()), BodyRadiusMetres);
}

void FCreatureBrain::KeepApart(FCreatureMind& Mind, const TConstArrayView<FVector> Kin, const double MetresPerSecond,
	const double BodyRadiusMetres, const double DeltaSeconds)
{
	FVector Push = FVector::ZeroVector;

	for (const FVector& Other : Kin)
	{
		const double Apart = GroundMetres(Mind.Direction, Other, BodyRadiusMetres);

		if (Apart >= PersonalSpaceMetres)
		{
			continue;
		}

		FVector Away = -TangentToward(Mind.Direction, Other);

		if (Away.IsZero())
		{
			Away = -Mind.Heading;
		}

		Push += Away * (PersonalSpaceMetres - Apart);
	}

	const double Overlap = Push.Size();

	if (Overlap > 0.0)
	{
		Mind.Direction = MoveAlong(Mind.Direction, FVector::VectorPlaneProject(Push, Mind.Direction).GetSafeNormal(1e-24),
			FMath::Min(Overlap, MetresPerSecond * DeltaSeconds), BodyRadiusMetres);
	}
}

ECreatureEvent FCreatureBrain::Step(
	FCreatureMind& Mind,
	const FCreatureZoneShape& Zone,
	const FBackendCreatureKind& Kind,
	const double BodyRadiusMetres,
	const TConstArrayView<FCreatureSighting> Sightings,
	const TConstArrayView<FVector> Kin,
	FRandomStream& Random,
	const double DeltaSeconds)
{
	const ECreatureEvent Event = Decide(Mind, Zone, Kind, BodyRadiusMetres, Sightings, Random, DeltaSeconds);

	KeepApart(Mind, Kin, Kind.RunMetresPerSecond, BodyRadiusMetres, DeltaSeconds);

	return Event;
}

ECreatureEvent FCreatureBrain::Decide(
	FCreatureMind& Mind,
	const FCreatureZoneShape& Zone,
	const FBackendCreatureKind& Kind,
	const double BodyRadiusMetres,
	const TConstArrayView<FCreatureSighting> Sightings,
	FRandomStream& Random,
	const double DeltaSeconds)
{
	using namespace SpaceMMOCreatureBrain;

	const double R = BodyRadiusMetres;
	const double FromHome = GroundMetres(Mind.Direction, Zone.Centre, R);

	// Going home outranks everything: it notices nobody until it is there.
	if (Mind.Mode == ECreatureMode::Return)
	{
		Mind.Gait = ECreatureGait::Run;
		Mind.SecondsLeft -= DeltaSeconds;

		if (Go(Mind, Zone.Centre, Kind.RunMetresPerSecond, PersonalSpaceMetres, R, DeltaSeconds)
			|| Mind.SecondsLeft <= 0.0)
		{
			Pause(Mind, Random);
			Mind.bHasDestination = false;
			return ECreatureEvent::Home;
		}

		return ECreatureEvent::None;
	}

	// The leash: past its zone and its chase, whatever it is doing, it gives up.
	if (FromHome > LeashMetres(Zone, Kind) && (Mind.Mode == ECreatureMode::Chase || Mind.Mode == ECreatureMode::Flee))
	{
		GoHome(Mind, Zone, Kind, R);
		return ECreatureEvent::GaveUp;
	}

	if (Mind.Mode == ECreatureMode::Chase)
	{
		ECreatureEvent Event = ECreatureEvent::None;

		// Whoever has hurt it most, if it can see them, is whom it goes for (218): the one it noticed first, or one who
		// has gone, gives way to them.
		if (Mind.AngryAt != 0 && Mind.AngryAt != Mind.TargetId && Find(Sightings, Mind.AngryAt) != nullptr)
		{
			Mind.TargetId = Mind.AngryAt;
			Event = ECreatureEvent::Angered;
		}

		const FCreatureSighting* const Target = Find(Sightings, Mind.TargetId);

		// Gone: left the body, died, logged out. Home, as if it had given up.
		if (Target == nullptr)
		{
			GoHome(Mind, Zone, Kind, R);
			return ECreatureEvent::LostThem;
		}

		const double Apart = GroundMetres(Mind.Direction, Target->Direction, R);
		const FVector Toward = TangentToward(Mind.Direction, Target->Direction);

		Mind.SecondsToAttack = FMath::Max(0.0, Mind.SecondsToAttack - DeltaSeconds);

		// Attacking: it stands its ground, turning to follow them, until the clip is done.
		if (Mind.SecondsHeld > 0.0)
		{
			Mind.SecondsHeld -= DeltaSeconds;
			Mind.Gait = ECreatureGait::Still;
			Mind.SecondsUnmoved = SettleSeconds;

			if (!Toward.IsZero())
			{
				Mind.Heading = Toward;
			}

			return Event;
		}

		if (Kind.AttackEverySeconds > 0.0 && Mind.SecondsToAttack <= 0.0 && Apart <= AttackReachMetres)
		{
			Mind.SecondsToAttack = Kind.AttackEverySeconds;
			Mind.Gait = ECreatureGait::Still;
			Mind.SecondsUnmoved = SettleSeconds;

			if (!Toward.IsZero())
			{
				Mind.Heading = Toward;
			}

			return ECreatureEvent::Attack;
		}

		// Standing beside them: it turns to face them, and stays put until they are a margin beyond its reach.
		if (Mind.Gait == ECreatureGait::Still && Apart <= ArmsLengthMetres + RejoinMetres)
		{
			if (!Toward.IsZero())
			{
				Mind.Heading = Toward;
			}

			return Event;
		}

		// Running at them, or after them: it keeps running until it has had nothing to do for a moment, so a frame in
		// which they had not moved yet does not stand it still for one frame.
		double Moved = 0.0;
		Go(Mind, Target->Direction, Kind.RunMetresPerSecond, ArmsLengthMetres, R, DeltaSeconds, &Moved);

		Mind.SecondsUnmoved = Moved > SettleBelowMetresPerSecond * DeltaSeconds ? 0.0 : Mind.SecondsUnmoved + DeltaSeconds;
		Mind.Gait = Mind.SecondsUnmoved >= SettleSeconds ? ECreatureGait::Still : ECreatureGait::Run;
		return Event;
	}

	if (Mind.Mode == ECreatureMode::Flee)
	{
		const FCreatureSighting* const Target = Find(Sightings, Mind.TargetId);

		if (Target == nullptr
			|| GroundMetres(Mind.Direction, Target->Direction, R) > Kind.NoticeMetres * FleeUntilNoticeMultiple)
		{
			Pause(Mind, Random);
			return ECreatureEvent::None;
		}

		const FVector Away = -TangentToward(Mind.Direction, Target->Direction);

		if (!Away.IsZero())
		{
			Mind.Heading = Away;
			Mind.Direction = MoveAlong(Mind.Direction, Away, Kind.RunMetresPerSecond * DeltaSeconds, R);
		}

		Mind.Gait = ECreatureGait::Run;
		return ECreatureEvent::None;
	}

	// Pausing or wandering, and hurt by someone it can see: it goes for them, or runs from them (218). A neutral one
	// fights back; a hostile one hurt from beyond its notice comes anyway.
	if (Mind.AngryAt != 0 && Find(Sightings, Mind.AngryAt) != nullptr)
	{
		Mind.TargetId = Mind.AngryAt;
		Mind.Gait = ECreatureGait::Run;
		Mind.SecondsUnmoved = 0.0;
		Mind.Mode = Kind.Temper == EBackendCreatureTemper::Skittish ? ECreatureMode::Flee : ECreatureMode::Chase;
		return ECreatureEvent::Angered;
	}

	// Pausing or wandering: is anyone near enough to notice?
	if (Kind.Temper != EBackendCreatureTemper::Neutral)
	{
		if (const FCreatureSighting* const Near = Nearest(Sightings, Mind.Direction, Kind.NoticeMetres, R))
		{
			Mind.TargetId = Near->Id;

			if (Kind.Temper == EBackendCreatureTemper::Hostile)
			{
				Mind.Mode = ECreatureMode::Chase;
				Mind.Gait = ECreatureGait::Run;
				Mind.SecondsUnmoved = 0.0;
				return ECreatureEvent::Noticed;
			}

			Mind.Mode = ECreatureMode::Flee;
			Mind.Gait = ECreatureGait::Run;
			return ECreatureEvent::Startled;
		}
	}

	if (Mind.Mode == ECreatureMode::Wander)
	{
		Mind.Gait = ECreatureGait::Walk;
		Mind.SecondsLeft -= DeltaSeconds;

		if (Go(Mind, Mind.Goal, Kind.WalkMetresPerSecond, 0.0, R, DeltaSeconds) || Mind.SecondsLeft <= 0.0)
		{
			Pause(Mind, Random);
		}

		return ECreatureEvent::None;
	}

	// Pausing.
	Mind.Gait = ECreatureGait::Still;
	Mind.SecondsLeft -= DeltaSeconds;

	if (Mind.SecondsLeft <= 0.0)
	{
		// Toward somewhere in the zone, a stroll at a time, and somewhere new once it is there. Every stroll stays
		// inside: the zone is round, so the way from any point in it to another is in it too.
		if (!Mind.bHasDestination || GroundMetres(Mind.Direction, Mind.Destination, R) < PersonalSpaceMetres)
		{
			Mind.Destination = PointInZone(Zone, R, Random);
			Mind.bHasDestination = true;
		}

		const double Distance = GroundMetres(Mind.Direction, Mind.Destination, R);

		Mind.Mode = ECreatureMode::Wander;
		Mind.Goal = Distance <= LongestStrollMetres
			? Mind.Destination
			: MoveAlong(Mind.Direction, TangentToward(Mind.Direction, Mind.Destination), LongestStrollMetres, R);
		Mind.SecondsLeft = FMath::Min(Distance, LongestStrollMetres) / FMath::Max(Kind.WalkMetresPerSecond, 0.1) * 1.5 + 3.0;
	}

	return ECreatureEvent::None;
}
