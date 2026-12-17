#include "SpaceMMODepositPrompt.h"

#include "Components/TextBlock.h"
#include "SpaceMMOPanelRow.h"
#include "Engine/GameInstance.h"
#include "GameFramework/InputSettings.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMODepositActor.h"
#include "SpaceMMOHudPlacement.h"
#include "SpaceMMOInteract.h"
#include "SpaceMMOLootComponent.h"
#include "SpaceMMOGatheringComponent.h"

FSpaceMMODepositPromptText USpaceMMODepositPrompt::Build(
	const FBackendResourceNode& Node,
	const TArray<FBackendSkill>& Skills,
	const TArray<FBackendItemInstance>& Instances,
	const FString& GatherKey,
	const FString& EquipKey)
{
	FSpaceMMODepositPromptText Text;

	Text.bHasDeposit = !Node.Key.IsEmpty();

	if (!Text.bHasDeposit)
	{
		return Text;
	}

	Text.ItemName = Node.ItemName;
	Text.GatherKey = GatherKey;

	// The skill is named as well as the item, because nothing else tells a player that ferrite is
	// mined and scrap is gathered — the server has always decided it from the node.
	Text.Requirement = FString::Printf(TEXT("%s  ·  lv %d"), *Node.SkillKey, Node.RequiredLevel);

	int32 Level = 0;

	for (const FBackendSkill& Skill : Skills)
	{
		if (Skill.Key == Node.SkillKey)
		{
			Level = Skill.Level;

			break;
		}
	}

	const bool bLevelMet = Level >= Node.RequiredLevel;

	Text.LevelBlocker = bLevelMet ? FString() : FString::Printf(TEXT("you are lv %d"), Level);

	if (!Node.NeedsTool())
	{
		Text.bCanGather = bLevelMet;

		return Text;
	}

	Text.Tool = FString::Printf(TEXT("needs %s"), *Node.RequiredToolName);

	// In its slot, and condition above zero, because that is exactly what the server asks: the gate wants
	// the tool equipped (task 193) and ignores a broken one. A prompt that counted a laser in a hangar, as
	// this one did until then, would promise a gather the server refuses -- worse than saying nothing.
	bool bEquipped = false;
	bool bOwned = false;

	for (const FBackendItemInstance& Instance : Instances)
	{
		if (Instance.ItemKey != Node.RequiredToolKey || Instance.Condition <= 0)
		{
			continue;
		}

		bOwned = true;

		if (Instance.Kind == EBackendInventoryKind::Equipped && Instance.bEquipped)
		{
			bEquipped = true;

			break;
		}
	}

	// Owned and not worn says so, and which key opens the slots (Joe, 16 October): a player who took the
	// laser off is one keypress from mining, and "you have none" would send them looking for another.
	if (bEquipped)
	{
		Text.ToolBlocker = FString();
	}
	else if (bOwned)
	{
		Text.ToolBlocker = EquipKey.IsEmpty()
			? FString(TEXT("not equipped"))
			: FString::Printf(TEXT("not equipped (%s)"), *EquipKey);
	}
	else
	{
		Text.ToolBlocker = TEXT("you have none");
	}

	Text.bCanGather = bLevelMet && bEquipped;

	return Text;
}

FString USpaceMMODepositPrompt::FindGatherKey()
{
	return FindKey(TEXT("Interact"));
}

FString USpaceMMODepositPrompt::FindKey(const FName Action)
{
	const UInputSettings* Settings = GetDefault<UInputSettings>();

	if (Settings == nullptr)
	{
		return FString();
	}

	TArray<FInputActionKeyMapping> Mappings;

	Settings->GetActionMappingByName(Action, Mappings);

	// The first binding rather than all of them: the hint is one glyph beside a rock, and a deposit
	// captioned "E / Gamepad_FaceButton_Right gather" is not a hint. An unbound action gives an
	// empty string, and the Blueprint hides the row rather than drawing empty brackets.
	for (const FInputActionKeyMapping& Mapping : Mappings)
	{
		if (Mapping.Key.IsValid())
		{
			return Mapping.Key.GetDisplayName(false).ToString();
		}
	}

	return FString();
}

void USpaceMMODepositPrompt::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	// Never call SetVisibility on this widget from here — see the note on
	// USpaceMMOFlightReadout::NativeTick. UpdateHudContext owns it.
	const APlayerController* Controller = GetOwningPlayer();

	const UGameInstance* GameInstance = GetGameInstance();

	const USpaceMMOBackendClient* Client = GameInstance != nullptr
		? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
		: nullptr;

	if (Controller == nullptr || Client == nullptr)
	{
		return;
	}

	// Asked of the gathering component rather than searched for here, so the prompt and the gather
	// key can never disagree about which rock is in reach — the same reason BuildNearbyPanel does
	// it this way. A player told they are standing at something they are not is worse than silence.
	FBackendResourceNode Nearby;

	const ASpaceMMODepositActor* InReach = nullptr;

	if (const APawn* Possessed = Controller->GetPawn())
	{
		if (const USpaceMMOGatheringComponent* Gathering =
			Possessed->FindComponentByClass<USpaceMMOGatheringComponent>())
		{
			InReach = Gathering->FindDepositInRange();
		}

		// A dropped crate nearer than the rock takes E (task 103), and its own prompt says so; two prompts claiming
		// one key would leave a player guessing which it works. A ship nearer than the rock takes it too (task 231),
		// and a prompt over the rock would then name the key that boards.
		if (FSpaceMMOInteract::ForPawn(Possessed) != ESpaceMMOInteraction::Deposit)
		{
			InReach = nullptr;
		}
	}

	// The prompt sits over the rock rather than at a fixed place on screen, so it describes the
	// thing it names. A deposit in reach can be behind the player — FindDepositInRange answers
	// "nearest within range", not "the one being looked at" — and a label pinned at the screen edge
	// pointing at something out of view describes nothing. So an unprojectable deposit is treated
	// as no deposit, and turning around brings it back.
	FVector2D Position;

	if (InReach != nullptr
		&& SpaceMMO::Hud::ProjectAbove(Controller, InReach, HeightScale, Position))
	{
		Nearby = InReach->GetNode();

		SpaceMMO::Hud::PlaceAt(PromptRoot, Position);
	}

	const FSpaceMMODepositPromptText Text =
		Build(Nearby, Client->GetSkills(), Client->GetItemInstances(), FindGatherKey(), FindKey(TEXT("ToggleEquipment")));

	auto Set = [](UTextBlock* Block, const FString& Value)
	{
		if (Block != nullptr)
		{
			Block->SetText(FText::FromString(Value));
		}
	};

	Set(ItemNameText, Text.ItemName);
	Set(RequirementText, Text.Requirement);
	Set(LevelBlockerText, Text.LevelBlocker);
	Set(ToolText, Text.Tool);
	Set(ToolBlockerText, Text.ToolBlocker);
	Set(GatherKeyText, Text.GatherKey);

	bHasDeposit = Text.bHasDeposit;
	bCanGather = Text.bCanGather;
	bNeedsTool = !Text.Tool.IsEmpty();
	bHasLevelBlocker = !Text.LevelBlocker.IsEmpty();
	bHasToolBlocker = !Text.ToolBlocker.IsEmpty();

	const FLinearColor Gather = bCanGather ? SpaceMMO::Style::TextPrimary() : SpaceMMO::Style::TextSecondary();

	SpaceMMO::PanelLook::Apply(GatherKeyText, SpaceMMO::Style::ETextRole::Key, Gather);
	SpaceMMO::PanelLook::Apply(GatherTextLabel, SpaceMMO::Style::ETextRole::Button, Gather);
}
