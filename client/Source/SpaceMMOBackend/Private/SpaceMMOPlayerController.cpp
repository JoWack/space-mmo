#include "SpaceMMOPlayerController.h"

#include "SpaceMMOStationWork.h"

#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Net/UnrealNetwork.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOCharacterScreens.h"
#include "SpaceMMOGameMenus.h"
#include "SpaceMMODepositActor.h"
#include "SpaceMMOFlightReadout.h"
#include "SpaceMMOHudSettings.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOCombatHud.h"
#include "SpaceMMOEquipmentScreen.h"
#include "SpaceMMOLootComponent.h"
#include "SpaceMMOLootCrateActor.h"
#include "SpaceMMOLootScreen.h"
#include "SpaceMMOInventoryScreen.h"
#include "SpaceMMOLoginScreen.h"
#include "SpaceMMOSessionEndedScreen.h"
#include "SpaceMMODockingComponent.h"
#include "SpaceMMODepositPrompt.h"
#include "SpaceMMOGatheringComponent.h"
#include "SpaceMMOCrosshair.h"
#include "SpaceMMODepositSubsystem.h"
#include "SpaceMMOOnFootReadout.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOShipPawn.h"
#include "SpaceMMOStationActor.h"
#include "SpaceMMOSkillsScreen.h"
#include "SpaceMMOWeaponTreeScreen.h"
#include "SpaceMMOStationOverlay.h"
#include "SpaceMMOTransientMessages.h"

ASpaceMMOPlayerController::ASpaceMMOPlayerController()
{
	bReplicates = true;

	// The panel is redrawn from current state each frame, the same way the pawns draw their
	// navigation readouts. Controllers do not tick by default.
	PrimaryActorTick.bCanEverTick = true;
}

void ASpaceMMOPlayerController::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Owner only. Who else is playing is not a secret, but it is not this controller's business to
	// broadcast it, and replicating identity to every connection would put every player's character
	// id in every other player's memory for no gain.
	DOREPLIFETIME_CONDITION(ASpaceMMOPlayerController, CharacterId, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ASpaceMMOPlayerController, CharacterName, COND_OwnerOnly);
}

void ASpaceMMOPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// Only the machine sitting in front of the player has a token to present.
	if (IsLocalController())
	{
		// A window whose session is over shows why and nothing else: no HUD, and above all no sign-in, which on the
		// map a disconnected client falls back to would make it an offline game claiming the character (task 199).
		if (ShowSessionEndedIfOver())
		{
			return;
		}

		// The HUD first. BeginIdentifying decides whether to ask for a sign-in, and it cannot ask on
		// a screen that does not exist yet -- which is what happened when this ran the other way
		// round: it logged "no login screen configured" and the screen was created 128 ms later.
		CreateHud();

		ApplyMouseCapture();
		BeginIdentifying();
	}
}

namespace
{
	/**
	 * Loads one configured HUD widget and puts it in the viewport, or says why it did not.
	 *
	 * Unset is a legitimate state rather than a fault: the game has to run for anyone who has not
	 * made the Widget Blueprint yet, and the automated runs have no viewport to add one to at all.
	 * Named-but-wrong is a mistake somebody wants telling about, because from the outside a typo'd
	 * path and an unset one look identical.
	 */
	template <typename WidgetType>
	WidgetType* CreateHudWidget(
		APlayerController* Owner,
		const FSoftClassPath& Path,
		const TCHAR* What)
	{
		if (!Path.IsValid())
		{
			return nullptr;
		}

		UClass* WidgetClass = Path.TryLoadClass<WidgetType>();

		if (WidgetClass == nullptr)
		{
			UE_LOG(LogSpaceMMOBackend, Warning,
				TEXT("HUD: '%s' is not the right class for the %s; it will not be shown."),
				*Path.ToString(), What);

			return nullptr;
		}

		WidgetType* Widget = CreateWidget<WidgetType>(Owner, WidgetClass);

		// Says it happened, because "no warning" and "never ran" look identical from a log
		// otherwise -- and this runs behind a setting, on the local controller only, in a build
		// that may have no viewport at all.
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("HUD: %s %s from '%s'."),
			What,
			Widget != nullptr ? TEXT("created") : TEXT("FAILED to create"),
			*Path.ToString());

		if (Widget != nullptr)
		{
			// Added once and left in the viewport; UpdateHudContext shows and hides it from the
			// controller's tick, because a widget cannot restore its own visibility once it has
			// dropped it.
			Widget->AddToViewport();
		}

		return Widget;
	}
}

void ASpaceMMOPlayerController::CreateHud()
{
	const USpaceMMOHudSettings* Settings = GetDefault<USpaceMMOHudSettings>();

	if (Settings == nullptr)
	{
		return;
	}

	// The flight readout's debug line follows the ship's own flight-debug flag, read every tick
	// rather than set here, so toggling that flag takes effect without a restart.
	FlightReadout = CreateHudWidget<USpaceMMOFlightReadout>(
		this, Settings->FlightReadout, TEXT("flight readout"));

	OnFootReadout = CreateHudWidget<USpaceMMOOnFootReadout>(
		this, Settings->OnFootReadout, TEXT("on-foot readout"));

	Crosshair = CreateHudWidget<USpaceMMOCrosshair>(
		this, Settings->Crosshair, TEXT("crosshair"));

	CombatHud = CreateHudWidget<USpaceMMOCombatHud>(
		this, Settings->CombatHud, TEXT("combat HUD"));

	DepositPrompt = CreateHudWidget<USpaceMMODepositPrompt>(
		this, Settings->DepositPrompt, TEXT("deposit prompt"));

	SkillsScreen = CreateHudWidget<USpaceMMOSkillsScreen>(
		this, Settings->SkillsScreen, TEXT("skills screen"));

	// Its class is C++, so there is nothing to configure. Before the messages, which are read over it.
	WeaponTreeScreen = CreateWidget<USpaceMMOWeaponTreeScreen>(this, USpaceMMOWeaponTreeScreen::StaticClass());

	if (WeaponTreeScreen != nullptr)
	{
		WeaponTreeScreen->AddToViewport();
	}

	TransientMessages = CreateHudWidget<USpaceMMOTransientMessages>(
		this, Settings->TransientMessages, TEXT("transient messages"));

	StationOverlay = CreateHudWidget<USpaceMMOStationOverlay>(
		this, Settings->StationOverlay, TEXT("station overlay"));

	InventoryScreen = CreateHudWidget<USpaceMMOInventoryScreen>(
		this, Settings->InventoryScreen, TEXT("inventory screen"));

	EquipmentScreen = CreateHudWidget<USpaceMMOEquipmentScreen>(
		this, Settings->EquipmentScreen, TEXT("equipment screen"));

	LootScreen = CreateHudWidget<USpaceMMOLootScreen>(this, Settings->LootScreen, TEXT("loot screen"));

	LootPrompt = CreateHudWidget<USpaceMMOLootPrompt>(this, Settings->LootPrompt, TEXT("loot prompt"));

	LoginScreen = CreateHudWidget<USpaceMMOLoginScreen>(
		this, Settings->LoginScreen, TEXT("login screen"));

	// Task 110's menus. Created last so they draw over everything above: each one is the only thing
	// meant to be reachable while it is up.
	CharacterSelectScreen = CreateHudWidget<USpaceMMOCharacterSelectScreen>(
		this, Settings->CharacterSelectScreen, TEXT("character select screen"));

	NewCharacterScreen = CreateHudWidget<USpaceMMONewCharacterScreen>(
		this, Settings->NewCharacterScreen, TEXT("new character screen"));

	EscapeMenu = CreateHudWidget<USpaceMMOEscapeMenu>(
		this, Settings->EscapeMenu, TEXT("Esc menu"));

	SettingsScreen = CreateHudWidget<USpaceMMOSettingsScreen>(
		this, Settings->SettingsScreen, TEXT("settings screen"));

	// Decide what belongs on screen now, rather than on the first tick.
	//
	// AddToViewport leaves a widget visible, and until something says otherwise every screen here is
	// showing -- so the inventory screen and the station overlay both appeared for a frame or two at
	// startup before the first tick collapsed them. One call closes that window entirely, and it has
	// to be after all six exist because the pairing depends on knowing which others are open.
	UpdateHudContext();
}

void ASpaceMMOPlayerController::ShowTransientMessage(
	const FString& Line, const ESpaceMMOMessageTone Tone)
{
	if (TransientMessages != nullptr)
	{
		TransientMessages->Push(Line, Tone);

		return;
	}

	// No Widget Blueprint configured. The panel line is worse -- it has no colour and no position --
	// but a message a player never sees is worse still, and the gather result is the only feedback
	// that a key press did anything at all.
	ShowTransientLine(Line);
}

void ASpaceMMOPlayerController::ApplyMouseCapture()
{
	if (!IsLocalController())
	{
		return;
	}

	// A screen you click on outranks the preference, and gives it back untouched on closing. The
	// alternative -- each screen remembering what the mouse was doing before it opened -- needs one
	// flag per screen, and two open at once then disagree about who restores what: closing the
	// inventory would snatch the cursor back while the station overlay was still waiting for a click.
	// The login screen counts too, and outranks everything: a captured cursor cannot reach a text
	// box, so a sign-in screen without this is one nobody can type into.
	UUserWidget* const Menu = MenuWidget(ActiveMenu);

	const bool bScreenWantsCursor = bAwaitingSignIn || Menu != nullptr || bInventoryScreenOpen || bStationOverlayOpen
		|| bEquipmentScreenOpen || bLootScreenOpen || bSkillsScreenOpen || bWeaponTreeOpen || bShowingDeath;

	if (bMouseCaptured && !bScreenWantsCursor)
	{
		// Set in code as well as in DefaultInput.ini. The ini values are defaults for a viewport,
		// and anything that changes input mode later -- a menu, a level transition, the editor's
		// own play-in-window handling -- leaves them behind. Asserting it here means the game window
		// owns the mouse whenever this controller is the one being played.
		SetInputMode(FInputModeGameOnly());

		bShowMouseCursor = false;

		return;
	}

	// UIOnly while signing in, GameAndUI otherwise. The difference is that GameAndUI still delivers
	// to the pawn, so every keystroke of an email was also rolling and pitching the ship behind the
	// screen -- a player typing is not a player flying, and this is the only screen that is true of.
	if (bAwaitingSignIn && LoginScreen != nullptr)
	{
		FInputModeUIOnly SignInInput;
		SignInInput.SetWidgetToFocus(LoginScreen->TakeWidget());
		SignInInput.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);

		SetInputMode(SignInInput);

		bShowMouseCursor = true;

		return;
	}

	// The menus likewise, and for the same reason: typing a name is not walking, and a click on
	// Resume must not also be a click in the world. Focus goes to the menu so it hears Esc, which is
	// how a second Esc closes it -- the controller's own bindings hear nothing in UI-only mode.
	if (Menu != nullptr)
	{
		FInputModeUIOnly MenuInput;
		MenuInput.SetWidgetToFocus(Menu->TakeWidget());
		MenuInput.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);

		SetInputMode(MenuInput);

		bShowMouseCursor = true;

		return;
	}

	SetInputMode(FInputModeGameAndUI()
		.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock)
		.SetHideCursorDuringCapture(false));

	bShowMouseCursor = true;
}

void ASpaceMMOPlayerController::ToggleMouseCapture()
{
	bMouseCaptured = !bMouseCaptured;

	ApplyMouseCapture();

	// What actually happened, not what was asked for. An open screen keeps the cursor either way,
	// and "Mouse captured" over a cursor still sitting on the screen reads as a broken key.
	const bool bHeldByScreen = bInventoryScreenOpen || bStationOverlayOpen || bEquipmentScreenOpen || bLootScreenOpen
		|| bSkillsScreenOpen || bWeaponTreeOpen;

	if (bMouseCaptured && bHeldByScreen)
	{
		ShowNotice(TEXT("Mouse stays free while a screen is open"), false);

		return;
	}

	ShowNotice(
		bMouseCaptured ? TEXT("Mouse captured") : TEXT("Mouse released - M to recapture"),
		bMouseCaptured);
}

void ASpaceMMOPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	RefreshPossessedPawn();
}

void ASpaceMMOPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (InputComponent != nullptr)
	{
		InputComponent->BindAction(
			TEXT("ToggleSkills"), IE_Pressed, this, &ASpaceMMOPlayerController::ToggleSkillsScreen);

		InputComponent->BindAction(
			TEXT("ToggleInventory"),
			IE_Pressed,
			this,
			&ASpaceMMOPlayerController::ToggleInventoryScreen);

		InputComponent->BindAction(
			TEXT("ToggleStation"),
			IE_Pressed,
			this,
			&ASpaceMMOPlayerController::ToggleStationOverlay);

		InputComponent->BindAction(
			TEXT("ToggleEquipment"),
			IE_Pressed,
			this,
			&ASpaceMMOPlayerController::ToggleEquipmentScreen);

		InputComponent->BindAction(
			TEXT("StationTabMarket"), IE_Pressed, this, &ASpaceMMOPlayerController::ShowMarketTab);

		InputComponent->BindAction(
			TEXT("StationTabIndustry"),
			IE_Pressed,
			this,
			&ASpaceMMOPlayerController::ShowIndustryTab);

		InputComponent->BindAction(
			TEXT("StationTabQuests"), IE_Pressed, this, &ASpaceMMOPlayerController::ShowQuestsTab);

		InputComponent->BindAction(
			TEXT("StationTabMyOrders"), IE_Pressed, this, &ASpaceMMOPlayerController::ShowMyOrdersTab);

		InputComponent->BindAction(
			TEXT("StationTabShips"), IE_Pressed, this, &ASpaceMMOPlayerController::ShowShipsTab);

		InputComponent->BindAction(
			TEXT("CaptureDirection"), IE_Pressed, this,
			&ASpaceMMOPlayerController::CaptureDirection);

		InputComponent->BindAction(
			TEXT("SellToFaction"), IE_Pressed, this, &ASpaceMMOPlayerController::SellToFaction);

		InputComponent->BindAction(
			TEXT("ToggleMouseCapture"),
			IE_Pressed,
			this,
			&ASpaceMMOPlayerController::ToggleMouseCapture);

		InputComponent->BindAction(
			TEXT("GameMenu"), IE_Pressed, this, &ASpaceMMOPlayerController::HandleEscape);

		// Left for whatever else wants them: they mean nothing here unless a weapon's trees are open.
		InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &ASpaceMMOPlayerController::ApplyWeaponTree).bConsumeInput = false;
		InputComponent->BindKey(EKeys::X, IE_Pressed, this, &ASpaceMMOPlayerController::ResetWeaponTree).bConsumeInput = false;
	}
}

int32 ASpaceMMOPlayerController::DockedStationId() const
{
	const USpaceMMOBackendClient* Client = Backend();

	// Zero when not docked, which the server refuses. Substituting the scene default here would
	// turn "you are not at a station" into a request that looks legitimate and fails for a reason
	// the player cannot see.
	return Client != nullptr ? Client->GetDockedStationId() : 0;
}

USpaceMMOBackendClient* ASpaceMMOPlayerController::Backend() const
{
	const UWorld* World = GetWorld();

	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	return GameInstance != nullptr
		? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
		: nullptr;
}

void ASpaceMMOPlayerController::StartSelectedJob()
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0)
	{
		return;
	}

	const TArray<FBackendRecipe>& Available = Client->GetRecipes();

	if (!Available.IsValidIndex(SelectedRecipeIndex))
	{
		return;
	}

	// One run. Batching is a real feature — it is how a player makes forty plates without forty
	// keypresses — but it needs a way to choose a count, and there is no UI to choose one in.
	// Where the player actually is, not a fixed station.
	//
	// This used to send a hardcoded 1, and IndustryService uses that one station for both halves --
	// it consumes the inputs from that hangar and deposits the output back into it. So a job started
	// anywhere in the system was really run at the capital, which is self-consistent and therefore
	// invisible until somebody docks elsewhere and looks (task 111).
	const int32 Station = DockedStationId();

	if (Station == 0)
	{
		// Refused here rather than by the server, because the reason is about where the player is
		// and they can see that for themselves the moment it is said.
		ShowTransientMessage(
			TEXT("Dock at a station to start a job"), ESpaceMMOMessageTone::Warning);

		return;
	}

	// The count as the bar shows it: clamped by the same builder, so Start makes what its label says.
	const FSpaceMMOStartBarText Bar = FSpaceMMOStationWork::BuildStartBar(
		Available, Client->GetInventory(), Station, SelectedRecipeIndex, SelectedRuns, PickedMainStyle);

	// The style the bar resolved, so Start makes what its tag says (task 187).
	Client->StartJobInStyle(CharacterId, Available[SelectedRecipeIndex].Id, Station, Bar.Runs, Bar.MainInputStyle);
}

FString ASpaceMMOPlayerController::DockedStationName() const
{
	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return FString();
	}

	// Not named StationId: this controller already has a member by that name, and shadowing it is a
	// warning this project treats as an error.
	const int32 Docked = DockedStationId();

	for (const FBackendStation& Station : Client->GetStations())
	{
		if (Station.Id == Docked)
		{
			return Station.Name;
		}
	}

	return FString();
}

void ASpaceMMOPlayerController::GetStationWork(
	TArray<FSpaceMMORecipeRowText>& OutRecipes,
	TArray<FSpaceMMOJobRowText>& OutJobs,
	TArray<FSpaceMMORepairRowText>& OutRepairs,
	bool& bOutRepairsAnswered,
	TArray<FSpaceMMOQuestRowText>& OutQuests,
	FSpaceMMOStartBarText& OutStartBar) const
{
	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	const int32 Station = DockedStationId();

	OutRecipes = FSpaceMMOStationWork::BuildRecipeRows(
		Client->GetRecipes(), Client->GetInventory(), Station, SelectedRecipeIndex, SelectedRuns, PickedMainStyle);

	OutStartBar = FSpaceMMOStationWork::BuildStartBar(
		Client->GetRecipes(), Client->GetInventory(), Station, SelectedRecipeIndex, SelectedRuns, PickedMainStyle);

	// The inputs line follows the count the bar settled on, not the one asked for, so the two agree.
	if (OutStartBar.Runs != SelectedRuns)
	{
		OutRecipes = FSpaceMMOStationWork::BuildRecipeRows(
			Client->GetRecipes(), Client->GetInventory(), Station, SelectedRecipeIndex, OutStartBar.Runs,
			PickedMainStyle);
	}

	OutJobs = FSpaceMMOStationWork::BuildJobRows(Client->GetJobs(), Client->GetRecipes());
	OutQuests = FSpaceMMOStationWork::BuildQuestRows(Client->GetJournal(), Client->GetAvailableQuests());

	const TArray<FBackendRepairQuote>& Quotes = RepairsHere(bOutRepairsAnswered);

	OutRepairs = FSpaceMMOStationWork::BuildRepairRows(Quotes, SelectedRepairInstanceId);

	const FSpaceMMOStartBarText RepairBar = FSpaceMMOStationWork::BuildRepairBar(
		Quotes, SelectedRepairInstanceId, ConfirmingDestroyInstanceId == SelectedRepairInstanceId,
		Client->IsRepairInFlight());

	// Only when the open row is still in the list: a row that has left it leaves the recipe's bar and rows.
	if (RepairBar.bRepair)
	{
		OutStartBar = RepairBar;

		FSpaceMMOStationWork::CloseRecipeRows(OutRecipes);
	}
}

const TArray<FBackendRepairQuote>& ASpaceMMOPlayerController::RepairsHere(bool& bOutAnswered) const
{
	static const TArray<FBackendRepairQuote> None;

	const USpaceMMOBackendClient* Client = Backend();
	const int32 Station = DockedStationId();

	bOutAnswered = Client != nullptr && Station != 0 && Client->GetRepairQuotesStationId() == Station;

	return bOutAnswered ? Client->GetRepairQuotes() : None;
}

void ASpaceMMOPlayerController::SelectRepair(const int64 ItemInstanceId)
{
	if (ItemInstanceId != SelectedRepairInstanceId)
	{
		CancelRepairConfirm();
	}

	SelectedRepairInstanceId = ItemInstanceId;
}

void ASpaceMMOPlayerController::PressStartBar()
{
	bool bAnswered = false;

	const FBackendRepairQuote* Quote =
		SelectedRepairInstanceId != 0 ? FSpaceMMOStationWork::FindRepair(RepairsHere(bAnswered), SelectedRepairInstanceId) : nullptr;

	if (Quote != nullptr)
	{
		RepairSelected(*Quote);
	}
	else
	{
		StartSelectedJob();
	}
}

void ASpaceMMOPlayerController::RepairSelected(const FBackendRepairQuote& Quote)
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	const ESpaceMMORepairPress Press = FSpaceMMOStationWork::RepairPress(
		Quote, ConfirmingDestroyInstanceId == Quote.ItemInstanceId, Client->IsRepairInFlight());

	if (Press == ESpaceMMORepairPress::AskToConfirm)
	{
		ArmDestroyConfirm(Quote.ItemInstanceId);

		return;
	}

	if (Press != ESpaceMMORepairPress::Send || CharacterId == 0)
	{
		return;
	}

	CancelRepairConfirm();

	const int32 Station = DockedStationId();

	if (Station == 0)
	{
		ShowTransientMessage(TEXT("Dock at a station to repair"), ESpaceMMOMessageTone::Warning);

		return;
	}

	// A copy: the list can be replaced while this is on its way, and the words want the row that was pressed.
	const FBackendRepairQuote Pressed = Quote;

	TWeakObjectPtr<ASpaceMMOPlayerController> WeakThis(this);

	Client->RepairItem(
		CharacterId,
		Station,
		Pressed.ItemInstanceId,
		[WeakThis, Pressed](const FBackendRepairResult& Result)
		{
			if (ASpaceMMOPlayerController* Self = WeakThis.Get())
			{
				Self->HandleRepaired(Pressed, Result);
			}
		},
		[WeakThis, Pressed](const FBackendFailure& Failure)
		{
			if (ASpaceMMOPlayerController* Self = WeakThis.Get())
			{
				Self->ShowNotice(FSpaceMMOStationWork::RepairRefusalLine(Pressed, Failure), false);
			}
		});
}

void ASpaceMMOPlayerController::HandleRepaired(const FBackendRepairQuote& Quote, const FBackendRepairResult& Result)
{
	ShowNotice(FSpaceMMOStationWork::RepairDoneLine(Quote, Result), !Result.bDestroyed);

	if (SelectedRepairInstanceId == Quote.ItemInstanceId)
	{
		SelectedRepairInstanceId = 0;
	}

	// Logged both ways, so the playtest can see this ran and not only guess from a rifle that fires.
	if (USpaceMMOCombatComponent* Combat =
		GetPawn() != nullptr ? GetPawn()->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
	{
		Combat->RequestLoadoutRefresh();

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Repair: item %lld done; asked the game server to read the loadout again."),
			Quote.ItemInstanceId);
	}
	else
	{
		// Docked with nowhere to step out leaves the player in the ship, which has no combat component. Nothing
		// is lost: the pawn they step out as reads the loadout when it is told its character.
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Repair: item %lld done; %s fights with nothing, so the next pawn will read the loadout."),
			Quote.ItemInstanceId, *GetNameSafe(GetPawn()));
	}
}

void ASpaceMMOPlayerController::SelectRecipe(const int32 Index)
{
	// First, and before the early return below: clicking the recipe that was selected all along still shuts
	// an open repair row.
	SelectedRepairInstanceId = 0;
	CancelRepairConfirm();

	const USpaceMMOBackendClient* Client = Backend();

	const int32 Clamped = FSpaceMMOStationWork::ClampSelection(Index, Client != nullptr ? Client->GetRecipes().Num() : 0);

	if (Clamped == INDEX_NONE || Clamped == SelectedRecipeIndex)
	{
		return;
	}

	SelectedRecipeIndex = Clamped;

	// A count chosen for one recipe means nothing for another, and nor does a style picked for its input.
	SelectedRuns = 1;
	PickedMainStyle.Reset();
}

void ASpaceMMOPlayerController::StepMainInputStyle(const int32 Direction)
{
	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || !Client->GetRecipes().IsValidIndex(SelectedRecipeIndex))
	{
		return;
	}

	const FBackendRecipe& Recipe = Client->GetRecipes()[SelectedRecipeIndex];
	const int32 Station = DockedStationId();

	// Stepped from what the panel shows now, not from the last pick, which may no longer be held.
	PickedMainStyle = FSpaceMMOStationWork::StepStyle(
		FSpaceMMOStationWork::StylesHeldHere(Client->GetInventory(), Recipe.MainInputKey, Station),
		FSpaceMMOStationWork::MainInputStyle(Recipe, Client->GetInventory(), Station, PickedMainStyle),
		Direction);
}

void ASpaceMMOPlayerController::StepRuns(const int32 Delta)
{
	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	const FSpaceMMOStartBarText Bar = FSpaceMMOStationWork::BuildStartBar(
		Client->GetRecipes(), Client->GetInventory(), DockedStationId(), SelectedRecipeIndex, SelectedRuns,
		PickedMainStyle);

	SelectedRuns = FMath::Clamp(Bar.Runs + Delta, 1, FMath::Max(Bar.MostRuns, 1));
}

void ASpaceMMOPlayerController::ClaimJob(const int64 JobId)
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0 || JobId <= 0)
	{
		return;
	}

	Client->ClaimJob(CharacterId, JobId);
}

void ASpaceMMOPlayerController::HandInQuest(const FString& QuestKey, const FString& QuestName)
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0 || QuestKey.IsEmpty())
	{
		return;
	}

	Client->TurnInQuest(CharacterId, QuestKey);

	ShowNotice(FString::Printf(TEXT("Handed in %s"), *QuestName), true);
}

void ASpaceMMOPlayerController::AcceptQuest(const FString& QuestKey)
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0 || QuestKey.IsEmpty())
	{
		return;
	}

	// By key, the row's own. The J key took whatever was first on offer; a button names its quest.
	Client->AcceptQuest(CharacterId, QuestKey);
}

TArray<FBackendInventoryItem> ASpaceMMOPlayerController::FilterSellable(
	const TArray<FBackendInventoryItem>& Holdings)
{
	// Station hangars only. An order is placed against goods at a station, so cargo riding along in
	// a ship's hold cannot back one — and offering to sell it would produce a refusal the player
	// could not act on.
	TArray<FBackendInventoryItem> Sellable = Holdings.FilterByPredicate(
		[](const FBackendInventoryItem& Item)
		{
			return Item.Kind == EBackendInventoryKind::StationHangar && Item.Quantity > 0;
		});

	Sellable.Sort([](const FBackendInventoryItem& A, const FBackendInventoryItem& B)
		{ return A.Name < B.Name; });

	return Sellable;
}

void ASpaceMMOPlayerController::RefreshBook()
{
	USpaceMMOBackendClient* Client = Backend();

	// Whatever the market screen is showing, which is the only thing that can be looked at. This
	// used to re-ask for the player's selected holding every two seconds, on the poll -- so clicking
	// a catalogue row fetched the right book and had it overwritten by the old one moments later.
	// On screen that read as the prices flashing and reverting rather than as two fetches disagreeing.
	const int32 ItemDefId =
		StationOverlay != nullptr ? StationOverlay->GetSelectedItemDefId() : 0;

	if (Client != nullptr && ItemDefId != 0)
	{
		Client->FetchBook(DockedStationId(), ItemDefId);
	}
}

void ASpaceMMOPlayerController::SellToFaction()
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0)
	{
		return;
	}

	// The first stack anything buys, sorted the same way the panel lists them, so what the key does
	// matches what the player is reading. A selection cursor would be better and belongs with a real
	// inventory screen rather than a debug panel.
	TArray<FBackendInventoryItem> Held = Client->GetInventory();

	Held.Sort([](const FBackendInventoryItem& A, const FBackendInventoryItem& B)
		{ return A.Name < B.Name; });

	for (const FBackendInventoryItem& Item : Held)
	{
		if (Item.FactionBuyPriceMinorUnits <= 0 || Item.Quantity <= 0)
		{
			continue;
		}

		// A fixed parcel rather than the whole stack. This exists to get a stranded player moving
		// again, and one keypress that empties a hangar into the worst price in the game is a
		// mistake nobody would make deliberately.
		Client->SellToFaction(
			CharacterId, DockedStationId(), Item.ItemDefId,
			FMath::Min(Item.Quantity, FactionSaleParcel));

		return;
	}

	ShowNotice(TEXT("Nothing here a faction buys"), false);
}

void ASpaceMMOPlayerController::PollServerState()
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0 || !Client->IsSignedIn())
	{
		return;
	}

	// A job countdown finishing.
	Client->FetchJobs(CharacterId);

	// Everything a fill changes. When somebody else's order crosses ours the credits, the goods and
	// the book all move on the server without this client doing anything, so a refresh driven only
	// by local action shows a seller their own sale minutes late — whenever they next happen to
	// press something.
	//
	// Quests are left out: they advance only from this character's own gathering and crafting, both
	// of which already refresh on the way through. Skills come along with the inventory because they
	// share a call, not because anything here expects them to move.
	Client->FetchCharacters();
	Client->SelectCharacter(CharacterId);

	// Where the player is docked. Polled rather than assumed, because the server undocks a ship
	// that flies out of range without this client being told, and every market key depends on it.
	Client->FetchDockedStation(CharacterId);

	RefreshBook();

	// What could be repaired, and only while it is on screen: its counts move with the hangar, which a claim
	// or a fill changes, but nothing else in the game reads it.
	if (bStationOverlayOpen && StationOverlay != nullptr && StationOverlay->GetTab() == ESpaceMMOStationTab::Industry
		&& DockedStationId() != 0)
	{
		Client->FetchRepairs(CharacterId, DockedStationId());
	}
}

void ASpaceMMOPlayerController::HandleIndustryChanged()
{
	// Nothing to do but let the next frame draw. The panel reads current state rather than caching
	// its own copy, which is what keeps it from ever showing something the backend has replaced.
}

void ASpaceMMOPlayerController::HandleIndustryMessage(
	const FString& Message, const bool bSucceeded)
{
	ShowNotice(Message, bSucceeded);
}

void ASpaceMMOPlayerController::ShowTransientLine(const FString& Line)
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("%s"), *Line);

	// Its own on-screen message again, which it could not be before.
	//
	// This was folded into the character panel because on-screen messages are ordered by slot rather
	// than by key, and that panel was redrawn every frame at a zero display time -- so it took
	// whatever slot the free list handed back, and a separate three-second message landed in an
	// order nothing could influence, usually below dozens of panel lines and off the bottom of the
	// screen. The panel is gone, so nothing competes for slots and a plain message is stable again.
	//
	// Only reached when no transient-message Widget Blueprint is configured. It has no colour and no
	// position, but a gather result is the only feedback a key press gives, and losing it entirely
	// would be worse.
	if (GEngine != nullptr)
	{
		GEngine->AddOnScreenDebugMessage(TransientMessageKey, 4.0f, FColor::White, Line);
	}
}

void ASpaceMMOPlayerController::ShowNotice(const FString& Message, const bool bSucceeded)
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("%s"), *Message);

	ShowTransientMessage(Message, bSucceeded ? ESpaceMMOMessageTone::Positive : ESpaceMMOMessageTone::Warning);
}

void ASpaceMMOPlayerController::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocalController())
	{
		UpdateHudContext();
		ReportBodyRace();
	}
}

void ASpaceMMOPlayerController::ReportBodyRace()
{
	ASpaceMMOCharacterPawn* const OnFoot = Cast<ASpaceMMOCharacterPawn>(GetPawn());

	if (OnFoot == nullptr)
	{
		return;
	}

	// None until this character is found in the backend's list, and none with no backend at all; the
	// pawn then keeps CharacterMesh, unless SpaceMMO.ForceBodyRace plays it as a race, which works the
	// same signed in or not -- so the switch can be checked on a server with nobody signed in.
	int32 Race = INDEX_NONE;

	if (const USpaceMMOBackendClient* const Client = Backend(); Client != nullptr && CharacterId != 0)
	{
		// Not named Character: AController already has a member by that name.
		for (const FBackendCharacter& Owned : Client->GetCharacters())
		{
			if (Owned.Id == CharacterId)
			{
				Race = static_cast<int32>(Owned.Race);

				break;
			}
		}
	}

	OnFoot->SetBodyRace(Race);
}

void ASpaceMMOPlayerController::UpdateHudContext()
{
#if UE_BUILD_SHIPPING
	const bool bFlying = Cast<ASpaceMMOShipPawn>(GetPawn()) != nullptr;
#else
	const bool bFlying = Cast<ASpaceMMOShipPawn>(GetPawn()) != nullptr || bLookFlight;
#endif

	// HitTestInvisible rather than Visible: a readout that swallowed clicks would make the world
	// behind it unclickable, and nothing here is meant to be pressed.
	//
	// Only assigned on a change. Slate compares and skips an identical value, but saying so here
	// stops the next reader wondering whether this costs a frame.
	// HitTestInvisible for anything a player only reads: a readout that swallowed clicks would make
	// the world behind it unclickable. Visible for anything they act on — and note the enum means
	// "not hit-testable, self *and all children*", so a screen marked HitTestInvisible silently
	// stops every row inside it receiving a mouse event. That is exactly how the inventory screen
	// came to be undraggable while looking perfectly normal.
	auto Show = [](
		UUserWidget* Widget,
		const bool bWanted,
		const ESlateVisibility WhenShown = ESlateVisibility::HitTestInvisible)
	{
		if (Widget == nullptr)
		{
			return;
		}

		const ESlateVisibility Wanted = bWanted ? WhenShown : ESlateVisibility::Collapsed;

		if (Widget->GetVisibility() != Wanted)
		{
			Widget->SetVisibility(Wanted);
		}
	};

	// Nothing else while somebody is still signing in. A HUD over a world they have no character for
	// is a set of readouts about nobody, and the ship behind it is one they cannot be flying.
	//
	// Visible rather than SelfHitTestInvisible, unlike the paired panels: this one is meant to
	// swallow clicks, because it is the only thing on screen that should be reachable.
	Show(LoginScreen, bAwaitingSignIn, ESlateVisibility::Visible);

	// Visible for the same reason: each menu is the one thing meant to take clicks while it is up.
	Show(CharacterSelectScreen, ActiveMenu == ESpaceMMOMenu::CharacterSelect, ESlateVisibility::Visible);
	Show(NewCharacterScreen, ActiveMenu == ESpaceMMOMenu::NewCharacter, ESlateVisibility::Visible);
	Show(EscapeMenu, ActiveMenu == ESpaceMMOMenu::Escape, ESlateVisibility::Visible);
	Show(SettingsScreen, ActiveMenu == ESpaceMMOMenu::Settings, ESlateVisibility::Visible);

	// Choosing a character is the same moment as signing in: no character yet, so no HUD about one.
	const bool bBeforePlaying = bAwaitingSignIn
		|| ActiveMenu == ESpaceMMOMenu::CharacterSelect
		|| ActiveMenu == ESpaceMMOMenu::NewCharacter;

	if (bBeforePlaying)
	{
		Show(FlightReadout, false);
		Show(OnFootReadout, false);
		Show(Crosshair, false);
		Show(DepositPrompt, false);
		Show(SkillsScreen, false);
		Show(WeaponTreeScreen, false);
		Show(InventoryScreen, false);
		Show(EquipmentScreen, false);
		Show(CombatHud, false);
		Show(StationOverlay, false);
		Show(LootScreen, false);
		Show(LootPrompt, false);

		return;
	}

	// Exactly one of these two, never both: they share a corner deliberately, because a pilot and
	// somebody on foot are never the same moment.
	Show(FlightReadout, bFlying && !bWeaponTreeOpen);
	Show(OnFootReadout, !bFlying && !bWeaponTreeOpen);

	// Fighting is on foot (task 194). Self-hit-test-invisible, as the paired panels are: only the death panel's
	// button takes a click, never the empty screen around it.
	// Not under a weapon's trees, whose glass it would show through; nor are the readouts above.
	Show(CombatHud, !bFlying && !bWeaponTreeOpen, ESlateVisibility::SelfHitTestInvisible);

	// Dead, the cursor is freed for the Respawn button, and taken back once they are up again.
	const APawn* const Possessed = GetPawn();
	const USpaceMMOCombatComponent* const Combat =
		Possessed != nullptr ? Possessed->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;
	const bool bDeadNow = Combat != nullptr && Combat->IsDead();

	if (bDeadNow != bShowingDeath)
	{
		bShowingDeath = bDeadNow;

		// The death panel is on the combat HUD, which the trees hide.
		if (bDeadNow)
		{
			CloseWeaponTree();
		}

		ApplyMouseCapture();
	}

	// Both pawns, and gone whenever a screen is open: a reticle over an inventory is pointing at a
	// list. The widget fades itself while the camera is swung, which is a different question -- that
	// one is about whether the view still means anything, and this one is about whether the player
	// is looking at the world at all.
	Show(Crosshair,
		!bSkillsScreenOpen && !bInventoryScreenOpen && !bStationOverlayOpen && !bEquipmentScreenOpen && !bLootScreenOpen
			&& ActiveMenu == ESpaceMMOMenu::None);

	// Gathering happens on foot — the component lives on the character pawn, and a ship has nothing
	// to pick up with — so the prompt has nothing to say in flight whatever is beneath the ship.
	Show(DepositPrompt, !bFlying && !bWeaponTreeOpen);

	// A crate's prompt (task 103), on foot as the deposit's, and not over its own window once that is open.
	Show(LootPrompt, !bFlying && !bLootScreenOpen && !bWeaponTreeOpen);

	// Skills are global, so K works in the air as well as on the ground.
	//
	// SelfHitTestInvisible since a weapon's row opens its trees (task 231), for the inventory's reason below.
	Show(SkillsScreen, bSkillsScreenOpen && !bWeaponTreeOpen, ESlateVisibility::SelfHitTestInvisible);
	Show(WeaponTreeScreen, bWeaponTreeOpen, ESlateVisibility::SelfHitTestInvisible);

	// So is what you own, and where it is is the whole point -- so I works in flight too, which is
	// where a hauler most wants to know what is still sitting in a hangar.
	//
	// SelfHitTestInvisible, which is the third thing and the one that is actually wanted here: rows
	// inside it still take clicks and drags, but the screen itself does not.
	//
	// Visible looks equivalent and is not. Both screens fill the viewport, so the one added last --
	// this one -- is on top of the whole window, including the half where it draws nothing, and a
	// hit-testable root there consumes every click meant for the station overlay underneath. The
	// symptom is precise and misleading: the market panel is visible, the cursor is over it, and
	// nothing responds, while the same panel works perfectly when opened alone.
	Show(InventoryScreen, bInventoryScreenOpen, ESlateVisibility::SelfHitTestInvisible);

	// Open together, they take a side each and stop covering one another. That pairing is the whole
	// point while transferring: goods move between a hangar and a hold, and reading one with the
	// other hidden is what makes hauling feel like paperwork. Alone, each returns to the middle.
	//
	// The equipment screen takes the same left-hand place (task 193), and while it is open the station
	// overlay is hidden under it rather than closed: three panels would cover the world, and Joe chose
	// the screen just asked for over the one that was already there (16 October).
	//
	// A crate's window (task 103) takes the same place again, over both: it is what E was just pressed for.
	const bool bEquipmentShows = bEquipmentScreenOpen && !bLootScreenOpen;
	const bool bStationShows = bStationOverlayOpen && !bEquipmentScreenOpen && !bLootScreenOpen && !bWeaponTreeOpen;
	const bool bLeftTaken = bStationShows || bEquipmentShows || bLootScreenOpen;
	const bool bPaired = bLeftTaken && bInventoryScreenOpen;

	if (StationOverlay != nullptr)
	{
		StationOverlay->SetSide(bPaired ? ESpaceMMOPanelSide::Left : ESpaceMMOPanelSide::Centre);
	}

	if (EquipmentScreen != nullptr)
	{
		EquipmentScreen->SetSide(bPaired ? ESpaceMMOPanelSide::Left : ESpaceMMOPanelSide::Centre);
	}

	if (InventoryScreen != nullptr)
	{
		InventoryScreen->SetSide(bPaired ? ESpaceMMOPanelSide::Right : ESpaceMMOPanelSide::Centre);
	}

	if (LootScreen != nullptr)
	{
		LootScreen->SetSide(bPaired ? ESpaceMMOPanelSide::Left : ESpaceMMOPanelSide::Centre);
	}

	Show(LootScreen, bLootScreenOpen, ESlateVisibility::SelfHitTestInvisible);

	// SelfHitTestInvisible, as the inventory: its slots are dragged and dropped on, its empty half is not.
	Show(EquipmentScreen, bEquipmentShows, ESlateVisibility::SelfHitTestInvisible);

	// Undocking closes the station overlay rather than leaving a station's market floating over open
	// space — and it opens on docking, so arriving somewhere shows you where you have arrived.
	const int32 Station = DockedStationId();
	const bool bStationWasOpen = bStationOverlayOpen;

	if (Station == 0)
	{
		bStationOverlayOpen = false;
	}
	else if (Station != LastDockedStationId)
	{
		bStationOverlayOpen = true;
	}

	LastDockedStationId = Station;

	// The cursor follows, as it does for the death screen above. Opened here and not by Tab, the screen
	// had no cursor to click it with -- docking showed a market nobody could use until Tab was pressed
	// twice -- and undocking left the cursor free over open ground (found by the boarding playtest,
	// 17 December; it had been so since the overlay began opening on docking, 13 August).
	if (bStationOverlayOpen != bStationWasOpen)
	{
		ApplyMouseCapture();
	}

	// SelfHitTestInvisible for the same reason as the inventory screen: rows, tabs, a search box and
	// two order buttons are all clicked, but the empty half of a full-screen root must not be.
	//
	// Recomputed after the docking checks above, which can close it, so a closed overlay is never shown.
	const bool bStationShowsNow = bStationOverlayOpen && !bEquipmentScreenOpen && !bLootScreenOpen && !bWeaponTreeOpen;

	Show(StationOverlay, bStationShowsNow, ESlateVisibility::SelfHitTestInvisible);

	// A button that has asked "click again" must not still be asking when the player comes back to it.
	if (!bStationShowsNow)
	{
		CancelRepairConfirm();
	}
}

void ASpaceMMOPlayerController::ToggleStationOverlay()
{
	// Nothing when not docked. The overlay is about a place, and a refusal on every stray keypress
	// would get old faster than the information is worth.
	if (StationOverlay == nullptr || (!bStationOverlayOpen && DockedStationId() == 0))
	{
		return;
	}

	// Tab over the equipment screen brings the station back rather than closing the station underneath
	// it (Joe, 16 October): the overlay is what Tab is about, and it was hidden, not closed.
	// The trees hide it the same way.
	if (bEquipmentScreenOpen || bWeaponTreeOpen)
	{
		bEquipmentScreenOpen = false;
		LeaveWeaponTree();
		bStationOverlayOpen = true;
	}
	else
	{
		bStationOverlayOpen = !bStationOverlayOpen;
	}

	// The same reason the inventory screen does it: rows are clicked, prices are typed and buttons
	// are pressed here, none of which a captured cursor can reach.
	ApplyMouseCapture();

	UpdateHudContext();
}

bool ASpaceMMOPlayerController::IsAnyScreenOpen() const
{
	return bAwaitingSignIn || ActiveMenu != ESpaceMMOMenu::None || bInventoryScreenOpen || bStationOverlayOpen
		|| bEquipmentScreenOpen || bSkillsScreenOpen || bWeaponTreeOpen || bLootScreenOpen;
}

void ASpaceMMOPlayerController::OpenLootScreen(ASpaceMMOLootCrateActor* Crate)
{
	if (LootScreen == nullptr || Crate == nullptr)
	{
		return;
	}

	LootScreen->ShowCrate(Crate);
	bLootScreenOpen = true;

	// Beside the inventory, which is where what is taken goes (Joe, 19 October).
	if (!bInventoryScreenOpen)
	{
		ToggleInventoryScreen();
		bInventoryOpenedForLoot = true;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("HUD: crate %lld opened (dropped by %s, %d stacks)."),
		Crate->GetContainerId(), *Crate->GetDroppedBy(), Crate->GetItems().Num());

	ApplyMouseCapture();
	UpdateHudContext();
}

void ASpaceMMOPlayerController::CloseLootScreen()
{
	if (!bLootScreenOpen)
	{
		return;
	}

	bLootScreenOpen = false;

	if (bInventoryOpenedForLoot && bInventoryScreenOpen)
	{
		ToggleInventoryScreen();
	}

	bInventoryOpenedForLoot = false;

	ApplyMouseCapture();
	UpdateHudContext();
}

void ASpaceMMOPlayerController::ToggleEquipmentScreen()
{
	if (EquipmentScreen == nullptr)
	{
		return;
	}

	bEquipmentScreenOpen = !bEquipmentScreenOpen;
	LeaveWeaponTree();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("HUD: equipment screen %s (station %s)."),
		bEquipmentScreenOpen ? TEXT("opened") : TEXT("closed"),
		bStationOverlayOpen ? (bEquipmentScreenOpen ? TEXT("hidden under it") : TEXT("shown again")) : TEXT("not open"));

	// Slots are dragged to and from, which a captured cursor cannot do.
	ApplyMouseCapture();

	// Fresh on opening, as the inventory is: a laser claimed a moment ago went straight into its slot on
	// the server, and the screen opened to see it is the one that must not be stale.
	if (bEquipmentScreenOpen)
	{
		RefreshCharacterState();
	}

	UpdateHudContext();
}

void ASpaceMMOPlayerController::ShowMarketTab()
{
	if (StationOverlay != nullptr && bStationOverlayOpen)
	{
		StationOverlay->SetTab(ESpaceMMOStationTab::Market);
	}
}

void ASpaceMMOPlayerController::ShowIndustryTab()
{
	if (StationOverlay != nullptr && bStationOverlayOpen)
	{
		StationOverlay->SetTab(ESpaceMMOStationTab::Industry);
	}
}

void ASpaceMMOPlayerController::ShowQuestsTab()
{
	if (StationOverlay != nullptr && bStationOverlayOpen)
	{
		StationOverlay->SetTab(ESpaceMMOStationTab::Quests);
	}
}

void ASpaceMMOPlayerController::CaptureDirection()
{
	const UWorld* const World = GetWorld();

	const APawn* const Possessed = GetPawn();

	if (World == nullptr || Possessed == nullptr)
	{
		return;
	}

	// Both pawns keep a system position and neither shares a base that exposes it, so this asks
	// each in turn rather than inventing a common interface for one caller.
	FSystemCoordinate Where;

	if (const ASpaceMMOShipPawn* const Ship = Cast<ASpaceMMOShipPawn>(Possessed))
	{
		Where = Ship->GetSystemPosition();
	}
	else if (const ASpaceMMOCharacterPawn* const OnFoot =
		Cast<ASpaceMMOCharacterPawn>(Possessed))
	{
		Where = OnFoot->GetSystemPosition();
	}
	else
	{
		ShowTransientMessage(
			TEXT("Nothing to take a bearing from"), ESpaceMMOMessageTone::Warning);

		return;
	}

	// The nearest body, because a direction only means anything relative to one -- and standing on
	// a planet, the one underfoot is the one being authored against.
	const ASpaceMMOPlanetActor* Nearest = nullptr;
	double NearestDistance = TNumericLimits<double>::Max();

	for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
	{
		const ASpaceMMOPlanetActor* const Planet = *It;

		if (Planet == nullptr)
		{
			continue;
		}

		const double Distance =
			(Where.Kilometres - Planet->GetPlanetConfig().Centre.Kilometres).Size();

		if (Distance < NearestDistance)
		{
			NearestDistance = Distance;
			Nearest = Planet;
		}
	}

	if (Nearest == nullptr)
	{
		ShowTransientMessage(TEXT("No body to take a bearing from"), ESpaceMMOMessageTone::Warning);

		return;
	}

	const FPlanetConfig Planet = Nearest->GetPlanetConfig();

	const FVector Direction =
		(Where.Kilometres - Planet.Centre.Kilometres).GetSafeNormal();

	if (Direction.IsNearlyZero())
	{
		// Standing exactly at a body's centre names no point on its surface, which is the same
		// reason a deposit authored with a zero direction is dropped rather than placed.
		ShowTransientMessage(
			TEXT("At the centre of the body; no direction to give"), ESpaceMMOMessageTone::Warning);

		return;
	}

	// Printed as the array content actually uses, so it is a copy rather than a transcription.
	// Six decimals is about a metre on a 20 km body and well past that on a real one.
	const FString Line = FString::Printf(
		TEXT("\"direction\": [%.6f, %.6f, %.6f]"), Direction.X, Direction.Y, Direction.Z);

	// The body key is named alongside, because a direction means nothing without knowing which world
	// it is a direction on -- and it is the key rather than a display name because the key is what
	// the content file wants next to it.
	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Bearing on '%s' (%.3f km from its centre, %.0f m above nominal): %s"),
		*Nearest->BodyKey,
		NearestDistance,
		(NearestDistance - Planet.RadiusKilometres) * 1000.0,
		*Line);

	// And on screen, so somebody standing in the right place knows the key did something without
	// alt-tabbing to a log to find out.
	ShowTransientMessage(
		FString::Printf(TEXT("Bearing taken: %s"), *Line), ESpaceMMOMessageTone::Positive);
}

void ASpaceMMOPlayerController::ShowMyOrdersTab()
{
	if (StationOverlay != nullptr && bStationOverlayOpen)
	{
		StationOverlay->SetTab(ESpaceMMOStationTab::MyOrders);
	}
}

void ASpaceMMOPlayerController::ShowShipsTab()
{
	if (StationOverlay != nullptr && bStationOverlayOpen)
	{
		StationOverlay->SetTab(ESpaceMMOStationTab::Ships);
	}
}

void ASpaceMMOPlayerController::ToggleInventoryScreen()
{
	if (InventoryScreen == nullptr)
	{
		return;
	}

	bInventoryScreenOpen = !bInventoryScreenOpen;
	LeaveWeaponTree();

	// Dragging needs a cursor, and the game holds the mouse by default. ApplyMouseCapture reads the
	// screen flags, so this neither takes nor restores the preference -- somebody who pressed M for
	// their own reasons still has the cursor after closing this, and somebody who did not gets the
	// game back.
	ApplyMouseCapture();

	// Asked for on opening rather than polled. What a player owns changes on the server -- a job
	// claimed, a sale settled, another character hauling -- and a screen opened to work out where
	// something went is the worst possible moment to be showing a stale copy.
	if (bInventoryScreenOpen)
	{
		RefreshCharacterState();
	}

	UpdateHudContext();
}

void ASpaceMMOPlayerController::ToggleSkillsScreen()
{
	bSkillsScreenOpen = !bSkillsScreenOpen;

	// K over a weapon's trees closes both: they are the skills screen's.
	CloseWeaponTree();

	// Its weapons' rows are clicked (task 231).
	ApplyMouseCapture();

	// Applied immediately rather than waiting for the next tick, so the screen answers the keypress
	// in the frame it was pressed.
	UpdateHudContext();
}

void ASpaceMMOPlayerController::OpenWeaponTree(const FString& SkillKey)
{
	if (WeaponTreeScreen == nullptr || bShowingDeath)
	{
		return;
	}

	CloseLootScreen();
	bInventoryScreenOpen = false;
	bEquipmentScreenOpen = false;
	bSkillsScreenOpen = true;
	bWeaponTreeOpen = true;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("HUD: %s's skill trees opened."), *SkillKey);

	WeaponTreeScreen->Open(SkillKey);

	ApplyMouseCapture();
	UpdateHudContext();
}

void ASpaceMMOPlayerController::CloseWeaponTree()
{
	if (!bWeaponTreeOpen)
	{
		return;
	}

	bWeaponTreeOpen = false;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("HUD: the skill trees closed."));

	if (WeaponTreeScreen != nullptr)
	{
		WeaponTreeScreen->Closed();
	}

	ApplyMouseCapture();
	UpdateHudContext();
}

void ASpaceMMOPlayerController::LeaveWeaponTree()
{
	if (bWeaponTreeOpen)
	{
		bSkillsScreenOpen = false;
		CloseWeaponTree();
	}
}

void ASpaceMMOPlayerController::ApplyWeaponTree()
{
	if (bWeaponTreeOpen && WeaponTreeScreen != nullptr)
	{
		WeaponTreeScreen->Apply();
	}
}

void ASpaceMMOPlayerController::ResetWeaponTree()
{
	if (bWeaponTreeOpen && WeaponTreeScreen != nullptr)
	{
		WeaponTreeScreen->Reset();
	}
}

void ASpaceMMOPlayerController::OnRep_CharacterId()
{
	RefreshPossessedPawn();

	RefreshCharacterState();
}

void ASpaceMMOPlayerController::RefreshCharacterState()
{
	if (CharacterId == 0 || !IsLocalController())
	{
		return;
	}

	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || !Client->IsSignedIn())
	{
		return;
	}

	Client->SelectCharacter(CharacterId);

	// The balance lives on the character list, which is otherwise only read once at sign-in. Without
	// this it would be correct exactly until the first job fee and wrong from then on -- and a wrong
	// number displayed confidently is worse than no number, because the refusal that eventually
	// follows makes no sense next to it.
	Client->FetchCharacters();

	// Quests advance as a consequence of gathering and crafting, both of which route through here,
	// so refreshing alongside skills and inventory keeps the journal honest without a poll of its
	// own. A step that had quietly advanced and a panel that still showed the old count would be
	// the same class of bug as the frozen balance.
	Client->FetchQuests(CharacterId);

	// The book too, since a fill by somebody else changes it without this client doing anything.
	RefreshBook();

	if (!bIndustryBound)
	{
		bIndustryBound = true;

		Client->OnIndustryChanged.AddDynamic(
			this, &ASpaceMMOPlayerController::HandleIndustryChanged);
		Client->OnIndustryMessage.AddDynamic(
			this, &ASpaceMMOPlayerController::HandleIndustryMessage);

		// Bound beside the industry delegates and guarded by the same flag, because identity can
		// resolve more than once and a second binding would say everything twice.
		Client->OnShipSummoned.AddDynamic(
			this, &ASpaceMMOPlayerController::HandleShipSummoned);

		Client->FetchRecipes();

		// Polled, because nothing pushes a countdown and nothing pushes another player's trade.
		// Two seconds is far coarser than the display, which is deliberate: the panel renders the
		// server's last answer plus nothing, so a stale second is honest where a locally-decremented
		// one would eventually be wrong.
		//
		// A poll standing in for a push, and it should become one when there is a real UI — four
		// small reads per client every two seconds does not survive a populated station.
		GetWorldTimerManager().SetTimer(
			StateRefreshTimer, this, &ASpaceMMOPlayerController::PollServerState, 2.0f, true);
	}

	Client->FetchJobs(CharacterId);
}

FString ASpaceMMOPlayerController::GetCharacterBalance() const
{
	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return FString();
	}

	// Not named Character: AController already has a member by that name, and shadowing it is a
	// warning this project treats as an error.
	for (const FBackendCharacter& Owned : Client->GetCharacters())
	{
		if (Owned.Id == CharacterId)
		{
			return Owned.FormatBalance();
		}
	}

	// Empty until the character list has been read. A confident zero is indistinguishable from being
	// broke, and the two want different reactions from whoever is reading it.
	return FString();
}

FString ASpaceMMOPlayerController::GroupDigits(const int64 Value)
{
	const FString Digits = FString::Printf(TEXT("%lld"), FMath::Abs(Value));

	FString Grouped;

	for (int32 Index = 0; Index < Digits.Len(); ++Index)
	{
		// Counted from the right, so the leading group is the short one: 1234567 groups as
		// 1,234,567 rather than 123,456,7.
		if (Index > 0 && (Digits.Len() - Index) % 3 == 0)
		{
			Grouped.AppendChar(TEXT(','));
		}

		Grouped.AppendChar(Digits[Index]);
	}

	// XP is never negative today, but a formatter that silently drops a sign is a formatter that
	// lies the first time it is reused for a balance or a delta.
	return Value < 0 ? TEXT("-") + Grouped : Grouped;
}

void ASpaceMMOPlayerController::BeginIdentifying()
{
	const UWorld* World = GetWorld();

	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	USpaceMMOBackendClient* Backend =
		GameInstance != nullptr
			? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
			: nullptr;

	if (Backend == nullptr)
	{
		return;
	}

	FParse::Value(FCommandLine::Get(), TEXT("CharacterId="), DesiredCharacterId);

	// Already signed in — a level transition, say — so there is nothing to wait for.
	if (Backend->IsSignedIn())
	{
		PresentCredentials();

		return;
	}

	// Bound before deciding how the session will arrive, because every route ends in the same three
	// answers and the two paths had already drifted: the login screen subscribed to the session and
	// not to the character list, so signing in worked and then nothing followed it -- no identity,
	// no inventory, no skills, and no error to say why.
	Backend->OnSessionChanged.AddDynamic(this, &ASpaceMMOPlayerController::HandleSessionChanged);
	Backend->OnCharactersLoaded.AddDynamic(this, &ASpaceMMOPlayerController::HandleCharactersLoaded);
	Backend->OnFailed.AddDynamic(this, &ASpaceMMOPlayerController::HandleBackendFailed);

	FString Email;
	FString Password;

	// The credentials file wins over everything, including a remembered session. It exists so that
	// two clients on one desktop can be two different players, and a remembered token would quietly
	// make both of them whoever signed in last -- which is the one thing that arrangement is for.
	const bool bHaveCredentials = FindCredentials(Email, Password);

	bSignedInFromCredentialsFile = bHaveCredentials;

	if (!bHaveCredentials && Backend->RestoreRememberedSession())
	{
		PresentCredentials();

		return;
	}

	if (!bHaveCredentials)
	{
		// A screen to ask on, or nothing to ask with. Without one this connection simply has no
		// identity and every action that needs one says so where it is needed -- which is the state
		// the automated runs and any machine without a Widget Blueprint are in.
		if (LoginScreen != nullptr)
		{
			bAwaitingSignIn = true;

			// Released, and the world hidden behind the screen. A captured cursor cannot reach a
			// text box, and a sign-in nobody can type into is worse than no screen at all.
			ApplyMouseCapture();
			UpdateHudContext();

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("No credentials found; asking for a sign-in."));

			return;
		}

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("No credentials found and no login screen configured; this connection will have "
				 "no character."));

		return;
	}

	// The email is logged and the password never is. A mangled address is the single most likely
	// reason a login fails here, and it is invisible unless the value actually used is shown —
	// which cost a debugging round when "joe@gmail.com" arrived as "joe@gmail".
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Signing in as %s."), *Email);

	Backend->LogIn(Email, Password);
}

bool ASpaceMMOPlayerController::FindCredentials(FString& OutEmail, FString& OutPassword)
{
	// Not stopping at ',' or ')': FParse::Value's default would cut a password containing either short, and
	// the refusal would read as a wrong password (see BeginSmokeTest).
	const bool bFromCommandLine =
		FParse::Value(FCommandLine::Get(), TEXT("BackendEmail="), OutEmail, false)
		&& FParse::Value(FCommandLine::Get(), TEXT("BackendPassword="), OutPassword, false);

	if (bFromCommandLine)
	{
		return true;
	}

	// Overridable so two clients on one machine can be two different players — which is exactly
	// what testing a server needs, and impossible when both read the same file.
	FString Path;

	if (!FParse::Value(FCommandLine::Get(), TEXT("BackendLoginFile="), Path) || Path.IsEmpty())
	{
		Path = FPaths::Combine(
			FPaths::ProjectDir(), TEXT(".."), TEXT("secrets"), TEXT("player-login.txt"));
	}

	TArray<FString> Lines;

	if (!FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.Num() < 2)
	{
		return false;
	}

	OutEmail = Lines[0].TrimStartAndEnd();
	OutPassword = Lines[1].TrimStartAndEnd();

	return !OutEmail.IsEmpty() && !OutPassword.IsEmpty();
}

void ASpaceMMOPlayerController::HandleBackendFailed(const FBackendFailure& Failure)
{
	// After sign-in, failures belong to whatever the player just did — a refused craft, most often —
	// and they are the only explanation available. Until this was here, every post-login failure was
	// discarded, so pressing a key with too little ore produced no message, no log line, and nothing
	// on screen: identical to the key not being bound.
	if (bPresented)
	{
		ShowNotice(
			Failure.Message.IsEmpty()
				? FString::Printf(TEXT("Refused (%d)"), Failure.HttpStatus)
				: Failure.Message,
			false);

		return;
	}

	UE_LOG(LogSpaceMMOBackend, Warning,
		TEXT("Sign-in failed (%d): %s. This connection will have no character, so gathering will "
			 "credit nobody. Check the address above is the one you registered, and that the "
			 "account exists."),
		Failure.HttpStatus,
		*Failure.Message);
}

void ASpaceMMOPlayerController::HandleSessionChanged(const bool bIsSignedIn)
{
	if (!bIsSignedIn)
	{
		return;
	}

	// Whichever way the session arrived -- typed, restored, or from the credentials file -- the
	// screen has done its job and the world comes back.
	if (bAwaitingSignIn)
	{
		bAwaitingSignIn = false;

		ApplyMouseCapture();
		UpdateHudContext();
	}

	const UWorld* World = GetWorld();

	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	USpaceMMOBackendClient* Backend =
		GameInstance != nullptr
			? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
			: nullptr;

	if (Backend == nullptr)
	{
		return;
	}

	// A named character still has to be confirmed as one this account owns, and the list is how the
	// client discovers that. It is not a security check — the server repeats it — but sending a
	// claim the account plainly cannot back is a guaranteed refusal.
	Backend->FetchCharacters();
}

void ASpaceMMOPlayerController::HandleCharactersLoaded()
{
	PresentCredentials();
}

void ASpaceMMOPlayerController::PresentCredentials()
{
	if (bPresented)
	{
		return;
	}

	const UWorld* World = GetWorld();

	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	const USpaceMMOBackendClient* Backend =
		GameInstance != nullptr
			? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
			: nullptr;

	if (Backend == nullptr || !Backend->IsSignedIn())
	{
		return;
	}

	// Already choosing. The list can arrive more than once, and a second arrival must not throw
	// somebody off the screen they are typing a name into.
	if (ActiveMenu == ESpaceMMOMenu::CharacterSelect || ActiveMenu == ESpaceMMOMenu::NewCharacter)
	{
		return;
	}

	const FSpaceMMOOpening Opening = FSpaceMMOOpening::Decide(
		DesiredCharacterId,
		bSignedInFromCredentialsFile,
		Backend->GetCharacters(),
		CharacterSelectScreen != nullptr,
		NewCharacterScreen != nullptr);

	switch (Opening.Kind)
	{
	case ESpaceMMOOpening::Claim:
		PlayCharacter(Opening.CharacterId);
		return;

	case ESpaceMMOOpening::ChooseCharacter:
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Signed in with %d character(s); showing character select."),
			Backend->GetCharacters().Num());
		ShowMenu(ESpaceMMOMenu::CharacterSelect);
		return;

	case ESpaceMMOOpening::CreateCharacter:
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Signed in with no characters; showing new character."));
		ShowMenu(ESpaceMMOMenu::NewCharacter);
		return;

	default:
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Signed in but this account has no characters; nothing to play as."));
		return;
	}
}

void ASpaceMMOPlayerController::PlayCharacter(const int32 ClaimedCharacterId)
{
	if (bPresented || ClaimedCharacterId == 0)
	{
		return;
	}

	const USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || !Client->IsSignedIn())
	{
		return;
	}

	bPresented = true;

	ShowMenu(ESpaceMMOMenu::None);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Claiming character %d."), ClaimedCharacterId);

	ServerIdentify(Client->GetSessionToken(), ClaimedCharacterId);
}

UUserWidget* ASpaceMMOPlayerController::MenuWidget(const ESpaceMMOMenu Menu) const
{
	switch (Menu)
	{
	case ESpaceMMOMenu::CharacterSelect:
		return CharacterSelectScreen;

	case ESpaceMMOMenu::NewCharacter:
		return NewCharacterScreen;

	case ESpaceMMOMenu::Escape:
		return EscapeMenu;

	case ESpaceMMOMenu::Settings:
		return SettingsScreen;

	default:
		return nullptr;
	}
}

void ASpaceMMOPlayerController::ShowMenu(const ESpaceMMOMenu Menu)
{
	if (!IsLocalController())
	{
		return;
	}

	// An unconfigured menu is no menu, rather than a state that hides the HUD with nothing to show.
	ActiveMenu = Menu != ESpaceMMOMenu::None && MenuWidget(Menu) == nullptr ? ESpaceMMOMenu::None : Menu;

	// Each screen reads its state fresh on every opening: a settings screen showing what was set
	// last time it was open, rather than now, would Apply a stale value over a newer one.
	switch (ActiveMenu)
	{
	case ESpaceMMOMenu::CharacterSelect:
		CharacterSelectScreen->Open();
		break;

	case ESpaceMMOMenu::NewCharacter:
		NewCharacterScreen->Open();
		break;

	case ESpaceMMOMenu::Settings:
		SettingsScreen->Open();
		break;

	default:
		break;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Menus: showing %s."), *UEnum::GetValueAsString(ActiveMenu));

	// Visibility before input, so the widget being focused is one that is on screen.
	UpdateHudContext();
	ApplyMouseCapture();
}

void ASpaceMMOPlayerController::HandleEscape()
{
	// Logged with everything it decides on. Esc that "did nothing" on 1 October left no trace at all,
	// and from the outside a key that never arrives and a key that arrives and is refused look the same.
	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Menus: Esc pressed (playing %d, inventory %d, equipment %d, station %d, skills %d, trees %d, menu %s)."),
		bPresented ? 1 : 0, bInventoryScreenOpen ? 1 : 0, bEquipmentScreenOpen ? 1 : 0, bStationOverlayOpen ? 1 : 0,
		bSkillsScreenOpen ? 1 : 0, bWeaponTreeOpen ? 1 : 0,
		*UEnum::GetValueAsString(ActiveMenu));

	// A crate's window first, with the inventory it opened beside it: the two came together.
	if (bLootScreenOpen)
	{
		CloseLootScreen();

		return;
	}

	// Back to the skills screen it was opened from.
	if (bWeaponTreeOpen)
	{
		CloseWeaponTree();

		return;
	}

	// An open screen first, then the menu (Joe, 1 October).
	if (bInventoryScreenOpen)
	{
		ToggleInventoryScreen();

		return;
	}

	// Before the station, which it covers: Esc closes what is in front, and the station shows again.
	if (bEquipmentScreenOpen)
	{
		ToggleEquipmentScreen();

		return;
	}

	if (bStationOverlayOpen)
	{
		ToggleStationOverlay();

		return;
	}

	if (bSkillsScreenOpen)
	{
		ToggleSkillsScreen();

		return;
	}

	// Only once playing. Before that the screens up are sign-in and select, which have their own way
	// out, and an Esc menu offering Resume over them would resume nothing.
	if (bPresented)
	{
		ShowMenu(ESpaceMMOMenu::Escape);
	}
}

void ASpaceMMOPlayerController::SignOutAndReload()
{
	if (USpaceMMOBackendClient* Client = Backend())
	{
		Client->SignOut();
	}

	ShowMenu(ESpaceMMOMenu::None);

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Menus: signed out; %s."),
		GetNetMode() == NM_Client ? TEXT("reconnecting") : TEXT("reopening the map"));

	// A client of a dedicated server reconnects: the server destroys this connection's controller,
	// which records where the character was (see Destroyed), and the new connection starts at
	// sign-in. Standalone, the map reopens and the same thing happens locally.
	if (GetNetMode() == NM_Client)
	{
		ConsoleCommand(TEXT("reconnect"));

		return;
	}

	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

void ASpaceMMOPlayerController::SpaceMMOShowMenu(const FString& Which)
{
	ESpaceMMOMenu Menu = ESpaceMMOMenu::None;

	if (Which.Equals(TEXT("Select"), ESearchCase::IgnoreCase))
	{
		Menu = ESpaceMMOMenu::CharacterSelect;
	}
	else if (Which.Equals(TEXT("New"), ESearchCase::IgnoreCase))
	{
		Menu = ESpaceMMOMenu::NewCharacter;
	}
	else if (Which.Equals(TEXT("Esc"), ESearchCase::IgnoreCase))
	{
		Menu = ESpaceMMOMenu::Escape;
	}
	else if (Which.Equals(TEXT("Settings"), ESearchCase::IgnoreCase))
	{
		Menu = ESpaceMMOMenu::Settings;
	}

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Menus: SpaceMMOShowMenu '%s' asked for %s; it is %s."),
		*Which,
		*UEnum::GetValueAsString(Menu),
		Menu == ESpaceMMOMenu::None || MenuWidget(Menu) != nullptr ? TEXT("configured") : TEXT("NOT configured"));

	ShowMenu(Menu);
}

void ASpaceMMOPlayerController::SpaceMMOLookPanels(
	const FString& View, const FString& TabOrShot, const FString& Shot, const FString& More)
{
#if UE_BUILD_SHIPPING
	UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: SpaceMMOLookPanels is not in a shipping build."));
#else
	USpaceMMOBackendClient* const Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	// One parameter per word: an exec function drops whatever is past its last one, which is how
	// "Pair Market prompt shot" once ran without its "shot" and waited for a capture that never came.
	const TArray<FString> Words = {TabOrShot, Shot, More};
	const bool bShot = Words.ContainsByPredicate([](const FString& W) { return W.Equals(TEXT("shot"), ESearchCase::IgnoreCase); });
	const bool bPrompt = Words.ContainsByPredicate([](const FString& W) { return W.Equals(TEXT("prompt"), ESearchCase::IgnoreCase); });

	Client->UseSampleDataForLook();

	// Past sign-in and out of any menu, as though playing: the panels are hidden before that. Except the
	// sign-in view, which is the screen before all of it, shown with a sample refusal so its red line is seen.
	const bool bSignIn = View.Equals(TEXT("SignIn"), ESearchCase::IgnoreCase);

	bAwaitingSignIn = bSignIn && LoginScreen != nullptr;
	ShowMenu(ESpaceMMOMenu::None);

	if (bSignIn && LoginScreen != nullptr)
	{
		LoginScreen->FailureText = TEXT("Wrong email or password. (sample)");
		LoginScreen->FillSampleForLook();
	}

	// The flight HUD on foot, with sample figures and the message stack's two tones.
	bLookFlight = View.Equals(TEXT("Flight"), ESearchCase::IgnoreCase);

	if (bLookFlight)
	{
		if (FlightReadout != nullptr)
		{
			FlightReadout->ShowSampleForLook();
		}

		ShowTransientMessage(TEXT("+3 Ferrite Ore   (+12 xp)   41 left"), ESpaceMMOMessageTone::Positive);
		ShowTransientMessage(TEXT("Docked at Borlash. Your ship is in the hangar."), ESpaceMMOMessageTone::Positive);
		ShowNotice(TEXT("Borlash's airspace is closed. Dock at one of its four corner docking stations."), false);
	}

	const bool bPair = View.Equals(TEXT("Pair"), ESearchCase::IgnoreCase);

	// Combat and Dead: the combat HUD over sample numbers (task 194). The component is the possessed pawn's own,
	// attached because a standalone game is its own server.
	const bool bCombatLook = View.Equals(TEXT("Combat"), ESearchCase::IgnoreCase);
	const bool bDeadLook = View.Equals(TEXT("Dead"), ESearchCase::IgnoreCase);

	if (bCombatLook || bDeadLook)
	{
		if (USpaceMMOCombatComponent* Combat =
			GetPawn() != nullptr ? GetPawn()->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
		{
			Combat->ShowSampleForLook(bDeadLook);
		}
		else
		{
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: no combat component on %s to show."), *GetNameSafe(GetPawn()));
		}

		// What the death cost, on the panel (task 103). Said when it cannot be, rather than leaving a panel with no
		// table looking like a table that failed to draw.
		if (bDeadLook)
		{
			if (USpaceMMOLootComponent* Loot =
				GetPawn() != nullptr ? GetPawn()->FindComponentByClass<USpaceMMOLootComponent>() : nullptr)
			{
				Loot->ShowSampleDeathReportForLook();
			}
			else
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: no loot component on %s to report a death."),
					*GetNameSafe(GetPawn()));
			}
		}
	}

	// Crate and Loot (task 103): a dropped crate beside this character with sample contents -- the prompt over it,
	// or its window beside the inventory. "far" stands it 22 m off so the beam is in view; "fading" gives it 30 s left.
	const bool bCrateLook = View.Equals(TEXT("Crate"), ESearchCase::IgnoreCase);
	const bool bLootLook = View.Equals(TEXT("Loot"), ESearchCase::IgnoreCase);

	bLootScreenOpen = false;

	if (const ASpaceMMOCharacterPawn* Beside = Cast<ASpaceMMOCharacterPawn>(GetPawn());
		Beside != nullptr && (bCrateLook || bLootLook))
	{
		const bool bFar = Words.ContainsByPredicate([](const FString& W) { return W.Equals(TEXT("far"), ESearchCase::IgnoreCase); });
		const bool bFading = Words.ContainsByPredicate([](const FString& W) { return W.Equals(TEXT("fading"), ESearchCase::IgnoreCase); });

		ASpaceMMOLootCrateActor* Crate = nullptr;

		for (TActorIterator<ASpaceMMOLootCrateActor> It(GetWorld()); It; ++It)
		{
			Crate = *It;
		}

		if (Crate == nullptr)
		{
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			Crate = GetWorld()->SpawnActor<ASpaceMMOLootCrateActor>(Spawn);
		}

		if (Crate != nullptr)
		{
			Crate->ShowSampleForLook(Beside, bFar ? 22.0 : 3.0, bFar ? 0.0 : 1.2, bFading ? 30.0 : 552.0);

			if (bLootLook && LootScreen != nullptr)
			{
				LootScreen->ShowCrate(Crate);
				bLootScreenOpen = true;
			}
		}
	}

	// SignedInElsewhere and Disconnected: the panel a window shows once its session is over (task 199), made here
	// as the fallback map makes it, since a look run has no server to lose. Over the HUD rather than instead of it,
	// which the panel's dark background hides either way.
	const bool bElsewhereLook = View.Equals(TEXT("SignedInElsewhere"), ESearchCase::IgnoreCase);

	if (bElsewhereLook || View.Equals(TEXT("Disconnected"), ESearchCase::IgnoreCase))
	{
		if (SessionEndedScreen == nullptr)
		{
			SessionEndedScreen = CreateHudWidget<USpaceMMOSessionEndedScreen>(
				this, GetDefault<USpaceMMOHudSettings>()->SessionEndedScreen, TEXT("session-ended screen"));
		}

		if (SessionEndedScreen != nullptr)
		{
			SessionEndedScreen->Show(
				bElsewhereLook ? ESpaceMMOSessionEnd::SignedInElsewhere : ESpaceMMOSessionEnd::LostConnection);
		}
	}

	// Gear: the equipment screen beside the inventory (task 193), and docked, so the station overlay is open
	// underneath it and the capture shows it staying hidden.
	const bool bGear = View.Equals(TEXT("Gear"), ESearchCase::IgnoreCase);

	bInventoryScreenOpen = bPair || bGear || bLootLook || View.Equals(TEXT("Inventory"), ESearchCase::IgnoreCase);
	bStationOverlayOpen = bPair || bGear || View.Equals(TEXT("Station"), ESearchCase::IgnoreCase);
	bEquipmentScreenOpen = bGear || View.Equals(TEXT("Equipment"), ESearchCase::IgnoreCase);
	bSkillsScreenOpen = View.Equals(TEXT("Skills"), ESearchCase::IgnoreCase);

	// Docked as of now, so the overlay is not closed for want of a station or reopened as an arrival.
	LastDockedStationId = DockedStationId();

	const TPair<const TCHAR*, ESpaceMMOStationTab> Tabs[] = {
		{TEXT("Market"), ESpaceMMOStationTab::Market},
		{TEXT("Industry"), ESpaceMMOStationTab::Industry},
		{TEXT("Quests"), ESpaceMMOStationTab::Quests},
		{TEXT("MyOrders"), ESpaceMMOStationTab::MyOrders},
		{TEXT("Ships"), ESpaceMMOStationTab::Ships},
	};

	FString TabName;

	for (const auto& Tab : Tabs)
	{
		if (StationOverlay != nullptr && TabOrShot.Equals(Tab.Key, ESearchCase::IgnoreCase))
		{
			StationOverlay->SetTab(Tab.Value);
			TabName = Tab.Key;
		}
	}

	// Ferrite ore selected, so the market shows a row picked and its book underneath.
	if (bStationOverlayOpen && StationOverlay != nullptr)
	{
		StationOverlay->SelectMarketItem(2);
	}

	// "short": the recipe whose four inputs this hangar has none of, so the wrapped inputs line and the
	// counted shortfall are what is looked at (Joe, 3 October).
	if (Words.ContainsByPredicate([](const FString& W) { return W.Equals(TEXT("short"), ESearchCase::IgnoreCase); }))
	{
		SelectRecipe(1);
	}

	// REPAIRS (task 196): each word opens the sample row that shows it. "confirm" gives the repair that
	// destroys its first press; "nodamage" and "checking" empty the section.
	auto HasWord = [&Words](const TCHAR* Word)
	{
		return Words.ContainsByPredicate([Word](const FString& W) { return W.Equals(Word, ESearchCase::IgnoreCase); });
	};

	const TPair<const TCHAR*, int64> RepairLooks[] = {
		{TEXT("repair"), 602},
		{TEXT("topup"), 603},
		{TEXT("free"), 604},
		{TEXT("wornout"), 605},
		{TEXT("confirm"), 605},
		{TEXT("unpriced"), 606},
		{TEXT("repairshort"), 607},
	};

	bool bRepairLook = false;

	for (const auto& Look : RepairLooks)
	{
		if (HasWord(Look.Key))
		{
			SelectRepair(Look.Value);

			bRepairLook = true;
		}
	}

	// Taken back first, since this runs twice (below) and a second press would be the one that sends.
	if (HasWord(TEXT("confirm")))
	{
		CancelRepairConfirm();
		PressStartBar();
	}

	if (HasWord(TEXT("nodamage")) || HasWord(TEXT("checking")))
	{
		Client->ClearRepairsForLook(HasWord(TEXT("nodamage")));

		bRepairLook = true;
	}

	if (bRepairLook && StationOverlay != nullptr)
	{
		StationOverlay->ScrollIndustryToEndForLook();
	}

	UpdateHudContext();

	if (bPrompt)
	{
		if (bStationOverlayOpen && StationOverlay != nullptr)
		{
			StationOverlay->BeginOrder(false);
		}
		else if (bInventoryScreenOpen && InventoryScreen != nullptr)
		{
			FSpaceMMOInventoryLine Scrap;
			Scrap.InventoryId = 2;
			Scrap.ItemDefId = 1;
			Scrap.Quantity = 120;
			Scrap.Label = TEXT("Scrap Alloy");
			Scrap.Amount = TEXT("120");

			InventoryScreen->BeginTransfer(Scrap, 3);
		}
	}

	UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: SpaceMMOLookPanels %s %s %s %s -- inventory %d, equipment %d, station %d, skills %d, shot %d."),
		*View, *TabOrShot, *Shot, *More, bInventoryScreenOpen ? 1 : 0, bEquipmentScreenOpen ? 1 : 0, bStationOverlayOpen ? 1 : 0,
		bSkillsScreenOpen ? 1 : 0, bShot ? 1 : 0);

	if (!bShot)
	{
		return;
	}

	// Fall <Backward|Forward|ToLeft|ToRight> shot: the death played on this character, captured without the HUD
	// as it goes down and once it lies still (task 201), for looking at the clips on each race
	// (SpaceMMO.ForceBodyRace). Its own timings, so the fall starts after the sign-in screen has been cleared.
	if (View.Equals(TEXT("Fall"), ESearchCase::IgnoreCase))
	{
		const int64 FallValue = StaticEnum<ESpaceMMOFall>()->GetValueByNameString(TabOrShot);
		const ESpaceMMOFall Fall = FallValue == INDEX_NONE ? ESpaceMMOFall::Backward : static_cast<ESpaceMMOFall>(FallValue);
		const FString FallName = StaticEnum<ESpaceMMOFall>()->GetNameStringByValue(static_cast<int64>(Fall));
		const FString Race = FString::FromInt(IConsoleManager::Get().FindConsoleVariable(TEXT("SpaceMMO.ForceBodyRace"))->GetInt());

		FTimerHandle Begin;
		GetWorldTimerManager().SetTimer(Begin, [this, Fall]()
		{
			bAwaitingSignIn = false;
			ShowMenu(ESpaceMMOMenu::None);

			if (ASpaceMMOCharacterPawn* Body = Cast<ASpaceMMOCharacterPawn>(GetPawn()))
			{
				Body->ShowDeath(Fall, 0, 0.0);
			}
		}, 2.5f, false);

		const float Frames[] = {0.3f, 0.7f, 1.2f, 4.0f};

		for (int32 Frame = 0; Frame < UE_ARRAY_COUNT(Frames); ++Frame)
		{
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir() /
				FString::Printf(TEXT("LookPanels_Fall_%s_race%s_%d.png"), *FallName, *Race, Frame));

			FTimerHandle Capture;
			GetWorldTimerManager().SetTimer(Capture, [Path]()
			{
				FScreenshotRequest::RequestScreenshot(Path, false, false);

				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: captured %s."), *Path);
			}, 2.5f + Frames[Frame], false);
		}

		FTimerHandle Leave;
		GetWorldTimerManager().SetTimer(Leave, [this]() { QuitGame(); }, 8.0f, false);

		return;
	}

	// A crate's variants each their own file (task 103): one name for all three kept only the last. REPAIRS' too
	// (task 196), and for the reason below as well: the repeat puts the sample data back, so "nodamage" captured
	// the full list until its word went again.
	FString Variant;

	for (const TCHAR* Word : {TEXT("far"), TEXT("fading"), TEXT("repair"), TEXT("topup"), TEXT("free"), TEXT("wornout"),
			 TEXT("confirm"), TEXT("unpriced"), TEXT("repairshort"), TEXT("nodamage"), TEXT("checking")})
	{
		if (Words.ContainsByPredicate([Word](const FString& W) { return W.Equals(Word, ESearchCase::IgnoreCase); }))
		{
			Variant += FString(TEXT("_")) + Word;
		}
	}

	const FString Name = FString::Printf(TEXT("LookPanels_%s%s%s%s.png"), *View,
		TabName.IsEmpty() ? TEXT("") : *(TEXT("_") + TabName), bPrompt ? TEXT("_prompt") : TEXT(""), *Variant);
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir() / Name);

	// Again just before the capture: without a server, a failed sign-in arrives a moment after start-up and
	// puts the sign-in screen back over everything, which would be a screenshot of the wrong thing. Without
	// "prompt", so a prompt opened above is left open rather than opened twice.
	FTimerHandle Again;
	//
	// A crate's variant word goes again too, in the tab's place (task 103): left out, the crate it set up was put back
	// to the plain one before the capture, and "far" and "fading" captured the plain crate.
	const FString AgainWord = Variant.IsEmpty() ? TabName : Variant.RightChop(1);

	GetWorldTimerManager().SetTimer(Again, [this, View, AgainWord]()
	{
		SpaceMMOLookPanels(View, AgainWord, FString(), FString());
	}, 2.5f, false);

	FTimerHandle Capture;
	GetWorldTimerManager().SetTimer(Capture, [Path]()
	{
		FScreenshotRequest::RequestScreenshot(Path, true, false);

		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Look: captured %s."), *Path);
	}, 3.5f, false);

	FTimerHandle Leave;
	GetWorldTimerManager().SetTimer(Leave, [this]() { QuitGame(); }, 5.5f, false);
#endif
}

void ASpaceMMOPlayerController::QuitGame()
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Menus: quitting."));

	// A clean quit, which is what records whereabouts on the way out.
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void ASpaceMMOPlayerController::ServerIdentify_Implementation(
	const FString& Token, const int32 ClaimedCharacterId)
{
	const UWorld* World = GetWorld();

	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	USpaceMMOBackendClient* Backend =
		GameInstance != nullptr
			? GameInstance->GetSubsystem<USpaceMMOBackendClient>()
			: nullptr;

	if (Backend == nullptr)
	{
		return;
	}

	// Nothing about the claim is trusted here. The backend decides, using the token as proof, and
	// the id the client sent is only the question being asked.
	TWeakObjectPtr<ASpaceMMOPlayerController> WeakThis(this);

	Backend->ResolveCharacterAsServer(
		Token,
		ClaimedCharacterId,
		USpaceMMOBackendClient::FOnCharacterResolved::CreateLambda(
			[WeakThis, ClaimedCharacterId](const FBackendResolvedCharacter& Resolved)
			{
				ASpaceMMOPlayerController* Controller = WeakThis.Get();

				if (Controller == nullptr)
				{
					return;
				}

				if (Resolved.CharacterId == 0)
				{
					// Logged, and the connection simply stays anonymous. Kicking would be the
					// harsher option and is worth considering once there is a login screen to send
					// somebody back to.
					UE_LOG(LogSpaceMMOBackend, Warning,
						TEXT("Refused claim on character %d: the token does not entitle it."),
						ClaimedCharacterId);

					return;
				}

				// One character in the world per account, the newest sign-in winning (task 199). Before adopting, so
				// a replaced copy of this same character can hand over where it stands.
				FBackendResolvedCharacter Taking = Resolved;

				Controller->EndEarlierSessions(Taking);
				Controller->AdoptIdentity(Taking);

				UE_LOG(LogSpaceMMOBackend, Log,
					TEXT("Connection identified as character %d (%s) on account %d."),
					Resolved.CharacterId, *Resolved.CharacterName, Resolved.AccountId);
			}));
}

void ASpaceMMOPlayerController::EndEarlierSessions(FBackendResolvedCharacter& Resolved)
{
	UWorld* World = GetWorld();

	if (World == nullptr || !HasAuthority() || Resolved.AccountId == 0)
	{
		return;
	}

	// Gathered first: ending one destroys it, which is no time to be walking the list it is in.
	TArray<ASpaceMMOPlayerController*> Earlier;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ASpaceMMOPlayerController* Other = Cast<ASpaceMMOPlayerController>(It->Get());

		if (Other != nullptr && Other != this && EndedBySignIn(Other->AccountId, Resolved.AccountId))
		{
			Earlier.Add(Other);
		}
	}

	for (ASpaceMMOPlayerController* Other : Earlier)
	{
		// The same character: where its pawn stands now, rather than the backend's record, which is up to a
		// whereabouts interval old. A crashed window's pawn is still standing where it was.
		if (Other->CharacterId == Resolved.CharacterId && Other->bPlacedForThisSession)
		{
			const APawn* Standing = Other->GetPawn();

			if (const ASpaceMMOShipPawn* Ship = Cast<ASpaceMMOShipPawn>(Standing))
			{
				Resolved.bHasLastPosition = true;
				Resolved.LastPositionKilometres = Ship->GetSystemPosition().Kilometres;
				Resolved.bLastSeenFlying = true;
			}
			else if (const ASpaceMMOCharacterPawn* OnFoot = Cast<ASpaceMMOCharacterPawn>(Standing))
			{
				Resolved.bHasLastPosition = true;
				Resolved.LastPositionKilometres = OnFoot->GetSystemPosition().Kilometres;
				Resolved.bLastSeenFlying = false;
			}
		}

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Account %d signed in again as character %d; ending the earlier connection, playing character %d."),
			Resolved.AccountId, Resolved.CharacterId, Other->CharacterId);

		Other->EndSessionForNewerSignIn();
	}
}

bool ASpaceMMOPlayerController::EndedBySignIn(const int32 PlayingAccountId, const int32 SigningInAccountId)
{
	return PlayingAccountId != 0 && PlayingAccountId == SigningInAccountId;
}

void ASpaceMMOPlayerController::EndSessionForNewerSignIn()
{
	// While the pawn is still here: the engine's kick destroys the pawn before this controller, and Destroyed then
	// finds nothing to read a position from.
	RecordWhereabouts();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WhereaboutsTimer);
	}

	// Before the kick, so it is queued ahead of the connection closing. The client records it and leaves itself.
	ClientSessionEnded(ESpaceMMOSessionEnd::SignedInElsewhere);

	// Nothing more is recorded or done for the character from this connection: the newer one has it.
	CharacterId = 0;
	AccountId = 0;

	const UWorld* World = GetWorld();
	AGameModeBase* GameMode = World != nullptr ? World->GetAuthGameMode() : nullptr;

	if (GameMode != nullptr && GameMode->GameSession != nullptr
		&& GameMode->GameSession->KickPlayer(this, FText::FromString(TEXT("Signed in elsewhere"))))
	{
		return;
	}

	// A connection-less controller, which only a listen or standalone server has: nothing to kick, so just go.
	Destroy();
}

void ASpaceMMOPlayerController::ClientSessionEnded_Implementation(const ESpaceMMOSessionEnd Reason)
{
	if (USpaceMMOBackendClient* Client = Backend())
	{
		Client->EndSession(Reason);
	}

	// Leaves the server the way the engine's own "return to main menu" does, to its default map, where BeginPlay
	// finds the reason waiting and shows it.
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		GameInstance->ReturnToMainMenu();
	}
}

bool ASpaceMMOPlayerController::ShowSessionEndedIfOver()
{
	const USpaceMMOBackendClient* Client = Backend();
	const ESpaceMMOSessionEnd Reason = Client != nullptr ? Client->GetSessionEnd() : ESpaceMMOSessionEnd::None;

	if (Reason == ESpaceMMOSessionEnd::None)
	{
		return false;
	}

	SessionEndedScreen = CreateHudWidget<USpaceMMOSessionEndedScreen>(
		this, GetDefault<USpaceMMOHudSettings>()->SessionEndedScreen, TEXT("session-ended screen"));

	if (SessionEndedScreen != nullptr)
	{
		SessionEndedScreen->Show(Reason);
	}

	// The cursor for Quit, and no keys reaching whatever the fallback map put under the screen.
	FInputModeUIOnly Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	SetShowMouseCursor(true);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Session over (%s): showing why, and not signing in again."),
		*StaticEnum<ESpaceMMOSessionEnd>()->GetNameStringByValue(static_cast<int64>(Reason)));

	return true;
}

void ASpaceMMOPlayerController::AdoptIdentity(const FBackendResolvedCharacter& Resolved)
{
	CharacterId = Resolved.CharacterId;
	CharacterName = Resolved.CharacterName;
	AccountId = Resolved.AccountId;

	// Where they were left. Handed to the docking component below, which is the thing that can put
	// the ship back there -- see USpaceMMODockingComponent::ResumeDockedAt and task 114.
	ResumeAtStationId = Resolved.DockedStationId;

	// And where they were standing or flying, which is the finer-grained version of the same fact
	// (task 147). The flag rather than a zero test: the origin is a real place, and a character who
	// has never been anywhere is not at it.
	bHasResumePosition = Resolved.bHasLastPosition;
	ResumePositionKilometres = Resolved.LastPositionKilometres;
	bResumeFlying = Resolved.bLastSeenFlying;

	// Nothing to put back: a new character, who belongs at their race's start on their home world
	// (task 145) rather than at the Capital, where every connection's pawn first spawns. Polled,
	// because the planet arrives over HTTP and identity races it; server-side, as every placement is.
	//
	// With no home to go to -- a server too old to send one, or no authority here -- the spawn is where
	// they belong, as before 145, and the periodic write may start at once. Without that a character
	// with nowhere to go would never be recorded at all, because the guard below would stay shut.
	if (!bHasResumePosition)
	{
		if (HasAuthority() && Resolved.HomeBodyId != 0)
		{
			AwaitingHomeBodyId = Resolved.HomeBodyId;

			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(
					HomeStartTimer, this, &ASpaceMMOPlayerController::TryStartAtHome,
					HomeStartPollSeconds, true);
			}

			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Character %d has never been anywhere; waiting to stand them on home body %d."),
				Resolved.CharacterId, Resolved.HomeBodyId);
		}
		else
		{
			bPlacedForThisSession = true;
		}
	}

	// Server-side only. A dedicated server runs this for every connection; a listen or standalone
	// server runs it for its own. A client has no service credential and would be refused anyway.
	if (HasAuthority() && CharacterId != 0)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				WhereaboutsTimer,
				this,
				&ASpaceMMOPlayerController::RecordWhereabouts,
				WhereaboutsIntervalSeconds,
				true);
		}
	}

	// A ship left standing somewhere is still there, and nothing has put a pawn back since the world
	// restarted. Asked once identity exists, which is the first moment there is anybody to ask about.
	//
	// Not a summon: a hull sitting in a hangar stays in it. Signing in is how a player finds out
	// where they left things, not a free trip to the shipyard.
	EnsureActiveShipInWorld(/* bBecauseSummoned */ false);

	RefreshPossessedPawn();

	// Also here, not only in OnRep_CharacterId. A replication callback does not fire on the machine
	// that owns the property, so in standalone play -- where the controller is its own authority --
	// OnRep never runs and the panel would sit empty forever. On a dedicated server this is a no-op,
	// because the connection's controller is not local there.
	RefreshCharacterState();
}

void ASpaceMMOPlayerController::ReportBoarding()
{
	if (!HasAuthority() || CharacterId == 0)
	{
		return;
	}

	const ASpaceMMOShipPawn* Ship = Cast<ASpaceMMOShipPawn>(GetPawn());

	// Zero for on foot, and zero for the unowned prop the game mode still spawns. Deliberately the
	// same answer: sitting in a ship nobody owns is not sitting in your ship, and it must not open
	// the hold of a hull parked at a station on the other side of the system.
	const int64 Aboard = Ship != nullptr ? Ship->HullItemInstanceId : 0;

	if (Aboard == ReportedAboardHullId)
	{
		return;
	}

	ReportedAboardHullId = Aboard;

	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	if (Aboard > 0)
	{
		Client->BoardAsServer(CharacterId, Aboard);

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Character %d is aboard hull %lld; its hold travels with them."),
			CharacterId, Aboard);

		return;
	}

	Client->DisembarkAsServer(CharacterId);

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Character %d is no longer in a ship of their own."), CharacterId);
}

void ASpaceMMOPlayerController::ServerShipSummoned_Implementation()
{
	// Carries nothing. Which hull was summoned, and whether it really was, are the backend's to
	// say -- this is a nudge telling the server the answer has changed, not a claim about what it
	// changed to.
	EnsureActiveShipInWorld(/* bBecauseSummoned */ true);
}

void ASpaceMMOPlayerController::HandleShipSummoned(const FString& ShipName)
{
	ShowTransientMessage(
		FString::Printf(
			TEXT("%s summoned. It is waiting outside."),
			ShipName.IsEmpty() ? TEXT("Your ship") : *ShipName),
		ESpaceMMOMessageTone::Positive);

	// The world half. The client cannot spawn anything anybody else would see, so it asks the
	// server to look again at what this character owns.
	ServerShipSummoned();
}

void ASpaceMMOPlayerController::EnsureActiveShipInWorld(const bool bBecauseSummoned)
{
	if (!HasAuthority() || CharacterId == 0)
	{
		return;
	}

	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	TWeakObjectPtr<ASpaceMMOPlayerController> WeakThis(this);

	Client->FetchActiveShipAsServer(
		CharacterId,
		USpaceMMOBackendClient::FOnActiveShipResolved::CreateLambda(
			[WeakThis, bBecauseSummoned](const FBackendActiveShip& Ship)
			{
				if (ASpaceMMOPlayerController* Controller = WeakThis.Get())
				{
					Controller->PlaceSummonedShip(Ship, bBecauseSummoned);
				}
			}));
}

ESpaceMMOShipPlacement ASpaceMMOPlayerController::DecideShipPlacement(
	const FBackendActiveShip& Ship, const bool bBecauseSummoned)
{
	if (Ship.HullItemInstanceId <= 0)
	{
		return ESpaceMMOShipPlacement::Nothing;
	}

	// Being flown answers first and unconditionally. The pawn already exists -- task 147 restored
	// the player into it -- and placing a second one is what put two ships at the dock (task 152).
	if (Ship.bAboard)
	{
		return ESpaceMMOShipPlacement::AdoptFlyingPawn;
	}

	// <strong>Before the deployed test, and that ordering is the bug this function exists to stop
	// repeating.</strong> Summoning moves a hull into the hangar of the station the player is
	// standing at and records no position, because the position is written once a pawn actually
	// exists. A branch that asked "is it deployed" first therefore refused to deploy anything, and
	// the summon reported success while producing no ship.
	if (bBecauseSummoned)
	{
		// Still nothing to do without somewhere to put it. A hull in a hold rather than a hangar is
		// crated, and has no station to stand beside.
		return Ship.StationId != 0
			? ESpaceMMOShipPlacement::BesideStation
			: ESpaceMMOShipPlacement::Nothing;
	}

	// Signing in. Only what the world already had comes back, and a hull with no position was not
	// standing anywhere -- it is inside a hangar, and stays there until somebody asks for it.
	return Ship.bDeployed
		? ESpaceMMOShipPlacement::AtRecordedPosition
		: ESpaceMMOShipPlacement::Nothing;
}

void ASpaceMMOPlayerController::PlaceSummonedShip(
	const FBackendActiveShip& Ship, const bool bBecauseSummoned)
{
	UWorld* World = GetWorld();

	if (!HasAuthority() || World == nullptr)
	{
		return;
	}

	const ESpaceMMOShipPlacement Placement = DecideShipPlacement(Ship, bBecauseSummoned);

	// Already being flown, which is the answer that matters most on a sign-in: task 147 has
	// restored the player into a ship pawn and the hull is still recorded in the hangar it was
	// summoned to, so placing one here put a second copy at the station every time somebody quit
	// in flight and came back.
	//
	// It is also where the restored pawn learns which hull it is. The restore runs before anything
	// has asked the backend anything -- it has a position and a flag and nothing else -- so the
	// pawn is spawned without an id and this is the first moment one is known.
	if (Placement == ESpaceMMOShipPlacement::AdoptFlyingPawn)
	{
		if (ASpaceMMOShipPawn* Flying = Cast<ASpaceMMOShipPawn>(GetPawn()))
		{
			if (Flying->HullItemInstanceId == 0)
			{
				Flying->HullItemInstanceId = Ship.HullItemInstanceId;

				// The server already has them aboard this hull, so there is nothing to report --
				// only something to stop being reported. Without this the next possession would
				// send a board request for a state that is already true.
				ReportedAboardHullId = Ship.HullItemInstanceId;

				UE_LOG(LogSpaceMMOBackend, Log,
					TEXT("The ship character %d came back in is %s (hull %lld)."),
					CharacterId, *Ship.Name, Ship.HullItemInstanceId);
			}
		}

		return;
	}

	// <strong>Put away, so there is nothing to draw (task 155).</strong> This is the branch that
	// was missing, and its absence is why a ship you had just docked came back standing outside the
	// station: the hull sits in that station's hangar either way, and reading the station alone
	// cannot tell "summoned, waiting on the apron" from "docked, inside the building".
	//
	// It also covers a hull in a hold rather than a hangar, which is the state a crated ship is in
	// and has never had a pawn either.
	if (Placement == ESpaceMMOShipPlacement::Nothing)
	{
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("%s (hull %lld) is in a hangar; it stays there until it is summoned."),
			*Ship.Name, Ship.HullItemInstanceId);

		return;
	}

	// Already there. Signing in beside it must not make a second copy of one ship (task 152) --
	// but a summon means something different, and the two used to be treated the same.
	//
	// <strong>A summon brings the ship here. A pawn standing somewhere else is where it *was*
	// (task 162).</strong> Joe signed in and the resume stood his shuttle where it was last
	// recorded, 665 m from Terra Outpost. He walked to the station and pressed Summon; the server
	// moved the hull into Terra's hangar and cleared its position, and this branch then found the
	// old pawn 665 m away, said "already in the world", and did nothing -- leaving the record saying
	// "in the hangar" while the world showed a ship on a hillside, which is the disagreement task
	// 155 exists to remove. Four presses, four identical log lines, no ship.
	//
	// So a summon recalls the pawn: the old one is removed and a fresh one stood beside the station
	// by the same placement code every other summon uses. Removed rather than moved, because the
	// pawn is unpossessed -- a possessed one answered AdoptFlyingPawn above and never reaches here
	// -- and a fresh spawn reuses the ground resolution, lift and offset that already work instead
	// of adding a teleport with physics state to get wrong. Nothing writes the old pawn's position
	// afterwards: RecordWhereabouts reads only the possessed pawn.
	for (TActorIterator<ASpaceMMOShipPawn> It(World); It; ++It)
	{
		if (It->HullItemInstanceId != Ship.HullItemInstanceId)
		{
			continue;
		}

		if (Placement != ESpaceMMOShipPlacement::BesideStation)
		{
			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("%s (hull %lld) is already in the world; not spawning another."),
				*Ship.Name, Ship.HullItemInstanceId);

			return;
		}

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("%s (hull %lld) was standing at %s; recalling it to station %d."),
			*Ship.Name,
			Ship.HullItemInstanceId,
			*It->GetSystemPosition().ToString(),
			Ship.StationId);

		It->Destroy();

		break;
	}

	// <strong>Where it was standing, which is not necessarily beside a station.</strong> A ship
	// landed on a hillside, stepped out of and logged off beside used to come back at the hangar it
	// was summoned to, because a hull carried no position and the station was the only answer
	// available. It carries one now, and this is the half of task 147 the ship never had.
	FSystemCoordinate Parking(Ship.PositionKilometres);

	// A summon fetches it out of the hangar and stands it beside the station, wherever it may have
	// been standing before. Everything else puts it back exactly where it was.
	if (Placement == ESpaceMMOShipPlacement::BesideStation)
	{
		const ASpaceMMOStationActor* Station = nullptr;

		for (TActorIterator<ASpaceMMOStationActor> It(World); It; ++It)
		{
			if (It->GetStation().Id == Ship.StationId)
			{
				Station = *It;

				break;
			}
		}

		// The station has not been built in the world yet. Stations arrive from the backend a
		// moment after a connection does, so this is an ordinary race rather than a fault --
		// signing in asks again, and so does the next summon.
		if (Station == nullptr)
		{
			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Station %d is not in the world yet; %s stays in its hangar for now."),
				Ship.StationId, *Ship.Name);

			return;
		}

		// Moved onto the station itself, because docking needs the same patch of ground to stand a
		// pilot on and two copies of "beside a station, on the terrain" would be two chances to be
		// beside it differently (task 153).
		//
		// At a settlement, onto the landing pad of the dock nearest whoever summoned it (task 169):
		// Borlash's own position is the middle of a city nobody may fly over.
		FSystemCoordinate Summoner = Station->GetSystemPosition();

		if (const APawn* const Summoning = GetPawn())
		{
			if (const USpaceMMORenderOriginSubsystem* const Origin =
				World->GetSubsystem<USpaceMMORenderOriginSubsystem>())
			{
				Summoner = FSystemCoordinate::FromLocalCentimetres(
					Summoning->GetActorLocation(), Origin->GetRenderOrigin());
			}
		}

		if (!Station->ShipPlacementNear(
			Summoner,
			SummonedShipOffsetKilometres,
			SummonedShipLiftKilometres,
			Parking))
		{
			UE_LOG(LogSpaceMMOBackend, Warning,
				TEXT("No planet under station %d, so %s has no ground to sit on."),
				Ship.StationId, *Ship.Name);

			return;
		}
	}

	ASpaceMMOShipPawn* Waiting = World->SpawnActorDeferred<ASpaceMMOShipPawn>(
		ASpaceMMOShipPawn::StaticClass(),
		FTransform::Identity,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (Waiting == nullptr)
	{
		return;
	}

	// Before FinishSpawning, like every other placed spawn: BeginPlay resolves the surface, so a
	// position applied afterwards is a frame too late.
	Waiting->SetStartingSystemPosition(Parking.Kilometres);
	Waiting->HullItemInstanceId = Ship.HullItemInstanceId;
	Waiting->FinishSpawning(FTransform::Identity);

	// The record follows the world, exactly as stowing does going the other way: a pawn now exists
	// at this position, so the hull is written down as standing there. Without it a ship summoned
	// in this session would still be "in a hangar" to the next one, and vanish over a restart.
	RecordShipWhereabouts(Ship.HullItemInstanceId, Parking);

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("%s (hull %lld) is in the world at %s."),
		*Ship.Name,
		Ship.HullItemInstanceId,
		*Parking.ToString());
}

void ASpaceMMOPlayerController::RecordShipWhereabouts(
	const int64 HullItemInstanceId, const FSystemCoordinate& Where)
{
	if (!HasAuthority() || CharacterId == 0 || HullItemInstanceId <= 0)
	{
		return;
	}

	if (USpaceMMOBackendClient* Client = Backend())
	{
		Client->RecordShipWhereaboutsAsServer(
			CharacterId, HullItemInstanceId, Where.Kilometres);
	}
}

void ASpaceMMOPlayerController::RestoreWhereabouts()
{
	// Server-side, like docking's resume and for the same reason: the client's copy has no
	// authority over where anything is, and moving a pawn there would be corrected by replication
	// a frame later.
	if (!HasAuthority() || bPlacedForThisSession || !bHasResumePosition)
	{
		return;
	}

	APawn* Possessed = GetPawn();
	UWorld* World = GetWorld();

	// Identity arrived first. Possession calls back into here, and that pass does the work.
	if (Possessed == nullptr || World == nullptr)
	{
		return;
	}

	// Set before anything can fail, not after. Every branch below is a decision about where this
	// player belongs, and retrying one that went wrong would mean moving somebody who has since
	// walked away from wherever they were put.
	bPlacedForThisSession = true;

	const FSystemCoordinate Where(ResumePositionKilometres);

	if (!bResumeFlying)
	{
		if (ASpaceMMOCharacterPawn* OnFoot = Cast<ASpaceMMOCharacterPawn>(Possessed))
		{
			OnFoot->ResumeAt(Where);
		}

		return;
	}

	// Flying. A ship pawn at the recorded position, possessed, and the character pawn destroyed --
	// which is exactly the swap boarding performs, run in reverse of stepping out.
	//
	// The hull is a plain ship pawn rather than one built from this character's
	// ActiveShipItemInstanceId, because nothing yet builds a pawn from an owned hull: that is the
	// unfinished half of task 115. When it lands, this is the call site that changes, and a
	// character whose hull has since been sold or destroyed should wake on foot rather than in a
	// ship that does not exist.
	ASpaceMMOShipPawn* Ship = World->SpawnActorDeferred<ASpaceMMOShipPawn>(
		ASpaceMMOShipPawn::StaticClass(),
		FTransform::Identity,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (Ship == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Character %d was flying at %s and no ship could be spawned; left on foot."),
			CharacterId, *Where.ToString());

		return;
	}

	// Before FinishSpawning, like every other placed spawn here: BeginPlay resolves the surface,
	// so a position applied afterwards is a frame too late and the first frame is spent elsewhere.
	Ship->SetStartingSystemPosition(Where.Kilometres);
	Ship->FinishSpawning(FTransform::Identity);

	Possess(Ship);

	// After possession has moved on, never before -- destroying first leaves the controller
	// briefly possessing nothing, and anything running in that window has no pawn to ask.
	if (Possessed != nullptr)
	{
		Possessed->Destroy();
	}

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Character %d quit while flying and resumes flying, at %s."),
		CharacterId, *Where.ToString());
}

void ASpaceMMOPlayerController::TryStartAtHome()
{
	if (AwaitingHomeBodyId == 0 || !HasAuthority())
	{
		FinishHomeStart();

		return;
	}

	UWorld* World = GetWorld();
	USpaceMMOBackendClient* Client = Backend();
	const USpaceMMODepositSubsystem* Deposits =
		World != nullptr ? World->GetSubsystem<USpaceMMODepositSubsystem>() : nullptr;

	// The pawn may not exist yet -- identity can arrive first -- and the planets must have their real
	// shape, or the character is stood on ground that then moves (129). Both are waits, not failures.
	ASpaceMMOCharacterPawn* OnFoot = Cast<ASpaceMMOCharacterPawn>(GetPawn());

	if (GetPawn() == nullptr || Client == nullptr || Deposits == nullptr || !Deposits->IsGroundReady())
	{
		return;
	}

	const int32 HomeId = AwaitingHomeBodyId;

	// Everything below decides, so the wait ends whatever it decides.
	FinishHomeStart();

	if (OnFoot == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Character %d is new but not on foot (%s); left where they are."),
			CharacterId, *GetNameSafe(GetPawn()));

		return;
	}

	const FBackendBody* Home = Client->GetBodies().FindByPredicate(
		[HomeId](const FBackendBody& Body) { return Body.Id == HomeId; });

	if (Home == nullptr || !Home->bHasStart)
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Character %d's home body %d %s; left at the spawn. Give it a startDirection in "
				"origin.json and re-seed."),
			CharacterId, HomeId, Home == nullptr ? TEXT("is not a body the server sent") : TEXT("has no start"));

		return;
	}

	const ASpaceMMOPlanetActor* const* Planet = Deposits->PlanetsByBody(*Client).Find(HomeId);

	if (Planet == nullptr || *Planet == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Character %d's home '%s' has no planet in the world; left at the spawn."),
			CharacterId, *Home->Key);

		return;
	}

	// Facing the home world's outpost (Joe, 10 October): its ground position, by the height function,
	// from the station's own direction. Read from the data rather than a placed actor, so it does not
	// wait on stations as well. A home with no station leaves the facing alone.
	const FBackendStation* Outpost = Client->GetStations().FindByPredicate(
		[HomeId](const FBackendStation& Station)
		{
			return Station.bPlaced && Station.bOnBody && Station.BodyId == HomeId;
		});

	FVector OutpostKilometres = FVector::ZeroVector;

	if (Outpost != nullptr)
	{
		OutpostKilometres = FPlanetTerrain::SurfacePosition(
			(*Planet)->GetPlanetConfig(), (*Planet)->GetTerrainConfig(),
			Outpost->Direction.GetSafeNormal()).Kilometres;
	}

	OnFoot->StartAt(**Planet, Home->StartDirection, Outpost != nullptr ? &OutpostKilometres : nullptr);
}

void ASpaceMMOPlayerController::FinishHomeStart()
{
	AwaitingHomeBodyId = 0;
	bPlacedForThisSession = true;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HomeStartTimer);
	}
}

void ASpaceMMOPlayerController::RecordWhereabouts()
{
	// Nothing to say until this connection has been put where it belongs. Recording before then
	// would write the spawn position over the very one waiting to be restored, and a player whose
	// machine died during sign-in would come back to the starting point permanently.
	if (!HasAuthority() || CharacterId == 0 || !bPlacedForThisSession)
	{
		return;
	}

	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	// Read off the pawn rather than passed in. What is being recorded is where the simulation has
	// put somebody, and asking anything else for a position is asking somebody's opinion of it.
	//
	// The pawn's class is also the answer to what they were doing, which is why the flag needs no
	// separate bookkeeping and cannot drift: a player in a ship pawn is flying, by construction.
	const APawn* Possessed = GetPawn();

	// Said out loud, because this is the branch that would make the whole feature quietly stop
	// working: no pawn means no position, and a write that does not happen looks exactly like a
	// player who has not moved since the last one that did.
	if (Possessed == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Character %d has no pawn to read a position from; leaving the last recorded one."),
			CharacterId);

		return;
	}

	if (const ASpaceMMOShipPawn* Ship = Cast<ASpaceMMOShipPawn>(Possessed))
	{
		Client->RecordWhereaboutsAsServer(
			CharacterId, Ship->GetSystemPosition().Kilometres, true);

		// And the hull's own position, which is the same fact about a different thing (task 155).
		// A character comes back where the world last saw them; without this the ship they were
		// sitting in comes back where it was last *placed*, which is the hangar it was summoned to
		// however far they have since flown it.
		RecordShipWhereabouts(Ship->HullItemInstanceId, Ship->GetSystemPosition());

		return;
	}

	if (const ASpaceMMOCharacterPawn* OnFoot = Cast<ASpaceMMOCharacterPawn>(Possessed))
	{
		Client->RecordWhereaboutsAsServer(
			CharacterId, OnFoot->GetSystemPosition().Kilometres, false);
	}
}

void ASpaceMMOPlayerController::Destroyed()
{
	// Before Super, and that is the whole point of overriding this rather than EndPlay.
	// APlayerController::Destroyed unpossesses or destroys the pawn and only then calls up to
	// AActor::Destroyed, which is what routes EndPlay -- so the position has to be taken here,
	// while there is still a pawn to take it from.
	RecordWhereabouts();

	Super::Destroyed();
}

void ASpaceMMOPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Server shutdown, which destroys nothing: EndPlay is routed across every actor and the pawns
	// are still standing where they were. A disconnect has already been handled in Destroyed, and
	// recording the same position twice costs one request and changes nothing.
	RecordWhereabouts();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WhereaboutsTimer);
	}

	Super::EndPlay(EndPlayReason);
}

void ASpaceMMOPlayerController::RefreshPossessedPawn()
{
	// First, because restoring somebody who was flying replaces the pawn everything below is about
	// to be pushed onto. Possessing the ship calls straight back into here, so the work is not
	// skipped -- it is done once, on the pawn the player is actually going to be in.
	RestoreWhereabouts();

	// What they are sitting in, which decides whether a hold opens (ADR-0012 point 4). Here rather
	// than in the boarding code because every route into and out of a ship comes through
	// possession, including being restored into one on sign-in.
	ReportBoarding();

	// Identity can arrive before or after a pawn — the backend round trip races possession — so
	// both orders have to work. This handles "identity last"; the component asks the controller
	// when it is spawned, which handles "identity first".
	if (APawn* Possessed = GetPawn())
	{
		if (USpaceMMOGatheringComponent* Gathering =
			Possessed->FindComponentByClass<USpaceMMOGatheringComponent>())
		{
			Gathering->CharacterId = CharacterId;

			// Logged because this is the last link in the chain and the only one that was
			// previously invisible: identity could resolve correctly and still fail to reach the
			// thing that spends it, and the symptom would be ore credited to nobody. With two
			// players on a server it also shows, at a glance, that each pawn got its own.
			if (CharacterId != 0)
			{
				UE_LOG(LogSpaceMMOBackend, Log, TEXT("%s will gather as character %d (%s)."),
					*GetNameSafe(Possessed), CharacterId, *CharacterName);
			}
		}

		// Fighting (task 194): who fires, and what to call them in "killed by".
		if (USpaceMMOCombatComponent* Combat = Possessed->FindComponentByClass<USpaceMMOCombatComponent>())
		{
			Combat->SetCharacter(CharacterId, CharacterName);
		}

		// The same for docking, which was left out of this and did not work for it.
		//
		// The component is created when the pawn spawns, and reads identity from the controller
		// then — which is usually before the backend has said who this connection is, so it holds
		// zero. ServerToggleDock refuses a character of zero and returns, logging but showing the
		// player nothing at all: a key that appears dead rather than one that says why.
		if (USpaceMMODockingComponent* Docking =
			Possessed->FindComponentByClass<USpaceMMODockingComponent>())
		{
			Docking->CharacterId = CharacterId;

			// Where the backend says this character was left, which is not where the pawn spawned.
			// The component puts the ship there once the station exists in the world.
			if (ResumeAtStationId != 0)
			{
				Docking->ResumeDockedAt(ResumeAtStationId);
			}

			// And bind here too. On a client the component arrives by replication, and its own
			// BeginPlay can run before the pawn has an input component to bind to.
			Docking->BindInput(Possessed->InputComponent);

			if (CharacterId != 0)
			{
				UE_LOG(LogSpaceMMOBackend, Log, TEXT("%s will dock as character %d."),
					*GetNameSafe(Possessed), CharacterId);
			}
		}
	}
}
