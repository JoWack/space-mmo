#include "SpaceMMOCombatRules.h"

#include "SpaceMMOBackendLog.h"

// A translation of services/SpaceMMO.Domain/Combat (Pvp.cs, FactionSpace.cs, Hits.cs). The reasons for each rule are
// argued there; what is said here is only where the translation needed a choice. Keep the arithmetic in the C#'s order:
// the shared cases include points exactly on a radius and on the divide, where a different order of operations could
// round the other way.

ESpaceMMOPvpZone FSpaceMMOFactionSpace::ZoneAt(const FSystemCoordinate& Position) const
{
	// SystemPosition.DistanceTo, in its order.
	const double Dx = Position.Kilometres.X - Capital.Kilometres.X;
	const double Dy = Position.Kilometres.Y - Capital.Kilometres.Y;
	const double Dz = Position.Kilometres.Z - Capital.Kilometres.Z;
	const double Distance = FMath::Sqrt((Dx * Dx) + (Dy * Dy) + (Dz * Dz));

	if (Distance <= SafeRadiusKilometres)
	{
		return ESpaceMMOPvpZone::Anchorage;
	}

	return Distance <= ContestedRadiusKilometres ? ESpaceMMOPvpZone::Approach : ESpaceMMOPvpZone::FactionSpace;
}

EBackendFaction FSpaceMMOFactionSpace::TerritoryAt(const FSystemCoordinate& Position) const
{
	const double X = Position.Kilometres.X - Capital.Kilometres.X;
	const double Y = Position.Kilometres.Y - Capital.Kilometres.Y;
	const double Z = Position.Kilometres.Z - Capital.Kilometres.Z;

	// SystemPosition.Dot, in its order. On the plane is Faction A's.
	const double Side = (X * FactionADirection.X) + (Y * FactionADirection.Y) + (Z * FactionADirection.Z);

	return Side >= 0.0 ? EBackendFaction::A : EBackendFaction::B;
}

bool FSpaceMMOPvp::CanAttack(const FSpaceMMOFactionSpace& Space, const FSpaceMMOAttackAttempt& Attempt)
{
	// Friendly fire is never legal, anywhere, under any provocation.
	if (Attempt.AttackerFaction == Attempt.TargetFaction)
	{
		return false;
	}

	const ESpaceMMOPvpZone Zone = Space.ZoneAt(Attempt.Position);

	// The anchorage is absolute, and outranks retaliation.
	if (Zone == ESpaceMMOPvpZone::Anchorage)
	{
		return false;
	}

	const bool bProvoked = WasProvoked(Space, Attempt);

	// Protection holds until the main story is done, except against someone the protected player has shot.
	if (Attempt.bTargetIsProtected && !bProvoked)
	{
		return false;
	}

	// The contested approach is hot on both sides of the divide.
	if (Zone == ESpaceMMOPvpZone::Approach)
	{
		return true;
	}

	// In faction space the locals may engage an intruder; the intruder may only answer.
	return Space.TerritoryAt(Attempt.Position) == Attempt.AttackerFaction || bProvoked;
}

bool FSpaceMMOPvp::WasProvoked(const FSpaceMMOFactionSpace& Space, const FSpaceMMOAttackAttempt& Attempt)
{
	if (!Attempt.TargetAttackedAttackerAt.IsSet())
	{
		return false;
	}

	// FTimespan counts 100 ns ticks, as .NET's TimeSpan does, so the comparison at the window's edge is exact.
	const FTimespan Elapsed = Attempt.Now - Attempt.TargetAttackedAttackerAt.GetValue();

	// A time in the future is a clock problem, not a provocation.
	return Elapsed >= FTimespan::Zero() && Elapsed <= Space.RetaliationWindow;
}

int32 FSpaceMMOHits::ZonePercent(const EBackendHitZone Zone)
{
	switch (Zone)
	{
	case EBackendHitZone::Head:
		return 150;
	case EBackendHitZone::Body:
		return 100;
	case EBackendHitZone::Legs:
		return 75;
	}

	// C# throws. An unknown zone can only come from a newer peer; a plain hit is the least surprising answer.
	ensureMsgf(false, TEXT("Unknown hit zone %d."), static_cast<int32>(Zone));
	return 100;
}

int32 FSpaceMMOHits::FacingPercent(const EBackendHitFacing Facing)
{
	switch (Facing)
	{
	case EBackendHitFacing::Front:
	case EBackendHitFacing::Side:
		return 100;
	case EBackendHitFacing::Back:
		return 120;
	}

	ensureMsgf(false, TEXT("Unknown hit facing %d."), static_cast<int32>(Facing));
	return 100;
}

int32 FSpaceMMOHits::Damage(
	const int32 WeaponDamage, const EBackendHitZone Zone, const EBackendHitFacing Facing, const int32 TakenPercent)
{
	if (WeaponDamage < 0)
	{
		UE_LOG(LogSpaceMMOBackend, Error, TEXT("Combat: a weapon's damage is %d, below zero; the hit does nothing."), WeaponDamage);
		return 0;
	}

	// In 64 bits, as C#'s long, then half up by integer division.
	const int64 Scaled = static_cast<int64>(WeaponDamage) * ZonePercent(Zone) * FacingPercent(Facing) * FMath::Max(0, TakenPercent);

	return static_cast<int32>((Scaled + 500'000) / 1'000'000);
}

FSpaceMMOJudgedHit FSpaceMMOFight::Judge(
	const FSpaceMMOFighter& Attacker,
	const FSpaceMMOFighter& Target,
	const FSpaceMMOFactionSpace* const Space,
	const FSystemCoordinate& Position,
	const EBackendHitZone Zone,
	const EBackendHitFacing Facing,
	const TOptional<FDateTime>& TargetAttackedAttackerAt,
	const FDateTime& Now)
{
	FSpaceMMOJudgedHit Out;

	const auto Refused = [&Out](const TCHAR* Why)
	{
		Out.Refusal = Why;
		return Out;
	};

	// The API's order (CombatService.HitAsync).
	if (Attacker.CharacterId == Target.CharacterId)
	{
		return Refused(TEXT("self"));
	}

	if (Attacker.Health <= 0)
	{
		return Refused(TEXT("attacker_dead"));
	}

	if (Target.Health <= 0)
	{
		return Refused(TEXT("target_dead"));
	}

	if (!Attacker.bHasWeapon)
	{
		return Refused(TEXT("no_weapon"));
	}

	if (Space == nullptr)
	{
		return Refused(TEXT("no_rules"));
	}

	if (!MayHurt(Attacker, Target, *Space, Position, TargetAttackedAttackerAt, Now))
	{
		return Refused(TEXT("not_allowed"));
	}

	// XP for the damage that landed, not for overkill, as the API pays it.
	Out.Damage = FMath::Min(FSpaceMMOHits::Damage(Attacker.WeaponDamage, Zone, Facing, Target.TakenPercent), Target.Health);
	Out.TargetHealthAfter = Target.Health - Out.Damage;
	Out.bKilled = Out.TargetHealthAfter == 0;

	return Out;
}

bool FSpaceMMOFight::MayHurt(
	const FSpaceMMOFighter& Attacker,
	const FSpaceMMOFighter& Target,
	const FSpaceMMOFactionSpace& Space,
	const FSystemCoordinate& Position,
	const TOptional<FDateTime>& TargetAttackedAttackerAt,
	const FDateTime& Now)
{
	FSpaceMMOAttackAttempt Attempt;
	Attempt.AttackerFaction = Attacker.Faction;
	Attempt.TargetFaction = Target.Faction;
	Attempt.Position = Position;
	Attempt.bTargetIsProtected = Target.bProtected;
	Attempt.TargetAttackedAttackerAt = TargetAttackedAttackerAt;
	Attempt.Now = Now;

	return FSpaceMMOPvp::CanAttack(Space, Attempt);
}

FSpaceMMOFactionSpace FSpaceMMOFight::SpaceFromRules(const FBackendCombatRules& Rules)
{
	FSpaceMMOFactionSpace Space;
	Space.Capital = FSystemCoordinate(Rules.CapitalKilometres);
	Space.SafeRadiusKilometres = Rules.SafeRadiusKilometres;
	Space.ContestedRadiusKilometres = Rules.ContestedRadiusKilometres;
	Space.FactionADirection = Rules.FactionADirection;
	Space.RetaliationWindow = FTimespan(Rules.RetaliationTicks);

	return Space;
}
