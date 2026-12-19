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

	/** The same of Vent. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(CooldownVent);
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(UseVent);

	/** On somebody slowed by a Disruptor bolt: what is left of their speed is FSpaceMMODisruptor's. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Slowed);

	/** Disruptor bolt's cooldown, and what asks for it. */
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(CooldownDisruptor);
	SPACEMMOBACKEND_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(UseDisruptor);
}

/** Pinpoint's numbers (docs/weapons/laser-rifle.md). What a marked target takes is in FSpaceMMOHits, shared with C#. */
struct FSpaceMMOPinpoint
{
	static constexpr double CooldownSeconds = 12.0;
	static constexpr double MarkSeconds = 6.0;
};

/**
 * Vent's numbers and rules (task 231, docs/weapons/laser-rifle.md). The design page gives the cooldown; the rest are first
 * guesses, shown to Joe with the mock on 18 December. Pure, so the server's blast and its look agree.
 */
struct SPACEMMOBACKEND_API FSpaceMMOVent
{
	static constexpr double CooldownSeconds = 16.0;

	/** How near the blast has to be to somebody's body, whatever the heat. */
	static constexpr double ReachMetres = 5.0;

	/** From the press to the blast, while the shroud flares: what anyone near has to roll or back away in. */
	static constexpr double FlareSeconds = 0.25;

	/** Its damage at a hundred heat, in percent of a bolt's, and in proportion below. */
	static constexpr double DamagePercent = 200.0;

	/** How far it shoves at a hundred heat, and what share of that it still does with next to none. */
	static constexpr double ShoveMetres = 3.0;
	static constexpr double LeastShove = 0.35;

	/** With less heat than this there is nothing to let go, and the press does nothing: a blast worth no cooldown. */
	static constexpr double LeastHeat = 5.0;

	static int32 Damage(int32 WeaponDamage, double Heat);
	static double Shove(double Heat);

	/**
	 * Metres from the blast to the nearest of somebody's body: a capsule with its axis from Foot to Top, in system
	 * kilometres, and a radius in metres. Nothing for somebody standing in it.
	 */
	static double MetresTo(const FVector& BlastKilometres, const FVector& FootKilometres, const FVector& TopKilometres,
		double RadiusMetres);
};

/**
 * Disruptor bolt's numbers (task 231, docs/weapons/laser-rifle.md): the design page's. It hurts and heats as a plain bolt
 * does, which is the weapon's own, so only what it adds is here.
 */
struct FSpaceMMODisruptor
{
	static constexpr double CooldownSeconds = 15.0;
	static constexpr double SlowSeconds = 3.0;

	/** What a slow leaves of somebody's speed. */
	static constexpr double SlowedFactor = 0.7;
};

/** Pinpoint's cooldown: twelve seconds with its tag on whoever used it. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOPinpointCooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMOPinpointCooldown();
};

/** And Vent's, the same way. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOVentCooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMOVentCooldown();
};

/** And Disruptor bolt's. */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMODisruptorCooldown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMODisruptorCooldown();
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
 * Disruptor bolt's slow: three seconds with the Slowed tag on whoever it hit. GAS moves nobody (ADR-0019 point 4): the
 * server reads the tag into the walk model, or a creature's own speed. Two on one target do not add up, as two marks do
 * not; the later one lasts longer.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOSlowEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	USpaceMMOSlowEffect();
};

/**
 * Anyone's abilities and the effects on them: a player's, on their player state, and a creature's, on itself (ADR-0019).
 *
 * <strong>What it adds to GAS's own component is when a mark or a slow ends, for everyone to see.</strong> An effect's
 * time goes only to its owner (the Mixed and Minimal replication GAS recommends), and everyone else is told just that its
 * tag is on; the mark over somebody's head empties as it runs out, and the arcs over somebody slowed thin, on every
 * screen. So the server sends each one's end, by its own clock, as the combat component sends health and heat. The effect
 * stays the truth: the end is read off it.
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

	/** The key an equipped ability is on, by slot: Q, R, F. */
	static const TCHAR* SlotKey(int32 Slot);

	/**
	 * Server: whose abilities these are from now on. A connection can sign in as somebody else, and this outlives the
	 * body, so what the last one had -- abilities, cooldowns, a mark -- is taken off here and nowhere else.
	 */
	void SetCharacter(int32 InCharacterId);

	/**
	 * Server: gives the abilities equipped, one to a key in order, and takes away any other (task 231). By tree node key,
	 * empty for none, as the API sends them with the weapon. One whose ability is not built yet gives nothing and is
	 * logged. A cooldown is an effect and not the ability's own, so taking one off a key and putting it back does not
	 * reset it.
	 */
	void SetEquipped(const TArray<FString>& NodeKeys);

	/** Server: marks this one, by that one's doing, for FSpaceMMOPinpoint::MarkSeconds. */
	void Mark(UAbilitySystemComponent* By);

	/** Server: slows this one, by that one's doing, for FSpaceMMODisruptor::SlowSeconds. */
	void Slow(UAbilitySystemComponent* By);

	/** Server: takes off whatever others have put on them, marks and slows: they died. */
	void ClearAfflictions();

	/** Seconds of the longest mark left on this machine's account of the server's clock; nothing for none. */
	double MarkSecondsLeft() const { return SecondsUntil(MarkEndsServerSeconds); }

	/** The same of the longest slow. */
	double SlowSecondsLeft() const { return SecondsUntil(SlowEndsServerSeconds); }

	/** Server: what this one takes of every hit, in percent, for the hit rule. */
	int32 DamageTakenPercent() const;

	/** Server: what is left of their speed, one for all of it: the walk model's, or a creature's own. */
	double SpeedFactor() const;

private:
	/** Server: puts one of the effects that last a while on this one, by that one's doing, and moves its end out to match. */
	void Afflict(UAbilitySystemComponent* By, TSubclassOf<UGameplayEffect> Effect, double& EndsServerSeconds);

	/** Seconds until a time on the server's clock; nothing once past, or for a negative one. */
	double SecondsUntil(double ServerSeconds) const;

	double ServerNowSeconds() const;

	/** The body last said, kept to say each change once. */
	TWeakObjectPtr<AActor> SaidBody;

	/** Server: whose these are, and what was last equipped, to act only on a change. */
	int32 CharacterId = 0;
	TArray<FString> Equipped;

	/** The server's clock when the last mark ends; negative for none. */
	UPROPERTY(Replicated)
	double MarkEndsServerSeconds = -1.0;

	/** And when the last slow does. */
	UPROPERTY(Replicated)
	double SlowEndsServerSeconds = -1.0;
};
