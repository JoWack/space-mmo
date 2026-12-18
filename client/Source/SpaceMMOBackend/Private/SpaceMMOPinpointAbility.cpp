#include "SpaceMMOPinpointAbility.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCombatComponent.h"

namespace
{
	USpaceMMOCombatComponent* CombatOf(const FGameplayAbilityActorInfo* ActorInfo)
	{
		const AActor* const Body = ActorInfo != nullptr ? ActorInfo->AvatarActor.Get() : nullptr;

		return Body != nullptr ? Body->FindComponentByClass<USpaceMMOCombatComponent>() : nullptr;
	}
}

bool FSpaceMMOAimTargetData::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	Ar << AimKilometres;
	Ar << Shot;

	bOutSuccess = !Ar.IsError();

	return true;
}

FGameplayEventData FSpaceMMOAimTargetData::Event(const FVector& AimKilometres, const int32 Shot)
{
	FSpaceMMOAimTargetData* const Aim = new FSpaceMMOAimTargetData();
	Aim->AimKilometres = AimKilometres;
	Aim->Shot = Shot;

	// The handle owns it from here.
	FGameplayEventData Event;
	Event.TargetData.Add(Aim);

	return Event;
}

const FSpaceMMOAimTargetData* FSpaceMMOAimTargetData::From(const FGameplayEventData* Event)
{
	const FGameplayAbilityTargetData* const Data = Event != nullptr ? Event->TargetData.Get(0) : nullptr;

	// Asked what it is before it is read as one: what arrives is the client's to choose.
	return Data != nullptr && Data->GetScriptStruct() == StaticStruct() ? static_cast<const FSpaceMMOAimTargetData*>(Data) : nullptr;
}

USpaceMMOPinpointAbility::USpaceMMOPinpointAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	CooldownGameplayEffectClass = USpaceMMOPinpointCooldown::StaticClass();
}

bool USpaceMMOPinpointAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	const USpaceMMOCombatComponent* const Combat = CombatOf(ActorInfo);

	return Combat != nullptr && Combat->MayUseFocusedAbility()
		&& Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void USpaceMMOPinpointAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	USpaceMMOCombatComponent* const Combat = CombatOf(ActorInfo);
	const FSpaceMMOAimTargetData* const Aim = FSpaceMMOAimTargetData::From(TriggerEventData);

	// Nothing without somewhere to aim: a press that came another way than the key's, or a client sending nonsense.
	if (Combat == nullptr || Aim == nullptr || Aim->AimKilometres.ContainsNaN() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Abilities: Pinpoint was asked for and came to nothing, %s."),
			Combat == nullptr ? TEXT("no body to use it") : Aim == nullptr ? TEXT("aimed nowhere") : TEXT("its aim or its cooldown refused"));

		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);

		return;
	}

	if (ActorInfo->IsLocallyControlled())
	{
		Combat->PinpointHere(Aim->AimKilometres, Aim->Shot);

		if (!ActorInfo->IsNetAuthority())
		{
			FPredictionKey Key = ActivationInfo.GetActivationPredictionKey();
			Key.NewRejectedDelegate().BindUObject(Combat, &USpaceMMOCombatComponent::PinpointRejected, Aim->Shot);
		}
	}

	if (ActorInfo->IsNetAuthority())
	{
		Combat->PinpointOnServer(Aim->AimKilometres, Aim->Shot);
	}

	// Over at once, on each machine by itself: there is nothing to hold, and nothing to tell the other.
	EndAbility(Handle, ActorInfo, ActivationInfo, false, false);
}
