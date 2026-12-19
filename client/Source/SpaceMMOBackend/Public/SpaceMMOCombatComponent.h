#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOShot.h"

#include "SpaceMMOCombatComponent.generated.h"

/** One of your hits, as your screen shows it: a number where it landed, for a moment (task 194). */
USTRUCT(BlueprintType)
struct SPACEMMOBACKEND_API FSpaceMMODealtHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Combat")
	int32 Damage = 0;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Combat")
	EBackendHitZone Zone = EBackendHitZone::Body;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Combat")
	FVector PointKilometres = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "SpaceMMO|Combat")
	bool bKilled = false;

	/** This machine's clock when it arrived, for fading it out. */
	double ArrivedSeconds = 0.0;

	/** Whom it hit, for their bar over their head. */
	TWeakObjectPtr<AActor> Target;

	/** The shot it was, and whether that interrupted something they were doing (task 231), which is said with it. */
	int32 Shot = 0;
	bool bInterrupted = false;
};

/** What a Disruptor bolt stopped somebody doing (task 231). */
UENUM()
enum class ESpaceMMOInterrupted : uint8
{
	/** Nothing: there was nothing under way. They are slowed all the same. */
	Nothing,

	/** A heavy attack's charge, held. */
	Charge,

	/** A Vent, in the quarter second between its press and its blast. The heat it let go is gone. */
	Vent,

	/** A creature's blow, on its way. */
	Blow,
};

/** Its name in a log line. */
SPACEMMOBACKEND_API const TCHAR* LexToString(ESpaceMMOInterrupted What);

/** What is on one of the ability keys, for the bar (task 231 step 4). */
struct FSpaceMMOAbilityOnKey
{
	/** The tree node's key; empty for nothing on it. */
	FString NodeKey;

	/** Whether the server has given it: one whose ability is not built yet stands on its key and cannot be used. */
	bool bGranted = false;

	/** Until it can be used again, nothing for ready; and how long its whole cooldown is. */
	double SecondsLeft = 0.0;
	double CooldownSeconds = 0.0;
};

/**
 * Fighting on foot (task 194): health, the fire key, the shot, and dying and coming back.
 *
 * <para>
 * <strong>Who decides what.</strong> The owning client says where it is aiming, nothing more. The dedicated server
 * fires: it knows where everyone stands, finds what the shot meets (<c>SpaceMMO::Shot</c>, then buildings and the
 * ground), and draws the bolt for everyone. The API decides what a hit did -- whether it was allowed, its damage,
 * the target's health and the shooter's XP -- because persistence lives there (ADR-0003). The server then
 * replicates the answer.
 * </para>
 * <para>
 * <strong>Health is replicated as of the last fight</strong>, with the time of it, and worked out on every machine
 * from the clock by the rule the API uses (<see cref="HealthAt"/>, ADR-0017's 10 s and 5% a second). So the bar
 * fills while you wait without anything being sent.
 * </para>
 * <para>
 * Attached on the server to every character, as gathering is, and replicated from there.
 * </para>
 */
UCLASS(ClassGroup = (SpaceMMO), meta = (BlueprintSpawnableComponent))
class SPACEMMOBACKEND_API USpaceMMOCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USpaceMMOCombatComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** How long after the last damage dealt or taken health starts coming back: the API's rule (ADR-0017). */
	static constexpr double RegenDelaySeconds = 10.0;

	/** And how fast, in percent of the maximum a second. */
	static constexpr int32 RegenPercentPerSecond = 5;

	/**
	 * Health at a moment, from what it was at the last fight: the API's <c>CombatHealth.Current</c>, mirrored.
	 *
	 * @param LastCombatSeconds Server time of the last damage dealt or taken; negative for never.
	 */
	static int32 HealthAt(int32 Stored, int32 Max, double LastCombatSeconds, double NowSeconds);

	/** Health now, on whichever machine asks. */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Combat")
	int32 GetHealth() const;

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Combat")
	int32 GetMaxHealth() const { return MaxHealth; }

	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Combat")
	bool IsDead() const { return bDead; }

	/** The character's name, for the bar over their head and for "killed by". */
	UFUNCTION(BlueprintPure, Category = "SpaceMMO|Combat")
	const FString& GetDisplayName() const { return DisplayName; }

	/** Their side: the API's, on the server; replicated to every client (task 218). */
	EBackendFaction GetFaction() const { return Faction; }

	/** The held weapon's item key, e.g. laser_rifle, on every machine: which model to draw (task 224). */
	const FString& GetHeldWeaponKey() const { return HeldWeaponKey; }

	/** Seconds since the server took this character's last shot, on every machine; negative for never. */
	double SecondsSinceShot() const;

	/** Whether the weapon in hand heats (task 232); known to its owner and the server. */
	bool WeaponHeats() const { return HeatRates.Heats(); }

	/**
	 * Its heat now, out of a hundred (task 232): the server's, on the server; on the owner, the server's last word
	 * with the owner's own shots since added, so the arc moves on the click rather than a round trip later.
	 */
	double HeatNow() const;

	/**
	 * The heat the crosshair draws: HeatNow, but what Vent let go stays on the arc while the shroud flares, and runs out
	 * of it as the blast does (task 231). Owner.
	 */
	double HeatShown() const;

	/** Whether it is overheated now, by the same account as HeatNow. */
	bool IsOverheatedNow() const;

	/** How far above level the last shot went, in degrees: how others draw the rifle raised. */
	float GetShotAimPitch() const { return ShotAimPitchDegrees; }

	/** The held weapon's skill, e.g. laser_rifle: what its hits, and a creature's kill, pay XP in. Server. */
	const FString& GetWeaponSkillKey() const { return WeaponSkillKey; }

	/**
	 * Server: a creature's blow (task 218). Taken off health here, as a hit decided here is, and reported with the fight;
	 * a blow that kills is a death like any other, with the creature named as the killer.
	 *
	 * @param BlowDirection Which way the blow travelled, from the creature toward them: which way they fall.
	 */
	void TakeCreatureHit(const FString& CreatureKey, const FString& CreatureName, int32 Damage, const FVector& BlowDirection);

	/** Whether health is known yet. Before the server has asked the API, there is nothing to draw. */
	bool HasHealth() const { return MaxHealth > 0; }

	/** Server only: who this pawn is, which the controller learns from the API, and what to call them. */
	void SetCharacter(int32 InCharacterId, const FString& InDisplayName);

	/**
	 * Whether this game server decides hits itself and reports them behind (ADR-0018, task 205), or asks the API to
	 * decide each one as before. SpaceMMO.Combat.ServerDecides; on unless set to 0, so either path can be fought until
	 * task 207 retires the old one.
	 */
	static bool ServerDecidesHits();

	/**
	 * Server: reads the weapon, faction, protection and recent attacks from the API again -- after equipping, and on
	 * leaving a station, where quests that end protection are turned in. Never health once it is held here: the API's
	 * is up to a report behind while the character is in this world.
	 */
	void RefreshFromBackend();

	/** Server: the maximum a fight report says constitution now gives (task 205). */
	void SetMaxHealthFromReport(int32 InMaxHealth);

	int32 GetCharacterId() const { return CharacterId; }

	/** A basic attack, if the owning player may: SpaceMMO.Fire in the console, and a tap of the Fire key. */
	void RequestFire();

	/**
	 * The Fire key going down (task 232). A weapon without a heavy attack fires now, as before. One with one waits for
	 * the release: under FSpaceMMOCharge::TapSeconds it is a basic attack, longer the heavy attack. The server is told
	 * now, so it times the charge itself.
	 */
	void PressFire();

	/** And coming up: the basic attack or the heavy one, whichever the hold was. */
	void ReleaseFire();

	/** Presses Fire now and lets it go Seconds later, the keys' own path: SpaceMMO.HoldFire, for playtests. */
	void HoldFireFor(double Seconds);

	/**
	 * The owner's charge now, nothing to one, for the ring round the crosshair; negative while nothing is charging,
	 * which includes the first TapSeconds of a press, so a tap never shows a ring.
	 */
	double ChargeNow() const;

	/**
	 * The charge as this machine draws it on the rifle (task 232): the owner's own, at once, or what the server sent of
	 * anyone else's. Nothing to one; negative for none, and within a tap's length of the press.
	 */
	double ChargeTellNow() const;

	/** Whether the weapon in hand has a heavy attack (task 232); known to its owner and the server. */
	bool HasHeavyAttack() const { return HeavyRates.Has(); }

	/**
	 * Z (task 230): stows the weapon if it is up, draws it if not, as this player sees it now. Shown at once here and
	 * sent to the server, which tells everyone. Also SpaceMMO.DrawWeapon in the console.
	 */
	void RequestToggleDrawn();

	/** The last draw-or-stow choice, on every machine: whether it was to draw, and seconds since (negative for never). */
	bool IsDrawnByChoice() const { return bDrawnByChoice; }
	double SecondsSinceDrawChoice() const;

	/** Which of the owner's choices the server has taken: the owner shows its own until this catches up. */
	uint8 GetDrawChoiceSerial() const { return DrawChoiceSerial; }

	/** Server: takes a draw-or-stow choice as the owner's client would send it. For tests and the console. */
	void ChooseDrawnOnServer(bool bDrawn, uint8 Serial);

	/** Q, R or F (tasks 231 and 233): the ability equipped there, if any. */
	void RequestAbility(int32 Slot);

	/**
	 * Whether an ability that fires the weapon's focused beam may be used now, by this machine's account: alive, with a
	 * weapon that has one, and not overheated.
	 */
	bool MayUseFocusedAbility() const;

	/** Owner: Pinpoint pressed. The beam, the recoil and the heat at once, as a shot's are on the click. */
	void PinpointHere(const FVector& AimPointKilometres, int32 Shot);

	/** Server: Pinpoint itself, a full charge's shot whatever was held, marking the first it hits. */
	void PinpointOnServer(const FVector& AimPointKilometres, int32 Shot);

	/** Whether Vent may be used now, by this machine's account: alive, with a weapon holding enough heat to let go. */
	bool MayUseVent() const;

	/** Owner: Vent pressed. The flare, and the rifle cold, at once. */
	void VentHere(int32 Shot);

	/** Server: Vent itself. The heat goes now and is the blast's, which comes FSpaceMMOVent::FlareSeconds later. */
	void VentOnServer(int32 Shot);

	/** Whether an ability that fires an ordinary bolt may be used now: alive, armed, and not overheated. */
	bool MayUseBoltAbility() const;

	/** Owner: Disruptor bolt pressed. The bolt in its ice, the recoil and the heat at once, as a shot's are on the click. */
	void DisruptorHere(const FVector& AimPointKilometres, int32 Shot);

	/** Server: Disruptor bolt itself: a bolt's shot, interrupting and slowing whoever it reaches. */
	void DisruptorOnServer(const FVector& AimPointKilometres, int32 Shot);

	/**
	 * Server: stops whatever they are in the middle of, if anything (task 231), and tells every machine, their own
	 * among them. A press too young for anybody to have seen a charge from it is left alone: it may be a tap.
	 */
	ESpaceMMOInterrupted Interrupt();

	/** Owner: when something of this player's was last interrupted, by this machine's real clock; negative for never. */
	double GetInterruptedSeconds() const { return InterruptedRealSeconds; }

	/** And whether it was a charge, whose ring breaks. */
	bool WasChargeInterrupted() const { return bInterruptedCharge; }

	/** Owner: the server refused an ability. Its guessed heat goes, and Vent's look; GAS takes back its cooldown. */
	void AbilityRejected(FString Ability, int32 Shot);

	/** Owner: whom this player's Pinpoint last marked, and when by this machine's clock, for the brackets. */
	AActor* GetLastMarked() const { return LastMarked.Get(); }
	double GetLastMarkedSeconds() const { return LastMarkedSeconds; }

	/** What is on a key, 0 to 2 for Q, R and F, and when it can be used: the ability bar's. Owner and server. */
	FSpaceMMOAbilityOnKey AbilityOn(int32 Slot) const;

	/** Seconds until Pinpoint can be used again; nothing for ready, negative for not having it. Owner and server. */
	double PinpointCooldownSeconds() const;

	/** Whether a straight line between two places, in system kilometres, meets no building and no ground. */
	bool IsClearBetween(const FVector& FromKilometres, const FVector& ToKilometres) const;

	/** Asks to come back, from the death panel's button. */
	void RequestRespawn();

	/** Asks the server to read Weapon 1 again: after equipping, which happens between client and API. */
	void RequestLoadoutRefresh();

	/** Binds the Fire key to whatever input component the pawn has now, as gathering's does. */
	void BindInput(class UInputComponent* InputComponent);

	/** Your recent hits, newest last, for damage numbers and bars over heads. Owning client only. */
	const TArray<FSpaceMMODealtHit>& GetRecentHits() const { return RecentHits; }

	/** When the last hit landed on this machine's clock, for the crosshair's flash; negative for never. */
	double GetLastHitSeconds() const { return LastHitSeconds; }

	/** Whether that hit killed. */
	bool LastHitKilled() const { return bLastHitKilled; }

	/** Who killed this character, for the death panel. */
	const FString& GetKillerName() const { return KillerName; }

	/** What the weapon in hand is called, or empty for nothing that fires. Owning client. */
	const FString& GetWeaponName() const { return WeaponName; }

	/**
	 * Which way a body goes down, from where the killing shot met it (task 201): away from it. From the front,
	 * backward; from behind, forward; from a side, toward the other. Pure, for the tests.
	 *
	 * @param ShotDirection Which way the shot was travelling.
	 * @param TargetRight The target's right, in the same space.
	 */
	static ESpaceMMOFall FallFrom(EBackendHitFacing Facing, const FVector& ShotDirection, const FVector& TargetRight);

	/** How often the server reports the stamina a character spent, for stamina XP (task 101). */
	static constexpr double StaminaReportSeconds = 30.0;

	/** The most one report claims: the API's own limit (<c>MostStaminaInOneReport</c>); the rest waits for the next. */
	static constexpr int32 MostStaminaInOneReport = 10000;

	/**
	 * The whole points of stamina to report, from everything spent and what has been reported: the fraction waits
	 * for the next report, so nothing is lost to rounding and nothing is counted twice. Pure, for the tests.
	 */
	static int32 WholeStaminaToReport(double SpentTotal, double Reported);

#if WITH_DEV_AUTOMATION_TESTS
	/** For the tests (task 232): whom a shot at the aim point reaches, nearest first, through up to Pierces people. */
	TArray<const UObject*> ReachedForTest(const FVector& AimPointKilometres, int32 Pierces) const;

	/** For the tests (task 232): the Fire key's press arriving at the server, and the server's watch over it. */
	void BeginChargeForTest() { ServerBeginCharge_Implementation(); }
	void WatchChargeForTest() { WatchChargeOnServer(); }

	/** What the API says of a character with a Laser Rifle, or with nothing for a skill key of nothing. */
	void ArmForTest(int32 InCharacterId, const FString& InWeaponSkillKey, int32 InWeaponDamage, int32 Health,
		const FSpaceMMOHeavyRates& Heavy, const FSpaceMMOHeatRates& Heat);
	void EquipForTest(const TArray<FString>& NodeKeys) { EquippedAbilities = NodeKeys; GrantWeaponAbilities(); }
	bool IsDeadForTest() const { return bDead; }
	bool UsePinpointForTest(const FVector& AimPointKilometres);
	bool UseVentForTest();
	bool UseDisruptorForTest(const FVector& AimPointKilometres);

	/** For the tests: the owner's own press held, and whether it still is. */
	void HoldPressForTest(const double PressedRealSeconds) { FirePressedSeconds = PressedRealSeconds; }
	bool IsPressHeldForTest() const { return FirePressedSeconds >= 0.0; }

	/** And a release arriving at the server. */
	void ServerFireForTest(const FVector& Aim, const int32 Shot, const bool bHeavy) { ServerFire_Implementation(Aim, Shot, bHeavy); }

	/** And the server handing their speed to their body, as it does every frame. */
	void PassSpeedOnForTest() { PassSpeedOn(); }

	/** For the tests: the server's clock reaching the blast of a Vent under way. */
	void WatchVentForTest() { WatchVentOnServer(); }
	int32 GetVentShotForTest() const { return VentShot; }
	bool IsVentingForTest() const { return VentBlastServerSeconds >= 0.0; }
	const FSpaceMMOHeatState& GetHeatStateForTest() const { return HeatState; }
	bool IsChargingOnServerForTest() const { return ChargeBeganServerSeconds >= 0.0; }
	const FSpaceMMOChargeTell& GetChargeTellForTest() const { return ChargeTell; }
#endif

#if !UE_BUILD_SHIPPING
	/**
	 * SpaceMMOLookPanels Combat and Dead: sample numbers to look at the HUD with, no server needed -- health at a
	 * third, a head shot just landed over this pawn's own head, and for Dead, killed by somebody named. Held fresh
	 * every tick, so a capture seconds later still shows the flash and the number.
	 */
	void ShowSampleForLook(bool bAsDead);
#endif

	/**
	 * How far a shot gets before a building or the ground stops it, in metres; and, if asked, which stopped it and
	 * the normal of what it met there -- Air and zero when nothing did within WantedMetres. A question about the
	 * world, asked by the server's trace and the shooter's own bolt, and by the tests of what a bolt lands on.
	 */
	double ClearDistanceMetres(const FVector& FromKilometres, const FVector& Direction, double WantedMetres,
		ESpaceMMOBoltEnd* OutStoppedBy = nullptr, FVector* OutNormal = nullptr) const;

protected:
	virtual void BeginPlay() override;

	/** Server: reports the stamina spent since the last report, and the fight, so leaving does not lose them. */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void TickComponent(
		float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * @param Shot The client's number for it, so every machine's log names the same shot (task 198).
	 * @param bHeavy The heavy attack, released (task 232): charged for as long as the server has timed it since
	 *   ServerBeginCharge, never for a time the client says.
	 */
	UFUNCTION(Server, Reliable)
	void ServerFire(FVector AimPointKilometres, int32 Shot, bool bHeavy);

	/** The Fire key went down, on a weapon with a heavy attack: the server's charge clock starts here (task 232). */
	UFUNCTION(Server, Reliable)
	void ServerBeginCharge();

	/** The press was dropped on the owner's machine without a shot: a screen opened, or it dodged (task 232). */
	UFUNCTION(Server, Reliable)
	void ServerCancelCharge();

	UFUNCTION(Server, Reliable)
	void ServerRespawn();

	/** @param Serial The owner's count of its choices, echoed back so it knows when its own is the server's. */
	UFUNCTION(Server, Reliable)
	void ServerChooseDrawn(bool bDrawn, uint8 Serial);

	UFUNCTION(Server, Reliable)
	void ServerRefreshLoadout();

	/**
	 * Draws a bolt everywhere but on the shooter's own screen, which drew it on the click (task 198): from the muzzle
	 * to wherever it stopped, and its landing on what it stopped on (task 224), facing out along EndNormal.
	 *
	 * Look is ASpaceMMOBoltActor::PackLook's: a bolt, a Disruptor bolt, or the heavy attack's beam and its charge (task
	 * 232), which went into each of ThroughKilometres on its way, the people it pierced.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBolt(FVector StartKilometres, FVector EndKilometres, ESpaceMMOBoltEnd EndedOn,
		FVector_NetQuantizeNormal EndNormal, int32 Shot, uint8 Look, const TArray<FVector>& ThroughKilometres);

	/** Vent's look on everyone else's screen: the flare now and the blast after it. Heat is out of a hundred. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastVent(uint8 Heat, int32 Shot);

	UFUNCTION(Client, Reliable)
	void ClientHitConfirmed(
		int32 Damage, EBackendHitZone Zone, FVector PointKilometres, bool bKilled, AActor* Target, int32 Shot);

	/**
	 * Something of this character's was interrupted (task 231). Reliable, as a lost one would leave its owner holding a
	 * charge the server has ended, and everyone watching a blast that never was. Every machine ends what it draws of it,
	 * and bursts a charge at the muzzle, as full as it was; the owner's drops the press.
	 */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastInterrupted(ESpaceMMOInterrupted What, float Charge);

	/** This player's shot interrupted somebody: said with its damage. */
	UFUNCTION(Client, Reliable)
	void ClientInterruptedThem(AActor* Target, int32 Shot);

	/** This player's Pinpoint marked somebody: the brackets snap onto them. */
	UFUNCTION(Client, Reliable)
	void ClientMarked(AActor* Target, int32 Shot);

	UFUNCTION(Client, Reliable)
	void ClientShotRefused(const FString& Refusal, int32 Shot);

	UFUNCTION(Client, Reliable)
	void ClientKilled(const FString& Killer);

	UFUNCTION(Client, Reliable)
	void ClientRespawned(const FString& StationName);

	UFUNCTION()
	void HandlePawnRestarted(APawn* Pawn);

	UFUNCTION()
	void OnRep_Dead();

	UFUNCTION()
	void OnRep_HeatState();

	/** Logs a hit taken on the target's own machine, so its side of the delay can be read (task 198). */
	UFUNCTION()
	void OnRep_StoredHealth(int32 Before);

	/** Health as of LastCombatServerSeconds. */
	UPROPERTY(ReplicatedUsing = OnRep_StoredHealth)
	int32 StoredHealth = 0;

	UPROPERTY(Replicated)
	int32 MaxHealth = 0;

	/** Server time of the last damage dealt or taken; negative for never. */
	UPROPERTY(Replicated)
	double LastCombatServerSeconds = -1.0;

	UPROPERTY(ReplicatedUsing = OnRep_Dead)
	bool bDead = false;

	/** Which way the body went down, and which of that way's clips: chosen once, by the server, so all agree. */
	UPROPERTY(Replicated)
	ESpaceMMOFall DeathFall = ESpaceMMOFall::None;

	UPROPERTY(Replicated)
	uint8 DeathVariant = 0;

	UPROPERTY(Replicated)
	FString DisplayName;

	/** What Weapon 1 holds, for the owning client's cooldown and range. */
	UPROPERTY(Replicated)
	FString WeaponName;

	UPROPERTY(Replicated)
	int32 WeaponCooldownMs = 0;

	UPROPERTY(Replicated)
	int32 WeaponRangeMetres = 0;

	/** How Weapon 1 heats (task 232), to its owner, who draws the heat; all zero for a weapon without heat. */
	UPROPERTY(Replicated)
	FSpaceMMOHeatRates HeatRates;

	/** Weapon 1's heavy attack (task 232), to its owner, who draws the charge; a charge time of zero for none. */
	UPROPERTY(Replicated)
	FSpaceMMOHeavyRates HeavyRates;

	/** A charge being held, to everyone but its owner, who draws its own at once: the rifle glows with it (task 232). */
	UPROPERTY(Replicated)
	FSpaceMMOChargeTell ChargeTell;

	/** Its heat, decided here and sent to the owner after every shot: a curve the owner reads by the server's clock. */
	UPROPERTY(ReplicatedUsing = OnRep_HeatState)
	FSpaceMMOHeatState HeatState;

	/**
	 * The owner's account of its heat: the server's last word, with its own shots since added on the click. Replaced
	 * by the server's whenever that arrives, so a guess can be wrong for a round trip and no longer.
	 */
	FSpaceMMOHeatState PredictedHeat;

	/** Weapon 1's item key, to everyone: what each machine draws in the hands or on the back (task 224). */
	UPROPERTY(Replicated)
	FString HeldWeaponKey;

	/**
	 * Server time of the last shot the server took; negative for never. The server's cooldown is measured from it, and
	 * since task 224 it goes to everyone: the rifle is in the hands while it is recent.
	 */
	UPROPERTY(Replicated)
	double LastShotServerSeconds = -1.0;

	/** The last shot's pitch above level, in degrees. */
	UPROPERTY(Replicated)
	float ShotAimPitchDegrees = 0.0f;

	/** The owner's last draw-or-stow choice (Z, task 230), its server time (negative for never) and its serial. */
	UPROPERTY(Replicated)
	bool bDrawnByChoice = false;

	UPROPERTY(Replicated)
	double DrawChoiceServerSeconds = -1.0;

	UPROPERTY(Replicated)
	uint8 DrawChoiceSerial = 0;

	/** The weapon as drawn on this machine; none on a dedicated server, which draws nothing. */
	UPROPERTY(Transient)
	TObjectPtr<class USpaceMMOHeldWeapon> HeldWeapon;

	/** Where a bolt drawn here starts: the rifle's muzzle while it is up, else the server's start, unchanged. */
	FVector BoltStartKilometres(const FVector& ServerStartKilometres) const;

private:
	/** Server: reads health and Weapon 1 from the API and replicates them. */
	void FetchStatus();

	/** What a shot meets, worked out the same way on the server and, for the shooter's own bolt, the client. */
	struct FTracedShot
	{
		FVector MuzzleKilometres = FVector::ZeroVector;
		FVector EndKilometres = FVector::ZeroVector;

		/** Whether it reached somebody before cover or the ground. */
		bool bLanded = false;

		/** Somebody was in its path, whether or not it got there. */
		bool bMetSomebody = false;

		/** How far it got before cover or the ground, in metres. */
		double ClearMetres = 0.0;

		/** What it stopped on (task 224), and that surface's normal facing out: back along the shot on somebody. */
		ESpaceMMOBoltEnd EndedOn = ESpaceMMOBoltEnd::Air;
		FVector EndNormal = FVector::ZeroVector;

		FSpaceMMOShotHit Hit;

		/** Who it reached, when it did. */
		USpaceMMOCombatComponent* Target = nullptr;

		/** Or the creature it reached (task 218). At most one of the two. */
		class ASpaceMMOCreatureActor* Creature = nullptr;

		/**
		 * Who it went through, in the untouchable start of a dodge, before whatever stopped it (task 195): someone it
		 * would have hit. 0 for nobody; -1 for a character the API does not know.
		 */
		int32 DodgedByCharacterId = 0;

		/**
		 * Who it went through because it may not hurt them, before whatever stopped it (task 218): an ally in the
		 * way. 0 for nobody.
		 */
		int32 SparedCharacterId = 0;

		/** Whom it reached, character or creature, or nobody: what a piercing shot goes through next time. */
		const UObject* Reached() const;
	};

	/** What a shot carries (task 232): a basic attack's, or a heavy attack's at its charge. */
	struct FShotPower
	{
		/** The weapon damage each hit is judged with, before zone and facing. */
		int32 WeaponDamage = 0;

		/** How many people it goes through. */
		int32 Pierces = 0;

		/** Its charge, nothing to one; nothing for a basic attack. */
		double Charge = 0.0;

		bool bHeavy = false;

		/** Whether the first it hits is marked (Pinpoint, task 233). */
		bool bMarks = false;

		/** How far whoever it hits and leaves alive is shoved, away from it (Vent, task 231). */
		double ShoveMetres = 0.0;

		/** Whether it interrupts and slows whoever it hits and leaves alive (Disruptor bolt, task 231). */
		bool bDisrupts = false;

		/** How it is drawn, as ASpaceMMOBoltActor packs it. */
		uint8 Look() const;
	};

	/** Server: the heavy attack at a charge, nothing to one. */
	FShotPower HeavyPower(double Charge) const;

	/** Server: takes a shot's heat and its cooldown. False, with the owner told, if the weapon is overheated. */
	bool TakeHeat(const FShotPower& Power, int32 Shot, double Now, double& OutAdded);

	/** Owner: everything a shot shows on the click: its heat, recoil, bolt or beam, and the end of a sprint. */
	void ShowOwnShot(const FVector& AimPointKilometres, int32 Shot, bool bHeavy, double Charge, bool bDisrupts = false);

	/** Owner: the next shot's number, with the time it was sent. */
	int32 NumberShot();

	/** Owner: asks GAS for an ability they have, at a place, which predicts it here and sends it. False if it would not. */
	bool UseAbility(TSubclassOf<class USpaceMMOWeaponAbility> Ability, const FVector& AimPointKilometres);

	/** Server, each frame: the blast of a Vent under way, when it is due; or none, if they died first. */
	void WatchVentOnServer();

	/** Server: the blast, from where they stand now, on everyone it reaches and may hurt. */
	void Blast(double Heat, int32 Shot);

	/** Server: interrupts and slows whoever a Disruptor bolt reached, and tells its owner if there was anything to stop. */
	void DisruptReached(const FTracedShot& Traced, int32 Shot);

	/** Server, each frame: what the effects on them leave of their speed, to the body that walks. */
	void PassSpeedOn();

	/** Every machine that draws, each frame: the arcs over them, while they are slowed. */
	void ShowSlowed();

	/** Server: what landed and left them alive also does: marks, disrupts or shoves them. */
	void AfterLanding(const FTracedShot& Traced, int32 Shot, const FShotPower& Power);

	/** Every machine that draws: Vent's flare and blast on this body, Heat out of a hundred. */
	void ShowVent(double Heat);

	/** Q, R and F as the engine's input wants them: one function to a key. */
	void PressAbility1() { RequestAbility(0); }
	void PressAbility2() { RequestAbility(1); }
	void PressAbility3() { RequestAbility(2); }

	/** Server: gives the abilities equipped for the weapon in hand, and takes back those of one put away. */
	void GrantWeaponAbilities();

	/** Server: marks whoever a Pinpoint reached, and tells its owner. */
	void MarkReached(const FTracedShot& Traced, int32 Shot);

	/**
	 * The shot from the owner's chest towards where they aimed: people first, then buildings and the ground.
	 *
	 * @param bIdentifiedOnly Server: only characters the API knows. A client cannot tell, since the id is not sent,
	 *   and does not need to: its answer only draws a bolt.
	 */
	bool TraceShot(const FVector& AimPointKilometres, bool bIdentifiedOnly, FTracedShot& Out,
		const TArray<const UObject*>& Through = TArray<const UObject*>()) const;

	/**
	 * The shot, through up to Pierces people (task 232): one traced stretch for each, each from the muzzle along the
	 * same line with those already reached left out, until one reaches nobody or cover or the ground stops it. A
	 * stretch per person reached, and a last that reached nobody if that is how it ended.
	 */
	bool TraceBeam(const FVector& AimPointKilometres, bool bIdentifiedOnly, int32 Pierces, TArray<FTracedShot>& Out) const;

	/** Server: the shot, from the owner's chest towards where they aimed. */
	void Fire(const FVector& AimPointKilometres, int32 Shot, double ArrivedSeconds, const FShotPower& Power);

	/** Server: one stretch of it, the Index-th: what it reached, judged; or where it stopped, said. */
	void FireStretch(const FTracedShot& Traced, int32 Shot, double ArrivedSeconds, const FShotPower& Power, int32 Index);

	/**
	 * Client: fires the basic attack or the heavy one at Charge, if the owning player may now: the cooldown, heat and
	 * open screens as RequestFire always asked.
	 */
	void RequestShot(bool bHeavy, double Charge);

	/** Client, real seconds: when the weapon is next ready to fire, by this machine's account; the past if it is. */
	double ReadyRealSeconds() const;

	/** Client: forgets a press, the ring with it. */
	void CancelCharge(const TCHAR* Why);

	/** Client: the shooter's own bolt, on the click rather than a round trip later (task 198). */
	/**
	 * Says how far this machine's own bolt ended from what the crosshair was on: the crosshair's ray, met by the
	 * ground or cover as the shot is, against the bolt's end, seen from the camera. Joe saw third-person shots drift
	 * off the crosshair (14 December); this is the number that says by how much, and whether a change fixed it.
	 */
	void LogCrosshairMiss(const FVector& BoltEndKilometres) const;

	/** Look as MulticastBolt's: a bolt, or the beam at a charge. */
	void DrawOwnBolt(const FVector& AimPointKilometres, int32 Pierces, uint8 Look);

	/** Spawns the bolt or the beam on this machine, from the ends of a traced shot and where it went through anybody. */
	void SpawnShotLook(const FVector& StartKilometres, const FVector& EndKilometres, ESpaceMMOBoltEnd EndedOn,
		const FVector& EndNormal, uint8 Look, const TArray<FVector>& ThroughKilometres);

	/** Milliseconds since this client sent a shot, for the log; negative when it is no longer remembered. */
	double MillisecondsSinceSent(int32 Shot) const;


	/** Shows the death, or its end, on this machine's copy of the body -- not on a server that draws nothing. */
	void ShowDeathOnBody();

	/** Server: health now becomes stored, and the clock restarts: dealing or taking damage. */
	void MarkInCombat(double ServerNow, int32 HealthNow);

	/**
	 * Server: decides and applies a traced hit here, by the rules ported from the API, and puts it in the next report
	 * (ADR-0018, task 205). The shooter sees it in this server's next update rather than after a transaction. True if
	 * it landed and left them alive.
	 */
	bool DecideHit(const FTracedShot& Traced, int32 Shot, ESpaceMMOFall Fall, int32 ShotWeaponDamage);

	/** Server: this character as the rules see them now. */
	struct FSpaceMMOFighter AsFighter() const;

	/**
	 * Server: what dying costs, once the API has the death on record; and the panel, the fall, the locked feet.
	 *
	 * @param Killer Whom the panel names: a character, or a creature (218). Empty for nobody.
	 * @param KillerCharacterId 0 when the killer was not a character.
	 */
	void Die(const FString& Killer, int32 KillerCharacterId, ESpaceMMOFall Fall);

	/**
	 * Server: a shot that reached a creature (task 218), judged here whether or not hits on characters are. True if it
	 * landed and left it alive.
	 */
	bool HitCreature(const FTracedShot& Traced, int32 Shot, const FString& Through, int32 ShotWeaponDamage);

	/**
	 * Every creature a shot from here might meet, as a capsule lying along it, nearest first along Direction: the
	 * distance to the first, in metres, or negative for none. Which one, if any, in OutCreature.
	 */
	double NearestCreature(const FVector& FromKilometres, const FVector& Direction, double RangeMetres,
		class ASpaceMMOCreatureActor*& OutCreature, const TArray<const UObject*>& Through = TArray<const UObject*>()) const;

	/**
	 * Whether this one's shot, fired from there, may hurt the other at all; someone it may not does not stop it
	 * (task 218). On the server that decides hits, by the rules it judges them by. Anywhere else -- the shooter's
	 * own screen, which has no rules -- by faction alone, as friendly fire is never legal anywhere.
	 */
	bool MayHurt(const USpaceMMOCombatComponent& Other, const FVector& FromKilometres) const;

	/** Client: where the crosshair points, in system kilometres, out to the weapon's range past the muzzle. */
	bool AimPoint(FVector& OutKilometres) const;

	double ServerNowSeconds() const;

	class ASpaceMMOPlayerController* OwningController() const;

	class USpaceMMOBackendClient* Backend() const;

	int32 CharacterId = 0;

	double LastRequestSeconds = -1.0;

	/** Client, real seconds: when the Fire key went down on a weapon with a heavy attack; negative when it is up. */
	double FirePressedSeconds = -1.0;

	/** Client: whether this press has become a charge yet, said once. */
	bool bChargeShown = false;

	/** Client: SpaceMMO.HoldFire's release. */
	FTimerHandle HoldFireTimer;

	/** Server: when the owner's ServerBeginCharge arrived, by the server's clock; negative for none outstanding. */
	double ChargeBeganServerSeconds = -1.0;

	/** The body's count of dodges begun when the charge began, on the server and on the owner: a dodge ends it. */
	uint8 DodgesAtServerCharge = 0;
	uint8 DodgesAtPress = 0;

	/** Server: when the weapon is next ready to fire -- the cooldown's end, or an overheat's -- by its clock. */
	double ServerReadySeconds() const;

	/** Server: ends a charge with no shot, and says why, once. */
	void EndServerCharge(const TCHAR* Why);

	/** Server, each frame: a charge ends if its holder dodges or dies. */
	void WatchChargeOnServer();

	/** The body's count of dodges begun; zero for an owner that is not a walking character. */
	uint8 DodgesStarted() const;

	/** Client: the last shot's number. Numbered from 1 for each pawn. */
	int32 ShotsSent = 0;

	/** Client: when each recent shot was sent, by its number, on FPlatformTime's clock. */
	TMap<int32, double> ShotSentSeconds;

	TWeakObjectPtr<class UInputComponent> BoundInput;

	TArray<FSpaceMMODealtHit> RecentHits;

	double LastHitSeconds = -1.0;

	bool bLastHitKilled = false;

	/** Server: when a Vent under way blasts, by its clock, negative for none; the heat it let go, and its number. */
	double VentBlastServerSeconds = -1.0;
	double VentHeat = 0.0;
	int32 VentShot = 0;

	/** Owner, real seconds: when Vent was last pressed, and the heat it let go, for the arc; negative for never. */
	double VentedRealSeconds = -1.0;
	double VentedHeat = 0.0;

	/** The last Vent drawn on this machine, to call off. */
	TWeakObjectPtr<class ASpaceMMOVentActor> VentLook;

	/** Server: their last charge was interrupted and the key not pressed since: the release on its way fires nothing. */
	bool bChargeWasInterrupted = false;

	/** Owner: when this player was last interrupted, and whether in a charge; see GetInterruptedSeconds. */
	double InterruptedRealSeconds = -1.0;
	bool bInterruptedCharge = false;

	/** The arcs over this body on this machine, while it is slowed. */
	TWeakObjectPtr<class ASpaceMMOShockActor> ShockLook;

	TWeakObjectPtr<AActor> LastMarked;
	double LastMarkedSeconds = -1.0;

	FString KillerName;

	/** So a respawn asked for twice while the API answers is asked once. */
	bool bRespawnPending = false;

	/** The instance this client last saw in Weapon 1, so a change -- however made -- is sent to the server once. */
	int64 SeenWeaponInstanceId = -1;

	/** Whether the look sample is being held, see ShowSampleForLook. */
	bool bLookSample = false;

	/**
	 * Server: reports the whole points of stamina spent since the last report, every StaminaReportSeconds, or now
	 * when bNow. One report at a time; what it claims counts as reported once sent, and is taken back if it fails.
	 */
	void ReportStamina(bool bNow);

	/** Server: the pawn's spent total that has been reported, or is being. */
	double StaminaReported = 0.0;

	/**
	 * Server: a stamina report that failed, kept whole -- amount and id -- to be sent again as it was (task 203). Taking
	 * it back and claiming it in the next report, as before, awarded it twice whenever the API had applied it and only
	 * the answer was lost.
	 */
	FGuid StaminaReportId;
	int32 StaminaReportWhole = 0;

	/** Server: what Weapon 1 does and trains, for judging hits here (task 205). Not replicated: no client needs it. */
	int32 WeaponDamage = 0;
	FString WeaponSkillKey;

	/**
	 * What its holder has equipped for it, by tree node key in the keys' order (task 231); none without one. To its owner
	 * too, for the ability bar: GAS tells an owner only of the abilities granted, and one not built yet never is.
	 */
	UPROPERTY(Replicated)
	TArray<FString> EquippedAbilities;

	/**
	 * Their side, from the API; replicated so the shooter's own screen draws a shot through an ally as the server
	 * decides it (task 218). Whether protection covers them is the server's alone.
	 */
	UPROPERTY(Replicated)
	EBackendFaction Faction = EBackendFaction::A;

	bool bProtected = false;

	/**
	 * Server: health is held here, read from the API once when the character arrives. Read again later it would undo
	 * up to a report's worth of the fight.
	 */
	bool bHealthHeld = false;

	/** Server: when the last report was sent; negative before the first. */
	double LastStaminaReportSeconds = -1.0;

	bool bStaminaReportInFlight = false;
};
