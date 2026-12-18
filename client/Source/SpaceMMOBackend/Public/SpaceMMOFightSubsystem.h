#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCombatRules.h"

#include "SpaceMMOFightSubsystem.generated.h"

/**
 * The game server's side of a fight it decides itself (ADR-0018, task 205): the rules it judges by, who has attacked
 * whom, and the report it sends the API behind the fight.
 *
 * <para>
 * <strong>What it holds.</strong> The faction space, read from the API once (<c>/combat/rules</c>), and every attack
 * between characters in this world, for the retaliation window: learned as they happen, and from the API's records
 * when a character joins (<c>/combat/{id}</c>), so leaving and coming back does not wipe a licence to answer. Health,
 * the weapon and protection stay on each character's combat component, which already replicates them.
 * </para>
 * <para>
 * <strong>What it sends.</strong> Every hit, and each fighter's health as it stands, gathered into one report every
 * ReportSeconds while anyone fights, and at once when someone dies or leaves. Each report has an id; one is out at a
 * time, and one that fails is sent again unchanged, id and all, until the API answers. The API applies an id once, so a
 * report whose answer was lost is never applied twice (ADR-0018 point 5). Hits made meanwhile wait for the next.
 * </para>
 * <para>
 * <strong>Deaths.</strong> A killing hit sends the report at once, and the API records the death in it. Taking what the
 * death costs, and respawning, wait until that report is answered (WhenDeathReported): the API would refuse a respawn
 * for somebody it does not yet know is dead.
 * </para>
 * <para>
 * Only a machine that speaks for the server runs it: a client has no service secret, and judges nothing.
 * </para>
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOFightSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** How often a fight is reported while it goes on (ADR-0018 point 3): what a crash may cost. */
	static constexpr double ReportSeconds = 2.0;

	/** How long after a failed report it is sent again, and after failing to read the rules they are asked again. */
	static constexpr double RetrySeconds = 2.0;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	virtual void Deinitialize() override;

	/** The faction space, once the API has said; null before. */
	const FSpaceMMOFactionSpace* GetSpace() const { return Space.IsSet() ? &Space.GetValue() : nullptr; }

	/** When one character last attacked another, if this world knows of it. */
	TOptional<FDateTime> LastAttack(int32 AttackerCharacterId, int32 TargetCharacterId) const;

	/** Attacks the API told of when a character joined, dated from how long ago each was. Later dates win. */
	void LearnAttacks(const TArray<FBackendRecentAttack>& Attacks);

	/**
	 * A hit this server decided and applied: on record for answering, and in the next report. A killing hit sends the
	 * report at once.
	 */
	void NoteHit(const FBackendFightReportHit& Hit);

	/** A creature killed, and whom it pays (task 218): in the next report, sent at once like any death. */
	void NoteCreatureKill(const FBackendFightReportCreatureKill& Kill);

	/**
	 * A character a creature killed (task 218): a death like any other, so what it costs and the respawn wait for the
	 * API to have it, as they do for a killing hit.
	 */
	void NoteKilledByCreature(const FBackendFightReportKilledByCreature& Killed);

	/** A fighter's health as it now stands, for the next report: the last word for each character is what is sent. */
	void NoteFighter(int32 CharacterId, int32 Health, const FDateTime& LastCombatAt);

	/** A character is leaving the world: whatever is waiting is sent now, so the API's health is their last. */
	void CharacterLeaving(int32 CharacterId);

	/** Whether a death this server decided is still to be recorded by the API: waiting, or sent and not answered. */
	bool IsDeathUnreported(int32 CharacterId) const { return UnreportedDeaths.Contains(CharacterId); }

	/** Runs Then once the API has recorded the character's death; at once if there is none waiting. */
	void WhenDeathReported(int32 CharacterId, TFunction<void()> Then);

	/** What is waiting for the next report, for the tests and the log. */
	int32 GetPendingHits() const { return PendingHits.Num(); }

	int32 GetPendingCreatureKills() const { return PendingCreatureKills.Num(); }

	/** Whether a report is out and not yet answered, or failed and waiting to go again. */
	bool IsReportInFlight() const { return InFlight.IsSet() || Failed.IsSet(); }

	/** Sends whatever is waiting, if nothing is out: the timer's work, and a flush's. */
	void SendIfDue(bool bNow);

#if WITH_DEV_AUTOMATION_TESTS
	/** The rules as the API would send them, for a world with no API. */
	void SetSpaceForTest(const FSpaceMMOFactionSpace& Rules) { Space = Rules; }
#endif

private:
	void FetchRules();

	void Send(const FBackendFightReport& Report, bool bAgain);

	void Answered(const FBackendFightReportAnswer& Answer);

	class USpaceMMOBackendClient* Backend() const;

	double Now() const;

	static uint64 PairKey(int32 Attacker, int32 Target)
	{
		return (static_cast<uint64>(static_cast<uint32>(Attacker)) << 32) | static_cast<uint32>(Target);
	}

	TOptional<FSpaceMMOFactionSpace> Space;

	TMap<uint64, FDateTime> Attacks;

	TArray<FBackendFightReportHit> PendingHits;

	TMap<int32, FBackendFightReportFighter> PendingFighters;

	TArray<FBackendFightReportCreatureKill> PendingCreatureKills;

	TArray<FBackendFightReportKilledByCreature> PendingKilledByCreatures;

	/** The deaths a report carries, by a character's hand or a creature's. */
	static TArray<int32> DeathsIn(const FBackendFightReport& Report);

	/** The report sent and not yet answered, kept whole to be sent again unchanged. */
	TOptional<FBackendFightReport> InFlight;

	/** Deaths in a report not yet answered, waiting or out. */
	TSet<int32> UnreportedDeaths;

	TMap<int32, TArray<TFunction<void()>>> DeathWaiters;

	/** World time the last report was sent, or the last failure; negative before. */
	double LastSentSeconds = -1.0;

	/** Send at the next chance rather than waiting out ReportSeconds: a death, or somebody leaving. */
	bool bSendSoon = false;

	/** A report that failed, to be sent again unchanged before anything newer. */
	TOptional<FBackendFightReport> Failed;

	int32 ReportsSent = 0;

	FTimerHandle Timer;

	FTimerHandle RulesTimer;
};
