#include "SpaceMMOPlayerState.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOCharacterPawn.h"

ASpaceMMOPlayerState::ASpaceMMOPlayerState()
{
	Abilities = CreateDefaultSubobject<USpaceMMOAbilitySystemComponent>(TEXT("Abilities"));
	Abilities->SetIsReplicated(true);

	// The owner gets its effects in full, for the ability bar; everyone else the tags and cues they need to draw.
	Abilities->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	// A player state is sent once a second by default, which would show a cooldown up to a second late. GAS's own advice
	// for a component living here, and Lyra's number; nothing is sent while nothing changes.
	SetNetUpdateFrequency(100.0f);
}

UAbilitySystemComponent* ASpaceMMOPlayerState::GetAbilitySystemComponent() const
{
	return Abilities;
}

void ASpaceMMOPlayerState::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	OnPawnSet.AddUniqueDynamic(this, &ASpaceMMOPlayerState::HandlePawnSet);

	Abilities->InitAbilityActorInfo(this, Cast<ASpaceMMOCharacterPawn>(GetPawn()));
}

void ASpaceMMOPlayerState::ClientInitialize(AController* Controller)
{
	Super::ClientInitialize(Controller);

	// Finds the controller up the owner chain, which is how GAS knows these are this machine's own player's.
	Abilities->RefreshAbilityActorInfo();
}

void ASpaceMMOPlayerState::HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn)
{
	ASpaceMMOCharacterPawn* const Walking = Cast<ASpaceMMOCharacterPawn>(NewPawn);

	// A body destroyed under its player is none already, but has still to be put down as none.
	const TWeakObjectPtr<AActor>& Body = Abilities->AbilityActorInfo->AvatarActor;

	if (Walking != nullptr ? Body.Get() == Walking : Body.IsExplicitlyNull())
	{
		return;
	}

	// Whatever the old body was in the middle of ends with it; its cooldowns and effects do not.
	Abilities->CancelAllAbilities();
	Abilities->RemoveAllGameplayCues();
	Abilities->SetAvatarActor(Walking);
}
