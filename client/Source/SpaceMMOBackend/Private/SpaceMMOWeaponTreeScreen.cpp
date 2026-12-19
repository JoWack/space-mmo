#include "SpaceMMOWeaponTreeScreen.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "SpaceMMOAbilityIcons.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOPanelRow.h"
#include "SpaceMMOPlayerController.h"
#include "SpaceMMOStyle.h"

/** The approved mock's layout. */
namespace SpaceMMO::TreeLayout
{
	static const FVector2D Design(1920.0, 1080.0);
	static const FVector2D PanelAt(160.0, 60.0);
	static const FVector2D PanelSize(1600.0, 960.0);
	static constexpr double LeftEdge = 200.0;
	static constexpr double RightEdge = 1720.0;
	static constexpr double TreesTop = 250.0;
	static constexpr double TreeLefts[] = {200.0, 1020.0};
	static constexpr double KeysTop = 828.0;
	static constexpr double ButtonsTop = 948.0;
	static constexpr double ButtonHeight = 46.0;
	static constexpr double TipWidth = 360.0;
	static const FVector2D ToTheRight(1.0, 0.0);
}

TSharedRef<SWidget> USpaceMMOWeaponTreeScreen::RebuildWidget()
{
	if (WidgetTree != nullptr && WidgetTree->RootWidget == nullptr)
	{
		BuildFrame();
	}

	return Super::RebuildWidget();
}

// ------------------------------------------------------------------------------------------------
// Making it

UTextBlock* USpaceMMOWeaponTreeScreen::AddText(UPanelWidget* Parent, const FString& Words, const float Pixels,
	const FLinearColor& Colour, const bool bBold, const float SpacingPixels)
{
	UTextBlock* const Text = WidgetTree->ConstructWidget<UTextBlock>();

	FSlateFontInfo Font = Text->GetFont();
	Font.TypefaceFontName = bBold ? TEXT("Bold") : TEXT("Regular");
	Font.Size = SpaceMMO::Painting::Px(Pixels);

	// Letter spacing is in thousandths of the font's size.
	Font.LetterSpacing = FMath::RoundToInt32(SpacingPixels / Pixels * 1000.0f);

	Text->SetFont(Font);
	Text->SetColorAndOpacity(FSlateColor(Colour));
	Text->SetText(FText::FromString(Words));
	Text->SetVisibility(ESlateVisibility::HitTestInvisible);

	if (Parent != nullptr)
	{
		Parent->AddChild(Text);
	}

	return Text;
}

void USpaceMMOWeaponTreeScreen::Place(
	UWidget* Widget, const FVector2D& At, const FVector2D& Size, const FVector2D& Alignment, const int32 ZOrder)
{
	UCanvasPanelSlot* const In = Stage->AddChildToCanvas(Widget);

	In->SetPosition(At);
	In->SetAlignment(Alignment);
	In->SetZOrder(ZOrder);
	In->SetAutoSize(Size.IsZero());

	if (!Size.IsZero())
	{
		In->SetSize(Size);
	}
}

UImage* USpaceMMOWeaponTreeScreen::AddBlock(
	const FLinearColor& Colour, const FVector2D& At, const FVector2D& Size, const int32 ZOrder)
{
	UImage* const Block = WidgetTree->ConstructWidget<UImage>();
	Block->SetBrush(SpaceMMO::Style::Solid(Colour, Size));
	Block->SetVisibility(ESlateVisibility::HitTestInvisible);
	Place(Block, At, Size, FVector2D::ZeroVector, ZOrder);

	return Block;
}

UButton* USpaceMMOWeaponTreeScreen::AddButton(const FString& Key, const FVector2D& At, const double AlignX, const bool bPrimary,
	const FVector4& Radii, TObjectPtr<UTextBlock>& OutWords)
{
	using namespace SpaceMMO;

	FButtonStyle Look = Style::ButtonStyle(bPrimary);

	for (FSlateBrush* const Brush : {&Look.Normal, &Look.Hovered, &Look.Pressed, &Look.Disabled})
	{
		Brush->OutlineSettings.CornerRadii = Radii;
	}

	Look.SetNormalPadding(FMargin(26.0f, 0.0f));
	Look.SetPressedPadding(FMargin(26.0f, 1.0f, 26.0f, 0.0f));

	USpaceMMOTreeButton* const Button = WidgetTree->ConstructWidget<USpaceMMOTreeButton>();
	Button->SetStyle(Look);

	USizeBox* const Tall = WidgetTree->ConstructWidget<USizeBox>();
	Tall->SetHeightOverride(TreeLayout::ButtonHeight);
	Button->AddChild(Tall);

	UHorizontalBox* const Line = WidgetTree->ConstructWidget<UHorizontalBox>();
	Tall->AddChild(Line);

	UBorder* const Cap = WidgetTree->ConstructWidget<UBorder>();
	Cap->SetBrush(Style::Rounded(Style::White(0.0f), Style::White(0.16f), 1.0f, Painting::Radii(3.0)));
	Cap->SetPadding(FMargin(5.0f, 1.0f));
	AddText(Cap, Key, 13.0f, Style::TextSecondary());

	UHorizontalBoxSlot* const CapSlot = Line->AddChildToHorizontalBox(Cap);
	CapSlot->SetVerticalAlignment(VAlign_Center);
	CapSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));

	OutWords = AddText(nullptr, FString(), 18.0f, Style::TextPrimary(), false, 1.0f);
	Line->AddChildToHorizontalBox(OutWords)->SetVerticalAlignment(VAlign_Center);

	Place(Button, At, FVector2D::ZeroVector, FVector2D(AlignX, 0.0));

	return Button;
}

void USpaceMMOWeaponTreeScreen::BuildFrame()
{
	using namespace SpaceMMO;
	using namespace SpaceMMO::TreeLayout;

	UOverlay* const Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;

	const auto Fill = [Root](UWidget* Widget)
	{
		UOverlaySlot* const In = Root->AddChildToOverlay(Widget);
		In->SetHorizontalAlignment(HAlign_Fill);
		In->SetVerticalAlignment(VAlign_Fill);
	};

	// Darker than behind the other panels: this one is read, not glanced at.
	UImage* const Dim = WidgetTree->ConstructWidget<UImage>();
	Dim->SetBrush(Style::Solid(FLinearColor(0.0f, 0.0f, 0.0f, 0.38f), FVector2D(32.0)));
	Dim->SetVisibility(ESlateVisibility::HitTestInvisible);
	Fill(Dim);

	// The design's own pixels, all made smaller together on a screen too narrow for them.
	UScaleBox* const Fit = WidgetTree->ConstructWidget<UScaleBox>();
	Fit->SetStretch(EStretch::ScaleToFit);
	Fit->SetStretchDirection(EStretchDirection::DownOnly);
	Fill(Fit);

	USizeBox* const Sized = WidgetTree->ConstructWidget<USizeBox>();
	Sized->SetWidthOverride(Design.X);
	Sized->SetHeightOverride(Design.Y);
	Fit->AddChild(Sized);

	Stage = WidgetTree->ConstructWidget<UCanvasPanel>();
	Sized->AddChild(Stage);

	UBorder* const Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrush(Style::Glass());
	Place(Panel, PanelAt, PanelSize);

	const FLinearColor Bracket = Style::White(0.55f);
	AddBlock(Bracket, PanelAt, FVector2D(22.0, 2.0));
	AddBlock(Bracket, PanelAt, FVector2D(2.0, 22.0));
	AddBlock(Bracket, PanelAt + PanelSize - FVector2D(22.0, 2.0), FVector2D(22.0, 2.0));
	AddBlock(Bracket, PanelAt + PanelSize - FVector2D(2.0, 22.0), FVector2D(2.0, 22.0));

	Place(AddText(nullptr, TEXT("SKILLS \u203A WEAPONS"), 15.0f, Style::TextSecondary(), false, 2.4f), FVector2D(LeftEdge, 72.0));

	Tabs = WidgetTree->ConstructWidget<UHorizontalBox>();
	Place(Tabs, FVector2D(LeftEdge, 96.0));

	// One line, so a longer weapon's name moves the level along rather than running under it.
	UHorizontalBox* const Title = WidgetTree->ConstructWidget<UHorizontalBox>();
	TitleText = AddText(Title, FString(), 34.0f, Style::TextPrimary(), false, 1.0f);
	LevelText = AddText(nullptr, FString(), 15.0f, Style::TextSecondary());

	UHorizontalBoxSlot* const LevelSlot = Title->AddChildToHorizontalBox(LevelText);
	LevelSlot->SetVerticalAlignment(VAlign_Bottom);
	LevelSlot->SetPadding(FMargin(28.0f, 0.0f, 0.0f, 6.0f));
	Place(Title, FVector2D(LeftEdge, 148.0));

	LevelBar = WidgetTree->ConstructWidget<UProgressBar>();
	PanelLook::ApplyBar(LevelBar);
	LevelBar->SetVisibility(ESlateVisibility::HitTestInvisible);
	Place(LevelBar, FVector2D(LeftEdge, 204.0), FVector2D(900.0, 5.0));

	Place(AddText(nullptr, TEXT("POINTS TO SPEND"), 15.0f, Style::TextSecondary(), false, 2.4f), FVector2D(RightEdge, 138.0),
		FVector2D::ZeroVector, ToTheRight);
	PointsText = AddText(nullptr, FString(), 40.0f, Style::Ice(), true);
	Place(PointsText, FVector2D(RightEdge, 154.0), FVector2D::ZeroVector, ToTheRight);
	SpentText = AddText(nullptr, FString(), 15.0f, Style::TextSecondary());
	Place(SpentText, FVector2D(RightEdge, 204.0), FVector2D::ZeroVector, ToTheRight);

	BuildKeys();

	BackButton = AddButton(TEXT("Esc"), FVector2D(LeftEdge, ButtonsTop), 0.0, false, FVector4(0.0, 0.0, 0.0, 12.0), BackWords);
	BackButton->OnClicked.AddDynamic(this, &USpaceMMOWeaponTreeScreen::Back);
	BackWords->SetText(FText::FromString(TEXT("Back")));

	ResetButton = AddButton(TEXT("X"), FVector2D(350.0, ButtonsTop), 0.0, false, Painting::Radii(0.0), ResetWords);
	ResetButton->OnClicked.AddDynamic(this, &USpaceMMOWeaponTreeScreen::Reset);

	ApplyButton = AddButton(TEXT("Enter"), FVector2D(RightEdge, ButtonsTop), 1.0, true, Style::ButtonCorners(), ApplyWords);
	ApplyButton->OnClicked.AddDynamic(this, &USpaceMMOWeaponTreeScreen::Apply);

	BuildTip();
	Refresh();
}

void USpaceMMOWeaponTreeScreen::BuildKeys()
{
	using namespace SpaceMMO;
	using namespace SpaceMMO::TreeLayout;

	AddBlock(Style::White(0.16f), FVector2D(LeftEdge, 808.0), FVector2D(RightEdge - LeftEdge, 1.0));
	Place(AddText(nullptr, TEXT("EQUIPPED"), 15.0f, Style::TextSecondary(), false, 2.4f), FVector2D(LeftEdge, 834.0));

	UTextBlock* const Hint = AddText(nullptr, TEXT("Drag a learned ability onto a key"), 14.0f, Style::TextSecondary());
	Hint->SetAutoWrapText(true);
	Place(Hint, FVector2D(LeftEdge, 854.0), FVector2D(160.0, 40.0));

	for (int32 KeySlot = 0; KeySlot < FBackendWeaponBuild::SlotCount; ++KeySlot)
	{
		const double Left = 388.0 + KeySlot * 250.0;

		USpaceMMOAbilityKeyWidget* const Key = WidgetTree->ConstructWidget<USpaceMMOAbilityKeyWidget>();
		Key->SetKey(this, KeySlot);
		Place(Key, FVector2D(Left, KeysTop), FVector2D(USpaceMMOAbilityKeyWidget::BoxSize));
		Keys.Add(Key);

		KeyNames.Add(AddText(nullptr, FString(), 16.0f, Style::TextPrimary()));
		Place(KeyNames.Last(), FVector2D(Left + 82.0, KeysTop + 12.0));
		KeyNotes.Add(AddText(nullptr, FString(), 14.0f, Style::TextSecondary()));
		Place(KeyNotes.Last(), FVector2D(Left + 82.0, KeysTop + 33.0));
	}
}

void USpaceMMOWeaponTreeScreen::BuildTip()
{
	using namespace SpaceMMO;

	constexpr float Side = 18.0f;

	// Over everything, and never in the mouse's way.
	Tip = WidgetTree->ConstructWidget<UBorder>();
	Tip->SetBrush(Style::PromptGlass());
	Tip->SetPadding(FMargin(Side, 16.0f));
	Tip->SetVisibility(ESlateVisibility::Collapsed);

	USizeBox* const Wide = WidgetTree->ConstructWidget<USizeBox>();
	Wide->SetWidthOverride(TreeLayout::TipWidth - 2.0f * Side);
	Tip->AddChild(Wide);

	UVerticalBox* const Lines = WidgetTree->ConstructWidget<UVerticalBox>();
	Wide->AddChild(Lines);

	TipName = AddText(Lines, FString(), 22.0f, Style::TextPrimary(), true);

	TipKind = AddText(nullptr, FString(), 13.0f, Style::Ice(), false, 2.0f);
	TipKind->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
	Lines->AddChildToVerticalBox(TipKind)->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 10.0f));

	TipEffect = AddText(Lines, FString(), 17.0f, Style::TextPrimary());
	TipEffect->SetAutoWrapText(true);
	TipEffect->SetLineHeightPercentage(1.15f);

	UImage* const Rule = WidgetTree->ConstructWidget<UImage>();
	Rule->SetBrush(Style::Solid(Style::White(0.16f), FVector2D(1.0, 1.0)));
	Lines->AddChildToVerticalBox(Rule)->SetPadding(FMargin(0.0f, 12.0f, 0.0f, 8.0f));

	TipState = AddText(Lines, FString(), 15.0f, Style::TextSecondary());
	TipState->SetAutoWrapText(true);

	Place(Tip, FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, 100);
}

void USpaceMMOWeaponTreeScreen::BuildTrees()
{
	using namespace SpaceMMO;
	using namespace SpaceMMO::TreeLayout;

	constexpr double TreeWidth = FSpaceMMOWeaponTreePlan::TreeWidth;

	FString Signature = Plan.GetBuild().SkillKey;

	for (const FBackendWeaponNode& Node : Plan.GetBuild().Nodes)
	{
		Signature += TEXT("|") + Node.TreeKey + TEXT(".") + Node.Key;
	}

	if (Signature == NodesSignature)
	{
		return;
	}

	NodesSignature = Signature;

	for (UWidget* const Widget : TreeWidgets)
	{
		Widget->RemoveFromParent();
	}

	TreeWidgets.Reset();
	Nodes.Reset();
	Trees.Reset();

	const auto Keep = [this](UWidget* Widget, const FVector2D& At, const FVector2D& Size = FVector2D::ZeroVector,
		const FVector2D& Alignment = FVector2D::ZeroVector, const int32 ZOrder = 1)
	{
		Place(Widget, At, Size, Alignment, ZOrder);
		TreeWidgets.Add(Widget);
	};

	for (const FString& TreeKey : Plan.Trees())
	{
		// Two to a weapon (ADR-0015), which the API holds its content to.
		if (Trees.Num() >= UE_ARRAY_COUNT(TreeLefts))
		{
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Weapon tree: %s has more trees than the screen has room for."),
				*Plan.GetBuild().Name);

			break;
		}

		const FVector2D At(TreeLefts[Trees.Num()], TreesTop);
		const TArray<FSpaceMMOWeaponTreePlan::FPlace> Places = Plan.PlacesIn(TreeKey);

		if (Places.IsEmpty())
		{
			continue;
		}

		FTree& Tree = Trees.AddDefaulted_GetRef();
		Tree.Key = TreeKey;

		UHorizontalBox* const Head = WidgetTree->ConstructWidget<UHorizontalBox>();
		AddText(Head, Places[0].Node->TreeName.ToUpper(), 24.0f, Style::TextPrimary(), true, 3.0f);
		UTextBlock* const Theme = AddText(nullptr, Places[0].Node->TreeTheme, 16.0f, Style::TextSecondary());
		UHorizontalBoxSlot* const ThemeSlot = Head->AddChildToHorizontalBox(Theme);
		ThemeSlot->SetVerticalAlignment(VAlign_Bottom);
		ThemeSlot->SetPadding(FMargin(14.0f, 0.0f, 0.0f, 3.0f));
		Keep(Head, At);

		Tree.Points = AddText(nullptr, FString(), 16.0f, Style::TextSecondary());
		Keep(Tree.Points, At + FVector2D(TreeWidth, 8.0), FVector2D::ZeroVector, ToTheRight);
		TreeWidgets.Add(AddBlock(Style::White(0.16f), At + FVector2D(0.0, 37.0), FVector2D(TreeWidth, 1.0), 1));

		const TPair<double, const TCHAR*> Rows[] = {
			{60.0, TEXT("ABILITIES")}, {252.0, TEXT("PASSIVES")}, {370.0, TEXT("CAPSTONE")}};

		for (const TPair<double, const TCHAR*>& Row : Rows)
		{
			Keep(AddText(nullptr, Row.Value, 13.0f, Style::TextSecondary().CopyWithNewOpacity(0.8f), false, 2.0f),
				At + FVector2D(0.0, Row.Key));
		}

		Tree.Lines = WidgetTree->ConstructWidget<USpaceMMOTreeLinesWidget>();
		Tree.Lines->SetVisibility(ESlateVisibility::HitTestInvisible);
		Keep(Tree.Lines, At, FVector2D(TreeWidth, 560.0));

		for (const FSpaceMMOWeaponTreePlan::FPlace& Each : Places)
		{
			// A capstone stands on its corner, so it is as wide as its square is across.
			const double Across = Each.Size * (Each.Node->Kind == EBackendWeaponNodeKind::Capstone ? UE_DOUBLE_SQRT_2 : 1.0);

			USpaceMMOTreeNodeWidget* const Node = WidgetTree->ConstructWidget<USpaceMMOTreeNodeWidget>();
			Node->SetNode(this, *Each.Node, Each.Size);
			Keep(Node, At + Each.Centre, FVector2D(Across + 2.0 * USpaceMMOTreeNodeWidget::Margin), FVector2D(0.5), 2);
			Nodes.Add(Node);
		}

		Tree.CapstoneNote = AddText(nullptr, FString(), 14.0f, Style::TextSecondary());
		Keep(Tree.CapstoneNote, At + FVector2D(TreeWidth * 0.5, 516.0), FVector2D::ZeroVector, FVector2D(0.5, 0.0));
	}
}

// ------------------------------------------------------------------------------------------------
// Saying how it stands

void USpaceMMOWeaponTreeScreen::RefreshTabs()
{
	using namespace SpaceMMO;

	const USpaceMMOBackendClient* const Backend = Client();

	if (Backend == nullptr || Tabs == nullptr)
	{
		return;
	}

	FString Signature = Weapon;

	for (const FBackendSkill& Skill : Backend->GetSkills())
	{
		if (Skill.bHasTree)
		{
			Signature += FString::Printf(TEXT("|%s %d %lld"), *Skill.Key, Skill.Level, Skill.Xp);
		}
	}

	if (Signature == SkillsSignature)
	{
		return;
	}

	SkillsSignature = Signature;
	Tabs->ClearChildren();
	TabButtons.Reset();
	TabWeapons.Reset();

	for (const FBackendSkill& Skill : Backend->GetSkills())
	{
		if (!Skill.bHasTree)
		{
			continue;
		}

		const bool bShown = Skill.Key == Weapon;

		FButtonStyle Look;
		Look.SetNormal(Style::TabBrush(bShown));
		Look.SetHovered(bShown ? Style::TabBrush(true) : Style::RowBrush(Style::ERowLook::Hovered));
		Look.SetPressed(Style::TabBrush(true));
		Look.SetNormalPadding(FMargin(16.0f, 8.0f));
		Look.SetPressedPadding(FMargin(16.0f, 8.0f));

		USpaceMMOTreeButton* const Tab = WidgetTree->ConstructWidget<USpaceMMOTreeButton>();
		Tab->SetStyle(Look);
		Tab->OnClicked.AddDynamic(this, &USpaceMMOWeaponTreeScreen::TabPressed);

		UHorizontalBox* const Line = WidgetTree->ConstructWidget<UHorizontalBox>();
		Tab->AddChild(Line);
		AddText(Line, Skill.Name, 17.0f, bShown ? Style::TextPrimary() : Style::TextSecondary());
		UTextBlock* const Level =
			AddText(nullptr, FString::FromInt(Skill.Level), 17.0f, bShown ? Style::Ice() : Style::TextSecondary());
		Line->AddChildToHorizontalBox(Level)->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));

		Tabs->AddChildToHorizontalBox(Tab)->SetPadding(FMargin(0.0f, 0.0f, 6.0f, 0.0f));
		TabButtons.Add(Tab);
		TabWeapons.Add(Skill.Key);

		if (bShown)
		{
			TitleText->SetText(FText::FromString(Skill.Name.ToUpper()));
			LevelBar->SetPercent(FMath::Clamp(Skill.ProgressToNextLevel, 0.0f, 1.0f));
			LevelText->SetText(Plan.GetBuild().Nodes.IsEmpty()
				? FText::GetEmpty() : FText::FromString(Plan.LevelLine(Skill.ProgressToNextLevel)));
		}
	}
}

void USpaceMMOWeaponTreeScreen::Refresh()
{
	using namespace SpaceMMO;

	if (Stage == nullptr)
	{
		return;
	}

	BuildTrees();

	// The level line is the build's as well as the skill's.
	SkillsSignature.Reset();
	RefreshTabs();

	const auto Say = [](UTextBlock* Text, const FString& Words) { Text->SetText(FText::FromString(Words)); };
	const bool bHere = !Plan.GetBuild().Nodes.IsEmpty();

	Say(PointsText, bHere ? FString::FromInt(Plan.PointsLeft()) : FString());
	Say(SpentText, bHere ? Plan.SpentLine() : FString());

	for (USpaceMMOTreeNodeWidget* const Node : Nodes)
	{
		const FString& Key = Node->GetNodeKey();
		Node->SetState(Plan.StateOf(Key), Plan.KeyOf(Key), Plan.CanEquip(Key));
	}

	for (FTree& Tree : Trees)
	{
		Say(Tree.Points, Plan.PointsLine(Tree.Key));
		Say(Tree.CapstoneNote, Plan.CapstoneLine(Tree.Key));
		Tree.Lines->Lines.Reset();

		const TArray<FSpaceMMOWeaponTreePlan::FPlace> Places = Plan.PlacesIn(Tree.Key);

		for (const FSpaceMMOWeaponTreePlan::FPlace& Upgrade : Places)
		{
			const FSpaceMMOWeaponTreePlan::FPlace* const Of = Upgrade.Node->Upgrades.IsEmpty() ? nullptr
				: Places.FindByPredicate([&Upgrade](const FSpaceMMOWeaponTreePlan::FPlace& Other)
					{ return Other.Node->Key == Upgrade.Node->Upgrades; });

			if (Of != nullptr)
			{
				// From edge to edge: a locked node is faint enough to see a line through.
				const FVector2D Way = (Upgrade.Centre - Of->Centre).GetSafeNormal();
				Tree.Lines->Lines.Add({Of->Centre + Way * Of->Size * 0.5, Upgrade.Centre - Way * Upgrade.Size * 0.5,
					Plan.StateOf(Upgrade.Node->Key)});
			}
		}
	}

	for (int32 KeySlot = 0; KeySlot < Keys.Num(); ++KeySlot)
	{
		const FString On = Plan.GetBuild().Equipped.IsValidIndex(KeySlot) ? Plan.GetBuild().Equipped[KeySlot] : FString();
		const FBackendWeaponNode* const Node = Plan.Find(On);

		Keys[KeySlot]->SetAbility(On);
		Say(KeyNames[KeySlot], Node != nullptr ? Node->Name : FString(TEXT("Empty")));
		Say(KeyNotes[KeySlot], Node != nullptr ? Plan.OnKeyLine(*Node) : FString());
		KeyNames[KeySlot]->SetColorAndOpacity(FSlateColor(Node != nullptr ? Style::TextPrimary() : Style::TextSecondary()));
	}

	const auto Enable = [](UButton* Button, UTextBlock* Words, const bool bEnabled)
	{
		Button->SetIsEnabled(bEnabled);
		Words->SetOpacity(bEnabled ? 1.0f : 0.4f);
	};

	Say(ApplyWords, Plan.ApplyLine());
	Enable(ApplyButton, ApplyWords, !bWaiting && !Plan.GetPending().IsEmpty());
	Say(ResetWords, Plan.ResetLine(bConfirmingReset));
	Enable(ResetButton, ResetWords, !bWaiting && (!Plan.GetBuild().Taken.IsEmpty() || !Plan.GetPending().IsEmpty()));

	RefreshTip();
}

FVector2D USpaceMMOWeaponTreeScreen::TipAt(const FVector2D& NodeCentre, const double NodeSize)
{
	using namespace SpaceMMO::TreeLayout;

	constexpr double Gap = 16.0;
	const double Half = NodeSize * 0.5;

	double X = NodeCentre.X + Half + Gap;

	if (X + TipWidth > PanelAt.X + PanelSize.X - 20.0)
	{
		X = NodeCentre.X - Half - Gap - TipWidth;
	}

	return FVector2D(X, FMath::Min(NodeCentre.Y - Half - 10.0, 800.0));
}

void USpaceMMOWeaponTreeScreen::RefreshTip()
{
	const FBackendWeaponNode* const Node = Hovered.IsEmpty() ? nullptr : Plan.Find(Hovered);

	Tip->SetVisibility(Node != nullptr ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	if (Node == nullptr)
	{
		return;
	}

	TipName->SetText(FText::FromString(Node->Name));
	TipKind->SetText(FText::FromString(Plan.KindLine(*Node)));
	TipEffect->SetText(FText::FromString(Node->Effect));
	TipState->SetText(FText::FromString(Plan.StateLine(*Node)));

	CastChecked<UCanvasPanelSlot>(Tip->Slot)->SetPosition(TipAt(HoveredAt, HoveredSize));
}

void USpaceMMOWeaponTreeScreen::Hover(const USpaceMMOTreeNodeWidget* Node)
{
	if (const UCanvasPanelSlot* const In = Cast<UCanvasPanelSlot>(Node->Slot))
	{
		Hovered = Node->GetNodeKey();
		HoveredAt = In->GetPosition();
		HoveredSize = Node->GetShapeSize();
		RefreshTip();
	}
}

void USpaceMMOWeaponTreeScreen::Unhover(const FString& NodeKey)
{
	// Not whatever the mouse has reached since: leaving one is said after arriving at the next.
	if (Hovered == NodeKey)
	{
		Hovered.Reset();
		RefreshTip();
	}
}

void USpaceMMOWeaponTreeScreen::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	// Experience arrives while it is open.
	RefreshTabs();
}

// ------------------------------------------------------------------------------------------------
// Asking the API

USpaceMMOBackendClient* USpaceMMOWeaponTreeScreen::Client() const
{
	const UGameInstance* const Game = GetGameInstance();

	return Game != nullptr ? Game->GetSubsystem<USpaceMMOBackendClient>() : nullptr;
}

void USpaceMMOWeaponTreeScreen::Open(const FString& SkillKey)
{
	// Another weapon's must not stand under this one's name while the API answers.
	if (SkillKey != Weapon)
	{
		Plan = FSpaceMMOWeaponTreePlan();
	}

	Weapon = SkillKey;
	Hovered.Reset();
	bConfirmingReset = false;
	bWaiting = false;
	Refresh();

	USpaceMMOBackendClient* const Backend = Client();

	if (Backend == nullptr || Backend->GetSelectedCharacterId() == 0)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Weapon tree: nobody is signed in here."));

		return;
	}

	Backend->FetchWeaponBuild(Backend->GetSelectedCharacterId(), SkillKey,
		[Weak = TWeakObjectPtr<USpaceMMOWeaponTreeScreen>(this)](const FBackendWeaponBuild& Build)
		{
			// An answer that a change has overtaken says how things stood before it.
			if (Weak.IsValid() && !Weak->bWaiting)
			{
				Weak->ShowBuild(Build);
			}
		},
		WhenRefused());
}

void USpaceMMOWeaponTreeScreen::Closed()
{
	Plan.ClearPending();
	Hovered.Reset();
	bConfirmingReset = false;
}

void USpaceMMOWeaponTreeScreen::ShowBuild(const FBackendWeaponBuild& Build)
{
	// An answer for the weapon shown before this one.
	if (Build.SkillKey != Weapon)
	{
		return;
	}

	Plan.SetBuild(Build);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Weapon tree: %s shown, level %d, %d of %d points left, on the keys: %s."),
		*Build.Name, Build.Level, Plan.PointsLeft(), Build.Points, *FString::Join(Build.Equipped, TEXT(", ")));

	Refresh();
}

TFunction<void(const FBackendWeaponBuild&)> USpaceMMOWeaponTreeScreen::WhenChanged()
{
	return [Weak = TWeakObjectPtr<USpaceMMOWeaponTreeScreen>(this)](const FBackendWeaponBuild& Build)
	{
		if (Weak.IsValid())
		{
			Weak->Changed(Build);
		}
	};
}

TFunction<void(const FBackendFailure&)> USpaceMMOWeaponTreeScreen::WhenRefused()
{
	return [Weak = TWeakObjectPtr<USpaceMMOWeaponTreeScreen>(this)](const FBackendFailure& Failure)
	{
		if (Weak.IsValid())
		{
			Weak->Refused(Failure);
		}
	};
}

void USpaceMMOWeaponTreeScreen::Changed(const FBackendWeaponBuild& Build)
{
	bWaiting = false;
	ShowBuild(Build);

	ASpaceMMOPlayerController* const Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer());

	if (Controller == nullptr)
	{
		return;
	}

	// The game server grants the abilities; this machine cannot. In a ship there is none to ask, and stepping out reads
	// them anyway.
	if (USpaceMMOCombatComponent* const Combat = Controller->GetPawn() != nullptr
		? Controller->GetPawn()->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
	{
		Combat->RequestLoadoutRefresh();
	}

	// A reset may have been paid for.
	Controller->RefreshCharacterState();
}

FString USpaceMMOWeaponTreeScreen::RefusedLine(const FBackendFailure& Failure)
{
	if (Failure.Reason == TEXT("in_combat"))
	{
		return TEXT("Not while fighting: wait until ten seconds after the last hit");
	}

	if (Failure.Reason == TEXT("insufficient_funds"))
	{
		return TEXT("Not enough credits to reset");
	}

	if (Failure.Reason == TEXT("price_changed"))
	{
		return TEXT("The price of a reset has changed");
	}

	return Failure.Message.IsEmpty() ? FString(TEXT("That could not be done")) : Failure.Message;
}

void USpaceMMOWeaponTreeScreen::Refused(const FBackendFailure& Failure)
{
	bWaiting = false;

	UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Weapon tree: refused, %s (%s)."), *Failure.Reason, *Failure.Message);

	if (ASpaceMMOPlayerController* const Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->ShowTransientMessage(RefusedLine(Failure), ESpaceMMOMessageTone::Warning);
	}

	Refresh();

	// So the price asked for next is the one there is.
	if (Failure.Reason == TEXT("price_changed"))
	{
		Open(Weapon);
	}
}

void USpaceMMOWeaponTreeScreen::Clicked(const FString& NodeKey)
{
	bConfirmingReset = false;

	if (!bWaiting)
	{
		Plan.Toggle(NodeKey);
	}

	Refresh();
}

void USpaceMMOWeaponTreeScreen::Equip(const FString& NodeKey, const int32 KeySlot)
{
	const TOptional<TArray<FString>> Equipped = Plan.EquippedWith(NodeKey, KeySlot);
	USpaceMMOBackendClient* const Backend = Client();

	bConfirmingReset = false;

	if (Equipped.IsSet() && !bWaiting && Backend != nullptr)
	{
		bWaiting = true;
		Backend->ApplyWeaponBuild(Backend->GetSelectedCharacterId(), Weapon, {}, Equipped, WhenChanged(), WhenRefused());
	}

	Refresh();
}

void USpaceMMOWeaponTreeScreen::Apply()
{
	USpaceMMOBackendClient* const Backend = Client();

	bConfirmingReset = false;

	if (!Plan.GetPending().IsEmpty() && !bWaiting && Backend != nullptr)
	{
		bWaiting = true;
		Backend->ApplyWeaponBuild(
			Backend->GetSelectedCharacterId(), Weapon, Plan.GetPending(), {}, WhenChanged(), WhenRefused());
	}

	Refresh();
}

void USpaceMMOWeaponTreeScreen::Reset()
{
	USpaceMMOBackendClient* const Backend = Client();

	if (bWaiting || Backend == nullptr)
	{
		return;
	}

	if (Plan.GetBuild().Taken.IsEmpty())
	{
		// Nothing spent yet: what is planned goes, and there is nothing to ask the API for.
		Plan.ClearPending();
	}
	else if (!bConfirmingReset)
	{
		bConfirmingReset = true;
	}
	else
	{
		bConfirmingReset = false;
		bWaiting = true;
		Plan.ClearPending();
		Backend->ResetWeaponBuild(
			Backend->GetSelectedCharacterId(), Weapon, Plan.GetBuild().ResetMinorUnits, WhenChanged(), WhenRefused());
	}

	Refresh();
}

void USpaceMMOWeaponTreeScreen::Back()
{
	if (ASpaceMMOPlayerController* const Controller = Cast<ASpaceMMOPlayerController>(GetOwningPlayer()))
	{
		Controller->CloseWeaponTree();
	}
}

void USpaceMMOWeaponTreeScreen::TabPressed()
{
	// A button's press does not say which button it was: the one under the mouse.
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (TabButtons[Index]->IsHovered() && TabWeapons[Index] != Weapon)
		{
			Plan.ClearPending();
			Open(FString(TabWeapons[Index]));

			return;
		}
	}
}
