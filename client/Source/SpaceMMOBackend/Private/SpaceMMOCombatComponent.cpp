#include "SpaceMMOCombatComponent.h"

#include "Components/InputComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatRules.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMODisruptorAbility.h"
#include "SpaceMMOFightSubsystem.h"
#include "SpaceMMOHeldWeapon.h"
#include "SpaceMMOLootSubsystem.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPinpointAbility.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMOPlayerController.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMORifle.h"
#include "SpaceMMOShockActor.h"
#include "SpaceMMOShot.h"
#include "SpaceMMOStationActor.h"
#include "SpaceMMOVentAbility.h"
#include "SpaceMMOVentActor.h"

namespace
{
	/** How many of your recent hits to keep for numbers and bars: a burst, not a history. */
	constexpr int32 RecentHitLimit = 12;

	/** How far behind the server's clock a fire request may be and still count, as a fraction of the cooldown. */
	constexpr double CooldownTolerance = 0.8;

	/** Steps along a shot when asking whether the ground is in the way. */
	constexpr double TerrainStepMetres = 2.0;

	/**
	 * Which path decides a hit (ADR-0018, task 205). Read on the server only, where hits are traced. Kept until task 207
	 * retires the API's hit, so the two can be fought side by side.
	 */
	TAutoConsoleVariable<bool> CVarServerDecides(
		TEXT("SpaceMMO.Combat.ServerDecides"),
		true,
		TEXT("1: the game server decides each hit and reports the fight to the API every 2 s (ADR-0018). ")
		TEXT("0: every hit is a request to the API, which decides it, as before task 205."));

	/**
	 * Fires from the console: SpaceMMO.Fire. The same path the key takes, so a binding that silently does
	 * nothing (it has happened to gathering and docking) can be told apart from a shot that was refused.
	 */
	FAutoConsoleCommandWithWorld GFireCommand(
		TEXT("SpaceMMO.Fire"),
		TEXT("Fires Weapon 1 at whatever the crosshair is on, as if the fire key were pressed."),
		FConsoleCommandWithWorldDelegate::CreateLambda(
			[](UWorld* World)
			{
				const APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
				const APawn* Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;

				if (USpaceMMOCombatComponent* Combat =
					Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
				{
					Combat->RequestFire();

					return;
				}

				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("SpaceMMO.Fire: the possessed pawn cannot fire. On foot?"));
			}));

	/**
	 * Holds the fire key from the console: SpaceMMO.HoldFire <seconds> (task 232). The press and the release the key
	 * makes, the given time apart, so a playtest can charge the heavy attack to a known point.
	 */
	FAutoConsoleCommandWithWorldAndArgs GHoldFireCommand(
		TEXT("SpaceMMO.HoldFire"),
		TEXT("Presses the fire key and lets it go the given seconds later: a tap under 0.2 s, a charged heavy attack above."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World)
			{
				const APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
				const APawn* Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;
				const double Seconds = Args.Num() > 0 ? FCString::Atod(*Args[0]) : 0.0;

				if (USpaceMMOCombatComponent* Combat =
					Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
				{
					UE_LOG(LogSpaceMMOBackend, Log, TEXT("SpaceMMO.HoldFire: holding the fire key %.2f s."), Seconds);
					Combat->HoldFireFor(Seconds);

					return;
				}

				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("SpaceMMO.HoldFire: the possessed pawn cannot fire. On foot?"));
			}));

	/** Z from the console: SpaceMMO.DrawWeapon, the same path the key takes (task 230). */
	FAutoConsoleCommandWithWorld GDrawWeaponCommand(
		TEXT("SpaceMMO.DrawWeapon"),
		TEXT("Stows Weapon 1 if it is up, draws it if not, as if Z were pressed."),
		FConsoleCommandWithWorldDelegate::CreateLambda(
			[](UWorld* World)
			{
				const APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
				const APawn* Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;

				if (USpaceMMOCombatComponent* Combat =
					Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
				{
					Combat->RequestToggleDrawn();

					return;
				}

				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("SpaceMMO.DrawWeapon: the possessed pawn carries no weapon. On foot?"));
			}));

	/**
	 * Respawns from the console: SpaceMMO.Respawn. What the death panel's button calls, for a playtest whose synthetic
	 * click does not reach a UMG button (task 205's fight playtest found that) -- so the server's side can be driven.
	 */
	FAutoConsoleCommandWithWorld GRespawnCommand(
		TEXT("SpaceMMO.Respawn"),
		TEXT("Asks to respawn, as the death panel's button does."),
		FConsoleCommandWithWorldDelegate::CreateLambda(
			[](UWorld* World)
			{
				const APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
				const APawn* Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;

				if (USpaceMMOCombatComponent* Combat =
					Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
				{
					UE_LOG(LogSpaceMMOBackend, Log, TEXT("SpaceMMO.Respawn: asking, %s."), Combat->IsDead() ? TEXT("dead") : TEXT("alive"));
					Combat->RequestRespawn();

					return;
				}

				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("SpaceMMO.Respawn: the possessed pawn has no combat component."));
			}));

	FString RefusalMessage(const FString& Refusal)
	{
		// The API's reasons, in the words a player can act on. Unknown ones are shown as they came, rather than as
		// nothing: a refused shot that says nothing reads as a broken key.
		if (Refusal == TEXT("not_allowed"))
		{
			return TEXT("You can't attack them here");
		}

		if (Refusal == TEXT("no_weapon"))
		{
			return TEXT("Nothing in Weapon 1 fires");
		}

		if (Refusal == TEXT("target_dead") || Refusal == TEXT("attacker_dead"))
		{
			return FString();
		}

		// Already said, at the crosshair, in the arc and the word under it (task 232).
		if (Refusal == TEXT("overheated"))
		{
			return FString();
		}

		// Said under the crosshair as it happened (task 231).
		if (Refusal == TEXT("interrupted"))
		{
			return FString();
		}

		return Refusal.IsEmpty() ? FString(TEXT("That shot was refused")) : Refusal;
	}
}

const TCHAR* LexToString(const ESpaceMMOInterrupted What)
{
	switch (What)
	{
	case ESpaceMMOInterrupted::Charge:
		return TEXT("a charge");
	case ESpaceMMOInterrupted::Vent:
		return TEXT("a Vent");
	case ESpaceMMOInterrupted::Blow:
		return TEXT("a blow");
	default:
		return TEXT("nothing");
	}
}

USpaceMMOCombatComponent::USpaceMMOCombatComponent()
{
	// Ticks for the key binding, as gathering's does: possession replaces the pawn's input component.
	PrimaryComponentTick.bCanEverTick = true;

	// Replicated, or its RPCs have no route and its health never arrives.
	SetIsReplicatedByDefault(true);
}

void USpaceMMOCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Everybody's health, to everybody: bars over heads.
	DOREPLIFETIME(USpaceMMOCombatComponent, StoredHealth);
	DOREPLIFETIME(USpaceMMOCombatComponent, MaxHealth);
	DOREPLIFETIME(USpaceMMOCombatComponent, LastCombatServerSeconds);
	DOREPLIFETIME(USpaceMMOCombatComponent, bDead);
	DOREPLIFETIME(USpaceMMOCombatComponent, DeathFall);
	DOREPLIFETIME(USpaceMMOCombatComponent, DeathVariant);
	DOREPLIFETIME(USpaceMMOCombatComponent, DisplayName);
	DOREPLIFETIME(USpaceMMOCombatComponent, Faction);

	// What they hold is theirs to know.
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, WeaponName, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, WeaponCooldownMs, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, WeaponRangeMetres, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, HeatRates, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, HeatState, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, HeavyRates, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, EquippedAbilities, COND_OwnerOnly);
	// A charge is for everyone else to see coming; its owner draws its own the moment it presses (task 232).
	DOREPLIFETIME_CONDITION(USpaceMMOCombatComponent, ChargeTell, COND_SkipOwner);
	DOREPLIFETIME(USpaceMMOCombatComponent, HeldWeaponKey);
	DOREPLIFETIME(USpaceMMOCombatComponent, LastShotServerSeconds);
	DOREPLIFETIME(USpaceMMOCombatComponent, ShotAimPitchDegrees);
	DOREPLIFETIME(USpaceMMOCombatComponent, bDrawnByChoice);
	DOREPLIFETIME(USpaceMMOCombatComponent, DrawChoiceServerSeconds);
	DOREPLIFETIME(USpaceMMOCombatComponent, DrawChoiceSerial);
}

int32 USpaceMMOCombatComponent::HealthAt(
	const int32 Stored, const int32 Max, const double LastCombatSeconds, const double NowSeconds)
{
	if (Max <= 0 || Stored <= 0)
	{
		return 0;
	}

	const int32 Was = FMath::Min(Stored, Max);

	if (LastCombatSeconds < 0.0)
	{
		return Was;
	}

	const double Regenerating = NowSeconds - LastCombatSeconds - RegenDelaySeconds;

	if (Regenerating <= 0.0)
	{
		return Was;
	}

	// Whole milliseconds, as the API counts them, so the two agree to the point.
	const int64 Milliseconds = static_cast<int64>(Regenerating * 1000.0);
	const int64 Gained = static_cast<int64>(Max) * RegenPercentPerSecond * Milliseconds / 100000;

	return static_cast<int32>(FMath::Min<int64>(Max, Was + Gained));
}

int32 USpaceMMOCombatComponent::GetHealth() const
{
	return bDead ? 0 : HealthAt(StoredHealth, MaxHealth, LastCombatServerSeconds, ServerNowSeconds());
}

double USpaceMMOCombatComponent::ServerNowSeconds() const
{
	const UWorld* World = GetWorld();

	if (World == nullptr)
	{
		return 0.0;
	}

	const AGameStateBase* GameState = World->GetGameState();

	return GameState != nullptr ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

ASpaceMMOPlayerController* USpaceMMOCombatComponent::OwningController() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());

	return Pawn != nullptr ? Cast<ASpaceMMOPlayerController>(Pawn->GetController()) : nullptr;
}

USpaceMMOBackendClient* USpaceMMOCombatComponent::Backend() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	return GameInstance != nullptr ? GameInstance->GetSubsystem<USpaceMMOBackendClient>() : nullptr;
}

void USpaceMMOCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		BindInput(Pawn->InputComponent);
		Pawn->ReceiveRestartedDelegate.AddDynamic(this, &USpaceMMOCombatComponent::HandlePawnRestarted);
	}

	// The weapon as this machine draws it (task 224). Not on a dedicated server, which draws nothing and whose shots
	// start where they always have.
	const UWorld* const World = GetWorld();

	if (World != nullptr && World->GetNetMode() != NM_DedicatedServer && HeldWeapon == nullptr && GetOwner() != nullptr)
	{
		HeldWeapon = NewObject<USpaceMMOHeldWeapon>(GetOwner(), TEXT("HeldWeapon"));

		// On the body from the start, as the rifle's own hanging moves it to a bone later: left unattached, an unarmed
		// character's empty weapon stayed where it was made, and anything measuring the whole character -- the bar
		// over their head, the playtest's aim -- took in a point 54 m away (task 232).
		HeldWeapon->SetupAttachment(GetOwner()->GetRootComponent());
		HeldWeapon->RegisterComponent();
	}
}

double USpaceMMOCombatComponent::SecondsSinceShot() const
{
	return LastShotServerSeconds < 0.0 ? -1.0 : FMath::Max(0.0, ServerNowSeconds() - LastShotServerSeconds);
}

double USpaceMMOCombatComponent::SecondsSinceDrawChoice() const
{
	return DrawChoiceServerSeconds < 0.0 ? -1.0 : FMath::Max(0.0, ServerNowSeconds() - DrawChoiceServerSeconds);
}

FVector USpaceMMOCombatComponent::BoltStartKilometres(const FVector& ServerStartKilometres) const
{
	const UWorld* const World = GetWorld();
	const USpaceMMORenderOriginSubsystem* const Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	FVector Muzzle;

	// Only once the rifle is all the way up: on the first shot it is still coming off the back, and a bolt from
	// wherever the muzzle is mid-swing looks like a misfire. That shot starts where the server's does.
	if (HeldWeapon == nullptr || Origin == nullptr || !HeldWeapon->IsAiming() || !HeldWeapon->MuzzleLocation(Muzzle))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: %s's bolt drawn from the body: the rifle is not up yet."), *GetNameSafe(GetOwner()));

		return ServerStartKilometres;
	}

	const FVector FromMuzzle = FSystemCoordinate::FromLocalCentimetres(Muzzle, Origin->GetRenderOrigin()).Kilometres;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: %s's bolt drawn from the rifle's muzzle, %.0f cm from where the server's starts."),
		*GetNameSafe(GetOwner()), (FromMuzzle - ServerStartKilometres).Size() * 100000.0);

	return FromMuzzle;
}

void USpaceMMOCombatComponent::HandlePawnRestarted(APawn* Pawn)
{
	if (Pawn != nullptr)
	{
		BindInput(Pawn->InputComponent);
	}

	// On the server this is every possession (AController::OnPossess): stepping out of a ship, which is after any
	// station visit -- where the quest that ends protection is handed in. Read again, so the fight is judged on the
	// API's word rather than the one from signing in (task 205). Health is not re-read; it is held here.
	if (Pawn != nullptr && Pawn->HasAuthority() && bHealthHeld)
	{
		FetchStatus();
	}
}

void USpaceMMOCombatComponent::TickComponent(
	const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Compared against the component actually bound, as gathering's is (task 156): possession replaces it.
	const APawn* Pawn = Cast<APawn>(GetOwner());

	if (Pawn != nullptr)
	{
		BindInput(Pawn->InputComponent);
	}

#if !UE_BUILD_SHIPPING
	if (bLookSample && !RecentHits.IsEmpty())
	{
		const double Now = GetWorld()->GetRealTimeSeconds();

		RecentHits.Last().ArrivedSeconds = Now - 0.3;
		LastHitSeconds = Now - 0.05;

		// Kept on the head: the sample pawn may be falling, and a number left where it was put is soon off screen.
		if (const ASpaceMMOCharacterPawn* Sampled = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
		{
			RecentHits.Last().PointKilometres =
				Sampled->GetSystemPosition().Kilometres + Sampled->GetSurfaceNormal().GetSafeNormal() * 0.0017;
		}

		LastCombatServerSeconds = ServerNowSeconds();

		// And the stamina bar part-spent, as the mock showed it.
		if (ASpaceMMOCharacterPawn* Sampled = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
		{
			Sampled->HoldStaminaForLook(72.0);
		}
	}
#endif

	// Equipping happens between this client and the API, so the server never hears of it. Whatever changed Weapon 1
	// -- a double-click, a drag -- this client sees it in its own inventory, and says so once. Any locally controlled
	// pawn, the authority's included: a standalone game (scripts/play.bat) or a listen host is its own server, and
	// asking it is a direct call. Watching only pawns without authority left a rifle equipped in a standalone game
	// undrawn until the next possession re-read the loadout (Joe, 14 December).
	if (Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		if (const USpaceMMOBackendClient* Client = Backend())
		{
			int64 InWeaponOne = 0;

			for (const FBackendItemInstance& Instance : Client->GetItemInstances())
			{
				if (Instance.Kind == EBackendInventoryKind::Equipped && Instance.bEquipped
					&& Instance.EquippedSlot == EBackendEquipmentSlot::Weapon1)
				{
					InWeaponOne = Instance.Id;
				}
			}

			if (InWeaponOne != SeenWeaponInstanceId)
			{
				SeenWeaponInstanceId = InWeaponOne;
				RequestLoadoutRefresh();
			}
		}
	}

	// A press becoming a charge (task 232): said once, and a sprint ends, as a shot ends one. Dropped if the player
	// dies, or opens a screen, while holding: the click is not the world's any more.
	if (FirePressedSeconds >= 0.0)
	{
		const ASpaceMMOPlayerController* const Controller = OwningController();

		if (bDead || Controller == nullptr || Controller->IsAnyScreenOpen() || !HeavyRates.Has())
		{
			CancelCharge(bDead ? TEXT("dead") : TEXT("a screen opened or the weapon changed"));
		}
		else if (DodgesStarted() != DodgesAtPress)
		{
			// A dodge ends a charge, as in every action game that splits a button this way: the roll is the commitment.
			// The server sees the same dodge and ends its own record of the charge without being told.
			CancelCharge(TEXT("dodged"));
		}
		else if (!bChargeShown && GetWorld()->GetRealTimeSeconds() - FirePressedSeconds >= FSpaceMMOCharge::TapSeconds)
		{
			bChargeShown = true;

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: charging the heavy attack."));

			if (ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
			{
				Walker->EndSprintForShot();
			}
		}
	}

	if (Pawn != nullptr && Pawn->HasAuthority())
	{
		ReportStamina(false);
		WatchChargeOnServer();
		WatchVentOnServer();
		PassSpeedOn();
	}

	ShowSlowed();
}

void USpaceMMOCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() != nullptr && GetOwner()->HasAuthority())
	{
		ReportStamina(true);

		// Their fight goes now, so the API's health is their last when they sign in again (ADR-0018 point 3).
		if (USpaceMMOFightSubsystem* Fight =
			GetWorld() != nullptr && CharacterId != 0 ? GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr)
		{
			Fight->CharacterLeaving(CharacterId);
		}
	}

	Super::EndPlay(EndPlayReason);
}

int32 USpaceMMOCombatComponent::WholeStaminaToReport(const double SpentTotal, const double Reported)
{
	const double Unreported = SpentTotal - Reported;

	if (!FMath::IsFinite(Unreported) || Unreported < 1.0)
	{
		return 0;
	}

	return static_cast<int32>(FMath::Min(FMath::FloorToDouble(Unreported), static_cast<double>(MostStaminaInOneReport)));
}

void USpaceMMOCombatComponent::ReportStamina(const bool bNow)
{
	const ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	const UWorld* World = GetWorld();

	// At the end, a report still out does not hold back the last one: nothing is taken back after that anyway.
	if (Pawn == nullptr || World == nullptr || CharacterId == 0 || (bStaminaReportInFlight && !bNow))
	{
		return;
	}

	const double Now = World->GetTimeSeconds();

	if (!bNow && LastStaminaReportSeconds >= 0.0 && Now - LastStaminaReportSeconds < StaminaReportSeconds)
	{
		return;
	}

	LastStaminaReportSeconds = Now;

	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	// Leaving with a report out: the rest goes under an id of its own, and no answer is waited for.
	if (bNow && bStaminaReportInFlight)
	{
		const int32 Rest = WholeStaminaToReport(Pawn->GetStaminaSpent(), StaminaReported);

		if (Rest > 0)
		{
			StaminaReported += Rest;
			Client->ReportStaminaSpentAsServer(CharacterId, Rest, nullptr, nullptr, FGuid::NewGuid());
		}

		return;
	}

	// A report that failed goes again as it was, amount and id (task 203): the API may have applied it and lost only
	// the answer, and the id is what stops it paying twice. Only a new report takes a new id and a new amount.
	if (!StaminaReportId.IsValid())
	{
		const int32 Whole = WholeStaminaToReport(Pawn->GetStaminaSpent(), StaminaReported);

		if (Whole <= 0)
		{
			return;
		}

		// Counted as reported once given an id, so the next report cannot claim it too.
		StaminaReported += Whole;
		StaminaReportWhole = Whole;
		StaminaReportId = FGuid::NewGuid();
	}

	bStaminaReportInFlight = true;

	TWeakObjectPtr<USpaceMMOCombatComponent> WeakThis(this);
	const int32 Character = CharacterId;
	const int32 Whole = StaminaReportWhole;
	const FGuid Id = StaminaReportId;

	const bool bSent = Client->ReportStaminaSpentAsServer(
		Character,
		Whole,
		[WeakThis, Character, Whole, Id](const FBackendStaminaSpent& Spent)
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Stamina: character %d spent %d, earning %lld XP: level %d, a pool of %d."),
				Character, Whole, Spent.XpAwarded, Spent.Level, Spent.MaxStamina);

			if (USpaceMMOCombatComponent* Self = WeakThis.Get())
			{
				Self->bStaminaReportInFlight = false;

				if (Self->StaminaReportId == Id)
				{
					Self->StaminaReportId.Invalidate();
					Self->StaminaReportWhole = 0;
				}

				if (ASpaceMMOCharacterPawn* Owner = Cast<ASpaceMMOCharacterPawn>(Self->GetOwner()))
				{
					Owner->SetStaminaMax(Spent.MaxStamina);
				}
			}
		},
		[WeakThis, Character, Whole, Id](const FBackendFailure& Failure)
		{
			UE_LOG(LogSpaceMMOBackend, Warning,
				TEXT("Stamina: reporting %d spent by character %d failed (%d %s); report %s goes again as it is."),
				Whole, Character, Failure.HttpStatus, *Failure.Message, *Id.ToString());

			if (USpaceMMOCombatComponent* Self = WeakThis.Get())
			{
				Self->bStaminaReportInFlight = false;
			}
		},
		Id);

	if (!bSent)
	{
		bStaminaReportInFlight = false;
	}
}

void USpaceMMOCombatComponent::BindInput(UInputComponent* InputComponent)
{
	if (InputComponent == nullptr || BoundInput.Get() == InputComponent)
	{
		return;
	}

	InputComponent->BindAction(TEXT("Fire"), IE_Pressed, this, &USpaceMMOCombatComponent::PressFire);
	InputComponent->BindAction(TEXT("Fire"), IE_Released, this, &USpaceMMOCombatComponent::ReleaseFire);
	InputComponent->BindAction(TEXT("DrawWeapon"), IE_Pressed, this, &USpaceMMOCombatComponent::RequestToggleDrawn);
	InputComponent->BindAction(TEXT("Ability1"), IE_Pressed, this, &USpaceMMOCombatComponent::PressAbility1);
	InputComponent->BindAction(TEXT("Ability2"), IE_Pressed, this, &USpaceMMOCombatComponent::PressAbility2);
	InputComponent->BindAction(TEXT("Ability3"), IE_Pressed, this, &USpaceMMOCombatComponent::PressAbility3);

	BoundInput = InputComponent;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Fire, draw and ability keys bound on %s (input %s)."),
		*GetNameSafe(GetOwner()), *GetNameSafe(InputComponent));
}

// ------------------------------------------------------------------------------------------------
// Identity and status (server)

bool USpaceMMOCombatComponent::ServerDecidesHits()
{
	return CVarServerDecides.GetValueOnGameThread();
}

void USpaceMMOCombatComponent::SetCharacter(const int32 InCharacterId, const FString& InDisplayName)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || InCharacterId == 0)
	{
		return;
	}

	const bool bChanged = CharacterId != InCharacterId;

	CharacterId = InCharacterId;
	DisplayName = InDisplayName;

	if (bChanged)
	{
		if (USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner()))
		{
			Abilities->SetCharacter(CharacterId);
		}

		bHealthHeld = false;
		FetchStatus();
	}
}

void USpaceMMOCombatComponent::RefreshFromBackend()
{
	if (GetOwner() != nullptr && GetOwner()->HasAuthority())
	{
		FetchStatus();
	}
}

void USpaceMMOCombatComponent::SetMaxHealthFromReport(const int32 InMaxHealth)
{
	if (InMaxHealth > 0 && InMaxHealth != MaxHealth)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d's maximum health is now %d."), CharacterId, InMaxHealth);

		MaxHealth = InMaxHealth;
	}
}

FSpaceMMOFighter USpaceMMOCombatComponent::AsFighter() const
{
	FSpaceMMOFighter Fighter;
	Fighter.CharacterId = CharacterId;
	Fighter.Faction = Faction;
	Fighter.bProtected = bProtected;
	Fighter.Health = bDead ? 0 : GetHealth();
	Fighter.bHasWeapon = !WeaponName.IsEmpty();
	Fighter.WeaponDamage = WeaponDamage;

	if (const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(GetOwner()))
	{
		Fighter.TakenPercent = Effects->DamageTakenPercent();
	}

	return Fighter;
}

void USpaceMMOCombatComponent::FetchStatus()
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr || CharacterId == 0)
	{
		return;
	}

	TWeakObjectPtr<USpaceMMOCombatComponent> WeakThis(this);

	Client->FetchCombatStatusAsServer(CharacterId, [WeakThis](const FBackendCombatStatus& Status)
	{
		USpaceMMOCombatComponent* Self = WeakThis.Get();

		// Nor an answer about somebody this player has since stopped being.
		if (Self == nullptr || (Status.CharacterId != 0 && Status.CharacterId != Self->CharacterId))
		{
			return;
		}

		const double Now = Self->ServerNowSeconds();

		// Health once, when the character arrives (task 205): deciding hits here, this server holds it from then on,
		// and the API's is up to a report behind. Asking the API to decide, its answer is always the newest.
		const bool bReadHealth = !Self->bHealthHeld || !ServerDecidesHits();

		Self->MaxHealth = Status.MaxHealth;

		if (bReadHealth)
		{
			Self->StoredHealth = Status.Health;
			Self->bDead = Status.Health <= 0;

			// Where health stands in coming back, not only what it is: within the 10 s wait, the wait continues; past
			// it, health now is the stored value and the clock sits exactly at the wait's end, so it keeps coming back
			// at the same rate from here.
			Self->LastCombatServerSeconds = Status.SecondsSinceCombat < 0.0
				? -1.0
				: Now - FMath::Min(Status.SecondsSinceCombat, RegenDelaySeconds);

			Self->bHealthHeld = true;
		}

		Self->WeaponName = Status.bHasWeapon ? Status.Weapon.Name : FString();
		Self->WeaponCooldownMs = Status.bHasWeapon ? Status.Weapon.CooldownMs : 0;
		Self->WeaponRangeMetres = Status.bHasWeapon ? Status.Weapon.RangeMetres : 0;
		Self->HeatRates = Status.bHasWeapon ? Status.Weapon.Heat : FSpaceMMOHeatRates();
		Self->HeavyRates = Status.bHasWeapon ? Status.Weapon.Heavy : FSpaceMMOHeavyRates();
		Self->WeaponDamage = Status.bHasWeapon ? Status.Weapon.Damage : 0;
		Self->WeaponSkillKey = Status.bHasWeapon ? Status.Weapon.SkillKey : FString();
		Self->HeldWeaponKey = Status.bHasWeapon ? Status.Weapon.ItemKey : FString();
		Self->EquippedAbilities = Status.bHasWeapon ? Status.Weapon.Abilities : TArray<FString>();
		Self->Faction = Status.Faction;
		Self->bProtected = Status.bProtected;
		Self->GrantWeaponAbilities();

		// Who they have fought lately, so an answer they are owed is still owed here (ADR-0018).
		if (USpaceMMOFightSubsystem* Fight =
			Self->GetWorld() != nullptr ? Self->GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr)
		{
			Fight->LearnAttacks(Status.RecentAttacks);
		}

		if (ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(Self->GetOwner()))
		{
			if (bReadHealth)
			{
				Pawn->SetMovementLocked(Self->bDead);
			}

			// Their stamina level's pool (task 101). An API that did not say sends 0, which leaves it as it was.
			Pawn->SetStaminaMax(Status.MaxStamina);
		}

		// Found dead at sign-in, on a machine that draws: lying down already (task 201).
		if (bReadHealth)
		{
			Self->ShowDeathOnBody();
		}

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Combat: character %d has %d/%d health%s%s, a stamina pool of %d, holding %s; faction %s%s, %d recent attacks."),
			Self->CharacterId, Self->GetHealth(), Self->MaxHealth, Self->bDead ? TEXT(" (dead)") : TEXT(""),
			bReadHealth ? TEXT("") : TEXT(" (held here; the API's not read)"),
			Status.MaxStamina, Status.bHasWeapon ? *Status.Weapon.Name : TEXT("nothing that fires"),
			Status.Faction == EBackendFaction::A ? TEXT("A") : TEXT("B"), Status.bProtected ? TEXT(", protected") : TEXT(""),
			Status.RecentAttacks.Num());
	});
}

void USpaceMMOCombatComponent::RequestLoadoutRefresh()
{
	ServerRefreshLoadout();
}

void USpaceMMOCombatComponent::ServerRefreshLoadout_Implementation()
{
	FetchStatus();
}

void USpaceMMOCombatComponent::MarkInCombat(const double ServerNow, const int32 HealthNow)
{
	StoredHealth = HealthNow;
	LastCombatServerSeconds = ServerNow;

	// Deciding here, the API hears it in the next report, as of now (ADR-0018 point 3).
	if (ServerDecidesHits() && CharacterId != 0)
	{
		if (USpaceMMOFightSubsystem* Fight = GetWorld() != nullptr ? GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr)
		{
			Fight->NoteFighter(CharacterId, HealthNow, FDateTime::UtcNow());
		}
	}
}

// ------------------------------------------------------------------------------------------------
// Firing

void USpaceMMOCombatComponent::RequestFire()
{
	RequestShot(false, 0.0);
}

void USpaceMMOCombatComponent::PressFire()
{
	const ASpaceMMOPlayerController* const Controller = OwningController();

	// A weapon without a heavy attack fires on the press, as every weapon did before task 232: nothing to wait for.
	if (!HeavyRates.Has())
	{
		RequestFire();

		return;
	}

	if (Controller == nullptr || !Controller->IsLocalController() || Controller->IsAnyScreenOpen() || bDead)
	{
		return;
	}

	FirePressedSeconds = GetWorld()->GetRealTimeSeconds();
	bChargeShown = false;
	DodgesAtPress = DodgesStarted();

	// Every press, a tap's too: the server's clock for the charge has to start at the press, and a tap's release
	// clears it again. One small reliable message a click.
	ServerBeginCharge();
}

void USpaceMMOCombatComponent::ReleaseFire()
{
	if (FirePressedSeconds < 0.0)
	{
		return;
	}

	const double Now = GetWorld()->GetRealTimeSeconds();
	const double Held = Now - FirePressedSeconds;
	const double Charge = FSpaceMMOCharge::Fraction(
		HeavyRates, FSpaceMMOCharge::ChargedSeconds(FirePressedSeconds, ReadyRealSeconds(), Now));

	FirePressedSeconds = -1.0;
	bChargeShown = false;

	if (Held < FSpaceMMOCharge::TapSeconds)
	{
		RequestShot(false, 0.0);

		return;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: heavy attack released after %.2f s held, %.0f%% charged."), Held, Charge * 100.0);

	RequestShot(true, Charge);
}

void USpaceMMOCombatComponent::HoldFireFor(const double Seconds)
{
	UWorld* const World = GetWorld();

	if (World == nullptr)
	{
		return;
	}

	PressFire();

	World->GetTimerManager().SetTimer(HoldFireTimer, this, &USpaceMMOCombatComponent::ReleaseFire,
		static_cast<float>(FMath::Max(0.01, Seconds)), false);
}

void USpaceMMOCombatComponent::CancelCharge(const TCHAR* Why)
{
	if (FirePressedSeconds >= 0.0)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: the press was dropped, %s."), Why);

		// So everyone else's rifle stops glowing; the server cannot see a screen open, and a dodge it ends by itself.
		ServerCancelCharge();
	}

	FirePressedSeconds = -1.0;
	bChargeShown = false;
}

double USpaceMMOCombatComponent::ReadyRealSeconds() const
{
	const UWorld* const World = GetWorld();
	const double Now = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	double Ready = LastRequestSeconds >= 0.0 ? LastRequestSeconds + WeaponCooldownMs / 1000.0 : -1.0;

	// The lock is on the server's clock; what is left of it is the same on either.
	if (IsOverheatedNow())
	{
		Ready = FMath::Max(Ready, Now + (PredictedHeat.LockedUntilSeconds - ServerNowSeconds()));
	}

	return Ready;
}

double USpaceMMOCombatComponent::ChargeNow() const
{
	const UWorld* const World = GetWorld();

	if (FirePressedSeconds < 0.0 || World == nullptr || !HeavyRates.Has())
	{
		return -1.0;
	}

	const double Now = World->GetRealTimeSeconds();

	if (Now - FirePressedSeconds < FSpaceMMOCharge::TapSeconds)
	{
		return -1.0;
	}

	return FSpaceMMOCharge::Fraction(HeavyRates, FSpaceMMOCharge::ChargedSeconds(FirePressedSeconds, ReadyRealSeconds(), Now));
}

double USpaceMMOCombatComponent::ChargeTellNow() const
{
	const APawn* const Pawn = Cast<APawn>(GetOwner());

	if (Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		return ChargeNow();
	}

	return bDead ? -1.0 : FSpaceMMOCharge::TellFraction(ChargeTell, ServerNowSeconds());
}

uint8 USpaceMMOCombatComponent::DodgesStarted() const
{
	const ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner());

	return Walker != nullptr ? Walker->GetDodgesStarted() : 0;
}

void USpaceMMOCombatComponent::RequestShot(const bool bHeavy, const double Charge)
{
	ASpaceMMOPlayerController* Controller = OwningController();

	// Never through an open screen: a click on the inventory is a click on the inventory.
	if (Controller == nullptr || !Controller->IsLocalController() || Controller->IsAnyScreenOpen())
	{
		return;
	}

	if (bDead)
	{
		return;
	}

	if (WeaponName.IsEmpty())
	{
		Controller->ShowTransientMessage(RefusalMessage(TEXT("no_weapon")), ESpaceMMOMessageTone::Warning);

		return;
	}

	const UWorld* World = GetWorld();
	const double Now = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	// Dropped here rather than sent and refused: the server holds the same cooldown.
	if (LastRequestSeconds >= 0.0 && Now - LastRequestSeconds < WeaponCooldownMs / 1000.0)
	{
		return;
	}

	// And the same heat (task 232). The arc already says why nothing happened.
	if (IsOverheatedNow())
	{
		return;
	}

	LastRequestSeconds = Now;

	FVector Aim;

	if (!AimPoint(Aim))
	{
		return;
	}

	const int32 Shot = NumberShot();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d sent%s."), Shot, bHeavy ? TEXT(", the heavy attack") : TEXT(""));

	ShowOwnShot(Aim, Shot, bHeavy, Charge);
	ServerFire(Aim, Shot, bHeavy);
}

int32 USpaceMMOCombatComponent::NumberShot()
{
	const int32 Shot = ++ShotsSent;

	ShotSentSeconds.Add(Shot, FPlatformTime::Seconds());

	// A burst, not a history: an answer later than this is lost to the log anyway.
	ShotSentSeconds.Remove(Shot - 32);

	return Shot;
}

void USpaceMMOCombatComponent::ShowOwnShot(
	const FVector& AimPointKilometres, const int32 Shot, const bool bHeavy, const double Charge, const bool bDisrupts)
{
	if (HeldWeapon != nullptr)
	{
		HeldWeapon->Fired();
	}

	// A sprint carries the rifle lowered (task 230); a shot ends it, and it comes back when the key is pressed again.
	if (ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		Walker->EndSprintForShot();
	}

	// The heat this shot will add, guessed here so the arc moves on the click; the server's answer replaces it.
	if (HeatRates.Heats())
	{
		const double Added = bHeavy ? FSpaceMMOCharge::Heat(HeatRates.PerShot, HeavyRates, Charge) : HeatRates.PerShot;

		PredictedHeat = FSpaceMMOHeat::AfterShot(HeatRates, PredictedHeat, ServerNowSeconds(), Added);
	}

	DrawOwnBolt(AimPointKilometres, bHeavy ? FSpaceMMOCharge::Pierces(HeavyRates, Charge) : 0,
		bDisrupts ? ASpaceMMOBoltActor::DisruptorLook : ASpaceMMOBoltActor::PackLook(bHeavy, Charge));
}

uint8 USpaceMMOCombatComponent::FShotPower::Look() const
{
	return bDisrupts ? ASpaceMMOBoltActor::DisruptorLook : ASpaceMMOBoltActor::PackLook(bHeavy, Charge);
}

// ------------------------------------------------------------------------------------------------
// Abilities (ADR-0019, task 233)

void USpaceMMOCombatComponent::GrantWeaponAbilities()
{
	if (USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner()))
	{
		// Again here, for a player state that was not there yet when the character was said.
		Abilities->SetCharacter(CharacterId);
		Abilities->SetEquipped(EquippedAbilities);
	}
}

bool USpaceMMOCombatComponent::MayUseFocusedAbility() const
{
	return !bDead && !WeaponName.IsEmpty() && HeavyRates.Has() && !IsOverheatedNow();
}

bool USpaceMMOCombatComponent::MayUseBoltAbility() const
{
	return !bDead && !WeaponName.IsEmpty() && !IsOverheatedNow();
}

FSpaceMMOAbilityOnKey USpaceMMOCombatComponent::AbilityOn(const int32 Slot) const
{
	FSpaceMMOAbilityOnKey On;

	if (!EquippedAbilities.IsValidIndex(Slot) || EquippedAbilities[Slot].IsEmpty())
	{
		return On;
	}

	On.NodeKey = EquippedAbilities[Slot];

	USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner());
	const FGameplayAbilitySpec* const Granted = Abilities != nullptr ? Abilities->FindAbilitySpecFromInputID(Slot) : nullptr;

	if (Granted != nullptr && Granted->Ability != nullptr)
	{
		float Left = 0.0f;
		float Whole = 0.0f;
		Granted->Ability->GetCooldownTimeRemainingAndDuration(Granted->Handle, Abilities->AbilityActorInfo.Get(), Left, Whole);

		On.bGranted = true;

		// Never more than the whole of it: just used, it is reckoned by this machine's guess at the server's clock, which
		// can put it a fraction of a second over, and a twelve-second cooldown would begin by saying thirteen.
		On.SecondsLeft = FMath::Clamp(Left, 0.0f, Whole);
		On.CooldownSeconds = Whole;
	}

	return On;
}

double USpaceMMOCombatComponent::PinpointCooldownSeconds() const
{
	USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner());
	const FGameplayAbilitySpec* const Pinpoint =
		Abilities != nullptr ? Abilities->FindAbilitySpecFromClass(USpaceMMOPinpointAbility::StaticClass()) : nullptr;

	return Pinpoint != nullptr && Pinpoint->Ability != nullptr
		? Pinpoint->Ability->GetCooldownTimeRemaining(Abilities->AbilityActorInfo.Get())
		: -1.0;
}

void USpaceMMOCombatComponent::RequestAbility(const int32 Slot)
{
	ASpaceMMOPlayerController* const Controller = OwningController();

	if (Controller == nullptr || !Controller->IsLocalController() || Controller->IsAnyScreenOpen() || bDead)
	{
		return;
	}

	USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner());
	const FGameplayAbilitySpec* const Equipped = Abilities != nullptr ? Abilities->FindAbilitySpecFromInputID(Slot) : nullptr;

	if (Equipped == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: %s pressed with no ability on it."), USpaceMMOAbilitySystemComponent::SlotKey(Slot));

		if (WeaponName.IsEmpty())
		{
			Controller->ShowTransientMessage(RefusalMessage(TEXT("no_weapon")), ESpaceMMOMessageTone::Warning);
		}

		return;
	}

	const USpaceMMOWeaponAbility* const Ability = Cast<USpaceMMOWeaponAbility>(Equipped->Ability);

	if (Ability == nullptr)
	{
		return;
	}

	// The ability bar shows it running and how long is left.
	if (const double Left = Ability->GetCooldownTimeRemaining(Abilities->AbilityActorInfo.Get()); Left > 0.0)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: %s is %.1f s from ready."), Ability->GetSaidName(), Left);

		return;
	}

	FVector Aim;

	// The arc at the crosshair already says overheated, or that there is no heat to let go.
	if (!Ability->MayUse(*this) || !AimPoint(Aim))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: %s cannot be used now%s."), Ability->GetSaidName(),
			IsOverheatedNow() ? TEXT(", overheated") : *FString::Printf(TEXT(", at %.0f heat"), HeatNow()));

		return;
	}

	// Before it is used, so a press held for the heavy attack is not let go as a second beam.
	CancelCharge(*FString::Printf(TEXT("%s took its place"), Ability->GetSaidName()));
	UseAbility(Ability->GetClass(), Aim);
}

bool USpaceMMOCombatComponent::UseAbility(
	const TSubclassOf<USpaceMMOWeaponAbility> Ability, const FVector& AimPointKilometres)
{
	USpaceMMOAbilitySystemComponent* const Abilities = USpaceMMOAbilitySystemComponent::Of(GetOwner());
	const FGameplayAbilitySpec* const Had = Abilities != nullptr ? Abilities->FindAbilitySpecFromClass(Ability) : nullptr;

	if (Had == nullptr)
	{
		return false;
	}

	const FGameplayEventData Event = FSpaceMMOAimTargetData::Event(AimPointKilometres, NumberShot());

	return Abilities->TriggerAbilityFromGameplayEvent(Had->Handle, Abilities->AbilityActorInfo.Get(),
		Ability.GetDefaultObject()->GetUseTag(), &Event, *Abilities);
}

#if WITH_DEV_AUTOMATION_TESTS
bool USpaceMMOCombatComponent::UsePinpointForTest(const FVector& AimPointKilometres)
{
	return UseAbility(USpaceMMOPinpointAbility::StaticClass(), AimPointKilometres);
}

bool USpaceMMOCombatComponent::UseVentForTest()
{
	return UseAbility(USpaceMMOVentAbility::StaticClass(), FVector::ZeroVector);
}

bool USpaceMMOCombatComponent::UseDisruptorForTest(const FVector& AimPointKilometres)
{
	return UseAbility(USpaceMMODisruptorAbility::StaticClass(), AimPointKilometres);
}
#endif

void USpaceMMOCombatComponent::PinpointHere(const FVector& AimPointKilometres, const int32 Shot)
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Pinpoint used, shot %d."), Shot);

	// The bolt waits its cooldown after this as after any shot; the server holds the same.
	LastRequestSeconds = GetWorld()->GetRealTimeSeconds();

	ShowOwnShot(AimPointKilometres, Shot, true, 1.0);
}

void USpaceMMOCombatComponent::AbilityRejected(const FString Ability, const int32 Shot)
{
	// As for a refused shot: the server's heat did not change, so nothing else will correct the guess.
	PredictedHeat = HeatState;

	// Nobody else sees a Vent that never was, so neither does its owner go on seeing one.
	if (Shot == VentShot)
	{
		VentedRealSeconds = -1.0;

		if (VentLook.IsValid())
		{
			VentLook->CallOff();
		}

		if (HeldWeapon != nullptr)
		{
			HeldWeapon->EndVent();
		}
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: the server refused %s, shot %d, %.0f ms after the press."),
		*Ability, Shot, MillisecondsSinceSent(Shot));
}

void USpaceMMOCombatComponent::PinpointOnServer(const FVector& AimPointKilometres, const int32 Shot)
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || CharacterId == 0 || AimPointKilometres.ContainsNaN())
	{
		return;
	}

	EndServerCharge(TEXT("Pinpoint took its place"));

	const double Now = ServerNowSeconds();

	FShotPower Power = HeavyPower(1.0);
	Power.bMarks = true;

	double HeatAdded = 0.0;

	if (!TakeHeat(Power, Shot, Now, HeatAdded))
	{
		return;
	}

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Abilities: character %d used Pinpoint with shot %d: %d weapon damage, %.1f heat, pierces %d."),
		CharacterId, Shot, Power.WeaponDamage, HeatAdded, Power.Pierces);

	Fire(AimPointKilometres, Shot, FPlatformTime::Seconds(), Power);
}

// Disruptor bolt (task 231)

void USpaceMMOCombatComponent::DisruptorHere(const FVector& AimPointKilometres, const int32 Shot)
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Disruptor bolt used, shot %d."), Shot);

	// A plain bolt waits its cooldown after this as after any shot; the server holds the same.
	LastRequestSeconds = GetWorld()->GetRealTimeSeconds();

	ShowOwnShot(AimPointKilometres, Shot, false, 0.0, true);
}

void USpaceMMOCombatComponent::DisruptorOnServer(const FVector& AimPointKilometres, const int32 Shot)
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || CharacterId == 0 || AimPointKilometres.ContainsNaN())
	{
		return;
	}

	EndServerCharge(TEXT("Disruptor bolt took its place"));

	const double Now = ServerNowSeconds();

	FShotPower Power;
	Power.WeaponDamage = WeaponDamage;
	Power.bDisrupts = true;

	double HeatAdded = 0.0;

	if (!TakeHeat(Power, Shot, Now, HeatAdded))
	{
		return;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d used Disruptor bolt with shot %d: %d weapon damage, %.1f heat."),
		CharacterId, Shot, Power.WeaponDamage, HeatAdded);

	Fire(AimPointKilometres, Shot, FPlatformTime::Seconds(), Power);
}

void USpaceMMOCombatComponent::DisruptReached(const FTracedShot& Traced, const int32 Shot)
{
	AActor* const Reached = Traced.Creature != nullptr ? static_cast<AActor*>(Traced.Creature)
		: Traced.Target != nullptr ? Traced.Target->GetOwner() : nullptr;

	if (Reached == nullptr)
	{
		return;
	}

	const FString Whom = Traced.Creature != nullptr
		? Traced.Creature->GetDisplayName() : FString::Printf(TEXT("character %d"), Traced.Target->CharacterId);

	const ESpaceMMOInterrupted What = Traced.Creature != nullptr
		? (Traced.Creature->Interrupt() ? ESpaceMMOInterrupted::Blow : ESpaceMMOInterrupted::Nothing)
		: Traced.Target->Interrupt();

	if (USpaceMMOAbilitySystemComponent* const Theirs = USpaceMMOAbilitySystemComponent::Of(Reached))
	{
		Theirs->Slow(USpaceMMOAbilitySystemComponent::Of(GetOwner()));

		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Abilities: character %d disrupted %s with shot %d: interrupted %s, slowed to %.0f%% for %.1f s."),
			CharacterId, *Whom, Shot, LexToString(What), Theirs->SpeedFactor() * 100.0, Theirs->SlowSecondsLeft());
	}
	else
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Abilities: shot %d cannot slow %s: nothing there to hold an effect."), Shot, *Whom);
	}

	if (What != ESpaceMMOInterrupted::Nothing)
	{
		ClientInterruptedThem(Reached, Shot);
	}
}

ESpaceMMOInterrupted USpaceMMOCombatComponent::Interrupt()
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || bDead)
	{
		return ESpaceMMOInterrupted::Nothing;
	}

	if (VentBlastServerSeconds >= 0.0)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d's Vent, shot %d, was interrupted %.2f s before its blast."),
			CharacterId, VentShot, VentBlastServerSeconds - ServerNowSeconds());

		VentBlastServerSeconds = -1.0;
		MulticastInterrupted(ESpaceMMOInterrupted::Vent, 0.0f);

		return ESpaceMMOInterrupted::Vent;
	}

	// Only one others can see: the press of a shot about to be tapped off is not something they are doing yet.
	const double Charge = FSpaceMMOCharge::TellFraction(ChargeTell, ServerNowSeconds());

	if (Charge < 0.0)
	{
		return ESpaceMMOInterrupted::Nothing;
	}

	EndServerCharge(TEXT("interrupted"));

	// Until they press again. Their release may be on its way already, sent before they heard.
	bChargeWasInterrupted = true;
	MulticastInterrupted(ESpaceMMOInterrupted::Charge, static_cast<float>(Charge));

	return ESpaceMMOInterrupted::Charge;
}

void USpaceMMOCombatComponent::MulticastInterrupted_Implementation(const ESpaceMMOInterrupted What, const float Charge)
{
	UWorld* const World = GetWorld();

	if (World == nullptr || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const APawn* const Pawn = Cast<APawn>(GetOwner());

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: %s of %s's was interrupted."), LexToString(What), *DisplayName);

	if (What == ESpaceMMOInterrupted::Vent)
	{
		// The heat is gone all the same, so the arc empties at once, with no blast to empty into.
		VentedRealSeconds = -1.0;

		if (VentLook.IsValid())
		{
			VentLook->CallOff();
		}

		if (HeldWeapon != nullptr)
		{
			HeldWeapon->EndVent();
		}
	}
	else if (What == ESpaceMMOInterrupted::Charge)
	{
		ASpaceMMOShockActor::BurstCharge(*this, Charge);
	}

	if (Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		InterruptedRealSeconds = World->GetRealTimeSeconds();
		bInterruptedCharge = What == ESpaceMMOInterrupted::Charge;

		// Still holding the button, they are charging nothing: they have to press it again.
		CancelCharge(TEXT("interrupted"));
	}
}

void USpaceMMOCombatComponent::ClientInterruptedThem_Implementation(AActor* Target, const int32 Shot)
{
	// Its hit is here already: both are sent reliably, the hit first.
	for (FSpaceMMODealtHit& Hit : RecentHits)
	{
		if (Hit.Shot == Shot && Hit.Target == Target)
		{
			Hit.bInterrupted = true;
		}
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: shot %d interrupted %s, %.0f ms after the press."),
		Shot, *GetNameSafe(Target), MillisecondsSinceSent(Shot));
}

void USpaceMMOCombatComponent::PassSpeedOn()
{
	ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Walker);
	const double Factor = Effects != nullptr ? Effects->SpeedFactor() : 1.0;

	if (Walker == nullptr || Walker->GetSpeedFactor() == Factor)
	{
		return;
	}

	Walker->SetSpeedFactor(Factor);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d moves at %.0f%% of their speed."), CharacterId, Factor * 100.0);
}

void USpaceMMOCombatComponent::ShowSlowed()
{
	if (const ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		ASpaceMMOShockActor::FollowSlow(*GetOwner(), Walker->GetBodyMesh(), ShockLook);
	}
}

// Vent (task 231)

bool USpaceMMOCombatComponent::MayUseVent() const
{
	// Overheated counts as the whole hundred, and no more bars it than any other heat.
	return !bDead && !WeaponName.IsEmpty() && HeatRates.Heats() && HeatNow() >= FSpaceMMOVent::LeastHeat;
}

void USpaceMMOCombatComponent::VentHere(const int32 Shot)
{
	const double Heat = HeatNow();

	VentShot = Shot;
	VentedHeat = Heat;
	VentedRealSeconds = GetWorld()->GetRealTimeSeconds();

	// Cold from the press: whatever is fired next adds to nothing. A bolt waits its cooldown after it, as after any shot.
	PredictedHeat = FSpaceMMOHeat::Dumped(ServerNowSeconds());
	LastRequestSeconds = VentedRealSeconds;

	if (ASpaceMMOCharacterPawn* const Walker = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		Walker->EndSprintForShot();
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Vent used at %.0f heat, shot %d."), Heat, Shot);

	ShowVent(Heat);
}

void USpaceMMOCombatComponent::VentOnServer(const int32 Shot)
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || CharacterId == 0)
	{
		return;
	}

	EndServerCharge(TEXT("Vent took its place"));

	const double Now = ServerNowSeconds();
	const bool bLocked = FSpaceMMOHeat::IsOverheated(HeatState, Now);

	VentHeat = FSpaceMMOHeat::At(HeatRates, HeatState, Now);
	VentShot = Shot;
	VentBlastServerSeconds = Now + FSpaceMMOVent::FlareSeconds;

	HeatState = FSpaceMMOHeat::Dumped(Now);
	LastShotServerSeconds = Now;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d used Vent with shot %d, letting go %.1f heat%s."),
		CharacterId, Shot, VentHeat, bLocked ? TEXT(", which ends an overheat") : TEXT(""));

	MulticastVent(static_cast<uint8>(FMath::RoundToInt(VentHeat)), Shot);
}

void USpaceMMOCombatComponent::WatchVentOnServer()
{
	if (VentBlastServerSeconds < 0.0)
	{
		return;
	}

	// Killed while it flared: the heat is gone, and so is whoever was to let it go.
	if (bDead)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d died before Vent's blast, shot %d."), CharacterId, VentShot);
		VentBlastServerSeconds = -1.0;
	}
	else if (ServerNowSeconds() >= VentBlastServerSeconds)
	{
		VentBlastServerSeconds = -1.0;
		Blast(VentHeat, VentShot);
	}
}

void USpaceMMOCombatComponent::Blast(const double Heat, const int32 Shot)
{
	const ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());

	if (Pawn == nullptr)
	{
		return;
	}

	const auto ChestOf = [](const ASpaceMMOCharacterPawn& Of)
	{
		return Of.GetSystemPosition().Kilometres + Of.GetSurfaceNormal().GetSafeNormal()
			* (Of.GetBodyHeightCentimetres() / 100.0 * SpaceMMO::Shot::MuzzleHeightFraction) / 1000.0;
	};

	const FVector Chest = ChestOf(*Pawn);

	FShotPower Power;
	Power.WeaponDamage = FSpaceMMOVent::Damage(WeaponDamage, Heat);
	Power.ShoveMetres = FSpaceMMOVent::Shove(Heat);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d's Vent blasts, shot %d: %d weapon damage and a %.2f m shove."),
		CharacterId, Shot, Power.WeaponDamage, Power.ShoveMetres);

	TArray<FTracedShot> Reached;

	// Somebody's body in reach, with nothing in the way: a hit on it, as a shot from here to there would be.
	const auto Reach = [this, &Reached, &Chest](const FVector& MiddleKilometres, const double Metres, const FString& Whom)
	{
		if (Metres > FSpaceMMOVent::ReachMetres)
		{
			return static_cast<FTracedShot*>(nullptr);
		}

		if (!IsClearBetween(Chest, MiddleKilometres))
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: the blast does not reach %s, %.1f m away behind cover."), *Whom, Metres);

			return static_cast<FTracedShot*>(nullptr);
		}

		FTracedShot& Hit = Reached.AddDefaulted_GetRef();
		Hit.MuzzleKilometres = Chest;
		Hit.EndKilometres = MiddleKilometres;
		Hit.bLanded = true;
		Hit.bMetSomebody = true;
		Hit.ClearMetres = Metres;
		Hit.EndedOn = ESpaceMMOBoltEnd::Somebody;
		Hit.Hit.Index = 0;
		Hit.Hit.DistanceMetres = Metres;
		Hit.Hit.PointKilometres = MiddleKilometres;
		Hit.Hit.Zone = EBackendHitZone::Body;
		Hit.Hit.Facing = EBackendHitFacing::Front;

		return &Hit;
	};

	for (TActorIterator<ASpaceMMOCharacterPawn> It(GetWorld()); It; ++It)
	{
		const ASpaceMMOCharacterPawn* const Other = *It;
		USpaceMMOCombatComponent* const Combat =
			Other != Pawn ? Other->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

		if (Combat == nullptr || Combat->bDead || Combat->CharacterId == 0)
		{
			continue;
		}

		const FVector Feet = Other->GetSystemPosition().Kilometres;
		const FVector Up = Other->GetSurfaceNormal().GetSafeNormal();
		const double Radius = Other->GetCollisionRadiusCentimetres() / 100.0;
		const double Height = Other->GetBodyHeightCentimetres() / 100.0;
		const double Metres = FSpaceMMOVent::MetresTo(
			Chest, Feet + Up * Radius / 1000.0, Feet + Up * FMath::Max(Radius, Height - Radius) / 1000.0, Radius);

		if (Metres > FSpaceMMOVent::ReachMetres)
		{
			continue;
		}

		const FString Whom = FString::Printf(TEXT("character %d"), Combat->CharacterId);

		// An ally, or anyone it would be refused on, as a shot goes through them (task 218).
		if (!MayHurt(*Combat, Chest))
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: the blast goes past %s, %.1f m away, whom it may not hurt."), *Whom, Metres);

			continue;
		}

		// And as a roll's start beats a shot (ADR-0017), so it beats this.
		if (Other->IsUntouchable())
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: the blast goes through %s, dodging and untouchable."), *Whom);

			continue;
		}

		const FVector Middle = ChestOf(*Other);

		if (FTracedShot* const Hit = Reach(Middle, Metres, Whom))
		{
			Hit->Target = Combat;
			Hit->Hit.Facing = SpaceMMO::Shot::FacingOf(Other->GetActorForwardVector(), Up, (Middle - Chest).GetSafeNormal(1e-24));
		}
	}

	for (TActorIterator<ASpaceMMOCreatureActor> It(GetWorld()); It; ++It)
	{
		FVector Back;
		FVector Front;
		double Radius = 0.0;

		if (It->ShotCapsule(Back, Front, Radius))
		{
			if (FTracedShot* const Hit = Reach(
				(Back + Front) * 0.5, FSpaceMMOVent::MetresTo(Chest, Back, Front, Radius), It->GetDisplayName()))
			{
				Hit->Creature = *It;
			}
		}
	}

	// Found first and judged after: a kill or a shove must not change who else it reaches.
	for (const FTracedShot& Hit : Reached)
	{
		FireStretch(Hit, Shot, FPlatformTime::Seconds(), Power, 0);
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Vent's blast, shot %d, reached %d."), Shot, Reached.Num());
}

void USpaceMMOCombatComponent::AfterLanding(const FTracedShot& Traced, const int32 Shot, const FShotPower& Power)
{
	if (Power.bMarks)
	{
		MarkReached(Traced, Shot);
	}

	if (Power.bDisrupts)
	{
		DisruptReached(Traced, Shot);
	}

	if (Power.ShoveMetres <= 0.0)
	{
		return;
	}

	// Away from whoever did it, along the ground; somebody stood right on top of them, the way the shooter faces.
	FVector Away = Traced.EndKilometres - Traced.MuzzleKilometres;

	if (Away.IsNearlyZero(1e-6))
	{
		Away = GetOwner()->GetActorForwardVector();
	}

	if (Traced.Creature != nullptr)
	{
		Traced.Creature->Shove(Away.GetSafeNormal(1e-24), Power.ShoveMetres);
	}
	else if (ASpaceMMOCharacterPawn* const Other =
		Traced.Target != nullptr ? Cast<ASpaceMMOCharacterPawn>(Traced.Target->GetOwner()) : nullptr)
	{
		const FVector Up = Other->GetSurfaceNormal().GetSafeNormal();

		Other->Shove(FVector::VectorPlaneProject(Away, Up).GetSafeNormal(1e-24), Power.ShoveMetres);
	}
}

void USpaceMMOCombatComponent::MulticastVent_Implementation(const uint8 Heat, const int32 Shot)
{
	const UWorld* const World = GetWorld();

	if (World == nullptr || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// Its owner has been looking at it since the press.
	if (const APawn* const Pawn = Cast<APawn>(GetOwner()); Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Vent, shot %d, came back from the server %.0f ms after the press."),
			Shot, MillisecondsSinceSent(Shot));

		return;
	}

	ShowVent(Heat);
}

void USpaceMMOCombatComponent::ShowVent(const double Heat)
{
	UWorld* const World = GetWorld();

	if (World == nullptr || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	if (HeldWeapon != nullptr)
	{
		HeldWeapon->Vented(Heat / FSpaceMMOHeatRates::Max);
	}

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (ASpaceMMOVentActor* const Look = World->SpawnActor<ASpaceMMOVentActor>(Spawn))
	{
		Look->Begin(*this, static_cast<float>(Heat / FSpaceMMOHeatRates::Max));
		VentLook = Look;
	}
}

double USpaceMMOCombatComponent::HeatShown() const
{
	const UWorld* const World = GetWorld();

	if (VentedRealSeconds < 0.0 || World == nullptr)
	{
		return HeatNow();
	}

	// The mock's: whole until the blast, then out of the arc in a fifth of a second.
	const double SinceBlast = World->GetRealTimeSeconds() - VentedRealSeconds - FSpaceMMOVent::FlareSeconds;

	return FMath::Max(HeatNow(), VentedHeat * FMath::Clamp(1.0 - SinceBlast / 0.2, 0.0, 1.0));
}

void USpaceMMOCombatComponent::MarkReached(const FTracedShot& Traced, const int32 Shot)
{
	AActor* const Reached = Traced.Creature != nullptr ? static_cast<AActor*>(Traced.Creature)
		: Traced.Target != nullptr ? Traced.Target->GetOwner() : nullptr;

	USpaceMMOAbilitySystemComponent* const Theirs = USpaceMMOAbilitySystemComponent::Of(Reached);

	if (Theirs == nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Abilities: shot %d cannot mark %s: nothing there to hold an effect."),
			Shot, *GetNameSafe(Reached));

		return;
	}

	Theirs->Mark(USpaceMMOAbilitySystemComponent::Of(GetOwner()));

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d marked %s with shot %d for %.1f s; they take %d%%."),
		CharacterId,
		Traced.Creature != nullptr ? *Traced.Creature->GetDisplayName() : *FString::Printf(TEXT("character %d"), Traced.Target->CharacterId),
		Shot, Theirs->MarkSecondsLeft(), Theirs->DamageTakenPercent());

	ClientMarked(Reached, Shot);
}

void USpaceMMOCombatComponent::ClientMarked_Implementation(AActor* Target, const int32 Shot)
{
	LastMarked = Target;
	LastMarkedSeconds = GetWorld() != nullptr ? GetWorld()->GetRealTimeSeconds() : -1.0;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: shot %d marked %s, %.0f ms after the press."),
		Shot, *GetNameSafe(Target), MillisecondsSinceSent(Shot));
}

bool USpaceMMOCombatComponent::IsClearBetween(const FVector& FromKilometres, const FVector& ToKilometres) const
{
	const FVector Way = ToKilometres - FromKilometres;
	const double Metres = Way.Size() * 1000.0;

	// A hand's breadth short, so standing on the ground asked about is not behind it.
	return Metres < 0.2 || ClearDistanceMetres(FromKilometres, Way.GetSafeNormal(), Metres - 0.1) >= Metres - 0.11;
}

void USpaceMMOCombatComponent::RequestToggleDrawn()
{
	ASpaceMMOPlayerController* Controller = OwningController();

	if (Controller == nullptr || !Controller->IsLocalController() || Controller->IsAnyScreenOpen() || bDead)
	{
		return;
	}

	if (HeldWeaponKey.IsEmpty())
	{
		Controller->ShowTransientMessage(RefusalMessage(TEXT("no_weapon")), ESpaceMMOMessageTone::Warning);

		return;
	}

	const bool bDraw = HeldWeapon == nullptr || !HeldWeapon->IsUp();
	const uint8 Serial = HeldWeapon != nullptr ? HeldWeapon->ChooseDrawn(bDraw) : static_cast<uint8>(DrawChoiceSerial + 1);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: %s %s (choice %d)."), *GetNameSafe(GetOwner()),
		bDraw ? TEXT("draws the weapon") : TEXT("stows the weapon"), Serial);

	ServerChooseDrawn(bDraw, Serial);
}

void USpaceMMOCombatComponent::ServerChooseDrawn_Implementation(const bool bDrawn, const uint8 Serial)
{
	ChooseDrawnOnServer(bDrawn, Serial);
}

void USpaceMMOCombatComponent::ChooseDrawnOnServer(const bool bDrawn, const uint8 Serial)
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority())
	{
		return;
	}

	bDrawnByChoice = bDrawn && !bDead;
	DrawChoiceServerSeconds = ServerNowSeconds();
	DrawChoiceSerial = Serial;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d %s (choice %d)."), CharacterId,
		bDrawnByChoice ? TEXT("draws the weapon") : TEXT("stows the weapon"), Serial);
}

void USpaceMMOCombatComponent::LogCrosshairMiss(const FVector& BoltEndKilometres) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn != nullptr ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	const UWorld* World = GetWorld();
	const USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (Controller == nullptr || Origin == nullptr)
	{
		return;
	}

	FVector CameraWorld;
	FRotator CameraRotation;
	Controller->GetPlayerViewPoint(CameraWorld, CameraRotation);

	const FVector Direction = CameraRotation.Vector();
	const FVector CameraKilometres = Origin->GetRenderOrigin().Kilometres + CameraWorld / 100000.0;

	ESpaceMMOBoltEnd Under = ESpaceMMOBoltEnd::Air;
	const double UnderMetres = ClearDistanceMetres(CameraKilometres, Direction, WeaponRangeMetres + 10.0, &Under);
	const FVector UnderKilometres = CameraKilometres + Direction * UnderMetres / 1000.0;

	const FVector ToEnd = (BoltEndKilometres - CameraKilometres).GetSafeNormal();
	const double OffDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToEnd, Direction), -1.0, 1.0)));

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Aim: the crosshair is on %s %.1f m from the camera; the bolt ended %.2f m from there, %.2f degrees off the crosshair."),
		Under == ESpaceMMOBoltEnd::Air ? TEXT("nothing, out of range,") : LexToString(Under), UnderMetres,
		FVector::Distance(UnderKilometres, BoltEndKilometres) * 1000.0, OffDegrees);
}

double USpaceMMOCombatComponent::MillisecondsSinceSent(const int32 Shot) const
{
	const double* Sent = ShotSentSeconds.Find(Shot);

	return Sent != nullptr ? (FPlatformTime::Seconds() - *Sent) * 1000.0 : -1.0;
}

void USpaceMMOCombatComponent::DrawOwnBolt(const FVector& AimPointKilometres, const int32 Pierces, const uint8 Look)
{
	UWorld* World = GetWorld();

	TArray<FTracedShot> Stretches;

	if (World == nullptr || !TraceBeam(AimPointKilometres, false, Pierces, Stretches) || Stretches.IsEmpty())
	{
		return;
	}

	// To wherever it ended, through anyone it pierced.
	const FTracedShot& Traced = Stretches.Last();

	LogCrosshairMiss(Traced.EndKilometres);

	TArray<FVector> Through;

	for (int32 Index = 0; Index + 1 < Stretches.Num(); ++Index)
	{
		Through.Add(Stretches[Index].EndKilometres);
	}

	SpawnShotLook(Traced.MuzzleKilometres, Traced.EndKilometres, Traced.EndedOn, Traced.EndNormal, Look, Through);
}

void USpaceMMOCombatComponent::SpawnShotLook(const FVector& StartKilometres, const FVector& EndKilometres,
	const ESpaceMMOBoltEnd EndedOn, const FVector& EndNormal, const uint8 Look, const TArray<FVector>& ThroughKilometres)
{
	UWorld* const World = GetWorld();

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ASpaceMMOBoltActor* const Bolt = World != nullptr ? World->SpawnActor<ASpaceMMOBoltActor>(Spawn) : nullptr;

	if (Bolt == nullptr)
	{
		return;
	}

	// The planet's up a bolt's length away is the shooter's, to well under a degree.
	const ASpaceMMOCharacterPawn* const Shooter = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	const FVector Up = Shooter != nullptr ? Shooter->GetSurfaceNormal() : FVector::UpVector;
	const FSystemCoordinate Start(BoltStartKilometres(StartKilometres));

	if (Look == ASpaceMMOBoltActor::DisruptorLook)
	{
		Bolt->LaunchDisruptor(Start, FSystemCoordinate(EndKilometres), EndedOn, EndNormal, Up);

		return;
	}

	if (!ASpaceMMOBoltActor::IsBeamLook(Look))
	{
		Bolt->Launch(Start, FSystemCoordinate(EndKilometres), EndedOn, EndNormal, Up);

		return;
	}

	TArray<FSystemCoordinate> Through;

	for (const FVector& In : ThroughKilometres)
	{
		Through.Add(FSystemCoordinate(In));
	}

	Bolt->LaunchBeam(Start, FSystemCoordinate(EndKilometres), EndedOn, EndNormal, Up,
		ASpaceMMOBoltActor::BeamChargeOf(Look), Through);
}

bool USpaceMMOCombatComponent::AimPoint(FVector& OutKilometres) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn != nullptr ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	UWorld* World = GetWorld();

	const USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	if (Controller == nullptr || Origin == nullptr)
	{
		return false;
	}

	FVector CameraWorld;
	FRotator CameraRotation;

	Controller->GetPlayerViewPoint(CameraWorld, CameraRotation);

	const FVector Direction = CameraRotation.Vector();
	const FVector CameraKilometres = Origin->GetRenderOrigin().Kilometres + CameraWorld / 100000.0;

	// The camera sits behind the shoulder, so its ray has a few metres further to go than the muzzle's.
	const double ReachMetres = WeaponRangeMetres + 10.0;

	// Buildings, and the ground, under the crosshair, by the test the shot itself makes. The ground is the planet's
	// height field, which has no collision to trace: missing it put the aim point 160 m down the crosshair's ray,
	// under the sand, and a bolt from the chest toward it met the sand 2-6 degrees off the crosshair (measured 14
	// December, aim.py).
	double Nearest = ClearDistanceMetres(CameraKilometres, Direction, ReachMetres);

	// And people, by the same test the server makes.
	TArray<FSpaceMMOShotTarget> Targets;

	for (TActorIterator<ASpaceMMOCharacterPawn> It(World); It; ++It)
	{
		const ASpaceMMOCharacterPawn* Other = *It;

		if (Other == nullptr || Other == Pawn)
		{
			continue;
		}

		FSpaceMMOShotTarget Target;
		Target.Index = Targets.Num();
		Target.FeetKilometres = Other->GetSystemPosition().Kilometres;
		Target.Up = Other->GetSurfaceNormal();
		Target.Forward = Other->GetActorForwardVector();
		Target.RadiusMetres = Other->GetCollisionRadiusCentimetres() / 100.0;
		Target.HeightMetres = Other->GetBodyHeightCentimetres() / 100.0;

		Targets.Add(Target);
	}

	FSpaceMMOShotHit Person;

	if (SpaceMMO::Shot::Resolve(CameraKilometres, Direction, ReachMetres, Targets, Person))
	{
		Nearest = FMath::Min(Nearest, Person.DistanceMetres);
	}

	// And creatures (task 218), so the crosshair on one is where the shot goes.
	ASpaceMMOCreatureActor* Creature = nullptr;
	const double CreatureMetres = NearestCreature(CameraKilometres, Direction, ReachMetres, Creature);

	if (CreatureMetres >= 0.0)
	{
		Nearest = FMath::Min(Nearest, CreatureMetres);
	}

	OutKilometres = CameraKilometres + Direction * Nearest / 1000.0;

	return true;
}

void USpaceMMOCombatComponent::ServerBeginCharge_Implementation()
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || bDead || !HeavyRates.Has())
	{
		return;
	}

	ChargeBeganServerSeconds = ServerNowSeconds();
	bChargeWasInterrupted = false;
	DodgesAtServerCharge = DodgesStarted();
	ChargeTell = FSpaceMMOCharge::Tell(HeavyRates, ChargeBeganServerSeconds, ServerReadySeconds());
}

void USpaceMMOCombatComponent::ServerCancelCharge_Implementation()
{
	if (GetOwner() != nullptr && GetOwner()->HasAuthority())
	{
		EndServerCharge(TEXT("its owner dropped the press"));
	}
}

double USpaceMMOCombatComponent::ServerReadySeconds() const
{
	return FMath::Max(
		LastShotServerSeconds >= 0.0 ? LastShotServerSeconds + WeaponCooldownMs / 1000.0 : -1.0,
		HeatState.LockedUntilSeconds);
}

void USpaceMMOCombatComponent::EndServerCharge(const TCHAR* Why)
{
	if (ChargeBeganServerSeconds < 0.0 && !ChargeTell.IsCharging())
	{
		return;
	}

	// Said only for a charge others could see, so a tap's dropped press is not a line in every log.
	if (ChargeTell.IsCharging() && ServerNowSeconds() >= ChargeTell.ShownFromSeconds)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d's charge ended without a shot, %s."), CharacterId, Why);
	}

	ChargeBeganServerSeconds = -1.0;
	ChargeTell = FSpaceMMOChargeTell();
}

void USpaceMMOCombatComponent::WatchChargeOnServer()
{
	if (ChargeBeganServerSeconds < 0.0)
	{
		return;
	}

	if (bDead)
	{
		EndServerCharge(TEXT("dead"));
	}
	else if (DodgesStarted() != DodgesAtServerCharge)
	{
		EndServerCharge(TEXT("dodged"));
	}
}

void USpaceMMOCombatComponent::ServerFire_Implementation(const FVector AimPointKilometres, const int32 Shot, const bool bHeavyAsked)
{
	// Whatever this shot was, the press it came from is over (task 232).
	const double ChargeBegan = ChargeBeganServerSeconds;
	const bool bInterrupted = bChargeWasInterrupted;
	ChargeBeganServerSeconds = -1.0;
	ChargeTell = FSpaceMMOChargeTell();
	bChargeWasInterrupted = false;

	if (!GetOwner() || !GetOwner()->HasAuthority() || bDead || CharacterId == 0 || WeaponName.IsEmpty())
	{
		return;
	}

	if (AimPointKilometres.ContainsNaN())
	{
		return;
	}

	// Let go before its owner heard that it was interrupted (task 231). Not fired as a basic one either, as a release with
	// no press on record is below: the bolt that stopped it stopped the whole of it.
	if (bHeavyAsked && bInterrupted)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d from character %d refused: its charge was interrupted."), Shot, CharacterId);

		ClientShotRefused(TEXT("interrupted"), Shot);

		return;
	}

	const double Now = ServerNowSeconds();

	if (LastShotServerSeconds >= 0.0 && Now - LastShotServerSeconds < WeaponCooldownMs * CooldownTolerance / 1000.0)
	{
		// Said, because a click the server drops looks exactly like lag from the other end (task 198).
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d from character %d dropped, %.0f ms after the last."),
			Shot, CharacterId, (Now - LastShotServerSeconds) * 1000.0);

		return;
	}

	// The heavy attack's charge (task 232), timed here from the press's message: from the press, or from when the
	// weapon was next ready -- the cooldown's end, or an overheat's -- if that was later. Measured before this shot
	// takes the cooldown. A release with no press on record is a basic attack.
	FShotPower Power;
	Power.WeaponDamage = WeaponDamage;

	const bool bHeavy = bHeavyAsked && HeavyRates.Has() && ChargeBegan >= 0.0;

	if (bHeavyAsked && !bHeavy)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d from character %d came as a heavy attack with no charge begun; fired as a basic one."),
			Shot, CharacterId);
	}

	double ChargedSeconds = 0.0;

	if (bHeavy)
	{
		const double Ready = ServerReadySeconds();

		ChargedSeconds = FSpaceMMOCharge::ChargedSeconds(ChargeBegan, Ready, Now);

		Power = HeavyPower(FSpaceMMOCharge::Fraction(HeavyRates, ChargedSeconds, FSpaceMMOCharge::FullToleranceSeconds));
	}

	double HeatAdded = 0.0;

	if (!TakeHeat(Power, Shot, Now, HeatAdded))
	{
		return;
	}

	if (Power.bHeavy)
	{
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Combat: character %d released the heavy attack with shot %d, charged %.2f s (%.0f%%): %d weapon damage, %.1f heat, pierces %d."),
			CharacterId, Shot, ChargedSeconds, Power.Charge * 100.0, Power.WeaponDamage, HeatAdded, Power.Pierces);
	}

	Fire(AimPointKilometres, Shot, FPlatformTime::Seconds(), Power);
}

USpaceMMOCombatComponent::FShotPower USpaceMMOCombatComponent::HeavyPower(const double Charge) const
{
	FShotPower Power;
	Power.bHeavy = true;
	Power.Charge = Charge;
	Power.WeaponDamage = FSpaceMMOCharge::Damage(WeaponDamage, HeavyRates, Charge);
	Power.Pierces = FSpaceMMOCharge::Pierces(HeavyRates, Charge);

	return Power;
}

bool USpaceMMOCombatComponent::TakeHeat(const FShotPower& Power, const int32 Shot, const double Now, double& OutAdded)
{
	OutAdded = 0.0;

	// Heat (task 232): an overheated weapon does not fire, and the owner is told, since its own screen may have guessed
	// otherwise for a round trip. Refused before the cooldown is taken, so a refused shot costs nothing.
	if (HeatRates.Heats())
	{
		if (FSpaceMMOHeat::IsOverheated(HeatState, Now))
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d from character %d refused, overheated for %.2f s more."),
				Shot, CharacterId, HeatState.LockedUntilSeconds - Now);

			ClientShotRefused(TEXT("overheated"), Shot);

			return false;
		}

		OutAdded = Power.bHeavy ? FSpaceMMOCharge::Heat(HeatRates.PerShot, HeavyRates, Power.Charge) : HeatRates.PerShot;
		HeatState = FSpaceMMOHeat::AfterShot(HeatRates, HeatState, Now, OutAdded);

		if (FSpaceMMOHeat::IsOverheated(HeatState, Now))
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d overheated with shot %d, locked %.1f s, then %.0f."),
				CharacterId, Shot, HeatRates.OverheatSeconds, HeatRates.RestartAt);
		}
	}

	LastShotServerSeconds = Now;

	return true;
}

double USpaceMMOCombatComponent::ClearDistanceMetres(const FVector& FromKilometres, const FVector& Direction,
	const double WantedMetres, ESpaceMMOBoltEnd* const OutStoppedBy, FVector* const OutNormal) const
{
	ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Air;
	FVector Normal = FVector::ZeroVector;

	UWorld* World = GetWorld();

	const USpaceMMORenderOriginSubsystem* Origin =
		World != nullptr ? World->GetSubsystem<USpaceMMORenderOriginSubsystem>() : nullptr;

	double Clear = WantedMetres;

	// Buildings, ships: anything with collision that is not a person.
	if (Origin != nullptr)
	{
		const FVector From = Origin->ToWorldLocation(FSystemCoordinate(FromKilometres));

		FCollisionQueryParams Params(SCENE_QUERY_STAT(SpaceMMOShot), false, GetOwner());
		FHitResult Hit;

		if (World->LineTraceSingleByObjectType(
			Hit,
			From,
			From + Direction * WantedMetres * 100.0,
			FCollisionObjectQueryParams(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)),
			Params))
		{
			if (Hit.Distance / 100.0 < Clear)
			{
				Clear = Hit.Distance / 100.0;
				StoppedBy = ESpaceMMOBoltEnd::Cover;
				Normal = Hit.ImpactNormal;
			}
		}
	}

	// The ground, which is a function rather than anything a trace meets (ADR-0013): walked along the shot.
	const ASpaceMMOPlanetActor* Planet = nullptr;
	double PlanetDistance = TNumericLimits<double>::Max();

	for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
	{
		const double Distance = FVector::Distance((*It)->GetPlanetConfig().Centre.Kilometres, FromKilometres);

		if (Distance < PlanetDistance)
		{
			Planet = *It;
			PlanetDistance = Distance;
		}
	}

	if (Planet != nullptr)
	{
		const FPlanetConfig Config = Planet->GetPlanetConfig();
		const FPlanetTerrainConfig Terrain = Planet->GetTerrainConfig();

		for (double Along = TerrainStepMetres; Along < Clear; Along += TerrainStepMetres)
		{
			const FSystemCoordinate Point(FromKilometres + Direction * Along / 1000.0);

			if (FPlanetTerrain::AltitudeAboveGroundKilometres(Config, Terrain, Point) < 0.0)
			{
				// The step found the ground somewhere in the last two metres; halved down to under a centimetre, so
				// the end is on the surface rather than up to a metre inside it, where a scorch would never show.
				double Above = Along - TerrainStepMetres;
				double Below = Along;

				for (int32 Halving = 0; Halving < 8; ++Halving)
				{
					const double Middle = (Above + Below) * 0.5;
					const FSystemCoordinate Probe(FromKilometres + Direction * Middle / 1000.0);

					(FPlanetTerrain::AltitudeAboveGroundKilometres(Config, Terrain, Probe) < 0.0 ? Below : Above) = Middle;
				}

				Clear = Below;
				StoppedBy = ESpaceMMOBoltEnd::Ground;
				Normal = FPlanetTerrain::SurfaceNormal(Config, Terrain,
					(FromKilometres + Direction * Below / 1000.0 - Config.Centre.Kilometres).GetSafeNormal());

				break;
			}
		}
	}

	if (OutStoppedBy != nullptr)
	{
		*OutStoppedBy = StoppedBy;
	}

	if (OutNormal != nullptr)
	{
		*OutNormal = Normal;
	}

	return Clear;
}

bool USpaceMMOCombatComponent::TraceShot(const FVector& AimPointKilometres, const bool bIdentifiedOnly, FTracedShot& Out,
	const TArray<const UObject*>& Through) const
{
	const ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	UWorld* World = GetWorld();

	if (Pawn == nullptr || World == nullptr)
	{
		return false;
	}

	const FVector Up = Pawn->GetSurfaceNormal().GetSafeNormal();
	const double HeightMetres = Pawn->GetBodyHeightCentimetres() / 100.0;

	const FVector Muzzle = Pawn->GetSystemPosition().Kilometres
		+ Up * (HeightMetres * SpaceMMO::Shot::MuzzleHeightFraction) / 1000.0;

	FVector Direction = (AimPointKilometres - Muzzle).GetSafeNormal();

	if (Direction.IsNearlyZero())
	{
		Direction = Pawn->GetActorForwardVector();
	}

	const double Range = WeaponRangeMetres;

	// Everybody who could be hit: alive, someone, and within reach. Those in the untouchable start of a dodge are
	// kept apart, so the shot goes through them (ADR-0017) and the log can still say whom it went through.
	TArray<FSpaceMMOShotTarget> Targets;
	TArray<USpaceMMOCombatComponent*> Combatants;
	TArray<FSpaceMMOShotTarget> Dodgers;
	TArray<int32> DodgerIds;

	// And those it may not hurt (task 218): two players fighting one creature stand in each other's way, and in
	// the playtest the one behind put a dozen shots into the other's back, each refused, while the creature clawed
	// them both. Kept apart, like a dodger, so the log can say whom it went through.
	TArray<FSpaceMMOShotTarget> Spared;
	TArray<int32> SparedIds;

	for (TActorIterator<ASpaceMMOCharacterPawn> It(World); It; ++It)
	{
		ASpaceMMOCharacterPawn* Other = *It;

		USpaceMMOCombatComponent* Combat =
			Other != nullptr && Other != Pawn ? Other->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;

		// Those a piercing shot has already gone through are not in its way again (task 232).
		if (Combat == nullptr || Combat->bDead || (bIdentifiedOnly && Combat->CharacterId == 0) || Through.Contains(Combat))
		{
			continue;
		}

		if (FVector::Distance(Other->GetSystemPosition().Kilometres, Muzzle) * 1000.0 > Range + 5.0)
		{
			continue;
		}

		const bool bUntouchable = Other->IsUntouchable();

		FSpaceMMOShotTarget Target;
		Target.Index = bUntouchable ? Dodgers.Num() : Combatants.Num();
		Target.FeetKilometres = Other->GetSystemPosition().Kilometres;
		Target.Up = Other->GetSurfaceNormal();
		Target.Forward = Other->GetActorForwardVector();
		Target.RadiusMetres = Other->GetCollisionRadiusCentimetres() / 100.0;
		Target.HeightMetres = Other->GetBodyHeightCentimetres() / 100.0;

		if (!MayHurt(*Combat, Muzzle))
		{
			Target.Index = Spared.Num();
			Spared.Add(Target);
			SparedIds.Add(Combat->CharacterId);

			continue;
		}

		if (bUntouchable)
		{
			Dodgers.Add(Target);
			DodgerIds.Add(Combat->CharacterId != 0 ? Combat->CharacterId : -1);

			continue;
		}

		Targets.Add(Target);
		Combatants.Add(Combat);
	}

	FSpaceMMOShotHit Hit;
	bool bMetSomebody = SpaceMMO::Shot::Resolve(Muzzle, Direction, Range, Targets, Hit);

	// A creature nearer than any person is what it meets (task 218): its body, from the front, as it has no other
	// zones yet. The weak point is 218's second piece.
	ASpaceMMOCreatureActor* Creature = nullptr;
	const double CreatureMetres = NearestCreature(Muzzle, Direction, Range, Creature, Through);
	const bool bCreature = CreatureMetres >= 0.0 && (!bMetSomebody || CreatureMetres < Hit.DistanceMetres);

	if (bCreature)
	{
		bMetSomebody = true;
		Hit = FSpaceMMOShotHit();
		Hit.DistanceMetres = CreatureMetres;
		Hit.PointKilometres = Muzzle + Direction * CreatureMetres / 1000.0;
		Hit.Zone = EBackendHitZone::Body;
		Hit.Facing = EBackendHitFacing::Front;
	}

	ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Air;
	FVector StoppedNormal = FVector::ZeroVector;

	const double Clear =
		ClearDistanceMetres(Muzzle, Direction, bMetSomebody ? Hit.DistanceMetres : Range, &StoppedBy, &StoppedNormal);
	const bool bLanded = bMetSomebody && Hit.DistanceMetres <= Clear + 0.01;

	Out.MuzzleKilometres = Muzzle;
	Out.EndKilometres = Muzzle + Direction * (bLanded ? Hit.DistanceMetres : Clear) / 1000.0;
	Out.bLanded = bLanded;
	Out.bMetSomebody = bMetSomebody;
	Out.ClearMetres = Clear;
	Out.EndedOn = bLanded ? ESpaceMMOBoltEnd::Somebody : StoppedBy;
	Out.EndNormal = bLanded ? -Direction : StoppedNormal;
	Out.Hit = Hit;
	Out.Target = bLanded && !bCreature ? Combatants[Hit.Index] : nullptr;
	Out.Creature = bLanded && bCreature ? Creature : nullptr;

	const int32 Dodged = SpaceMMO::Shot::DodgedBy(Muzzle, Direction, bLanded ? Hit.DistanceMetres : Clear, Dodgers);
	Out.DodgedByCharacterId = Dodged != INDEX_NONE ? DodgerIds[Dodged] : 0;

	const int32 SparedIndex = SpaceMMO::Shot::DodgedBy(Muzzle, Direction, bLanded ? Hit.DistanceMetres : Clear, Spared);
	Out.SparedCharacterId = SparedIndex != INDEX_NONE ? SparedIds[SparedIndex] : 0;

	return true;
}

const UObject* USpaceMMOCombatComponent::FTracedShot::Reached() const
{
	return Target != nullptr ? static_cast<const UObject*>(Target) : static_cast<const UObject*>(Creature);
}

bool USpaceMMOCombatComponent::TraceBeam(const FVector& AimPointKilometres, const bool bIdentifiedOnly, const int32 Pierces,
	TArray<FTracedShot>& Out) const
{
	TArray<const UObject*> Through;

	for (int32 Stretch = 0; Stretch <= Pierces; ++Stretch)
	{
		FTracedShot Traced;

		if (!TraceShot(AimPointKilometres, bIdentifiedOnly, Traced, Through))
		{
			break;
		}

		Out.Add(Traced);

		if (!Traced.bLanded || Traced.Reached() == nullptr)
		{
			break;
		}

		Through.Add(Traced.Reached());
	}

	return !Out.IsEmpty();
}

#if WITH_DEV_AUTOMATION_TESTS
TArray<const UObject*> USpaceMMOCombatComponent::ReachedForTest(const FVector& AimPointKilometres, const int32 Pierces) const
{
	TArray<FTracedShot> Stretches;
	TArray<const UObject*> Reached;

	TraceBeam(AimPointKilometres, false, Pierces, Stretches);

	for (const FTracedShot& Traced : Stretches)
	{
		if (Traced.bLanded && Traced.Reached() != nullptr)
		{
			Reached.Add(Traced.Reached() == Traced.Target ? static_cast<const UObject*>(Traced.Target->GetOwner()) : Traced.Reached());
		}
	}

	return Reached;
}

void USpaceMMOCombatComponent::ArmForTest(const int32 InCharacterId, const FString& InWeaponSkillKey,
	const int32 InWeaponDamage, const int32 Health, const FSpaceMMOHeavyRates& Heavy, const FSpaceMMOHeatRates& Heat)
{
	CharacterId = InCharacterId;
	DisplayName = FString::Printf(TEXT("Tester %d"), InCharacterId);
	WeaponSkillKey = InWeaponSkillKey;
	WeaponName = InWeaponSkillKey.IsEmpty() ? FString() : FString(TEXT("Test weapon"));
	WeaponDamage = InWeaponDamage;
	MaxHealth = Health;
	StoredHealth = Health;
	bHealthHeld = true;
	bDead = false;
	HeavyRates = Heavy;
	HeatRates = Heat;
}
#endif

bool USpaceMMOCombatComponent::MayHurt(const USpaceMMOCombatComponent& Other, const FVector& FromKilometres) const
{
	if (Faction == Other.Faction)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const USpaceMMOFightSubsystem* Fight = World != nullptr ? World->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr;
	const FSpaceMMOFactionSpace* Space = Fight != nullptr ? Fight->GetSpace() : nullptr;

	// Without the rules, anyone of the other side may be hurt as far as can be known, and stops the shot as before.
	if (Space == nullptr || !ServerDecidesHits())
	{
		return true;
	}

	return FSpaceMMOFight::MayHurt(AsFighter(), Other.AsFighter(), *Space, FSystemCoordinate(FromKilometres),
		Fight->LastAttack(Other.CharacterId, CharacterId), FDateTime::UtcNow());
}

void USpaceMMOCombatComponent::Fire(
	const FVector& AimPointKilometres, const int32 Shot, const double ArrivedSeconds, const FShotPower& Power)
{
	TArray<FTracedShot> Stretches;

	if (!TraceBeam(AimPointKilometres, true, Power.Pierces, Stretches))
	{
		return;
	}

	const FTracedShot& Last = Stretches.Last();

	// At what angle everyone else draws the rifle up (task 224); when is LastShotServerSeconds, set with the cooldown.
	if (const ASpaceMMOCharacterPawn* const Shooter = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		ShotAimPitchDegrees = static_cast<float>(SpaceMMO::Rifle::PitchDegrees(
			Last.EndKilometres - Last.MuzzleKilometres, Shooter->GetSurfaceNormal()));
	}

	// One bolt or beam, to wherever it ended, through anybody it pierced (task 232).
	TArray<FVector> Through;

	for (int32 Index = 0; Index + 1 < Stretches.Num(); ++Index)
	{
		Through.Add(Stretches[Index].EndKilometres);
	}

	MulticastBolt(Last.MuzzleKilometres, Last.EndKilometres, Last.EndedOn, Last.EndNormal, Shot,
		Power.Look(), Through);

	for (int32 Index = 0; Index < Stretches.Num(); ++Index)
	{
		FireStretch(Stretches[Index], Shot, ArrivedSeconds, Power, Index);
	}
}

void USpaceMMOCombatComponent::FireStretch(const FTracedShot& Traced, const int32 Shot, const double ArrivedSeconds,
	const FShotPower& Power, const int32 Index)
{
	// Named only for a shot that went through them, so the line is a dodge that saved somebody (task 195), or an
	// ally it may not hurt (218).
	FString Dodged = Traced.DodgedByCharacterId != 0
		? FString::Printf(TEXT("; it went through character %d, dodging and untouchable"), Traced.DodgedByCharacterId)
		: FString();

	if (Traced.SparedCharacterId != 0)
	{
		Dodged += FString::Printf(TEXT("; it went through character %d, whom it may not hurt"), Traced.SparedCharacterId);
	}

	// A pierced shot's later stretches say so (task 232), so a log can tell its second hit from another shot's first.
	if (Index > 0)
	{
		Dodged += FString::Printf(TEXT("; pierced through %d before"), Index);
	}

	if (!Traced.bLanded)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d fired shot %d; it stopped %.1f m out%s%s."),
			CharacterId, Shot, Traced.ClearMetres,
			Traced.bMetSomebody ? TEXT(", short of a target, against cover or ground") : TEXT(""),
			*Dodged);

		return;
	}

	if (Traced.Creature != nullptr)
	{
		if (HitCreature(Traced, Shot, Dodged, Power.WeaponDamage) && Index == 0)
		{
			AfterLanding(Traced, Shot, Power);
		}

		return;
	}

	const FSpaceMMOShotHit& Hit = Traced.Hit;
	USpaceMMOCombatComponent* TargetCombat = Traced.Target;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d hit character %d with shot %d, %s from the %s, %.1f m%s."),
		CharacterId, TargetCombat->CharacterId, Shot,
		*StaticEnum<EBackendHitZone>()->GetNameStringByValue(static_cast<int64>(Hit.Zone)),
		*StaticEnum<EBackendHitFacing>()->GetNameStringByValue(static_cast<int64>(Hit.Facing)),
		Hit.DistanceMetres,
		*Dodged);

	TWeakObjectPtr<USpaceMMOCombatComponent> WeakThis(this);
	TWeakObjectPtr<USpaceMMOCombatComponent> WeakTarget(TargetCombat);

	const EBackendHitZone Zone = Hit.Zone;
	const FVector Point = Hit.PointKilometres;
	const double AskedSeconds = FPlatformTime::Seconds();

	// Away from the shot, if this one kills (task 201): decided now, while the target stands where it was hit.
	const ESpaceMMOFall Fall = FallFrom(
		Hit.Facing,
		(Traced.EndKilometres - Traced.MuzzleKilometres).GetSafeNormal(),
		TargetCombat->GetOwner() != nullptr ? TargetCombat->GetOwner()->GetActorRightVector() : FVector::RightVector);

	if (ServerDecidesHits())
	{
		// After the hit: a mark is worth more from everyone who comes next, not from the beam that brought it.
		if (DecideHit(Traced, Shot, Fall, Power.WeaponDamage) && Index == 0)
		{
			AfterLanding(Traced, Shot, Power);
		}

		return;
	}

	// The API's own hit, until task 207 retires it, judges with the weapon's damage as it reads it: a heavy attack does
	// a basic one's there, pierces as here, and marks nobody (ADR-0019); nor does Vent shove anybody there, nor Disruptor
	// bolt stop or slow them.
	USpaceMMOBackendClient* const Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	Client->HitAsServer(
		CharacterId,
		TargetCombat->CharacterId,
		Hit.Zone,
		Hit.Facing,
		Traced.MuzzleKilometres,
		[WeakThis, WeakTarget, Zone, Point, Shot, ArrivedSeconds, AskedSeconds, Fall](const FBackendHitResult& Result)
		{
			USpaceMMOCombatComponent* Self = WeakThis.Get();
			USpaceMMOCombatComponent* Target = WeakTarget.Get();

			if (Self == nullptr)
			{
				return;
			}

			// The API's answer as this game thread sees it, so including the wait for the next server frame; and
			// from the shot arriving, which adds the trace (task 198).
			const double Answered = FPlatformTime::Seconds();

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d answered in %.0f ms, %.0f ms after it arrived."),
				Shot, (Answered - AskedSeconds) * 1000.0, (Answered - ArrivedSeconds) * 1000.0);

			if (!Result.bLanded)
			{
				UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: refused, %s."), *Result.Refusal);

				Self->ClientShotRefused(Result.Refusal, Shot);

				return;
			}

			const double Now = Self->ServerNowSeconds();

			// The shooter is in a fight too: their own health stops coming back for ten seconds.
			Self->MarkInCombat(Now, Self->GetHealth());

			if (Target != nullptr)
			{
				Target->MaxHealth = Result.TargetMaxHealth;
				Target->MarkInCombat(Now, Result.TargetHealth);

				if (Result.bKilled)
				{
					Target->Die(Self->DisplayName, Self->CharacterId, Fall);
				}
			}

			Self->ClientHitConfirmed(
				Result.Damage, Zone, Point, Result.bKilled, Target != nullptr ? Target->GetOwner() : nullptr, Shot);
		},
		[WeakThis](const FBackendFailure& Failure)
		{
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Combat: the hit could not be reported (%d): %s"),
				Failure.HttpStatus, *Failure.Message);
		});
}

bool USpaceMMOCombatComponent::DecideHit(
	const FTracedShot& Traced, const int32 Shot, const ESpaceMMOFall Fall, const int32 ShotWeaponDamage)
{
	USpaceMMOCombatComponent* Target = Traced.Target;
	UWorld* World = GetWorld();
	USpaceMMOFightSubsystem* Fight = World != nullptr ? World->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr;

	if (Target == nullptr || Fight == nullptr)
	{
		return false;
	}

	const FDateTime UtcNow = FDateTime::UtcNow();
	const FSystemCoordinate Position(Traced.MuzzleKilometres);

	// The shot's own weapon damage: a heavy attack's at its charge (task 232).
	FSpaceMMOFighter Shooter = AsFighter();
	Shooter.WeaponDamage = ShotWeaponDamage;

	const FSpaceMMOJudgedHit Judged = FSpaceMMOFight::Judge(
		Shooter,
		Target->AsFighter(),
		Fight->GetSpace(),
		Position,
		Traced.Hit.Zone,
		Traced.Hit.Facing,
		Fight->LastAttack(Target->CharacterId, CharacterId),
		UtcNow);

	if (!Judged.Landed())
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: refused here, %s."), *Judged.Refusal);

		ClientShotRefused(Judged.Refusal, Shot);

		return false;
	}

	// Applied before anything is said, as the API's transaction did: the next hit is judged on this one's health.
	const double Now = ServerNowSeconds();

	MarkInCombat(Now, GetHealth());
	Target->MarkInCombat(Now, Judged.TargetHealthAfter);

	FBackendFightReportHit Reported;
	Reported.AttackerCharacterId = CharacterId;
	Reported.TargetCharacterId = Target->CharacterId;
	Reported.WeaponSkillKey = WeaponSkillKey;
	Reported.Damage = Judged.Damage;
	Reported.bKilled = Judged.bKilled;
	Reported.At = UtcNow;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: decided here, %d damage, character %d left on %d/%d%s."),
		Judged.Damage, Target->CharacterId, Judged.TargetHealthAfter, Target->MaxHealth,
		Judged.bKilled ? TEXT(", killed") : TEXT(""));

	// A kill sends the report at once; what dying costs waits for the API to have the death (Die).
	Fight->NoteHit(Reported);

	if (Judged.bKilled)
	{
		Target->Die(DisplayName, CharacterId, Fall);
	}

	ClientHitConfirmed(Judged.Damage, Traced.Hit.Zone, Traced.Hit.PointKilometres, Judged.bKilled, Target->GetOwner(), Shot);

	return !Judged.bKilled;
}

double USpaceMMOCombatComponent::NearestCreature(const FVector& FromKilometres, const FVector& Direction,
	const double RangeMetres, ASpaceMMOCreatureActor*& OutCreature, const TArray<const UObject*>& Through) const
{
	OutCreature = nullptr;

	double Nearest = -1.0;

	for (TActorIterator<ASpaceMMOCreatureActor> It(GetWorld()); It; ++It)
	{
		if (Through.Contains(*It))
		{
			continue;
		}

		FVector Back;
		FVector Front;
		double Radius = 0.0;

		if (!It->ShotCapsule(Back, Front, Radius))
		{
			continue;
		}

		// Metres from the muzzle, which is where the capsule test's ray starts.
		const double Metres = SpaceMMO::Shot::RayMeetsCapsule(
			Direction, (Back - FromKilometres) * 1000.0, (Front - FromKilometres) * 1000.0, Radius);

		if (Metres >= 0.0 && Metres <= RangeMetres && (Nearest < 0.0 || Metres < Nearest))
		{
			Nearest = Metres;
			OutCreature = *It;
		}
	}

	return Nearest;
}

bool USpaceMMOCombatComponent::HitCreature(
	const FTracedShot& Traced, const int32 Shot, const FString& Through, const int32 ShotWeaponDamage)
{
	ASpaceMMOCreatureActor* const Creature = Traced.Creature;

	if (Creature == nullptr)
	{
		return false;
	}

	// The refusals a hit on a character starts with; who may fight whom is no question with a creature.
	const TCHAR* const Refusal = bDead ? TEXT("attacker_dead") : WeaponDamage <= 0 ? TEXT("no_weapon") : nullptr;

	if (Refusal != nullptr)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: refused here, %s."), Refusal);

		ClientShotRefused(Refusal, Shot);

		return false;
	}

	const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Creature);
	const int32 Damage = FSpaceMMOHits::Damage(ShotWeaponDamage, Traced.Hit.Zone, Traced.Hit.Facing,
		Effects != nullptr ? Effects->DamageTakenPercent() : FSpaceMMOHits::UnchangedTakenPercent);
	const FCreatureHitResult Result = Creature->TakeHit(*this, Damage);

	if (Result.Dealt <= 0)
	{
		return false;
	}

	MarkInCombat(ServerNowSeconds(), GetHealth());

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d hit %s with shot %d, %.1f m, for %d; left on %d/%d%s%s."),
		CharacterId, *Creature->GetDisplayName(), Shot, Traced.Hit.DistanceMetres, Result.Dealt, Result.HealthAfter,
		Creature->GetMaxHealth(), Result.bKilled ? TEXT(", killed") : TEXT(""), *Through);

	ClientHitConfirmed(Result.Dealt, Traced.Hit.Zone, Traced.Hit.PointKilometres, Result.bKilled, Creature, Shot);

	return !Result.bKilled;
}

void USpaceMMOCombatComponent::TakeCreatureHit(
	const FString& CreatureKey, const FString& CreatureName, const int32 Damage, const FVector& BlowDirection)
{
	if (GetOwner() == nullptr || !GetOwner()->HasAuthority() || bDead || CharacterId == 0 || Damage <= 0)
	{
		return;
	}

	const int32 After = FMath::Max(0, GetHealth() - Damage);

	MarkInCombat(ServerNowSeconds(), After);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: %s's blow takes %d from character %d, left on %d/%d%s."),
		*CreatureName, Damage, CharacterId, After, MaxHealth, After == 0 ? TEXT(", killed") : TEXT(""));

	if (After > 0)
	{
		return;
	}

	// On record with the fight, and costed once the API has it, as a killing hit's death is.
	if (USpaceMMOFightSubsystem* Fight = GetWorld() != nullptr ? GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr)
	{
		FBackendFightReportKilledByCreature Killed;
		Killed.CharacterId = CharacterId;
		Killed.CreatureKey = CreatureKey;
		Killed.At = FDateTime::UtcNow();

		Fight->NoteKilledByCreature(Killed);
	}

	const ASpaceMMOCharacterPawn* const Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());
	const FVector Up = Pawn != nullptr ? Pawn->GetSurfaceNormal() : GetOwner()->GetActorUpVector();

	Die(CreatureName, 0,
		FallFrom(SpaceMMO::Shot::FacingOf(GetOwner()->GetActorForwardVector(), Up, BlowDirection), BlowDirection,
			GetOwner()->GetActorRightVector()));
}

void USpaceMMOCombatComponent::Die(const FString& Killer, const int32 KillerCharacterId, const ESpaceMMOFall Fall)
{
	DeathFall = Fall;
	DeathVariant = static_cast<uint8>(FMath::RandRange(0, 255));
	bDead = true;

	// Back from the dead with the rifle where a fresh character keeps it, not drawn as it was when they fell.
	bDrawnByChoice = false;
	DrawChoiceServerSeconds = ServerNowSeconds();

	// A mark or a slow ends with them. Their cooldowns do not: dying is not a way to have an ability back.
	if (USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(GetOwner()))
	{
		Effects->ClearAfflictions();
	}

	ShowDeathOnBody();

	if (ASpaceMMOCharacterPawn* Fallen = Cast<ASpaceMMOCharacterPawn>(GetOwner()))
	{
		Fallen->SetMovementLocked(true);
	}

	ClientKilled(Killer);

	if (KillerCharacterId != 0)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d killed character %d."), KillerCharacterId, CharacterId);
	}
	else
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: %s killed character %d."),
			Killer.IsEmpty() ? TEXT("nobody") : *Killer, CharacterId);
	}

	UWorld* World = GetWorld();

	if (World == nullptr)
	{
		return;
	}

	// What dying costs (task 103), with the crate beside the body -- once the API has the death on record. Decided
	// here, that is when the report carrying the killing hit is answered (task 205); decided by the API, it is now.
	TWeakObjectPtr<USpaceMMOCombatComponent> WeakThis(this);

	const auto Cost = [WeakThis]()
	{
		USpaceMMOCombatComponent* Self = WeakThis.Get();
		USpaceMMOLootSubsystem* Loot =
			Self != nullptr && Self->GetWorld() != nullptr ? Self->GetWorld()->GetSubsystem<USpaceMMOLootSubsystem>() : nullptr;

		if (Loot != nullptr)
		{
			Loot->CostDeath(Self);
		}
	};

	USpaceMMOFightSubsystem* Fight = World->GetSubsystem<USpaceMMOFightSubsystem>();

	if (Fight != nullptr && Fight->IsDeathUnreported(CharacterId))
	{
		Fight->WhenDeathReported(CharacterId, Cost);

		return;
	}

	Cost();
}

void USpaceMMOCombatComponent::MulticastBolt_Implementation(const FVector StartKilometres, const FVector EndKilometres,
	const ESpaceMMOBoltEnd EndedOn, const FVector_NetQuantizeNormal EndNormal, const int32 Shot, const uint8 Look,
	const TArray<FVector>& ThroughKilometres)
{
	UWorld* World = GetWorld();

	// Nothing to draw on a server that draws nothing.
	if (World == nullptr || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// The shooter drew this one on the click (task 198). Its arrival is the round trip to the server and back,
	// which is worth the log line: it is the part of a shot's delay no other line measures.
	if (const APawn* Pawn = Cast<APawn>(GetOwner()); Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d came back from the server %.0f ms after the click."),
			Shot, MillisecondsSinceSent(Shot));

		return;
	}

	// Up, recoiling and flaring here as on the shooter's own machine, before the replicated time says so.
	if (HeldWeapon != nullptr)
	{
		HeldWeapon->Fired();
	}

	SpawnShotLook(StartKilometres, EndKilometres, EndedOn, EndNormal, Look, ThroughKilometres);
}

void USpaceMMOCombatComponent::ClientHitConfirmed_Implementation(
	const int32 Damage, const EBackendHitZone Zone, const FVector PointKilometres, const bool bKilled, AActor* Target,
	const int32 Shot)
{
	const UWorld* World = GetWorld();
	const double Now = World != nullptr ? World->GetRealTimeSeconds() : 0.0;

	FSpaceMMODealtHit Dealt;
	Dealt.Damage = Damage;
	Dealt.Zone = Zone;
	Dealt.PointKilometres = PointKilometres;
	Dealt.bKilled = bKilled;
	Dealt.ArrivedSeconds = Now;
	Dealt.Target = Target;
	Dealt.Shot = Shot;

	RecentHits.Add(Dealt);

	if (RecentHits.Num() > RecentHitLimit)
	{
		RecentHits.RemoveAt(0, RecentHits.Num() - RecentHitLimit);
	}

	LastHitSeconds = Now;
	bLastHitKilled = bKilled;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d hit for %d%s, %.0f ms after the click."),
		Shot, Damage, bKilled ? TEXT(", and killed") : TEXT(""), MillisecondsSinceSent(Shot));
}

void USpaceMMOCombatComponent::ClientShotRefused_Implementation(const FString& Refusal, const int32 Shot)
{
	// A refused shot added no heat there, so the guess that it did is dropped: the server's state did not change, and
	// an unchanged state is never sent again to correct it (task 232).
	PredictedHeat = HeatState;

	const FString Message = RefusalMessage(Refusal);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: shot %d refused, %s, %.0f ms after the click."),
		Shot, *Refusal, MillisecondsSinceSent(Shot));

	if (ASpaceMMOPlayerController* Controller = OwningController(); Controller != nullptr && !Message.IsEmpty())
	{
		Controller->ShowTransientMessage(Message, ESpaceMMOMessageTone::Warning);
	}
}

void USpaceMMOCombatComponent::ClientKilled_Implementation(const FString& Killer)
{
	KillerName = Killer;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: killed by %s."), *Killer);
}

void USpaceMMOCombatComponent::OnRep_HeatState()
{
	// The server's word replaces the guess, whatever the guess was.
	PredictedHeat = HeatState;
}

double USpaceMMOCombatComponent::HeatNow() const
{
	const bool bServer = GetOwner() != nullptr && GetOwner()->HasAuthority();

	return FSpaceMMOHeat::At(HeatRates, bServer ? HeatState : PredictedHeat, ServerNowSeconds());
}

bool USpaceMMOCombatComponent::IsOverheatedNow() const
{
	const bool bServer = GetOwner() != nullptr && GetOwner()->HasAuthority();

	return HeatRates.Heats() && FSpaceMMOHeat::IsOverheated(bServer ? HeatState : PredictedHeat, ServerNowSeconds());
}

void USpaceMMOCombatComponent::OnRep_Dead()
{
	if (!bDead)
	{
		KillerName.Reset();
	}

	ShowDeathOnBody();
}

void USpaceMMOCombatComponent::ShowDeathOnBody()
{
	const UWorld* World = GetWorld();
	ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());

	if (Pawn == nullptr || World == nullptr || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	if (!bDead)
	{
		Pawn->EndDeath();

		return;
	}

	// From when the fight ended: the fall, for anyone watching it happen; the body already down, for anyone
	// arriving later or signing in to find themselves dead.
	const double Since = LastCombatServerSeconds >= 0.0 ? ServerNowSeconds() - LastCombatServerSeconds : 3600.0;

	Pawn->ShowDeath(DeathFall, DeathVariant, Since);
}

ESpaceMMOFall USpaceMMOCombatComponent::FallFrom(
	const EBackendHitFacing Facing, const FVector& ShotDirection, const FVector& TargetRight)
{
	switch (Facing)
	{
	case EBackendHitFacing::Front:
		return ESpaceMMOFall::Backward;

	case EBackendHitFacing::Back:
		return ESpaceMMOFall::Forward;

	default:
		// Travelling toward their right is coming from their left, and pushes them right.
		return FVector::DotProduct(ShotDirection, TargetRight) > 0.0 ? ESpaceMMOFall::ToRight : ESpaceMMOFall::ToLeft;
	}
}

void USpaceMMOCombatComponent::OnRep_StoredHealth(const int32 Before)
{
	// Only on the character's own machine: the server's "hit ... with shot N" line, read against this one's time,
	// is how long the target waited to see it (task 198). Every change, not only falls: the stored value is health
	// as of the last fight, so a hit after regeneration can store more than before.
	const APawn* Pawn = Cast<APawn>(GetOwner());

	if (Pawn != nullptr && Pawn->IsLocallyControlled())
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: health %d of %d as of the last fight (was %d)."),
			StoredHealth, MaxHealth, Before);
	}
}

#if !UE_BUILD_SHIPPING
void USpaceMMOCombatComponent::ShowSampleForLook(const bool bAsDead)
{
	const ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(GetOwner());

	if (Pawn == nullptr)
	{
		return;
	}

	bLookSample = true;

	DisplayName = TEXT("Ayla1204");
	MaxHealth = 2000;
	StoredHealth = bAsDead ? 0 : 640;
	LastCombatServerSeconds = ServerNowSeconds();
	bDead = bAsDead;
	KillerName = bAsDead ? TEXT("Orenthal") : FString();
	WeaponName = TEXT("Laser Rifle");

	// Over this pawn's own head, which is in view in third person: the bar and the number need somebody to sit on.
	const FVector Up = Pawn->GetSurfaceNormal().GetSafeNormal();

	FSpaceMMODealtHit Sample;
	Sample.Damage = 99;
	Sample.Zone = EBackendHitZone::Head;
	Sample.PointKilometres = Pawn->GetSystemPosition().Kilometres + Up * 0.0017;
	Sample.Target = GetOwner();

	RecentHits.Reset();
	RecentHits.Add(Sample);
	bLastHitKilled = false;
}
#endif

// ------------------------------------------------------------------------------------------------
// Coming back

void USpaceMMOCombatComponent::RequestRespawn()
{
	if (bDead)
	{
		ServerRespawn();
	}
}

void USpaceMMOCombatComponent::ServerRespawn_Implementation()
{
	USpaceMMOBackendClient* Client = Backend();

	// Said, so a respawn that waits reads as waiting and not as a button that does nothing.
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d asks to respawn%s."), CharacterId,
		!bDead ? TEXT(", alive; ignored") : bRespawnPending ? TEXT(", already waiting") : TEXT(""));

	if (!bDead || bRespawnPending || Client == nullptr || CharacterId == 0)
	{
		return;
	}

	// Not before the API has the death (task 205): decided here, it is in a report that may not be answered yet, and
	// the API refuses to bring back somebody it does not know is dead. Costing starts once it is.
	USpaceMMOFightSubsystem* Fight = GetWorld() != nullptr ? GetWorld()->GetSubsystem<USpaceMMOFightSubsystem>() : nullptr;

	if (Fight != nullptr && Fight->IsDeathUnreported(CharacterId))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d's respawn waits for the API to have their death."), CharacterId);

		bRespawnPending = true;

		TWeakObjectPtr<USpaceMMOCombatComponent> WeakSelf(this);

		Fight->WhenDeathReported(CharacterId, [WeakSelf]()
		{
			if (USpaceMMOCombatComponent* Self = WeakSelf.Get())
			{
				Self->bRespawnPending = false;
				Self->ServerRespawn_Implementation();
			}
		});

		return;
	}

	// Not before the death is costed (task 103): the API would cost it itself, at the last recorded whereabouts,
	// with no crate put in the world and nothing on the panel.
	USpaceMMOLootSubsystem* Loot = GetWorld() != nullptr ? GetWorld()->GetSubsystem<USpaceMMOLootSubsystem>() : nullptr;

	if (Loot != nullptr && Loot->IsCosting(CharacterId))
	{
		bRespawnPending = true;

		TWeakObjectPtr<USpaceMMOCombatComponent> WeakSelf(this);

		Loot->WhenCosted(CharacterId, [WeakSelf]()
		{
			if (USpaceMMOCombatComponent* Self = WeakSelf.Get())
			{
				Self->bRespawnPending = false;
				Self->ServerRespawn_Implementation();
			}
		});

		return;
	}

	bRespawnPending = true;

	TWeakObjectPtr<USpaceMMOCombatComponent> WeakThis(this);

	Client->RespawnAsServer(
		CharacterId,
		[WeakThis](const FBackendRespawn& Respawn)
		{
			USpaceMMOCombatComponent* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			Self->bRespawnPending = false;

			ASpaceMMOCharacterPawn* Pawn = Cast<ASpaceMMOCharacterPawn>(Self->GetOwner());
			UWorld* World = Self->GetWorld();

			FString StationName = Respawn.StationKey;

			for (TActorIterator<ASpaceMMOStationActor> It(World); It; ++It)
			{
				if ((*It)->GetStation().Id != Respawn.StationId)
				{
					continue;
				}

				StationName = (*It)->GetStation().Name;

				FSystemCoordinate Ground;

				// Beside it on the ground, as a summoned ship is put down (task 153): twenty metres out, a metre up,
				// and let the ground take them the rest of the way.
				if (Pawn != nullptr && (*It)->GroundPositionBeside(0.02, 0.001, Ground))
				{
					Pawn->ResumeAt(Ground);
				}

				break;
			}

			Self->MaxHealth = Respawn.MaxHealth;
			Self->StoredHealth = Respawn.Health;
			Self->LastCombatServerSeconds = -1.0;
			Self->bDead = false;
			Self->ShowDeathOnBody();

			if (Pawn != nullptr)
			{
				Pawn->SetMovementLocked(false);
			}

			Self->ClientRespawned(StationName);

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: character %d came back at %s."), Self->CharacterId, *StationName);

			// A respawn costs any death the server never did, with its crate where they were last seen (task 103).
			if (USpaceMMOLootSubsystem* Crates = World != nullptr ? World->GetSubsystem<USpaceMMOLootSubsystem>() : nullptr)
			{
				Crates->SyncCrates();
			}
		},
		[WeakThis](const FBackendFailure& Failure)
		{
			if (USpaceMMOCombatComponent* Self = WeakThis.Get())
			{
				Self->bRespawnPending = false;
			}

			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Combat: respawn refused (%d): %s"), Failure.HttpStatus, *Failure.Message);
		});
}

void USpaceMMOCombatComponent::ClientRespawned_Implementation(const FString& StationName)
{
	KillerName.Reset();
	RecentHits.Reset();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Combat: back at %s."), *StationName);
}
