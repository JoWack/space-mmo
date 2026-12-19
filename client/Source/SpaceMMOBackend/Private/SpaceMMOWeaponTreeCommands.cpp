#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatComponent.h"

/*
 * A weapon's points from the console (task 231 step 3), until the skill tree screen is built (step 4): what that screen's
 * Apply, its keys and its Reset will ask the API for, through the same functions. Every answer is logged, which the
 * console shows.
 *
 *   SpaceMMO.WeaponTree                     what there is, what is taken and what is on the keys
 *   SpaceMMO.WeaponTree.Take pinpoint vent  a point on each
 *   SpaceMMO.WeaponTree.Equip pinpoint - -  what Q, R and F do from now on, a dash for nothing
 *   SpaceMMO.WeaponTree.Reset               takes every point back; past the free levels, says the price and asks for it
 */
namespace
{
	/** The only weapon there is. The screen will have a tab each. */
	const TCHAR* const TreeWeapon = TEXT("laser_rifle");

	USpaceMMOBackendClient* ClientOf(const UWorld* World)
	{
		const UGameInstance* const Game = World != nullptr ? World->GetGameInstance() : nullptr;
		USpaceMMOBackendClient* const Client = Game != nullptr ? Game->GetSubsystem<USpaceMMOBackendClient>() : nullptr;

		if (Client == nullptr || Client->GetSelectedCharacterId() == 0)
		{
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Weapon tree: nobody is signed in here."));

			return nullptr;
		}

		return Client;
	}

	void Say(const FBackendWeaponBuild& Build)
	{
		TArray<FString> Keys;

		for (int32 Slot = 0; Slot < FBackendWeaponBuild::SlotCount; ++Slot)
		{
			const FString On = Build.Equipped.IsValidIndex(Slot) ? Build.Equipped[Slot] : FString();
			Keys.Add(FString::Printf(TEXT("%s %s"), USpaceMMOAbilitySystemComponent::SlotKey(Slot), On.IsEmpty() ? TEXT("nothing") : *On));
		}

		UE_LOG(LogSpaceMMOBackend, Display,
			TEXT("Weapon tree: %s level %d, %d of %d points left; taken: %s; on the keys: %s; a reset costs %lld credits."),
			*Build.Name, Build.Level, Build.Points - Build.Taken.Num(), Build.Points,
			Build.Taken.IsEmpty() ? TEXT("nothing") : *FString::Join(Build.Taken, TEXT(", ")),
			*FString::Join(Keys, TEXT(", ")), Build.ResetMinorUnits / 100);
	}

	void SayRefused(const FBackendFailure& Failure)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Weapon tree: refused, %s (%s)."), *Failure.Reason, *Failure.Message);
	}

	/** Says what changed, and has the game server read the abilities again: it grants them, this machine cannot. */
	TFunction<void(const FBackendWeaponBuild&)> ChangedIn(UWorld* World)
	{
		return [WeakWorld = TWeakObjectPtr<UWorld>(World)](const FBackendWeaponBuild& Build)
		{
			Say(Build);

			const APlayerController* const Controller = WeakWorld.IsValid() ? WeakWorld->GetFirstPlayerController() : nullptr;
			const APawn* const Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;

			// In a ship there is none to ask, and stepping out reads it anyway.
			if (USpaceMMOCombatComponent* const Combat =
				Pawn != nullptr ? Pawn->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr)
			{
				Combat->RequestLoadoutRefresh();
			}
		};
	}

	FAutoConsoleCommandWithWorldAndArgs GTreeCommand(
		TEXT("SpaceMMO.WeaponTree"),
		TEXT("Says your Laser Rifle's points, the nodes taken and the abilities on Q, R and F; and lists every node."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>&, UWorld* World)
			{
				if (USpaceMMOBackendClient* const Client = ClientOf(World))
				{
					Client->FetchWeaponBuild(Client->GetSelectedCharacterId(), TreeWeapon,
						[](const FBackendWeaponBuild& Build)
						{
							for (const FBackendWeaponNode& Node : Build.Nodes)
							{
								UE_LOG(LogSpaceMMOBackend, Display, TEXT("  %s%s: %s (%s). %s"),
									Build.Taken.Contains(Node.Key) ? TEXT("[taken] ") : TEXT(""), *Node.Key, *Node.Name, *Node.TreeName, *Node.Effect);
							}

							Say(Build);
						},
						&SayRefused);
				}
			}));

	FAutoConsoleCommandWithWorldAndArgs GTakeCommand(
		TEXT("SpaceMMO.WeaponTree.Take"),
		TEXT("Spends a Laser Rifle point on each node named, all or none: SpaceMMO.WeaponTree.Take pinpoint"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World)
			{
				if (USpaceMMOBackendClient* const Client = ClientOf(World))
				{
					Client->ApplyWeaponBuild(Client->GetSelectedCharacterId(), TreeWeapon, Args, {}, ChangedIn(World), &SayRefused);
				}
			}));

	FAutoConsoleCommandWithWorldAndArgs GEquipCommand(
		TEXT("SpaceMMO.WeaponTree.Equip"),
		TEXT("Puts abilities taken on Q, R and F, a dash for nothing: SpaceMMO.WeaponTree.Equip pinpoint - -"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World)
			{
				TArray<FString> Equipped;

				for (int32 Slot = 0; Slot < FBackendWeaponBuild::SlotCount; ++Slot)
				{
					Equipped.Add(Args.IsValidIndex(Slot) && Args[Slot] != TEXT("-") ? Args[Slot] : FString());
				}

				if (USpaceMMOBackendClient* const Client = ClientOf(World))
				{
					Client->ApplyWeaponBuild(Client->GetSelectedCharacterId(), TreeWeapon, {}, Equipped, ChangedIn(World), &SayRefused);
				}
			}));

	FAutoConsoleCommandWithWorldAndArgs GResetCommand(
		TEXT("SpaceMMO.WeaponTree.Reset"),
		TEXT("Takes every Laser Rifle point back. Past the free levels it costs credits, and wants the price said: SpaceMMO.WeaponTree.Reset 1000"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World)
			{
				if (USpaceMMOBackendClient* const Client = ClientOf(World))
				{
					const int64 Price = Args.Num() > 0 ? FCString::Atoi64(*Args[0]) * 100 : 0;

					// The API charges nobody a price they did not name, and its refusal says what it is.
					Client->ResetWeaponBuild(Client->GetSelectedCharacterId(), TreeWeapon, Price, ChangedIn(World), &SayRefused);
				}
			}));
}
