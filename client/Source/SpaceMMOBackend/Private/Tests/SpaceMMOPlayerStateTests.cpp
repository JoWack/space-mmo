#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCoordinates.h"
#include "SpaceMMOGameMode.h"
#include "SpaceMMOPlayerState.h"
#include "SpaceMMOShipPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 233, step 1: a player's abilities live on their player state, so boarding a ship -- which destroys the character
 * pawn -- neither resets a cooldown nor leaves a pilot able to use them. Boarded and stepped out of through the game's
 * own functions, since the pawn's destruction in the middle of them is the whole reason for the arrangement.
 */
namespace
{
	struct FScopedPlayerStateWorld
	{
		UWorld* World = nullptr;

		FScopedPlayerStateWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOPlayerStateTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FScopedPlayerStateWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOAbilitiesSurviveBoardingTest,
	"SpaceMMO.Abilities.TheySurviveBoardingAShip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOAbilitiesSurviveBoardingTest::RunTest(const FString& Parameters)
{
	FScopedPlayerStateWorld Scope;

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APlayerController* const Controller = Scope.World->SpawnActor<APlayerController>(Spawn);
	Spawn.Owner = Controller;
	ASpaceMMOPlayerState* const Player = Scope.World->SpawnActor<ASpaceMMOPlayerState>(Spawn);
	Spawn.Owner = nullptr;
	ASpaceMMOCharacterPawn* const Character = Scope.World->SpawnActor<ASpaceMMOCharacterPawn>(Spawn);
	ASpaceMMOShipPawn* const Ship = Scope.World->SpawnActor<ASpaceMMOShipPawn>(Spawn);

	if (!TestNotNull(TEXT("Controller"), Controller) || !TestNotNull(TEXT("Player state"), Player)
		|| !TestNotNull(TEXT("Character"), Character) || !TestNotNull(TEXT("Ship"), Ship))
	{
		return false;
	}

	// As AController::InitPlayerState does it; a test world has no game mode for it to ask.
	Controller->PlayerState = Player;

	UAbilitySystemComponent* const Abilities = Player->GetAbilitySystemComponent();

	if (!TestNotNull(TEXT("It has its ability system"), Abilities))
	{
		return false;
	}

	const FVector Here(5000.0, 0.0, 0.0);
	Character->SetSystemPosition(FSystemCoordinate(Here));
	Ship->SetSystemPosition(FSystemCoordinate(Here + FVector(0.0, 0.005, 0.0)));

	TestNull(TEXT("Nobody's body yet"), Abilities->GetAvatarActor());

	Controller->Possess(Character);
	TestEqual(TEXT("On foot, the character is the body"), Abilities->GetAvatarActor(), static_cast<AActor*>(Character));
	TestEqual(TEXT("The player state owns it"), Abilities->GetOwnerActor(), static_cast<AActor*>(Player));
	TestTrue(TEXT("And it knows its player's controller"), Abilities->AbilityActorInfo->PlayerController.Get() == Controller);

	const FGameplayAbilitySpecHandle Handle =
		Abilities->GiveAbility(FGameplayAbilitySpec(UGameplayAbility::StaticClass(), 1));
	const FGameplayAbilitySpec* const Given = Abilities->FindAbilitySpecFromHandle(Handle);

	if (!TestNotNull(TEXT("An ability is given"), Given))
	{
		return false;
	}

	const auto CanUse = [Abilities, Handle]()
	{
		const FGameplayAbilitySpec* const Spec = Abilities->FindAbilitySpecFromHandle(Handle);

		return Spec != nullptr && Spec->Ability->CanActivateAbility(Handle, Abilities->AbilityActorInfo.Get());
	};

	TestTrue(TEXT("On foot it can be used"), CanUse());

	// A cooldown's shape: twelve seconds, as Pinpoint's will be.
	UGameplayEffect* const Cooldown = NewObject<UGameplayEffect>(GetTransientPackage(), TEXT("TestCooldown"));
	Cooldown->DurationPolicy = EGameplayEffectDurationType::HasDuration;
	Cooldown->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(12.0f));

	const FActiveGameplayEffectHandle Running =
		Abilities->ApplyGameplayEffectToSelf(Cooldown, 1.0f, Abilities->MakeEffectContext());
	TestTrue(TEXT("A twelve second effect is on"), Running.IsValid() && Abilities->GetActiveGameplayEffect(Running) != nullptr);

	TWeakObjectPtr<ASpaceMMOCharacterPawn> Left = Character;
	Character->RequestEmbark();

	TestTrue(TEXT("They are in the ship"), Controller->GetPawn() == Ship);
	TestTrue(TEXT("The character they left is gone"), !Left.IsValid() || Left->IsActorBeingDestroyed());
	TestNull(TEXT("Flying, there is no body"), Abilities->GetAvatarActor());
	TestFalse(TEXT("So the ability cannot be used"), CanUse());
	TestNotNull(TEXT("The effect is still on"), Abilities->GetActiveGameplayEffect(Running));

	ASpaceMMOCharacterPawn* const Out = Ship->StepPilotOut(FSystemCoordinate(Here), FQuat::Identity);

	TestTrue(TEXT("They step out as a new character"), Out != nullptr && Out != Left.Get());
	TestEqual(TEXT("Which is the body now"), Abilities->GetAvatarActor(), static_cast<AActor*>(Out));
	TestTrue(TEXT("The ability can be used again"), CanUse());

	const FActiveGameplayEffect* const Still = Abilities->GetActiveGameplayEffect(Running);

	if (TestNotNull(TEXT("And the same effect is still on"), Still))
	{
		TestEqual(TEXT("With its twelve seconds, not begun again or cut short"), Still->GetDuration(), 12.0f);
	}

	return true;
}

/*
 * The class is found by its path, so a renamed class or module compiles and leaves every player without abilities.
 * Asked of the game mode after the engine's own InitGame, as a server runs it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOAbilitiesGameModeTest,
	"SpaceMMO.Abilities.TheGameModeGivesPlayersThem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOAbilitiesGameModeTest::RunTest(const FString& Parameters)
{
	FScopedPlayerStateWorld Scope;

	ASpaceMMOGameMode* const Mode = Scope.World->SpawnActor<ASpaceMMOGameMode>();

	if (!TestNotNull(TEXT("Game mode"), Mode))
	{
		return false;
	}

	FString Error;
	Mode->InitGame(TEXT("Test"), FString(), Error);

	TestEqual(TEXT("Its players get the state that holds abilities"), Mode->PlayerStateClass.Get(),
		ASpaceMMOPlayerState::StaticClass());

	return true;
}

#endif
