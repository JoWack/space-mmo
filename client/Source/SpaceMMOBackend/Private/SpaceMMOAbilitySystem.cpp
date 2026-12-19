#include "SpaceMMOAbilitySystem.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "Net/UnrealNetwork.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatRules.h"
#include "SpaceMMOHeat.h"
#include "SpaceMMOPinpointAbility.h"
#include "SpaceMMOVentAbility.h"

namespace SpaceMMO::AbilityTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Marked, "State.Marked", "Marked by Pinpoint: takes more damage from everyone.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CooldownPinpoint, "Cooldown.Rifle.Pinpoint", "Pinpoint was used lately.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(UsePinpoint, "Ability.Rifle.Pinpoint", "Asks for Pinpoint, with where it is aimed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(CooldownVent, "Cooldown.Rifle.Vent", "Vent was used lately.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(UseVent, "Ability.Rifle.Vent", "Asks for Vent.");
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

	/** What each active in the weapons' trees (data/weapons/) is here; none for one not built yet. */
	UClass* AbilityFor(const FString& NodeKey)
	{
		return NodeKey == TEXT("pinpoint") ? USpaceMMOPinpointAbility::StaticClass()
			: NodeKey == TEXT("vent") ? USpaceMMOVentAbility::StaticClass()
			: nullptr;
	}
}

int32 FSpaceMMOVent::Damage(const int32 WeaponDamage, const double Heat)
{
	const double Share = FMath::Clamp(Heat / FSpaceMMOHeatRates::Max, 0.0, 1.0);

	return FMath::Max(1, FMath::RoundToInt32(WeaponDamage * DamagePercent / 100.0 * Share));
}

double FSpaceMMOVent::Shove(const double Heat)
{
	return ShoveMetres * (LeastShove + (1.0 - LeastShove) * FMath::Clamp(Heat / FSpaceMMOHeatRates::Max, 0.0, 1.0));
}

double FSpaceMMOVent::MetresTo(const FVector& BlastKilometres, const FVector& FootKilometres,
	const FVector& TopKilometres, const double RadiusMetres)
{
	// About the blast, and in metres: a place in the system squared has no millimetres left.
	const FVector Foot = (FootKilometres - BlastKilometres) * 1000.0;
	const FVector Top = (TopKilometres - BlastKilometres) * 1000.0;

	return FMath::Max(0.0, FMath::ClosestPointOnSegment(FVector::ZeroVector, Foot, Top).Size() - RadiusMetres);
}

USpaceMMOPinpointCooldown::USpaceMMOPinpointCooldown()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(FSpaceMMOPinpoint::CooldownSeconds));

	UTargetTagsGameplayEffectComponent* const Tags = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("Tags"));
	GEComponents.Add(Tags);
	GiveTag(*Tags, SpaceMMO::AbilityTags::CooldownPinpoint);
}

USpaceMMOVentCooldown::USpaceMMOVentCooldown()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(FSpaceMMOVent::CooldownSeconds));

	UTargetTagsGameplayEffectComponent* const Tags = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("Tags"));
	GEComponents.Add(Tags);
	GiveTag(*Tags, SpaceMMO::AbilityTags::CooldownVent);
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

const TCHAR* USpaceMMOAbilitySystemComponent::SlotKey(const int32 Slot)
{
	static const TCHAR* const Keys[] = {TEXT("Q"), TEXT("R"), TEXT("F")};

	return Slot >= 0 && Slot < UE_ARRAY_COUNT(Keys) ? Keys[Slot] : TEXT("no key");
}

void USpaceMMOAbilitySystemComponent::SetCharacter(const int32 InCharacterId)
{
	if (!IsOwnerActorAuthoritative() || InCharacterId == CharacterId)
	{
		return;
	}

	if (CharacterId != 0)
	{
		SetEquipped({});
		RemoveActiveEffects(FGameplayEffectQuery());
		ClearMarks();

		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d's are put away; this player is character %d now."),
			CharacterId, InCharacterId);
	}

	CharacterId = InCharacterId;
}

void USpaceMMOAbilitySystemComponent::SetEquipped(const TArray<FString>& NodeKeys)
{
	if (!IsOwnerActorAuthoritative() || NodeKeys == Equipped)
	{
		return;
	}

	Equipped = NodeKeys;

	TMap<UClass*, int32> Wanted;

	for (int32 Slot = 0; Slot < NodeKeys.Num(); ++Slot)
	{
		if (UClass* const Ability = AbilityFor(NodeKeys[Slot]))
		{
			Wanted.Add(Ability, Slot);
		}
		else if (!NodeKeys[Slot].IsEmpty())
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d has %s on %s, which is not built yet."),
				CharacterId, *NodeKeys[Slot], SlotKey(Slot));
		}
	}

	TArray<FGameplayAbilitySpecHandle> Gone;

	for (FGameplayAbilitySpec& Spec : GetActivatableAbilities())
	{
		int32 Slot = INDEX_NONE;

		if (Spec.Ability == nullptr || !Wanted.RemoveAndCopyValue(Spec.Ability->GetClass(), Slot))
		{
			Gone.Add(Spec.Handle);
		}
		else if (Spec.InputID != Slot)
		{
			// The same one on another key: kept, so nothing it is in the middle of is cut short.
			Spec.InputID = Slot;
			MarkAbilitySpecDirty(Spec);
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d has %s on %s."), CharacterId, *NodeKeys[Slot], SlotKey(Slot));
		}
	}

	for (const FGameplayAbilitySpecHandle& Handle : Gone)
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d no longer has %s."), CharacterId,
			*GetNameSafe(FindAbilitySpecFromHandle(Handle)->Ability));
		ClearAbility(Handle);
	}

	for (const TPair<UClass*, int32>& New : Wanted)
	{
		GiveAbility(FGameplayAbilitySpec(New.Key, 1, New.Value));
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: character %d has %s on %s."), CharacterId, *NodeKeys[New.Value], SlotKey(New.Value));
	}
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
