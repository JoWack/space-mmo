#include "SpaceMMOFightSubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "SpaceMMOBackendClient.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOCombatComponent.h"
#include "TimerManager.h"

bool USpaceMMOFightSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	// Played worlds only, as the loot subsystem: an editor preview has no fights.
	const UWorld* World = Cast<UWorld>(Outer);

	return World != nullptr && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

USpaceMMOBackendClient* USpaceMMOFightSubsystem::Backend() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;

	return GameInstance != nullptr ? GameInstance->GetSubsystem<USpaceMMOBackendClient>() : nullptr;
}

double USpaceMMOFightSubsystem::Now() const
{
	const UWorld* World = GetWorld();

	return World != nullptr ? World->GetTimeSeconds() : 0.0;
}

void USpaceMMOFightSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	const USpaceMMOBackendClient* Client = Backend();

	// Only a machine that speaks for the server: a client judges nothing, and has nothing to ask with.
	if (InWorld.GetNetMode() == NM_Client || Client == nullptr || !Client->HasServiceSecret())
	{
		return;
	}

	FetchRules();

	InWorld.GetTimerManager().SetTimer(
		Timer, FTimerDelegate::CreateWeakLambda(this, [this]() { SendIfDue(false); }), 0.25f, true);
}

void USpaceMMOFightSubsystem::Deinitialize()
{
	// The world is going: whatever is waiting goes now, as a character leaving sends theirs. No answer may come; the
	// API applies it once whether or not one does.
	SendIfDue(true);

	if (InFlight.IsSet())
	{
		UE_LOG(LogSpaceMMOBackend, Log, TEXT("Fight: the world ends with report %s out (%d hits, %d fighters) and %d hits waiting."),
			*InFlight->Id.ToString(), InFlight->Hits.Num(), InFlight->Fighters.Num(), PendingHits.Num());
	}

	Super::Deinitialize();
}

void USpaceMMOFightSubsystem::FetchRules()
{
	USpaceMMOBackendClient* Client = Backend();

	if (Client == nullptr)
	{
		return;
	}

	TWeakObjectPtr<USpaceMMOFightSubsystem> WeakThis(this);

	Client->FetchCombatRulesAsServer(
		[WeakThis](const FBackendCombatRules& Rules)
		{
			if (USpaceMMOFightSubsystem* Self = WeakThis.Get())
			{
				Self->Space = FSpaceMMOFight::SpaceFromRules(Rules);

				UE_LOG(LogSpaceMMOBackend, Log,
					TEXT("Fight: judging hits here, by a faction space safe to %.0f km and contested to %.0f km, answers allowed for %.0f s."),
					Rules.SafeRadiusKilometres, Rules.ContestedRadiusKilometres, FTimespan(Rules.RetaliationTicks).GetTotalSeconds());
			}
		},
		[WeakThis](const FBackendFailure& Failure)
		{
			USpaceMMOFightSubsystem* Self = WeakThis.Get();

			if (Self == nullptr || Self->GetWorld() == nullptr)
			{
				return;
			}

			// Until they arrive every hit is refused as no_rules, as the API refuses one; so they are asked again.
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: the rules could not be read (%d %s); asking again in %.0f s."),
				Failure.HttpStatus, *Failure.Message, RetrySeconds);

			Self->GetWorld()->GetTimerManager().SetTimer(
				Self->RulesTimer, FTimerDelegate::CreateWeakLambda(Self, [Self]() { Self->FetchRules(); }),
				static_cast<float>(RetrySeconds), false);
		});
}

TOptional<FDateTime> USpaceMMOFightSubsystem::LastAttack(const int32 AttackerCharacterId, const int32 TargetCharacterId) const
{
	const FDateTime* At = Attacks.Find(PairKey(AttackerCharacterId, TargetCharacterId));

	return At != nullptr ? TOptional<FDateTime>(*At) : TOptional<FDateTime>();
}

void USpaceMMOFightSubsystem::LearnAttacks(const TArray<FBackendRecentAttack>& Learned)
{
	const FDateTime UtcNow = FDateTime::UtcNow();

	for (const FBackendRecentAttack& Attack : Learned)
	{
		const FDateTime At = UtcNow - FTimespan::FromSeconds(Attack.SecondsAgo);
		FDateTime& Known = Attacks.FindOrAdd(PairKey(Attack.AttackerCharacterId, Attack.TargetCharacterId), At);

		Known = FMath::Max(Known, At);
	}
}

void USpaceMMOFightSubsystem::NoteHit(const FBackendFightReportHit& Hit)
{
	FDateTime& Known = Attacks.FindOrAdd(PairKey(Hit.AttackerCharacterId, Hit.TargetCharacterId), Hit.At);
	Known = FMath::Max(Known, Hit.At);

	PendingHits.Add(Hit);

	if (Hit.bKilled)
	{
		UnreportedDeaths.Add(Hit.TargetCharacterId);
		bSendSoon = true;
		SendIfDue(true);
	}
}

void USpaceMMOFightSubsystem::NoteCreatureKill(const FBackendFightReportCreatureKill& Kill)
{
	PendingCreatureKills.Add(Kill);
	bSendSoon = true;
	SendIfDue(true);
}

void USpaceMMOFightSubsystem::NoteKilledByCreature(const FBackendFightReportKilledByCreature& Killed)
{
	PendingKilledByCreatures.Add(Killed);
	UnreportedDeaths.Add(Killed.CharacterId);
	bSendSoon = true;
	SendIfDue(true);
}

TArray<int32> USpaceMMOFightSubsystem::DeathsIn(const FBackendFightReport& Report)
{
	TArray<int32> Deaths;

	for (const FBackendFightReportHit& Hit : Report.Hits)
	{
		if (Hit.bKilled)
		{
			Deaths.AddUnique(Hit.TargetCharacterId);
		}
	}

	for (const FBackendFightReportKilledByCreature& Killed : Report.KilledByCreatures)
	{
		Deaths.AddUnique(Killed.CharacterId);
	}

	return Deaths;
}

void USpaceMMOFightSubsystem::NoteFighter(const int32 CharacterId, const int32 Health, const FDateTime& LastCombatAt)
{
	FBackendFightReportFighter& Fighter = PendingFighters.FindOrAdd(CharacterId);
	Fighter.CharacterId = CharacterId;
	Fighter.Health = Health;
	Fighter.LastCombatAt = LastCombatAt;
}

void USpaceMMOFightSubsystem::CharacterLeaving(const int32 CharacterId)
{
	if (PendingFighters.Contains(CharacterId)
		|| PendingHits.ContainsByPredicate([CharacterId](const FBackendFightReportHit& Hit)
			{
				return Hit.AttackerCharacterId == CharacterId || Hit.TargetCharacterId == CharacterId;
			}))
	{
		bSendSoon = true;
		SendIfDue(true);
	}
}

void USpaceMMOFightSubsystem::WhenDeathReported(const int32 CharacterId, TFunction<void()> Then)
{
	if (!Then)
	{
		return;
	}

	if (!UnreportedDeaths.Contains(CharacterId))
	{
		Then();
		return;
	}

	DeathWaiters.FindOrAdd(CharacterId).Add(MoveTemp(Then));
}

void USpaceMMOFightSubsystem::SendIfDue(const bool bNow)
{
	if (InFlight.IsSet())
	{
		return;
	}

	const double Seconds = Now();

	// A report that failed goes again first, unchanged, after RetrySeconds; what came in since waits behind it.
	if (Failed.IsSet())
	{
		if (bNow || Seconds - LastSentSeconds >= RetrySeconds)
		{
			const FBackendFightReport Again = Failed.GetValue();

			Failed.Reset();
			Send(Again, true);
		}

		return;
	}

	const bool bDue = bNow || bSendSoon || LastSentSeconds < 0.0 || Seconds - LastSentSeconds >= ReportSeconds;

	if (!bDue)
	{
		return;
	}

	if (PendingHits.IsEmpty() && PendingFighters.IsEmpty() && PendingCreatureKills.IsEmpty()
		&& PendingKilledByCreatures.IsEmpty())
	{
		bSendSoon = false;
		return;
	}

	FBackendFightReport Report;
	Report.Id = FGuid::NewGuid();
	Report.Hits = MoveTemp(PendingHits);
	PendingFighters.GenerateValueArray(Report.Fighters);
	Report.CreatureKills = MoveTemp(PendingCreatureKills);
	Report.KilledByCreatures = MoveTemp(PendingKilledByCreatures);

	PendingHits.Reset();
	PendingFighters.Reset();
	PendingCreatureKills.Reset();
	PendingKilledByCreatures.Reset();
	bSendSoon = false;

	Send(Report, false);
}

void USpaceMMOFightSubsystem::Send(const FBackendFightReport& Report, const bool bAgain)
{
	USpaceMMOBackendClient* Client = Backend();

	InFlight = Report;
	LastSentSeconds = Now();
	++ReportsSent;

	TWeakObjectPtr<USpaceMMOFightSubsystem> WeakThis(this);
	const FGuid Id = Report.Id;

	const bool bSent = Client != nullptr && Client->ReportFightAsServer(
		Report,
		[WeakThis](const FBackendFightReportAnswer& Answer)
		{
			if (USpaceMMOFightSubsystem* Self = WeakThis.Get())
			{
				Self->Answered(Answer);
			}
		},
		[WeakThis, Id](const FBackendFailure& Failure)
		{
			USpaceMMOFightSubsystem* Self = WeakThis.Get();

			if (Self == nullptr || !Self->InFlight.IsSet() || Self->InFlight->Id != Id)
			{
				return;
			}

			// Sent again as it is, id and all, after RetrySeconds: the API may have applied it and lost only the answer,
			// and the id is what makes that safe.
			UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: report %s failed (%d %s); sending it again in %.0f s."),
				*Id.ToString(), Failure.HttpStatus, *Failure.Message, RetrySeconds);

			Self->Failed = Self->InFlight;
			Self->InFlight.Reset();
			Self->LastSentSeconds = Self->Now();
		});

	if (!bSent)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: report %s could not be sent: no service credential."), *Id.ToString());
		Failed = InFlight;
		InFlight.Reset();
		return;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Fight: report %s sent, %d hits and %d fighters%s%s."),
		*Id.ToString(), Report.Hits.Num(), Report.Fighters.Num(),
		Report.CreatureKills.IsEmpty() && Report.KilledByCreatures.IsEmpty() ? TEXT("")
			: *FString::Printf(TEXT(", %d creatures killed and %d killed by creatures"),
				Report.CreatureKills.Num(), Report.KilledByCreatures.Num()),
		bAgain ? TEXT(", again") : TEXT(""));
}

void USpaceMMOFightSubsystem::Answered(const FBackendFightReportAnswer& Answer)
{
	if (!InFlight.IsSet())
	{
		return;
	}

	const FBackendFightReport Report = InFlight.GetValue();

	InFlight.Reset();

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Fight: report %s applied%s: %d deaths recorded%s."),
		*Report.Id.ToString(), Answer.bRepeat ? TEXT(" already, so answered as before") : TEXT(""), Answer.Deaths.Num(),
		Answer.Unknown.IsEmpty() ? TEXT("")
			: *FString::Printf(TEXT(", %d characters the API does not know left out"), Answer.Unknown.Num()));

	if (!Answer.UnknownCreatures.IsEmpty())
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: the API has no creature %s; those kills paid nothing."),
			*FString::Join(Answer.UnknownCreatures, TEXT(", ")));
	}

	// Constitution may have levelled: the maximum is the API's to say.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ASpaceMMOCharacterPawn> It(World); It; ++It)
		{
			USpaceMMOCombatComponent* Combat = It->FindComponentByClass<USpaceMMOCombatComponent>();

			if (const int32* Max = Combat != nullptr ? Answer.MaxHealthByCharacter.Find(Combat->GetCharacterId()) : nullptr)
			{
				Combat->SetMaxHealthFromReport(*Max);
			}
		}
	}

	// Every death the report carried is on record now, whether or not the answer read: it was a 200.
	for (const int32 Dead : DeathsIn(Report))
	{
		UnreportedDeaths.Remove(Dead);

		TArray<TFunction<void()>> Waiting;

		if (DeathWaiters.RemoveAndCopyValue(Dead, Waiting))
		{
			for (TFunction<void()>& Then : Waiting)
			{
				Then();
			}
		}
	}

	// Whatever came in meanwhile, if it should not wait.
	if (bSendSoon)
	{
		SendIfDue(true);
	}
}
