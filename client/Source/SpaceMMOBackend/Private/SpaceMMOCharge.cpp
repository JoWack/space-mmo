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

int32 FSpaceMMOCharge::Pierces(const FSpaceMMOHeavyRates& Rates, const double Fraction)
{
	return Fraction >= 1.0 ? FMath::Max(0, Rates.Pierces) : 0;
}
