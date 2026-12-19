#pragma once

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "SpaceMMOWeaponTreePlan.h"

#include "SpaceMMOWeaponTreeScreen.generated.h"

class UCanvasPanel;
class UImage;
class UTextBlock;
class USpaceMMOWeaponTreeScreen;

/** An ability being carried to a key. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOAbilityDrag : public UDragDropOperation
{
	GENERATED_BODY()

public:
	FString NodeKey;
};

/**
 * A button that never takes the keyboard. Slate presses a focused button on Enter, which here is Apply: a click on Reset
 * and then Enter would otherwise be the second press that confirms it.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOTreeButton : public UButton
{
	GENERATED_BODY()

public:
	USpaceMMOTreeButton();
};

/** One place in a tree: painted, clicked, and dragged if it is an ability learned. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOTreeNodeWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USpaceMMOTreeNodeWidget(const FObjectInitializer& ObjectInitializer);

	/** Room round the shape for its glow, its ring and the key's badge. */
	static constexpr double Margin = 14.0;

	/** What it is. A drag's picture has no screen, and takes no part in anything. */
	void SetNode(USpaceMMOWeaponTreeScreen* InScreen, const FBackendWeaponNode& Node, double InSize);

	void SetState(ESpaceMMOTreeNodeState InState, const FString& InOnKey, bool bInCanDrag);

	const FString& GetNodeKey() const { return NodeKey; }
	double GetShapeSize() const { return ShapeSize; }

	/** For the playtest driver, which finds things by their words: "[node: Pinpoint, learned, Q]". */
	FString Spoken() const;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnDragDetected(
		const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& OutOperation) override;

private:
	TWeakObjectPtr<USpaceMMOWeaponTreeScreen> Screen;
	FString NodeKey;
	FString NodeName;
	FName Icon;
	EBackendWeaponNodeKind Kind = EBackendWeaponNodeKind::Passive;
	double ShapeSize = 0.0;
	ESpaceMMOTreeNodeState State = ESpaceMMOTreeNodeState::Locked;
	FString OnKey;
	bool bCanDrag = false;
	bool bMouseOver = false;
	bool bPressed = false;
	FSlateFontInfo BadgeFont;
};

/** One of the three keys along the bottom: an ability is dropped on it, or carried from it to another. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOAbilityKeyWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USpaceMMOAbilityKeyWidget(const FObjectInitializer& ObjectInitializer);

	static constexpr double BoxSize = 64.0;

	void SetKey(USpaceMMOWeaponTreeScreen* InScreen, int32 InKeySlot);
	void SetAbility(const FString& InNodeKey) { NodeKey = InNodeKey; }

	/** "[key: Q, pinpoint]". */
	FString Spoken() const;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnDragDetected(
		const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& OutOperation) override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& Event, UDragDropOperation* Operation) override;

private:
	TWeakObjectPtr<USpaceMMOWeaponTreeScreen> Screen;

	/** 0 to 2 for Q, R and F. */
	int32 KeySlot = 0;

	FString NodeKey;
	bool bIsDropTarget = false;
	FSlateFontInfo TagFont;
};

/** The lines from actives to their upgrades, under the nodes. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOTreeLinesWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	struct FLine
	{
		FVector2D From;
		FVector2D To;
		ESpaceMMOTreeNodeState State;
	};

	TArray<FLine> Lines;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;
};

/**
 * A weapon's skill trees (task 231 step 4), opened by its row on the skills screen, as Joe approved the mock on
 * 17 December: the two trees side by side, points spent by clicking and sent by Apply, abilities learned dragged onto
 * Q, R and F.
 *
 * <strong>Built in C++, on the mock's own 1920 by 1080 pixels</strong>, where the other screens are laid out in
 * Blueprints. Most of it follows from the trees the API sends, and the rest is where the mock has it.
 *
 * <strong>It does not open or close itself</strong>; the player controller does, as with every other screen.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOWeaponTreeScreen : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows a weapon's trees, by its skill, and asks the API how they stand. */
	void Open(const FString& SkillKey);

	/** Forgets what was planned and not applied. */
	void Closed();

	/** A node was clicked. */
	void Clicked(const FString& NodeKey);

	/** The mouse is on a node, or off it. */
	void Hover(const USpaceMMOTreeNodeWidget* Node);
	void Unhover(const FString& NodeKey);

	/** Puts an ability on a key, at once: it spends nothing. */
	void Equip(const FString& NodeKey, int32 KeySlot);

	/** Spends what is planned. Enter. */
	UFUNCTION()
	void Apply();

	/** Asks whether to take every point back, then takes them. X. */
	UFUNCTION()
	void Reset();

	const FSpaceMMOWeaponTreePlan& GetPlan() const { return Plan; }

	/** Shows this, if it is the weapon asked for. */
	void ShowBuild(const FBackendWeaponBuild& Build);

	/** What to say of a refusal. */
	static FString RefusedLine(const FBackendFailure& Failure);

	/** Where a node's tooltip goes: beside it, on the side there is room, in the design's pixels. */
	static FVector2D TipAt(const FVector2D& NodeCentre, double NodeSize);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;

private:
	/** A tree's widgets that change. TreeWidgets keeps them. */
	struct FTree
	{
		FString Key;
		UTextBlock* Points = nullptr;
		UTextBlock* CapstoneNote = nullptr;
		USpaceMMOTreeLinesWidget* Lines = nullptr;
	};

	UFUNCTION()
	void Back();

	UFUNCTION()
	void TabPressed();

	/** Everything that is there whichever weapon is shown. */
	void BuildFrame();
	void BuildKeys();
	void BuildTip();

	/** Makes the trees' widgets again when the nodes are not the ones they were made for. */
	void BuildTrees();

	/** Says everything again from the plan. */
	void Refresh();
	void RefreshTabs();
	void RefreshTip();

	/** Both ends of a request that changes something: the build it left, or why not. */
	void Changed(const FBackendWeaponBuild& Build);
	void Refused(const FBackendFailure& Failure);
	TFunction<void(const FBackendWeaponBuild&)> WhenChanged();
	TFunction<void(const FBackendFailure&)> WhenRefused();

	UTextBlock* AddText(class UPanelWidget* Parent, const FString& Words, float Pixels, const FLinearColor& Colour,
		bool bBold = false, float SpacingPixels = 0.0f);

	/** Puts something on the stage, as large as it wants to be unless told. */
	void Place(UWidget* Widget, const FVector2D& At, const FVector2D& Size = FVector2D::ZeroVector,
		const FVector2D& Alignment = FVector2D::ZeroVector, int32 ZOrder = 0);

	UButton* AddButton(const FString& Key, const FVector2D& At, double AlignX, bool bPrimary, const FVector4& Radii,
		TObjectPtr<UTextBlock>& OutWords);
	UImage* AddBlock(const FLinearColor& Colour, const FVector2D& At, const FVector2D& Size, int32 ZOrder = 0);

	class USpaceMMOBackendClient* Client() const;

	FSpaceMMOWeaponTreePlan Plan;

	/** The weapon shown, by its skill. */
	FString Weapon;

	/** The node the mouse is on, and where that is. */
	FString Hovered;
	FVector2D HoveredAt = FVector2D::ZeroVector;
	double HoveredSize = 0.0;

	/** A request is out: nothing else is sent until it is answered. */
	bool bWaiting = false;

	/** Reset was pressed once, and the next press is the one. */
	bool bConfirmingReset = false;

	/** What the tabs and the trees were last made from. */
	FString SkillsSignature;
	FString NodesSignature;

	TArray<FTree> Trees;

	/** The weapon each tab shows, in order. */
	TArray<FString> TabWeapons;

	UPROPERTY()
	TObjectPtr<UCanvasPanel> Stage;

	UPROPERTY()
	TObjectPtr<class UHorizontalBox> Tabs;

	UPROPERTY()
	TArray<TObjectPtr<UButton>> TabButtons;

	UPROPERTY()
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY()
	TObjectPtr<UTextBlock> LevelText;

	UPROPERTY()
	TObjectPtr<class UProgressBar> LevelBar;

	UPROPERTY()
	TObjectPtr<UTextBlock> PointsText;

	UPROPERTY()
	TObjectPtr<UTextBlock> SpentText;

	UPROPERTY()
	TArray<TObjectPtr<UWidget>> TreeWidgets;

	UPROPERTY()
	TArray<TObjectPtr<USpaceMMOTreeNodeWidget>> Nodes;

	UPROPERTY()
	TArray<TObjectPtr<USpaceMMOAbilityKeyWidget>> Keys;

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> KeyNames;

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> KeyNotes;

	UPROPERTY()
	TObjectPtr<UButton> BackButton;

	UPROPERTY()
	TObjectPtr<UButton> ResetButton;

	UPROPERTY()
	TObjectPtr<UButton> ApplyButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> BackWords;

	UPROPERTY()
	TObjectPtr<UTextBlock> ResetWords;

	UPROPERTY()
	TObjectPtr<UTextBlock> ApplyWords;

	UPROPERTY()
	TObjectPtr<class UBorder> Tip;

	UPROPERTY()
	TObjectPtr<UTextBlock> TipName;

	UPROPERTY()
	TObjectPtr<UTextBlock> TipKind;

	UPROPERTY()
	TObjectPtr<UTextBlock> TipEffect;

	UPROPERTY()
	TObjectPtr<UTextBlock> TipState;
};
