#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"

struct FBackendWeaponNode;

/** The few shapes the painted parts of the interface are made of, in a widget's own units. */
namespace SpaceMMO::Painting
{
	/** A flat shape from its corners in order: any the first corner sees every side of, as a convex one is from all. */
	void Fill(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const TArray<FVector2D>& Corners,
		const FLinearColor& Colour);

	/** A brush at a place. */
	void Box(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const FVector2D& At, const FVector2D& Size,
		const FSlateBrush& Brush);

	/** Words with their middle at a place. */
	void Words(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const FVector2D& Middle, const FString& Text,
		const FSlateFontInfo& Font, const FLinearColor& Colour);

	/** The points of a circle, the first again at the end. */
	TArray<FVector2D> Circle(const FVector2D& Centre, double Radius);

	/** Every corner of a box rounded the same. */
	inline FVector4 Radii(const double Radius) { return FVector4(Radius, Radius, Radius, Radius); }

	/** A design's pixels as a font size: Slate counts in points, 96 to the inch. */
	constexpr float Px(const float Pixels) { return Pixels * 0.75f; }
}

/**
 * What abilities, passives and weapons are drawn as, on the ability bar and the weapon tree screen (task 231 step 4).
 *
 * Strokes rather than textures, so one drawing serves a 68-pixel slot and a 38-pixel one. <strong>They are the approved
 * mock's placeholders</strong>, not final art.
 */
namespace SpaceMMO::AbilityIcons
{
	/** A tree node's: its own, or an upgrade's chevron. None for a node nobody has drawn. */
	SPACEMMOBACKEND_API FName ForNode(const FBackendWeaponNode& Node);

	/** The same by key, for a node that is not an upgrade: what is on a key is an active. */
	SPACEMMOBACKEND_API FName ForAbility(const FString& NodeKey);

	/** A weapon's, by its item key or its skill's. None for none. */
	SPACEMMOBACKEND_API FName ForWeapon(const FString& Key);

	SPACEMMOBACKEND_API bool IsDrawn(FName Icon);

	/** Draws one into a square. Nothing for an icon that is not drawn. */
	void Paint(FSlateWindowElementList& Elements, int32 Layer, const FGeometry& Geometry, const FVector2D& At, double Size,
		FName Icon, const FLinearColor& Colour);
}
