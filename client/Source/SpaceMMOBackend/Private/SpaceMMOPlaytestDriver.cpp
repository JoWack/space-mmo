#include "SpaceMMOPlaytestDriver.h"

#include "Blueprint/UserWidget.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/Button.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/RichTextBlock.h"
#include "Components/TextBlock.h"
#include "Dom/JsonObject.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMODepositActor.h"
#include "SpaceMMODockingComponent.h"
#include "SpaceMMOLootCrateActor.h"
#include "SpaceMMOShipPawn.h"
#include "SpaceMMOStationActor.h"
#include "SpaceMMOWeaponTreeScreen.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWidget.h"

namespace
{
	/** Ten looks a second for a new command: quick beside anything a test waits for, and one file check each. */
	constexpr double PollSeconds = 0.1;

	/** How long a key is down when nobody says, as a person's tap is. */
	constexpr double TapSeconds = 0.1;

	struct FSeenTarget
	{
		AActor* Actor = nullptr;
		FString Kind;
		FString Key;
		FString Name;
	};

	FString CommandDirectory()
	{
		FString Directory;

		// Read to the next space: FParse::Value otherwise stops at a comma, and cuts a path short.
		FParse::Value(FCommandLine::Get(), TEXT("PlaytestDir="), Directory, false);

		return Directory.TrimQuotes();
	}

	FString ToJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Out));

		return Out;
	}

	/** Written beside and moved into place, so the other end never reads half an answer. */
	void WriteWhole(const FString& Path, const FString& Contents)
	{
		const FString Part = Path + TEXT(".part");

		if (FFileHelper::SaveStringToFile(Contents, *Part, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			IFileManager::Get().Move(*Path, *Part);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Triple(const FVector& Value)
	{
		return {
			MakeShared<FJsonValueNumber>(Value.X),
			MakeShared<FJsonValueNumber>(Value.Y),
			MakeShared<FJsonValueNumber>(Value.Z)};
	}

	/** A widget really on screen: it, and everything it sits in, up to a window. */
	bool IsShown(const TSharedPtr<SWidget>& Widget)
	{
		bool bInWindow = false;

		for (TSharedPtr<SWidget> At = Widget; At.IsValid(); At = At->GetParentWidget())
		{
			if (!At->GetVisibility().IsVisible())
			{
				return false;
			}

			bInWindow = At->Advanced_IsWindow();
		}

		return bInWindow && Widget->GetTickSpaceGeometry().GetLocalSize().X > 0.0;
	}

	/** The button a label sits on, and whether everything it sits in is enabled. */
	TSharedPtr<SWidget> ButtonUnder(const TSharedPtr<SWidget>& Widget, bool& bOutEnabled)
	{
		TSharedPtr<SWidget> Button;

		bOutEnabled = true;

		for (TSharedPtr<SWidget> At = Widget; At.IsValid(); At = At->GetParentWidget())
		{
			bOutEnabled = bOutEnabled && At->IsEnabled();

			// The nearest one: rows sit inside lists that may be buttons themselves.
			if (!Button.IsValid() && At->GetType() == FName(TEXT("SButton")))
			{
				Button = At;
			}
		}

		return Button;
	}

	struct FShownText
	{
		FString Text;
		FVector2D Centre = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;
		bool bButton = false;
		bool bEnabled = true;
	};

	/** Every word on the screen, top to bottom, with where it is: what a person would read. */
	TArray<FShownText> ShownTexts(const UWorld* World)
	{
		TArray<FShownText> Out;

		for (TObjectIterator<UWidget> It; It; ++It)
		{
			const UWidget* const Widget = *It;

			if (Widget->IsTemplate() || Widget->GetWorld() != World)
			{
				continue;
			}

			FString Words;

			if (const UTextBlock* const Block = Cast<UTextBlock>(Widget))
			{
				Words = Block->GetText().ToString();
			}
			else if (const URichTextBlock* const Rich = Cast<URichTextBlock>(Widget))
			{
				Words = Rich->GetText().ToString();
			}
			else if (const UEditableTextBox* const Box = Cast<UEditableTextBox>(Widget))
			{
				// Never what was typed into a password box: this goes into a file.
				Words = Box->GetIsPassword()
					? FString(TEXT("[password box]"))
					: FString::Printf(TEXT("[text box: %s]"), *Box->GetText().ToString());
			}
			// Painted, with no words of their own (task 231): a person goes by the picture.
			else if (const USpaceMMOTreeNodeWidget* const Node = Cast<USpaceMMOTreeNodeWidget>(Widget))
			{
				Words = Node->Spoken();
			}
			else if (const USpaceMMOAbilityKeyWidget* const Key = Cast<USpaceMMOAbilityKeyWidget>(Widget))
			{
				Words = Key->Spoken();
			}
			else
			{
				continue;
			}

			const TSharedPtr<SWidget> Drawn = Widget->GetCachedWidget();

			if (Words.IsEmpty() || !Drawn.IsValid() || !IsShown(Drawn))
			{
				continue;
			}

			FShownText Shown;
			Shown.Text = Words;

			const TSharedPtr<SWidget> Button = ButtonUnder(Drawn, Shown.bEnabled);
			const FGeometry& Place = (Button.IsValid() ? Button : Drawn)->GetTickSpaceGeometry();

			Shown.bButton = Button.IsValid();
			Shown.Centre = FVector2D(Place.GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
			Shown.Size = FVector2D(Place.GetAbsoluteSize());

			Out.Add(Shown);
		}

		Out.Sort([](const FShownText& A, const FShownText& B)
		{
			return FMath::IsNearlyEqual(A.Centre.Y, B.Centre.Y, 4.0) ? A.Centre.X < B.Centre.X : A.Centre.Y < B.Centre.Y;
		});

		return Out;
	}

	/** Where the game's own picture starts, so a point is the same number here and in a screenshot. */
	FVector2D PictureCorner(const UGameInstance* Instance)
	{
		const UGameViewportClient* const Client = Instance != nullptr ? Instance->GetGameViewportClient() : nullptr;
		const TSharedPtr<SViewport> Viewport = Client != nullptr ? Client->GetGameViewportWidget() : nullptr;

		return Viewport.IsValid() ? FVector2D(Viewport->GetTickSpaceGeometry().GetAbsolutePosition()) : FVector2D::ZeroVector;
	}

	TArray<FSeenTarget> Targets(UWorld* World, const APawn* Self)
	{
		TArray<FSeenTarget> Out;

		for (TActorIterator<ASpaceMMODepositActor> It(World); It; ++It)
		{
			Out.Add({*It, TEXT("deposit"), It->GetNode().Key, It->GetNode().ItemName});
		}

		for (TActorIterator<ASpaceMMOStationActor> It(World); It; ++It)
		{
			Out.Add({*It, TEXT("station"), It->GetStation().Key, It->GetStation().Name});
		}

		for (TActorIterator<ASpaceMMOShipPawn> It(World); It; ++It)
		{
			Out.Add({*It, TEXT("ship"), It->GetName(), FString()});
		}

		for (TActorIterator<ASpaceMMOLootCrateActor> It(World); It; ++It)
		{
			Out.Add({*It, TEXT("crate"), LexToString(It->GetContainerId()), It->GetDroppedBy()});
		}

		for (TActorIterator<ASpaceMMOCreatureActor> It(World); It; ++It)
		{
			Out.Add({*It, TEXT("creature"), It->GetKind(), It->GetClip()});
		}

		for (TActorIterator<ASpaceMMOCharacterPawn> It(World); It; ++It)
		{
			const USpaceMMOCombatComponent* const Combat = It->FindComponentByClass<USpaceMMOCombatComponent>();

			Out.Add({*It, TEXT("player"), It->GetName(), Combat != nullptr ? Combat->GetDisplayName() : FString()});
		}

		Out.RemoveAll([Self](const FSeenTarget& Target)
		{
			return Target.Actor == Self || Target.Actor->IsHidden();
		});

		if (Self != nullptr)
		{
			const FVector Here = Self->GetActorLocation();

			Out.Sort([&Here](const FSeenTarget& A, const FSeenTarget& B)
			{
				return FVector::DistSquared(A.Actor->GetActorLocation(), Here)
					< FVector::DistSquared(B.Actor->GetActorLocation(), Here);
			});
		}

		return Out;
	}

	/** The middle of what is drawn, which is what a person aims at; an actor's own location is its feet. */
	FVector MiddleOf(const AActor* Actor)
	{
		// Only what is drawn and has size (task 232): an editor build's camera frustum, hidden in game and 20 m across,
		// and an unarmed character's empty held weapon, left 54 m off where it was made, each count in the actor's
		// whole box -- whose middle was then 27 m from an unarmed body, and facing it looked at the sky.
		FBox Box(ForceInit);

		Actor->ForEachComponent<UPrimitiveComponent>(false, [&Box](const UPrimitiveComponent* Part)
		{
			if (Part->IsRegistered() && Part->IsVisible() && !Part->bHiddenInGame && Part->Bounds.BoxExtent.GetMax() > 1.0)
			{
				Box += Part->Bounds.GetBox();
			}
		});

		return Box.IsValid ? Box.GetCenter() : Actor->GetActorLocation();
	}

	FVector UpFor(const APawn* Pawn)
	{
		const ASpaceMMOCharacterPawn* const Character = Cast<ASpaceMMOCharacterPawn>(Pawn);

		return Character != nullptr ? Character->GetSurfaceNormal() : Pawn->GetActorUpVector();
	}
}

double FPlaytestSteering::TurnDegrees(const FVector& Forward, const FVector& Up, const FVector& Offset)
{
	const FVector Ahead = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	const FVector Toward = FVector::VectorPlaneProject(Offset, Up).GetSafeNormal();

	if (Ahead.IsZero() || Toward.IsZero())
	{
		return 0.0;
	}

	// Up x Ahead is the right hand, in Unreal's left-handed axes.
	return FMath::RadiansToDegrees(FMath::Atan2(Toward | (Up ^ Ahead), Toward | Ahead));
}

double FPlaytestSteering::RaiseDegrees(const FVector& Forward, const FVector& Up, const FVector& Offset)
{
	const auto Elevation = [&Up](const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Direction.GetSafeNormal() | Up, -1.0, 1.0)));
	};

	return Elevation(Offset) - Elevation(Forward);
}

bool USpaceMMOPlaytestDriver::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return !IsRunningDedicatedServer() && !CommandDirectory().IsEmpty() && Super::ShouldCreateSubsystem(Outer);
#endif
}

void USpaceMMOPlaytestDriver::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Directory = CommandDirectory();

	IFileManager::Get().MakeDirectory(*(Directory / TEXT("in")), true);
	IFileManager::Get().MakeDirectory(*(Directory / TEXT("out")), true);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Playtest: taking commands from %s."), *Directory);
}

void USpaceMMOPlaytestDriver::Deinitialize()
{
	Directory.Empty();

	Super::Deinitialize();
}

TStatId USpaceMMOPlaytestDriver::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USpaceMMOPlaytestDriver, STATGROUP_Tickables);
}

void USpaceMMOPlaytestDriver::Tick(const float DeltaSeconds)
{
	if (!Command.IsValid())
	{
		TakeCommand();
	}

	if (!Command.IsValid())
	{
		return;
	}

	if (Step(DeltaSeconds))
	{
		Answer();

		return;
	}

	++Frames;
}

void USpaceMMOPlaytestDriver::TakeCommand()
{
	const double Now = FPlatformTime::Seconds();

	if (Now < NextPollSeconds)
	{
		return;
	}

	NextPollSeconds = Now + PollSeconds;

	const FString Path = Directory / TEXT("in") / FString::Printf(TEXT("%06d.json"), NextCommand);

	FString Contents;

	if (!IFileManager::Get().FileExists(*Path) || !FFileHelper::LoadFileToString(Contents, *Path))
	{
		return;
	}

	Reply = MakeShared<FJsonObject>();
	StartedSeconds = Now;
	Frames = 0;
	bWalking = false;
	ShotPath.Empty();

	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents), Command) || !Command.IsValid())
	{
		// Answered rather than skipped: the other end is waiting on this number.
		Command = MakeShared<FJsonObject>();
		Fail(TEXT("that is not JSON"));
		Answer();
	}
}

void USpaceMMOPlaytestDriver::Answer()
{
	if (!Reply->HasField(TEXT("ok")))
	{
		Reply->SetBoolField(TEXT("ok"), true);
	}

	Reply->SetNumberField(TEXT("seconds"), Elapsed());

	WriteWhole(
		Directory / TEXT("out") / FString::Printf(TEXT("%06d.json"), NextCommand), ToJson(Reply.ToSharedRef()));

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Playtest: %d %s: %s."), NextCommand, *Text(TEXT("verb")),
		Reply->GetBoolField(TEXT("ok")) ? TEXT("done") : *Reply->GetStringField(TEXT("why")));

	Command.Reset();
	Reply.Reset();

	++NextCommand;
	NextPollSeconds = 0.0;
}

bool USpaceMMOPlaytestDriver::Fail(const FString& Why)
{
	Reply->SetBoolField(TEXT("ok"), false);
	Reply->SetStringField(TEXT("why"), Why);

	return true;
}

APlayerController* USpaceMMOPlaytestDriver::Controller() const
{
	return GetGameInstance()->GetFirstLocalPlayerController();
}

double USpaceMMOPlaytestDriver::Elapsed() const
{
	return FPlatformTime::Seconds() - StartedSeconds;
}

FString USpaceMMOPlaytestDriver::Text(const TCHAR* Field) const
{
	FString Value;

	Command->TryGetStringField(Field, Value);

	return Value;
}

double USpaceMMOPlaytestDriver::Number(const TCHAR* Field, const double Default) const
{
	double Value = Default;

	Command->TryGetNumberField(Field, Value);

	return Value;
}

bool USpaceMMOPlaytestDriver::Step(const double DeltaSeconds)
{
	const FString Verb = Text(TEXT("verb"));

	if (Verb == TEXT("state"))
	{
		return StepState();
	}

	if (Verb == TEXT("key"))
	{
		return StepKey();
	}

	if (Verb == TEXT("look"))
	{
		return StepLook();
	}

	if (Verb == TEXT("face"))
	{
		return StepGoto(DeltaSeconds, /* bWalk */ false);
	}

	if (Verb == TEXT("goto"))
	{
		return StepGoto(DeltaSeconds, /* bWalk */ true);
	}

	if (Verb == TEXT("click") || Verb == TEXT("drag") || Verb == TEXT("fire") || Verb == TEXT("wheel"))
	{
		return StepPointer();
	}

	if (Verb == TEXT("shot"))
	{
		return StepShot();
	}

	if (Verb == TEXT("wait"))
	{
		return Elapsed() >= Number(TEXT("seconds"), 1.0);
	}

	if (Verb == TEXT("type"))
	{
		for (const TCHAR Letter : Text(TEXT("text")))
		{
			FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
		}

		return true;
	}

	if (Verb == TEXT("console"))
	{
		APlayerController* const Player = Controller();

		if (Player == nullptr)
		{
			return Fail(TEXT("no player controller yet"));
		}

		Reply->SetStringField(TEXT("output"), Player->ConsoleCommand(Text(TEXT("command")), false));

		return true;
	}

	return Fail(FString::Printf(TEXT("no such verb as '%s'"), *Verb));
}

bool USpaceMMOPlaytestDriver::StepState()
{
	UWorld* const World = GetWorld();
	const APlayerController* const Player = Controller();
	APawn* const Pawn = Player != nullptr ? Player->GetPawn() : nullptr;

	Reply->SetBoolField(TEXT("on_server"), World != nullptr && World->GetNetMode() == NM_Client);
	Reply->SetBoolField(TEXT("cursor"), Player != nullptr && Player->bShowMouseCursor);

	const TSharedRef<FJsonObject> Me = MakeShared<FJsonObject>();

	if (Pawn == nullptr)
	{
		Me->SetStringField(TEXT("kind"), TEXT("none"));
	}
	else
	{
		Me->SetStringField(TEXT("class"), Pawn->GetClass()->GetName());

		if (const ASpaceMMOCharacterPawn* const Character = Cast<ASpaceMMOCharacterPawn>(Pawn))
		{
			Me->SetStringField(TEXT("kind"), TEXT("on foot"));
			Me->SetArrayField(TEXT("km"), Triple(Character->GetSystemPosition().Kilometres));
			Me->SetBoolField(TEXT("on_ground"), Character->IsOnGround());
			Me->SetNumberField(TEXT("speed_mps"), Character->GetGroundSpeedMetresPerSecond());
			Me->SetNumberField(TEXT("shoves"), Character->GetShovesStarted());
			Me->SetNumberField(TEXT("stamina"), Character->GetStamina());
			Me->SetNumberField(TEXT("stamina_max"), Character->GetStaminaMax());
			Me->SetBoolField(TEXT("locked"), Character->IsMovementLocked());
		}
		else if (const ASpaceMMOShipPawn* const Ship = Cast<ASpaceMMOShipPawn>(Pawn))
		{
			Me->SetStringField(TEXT("kind"), TEXT("ship"));
			Me->SetArrayField(TEXT("km"), Triple(Ship->GetSystemPosition().Kilometres));
			Me->SetNumberField(TEXT("speed_mps"), Ship->GetSpeedKilometresPerSecond() * 1000.0);
			Me->SetNumberField(TEXT("ground_altitude_m"), Ship->GetGroundAltitudeKilometres() * 1000.0);
		}

		if (const USpaceMMOCombatComponent* const Combat = Pawn->FindComponentByClass<USpaceMMOCombatComponent>())
		{
			Me->SetStringField(TEXT("name"), Combat->GetDisplayName());
			Me->SetNumberField(TEXT("health"), Combat->GetHealth());
			Me->SetNumberField(TEXT("health_max"), Combat->GetMaxHealth());
			Me->SetBoolField(TEXT("dead"), Combat->IsDead());
			Me->SetStringField(TEXT("weapon"), Combat->GetWeaponName());

			// Heat as this player's own screen has it (task 232): the server's last word and the shots since.
			Me->SetBoolField(TEXT("heats"), Combat->WeaponHeats());
			Me->SetNumberField(TEXT("heat"), Combat->HeatNow());
			Me->SetBoolField(TEXT("overheated"), Combat->IsOverheatedNow());
			Me->SetBoolField(TEXT("hasHeavy"), Combat->HasHeavyAttack());
			Me->SetNumberField(TEXT("charge"), Combat->ChargeNow());

			// Pinpoint (task 233): seconds until it can be used, negative for not having it; and of a mark on this player.
			Me->SetNumberField(TEXT("pinpoint"), Combat->PinpointCooldownSeconds());
			Me->SetNumberField(TEXT("heat_shown"), Combat->HeatShown());

			// What the ability bar has on Q, R and F (task 231).
			TArray<TSharedPtr<FJsonValue>> OnKeys;

			for (int32 Slot = 0; Slot < FBackendWeaponBuild::SlotCount; ++Slot)
			{
				const FSpaceMMOAbilityOnKey On = Combat->AbilityOn(Slot);
				const TSharedRef<FJsonObject> Key = MakeShared<FJsonObject>();
				Key->SetStringField(TEXT("node"), On.NodeKey);
				Key->SetBoolField(TEXT("granted"), On.bGranted);
				Key->SetNumberField(TEXT("left"), On.SecondsLeft);
				Key->SetNumberField(TEXT("cooldown"), On.CooldownSeconds);
				OnKeys.Add(MakeShared<FJsonValueObject>(Key));
			}

			Me->SetArrayField(TEXT("abilities"), OnKeys);

			if (const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Pawn))
			{
				Me->SetNumberField(TEXT("marked"), Effects->MarkSecondsLeft());
				Me->SetNumberField(TEXT("slowed"), Effects->SlowSecondsLeft());
			}
		}

		if (const USpaceMMODockingComponent* const Docking = Pawn->FindComponentByClass<USpaceMMODockingComponent>())
		{
			Me->SetNumberField(TEXT("docked_station"), Docking->GetDockedStationId());
		}
	}

	Reply->SetObjectField(TEXT("me"), Me);

	const FVector2D Corner = PictureCorner(GetGameInstance());

	TArray<TSharedPtr<FJsonValue>> Texts;

	for (const FShownText& Shown : ShownTexts(World))
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();

		Entry->SetStringField(TEXT("text"), Shown.Text);
		Entry->SetNumberField(TEXT("x"), FMath::RoundToInt(Shown.Centre.X - Corner.X));
		Entry->SetNumberField(TEXT("y"), FMath::RoundToInt(Shown.Centre.Y - Corner.Y));

		if (Shown.bButton)
		{
			Entry->SetBoolField(TEXT("button"), true);
			Entry->SetBoolField(TEXT("enabled"), Shown.bEnabled);
		}

		Texts.Add(MakeShared<FJsonValueObject>(Entry));
	}

	Reply->SetArrayField(TEXT("texts"), Texts);

	TArray<TSharedPtr<FJsonValue>> Near;

	if (Pawn != nullptr)
	{
		const FVector Up = UpFor(Pawn);

		for (const FSeenTarget& Target : Targets(World, Pawn))
		{
			if (Near.Num() >= 25)
			{
				break;
			}

			const FVector Offset = Target.Actor->GetActorLocation() - Pawn->GetActorLocation();
			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();

			Entry->SetStringField(TEXT("kind"), Target.Kind);
			Entry->SetStringField(TEXT("key"), Target.Key);
			Entry->SetStringField(TEXT("name"), Target.Name);
			Entry->SetNumberField(TEXT("metres"), FMath::RoundToInt(Offset.Size()) / 100.0);
			Entry->SetNumberField(TEXT("turn"),
				FMath::RoundToInt(FPlaytestSteering::TurnDegrees(Pawn->GetActorForwardVector(), Up, Offset)));

			Near.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	Reply->SetArrayField(TEXT("near"), Near);

	return true;
}

void USpaceMMOPlaytestDriver::SendKey(const FKey& Key, const bool bDown) const
{
	const uint32* KeyCode = nullptr;
	const uint32* CharCode = nullptr;

	FInputKeyManager::Get().GetCodesFromKey(Key, KeyCode, CharCode);

	const FKeyEvent Event(
		Key, FModifierKeysState(), /* UserIndex */ 0, /* bIsRepeat */ false,
		CharCode != nullptr ? *CharCode : 0, KeyCode != nullptr ? *KeyCode : 0);

	if (bDown)
	{
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
	}
	else
	{
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}
}

bool USpaceMMOPlaytestDriver::StepKey()
{
	const FString Name = Text(TEXT("key"));
	const FKey Key(*Name);

	if (!Key.IsValid())
	{
		return Fail(FString::Printf(TEXT("no such key as '%s'"), *Name));
	}

	const FString Edge = Text(TEXT("edge"));

	if (Frames == 0)
	{
		// A window nobody clicked has no keyboard. A menu that took focus for itself keeps it.
		if (!FSlateApplication::Get().GetUserFocusedWidget(0).IsValid())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}

		if (Edge != TEXT("up"))
		{
			SendKey(Key, true);
		}

		if (Edge == TEXT("up"))
		{
			SendKey(Key, false);
		}

		return !Edge.IsEmpty();
	}

	// Two frames at least, however short the tap: the press has to be seen before the release.
	if (Frames < 2 || Elapsed() < Number(TEXT("seconds"), TapSeconds))
	{
		return false;
	}

	SendKey(Key, false);

	return true;
}

void USpaceMMOPlaytestDriver::SendMouseAxis(const FKey& Axis, const double Units) const
{
	APlayerController* const Player = Controller();
	const ULocalPlayer* const Local = Player != nullptr ? Player->GetLocalPlayer() : nullptr;

	if (Local == nullptr || Local->ViewportClient == nullptr)
	{
		return;
	}

	Player->InputKey(FInputKeyEventArgs(
		Local->ViewportClient->Viewport, FInputDeviceId::CreateFromInternalId(0), Axis, static_cast<float>(Units),
		static_cast<float>(FApp::GetDeltaTime()), 1, 0));
}

bool USpaceMMOPlaytestDriver::StepLook()
{
	const APlayerController* const Player = Controller();

	if (Player == nullptr || Player->GetPawn() == nullptr)
	{
		return Fail(TEXT("no pawn to look with"));
	}

	SendMouseAxis(EKeys::MouseX, Number(TEXT("x"), 0.0));
	SendMouseAxis(EKeys::MouseY, Number(TEXT("y"), 0.0));

	return Elapsed() >= Number(TEXT("seconds"), 0.0);
}

AActor* USpaceMMOPlaytestDriver::FindTarget(const FString& Spec, FString& OutWhy) const
{
	const APlayerController* const Player = Controller();
	const APawn* const Pawn = Player != nullptr ? Player->GetPawn() : nullptr;

	FString Kind = Spec;
	FString Which;

	Spec.Split(TEXT(":"), &Kind, &Which);

	for (const FSeenTarget& Target : Targets(GetWorld(), Pawn))
	{
		if (Target.Kind == Kind
			&& (Which.IsEmpty() || Target.Key.Contains(Which) || Target.Name.Contains(Which)))
		{
			return Target.Actor;
		}
	}

	OutWhy = FString::Printf(TEXT("nothing in the world matches '%s'"), *Spec);

	return nullptr;
}

bool USpaceMMOPlaytestDriver::StepGoto(const double DeltaSeconds, const bool bWalk)
{
	const auto StopWalking = [this]()
	{
		if (bWalking)
		{
			SendKey(EKeys::W, false);
			SendKey(EKeys::LeftShift, false);

			bWalking = false;
		}
	};

	APlayerController* const Player = Controller();
	APawn* const Pawn = Player != nullptr ? Player->GetPawn() : nullptr;

	if (Cast<ASpaceMMOCharacterPawn>(Pawn) == nullptr)
	{
		StopWalking();

		return Fail(TEXT("not on foot"));
	}

	if (Player->bShowMouseCursor)
	{
		StopWalking();

		return Fail(TEXT("a screen is open and has the mouse"));
	}

	FString Why;
	const AActor* const Target = FindTarget(Text(TEXT("target")), Why);

	if (Target == nullptr)
	{
		StopWalking();

		return Fail(Why);
	}

	// Walking is toward its feet, by the body; aiming is at its middle, by the camera.
	const FVector Up = UpFor(Pawn);
	const FVector Forward = bWalk ? Pawn->GetActorForwardVector() : Player->PlayerCameraManager->GetActorForwardVector();
	const FVector From = bWalk ? Pawn->GetActorLocation() : Player->PlayerCameraManager->GetCameraLocation();
	const FVector Offset = (bWalk ? Target->GetActorLocation() : MiddleOf(Target)) - From;

	const double Metres = Offset.Size() / 100.0;
	const double Turn = FPlaytestSteering::TurnDegrees(Forward, Up, Offset);
	const double Raise = FPlaytestSteering::RaiseDegrees(Forward, Up, Offset);

	Reply->SetNumberField(TEXT("metres"), Metres);
	Reply->SetNumberField(TEXT("turn"), Turn);

	// What the aim is at, when it is not the body: any part of the target more than 3 m across, or centred more than
	// 3 m from it, is what pulled the middle away (task 232's beam playtest: the camera pitched to the sky).
	if (!bWalk && Frames == 0)
	{
		TArray<TSharedPtr<FJsonValue>> Odd;

		Target->ForEachComponent<UPrimitiveComponent>(false, [&](const UPrimitiveComponent* Part)
		{
			if (!Part->IsRegistered())
			{
				return;
			}

			const FBoxSphereBounds Bounds = Part->Bounds;
			const double Away = (Bounds.Origin - Target->GetActorLocation()).Size() / 100.0;

			if (Bounds.BoxExtent.GetMax() > 150.0 || Away > 3.0)
			{
				Odd.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s (%s): %.1f m across, centred %.1f m off"),
					*Part->GetName(), *Part->GetClass()->GetName(), Bounds.BoxExtent.GetMax() * 2.0 / 100.0, Away)));
			}
		});

		Reply->SetArrayField(TEXT("odd_parts"), Odd);
	}

	if (Frames == 0)
	{
		NearestMetres = Metres;
		NearestSeconds = 0.0;
	}

	if (Metres < NearestMetres - 0.25)
	{
		NearestMetres = Metres;
		NearestSeconds = Elapsed();
	}

	if (bWalk && Metres <= Number(TEXT("within"), 3.0))
	{
		StopWalking();

		return true;
	}

	if (!bWalk && FMath::Abs(Turn) < 0.6 && FMath::Abs(Raise) < 0.6)
	{
		return true;
	}

	if (Elapsed() > Number(TEXT("seconds"), bWalk ? 120.0 : 5.0))
	{
		StopWalking();

		return Fail(FString::Printf(TEXT("out of time, %.1f m and %.0f degrees off"), Metres, Turn));
	}

	if (bWalk && Elapsed() - NearestSeconds > 6.0)
	{
		StopWalking();

		return Fail(FString::Printf(TEXT("stuck %.1f m away: no nearer for six seconds"), Metres));
	}

	// A quarter of the error a frame: the mouse scaling of 0.07 and the pawn's 180 degrees a second, undone. Short of
	// the whole of it because the turn comes back a frame or two later.
	const double DegreesPerUnit = 0.07 * 180.0 * FMath::Max(DeltaSeconds, 1.0 / 120.0);

	SendMouseAxis(EKeys::MouseX, FMath::Clamp(0.25 * Turn / DegreesPerUnit, -150.0, 150.0));

	if (!bWalk)
	{
		SendMouseAxis(EKeys::MouseY, FMath::Clamp(0.25 * Raise / (0.07 * 1.5), -100.0, 100.0));
	}

	// Faced first, then walked: setting off at a right angle walks round the target instead of to it.
	if (bWalk && !bWalking && FMath::Abs(Turn) < 20.0)
	{
		SendKey(EKeys::W, true);

		bool bSprint = false;

		if (Command->TryGetBoolField(TEXT("sprint"), bSprint) && bSprint)
		{
			SendKey(EKeys::LeftShift, true);
		}

		bWalking = true;
	}

	return false;
}

bool USpaceMMOPlaytestDriver::FindPoint(const FString& Prefix, FVector2D& OutAbsolute, FString& OutWhy) const
{
	const FString Wanted = Text(*(Prefix + TEXT("text")));

	if (Wanted.IsEmpty())
	{
		double X = 0.0;
		double Y = 0.0;

		if (!Command->TryGetNumberField(Prefix + TEXT("x"), X) || !Command->TryGetNumberField(Prefix + TEXT("y"), Y))
		{
			OutWhy = TEXT("says neither what to point at nor where");

			return false;
		}

		OutAbsolute = PictureCorner(GetGameInstance()) + FVector2D(X, Y);

		return true;
	}

	TArray<FShownText> Matches = ShownTexts(GetWorld()).FilterByPredicate([&Wanted](const FShownText& Shown)
	{
		return Shown.Text.Contains(Wanted);
	});

	// The whole label before part of one, and a button before a caption: "Sell" is not "Sell orders".
	Matches.StableSort([&Wanted](const FShownText& A, const FShownText& B)
	{
		const auto Rank = [&Wanted](const FShownText& Shown)
		{
			return (Shown.Text.Equals(Wanted, ESearchCase::IgnoreCase) ? 0 : 2) + (Shown.bButton ? 0 : 1);
		};

		return Rank(A) < Rank(B);
	});

	const int32 Which = static_cast<int32>(Number(*(Prefix + TEXT("nth")), 1.0)) - 1;

	if (!Matches.IsValidIndex(Which))
	{
		OutWhy = FString::Printf(TEXT("'%s' is on the screen %d time(s)"), *Wanted, Matches.Num());

		return false;
	}

	OutAbsolute = Matches[Which].Centre;

	return true;
}

FPointerEvent USpaceMMOPlaytestDriver::PointerAt(const FVector2D& Where, const bool bHeld, const FKey& Button) const
{
	TSet<FKey> Held;

	if (bHeld)
	{
		Held.Add(Button);
	}

	return FPointerEvent(
		static_cast<uint32>(0), static_cast<uint32>(FSlateApplication::CursorPointerIndex), FVector2f(Where),
		FVector2f(Where), Held, Button, 0.0f, FModifierKeysState());
}

bool USpaceMMOPlaytestDriver::StepPointer()
{
	FSlateApplication& Slate = FSlateApplication::Get();

	const FString Verb = Text(TEXT("verb"));
	const FKey Button = Text(TEXT("button")) == TEXT("right") ? EKeys::RightMouseButton : EKeys::LeftMouseButton;

	// A press on one frame, its release some later one, as a hand is. "hold" is for a held shot.
	constexpr int32 PressFrame = 2;
	constexpr int32 DragFrames = 20;

	if (Frames == 0)
	{
		if (Verb == TEXT("fire") || Verb == TEXT("wheel"))
		{
			FVector2D Size = FVector2D::ZeroVector;

			if (const UGameViewportClient* const Client = GetGameInstance()->GetGameViewportClient())
			{
				Client->GetViewportSize(Size);
			}

			PointFrom = PictureCorner(GetGameInstance()) + Size * 0.5;
		}
		else
		{
			FString Why;

			if (!FindPoint(FString(), PointFrom, Why) || (Verb == TEXT("drag") && !FindPoint(TEXT("to_"), PointTo, Why)))
			{
				return Fail(Why);
			}
		}

		Slate.ProcessMouseMoveEvent(PointerAt(PointFrom, false, Button));

		return false;
	}

	if (Verb == TEXT("wheel"))
	{
		Slate.ProcessMouseWheelOrGestureEvent(
			FPointerEvent(static_cast<uint32>(0), static_cast<uint32>(FSlateApplication::CursorPointerIndex),
				FVector2f(PointFrom), FVector2f(PointFrom), TSet<FKey>(), EKeys::Invalid,
				static_cast<float>(Number(TEXT("notches"), 1.0)), FModifierKeysState()),
			nullptr);

		return true;
	}

	if (Frames == PressFrame)
	{
		// Over it again, in the same frame as the press: Slate synthesises a move from the real cursor every
		// tick, which is somewhere else on the desktop, and a button counts a click only if it is hovered when the
		// mouse comes up (SButton::OnMouseButtonUp). A checkbox asks only where the release is, which is why the
		// settings screen's box ticked while Apply and the death panel's Respawn never heard a click (task 223).
		Slate.ProcessMouseMoveEvent(PointerAt(PointFrom, false, Button));
		Slate.ProcessMouseButtonDownEvent(nullptr, PointerAt(PointFrom, true, Button));

		StartedSeconds = FPlatformTime::Seconds();
	}

	if (Verb == TEXT("drag") && Frames > PressFrame && Frames <= PressFrame + DragFrames)
	{
		const double Along = static_cast<double>(Frames - PressFrame) / DragFrames;

		Slate.ProcessMouseMoveEvent(PointerAt(FMath::Lerp(PointFrom, PointTo, Along), true, Button));

		return false;
	}

	if (Frames < PressFrame + 2 || Elapsed() < Number(TEXT("hold"), 0.0))
	{
		return false;
	}

	// Hovered at the release, for the same reason.
	Slate.ProcessMouseMoveEvent(PointerAt(Verb == TEXT("drag") ? PointTo : PointFrom, true, Button));
	Slate.ProcessMouseButtonUpEvent(PointerAt(Verb == TEXT("drag") ? PointTo : PointFrom, false, Button));

	const FVector2D Corner = PictureCorner(GetGameInstance());

	Reply->SetNumberField(TEXT("x"), PointFrom.X - Corner.X);
	Reply->SetNumberField(TEXT("y"), PointFrom.Y - Corner.Y);

	return true;
}

bool USpaceMMOPlaytestDriver::StepShot()
{
	if (Frames == 0)
	{
		FString Name = FPaths::MakeValidFileName(Text(TEXT("name")));

		if (Name.IsEmpty())
		{
			Name = FString::Printf(TEXT("%06d"), NextCommand);
		}

		ShotPath = FPaths::ConvertRelativePathToFull(Directory / TEXT("shots") / (Name + TEXT(".png")));

		// A picture from an earlier run answering for this one is the worst answer there is.
		IFileManager::Get().Delete(*ShotPath, false, true, true);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(ShotPath), true);

		// With the mouse over something, for what only shows then. Put there as Slate is about to draw: earlier in the frame
		// it reads the real cursor, which is somewhere else on the desktop.
		if (!Text(TEXT("text")).IsEmpty())
		{
			FString Why;

			if (!FindPoint(FString(), PointFrom, Why))
			{
				return Fail(Why);
			}

			HoverHandle = FSlateApplication::Get().OnPreTick().AddWeakLambda(this, [this](float)
			{
				FSlateApplication::Get().ProcessMouseMoveEvent(PointerAt(PointFrom, false, EKeys::LeftMouseButton));
			});
		}

		return false;
	}

	// A few frames on, so whatever the mouse brings up has been laid out.
	constexpr int32 AskFrame = 4;

	if (Frames < AskFrame)
	{
		return false;
	}

	if (Frames == AskFrame)
	{
		FScreenshotRequest::RequestScreenshot(ShotPath, /* bShowUI */ true, /* bAddFilenameSuffix */ false);

		return false;
	}

	if (IFileManager::Get().FileSize(*ShotPath) > 0)
	{
		StopHovering();

		Reply->SetStringField(TEXT("path"), ShotPath);

		return true;
	}

	if (Elapsed() > 20.0)
	{
		StopHovering();

		return Fail(TEXT("the picture never arrived"));
	}

	return false;
}

void USpaceMMOPlaytestDriver::StopHovering()
{
	if (HoverHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnPreTick().Remove(HoverHandle);
	}

	HoverHandle.Reset();
}
