#include "SpaceMMOAbilitySystem.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "Net/UnrealNetwork.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatRules.h"

namespace SpaceMMO::AbilityTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Marked, "State.Marked", "Marked by Pinpoint: takes more damage from everyone.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CooldownPinpoint, "Cooldown.Rifle.Pinpoint", "Pinpoint was used lately.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(UsePinpoint, "Ability.Rifle.Pinpoint", "Asks for Pinpoint, with where it is aimed.");
}

namespace
{
	/** The part of an effect that puts a tag on whoever it is on, made as a default subobject of the effect. */
	void GiveTag(UTargetTagsGameplayEffectComponent& Part, const FGameplayTag& Tag)
	{
		FInheritedTagContainer Tags;
		Tags.Added.AddTag(Tag);
		Part.SetAndApplyTargetTagChanges(Tags);
	}
}

USpaceMMOPinpointCooldown::USpaceMMOPinpointCooldown()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(FSpaceMMOPinpoint::CooldownSeconds));

	UTargetTagsGameplayEffectComponent* const Tags = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("Tags"));
	GEComponents.Add(Tags);
	GiveTag(*Tags, SpaceMMO::AbilityTags::CooldownPinpoint);
}

USpaceMMOMarkEffect::USpaceMMOMarkEffect()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(FSpaceMMOPinpoint::MarkSeconds));

	UTargetTagsGameplayEffectComponent* const Tags = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("Tags"));
	GEComponents.Add(Tags);
	GiveTag(*Tags, SpaceMMO::AbilityTags::Marked);
}

USpaceMMOAbilitySystemComponent* USpaceMMOAbilitySystemComponent::Of(const AActor* Actor)
{
	if (Actor == nullptr)
	{
		return nullptr;
	}

	if (const APawn* const Pawn = Cast<APawn>(Actor))
	{
		Actor = Pawn->GetPlayerState();
	}

	return Actor != nullptr ? Actor->FindComponentByClass<USpaceMMOAbilitySystemComponent>() : nullptr;
}

void USpaceMMOAbilitySystemComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USpaceMMOAbilitySystemComponent, MarkEndsServerSeconds);
}

void USpaceMMOAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
	Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);

	// A player's only: a creature is its own body, for good. GAS starts every component with its owner for a body.
	if (!InOwnerActor || !InOwnerActor->IsA<APlayerState>() || InAvatarActor == InOwnerActor)
	{
		return;
	}

	// None is news only after a body, which by now may be destroyed and not merely left.
	if (InAvatarActor != nullptr ? SaidBody.Get() == InAvatarActor : SaidBody.IsExplicitlyNull())
	{
		return;
	}

	SaidBody = InAvatarActor;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: %s's body is %s."), *InOwnerActor->GetName(),
		InAvatarActor != nullptr ? *InAvatarActor->GetName() : TEXT("none, not on foot"));
}

double USpaceMMOAbilitySystemComponent::ServerNowSeconds() const
{
	const UWorld* const World = GetWorld();
	const AGameStateBase* const GameState = World != nullptr ? World->GetGameState() : nullptr;

	return GameState != nullptr ? GameState->GetServerWorldTimeSeconds() : World != nullptr ? World->GetTimeSeconds() : 0.0;
}

void USpaceMMOAbilitySystemComponent::Mark(UAbilitySystemComponent* By)
{
	if (!IsOwnerActorAuthoritative())
	{
		return;
	}

	// By the shooter's hand, so the effect knows whose it is, as GAS keeps it: an upgrade will ask (Exposed is for the
	// shooter's allies alone).
	UAbilitySystemComponent* const From = By != nullptr ? By : this;
	const FGameplayEffectSpecHandle Spec =
		From->MakeOutgoingSpec(USpaceMMOMarkEffect::StaticClass(), 1.0f, From->MakeEffectContext());

	if (!Spec.IsValid())
	{
		return;
	}

	const FActiveGameplayEffectHandle Handle = From->ApplyGameplayEffectSpecToTarget(*Spec.Data, this);

	if (const FActiveGameplayEffect* const Effect = GetActiveGameplayEffect(Handle))
	{
		MarkEndsServerSeconds = FMath::Max(MarkEndsServerSeconds, ServerNowSeconds() + Effect->GetDuration());
	}
}

void USpaceMMOAbilitySystemComponent::ClearMarks()
{
	if (IsOwnerActorAuthoritative())
	{
		RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(SpaceMMO::AbilityTags::Marked));
		MarkEndsServerSeconds = -1.0;
	}
}

double USpaceMMOAbilitySystemComponent::MarkSecondsLeft() const
{
	return MarkEndsServerSeconds < 0.0 ? 0.0 : FMath::Max(0.0, MarkEndsServerSeconds - ServerNowSeconds());
}

int32 USpaceMMOAbilitySystemComponent::DamageTakenPercent() const
{
	return HasMatchingGameplayTag(SpaceMMO::AbilityTags::Marked) ? FSpaceMMOHits::MarkedTakenPercent : FSpaceMMOHits::UnchangedTakenPercent;
}
