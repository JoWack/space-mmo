#include "SpaceMMOMarkLayer.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "SpaceMMOAbilityIcons.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOCombatHud.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOStyle.h"
#include "Styling/CoreStyle.h"

namespace
{
	// The approved mock's sizes, in this HUD's units: its 1280x720 pixels, half as large again.
	constexpr double DiamondHalfHeight = 11.0;
	constexpr double DiamondAboveBar = 44.0;
	constexpr double DiamondWidth = 0.72;
	constexpr float LineThickness = 2.0f;
	constexpr float LineEdge = 2.0f;
	constexpr double BracketLength = 11.0;
	constexpr double BracketMargin = 7.0;
	const FVector2D ChipSize(168.0, 33.0);
	constexpr double ChipAbovePanel = 6.0;

	// The interruption's, from its own mock: the word's middle under the crosshair, clear of OVERHEATED when that is there
	// too; the ring's quarters and how far they fly; and how far in from each edge the ice comes.
	constexpr double WordBelowCrosshair = 63.0;
	constexpr double WordBelowOverheated = 82.0;
	constexpr double RingRadius = 27.0;
	constexpr double RingPieceRadians = 1.1;
	constexpr double RingFlies = 24.0;
	constexpr float RingThickness = 5.0f;
	constexpr double EdgeFromSides = 180.0;
	constexpr double EdgeFromTop = 135.0;
	constexpr float EdgeOpacity = 0.5f;

	/** The dark behind every ice line, so pale sand does not hide it. */
	FLinearColor Dark(const float Alpha)
	{
		return SpaceMMO::Style::Srgb(10, 15, 22, Alpha);
	}

	void Lines(FSlateWindowElementList& Elements, const int32 Layer, const FPaintGeometry& Paint, const TArray<FVector2D>& Points,
		const float Opacity)
	{
		FSlateDrawElement::MakeLines(Elements, Layer, Paint, Points, ESlateDrawEffect::None, Dark(Opacity), true, LineThickness + LineEdge);
		FSlateDrawElement::MakeLines(
			Elements, Layer + 1, Paint, Points, ESlateDrawEffect::None, SpaceMMO::Style::Ice(Opacity), true, LineThickness);
	}

	void Diamond(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry, const FVector2D& Centre,
		const double HalfHeight, const double Left)
	{
		TArray<FVector2D> Edge = USpaceMMOMarkLayer::DiamondFill(Centre, HalfHeight, 1.0);
		const TArray<FVector2D> Whole = Edge;

		// Past the first corner and on, so the join there is as sharp as the others.
		Edge.Append({FVector2D(Edge[0]), FVector2D(Edge[1])});

		const FPaintGeometry Paint = Geometry.ToPaintGeometry();

		// The dark edge lowest, so it shows only outside: over the fill it cut a ring between that and the outline, and
		// at this size what is left read as a dot rather than a level (the first playtest's pictures, 18 December).
		FSlateDrawElement::MakeLines(Elements, Layer, Paint, Edge, ESlateDrawEffect::None, Dark(1.0f), true, LineThickness + LineEdge);
		SpaceMMO::Painting::Fill(Elements, Layer + 1, Geometry, Whole, Dark(0.8f));
		SpaceMMO::Painting::Fill(Elements, Layer + 2, Geometry, USpaceMMOMarkLayer::DiamondFill(Centre, HalfHeight, Left), SpaceMMO::Style::Ice());
		FSlateDrawElement::MakeLines(Elements, Layer + 3, Paint, Edge, ESlateDrawEffect::None, SpaceMMO::Style::Ice(), true, LineThickness);
	}
}

USpaceMMOMarkLayer::USpaceMMOMarkLayer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// In Slate's points, 4/3 px each: the mock's 18 px.
	WordFont = FCoreStyle::GetDefaultFontStyle("Bold", 13);
	SecondsFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);
	InterruptedFont = FCoreStyle::GetDefaultFontStyle("Bold", 16);
	ChipBrush = SpaceMMO::Style::Rounded(Dark(0.78f), SpaceMMO::Style::Ice(), 1.5f, FVector4(4.5, 4.5, 4.5, 4.5));
}

void USpaceMMOMarkLayer::BracketsAt(const double SecondsSince, float& OutSpread, float& OutOpacity)
{
	OutSpread = 1.0f;
	OutOpacity = 0.0f;

	if (SecondsSince < 0.0 || SecondsSince >= BracketSeconds)
	{
		return;
	}

	const double Closed = FMath::Clamp(SecondsSince / SnapSeconds, 0.0, 1.0);

	// Fast at first and settling, so it reads as a snap rather than a slide.
	OutSpread = static_cast<float>(1.0 + 0.6 * FMath::Square(1.0 - Closed));

	// Solid for the first half, then gone by the end.
	OutOpacity = static_cast<float>(FMath::Min(1.0, 2.0 * (1.0 - SecondsSince / BracketSeconds)));
}

TArray<FVector2D> USpaceMMOMarkLayer::DiamondFill(const FVector2D& Centre, const double HalfHeight, const double Left)
{
	const double Full = FMath::Clamp(Left, 0.0, 1.0);
	const double HalfWidth = HalfHeight * DiamondWidth;

	if (Full <= 0.0)
	{
		return {};
	}

	const FVector2D Top = Centre - FVector2D(0.0, HalfHeight);
	const FVector2D Bottom = Centre + FVector2D(0.0, HalfHeight);
	const FVector2D Side(HalfWidth, 0.0);

	if (Full >= 1.0)
	{
		return {Top, Centre + Side, Bottom, Centre - Side};
	}

	// The level it is filled to, and how wide the diamond is there.
	const double Level = HalfHeight - 2.0 * HalfHeight * Full;
	const FVector2D Across(HalfWidth * (1.0 - FMath::Abs(Level) / HalfHeight), 0.0);
	const FVector2D At = Centre + FVector2D(0.0, Level);

	return Level < 0.0
		? TArray<FVector2D>{At - Across, At + Across, Centre + Side, Bottom, Centre - Side}
		: TArray<FVector2D>{At - Across, At + Across, Bottom};
}

void USpaceMMOMarkLayer::InterruptedAt(const double SecondsSince, float& OutWord, float& OutBreak)
{
	if (SecondsSince < 0.0)
	{
		OutWord = 0.0f;
		OutBreak = 1.0f;

		return;
	}

	OutWord = static_cast<float>(
		1.0 - FMath::Clamp((SecondsSince - WordWholeSeconds) / (WordGoneSeconds - WordWholeSeconds), 0.0, 1.0));
	OutBreak = static_cast<float>(FMath::Clamp(SecondsSince / BreakSeconds, 0.0, 1.0));
}

FString USpaceMMOMarkLayer::SecondsLine(const double SecondsLeft)
{
	return FString::Printf(TEXT("%d s"), FMath::CeilToInt32(SecondsLeft));
}

bool USpaceMMOMarkLayer::InSight(const USpaceMMOCombatComponent& Mine, const AActor& Target) const
{
	const APlayerController* const Controller = GetOwningPlayer();
	const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (Controller == nullptr || Origin == nullptr)
	{
		return false;
	}

	FVector Eye;
	FRotator View;
	Controller->GetPlayerViewPoint(Eye, View);

	const double Metres = FVector::Distance(Eye, Target.GetActorLocation()) / 100.0;

	if (Metres > SeenMetres)
	{
		return false;
	}

	double TallMetres = 1.0;

	if (const ASpaceMMOCharacterPawn* const Person = Cast<ASpaceMMOCharacterPawn>(&Target))
	{
		TallMetres = Person->GetBodyHeightCentimetres() / 100.0;
	}

	const FSystemCoordinate From = FSystemCoordinate::FromLocalCentimetres(Eye, Origin->GetRenderOrigin());

	// Most often the head settles it; the middle for somebody whose head alone is behind something.
	for (const double Up : {0.95, 0.55})
	{
		const FVector At = Target.GetActorLocation() + Target.GetActorUpVector() * TallMetres * Up * 100.0;

		if (Mine.IsClearBetween(From.Kilometres, FSystemCoordinate::FromLocalCentimetres(At, Origin->GetRenderOrigin()).Kilometres))
		{
			return true;
		}
	}

	return false;
}

bool USpaceMMOMarkLayer::BodyOnScreen(const AActor& Target, FVector2D& OutLow, FVector2D& OutHigh) const
{
	APlayerController* const Controller = GetOwningPlayer();

	if (Controller == nullptr)
	{
		return false;
	}

	FVector Eye;
	FRotator View;
	Controller->GetPlayerViewPoint(Eye, View);

	const FVector Feet = Target.GetActorLocation();
	const FVector Up = Target.GetActorUpVector();
	const FVector Aside = FRotationMatrix(View).GetUnitAxis(EAxis::Y);

	TArray<FVector> Points;

	if (const ASpaceMMOCharacterPawn* const Person = Cast<ASpaceMMOCharacterPawn>(&Target))
	{
		const FVector Wide = Aside * Person->GetCollisionRadiusCentimetres();
		const FVector Tall = Up * Person->GetBodyHeightCentimetres();

		Points = {Feet - Wide, Feet + Wide, Feet + Tall - Wide, Feet + Tall + Wide};
	}
	else if (const ASpaceMMOCreatureActor* const Creature = Cast<ASpaceMMOCreatureActor>(&Target))
	{
		FCreatureShotShape Shape;

		if (!ASpaceMMOCreatureActor::ShotShapeOf(Creature->GetKind(), Shape))
		{
			return false;
		}

		const FVector Tall = Up * (Shape.HeightMetres + Shape.RadiusMetres) * 100.0;
		const FVector Back = Feet - Target.GetActorForwardVector() * (Shape.BackMetres + Shape.RadiusMetres) * 100.0;
		const FVector Front = Feet + Target.GetActorForwardVector() * (Shape.FrontMetres + Shape.RadiusMetres) * 100.0;
		const FVector Wide = Aside * Shape.RadiusMetres * 100.0;

		Points = {Back, Front, Back + Tall, Front + Tall, Feet - Wide, Feet + Wide};
	}
	else
	{
		return false;
	}

	OutLow = FVector2D(TNumericLimits<double>::Max());
	OutHigh = FVector2D(TNumericLimits<double>::Lowest());

	for (const FVector& Point : Points)
	{
		FVector2D At;

		if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Controller, Point, At, false))
		{
			return false;
		}

		OutLow = FVector2D::Min(OutLow, At);
		OutHigh = FVector2D::Max(OutHigh, At);
	}

	return true;
}

void USpaceMMOMarkLayer::SayWhatChanged(const TSet<FString>& NowShown)
{
	for (const FString& Name : NowShown.Difference(Shown))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Mark: %s is shown marked."), *Name);
	}

	for (const FString& Name : Shown.Difference(NowShown))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Mark: %s is no longer shown marked."), *Name);
	}

	Shown = NowShown;
}

void USpaceMMOMarkLayer::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	Diamonds.Reset();
	bBrackets = false;
	OwnSecondsLeft = 0.0;
	OwnSlowLeft = 0.0;
	WordOpacity = 0.0f;
	Break = 1.0f;

	TSet<FString> NowShown;

	UWorld* const World = GetWorld();
	const APlayerController* const Controller = GetOwningPlayer();
	const APawn* const Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;
	const USpaceMMOCombatComponent* const Combat = Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

	if (World == nullptr || Combat == nullptr)
	{
		SayWhatChanged(NowShown);

		return;
	}

	const auto Consider = [&](const AActor* Target, const FString& Name)
	{
		const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Target);
		const double Left = Effects != nullptr ? Effects->MarkSecondsLeft() : 0.0;
		FVector2D Above;

		if (Left > 0.0 && InSight(*Combat, *Target) && USpaceMMOCombatHud::BarAnchor(Controller, Target, Above))
		{
			FDiamond& Made = Diamonds.AddDefaulted_GetRef();

			// Clear of the name and the bar whether or not they are up: they come and go within a mark's time.
			Made.Centre = Above - FVector2D(0.0, DiamondAboveBar);
			Made.Left = Left / FSpaceMMOPinpoint::MarkSeconds;

			NowShown.Add(Name);
		}
	};

	for (TActorIterator<ASpaceMMOCharacterPawn> It(World); It; ++It)
	{
		const USpaceMMOCombatComponent* const Theirs =
			*It != Pawn && !It->IsHidden() ? It->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

		if (Theirs != nullptr && !Theirs->IsDead())
		{
			Consider(*It, Theirs->GetDisplayName());
		}
	}

	for (TActorIterator<ASpaceMMOCreatureActor> It(World); It; ++It)
	{
		if (!It->IsHidden() && !It->IsDead())
		{
			Consider(*It, It->GetDisplayName());
		}
	}

	// Whoever this player's own Pinpoint just marked.
	float Spread = 1.0f;

	if (const AActor* const Marked = Combat->GetLastMarked(); Marked != nullptr && Combat->GetLastMarkedSeconds() >= 0.0)
	{
		BracketsAt(World->GetRealTimeSeconds() - Combat->GetLastMarkedSeconds(), Spread, BracketsOpacity);

		FVector2D Low;
		FVector2D High;

		if (BracketsOpacity > 0.0f && BodyOnScreen(*Marked, Low, High))
		{
			const FVector2D Centre = (Low + High) * 0.5;
			const FVector2D Half = ((High - Low) * 0.5 + FVector2D(BracketMargin)) * Spread;

			BracketsLow = Centre - Half;
			BracketsHigh = Centre + Half;
			bBrackets = true;

			NowShown.Add(TEXT("The brackets' target"));
		}
	}

	// And this player, marked by somebody: over their own health, where they look when they are hurt.
	if (const USpaceMMOAbilitySystemComponent* const Own = USpaceMMOAbilitySystemComponent::Of(Pawn);
		Own != nullptr && !Combat->IsDead() && HealthPanel != nullptr && HealthPanel->IsVisible())
	{
		OwnSecondsLeft = Own->MarkSecondsLeft();
		OwnAt = Geometry.AbsoluteToLocal(HealthPanel->GetCachedGeometry().GetAbsolutePosition())
			- FVector2D(0.0, ChipSize.Y + ChipAbovePanel);

		if (OwnSecondsLeft > 0.0)
		{
			NowShown.Add(TEXT("This player"));
		}

		OwnSlowLeft = Own->SlowSecondsLeft();
		OwnSlowAt = OwnSecondsLeft > 0.0 ? OwnAt - FVector2D(0.0, ChipSize.Y + ChipAbovePanel) : OwnAt;
	}

	// And stopped in something of theirs.
	if (Combat->GetInterruptedSeconds() >= 0.0 && !Combat->IsDead())
	{
		InterruptedAt(World->GetRealTimeSeconds() - Combat->GetInterruptedSeconds(), WordOpacity, Break);
		bRingBreaks = Combat->WasChargeInterrupted();
		WordBelow = Combat->IsOverheatedNow() ? WordBelowOverheated : WordBelowCrosshair;
	}

	if ((OwnSlowLeft > 0.0) != bSaidSlowed)
	{
		bSaidSlowed = OwnSlowLeft > 0.0;
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Mark: SLOWED is %s."), bSaidSlowed ? TEXT("shown") : TEXT("no longer shown"));
	}

	if ((WordOpacity > 0.0f) != bSaidInterrupted)
	{
		bSaidInterrupted = WordOpacity > 0.0f;
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Mark: INTERRUPTED is %s%s."), bSaidInterrupted ? TEXT("shown") : TEXT("no longer shown"),
			bSaidInterrupted && bRingBreaks ? TEXT(", the ring breaking") : TEXT(""));
	}

	SayWhatChanged(NowShown);
}

int32 USpaceMMOMarkLayer::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& Style, const bool bParentEnabled) const
{
	const int32 Base = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, Style, bParentEnabled);
	const FPaintGeometry Paint = Geometry.ToPaintGeometry();

	for (const FDiamond& Each : Diamonds)
	{
		Diamond(Elements, Base, Geometry, Each.Centre, DiamondHalfHeight, Each.Left);
	}

	if (bBrackets)
	{
		const FVector2D Corners[4] = {BracketsLow, FVector2D(BracketsHigh.X, BracketsLow.Y), BracketsHigh,
			FVector2D(BracketsLow.X, BracketsHigh.Y)};

		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FVector2D Inward((Index == 0 || Index == 3) ? BracketLength : -BracketLength, Index < 2 ? BracketLength : -BracketLength);

			Lines(Elements, Base, Paint,
				{Corners[Index] + FVector2D(Inward.X, 0.0), Corners[Index], Corners[Index] + FVector2D(0.0, Inward.Y)}, BracketsOpacity);
		}
	}

	const auto Measured = [](const FString& Text, const FSlateFontInfo& Font)
	{
		return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
	};

	const auto Chip = [&](const FVector2D& At, const FString& Says, const double SecondsLeft)
	{
		FSlateDrawElement::MakeBox(
			Elements, Base, Geometry.ToPaintGeometry(ChipSize, FSlateLayoutTransform(FVector2f(At))), &ChipBrush,
			ESlateDrawEffect::None, ChipBrush.GetTint(FWidgetStyle()));

		const auto Word = [&](const FString& Text, const FSlateFontInfo& Font, const double X, const FLinearColor& Colour)
		{
			const FVector2D Extent = Measured(Text, Font);

			FSlateDrawElement::MakeText(Elements, Base + 5,
				Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(FVector2f(At + FVector2D(X, (ChipSize.Y - Extent.Y) * 0.5)))),
				Text, Font, ESlateDrawEffect::None, Colour);
		};

		Word(Says, WordFont, 34.5, SpaceMMO::Style::TextPrimary());
		Word(SecondsLine(SecondsLeft), SecondsFont, 122.0, SpaceMMO::Style::Ice());
	};

	if (OwnSecondsLeft > 0.0)
	{
		Chip(OwnAt, TEXT("MARKED"), OwnSecondsLeft);
		Diamond(Elements, Base + 1, Geometry, OwnAt + FVector2D(18.0, ChipSize.Y * 0.5), 10.5, OwnSecondsLeft / FSpaceMMOPinpoint::MarkSeconds);
	}

	if (OwnSlowLeft > 0.0)
	{
		Chip(OwnSlowAt, TEXT("SLOWED"), OwnSlowLeft);

		// Two chevrons down.
		for (const double Down : {-7.0, 1.0})
		{
			const FVector2D Tip = OwnSlowAt + FVector2D(18.0, ChipSize.Y * 0.5 + Down + 6.0);

			FSlateDrawElement::MakeLines(Elements, Base + 5, Paint,
				TArray<FVector2D>{Tip + FVector2D(-7.5, -6.0), Tip, Tip + FVector2D(7.5, -6.0)},
				ESlateDrawEffect::None, SpaceMMO::Style::Ice(), true, 2.5f);
		}
	}

	const FVector2D Screen = Geometry.GetLocalSize();

	if (Break < 1.0f)
	{
		const float Edge = EdgeOpacity * (1.0f - Break);
		const FLinearColor In = SpaceMMO::Style::Ice(0.0f);
		const FLinearColor Out = SpaceMMO::Style::Ice(Edge);

		// A gradient's stops run across for a vertical one, and down for a horizontal.
		const auto FromEdge = [&](const FVector2D& At, const FVector2D& Size, const EOrientation Way, const bool bOutFirst)
		{
			const TArray<FSlateGradientStop> Stops = {
				FSlateGradientStop(FVector2D::ZeroVector, bOutFirst ? Out : In), FSlateGradientStop(Size, bOutFirst ? In : Out)};

			FSlateDrawElement::MakeGradient(
				Elements, Base, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(At))), Stops, Way, ESlateDrawEffect::None);
		};

		FromEdge(FVector2D::ZeroVector, FVector2D(EdgeFromSides, Screen.Y), Orient_Vertical, true);
		FromEdge(FVector2D(Screen.X - EdgeFromSides, 0.0), FVector2D(EdgeFromSides, Screen.Y), Orient_Vertical, false);
		FromEdge(FVector2D::ZeroVector, FVector2D(Screen.X, EdgeFromTop), Orient_Horizontal, true);
		FromEdge(FVector2D(0.0, Screen.Y - EdgeFromTop), FVector2D(Screen.X, EdgeFromTop), Orient_Horizontal, false);
	}

	if (Break < 1.0f && bRingBreaks)
	{
		// The charge's ring in four, each flying out from the crosshair the way it faced.
		const double Flown = RingFlies * (1.0 - FMath::Square(1.0 - Break));

		for (int32 Piece = 0; Piece < 4; ++Piece)
		{
			const double Starts = Piece * UE_DOUBLE_HALF_PI + 0.2 + 0.4 * Break;
			const double Faces = Starts + RingPieceRadians * 0.5;
			const FVector2D Centre = Screen * 0.5 + FVector2D(FMath::Cos(Faces), FMath::Sin(Faces)) * Flown;

			TArray<FVector2D> Curve;

			for (int32 Step = 0; Step <= 10; ++Step)
			{
				const double Way = Starts + RingPieceRadians * Step / 10.0;
				Curve.Add(Centre + FVector2D(FMath::Cos(Way), FMath::Sin(Way)) * RingRadius);
			}

			FSlateDrawElement::MakeLines(Elements, Base + 5, Paint, Curve, ESlateDrawEffect::None,
				FLinearColor(1.0f, 1.0f, 1.0f, 1.0f - Break), true, RingThickness);
		}
	}

	if (WordOpacity > 0.0f)
	{
		static const FString Interrupted(TEXT("INTERRUPTED"));
		const FVector2D Extent = Measured(Interrupted, InterruptedFont);
		const FVector2D At = Screen * 0.5 + FVector2D(0.0, WordBelow) - Extent * 0.5;

		// Over a dark copy of itself, so pale sand does not hide it.
		FSlateDrawElement::MakeText(Elements, Base + 4,
			Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(FVector2f(At + FVector2D(1.5, 1.5)))),
			Interrupted, InterruptedFont, ESlateDrawEffect::None, Dark(0.9f * WordOpacity));
		FSlateDrawElement::MakeText(Elements, Base + 5, Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(FVector2f(At))),
			Interrupted, InterruptedFont, ESlateDrawEffect::None, SpaceMMO::Style::Ice(WordOpacity));
	}

	return Base + 6;
}
