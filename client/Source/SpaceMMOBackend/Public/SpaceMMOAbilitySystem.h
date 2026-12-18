#pragma once

#include "AbilitySystemComponent.h"
#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "NativeGameplayTags.h"

#include "SpaceMMOAbilitySystem.generated.h"

/** The tags abilities and their effects are known by (ADR-0019). */
namespace SpaceMMO::AbilityTags
{
	/** On somebody marked by Pinpoint: they take more damage from everyone. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Marked);

	/** Pinpoint used lately: it cannot be used again while this is on its owner. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(CooldownPinpoint);

	/** What asks for Pinpoint, with where it is aimed. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(UsePinpoint);
}

/** Pinpoint's numbers (docs/weapons/laser-rifle.md). What a marked target takes is in FSpaceMMOHits, shared with C#. */
struct FSpaceMMOPinpoint
{
	static constexpr double CooldownSeconds = 12.0;
	static constexpr double MarkSeconds = 6.0;
};

/** Pinpoint's cooldown: twelve seconds with its tag on whoever used it. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOPinpointCooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMOPinpointCooldown();
};

/**
 * Pinpoint's mark: six seconds with the Marked tag on whoever it hit. What the tag is worth is the hit rule's (ADR-0019
 * point 4), read where every hit is judged. Two shooters' marks on one target do not add up: the tag is on or it is not.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOMarkEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMOMarkEffect();
};

/**
 * Anyone's abilities and the effects on them: a player's, on their player state, and a creature's, on itself (ADR-0019).
 *
 * <strong>What it adds to GAS's own component is when a mark ends, for everyone to see.</strong> An effect's time goes
 * only to its owner (the Mixed and Minimal replication GAS recommends), and everyone else is told just that its tag is
 * on; the mark over somebody's head empties as it runs out, on every screen. So the server sends its end, by its own
 * clock, as the combat component sends health and heat. The effect stays the truth: the end is read off it.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	/**
	 * An actor's: its own if it has one, as a creature does, or its player's if it is a pawn somebody plays. Null for a
	 * pawn whose player state has not arrived yet, and for anything else.
	 */
	static USpaceMMOAbilitySystemComponent* Of(const AActor* Actor);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Says whenever a player's body changes, by whichever way it did: possession here, or GAS's own replication of it,
	 * which on a client usually comes first (the boarding playtest, 18 December: the clients had it right and said
	 * nothing).
	 */
	virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;

	/** Server: marks this one, by that one's doing, for FSpaceMMOPinpoint::MarkSeconds. */
	void Mark(UAbilitySystemComponent* By);

	/** Server: takes every mark off: they died. */
	void ClearMarks();

	/** Seconds of the longest mark left on this machine's account of the server's clock; nothing for none. */
	double MarkSecondsLeft() const;

	/** Server: what this one takes of every hit, in percent, for the hit rule. */
	int32 DamageTakenPercent() const;

private:
	double ServerNowSeconds() const;

	/** The body last said, kept to say each change once. */
	TWeakObjectPtr<AActor> SaidBody;

	/** The server's clock when the last mark ends; negative for none. */
	UPROPERTY(Replicated)
	double MarkEndsServerSeconds = -1.0;
};
