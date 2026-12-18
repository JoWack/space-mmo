#include "SpaceMMOCharge.h"

double FSpaceMMOCharge::ChargedSeconds(const double PressSeconds, const double ReadySeconds, const double NowSeconds)
{
	return FMath::Max(0.0, NowSeconds - FMath::Max(PressSeconds, ReadySeconds));
}

double FSpaceMMOCharge::Fraction(const FSpaceMMOHeavyRates& Rates, const double Charged, const double ToleranceSeconds)
{
	if (!Rates.Has())
	{
		return 0.0;
	}

	if (Charged + ToleranceSeconds >= Rates.ChargeSeconds)
	{
		return 1.0;
	}

	return FMath::Clamp(Charged / Rates.ChargeSeconds, 0.0, 1.0);
}

int32 FSpaceMMOCharge::Damage(const int32 WeaponDamage, const FSpaceMMOHeavyRates& Rates, const double Fraction)
{
	const double Percent = FMath::Lerp(100.0, static_cast<double>(Rates.DamagePercent), FMath::Clamp(Fraction, 0.0, 1.0));

	return FMath::RoundToInt32(WeaponDamage * Percent / 100.0);
}

double FSpaceMMOCharge::Heat(const double PerShot, const FSpaceMMOHeavyRates& Rates, const double Fraction)
{
	return FMath::Lerp(PerShot, static_cast<double>(Rates.Heat), FMath::Clamp(Fraction, 0.0, 1.0));
}

FSpaceMMOChargeTell FSpaceMMOCharge::Tell(const FSpaceMMOHeavyRates& Rates, const double PressSeconds, const double ReadySeconds)
{
	FSpaceMMOChargeTell Out;

	if (Rates.Has())
	{
		Out.ShownFromSeconds = PressSeconds + TapSeconds;
		Out.CountsFromSeconds = FMath::Max(PressSeconds, ReadySeconds);
		Out.ChargeSeconds = Rates.ChargeSeconds;
	}

	return Out;
}

double FSpaceMMOCharge::TellFraction(const FSpaceMMOChargeTell& Tell, const double NowSeconds)
{
	if (!Tell.IsCharging() || Tell.ChargeSeconds <= 0.0f || NowSeconds < Tell.ShownFromSeconds)
	{
		return -1.0;
	}

	FSpaceMMOHeavyRates Rates;
	Rates.ChargeSeconds = Tell.ChargeSeconds;

	return Fraction(Rates, ChargedSeconds(Tell.CountsFromSeconds, Tell.CountsFromSeconds, NowSeconds));
}

int32 FSpaceMMOCharge::Pierces(const FSpaceMMOHeavyRates& Rates, const double Fraction)
{
	return Fraction >= 1.0 ? FMath::Max(0, Rates.Pierces) : 0;
}
