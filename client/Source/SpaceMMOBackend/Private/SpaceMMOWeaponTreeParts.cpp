// The painted parts of the weapon tree screen: its nodes, its keys and the lines between. The screen itself is in
// SpaceMMOWeaponTreeScreen.cpp.

#include "Components/SizeBox.h"
#include "Rendering/DrawElements.h"
#include "SpaceMMOAbilityIcons.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOStyle.h"
#include "SpaceMMOWeaponTreeScreen.h"
#include "Styling/CoreStyle.h"

namespace SpaceMMO::TreeParts
{
	/**
	 * A node's outline: a circle, a square or, for a capstone, a square stood on its corner. Begun halfway along an edge, so
	 * where a drawn one ends on its beginning is a straight line and not a corner.
	 */
	static TArray<FVector2D> Outline(const EBackendWeaponNodeKind Kind, const FVector2D& Centre, const double Size)
	{
		if (Kind == EBackendWeaponNodeKind::Active || Kind == EBackendWeaponNodeKind::Upgrade)
		{
			return Painting::Circle(Centre, Size * 0.5);
		}

		if (Kind == EBackendWeaponNodeKind::Capstone)
		{
			const double Reach = Size * UE_DOUBLE_INV_SQRT_2;

			return {Centre + FVector2D(Reach, -Reach) * 0.5, Centre + FVector2D(Reach, 0.0), Centre + FVector2D(0.0, Reach),
				Centre - FVector2D(Reach, 0.0), Centre - FVector2D(0.0, Reach), Centre + FVector2D(Reach, -Reach) * 0.5};
		}

		const double Half = Size * 0.5;

		return {Centre + FVector2D(0.0, -Half), Centre + FVector2D(Half, -Half), Centre + FVector2D(Half, Half),
			Centre + FVector2D(-Half, Half), Centre + FVector2D(-Half, -Half), Centre + FVector2D(0.0, -Half)};
	}

	static void Trace(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry, const TArray<FVector2D>& Points,
		const FLinearColor& Colour, const float Thickness, const bool bDashed = false)
	{
		if (bDashed)
		{
			TArray<FVector2f> Narrow;

			for (const FVector2D& Point : Points)
			{
				Narrow.Add(FVector2f(Point));
			}

			FSlateDrawElement::MakeDashedLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Narrow),
				ESlateDrawEffect::None, Colour, Thickness, 5.0f * Geometry.Scale);

			return;
		}

		FSlateDrawElement::MakeLines(
			Elements, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Colour, true, Thickness);
	}

	/**
	 * A node's shape, its edge inside Size. As a brush where one will do, whose edges come out even, where lines along the
	 * pixels do not; a brush is neither dashed nor stood on its corner.
	 */
	static void Shape(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry,
		const EBackendWeaponNodeKind Kind, const FVector2D& Centre, const double Size, const FLinearColor& Fill,
		const FLinearColor& Edge, const float Thickness, const bool bDashed = false, const double Round = 6.0)
	{
		const bool bBrush = Kind != EBackendWeaponNodeKind::Capstone;

		if (bBrush)
		{
			const double Corner = Kind == EBackendWeaponNodeKind::Passive ? Round : Size * 0.5;
			const FSlateBrush Brush = bDashed ? Style::Rounded(Fill, Style::White(0.0f), 0.0f, Painting::Radii(Corner))
				: Style::Rounded(Fill, Edge, Thickness, Painting::Radii(Corner));

			Painting::Box(Elements, Layer, Geometry, Centre - FVector2D(Size * 0.5), FVector2D(Size), Brush);
		}
		else if (Fill.A > 0.0f)
		{
			Painting::Fill(Elements, Layer, Geometry, Outline(Kind, Centre, Size), Fill);
		}

		if (bDashed || !bBrush)
		{
			Trace(Elements, Layer + 1, Geometry, Outline(Kind, Centre, Size - Thickness), Edge, Thickness, bDashed);
		}
	}

	/** An ability on its way to a key, its node's picture under the mouse. */
	static USpaceMMOAbilityDrag* Carry(UWidget* From, APlayerController* Player, const FBackendWeaponNode* Node)
	{
		if (Node == nullptr)
		{
			return nullptr;
		}

		USpaceMMOAbilityDrag* const Operation = NewObject<USpaceMMOAbilityDrag>(From);
		Operation->NodeKey = Node->Key;
		Operation->Pivot = EDragPivot::CenterCenter;

		if (USpaceMMOTreeNodeWidget* const Picture =
			CreateWidget<USpaceMMOTreeNodeWidget>(Player, USpaceMMOTreeNodeWidget::StaticClass()))
		{
			constexpr double Size = 60.0;
			Picture->SetNode(nullptr, *Node, Size);
			Picture->SetState(ESpaceMMOTreeNodeState::Learned, FString(), false);

			// A painted widget wants no room of its own.
			USizeBox* const Box = NewObject<USizeBox>(Operation);
			Box->SetWidthOverride(Size + 2.0 * USpaceMMOTreeNodeWidget::Margin);
			Box->SetHeightOverride(Size + 2.0 * USpaceMMOTreeNodeWidget::Margin);
			Box->AddChild(Picture);

			Operation->DefaultDragVisual = Box;
		}

		return Operation;
	}
}

USpaceMMOTreeButton::USpaceMMOTreeButton()
{
	InitIsFocusable(false);
}

// ------------------------------------------------------------------------------------------------
// A node

USpaceMMOTreeNodeWidget::USpaceMMOTreeNodeWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// A user widget is made letting the mouse through to whatever is behind it.
	SetVisibilityInternal(ESlateVisibility::Visible);

	BadgeFont = FCoreStyle::GetDefaultFontStyle("Bold", SpaceMMO::Painting::Px(13.0f));
}

void USpaceMMOTreeNodeWidget::SetNode(USpaceMMOWeaponTreeScreen* InScreen, const FBackendWeaponNode& Node, const double InSize)
{
	Screen = InScreen;
	NodeKey = Node.Key;
	NodeName = Node.Name;
	Kind = Node.Kind;
	Icon = SpaceMMO::AbilityIcons::ForNode(Node);
	ShapeSize = InSize;
}

void USpaceMMOTreeNodeWidget::SetState(const ESpaceMMOTreeNodeState InState, const FString& InOnKey, const bool bInCanDrag)
{
	State = InState;
	OnKey = InOnKey;
	bCanDrag = bInCanDrag;
}

FString USpaceMMOTreeNodeWidget::Spoken() const
{
	static const TCHAR* const Words[] = {TEXT("locked"), TEXT("open"), TEXT("pending"), TEXT("learned")};

	return FString::Printf(TEXT("[node: %s, %s%s%s]"), *NodeName, Words[static_cast<int32>(State)],
		OnKey.IsEmpty() ? TEXT("") : TEXT(", "), *OnKey);
}

int32 USpaceMMOTreeNodeWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	using namespace SpaceMMO;

	const int32 Base = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, WidgetStyle, bParentEnabled);
	const FVector2D Centre = FVector2D(Geometry.GetLocalSize()) * 0.5;

	const bool bLearned = State == ESpaceMMOTreeNodeState::Learned;
	const bool bPending = State == ESpaceMMOTreeNodeState::Pending;
	const bool bLocked = State == ESpaceMMOTreeNodeState::Locked;
	const float Strength = bLocked ? 0.32f : 1.0f;

	const auto Ring = [&](const double Out, const FLinearColor& Colour, const float Thickness)
	{
		TreeParts::Shape(Elements, Base, Geometry, Kind, Centre, ShapeSize + 2.0 * Out + Thickness, Style::White(0.0f), Colour, Thickness,
			false, 6.0 + Out);
	};

	if (bMouseOver)
	{
		Ring(2.0, FLinearColor::White, 2.0f);
		Ring(5.5, Style::White(0.22f), 5.0f);
		Ring(9.5, Style::White(0.09f), 4.0f);
	}
	else if (bLearned)
	{
		Ring(2.5, Style::Ice(0.20f), 4.0f);
		Ring(6.0, Style::Ice(0.08f), 5.0f);
	}
	else if (bPending)
	{
		Ring(3.0, Style::Ice(0.15f), 4.0f);
	}

	const FLinearColor Fill = bLearned ? Style::Srgb(22, 40, 54, 0.95f) : Style::Srgb(10, 15, 22, 0.92f * Strength);
	const FLinearColor Edge = bLearned || bPending ? Style::Ice() : Style::White(0.35f * Strength);

	TreeParts::Shape(Elements, Base + 2, Geometry, Kind, Centre, ShapeSize, Fill, Edge, 1.5f, bPending || bLocked);

	const double IconSize = ShapeSize * 0.6;

	AbilityIcons::Paint(Elements, Base + 4, Geometry, Centre - FVector2D(IconSize * 0.5), IconSize, Icon,
		bLearned || bPending ? FLinearColor::White : Style::TextPrimary().CopyWithNewOpacity(0.72f * Strength));

	if (!OnKey.IsEmpty())
	{
		const FVector2D Badge(22.0);
		const FVector2D At = Centre + FVector2D(ShapeSize * 0.5 + 8.0) - Badge;
		const FSlateBrush Plate = Style::Rounded(Style::Ice(), Style::White(0.0f), 0.0f, Painting::Radii(3.0));

		Painting::Box(Elements, Base + 5, Geometry, At, Badge, Plate);
		Painting::Words(Elements, Base + 6, Geometry, At + Badge * 0.5, OnKey, BadgeFont, Style::Srgb(10, 15, 22));
	}

	return Base + 7;
}

void USpaceMMOTreeNodeWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Super::NativeOnMouseEnter(Geometry, Event);

	bMouseOver = true;

	// Let go of somewhere else since: that press was not a click on this.
	if (!Event.IsMouseButtonDown(EKeys::LeftMouseButton))
	{
		bPressed = false;
	}

	if (Screen.IsValid())
	{
		Screen->Hover(this);
	}
}

void USpaceMMOTreeNodeWidget::NativeOnMouseLeave(const FPointerEvent& Event)
{
	Super::NativeOnMouseLeave(Event);

	// A press is kept: off it and back on before letting go is still a click, as on any button.
	bMouseOver = false;

	if (Screen.IsValid())
	{
		Screen->Unhover(NodeKey);
	}
}

FReply USpaceMMOTreeNodeWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	bPressed = true;

	return bCanDrag ? FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton) : FReply::Handled();
}

FReply USpaceMMOTreeNodeWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	// Slate sends this in place of the second press: without it, the second of two quick clicks would be lost.
	return NativeOnMouseButtonDown(Geometry, Event);
}

FReply USpaceMMOTreeNodeWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}

	bPressed = false;

	if (Screen.IsValid())
	{
		Screen->Clicked(NodeKey);
	}

	return FReply::Handled();
}

void USpaceMMOTreeNodeWidget::NativeOnDragDetected(
	const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& OutOperation)
{
	Super::NativeOnDragDetected(Geometry, Event, OutOperation);

	bPressed = false;

	if (bCanDrag && Screen.IsValid())
	{
		OutOperation = SpaceMMO::TreeParts::Carry(this, GetOwningPlayer(), Screen->GetPlan().Find(NodeKey));
	}
}

// ------------------------------------------------------------------------------------------------
// A key

USpaceMMOAbilityKeyWidget::USpaceMMOAbilityKeyWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibilityInternal(ESlateVisibility::Visible);

	TagFont = FCoreStyle::GetDefaultFontStyle("Bold", SpaceMMO::Painting::Px(13.0f));
}

void USpaceMMOAbilityKeyWidget::SetKey(USpaceMMOWeaponTreeScreen* InScreen, const int32 InKeySlot)
{
	Screen = InScreen;
	KeySlot = InKeySlot;
}

FString USpaceMMOAbilityKeyWidget::Spoken() const
{
	return FString::Printf(TEXT("[key: %s, %s]"), USpaceMMOAbilitySystemComponent::SlotKey(KeySlot),
		NodeKey.IsEmpty() ? TEXT("nothing") : *NodeKey);
}

int32 USpaceMMOAbilityKeyWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	using namespace SpaceMMO;

	const int32 Base = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, WidgetStyle, bParentEnabled);

	const FSlateBrush Box = bIsDropTarget ? Style::Rounded(Style::Ice(0.10f), Style::Ice(), 1.5f, Painting::Radii(5.0))
		: Style::Rounded(Style::White(0.03f), Style::White(0.16f), 1.0f, Painting::Radii(5.0));

	Painting::Box(Elements, Base, Geometry, FVector2D::ZeroVector, FVector2D(BoxSize), Box);
	AbilityIcons::Paint(Elements, Base + 1, Geometry, FVector2D(10.0), BoxSize - 20.0, AbilityIcons::ForAbility(NodeKey),
		Style::TextPrimary());

	const FVector2D Tag(19.0, 17.0);
	const FSlateBrush Plate =
		Style::Rounded(Style::Srgb(242, 245, 250, 0.9f), Style::White(0.0f), 0.0f, FVector4(3.0, 0.0, 3.0, 0.0));

	Painting::Box(Elements, Base + 2, Geometry, FVector2D(-2.0), Tag, Plate);
	Painting::Words(Elements, Base + 3, Geometry, FVector2D(-2.0) + Tag * 0.5, USpaceMMOAbilitySystemComponent::SlotKey(KeySlot),
		TagFont, Style::Srgb(10, 15, 22));

	return Base + 4;
}

FReply USpaceMMOAbilityKeyWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return NodeKey.IsEmpty() || Event.GetEffectingButton() != EKeys::LeftMouseButton
		? FReply::Unhandled()
		: FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
}

void USpaceMMOAbilityKeyWidget::NativeOnDragDetected(
	const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& OutOperation)
{
	Super::NativeOnDragDetected(Geometry, Event, OutOperation);

	if (Screen.IsValid())
	{
		OutOperation = SpaceMMO::TreeParts::Carry(this, GetOwningPlayer(), Screen->GetPlan().Find(NodeKey));
	}
}

bool USpaceMMOAbilityKeyWidget::NativeOnDrop(
	const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	bIsDropTarget = false;

	const USpaceMMOAbilityDrag* const Carried = Cast<USpaceMMOAbilityDrag>(Operation);

	if (Carried == nullptr || !Screen.IsValid())
	{
		return false;
	}

	Screen->Equip(Carried->NodeKey, KeySlot);

	return true;
}

void USpaceMMOAbilityKeyWidget::NativeOnDragEnter(
	const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	Super::NativeOnDragEnter(Geometry, Event, Operation);

	bIsDropTarget = Cast<USpaceMMOAbilityDrag>(Operation) != nullptr;
}

void USpaceMMOAbilityKeyWidget::NativeOnDragLeave(const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	Super::NativeOnDragLeave(Event, Operation);

	bIsDropTarget = false;
}

// ------------------------------------------------------------------------------------------------
// The lines

int32 USpaceMMOTreeLinesWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 LayerId, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	using namespace SpaceMMO;

	const int32 Base = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, WidgetStyle, bParentEnabled);

	for (const FLine& Line : Lines)
	{
		const bool bPending = Line.State == ESpaceMMOTreeNodeState::Pending;
		const FLinearColor Colour = Line.State == ESpaceMMOTreeNodeState::Learned ? Style::Ice(0.8f)
			: bPending ? Style::Ice(0.5f) : Style::White(0.18f);

		TreeParts::Trace(Elements, Base, Geometry, {Line.From, Line.To}, Colour, 2.0f, bPending);
	}

	return Base + 1;
}
