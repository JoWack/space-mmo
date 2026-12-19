#include "SpaceMMOAbilityBar.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "SpaceMMOAbilityIcons.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOStyle.h"
#include "Styling/CoreStyle.h"

namespace
{
	// The approved mock's, in this HUD's units, which are its pixels: across from the middle of the screen, down from the
	// bar's top.
	constexpr double KeySize = 68.0;
	constexpr double KeyLeft[] = {-132.0, -54.0, 24.0};
	constexpr double KeyIconInset = 10.0;
	constexpr double WeaponSize = 52.0;
	constexpr double WeaponLeft[] = {-292.0, -230.0};
	constexpr double WeaponIconInset = 7.0;
	constexpr double CornerRadius = 5.0;
	const FVector2D CapSize(22.0, 20.0);
	constexpr double CapBelow = 6.0;

	FLinearColor HeatOrange(const float Alpha) { return SpaceMMO::Style::Srgb(255, 122, 40, Alpha); }
}

USpaceMMOAbilityBar::USpaceMMOAbilityBar(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	using namespace SpaceMMO;

	SecondsFont = FCoreStyle::GetDefaultFontStyle("Bold", Painting::Px(26.0f));
	SecondsFont.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.8f));
	KeyFont = FCoreStyle::GetDefaultFontStyle("Bold", Painting::Px(15.0f));

	SlotBrush = Style::Rounded(Style::GlassFill(), Style::White(0.16f), 1.0f, Painting::Radii(CornerRadius));
	HeldBrush = Style::Rounded(Style::GlassFill(), Style::Ice(), 1.0f, Painting::Radii(CornerRadius));
	HeldRing = Style::Rounded(Style::White(0.0f), Style::Ice(0.6f), 1.0f, Painting::Radii(CornerRadius + 1.0));

	// The other weapon at 55%, as the mock has the whole slot.
	OtherBrush = Style::Rounded(Style::Srgb(10, 15, 22, 0.46f), Style::White(0.09f), 1.0f, Painting::Radii(CornerRadius));
	BlockedBrush = Style::Rounded(HeatOrange(0.16f), HeatOrange(0.6f), 1.0f, Painting::Radii(CornerRadius));
	KeyBrush = Style::Rounded(Style::GlassFill(), Style::White(0.16f), 1.0f, Painting::Radii(3.0));
}

FString USpaceMMOAbilityBar::SecondsLine(const double SecondsLeft)
{
	if (SecondsLeft <= 0.0)
	{
		return FString();
	}

	// Rounded up either way, so "0.1" is the last thing it says and never "0.0".
	return SecondsLeft > 1.0
		? FString::Printf(TEXT("%d"), FMath::CeilToInt32(SecondsLeft))
		: FString::Printf(TEXT("%.1f"), FMath::CeilToDouble(SecondsLeft * 10.0 - 1e-6) / 10.0);
}

TArray<FVector2D> USpaceMMOAbilityBar::Sweep(const FVector2D& At, const double Size, const double Radius, const double Left)
{
	const double Round = FMath::Clamp(Left, 0.0, 1.0) * 2.0 * PI;

	if (Round <= 0.0)
	{
		return {};
	}

	const double Half = Size * 0.5;
	const double Straight = Half - Radius;

	// How far the slot's edge is from its middle, that way.
	const auto Edge = [Half, Straight, Radius](const FVector2D& Way)
	{
		const FVector2D Flat = Way * (Half / FMath::Max(FMath::Abs(Way.X), FMath::Abs(Way.Y)));

		if (FMath::Min(FMath::Abs(Flat.X), FMath::Abs(Flat.Y)) <= Straight)
		{
			return Flat;
		}

		// Past the straight of both sides is a rounded corner: where the ray meets its circle.
		const FVector2D Centre(FMath::Sign(Way.X) * Straight, FMath::Sign(Way.Y) * Straight);
		const double Along = Way | Centre;
		const double Off = FMath::Max(0.0, Along * Along - Centre.SizeSquared() + Radius * Radius);

		return Way * (Along + FMath::Sqrt(Off));
	};

	const FVector2D Middle = At + FVector2D(Half);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Round / FMath::DegreesToRadians(3.0)));

	TArray<FVector2D> Points = {Middle};

	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const double Angle = Round * Step / Steps;
		Points.Add(Middle + Edge(FVector2D(FMath::Sin(Angle), -FMath::Cos(Angle))));
	}

	return Points;
}

bool USpaceMMOAbilityBar::JustReady(const FString& WasOn, const double WasLeft, const FString& IsOn, const double IsLeft)
{
	return WasLeft > 0.0 && IsLeft <= 0.0 && !IsOn.IsEmpty() && IsOn == WasOn;
}

void USpaceMMOAbilityBar::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	const APlayerController* const Controller = GetOwningPlayer();
	const APawn* const Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;
	const USpaceMMOCombatComponent* const Combat = Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

	// With health, and gone with it while dead: nothing on it can be used.
	bShown = Combat != nullptr && Combat->HasHealth() && !Combat->IsDead();

	if (!bShown)
	{
		return;
	}

	bOverheated = Combat->IsOverheatedNow();
	Weapons[0] = SpaceMMO::AbilityIcons::ForWeapon(Combat->GetHeldWeaponKey());
	Weapons[1] = NAME_None;

	if (const USpaceMMOBackendClient* const Client =
		GetGameInstance() != nullptr ? GetGameInstance()->GetSubsystem<USpaceMMOBackendClient>() : nullptr)
	{
		for (const FBackendItemInstance& Item : Client->GetItemInstances())
		{
			if (Item.bEquipped && Item.EquippedSlot == EBackendEquipmentSlot::Weapon2)
			{
				Weapons[1] = SpaceMMO::AbilityIcons::ForWeapon(Item.ItemKey);
			}
		}
	}

	const double Now = GetWorld()->GetRealTimeSeconds();
	FString Say;

	for (int32 KeySlot = 0; KeySlot < KeyCount; ++KeySlot)
	{
		const FSpaceMMOAbilityOnKey On = Combat->AbilityOn(KeySlot);
		FOnKey& Key = Keys[KeySlot];

		if (JustReady(Key.NodeKey, Key.SecondsLeft, On.NodeKey, On.SecondsLeft))
		{
			Key.ReadyAt = Now;
		}
		else if (Key.NodeKey != On.NodeKey)
		{
			Key.ReadyAt = -1.0;
		}

		Key.NodeKey = On.NodeKey;
		Key.Icon = SpaceMMO::AbilityIcons::ForAbility(On.NodeKey);
		Key.bUsable = On.bGranted;
		Key.SecondsLeft = On.SecondsLeft;
		Key.CooldownSeconds = On.CooldownSeconds;

		Say += FString::Printf(TEXT("%s%s %s%s"), KeySlot > 0 ? TEXT(", ") : TEXT(""), USpaceMMOAbilitySystemComponent::SlotKey(KeySlot),
			On.NodeKey.IsEmpty() ? TEXT("nothing") : *On.NodeKey, On.NodeKey.IsEmpty() || On.bGranted ? TEXT("") : TEXT(" (not usable)"));
	}

	if (Say != Said)
	{
		Said = Say;
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Ability bar: %s."), *Said);
	}
}

int32 USpaceMMOAbilityBar::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	using namespace SpaceMMO;

	const int32 Base = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, WidgetStyle, bParentEnabled);

	if (!bShown)
	{
		return Base;
	}

	const FVector2D Screen(Geometry.GetLocalSize());
	const FVector2D Origin(FMath::RoundToDouble(Screen.X * 0.5), Screen.Y - TopAboveBottom);

	for (int32 Weapon = 0; Weapon < UE_ARRAY_COUNT(Weapons); ++Weapon)
	{
		// Standing on the same line as the keys.
		const FVector2D At = Origin + FVector2D(WeaponLeft[Weapon], KeySize - WeaponSize);
		const bool bHeld = Weapon == 0 && !Weapons[0].IsNone();

		Painting::Box(Elements, Base, Geometry, At, FVector2D(WeaponSize), bHeld ? HeldBrush : OtherBrush);

		if (bHeld)
		{
			Painting::Box(Elements, Base, Geometry, At - FVector2D(1.0), FVector2D(WeaponSize + 2.0), HeldRing);
		}

		AbilityIcons::Paint(Elements, Base + 1, Geometry, At + FVector2D(WeaponIconInset), WeaponSize - 2.0 * WeaponIconInset,
			Weapons[Weapon], Style::TextPrimary().CopyWithNewOpacity(bHeld ? 1.0f : 0.55f));
	}

	const double Now = GetWorld() != nullptr ? GetWorld()->GetRealTimeSeconds() : 0.0;

	for (int32 KeySlot = 0; KeySlot < KeyCount; ++KeySlot)
	{
		const FOnKey& Key = Keys[KeySlot];
		const FVector2D At = Origin + FVector2D(KeyLeft[KeySlot], 0.0);
		const FVector2D Size(KeySize);
		const bool bBlocked = bOverheated && !Key.NodeKey.IsEmpty();

		Painting::Box(Elements, Base, Geometry, At, Size, SlotBrush);

		AbilityIcons::Paint(Elements, Base + 1, Geometry, At + FVector2D(KeyIconInset), KeySize - 2.0 * KeyIconInset, Key.Icon,
			Style::TextPrimary().CopyWithNewOpacity(bBlocked || !Key.bUsable ? 0.35f : 1.0f));

		if (Key.SecondsLeft > 0.0)
		{
			const double Left = Key.CooldownSeconds > 0.0 ? Key.SecondsLeft / Key.CooldownSeconds : 1.0;

			Painting::Fill(Elements, Base + 2, Geometry, Sweep(At, KeySize, CornerRadius, Left), FLinearColor(0.0f, 0.0f, 0.0f, 0.68f));
			Painting::Words(
				Elements, Base + 3, Geometry, At + Size * 0.5, SecondsLine(Key.SecondsLeft), SecondsFont, Style::TextPrimary());
		}

		if (bBlocked)
		{
			Painting::Box(Elements, Base + 4, Geometry, At, Size, BlockedBrush);
		}

		if (Key.ReadyAt >= 0.0 && Now - Key.ReadyAt < ReadyFlashSeconds)
		{
			// The ring, and its glow outside it in three fainter ones.
			const float Strength = static_cast<float>(1.0 - FMath::Square((Now - Key.ReadyAt) / ReadyFlashSeconds));

			for (int32 Ring = 0; Ring < 4; ++Ring)
			{
				const double Out = 2.0 + Ring * 3.0;
				const FSlateBrush Glow = Style::Rounded(Style::White(0.0f), Style::Ice(Strength * (Ring == 0 ? 1.0f : 0.36f / Ring)),
					Ring == 0 ? 2.0f : 3.0f, Painting::Radii(CornerRadius + Out));

				Painting::Box(Elements, Base + 4, Geometry, At - FVector2D(Out), Size + FVector2D(2.0 * Out), Glow);
			}
		}

		const FVector2D Cap = At + FVector2D((KeySize - CapSize.X) * 0.5, KeySize + CapBelow);
		Painting::Box(Elements, Base + 1, Geometry, Cap, CapSize, KeyBrush);
		Painting::Words(Elements, Base + 2, Geometry, Cap + CapSize * 0.5, USpaceMMOAbilitySystemComponent::SlotKey(KeySlot), KeyFont,
			Style::TextPrimary());
	}

	return Base + 5;
}
