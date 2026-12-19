#include "SpaceMMOBackendClient.h"

#include "GenericPlatform/GenericPlatformHttp.h"

#include "Engine/Engine.h"
#include "Engine/NetDriver.h"

#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "SpaceMMOBackendLog.h"
#include "SpaceMMOBackendProtocol.h"

void USpaceMMOBackendClient::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Overridable from the command line so a packaged build can be pointed at a staging server
	// without a rebuild: -BackendUrl=https://...
	FString Override;

	if (FParse::Value(FCommandLine::Get(), TEXT("BackendUrl="), Override) && !Override.IsEmpty())
	{
		BaseUrl = Override;
	}

	LoadServiceSecret();

	if (GEngine != nullptr)
	{
		NetworkFailureHandle =
			GEngine->OnNetworkFailure().AddUObject(this, &USpaceMMOBackendClient::HandleNetworkFailure);
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Backend client ready, base URL %s"), *BaseUrl);

	if (FParse::Param(FCommandLine::Get(), TEXT("BackendSmokeTest")))
	{
		BeginSmokeTest();
	}
}

void USpaceMMOBackendClient::BeginSmokeTest()
{
	FString Email;
	FString Password;

	// Not stopping at ',' or ')', which FParse::Value does by default: a password containing either would
	// otherwise arrive cut short and read as a wrong one (found beside -Rebuild=, 16 October).
	if (!FParse::Value(FCommandLine::Get(), TEXT("BackendEmail="), Email, false)
		|| !FParse::Value(FCommandLine::Get(), TEXT("BackendPassword="), Password, false))
	{
		UE_LOG(LogSpaceMMOBackend, Error,
			TEXT("SMOKE: -BackendSmokeTest needs -BackendEmail= and -BackendPassword=."));

		return;
	}

	// Subscribed through the same delegates any UI would use, so this exercises the notification
	// path as well as the requests.
	OnSessionChanged.AddDynamic(this, &USpaceMMOBackendClient::OnSmokeSessionChanged);
	OnCharactersLoaded.AddDynamic(this, &USpaceMMOBackendClient::OnSmokeCharactersLoaded);
	OnCharacterStateLoaded.AddDynamic(this, &USpaceMMOBackendClient::OnSmokeCharacterStateLoaded);
	OnFailed.AddDynamic(this, &USpaceMMOBackendClient::OnSmokeFailed);

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("SMOKE: logging in as %s at %s"), *Email, *BaseUrl);

	LogIn(Email, Password);
}

void USpaceMMOBackendClient::OnSmokeSessionChanged(const bool bIsSignedIn)
{
	if (!bIsSignedIn)
	{
		UE_LOG(LogSpaceMMOBackend, Warning, TEXT("SMOKE: signed out."));

		return;
	}

	// The token itself is never logged. Logs get pasted into bug reports.
	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("SMOKE: signed in as account %d; fetching characters."), Session.AccountId);

	FetchCharacters();
}

void USpaceMMOBackendClient::OnSmokeCharactersLoaded()
{
	UE_LOG(LogSpaceMMOBackend, Log, TEXT("SMOKE: %d character(s) returned."), Characters.Num());

	for (const FBackendCharacter& Character : Characters)
	{
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("SMOKE:   #%d %s  race=%d faction=%d home=%d balance=%s cr"),
			Character.Id,
			*Character.Name,
			static_cast<int32>(Character.Race),
			static_cast<int32>(Character.Faction),
			Character.HomeBodyId,
			*Character.FormatBalance());
	}

	if (Characters.Num() == 0 || bSmokeStateRequested)
	{
		return;
	}

	bSmokeStateRequested = true;

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("SMOKE: loading state for character %d."), Characters[0].Id);

	SelectCharacter(Characters[0].Id);
}

void USpaceMMOBackendClient::OnSmokeCharacterStateLoaded()
{
	// Fires twice — skills and inventory are separate requests — which is itself worth seeing.
	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("SMOKE: character %d state: %d skill(s), %d inventory stack(s)."),
		SelectedCharacterId,
		Skills.Num(),
		Inventory.Num());
}

void USpaceMMOBackendClient::OnSmokeFailed(const FBackendFailure& Failure)
{
	UE_LOG(LogSpaceMMOBackend, Error,
		TEXT("SMOKE: FAILED error=%d status=%d message=%s"),
		static_cast<int32>(Failure.Error),
		Failure.HttpStatus,
		*Failure.Message);
}

namespace
{
	/**
	 * A short fingerprint, so two machines can be compared without either one logging its secret.
	 *
	 * FNV-1a over the UTF-8 bytes. Must stay byte-for-byte identical to ServiceCredential.Fingerprint
	 * on the API side — the whole value of this is that the two can be compared by eye, and a hash
	 * that only agrees with itself would be worse than none.
	 */
	FString FingerprintOf(const FString& Value)
	{
		if (Value.IsEmpty())
		{
			return TEXT("<empty>");
		}

		constexpr uint64 Offset = 14695981039346656037ULL;
		constexpr uint64 Prime = 1099511628211ULL;

		const FTCHARToUTF8 Utf8(*Value);
		const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());

		uint64 Hash = Offset;

		for (int32 Index = 0; Index < Utf8.Length(); ++Index)
		{
			Hash ^= Bytes[Index];
			Hash *= Prime;
		}

		return FString::Printf(TEXT("%016llx"), Hash);
	}
}

void USpaceMMOBackendClient::LoadServiceSecret()
{
	// Always attempted. This used to bail unless the process was a dedicated server or the editor,
	// which silently disabled gathering in standalone play — where the one machine *is* the server
	// and both those checks are false. The secret not being distributed is what keeps it off a
	// player's machine; a runtime guard here only ever managed to lock out the legitimate case.
	// An environment variable first, because the default relative path only works when the project
	// is being run from the repository. A staged server lives in
	// Saved/StagedBuilds/WindowsServer/SpaceMMO, so "../secrets" points inside the staged build and
	// finds nothing — and the failure surfaces two steps away, as every player being refused their
	// own character. A variable rather than a command-line flag because arguments to this process
	// have been observed arriving mangled, and a path full of dots is exactly what gets mangled.
	FString SecretPath = FPlatformMisc::GetEnvironmentVariable(TEXT("SPACEMMO_SERVICE_SECRET_FILE"));

	if (SecretPath.IsEmpty())
	{
		SecretPath = FPaths::Combine(
			FPaths::ProjectDir(), TEXT(".."), TEXT("secrets"), TEXT("service-secret.txt"));
	}

	FString Contents;

	if (!FFileHelper::LoadFileToString(Contents, *SecretPath))
	{
		// Verbose, not a warning. On a real player's machine this file is meant to be absent, and
		// a warning every launch would train everyone to ignore it. The refusal at the point of
		// use is where it actually matters, and that one is loud.
		UE_LOG(LogSpaceMMOBackend, Verbose, TEXT("No service secret at %s."), *SecretPath);

		return;
	}

	// Trimmed, because an editor that helpfully appends a newline would otherwise produce a secret
	// that differs from the API's by one invisible character — a mismatch that reads as the wrong
	// value rather than as trailing whitespace.
	ServiceSecret = Contents.TrimStartAndEnd();

	// Length and a hash prefix, never the secret. Logs get pasted into bug reports, but without
	// some way to tell "the value I hold" from "the value the server holds" apart, a mismatch is
	// indistinguishable from the header not arriving at all — which is exactly the ambiguity that
	// cost a debugging round here.
	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Service credential loaded (%d chars, fingerprint %s)."),
		ServiceSecret.Len(),
		*FingerprintOf(ServiceSecret));
}

void USpaceMMOBackendClient::DockAsServer(const int32 CharacterId, const int32 StationId)
{
	if (ServiceSecret.IsEmpty())
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Dock refused: this machine holds no service credential."));

		return;
	}

	const FString Body = FString::Printf(
		TEXT("{\"characterId\":%d,\"stationId\":%d}"), CharacterId, StationId);

	Send(
		TEXT("POST"),
		TEXT("/docking/dock"),
		Body,
		false,
		[CharacterId, StationId](const FString&)
		{
			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Character %d docked at station %d."), CharacterId, StationId);
		},
		// The credential is a parameter, not something Send reads off the subsystem. Omitting it
		// sends no header at all and the API refuses the call as a player pretending to be the
		// simulation — which is the right answer to the request that was actually made.
		ServiceSecret);
}

void USpaceMMOBackendClient::UndockAsServer(const int32 CharacterId)
{
	if (ServiceSecret.IsEmpty())
	{
		return;
	}

	const FString Body = FString::Printf(TEXT("{\"characterId\":%d}"), CharacterId);

	Send(
		TEXT("POST"),
		TEXT("/docking/undock"),
		Body,
		false,
		[CharacterId](const FString&)
		{
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Character %d undocked."), CharacterId);
		},
		ServiceSecret);
}

void USpaceMMOBackendClient::FetchDockedStation(const int32 CharacterId)
{
	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/docking/%d"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			// Absent means not docked, which is a state rather than a failure — a player in
			// flight is the ordinary case, and treating it as an error would log a warning every
			// two seconds for the whole time somebody is travelling.
			int32 Station = 0;

			FSpaceMMOBackendProtocol::ParseDockedStation(Body, Station);

			// Logged on change, because the on-screen "Docked at X" is the simulation announcing
			// its own intent and this is the only place the API's answer becomes visible. When the
			// two disagreed, the message read as success and the market refused anyway, with
			// nothing in the client log to tell them apart.
			if (Station != DockedStationId)
			{
				UE_LOG(LogSpaceMMOBackend, Log,
					TEXT("Server says docked station is %d (was %d)."), Station, DockedStationId);
			}

			DockedStationId = Station;
		});
}

void USpaceMMOBackendClient::GatherAsServer(
	const int32 CharacterId,
	const int64 ResourceNodeId,
	FOnGatherComplete OnComplete,
	FOnGatherFailed OnRefused)
{
	if (ServiceSecret.IsEmpty())
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Gather refused: this machine holds no service credential."));

		return;
	}

	const FString Body = FString::Printf(
		TEXT("{\"characterId\":%d,\"resourceNodeId\":%lld}"),
		CharacterId, ResourceNodeId);

	// bAuthenticated false: the game server presents its own credential, never a player's token,
	// and holds no session to present even if it wanted to.
	Send(
		TEXT("POST"),
		TEXT("/gathering/gather"),
		Body,
		false,
		[this, CharacterId, OnComplete](const FString& ResponseBody)
		{
			FBackendGatherResult Result;

			if (!FSpaceMMOBackendProtocol::ParseGatherResult(ResponseBody, Result))
			{
				return;
			}

			// The caller hears first, so whatever asked can tell the player before anything else
			// reacts to the broadcast.
			OnComplete.ExecuteIfBound(Result);

			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Character %d gathered %d unit(s) for %lld xp; node has %d left."),
				CharacterId, Result.Quantity, Result.XpAwarded, Result.NodeRemaining);

			OnGathered.Broadcast(CharacterId, Result);
		},
		ServiceSecret,
		[OnRefused](const FBackendFailure& Failure)
		{
			// Handed back rather than broadcast, because this request was made by the dedicated
			// server on a player's behalf and the player is on another machine entirely.
			OnRefused.ExecuteIfBound(Failure);
		});
}

void USpaceMMOBackendClient::HitAsServer(
	const int32 AttackerCharacterId,
	const int32 TargetCharacterId,
	const EBackendHitZone Zone,
	const EBackendHitFacing Facing,
	const FVector& PositionKilometres,
	TFunction<void(const FBackendHitResult&)> OnResult,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (ServiceSecret.IsEmpty() || PositionKilometres.ContainsNaN())
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Hit not reported: %s."), ServiceSecret.IsEmpty() ? TEXT("no service credential") : TEXT("no position"));

		return;
	}

	Send(
		TEXT("POST"),
		TEXT("/combat/hits"),
		FSpaceMMOBackendProtocol::MakeHitBody(AttackerCharacterId, TargetCharacterId, Zone, Facing, PositionKilometres),
		false,
		[OnResult = MoveTemp(OnResult)](const FString& ResponseBody)
		{
			FBackendHitResult Result;

			if (FSpaceMMOBackendProtocol::ParseHitResult(ResponseBody, Result) && OnResult)
			{
				OnResult(Result);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::FetchCombatStatusAsServer(
	const int32 CharacterId,
	TFunction<void(const FBackendCombatStatus&)> OnStatus,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0)
	{
		return;
	}

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/combat/%d"), CharacterId),
		FString(),
		false,
		[OnStatus = MoveTemp(OnStatus)](const FString& ResponseBody)
		{
			FBackendCombatStatus Status;

			if (FSpaceMMOBackendProtocol::ParseCombatStatus(ResponseBody, Status) && OnStatus)
			{
				OnStatus(Status);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));
}

bool USpaceMMOBackendClient::ReportStaminaSpentAsServer(
	const int32 CharacterId,
	const int32 Spent,
	TFunction<void(const FBackendStaminaSpent&)> OnSpent,
	TFunction<void(const FBackendFailure&)> OnFailure,
	const FGuid& ReportId)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0 || Spent < 0)
	{
		return false;
	}

	Send(
		TEXT("POST"),
		TEXT("/combat/stamina"),
		FSpaceMMOBackendProtocol::MakeStaminaSpentBody(CharacterId, Spent, ReportId),
		false,
		[OnSpent = MoveTemp(OnSpent)](const FString& ResponseBody)
		{
			FBackendStaminaSpent Result;

			if (!FSpaceMMOBackendProtocol::ParseStaminaSpent(ResponseBody, Result))
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Stamina: the API's answer was not a stamina report: %s"),
					*ResponseBody.Left(200));
			}

			// Either way, so a caller holding a report in flight is never left waiting for an answer that came.
			if (OnSpent)
			{
				OnSpent(Result);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));

	return true;
}

void USpaceMMOBackendClient::FetchCombatRulesAsServer(
	TFunction<void(const FBackendCombatRules&)> OnRules,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (ServiceSecret.IsEmpty())
	{
		return;
	}

	Send(
		TEXT("GET"),
		TEXT("/combat/rules"),
		FString(),
		false,
		[OnRules = MoveTemp(OnRules)](const FString& ResponseBody)
		{
			FBackendCombatRules Rules;

			if (!FSpaceMMOBackendProtocol::ParseCombatRules(ResponseBody, Rules))
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: the API's rules did not read: %s"), *ResponseBody.Left(200));

				return;
			}

			if (OnRules)
			{
				OnRules(Rules);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));
}

bool USpaceMMOBackendClient::ReportFightAsServer(
	const FBackendFightReport& Report,
	TFunction<void(const FBackendFightReportAnswer&)> OnAnswer,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (ServiceSecret.IsEmpty())
	{
		return false;
	}

	const FGuid Id = Report.Id;

	Send(
		TEXT("POST"),
		TEXT("/combat/reports"),
		FSpaceMMOBackendProtocol::MakeFightReportBody(Report),
		false,
		[OnAnswer = MoveTemp(OnAnswer), Id](const FString& ResponseBody)
		{
			FBackendFightReportAnswer Answer;

			// Applied either way -- the API said so with a 200 -- so the caller is told, and does not send it again.
			if (!FSpaceMMOBackendProtocol::ParseFightReportAnswer(ResponseBody, Answer))
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Fight: report %s was applied, but its answer did not read: %s"),
					*Id.ToString(), *ResponseBody.Left(200));

				Answer.Id = Id;
			}

			if (OnAnswer)
			{
				OnAnswer(Answer);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));

	return true;
}

void USpaceMMOBackendClient::RespawnAsServer(
	const int32 CharacterId,
	TFunction<void(const FBackendRespawn&)> OnRespawn,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0)
	{
		return;
	}

	Send(
		TEXT("POST"),
		TEXT("/combat/respawn"),
		FString::Printf(TEXT("{\"characterId\":%d}"), CharacterId),
		false,
		[OnRespawn = MoveTemp(OnRespawn)](const FString& ResponseBody)
		{
			FBackendRespawn Respawn;

			if (FSpaceMMOBackendProtocol::ParseRespawn(ResponseBody, Respawn) && OnRespawn)
			{
				OnRespawn(Respawn);
			}
		},
		ServiceSecret,
		MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::Deinitialize()
{
	if (GEngine != nullptr)
	{
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
	}

	// The token is deliberately not persisted anywhere, so dropping it here is the whole cleanup.
	Session = FBackendSession();

	Super::Deinitialize();
}

void USpaceMMOBackendClient::EndSession(const ESpaceMMOSessionEnd Reason)
{
	if (SessionEnd != ESpaceMMOSessionEnd::None || Reason == ESpaceMMOSessionEnd::None)
	{
		return;
	}

	SessionEnd = Reason;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Session over: %s. This window will show why and not sign in again."),
		*StaticEnum<ESpaceMMOSessionEnd>()->GetNameStringByValue(static_cast<int64>(Reason)));
}

bool USpaceMMOBackendClient::LosesTheServer(const bool bDriverIsServer, const FName DriverName)
{
	return !bDriverIsServer && (DriverName == NAME_GameNetDriver || DriverName == NAME_PendingNetDriver);
}

void USpaceMMOBackendClient::HandleNetworkFailure(
	UWorld* World, UNetDriver* NetDriver, const ENetworkFailure::Type FailureType, const FString& Error)
{
	if (NetDriver == nullptr || !LosesTheServer(NetDriver->IsServer(), NetDriver->NetDriverName))
	{
		return;
	}

	UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Lost the server (%s): %s"), ENetworkFailure::ToString(FailureType), *Error);

	// Without this the engine loads its default map as a standalone game, which signs in from the credentials file
	// and claims the character as its own server -- a second copy nobody can see (task 199, 17 October 03:19).
	EndSession(ESpaceMMOSessionEnd::LostConnection);
}

void USpaceMMOBackendClient::SetBaseUrl(const FString& InBaseUrl)
{
	BaseUrl = InBaseUrl;
}

void USpaceMMOBackendClient::Send(
	const FString& Verb,
	const FString& Path,
	const FString& Body,
	const bool bAuthenticated,
	FOnBody OnSuccess,
	const FString& ServiceCredential,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	if (bAuthenticated && !Session.IsValid())
	{
		FBackendFailure Failure;
		Failure.Error = EBackendError::Unauthenticated;
		Failure.Message = TEXT("Not signed in.");

		OnFailed.Broadcast(Failure);

		return;
	}

	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();

	Request->SetVerb(Verb);
	Request->SetURL(FSpaceMMOBackendProtocol::JoinUrl(BaseUrl, Path));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));

	if (!Body.IsEmpty())
	{
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Request->SetContentAsString(Body);
	}

	if (bAuthenticated)
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Session.Token);
	}

	// A separate header from Authorization on purpose, so a service call can never be mistaken for
	// a player session by anything reading this later.
	if (!ServiceCredential.IsEmpty())
	{
		Request->SetHeader(TEXT("X-SpaceMMO-Service"), ServiceCredential);
	}

	// Weak, not strong. A response can arrive after the game instance has been torn down, and a
	// strong capture would keep a dead subsystem alive to be called into.
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	// Captured so a failure can say which request failed.
	//
	// <strong>"Request failed (500)" on its own names nothing.</strong> Docking fires three
	// requests in the same frame, and working out which of them had thrown took reading the client
	// source, the endpoint source and a database index before anything could even be guessed at
	// (task 161). The verb and path are two values already in hand at the call site.
	const FString What = FString::Printf(TEXT("%s %s"), *Verb, *Path);

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, OnSuccess, OnFailure, What](FHttpRequestPtr, FHttpResponsePtr Response, const bool bConnected)
		{
			USpaceMMOBackendClient* Client = WeakThis.Get();

			if (Client == nullptr)
			{
				return;
			}

			const int32 Status = bConnected && Response.IsValid() ? Response->GetResponseCode() : 0;
			const FString ResponseBody = Response.IsValid() ? Response->GetContentAsString() : FString();

			const FBackendFailure Failure =
				FSpaceMMOBackendProtocol::ClassifyFailure(Status, ResponseBody);

			if (Failure.Error != EBackendError::None)
			{
				UE_LOG(LogSpaceMMOBackend, Warning,
					TEXT("%s failed (%d): %s"), *What, Failure.HttpStatus, *Failure.Message);

				// A rejected token is stale by definition, so drop it rather than letting every
				// later request fail the same way with no explanation.
				if (Failure.Error == EBackendError::Unauthenticated && Client->Session.IsValid())
				{
					Client->LogOut();
				}

				if (OnFailure)
				{
					OnFailure(Failure);

					return;
				}

				Client->OnFailed.Broadcast(Failure);

				return;
			}

			// Checked, because "succeeded, and nobody needs the answer" is a real shape: the
			// whereabouts write is fire and forget, and there is nothing useful to do with a 200
			// that the next write does not already do. Calling an unbound TFunction asserts
			// (Function.cpp:9) and takes the game down -- fifteen seconds after launch, on the
			// first tick of the timer, which is a long way from the line that passed the null.
			if (OnSuccess)
			{
				OnSuccess(ResponseBody);
			}
		});

	Request->ProcessRequest();
}

void USpaceMMOBackendClient::HandleSession(const FString& Body)
{
	FBackendSession Parsed;

	if (!FSpaceMMOBackendProtocol::ParseSession(Body, Parsed))
	{
		FBackendFailure Failure;
		Failure.Error = EBackendError::Server;
		Failure.Message = TEXT("Could not read the session response.");

		OnFailed.Broadcast(Failure);

		return;
	}

	Session = Parsed;

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Signed in as account %d."), Session.AccountId);

	OnSessionChanged.Broadcast(true);
}

void USpaceMMOBackendClient::Register(const FString& Email, const FString& Password)
{
	Send(
		TEXT("POST"),
		TEXT("/accounts/register"),
		FSpaceMMOBackendProtocol::MakeCredentialsBody(Email, Password),
		false,
		[this](const FString& Body) { HandleSession(Body); });
}

void USpaceMMOBackendClient::LogIn(const FString& Email, const FString& Password)
{
	Send(
		TEXT("POST"),
		TEXT("/accounts/login"),
		FSpaceMMOBackendProtocol::MakeCredentialsBody(Email, Password),
		false,
		[this](const FString& Body) { HandleSession(Body); });
}

namespace
{
	/** Where a remembered session lives. Saved/, so it is neither committed nor synced. */
	FString RememberedSessionPath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("session.txt"));
	}
}

void USpaceMMOBackendClient::RememberSession() const
{
	if (!Session.IsValid())
	{
		return;
	}

	// Three lines rather than JSON, matching secrets/player-login.txt. There is nothing here worth
	// a parser, and a format somebody can read and delete by hand is a feature for a credential.
	const FString Contents = FString::Printf(
		TEXT("%d") LINE_TERMINATOR TEXT("%s") LINE_TERMINATOR TEXT("%s") LINE_TERMINATOR,
		Session.AccountId,
		*Session.Token,
		*Session.ExpiresAt.ToIso8601());

	if (!FFileHelper::SaveStringToFile(Contents, *RememberedSessionPath()))
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Could not write %s; this session will not be remembered."),
			*RememberedSessionPath());

		return;
	}

	UE_LOG(LogSpaceMMOBackend, Log, TEXT("Session remembered for account %d."), Session.AccountId);
}

bool USpaceMMOBackendClient::RestoreRememberedSession()
{
	TArray<FString> Lines;

	if (!FFileHelper::LoadFileToStringArray(Lines, *RememberedSessionPath()) || Lines.Num() < 3)
	{
		return false;
	}

	FBackendSession Restored;
	Restored.AccountId = FCString::Atoi(*Lines[0].TrimStartAndEnd());
	Restored.Token = Lines[1].TrimStartAndEnd();

	FDateTime::ParseIso8601(*Lines[2].TrimStartAndEnd(), Restored.ExpiresAt);

	if (!Restored.IsValid())
	{
		return false;
	}

	// Checked here rather than left to the first 401. An expired token restored silently produces a
	// game that looks signed in and refuses everything, which is the least explicable state to be
	// in -- and the login screen exists precisely to be shown instead.
	if (Restored.ExpiresAt <= FDateTime::UtcNow())
	{
		UE_LOG(LogSpaceMMOBackend, Log,
			TEXT("Remembered session expired at %s; asking again."), *Restored.ExpiresAt.ToIso8601());

		IFileManager::Get().Delete(*RememberedSessionPath());

		return false;
	}

	Session = Restored;

	UE_LOG(LogSpaceMMOBackend, Log,
		TEXT("Restored a remembered session for account %d."), Session.AccountId);

	OnSessionChanged.Broadcast(true);

	return true;
}

void USpaceMMOBackendClient::SignOut()
{
	IFileManager::Get().Delete(*RememberedSessionPath());

	LogOut();
}

void USpaceMMOBackendClient::LogOut()
{
	if (!Session.IsValid())
	{
		return;
	}

	Session = FBackendSession();
	Characters.Reset();
	Skills.Reset();
	Inventory.Reset();
	RepairQuotes.Reset();
	RepairQuotesStationId = 0;
	SelectedCharacterId = 0;

	OnSessionChanged.Broadcast(false);
}

void USpaceMMOBackendClient::FetchCharacters()
{
	Send(
		TEXT("GET"),
		TEXT("/characters/"),
		FString(),
		true,
		[this](const FString& Body)
		{
			if (FSpaceMMOBackendProtocol::ParseCharacterList(Body, Characters))
			{
				OnCharactersLoaded.Broadcast();
			}
		});
}

void USpaceMMOBackendClient::CreateCharacter(const FString& Name, const EBackendRace Race)
{
	Send(
		TEXT("POST"),
		TEXT("/characters/"),
		FSpaceMMOBackendProtocol::MakeCreateCharacterBody(Name, Race),
		true,
		[this](const FString& Body)
		{
			FBackendCharacter Created;

			FSpaceMMOBackendProtocol::ParseCreatedCharacter(Body, Created);

			const int32 CreatedId = Created.Id;

			// Refetched rather than appending the response. The server decides faction and
			// starting body, and re-reading the list is how the client stays a mirror of the
			// server's view rather than a second opinion about it.
			//
			// And announced only once that list has arrived, so whoever plays the new character
			// next finds it there. A one-off request rather than FetchCharacters, because that
			// broadcasts OnCharactersLoaded, which the controller reads as "signed in, now choose".
			Send(
				TEXT("GET"),
				TEXT("/characters/"),
				FString(),
				true,
				[this, CreatedId](const FString& ListBody)
				{
					FSpaceMMOBackendProtocol::ParseCharacterList(ListBody, Characters);

					OnCharacterCreated.Broadcast(CreatedId);
				});
		},
		FString(),
		[this](const FBackendFailure& Failure)
		{
			OnCharacterRefused.Broadcast(Failure.Message);
		});
}

void USpaceMMOBackendClient::FetchRaces()
{
	Send(
		TEXT("GET"),
		TEXT("/world/races"),
		FString(),
		false,
		[this](const FString& Body)
		{
			TArray<FBackendRace> Parsed;

			if (FSpaceMMOBackendProtocol::ParseRaces(Body, Parsed))
			{
				Races = MoveTemp(Parsed);

				OnRacesLoaded.Broadcast();
			}
		});
}

void USpaceMMOBackendClient::SelectCharacter(const int32 CharacterId)
{
	// Cleared only when the character actually changes. Calling this again for the same character is
	// a refresh, and a refresh that empties the arrays first leaves the panel blank for a whole round
	// trip — twice over, since skills and inventory answer separately. Gathering refreshes on every
	// successful press, so that flicker would be the normal state of the display rather than a rare
	// one.
	if (CharacterId != SelectedCharacterId)
	{
		Skills.Reset();
		Inventory.Reset();
		RepairQuotes.Reset();
		RepairQuotesStationId = 0;
	}

	SelectedCharacterId = CharacterId;

	// Parsed into a local and swapped in whole. Parsing straight into the live array would leave it
	// briefly half-filled, which is the same flicker by a slower route. A failed request keeps the
	// previous answer, which is the better of the two lies available: stale is closer to true than
	// empty, and the request that follows will correct it.
	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/characters/%d/skills"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			TArray<FBackendSkill> Parsed;

			FSpaceMMOBackendProtocol::ParseSkills(Body, Parsed);

			Skills = MoveTemp(Parsed);

			OnCharacterStateLoaded.Broadcast();
		});

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/characters/%d/inventory"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			TArray<FBackendInventoryItem> Parsed;
			TArray<FBackendItemInstance> ParsedInstances;
			TArray<FBackendInventoryContainer> ParsedContainers;

			FSpaceMMOBackendProtocol::ParseInventory(
				Body, Parsed, ParsedInstances, ParsedContainers);

			Inventory = MoveTemp(Parsed);
			ItemInstances = MoveTemp(ParsedInstances);
			Containers = MoveTemp(ParsedContainers);

			OnCharacterStateLoaded.Broadcast();
		});
}

void USpaceMMOBackendClient::FetchRecipes()
{
	Send(
		TEXT("GET"),
		TEXT("/industry/recipes"),
		FString(),
		false,
		[this](const FString& Body)
		{
			TArray<FBackendRecipe> Parsed;

			FSpaceMMOBackendProtocol::ParseRecipes(Body, Parsed);

			Recipes = MoveTemp(Parsed);

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Loaded %d recipe(s)."), Recipes.Num());

			OnIndustryChanged.Broadcast();
		});
}

void USpaceMMOBackendClient::FetchJobs(const int32 CharacterId)
{
	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/industry/jobs?characterId=%d"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			// Swapped in whole rather than parsed into the live array, matching skills and
			// inventory: a half-filled list is a flicker, and this one refreshes on a timer.
			TArray<FBackendIndustryJob> Parsed;

			FSpaceMMOBackendProtocol::ParseIndustryJobs(Body, Parsed);

			Jobs = MoveTemp(Parsed);

			OnIndustryChanged.Broadcast();
		});
}

void USpaceMMOBackendClient::TransferStack(
	const int32 CharacterId,
	const int64 FromInventoryId,
	const int64 ToInventoryId,
	const int32 ItemDefId,
	const int32 Quantity,
	const EBackendItemStyle Style,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		FString::Printf(TEXT("/characters/%d/inventory/transfer"), CharacterId),
		FSpaceMMOBackendProtocol::MakeTransferBody(
			FromInventoryId, ToInventoryId, ItemDefId, Quantity, Style),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				// Asked for, not applied locally. The server decided what actually moved -- a
				// partial stack, a refusal on the last unit -- and its answer is the only one worth
				// showing.
				Self->SelectCharacter(CharacterId);
			}
		},
		FString(),
		MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::TransferInstance(
	const int32 CharacterId,
	const int64 ItemInstanceId,
	const int64 ToInventoryId,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		FString::Printf(TEXT("/characters/%d/inventory/transfer-instance"), CharacterId),
		FSpaceMMOBackendProtocol::MakeTransferInstanceBody(ItemInstanceId, ToInventoryId),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->SelectCharacter(CharacterId);
			}
		},
		FString(),
		MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::Equip(
	const int32 CharacterId,
	const int64 ItemInstanceId,
	const TOptional<EBackendEquipmentSlot> Slot,
	TFunction<void(const FBackendFailure&)> OnFailure,
	TFunction<void()> OnEquipped)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		FString::Printf(TEXT("/characters/%d/equipment/equip"), CharacterId),
		FSpaceMMOBackendProtocol::MakeEquipBody(ItemInstanceId, Slot),
		true,
		[WeakThis, CharacterId, OnEquipped = MoveTemp(OnEquipped)](const FString&)
		{
			// Refetched, as a transfer is: a swap moved two items, and only the server knows where the second went.
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->SelectCharacter(CharacterId);
			}

			if (OnEquipped)
			{
				OnEquipped();
			}
		},
		FString(),
		MoveTemp(OnFailure));
}

namespace
{
	FString WeaponTreePath(const int32 CharacterId, const FString& SkillKey, const TCHAR* What)
	{
		return FString::Printf(TEXT("/characters/%d/weapons/%s/tree/%s"), CharacterId, *SkillKey, What);
	}

	/** What all three of a weapon tree's calls do with an answer, which is the same one. */
	TFunction<void(const FString&)> ReadsBuild(TFunction<void(const FBackendWeaponBuild&)> OnBuild)
	{
		return [OnBuild = MoveTemp(OnBuild)](const FString& ResponseBody)
		{
			FBackendWeaponBuild Build;

			if (FSpaceMMOBackendProtocol::ParseWeaponBuild(ResponseBody, Build) && OnBuild)
			{
				OnBuild(Build);
			}
		};
	}
}

void USpaceMMOBackendClient::FetchWeaponBuild(
	const int32 CharacterId,
	const FString& SkillKey,
	TFunction<void(const FBackendWeaponBuild&)> OnBuild,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	Send(TEXT("GET"), WeaponTreePath(CharacterId, SkillKey, TEXT("")), FString(), true, ReadsBuild(MoveTemp(OnBuild)),
		FString(), MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::ApplyWeaponBuild(
	const int32 CharacterId,
	const FString& SkillKey,
	const TArray<FString>& Take,
	const TOptional<TArray<FString>>& Equipped,
	TFunction<void(const FBackendWeaponBuild&)> OnBuild,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	Send(TEXT("POST"), WeaponTreePath(CharacterId, SkillKey, TEXT("apply")),
		FSpaceMMOBackendProtocol::MakeWeaponBuildApplyBody(Take, Equipped), true, ReadsBuild(MoveTemp(OnBuild)),
		FString(), MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::ResetWeaponBuild(
	const int32 CharacterId,
	const FString& SkillKey,
	const int64 PriceMinorUnits,
	TFunction<void(const FBackendWeaponBuild&)> OnBuild,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	Send(TEXT("POST"), WeaponTreePath(CharacterId, SkillKey, TEXT("reset")),
		FString::Printf(TEXT("{\"resetMinorUnits\":%lld}"), PriceMinorUnits), true, ReadsBuild(MoveTemp(OnBuild)),
		FString(), MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::Unequip(
	const int32 CharacterId,
	const EBackendEquipmentSlot Slot,
	const int64 ToInventoryId,
	TFunction<void(const FBackendFailure&)> OnFailure)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		FString::Printf(TEXT("/characters/%d/equipment/unequip"), CharacterId),
		FSpaceMMOBackendProtocol::MakeUnequipBody(Slot, ToInventoryId),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->SelectCharacter(CharacterId);
			}
		},
		FString(),
		MoveTemp(OnFailure));
}

void USpaceMMOBackendClient::StartJob(
	const int32 CharacterId, const int32 RecipeId, const int32 StationId, const int32 Runs)
{
	StartJobInStyle(CharacterId, RecipeId, StationId, Runs, TOptional<EBackendItemStyle>());
}

void USpaceMMOBackendClient::StartJobInStyle(
	const int32 CharacterId,
	const int32 RecipeId,
	const int32 StationId,
	const int32 Runs,
	const TOptional<EBackendItemStyle> MainInputStyle)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/industry/jobs"),
		FSpaceMMOBackendProtocol::MakeStartJobBody(CharacterId, RecipeId, StationId, Runs, MainInputStyle),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->OnIndustryMessage.Broadcast(TEXT("Job started"), true);

				// Refetched rather than assumed. The server decided when this finishes, and its
				// answer is the only one the claim will be judged against.
				Self->FetchJobs(CharacterId);

				// The fee comes out of the balance at start, so the wallet is stale the instant this
				// succeeds. Without this the displayed credits only moved when something else
				// happened to refresh them -- gathering did, crafting did not -- so the number drifted
				// further from the truth with every job and looked frozen rather than wrong.
				Self->FetchCharacters();
			}
		});
}

void USpaceMMOBackendClient::ClaimJob(const int32 CharacterId, const int64 JobId)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/industry/jobs/claim"),
		FSpaceMMOBackendProtocol::MakeClaimJobBody(CharacterId, JobId),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->OnIndustryMessage.Broadcast(TEXT("Job claimed"), true);

				Self->FetchJobs(CharacterId);

				// The outputs landed in the hangar, so the panel's holdings are now stale — and a
				// craft objective may have advanced on the server without anything here noticing.
				Self->SelectCharacter(CharacterId);
				Self->FetchQuests(CharacterId);

				// Claiming does not move credits today. Refreshed anyway, because the rule worth
				// following is that anything which *might* touch the wallet refreshes it: a stale
				// balance is invisible until a refusal contradicts it, which is far too late to
				// work out which action forgot.
				Self->FetchCharacters();
			}
		});
}

void USpaceMMOBackendClient::FetchRepairs(const int32 CharacterId, const int32 StationId)
{
	// Send says nothing to the callbacks with no session, so a repair waiting on this list would wait forever.
	if (!Session.IsValid())
	{
		SettleRepair();

		return;
	}

	const int32 Asked = ++RepairsAsked;

	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/industry/repairs?characterId=%d&stationId=%d"), CharacterId, StationId),
		FString(),
		true,
		[WeakThis, StationId, Asked](const FString& Body)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			// Only the newest. A poll asked just before a repair can land after the list that followed it,
			// and would put the repaired row back on screen.
			if (Self == nullptr || Asked != Self->RepairsAsked)
			{
				return;
			}

			TArray<FBackendRepairQuote> Parsed;

			if (FSpaceMMOBackendProtocol::ParseRepairQuotes(Body, Parsed))
			{
				Self->RepairQuotes = MoveTemp(Parsed);
				Self->RepairQuotesStationId = StationId;
			}

			Self->SettleRepair();

			Self->OnIndustryChanged.Broadcast();
		},
		FString(),
		[WeakThis, Asked](const FBackendFailure& Failure)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr || Asked != Self->RepairsAsked)
			{
				return;
			}

			Self->SettleRepair();

			// Anything else is a passing failure, and the last list is still the best there is.
			if (Failure.Reason == TEXT("not_docked"))
			{
				Self->RepairQuotes.Reset();
				Self->RepairQuotesStationId = 0;
			}

			Self->OnIndustryChanged.Broadcast();
		});
}

void USpaceMMOBackendClient::SettleRepair()
{
	if (bRepairAnswered)
	{
		bRepairAnswered = false;
		bRepairInFlight = false;
	}
}

void USpaceMMOBackendClient::RepairItem(
	const int32 CharacterId,
	const int32 StationId,
	const int64 ItemInstanceId,
	TFunction<void(const FBackendRepairResult&)> OnRepaired,
	TFunction<void(const FBackendFailure&)> OnRefused)
{
	if (bRepairInFlight || !Session.IsValid())
	{
		return;
	}

	bRepairInFlight = true;

	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/industry/repairs"),
		FSpaceMMOBackendProtocol::MakeRepairBody(CharacterId, StationId, ItemInstanceId),
		true,
		[WeakThis, CharacterId, StationId, OnRepaired](const FString& Body)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			Self->bRepairAnswered = true;

			FBackendRepairResult Result;

			// The server has done it by now, so a body that will not parse still refreshes everything below. What
			// is lost is the sentence and the loadout refresh, which is why it says so.
			if (!FSpaceMMOBackendProtocol::ParseRepairResult(Body, Result))
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Repair: done, but the answer could not be read: %s"), *Body);
			}
			else if (OnRepaired)
			{
				OnRepaired(Result);
			}

			Self->FetchRepairs(CharacterId, StationId);

			// The item's condition, and the materials it took, are the inventory's.
			Self->SelectCharacter(CharacterId);

			// And the credits it took: anything that might touch the wallet refreshes it (ClaimJob says why).
			Self->FetchCharacters();
		},
		FString(),
		[WeakThis, CharacterId, StationId, OnRefused](const FBackendFailure& Failure)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			Self->bRepairAnswered = true;

			if (OnRefused)
			{
				OnRefused(Failure);
			}

			Self->FetchRepairs(CharacterId, StationId);
		});
}

void USpaceMMOBackendClient::SellToFaction(
	const int32 CharacterId, const int32 StationId, const int32 ItemDefId, const int32 Quantity)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/market/faction-orders/sell"),
		FString::Printf(
			TEXT("{\"characterId\":%d,\"stationId\":%d,\"itemDefId\":%d,\"quantity\":%d}"),
			CharacterId, StationId, ItemDefId, Quantity),
		true,
		[WeakThis, CharacterId](const FString& Body)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			int32 Sold = 0;
			int64 Paid = 0;

			FSpaceMMOBackendProtocol::ParseFactionSale(Body, Sold, Paid);

			// Reports what the server did, not what was asked for. The daily faucet budget can cut
			// a sale short, and a message that echoed the request would tell a player they had sold
			// material that is still sitting in their hangar.
			Self->OnIndustryMessage.Broadcast(
				Sold > 0
					? FString::Printf(
						TEXT("Sold %d for %s cr"), Sold, *FSpaceMMOBackendProtocol::FormatCredits(Paid))
					: FString(TEXT("Faction bought nothing - daily limit reached")),
				Sold > 0);

			Self->SelectCharacter(CharacterId);
			Self->FetchCharacters();
		});
}

void USpaceMMOBackendClient::FetchBook(const int32 StationId, const int32 ItemDefId)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	// Sent so the server can mark the player's own rows. Authenticated for the same reason -- the
	// book is public, but answering "is this order yours?" for an arbitrary character would not be.
	const FString Mine = SelectedCharacterId != 0
		? FString::Printf(TEXT("&characterId=%d"), SelectedCharacterId)
		: FString();

	Send(
		TEXT("GET"),
		FString::Printf(
			TEXT("/market/book?stationId=%d&itemDefId=%d%s"), StationId, ItemDefId, *Mine),
		FString(),
		SelectedCharacterId != 0,
		[WeakThis, ItemDefId](const FString& Body)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			TArray<FBackendBookEntry> Parsed;

			FSpaceMMOBackendProtocol::ParseBook(Body, Parsed);

			Self->Book = MoveTemp(Parsed);

			// Recorded alongside, so a book that arrives after the player has moved on is known to
			// be for the wrong item rather than displayed as the right one's. Two requests in
			// flight can land in either order.
			Self->BookItemDefId = ItemDefId;

			Self->OnIndustryChanged.Broadcast();
		});
}

void USpaceMMOBackendClient::FetchMarketListings(const int32 StationId, const FString& Search)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	// Escaped, because a search box accepts whatever somebody types and an ampersand or a space
	// would otherwise end the query string early or produce a malformed URL.
	const FString Query = Search.IsEmpty()
		? FString()
		: FString::Printf(TEXT("&search=%s"), *FGenericPlatformHttp::UrlEncode(Search));

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/market/listings?stationId=%d%s"), StationId, *Query),
		FString(),
		false,
		[WeakThis](const FString& Body)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				TArray<FBackendMarketListing> Parsed;

				FSpaceMMOBackendProtocol::ParseMarketListings(Body, Parsed);

				Self->MarketListings = MoveTemp(Parsed);

				Self->OnCharacterStateLoaded.Broadcast();
			}
		});
}

void USpaceMMOBackendClient::PlaceOrder(
	const int32 CharacterId,
	const int32 StationId,
	const int32 ItemDefId,
	const EBackendOrderSide Side,
	const int64 LimitPriceMinorUnits,
	const int32 Quantity)
{
	PlaceOrderInStyle(
		CharacterId, StationId, ItemDefId, Side, LimitPriceMinorUnits, Quantity, TOptional<EBackendItemStyle>());
}

void USpaceMMOBackendClient::PlaceOrderInStyle(
	const int32 CharacterId,
	const int32 StationId,
	const int32 ItemDefId,
	const EBackendOrderSide Side,
	const int64 LimitPriceMinorUnits,
	const int32 Quantity,
	const TOptional<EBackendItemStyle> Style)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/market/orders"),
		FSpaceMMOBackendProtocol::MakePlaceOrderBody(
			CharacterId, StationId, ItemDefId, Side, LimitPriceMinorUnits, Quantity, Style),
		true,
		[WeakThis, CharacterId, StationId, ItemDefId, Side](const FString&)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			Self->OnIndustryMessage.Broadcast(
				Side == EBackendOrderSide::Sell ? TEXT("Listed for sale") : TEXT("Buy order placed"),
				true);

			// An order can match the instant it is placed, so goods, credits and the book can all
			// have changed by the time this returns. Asking for all three is cheaper than reasoning
			// about which of them a fill touched.
			Self->SelectCharacter(CharacterId);
			Self->FetchCharacters();
			Self->FetchBook(StationId, ItemDefId);

			// And the player's own list, because what they just placed belongs on it -- whether it
			// rested whole, filled in part, or vanished into an existing order.
			Self->FetchMyOrders(CharacterId);
		});
}

void USpaceMMOBackendClient::FetchMyOrders(const int32 CharacterId)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/market/my-orders?characterId=%d"), CharacterId),
		FString(),
		true,
		[WeakThis](const FString& Body)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				TArray<FBackendMyOrder> Parsed;

				FSpaceMMOBackendProtocol::ParseMyOrders(Body, Parsed);

				Self->MyOrders = MoveTemp(Parsed);

				Self->OnCharacterStateLoaded.Broadcast();
			}
		});
}

void USpaceMMOBackendClient::SummonShip(
	const int32 CharacterId, const int64 HullItemInstanceId, const FString& ShipName)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/ships/summon"),
		FSpaceMMOBackendProtocol::MakeSummonShipBody(CharacterId, HullItemInstanceId),
		true,
		[WeakThis, CharacterId, ShipName](const FString&)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			// Named, and only on the answer. Saying it on the press would announce a ship for
			// every refusal too -- standing at a market, owning nothing, undocked -- and those are
			// exactly the cases a player most needs told the truth about.
			Self->OnShipSummoned.Broadcast(ShipName);

			// Both have moved: the hull now sits in this station's hangar, and the character has an
			// active ship it did not have. Asked for rather than adjusted here -- a client that
			// guessed would be inventing rows the server owns.
			Self->SelectCharacter(CharacterId);
			Self->FetchCharacters();
		});
}

void USpaceMMOBackendClient::CancelOrder(const int32 CharacterId, const int64 OrderId)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/market/orders/cancel"),
		FSpaceMMOBackendProtocol::MakeCancelOrderBody(CharacterId, OrderId),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			Self->OnIndustryMessage.Broadcast(TEXT("Order withdrawn"), true);

			// Cancelling returns escrow to a balance or goods to a hangar, so both the list and what
			// the character owns have moved. Asked for rather than adjusted here: the server decides
			// how much came back, and a client that guessed would be wrong on a partly filled order.
			Self->FetchMyOrders(CharacterId);
			Self->SelectCharacter(CharacterId);
			Self->FetchCharacters();
		});
}

void USpaceMMOBackendClient::FetchQuests(const int32 CharacterId)
{
	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/quests/journal/%d"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			TArray<FBackendJournalEntry> Parsed;

			FSpaceMMOBackendProtocol::ParseJournal(Body, Parsed);

			Journal = MoveTemp(Parsed);

			OnIndustryChanged.Broadcast();
		});

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/quests/available/%d"), CharacterId),
		FString(),
		true,
		[this](const FString& Body)
		{
			TArray<FBackendAvailableQuest> Parsed;

			FSpaceMMOBackendProtocol::ParseAvailableQuests(Body, Parsed);

			AvailableQuests = MoveTemp(Parsed);

			OnIndustryChanged.Broadcast();
		});
}

void USpaceMMOBackendClient::TurnInQuest(const int32 CharacterId, const FString& QuestKey)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/quests/turn-in"),
		FSpaceMMOBackendProtocol::MakeAcceptQuestBody(CharacterId, QuestKey),
		true,
		[WeakThis, CharacterId](const FString&)
		{
			USpaceMMOBackendClient* Self = WeakThis.Get();

			if (Self == nullptr)
			{
				return;
			}

			// Everything the payout moved, asked for rather than adjusted here: the balance, the
			// skill the quest rewards, the journal, and whatever becomes available next. A client
			// that added the numbers itself would be guessing at a faucet cap it cannot see.
			Self->SelectCharacter(CharacterId);
			Self->FetchCharacters();
			Self->FetchQuests(CharacterId);
		});
}

void USpaceMMOBackendClient::AcceptQuest(const int32 CharacterId, const FString& QuestKey)
{
	TWeakObjectPtr<USpaceMMOBackendClient> WeakThis(this);

	Send(
		TEXT("POST"),
		TEXT("/quests/accept"),
		FSpaceMMOBackendProtocol::MakeAcceptQuestBody(CharacterId, QuestKey),
		true,
		[WeakThis, CharacterId, QuestKey](const FString&)
		{
			if (USpaceMMOBackendClient* Self = WeakThis.Get())
			{
				Self->OnIndustryMessage.Broadcast(
					FString::Printf(TEXT("Accepted %s"), *QuestKey), true);

				// Both lists change: the quest leaves the available list and joins the journal.
				Self->FetchQuests(CharacterId);
			}
		});
}

void USpaceMMOBackendClient::ResolveCharacterAsServer(
	const FString& Token, const int32 ClaimedCharacterId, FOnCharacterResolved OnResolved)
{
	if (ServiceSecret.IsEmpty())
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Cannot identify players: this machine holds no service credential."));

		OnResolved.ExecuteIfBound(FBackendResolvedCharacter());

		return;
	}

	// The token goes in the body rather than the URL, matching the API: URLs reach access logs.
	const FString Body = FString::Printf(
		TEXT("{\"token\":\"%s\",\"characterId\":%d}"),
		*Token.ReplaceCharWithEscapedChar(),
		ClaimedCharacterId);

	Send(
		TEXT("POST"),
		TEXT("/accounts/resolve-character"),
		Body,
		false,
		[OnResolved](const FString& ResponseBody)
		{
			FBackendResolvedCharacter Resolved;

			if (!FSpaceMMOBackendProtocol::ParseResolvedCharacter(ResponseBody, Resolved))
			{
				OnResolved.ExecuteIfBound(FBackendResolvedCharacter());

				return;
			}

			OnResolved.ExecuteIfBound(Resolved);
		},
		ServiceSecret);
}

void USpaceMMOBackendClient::RecordWhereaboutsAsServer(
	const int32 CharacterId, const FVector& PositionKilometres, const bool bFlying)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0)
	{
		return;
	}

	// Refused here rather than sent and refused there. A NaN cannot be written as JSON at all --
	// it would go out as the literal text "nan" and be rejected as a malformed body -- so a fault
	// upstream would present as a silent failure to save rather than as anything anybody could
	// read. The API keeps its own guard for the same reason; this one exists so the log says so.
	if (PositionKilometres.ContainsNaN())
	{
		UE_LOG(LogSpaceMMOBackend, Warning,
			TEXT("Refusing to record where character %d is: %s is not a position."),
			CharacterId, *PositionKilometres.ToString());

		return;
	}

	// Nine decimal places on a value in kilometres, which is finer than anything can be measured
	// and deliberately so. Default %f gives six, and %g gives six significant figures -- which at
	// system scale is tens of metres, and a returning player standing tens of metres from where
	// they left is a bug nobody would think to look for in a format string.
	const FString Body = FString::Printf(
		TEXT("{\"characterId\":%d,\"x\":%.9f,\"y\":%.9f,\"z\":%.9f,\"flying\":%s}"),
		CharacterId,
		PositionKilometres.X,
		PositionKilometres.Y,
		PositionKilometres.Z,
		bFlying ? TEXT("true") : TEXT("false"));

	Send(TEXT("POST"), TEXT("/whereabouts"), Body, false, nullptr, ServiceSecret);
}

void USpaceMMOBackendClient::FetchActiveShipAsServer(
	const int32 CharacterId, FOnActiveShipResolved OnResolved)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0)
	{
		OnResolved.ExecuteIfBound(FBackendActiveShip());

		return;
	}

	Send(
		TEXT("GET"),
		FString::Printf(TEXT("/ships/%d/active"), CharacterId),
		FString(),
		false,
		[OnResolved](const FString& Body)
		{
			FBackendActiveShip Ship;

			FSpaceMMOBackendProtocol::ParseActiveShip(Body, Ship);

			OnResolved.ExecuteIfBound(Ship);
		},
		ServiceSecret);
}

void USpaceMMOBackendClient::BoardAsServer(
	const int32 CharacterId, const int64 HullItemInstanceId)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0 || HullItemInstanceId <= 0)
	{
		return;
	}

	Send(
		TEXT("POST"),
		TEXT("/ships/board"),
		FString::Printf(
			TEXT("{\"characterId\":%d,\"hullItemInstanceId\":%lld}"),
			CharacterId,
			HullItemInstanceId),
		false,
		nullptr,
		ServiceSecret);
}

void USpaceMMOBackendClient::DisembarkAsServer(const int32 CharacterId)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0)
	{
		return;
	}

	// Sent even when the server believes nobody was aboard, because the service is idempotent for
	// the reason undocking is: a ship is left in ways nobody sends a message about, and the cost of
	// one redundant request is far below the cost of a hold that stays open on a planet.
	Send(
		TEXT("POST"),
		TEXT("/ships/disembark"),
		FString::Printf(TEXT("{\"characterId\":%d}"), CharacterId),
		false,
		nullptr,
		ServiceSecret);
}

void USpaceMMOBackendClient::StowAsServer(
	const int32 CharacterId, const int64 HullItemInstanceId, const int32 StationId)
{
	// A hull id of zero is the prop nobody owns. Parking it would name whichever hull the backend
	// thought was active and move a ship the player is nowhere near.
	if (ServiceSecret.IsEmpty() || CharacterId == 0 || HullItemInstanceId <= 0 || StationId == 0)
	{
		return;
	}

	Send(
		TEXT("POST"),
		TEXT("/ships/stow"),
		FString::Printf(
			TEXT("{\"characterId\":%d,\"hullItemInstanceId\":%lld,\"stationId\":%d}"),
			CharacterId,
			HullItemInstanceId,
			StationId),
		false,
		[CharacterId, StationId](const FString&)
		{
			UE_LOG(LogSpaceMMOBackend, Log,
				TEXT("Character %d's ship is in station %d's hangar."), CharacterId, StationId);
		},
		ServiceSecret);
}

void USpaceMMOBackendClient::RecordShipWhereaboutsAsServer(
	const int32 CharacterId, const int64 HullItemInstanceId, const FVector& Kilometres)
{
	if (ServiceSecret.IsEmpty() || CharacterId == 0 || HullItemInstanceId <= 0)
	{
		return;
	}

	// Seventeen significant figures, the same as the character's whereabouts and for the same
	// reason: a position rounded to what %f prints moves a ship by a hundred metres, which is the
	// whole docking ring.
	Send(
		TEXT("POST"),
		TEXT("/ships/whereabouts"),
		FString::Printf(
			TEXT("{\"characterId\":%d,\"hullItemInstanceId\":%lld,")
			TEXT("\"systemX\":%.17g,\"systemY\":%.17g,\"systemZ\":%.17g}"),
			CharacterId,
			HullItemInstanceId,
			Kilometres.X,
			Kilometres.Y,
			Kilometres.Z),
		false,
		nullptr,
		ServiceSecret);
}

void USpaceMMOBackendClient::FetchBodies()
{
	Bodies.Reset();

	Send(
		TEXT("GET"),
		TEXT("/world/bodies"),
		FString(),
		false,
		[this](const FString& Body)
		{
			FSpaceMMOBackendProtocol::ParseBodies(Body, Bodies);

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Loaded %d body/bodies."), Bodies.Num());

			OnBodiesLoaded.Broadcast();
		});
}

bool USpaceMMOBackendClient::FindBodyByKey(const FString& Key, FBackendBody& OutBody) const
{
	for (const FBackendBody& Body : Bodies)
	{
		if (Body.Key == Key)
		{
			OutBody = Body;

			return true;
		}
	}

	return false;
}

void USpaceMMOBackendClient::FetchStations()
{
	Stations.Reset();

	// Unauthenticated, like the deposits and the order book: where you can dock is not a secret,
	// and this has to work on a dedicated server, which holds no session at all.
	Send(
		TEXT("GET"),
		TEXT("/world/stations"),
		FString(),
		false,
		[this](const FString& Body)
		{
			FSpaceMMOBackendProtocol::ParseStations(Body, Stations);

			int32 Placed = 0;

			for (const FBackendStation& Station : Stations)
			{
				Placed += Station.bPlaced ? 1 : 0;
			}

			// Both numbers, because they differ exactly when content is unfinished, and a station
			// that cannot be docked at is worth noticing before somebody flies to it.
			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Loaded %d station(s), %d placed."),
				Stations.Num(), Placed);

			OnStationsLoaded.Broadcast();
		});
}

void USpaceMMOBackendClient::FetchCreatures()
{
	Send(
		TEXT("GET"),
		TEXT("/world/creatures"),
		FString(),
		false,
		[this](const FString& Body)
		{
			if (!FSpaceMMOBackendProtocol::ParseCreatures(Body, CreatureKinds, CreatureZones))
			{
				UE_LOG(LogSpaceMMOBackend, Warning, TEXT("Creatures: /world/creatures answered something unreadable."));
			}

			int32 Creatures = 0;

			for (const FBackendCreatureZone& Zone : CreatureZones)
			{
				Creatures += Zone.Count;
			}

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Creatures: loaded %d kind(s) and %d zone(s), %d creature(s) in all."),
				CreatureKinds.Num(), CreatureZones.Num(), Creatures);

			OnCreaturesLoaded.Broadcast();
		});
}

void USpaceMMOBackendClient::FetchDeposits()
{
	Deposits.Reset();

	// bAuthenticated is false. The world endpoints are public, so this works before anyone has
	// logged in and works on a dedicated server, which holds no session at all.
	Send(
		TEXT("GET"),
		TEXT("/world/nodes"),
		FString(),
		false,
		[this](const FString& Body)
		{
			FSpaceMMOBackendProtocol::ParseResourceNodes(Body, Deposits);

			// How many bodies they span, because the count alone cannot tell "every world has
			// ore" from "the old one-body fetch is back": ten deposits on one body and ten across
			// five read the same until somebody flies to Ares.
			TSet<int32> BodiesWithOre;

			for (const FBackendResourceNode& Deposit : Deposits)
			{
				BodiesWithOre.Add(Deposit.BodyId);
			}

			UE_LOG(LogSpaceMMOBackend, Log, TEXT("Loaded %d deposit(s) across %d body/bodies."),
				Deposits.Num(), BodiesWithOre.Num());

			OnDepositsLoaded.Broadcast();
		});
}

#if !UE_BUILD_SHIPPING
void USpaceMMOBackendClient::UseSampleDataForLook()
{
	// Borlash, docked.
	FBackendStation Borlash;
	Borlash.Id = 1;
	Borlash.Key = TEXT("station_capital_hub");
	Borlash.Name = TEXT("Borlash");
	Borlash.Kind = TEXT("Capital");

	Stations.RemoveAll([](const FBackendStation& Station) { return Station.Id == 1; });
	Stations.Add(Borlash);
	DockedStationId = Borlash.Id;

	// Three places to keep things: on the character, in the ship, in Borlash's hangar.
	Containers.Reset();

	auto Container = [this](const int64 Id, const EBackendInventoryKind Kind, const int32 Station)
	{
		FBackendInventoryContainer Made;
		Made.InventoryId = Id;
		Made.Kind = Kind;
		Made.StationId = Station;
		Containers.Add(Made);
	};

	Container(1, EBackendInventoryKind::CharacterCarried, 0);
	Container(2, EBackendInventoryKind::ShipHold, 0);
	Container(3, EBackendInventoryKind::StationHangar, Borlash.Id);
	Container(4, EBackendInventoryKind::Equipped, 0);

	Inventory.Reset();

	auto Stack = [this](const int64 Container, const int32 ItemDefId, const TCHAR* Name, const int32 Quantity,
		const EBackendInventoryKind Kind, const int32 Station)
	{
		FBackendInventoryItem Made;
		Made.InventoryId = Container;
		Made.ItemDefId = ItemDefId;
		Made.Name = Name;
		Made.ItemKey = FString(Name).ToLower().Replace(TEXT(" "), TEXT("_"));
		Made.Quantity = Quantity;
		Made.Kind = Kind;
		Made.StationId = Station;
		Inventory.Add(Made);
	};

	Stack(1, 2, TEXT("Ferrite Ore"), 12, EBackendInventoryKind::CharacterCarried, 0);
	Stack(2, 1, TEXT("Scrap Alloy"), 120, EBackendInventoryKind::ShipHold, 0);
	Stack(2, 2, TEXT("Ferrite Ore"), 48, EBackendInventoryKind::ShipHold, 0);
	Stack(3, 3, TEXT("Ferrite Plate"), 30, EBackendInventoryKind::StationHangar, Borlash.Id);
	Stack(3, 8, TEXT("Composite Frame"), 4, EBackendInventoryKind::StationHangar, Borlash.Id);
	Stack(3, 11, TEXT("Shuttle Hull Section"), 2, EBackendInventoryKind::StationHangar, Borlash.Id);
	Stack(3, 10, TEXT("Crude Thruster"), 1, EBackendInventoryKind::StationHangar, Borlash.Id);

	// Enough in the hangar for three runs of plate, so the Industry tab's count has somewhere to go.
	Stack(3, 2, TEXT("Ferrite Ore"), 34, EBackendInventoryKind::StationHangar, Borlash.Id);
	Stack(3, 1, TEXT("Scrap Alloy"), 18, EBackendInventoryKind::StationHangar, Borlash.Id);

	// Industry: three recipes, one job finished and one running.
	Recipes.Reset();

	auto Recipe = [this](const int32 Id, const TCHAR* Output, const int32 Quantity, const TCHAR* Skill, const int32 Level,
		const int32 Seconds, const TArray<TPair<const TCHAR*, int32>>& Inputs)
	{
		FBackendRecipe Made;
		Made.Id = Id;
		Made.Key = FString(Output).ToLower().Replace(TEXT(" "), TEXT("_"));
		Made.OutputName = Output;
		Made.OutputQuantity = Quantity;
		Made.SkillName = Skill;
		Made.RequiredLevel = Level;
		Made.JobSeconds = Seconds;

		for (const TPair<const TCHAR*, int32>& Input : Inputs)
		{
			FBackendRecipeInput Line;
			Line.Name = Input.Key;
			Line.ItemKey = FString(Input.Key).ToLower().Replace(TEXT(" "), TEXT("_"));
			Line.Quantity = Input.Value;
			Made.Inputs.Add(Line);
		}

		Recipes.Add(Made);
	};

	Recipe(1, TEXT("Ferrite Plate"), 2, TEXT("Refining"), 2, 40, {{TEXT("Ferrite Ore"), 10}, {TEXT("Scrap Alloy"), 6}});
	// Four inputs this hangar has none of, as Joe's playtest found on Composite Frame (3 October).
	Recipe(2, TEXT("Composite Frame"), 1, TEXT("Shipcrafting"), 20, 1800,
		{{TEXT("Ferric Regolith"), 10}, {TEXT("Grimhold Slag"), 10}, {TEXT("Terran Ferrite"), 10}, {TEXT("Luminous Amber"), 10}});
	Recipe(3, TEXT("Crude Thruster"), 1, TEXT("Shipcrafting"), 3, 120, {{TEXT("Composite Frame"), 2}});

	Jobs.Reset();

	FBackendIndustryJob Done;
	Done.Id = 71;
	Done.RecipeKey = TEXT("ferrite_plate");
	Done.OutputName = TEXT("Ferrite Plate");
	Done.OutputQuantityTotal = 2;
	Done.Runs = 1;
	Done.bIsClaimable = true;
	Jobs.Add(Done);

	FBackendIndustryJob Running;
	Running.Id = 72;
	Running.RecipeKey = TEXT("composite_frame");
	Running.OutputName = TEXT("Composite Frame");
	Running.OutputQuantityTotal = 1;
	Running.Runs = 1;
	Running.SecondsRemaining = 54;
	Jobs.Add(Running);

	// REPAIRS (task 196): one of everything the section can show, at the rates the server has, each opened by its
	// own word (SpaceMMOLookPanels).
	RepairQuotes.Reset();
	RepairQuotesStationId = Borlash.Id;

	auto Repair = [this](const int64 Id, const TCHAR* Name, const EBackendItemStyle Style, const EBackendInventoryKind Kind,
		const int32 Condition, const int32 MaxHundredths, const int32 MaxAfterHundredths, const int64 Credits,
		const TArray<TTuple<const TCHAR*, int32, int32>>& Materials)
	{
		FBackendRepairQuote Made;
		Made.ItemInstanceId = Id;
		Made.Name = Name;
		Made.Style = Style;
		Made.Kind = Kind;
		Made.Condition = Condition;
		Made.MaxConditionHundredths = MaxHundredths;
		Made.ConditionAfter = MaxAfterHundredths / 100;
		Made.MaxConditionAfterHundredths = MaxAfterHundredths;
		Made.bPriced = true;
		Made.CreditsMinorUnits = Credits;

		for (const TTuple<const TCHAR*, int32, int32>& Material : Materials)
		{
			FBackendRepairMaterial Line;
			Line.Name = Material.Get<0>();
			Line.Units = Material.Get<1>();
			Line.Held = Material.Get<2>();
			Made.Materials.Add(Line);
		}

		RepairQuotes.Add(Made);
	};

	const EBackendInventoryKind Worn = EBackendInventoryKind::Equipped;
	const EBackendInventoryKind Pockets = EBackendInventoryKind::CharacterCarried;
	const EBackendInventoryKind Hangar = EBackendInventoryKind::StationHangar;

	Repair(601, TEXT("Laser Rifle"), EBackendItemStyle::Martian, Worn, 40, 9820, 8776, 900,
		{{TEXT("Ferrite Plate"), 1, 30}, {TEXT("Scrap Alloy"), 1, 18}});
	Repair(602, TEXT("Crude Mining Laser"), EBackendItemStyle::Common, Worn, 0, 10000, 8200, 1500, {{TEXT("Scrap Alloy"), 2, 18}});
	Repair(603, TEXT("Laser Rifle"), EBackendItemStyle::Terran, Pockets, 90, 10000, 9820, 200,
		{{TEXT("Ferrite Plate"), 0, 30}, {TEXT("Scrap Alloy"), 0, 18}});
	Repair(604, TEXT("Crude Mining Laser"), EBackendItemStyle::Common, Pockets, 96, 9890, 9854, 0, {{TEXT("Scrap Alloy"), 0, 18}});
	Repair(607, TEXT("Laser Rifle"), EBackendItemStyle::Verdant, Hangar, 0, 10000, 8200, 1500,
		{{TEXT("Ferrite Plate"), 1, 1}, {TEXT("Scrap Alloy"), 2, 0}});

	// Destroyed by its repair, so nothing is charged and no materials are listed.
	Repair(605, TEXT("Crude Mining Laser"), EBackendItemStyle::Common, Hangar, 0, 1100, 902, 0, {});
	RepairQuotes.Last().bWornOut = true;

	// Nothing makes it. None ships: it is here so the section can be looked at.
	Repair(606, TEXT("Relic Blade"), EBackendItemStyle::Common, Hangar, 40, 10000, 8920, 0, {});
	RepairQuotes.Last().bPriced = false;

	// Quests: one finished and waiting to be handed in, and the next one on offer -- shown together to
	// show both buttons, though in play the chain offers the next only after the last is handed in.
	Journal.Reset();

	FBackendJournalEntry Finished;
	Finished.QuestKey = TEXT("intro_craft_tool");
	Finished.Name = TEXT("First Tools");
	Finished.State = EBackendQuestState::ReadyToTurnIn;
	Finished.StepDescription = TEXT("Craft a crude mining laser from the scrap you collected.");
	Finished.RewardMinorUnits = 75000;
	Journal.Add(Finished);

	AvailableQuests.Reset();

	FBackendAvailableQuest Next;
	Next.QuestKey = TEXT("intro_mine_ore");
	Next.Name = TEXT("Into the Rock");
	Next.Description = TEXT("Equip your new laser from your inventory (I), then mine 20 ore from your home world. It cuts where bare hands cannot.");
	Next.RewardMinorUnits = 100000;
	AvailableQuests.Add(Next);

	ItemInstances.Reset();

	// Task 193's mock, as Joe approved it: a Laser Rifle in Weapon 1, Weapon 2 empty, the laser in its slot.
	// The rifle is not content yet; it is here so the weapon slots have something to look like.
	FBackendItemInstance Laser;
	Laser.InventoryId = 4;
	Laser.Id = 501;
	Laser.ItemDefId = 9;
	Laser.Name = TEXT("Crude Mining Laser");
	Laser.Condition = 87;
	Laser.Kind = EBackendInventoryKind::Equipped;
	Laser.Category = EBackendItemCategory::Tool;
	Laser.bEquipped = true;
	Laser.EquippedSlot = EBackendEquipmentSlot::MiningTool;
	Laser.bEquippable = true;
	Laser.EquipsAs = EBackendEquipKind::MiningTool;
	ItemInstances.Add(Laser);

	FBackendItemInstance Rifle;
	Rifle.InventoryId = 4;
	Rifle.Id = 503;
	Rifle.ItemDefId = 20;
	Rifle.Name = TEXT("Laser Rifle");
	Rifle.Condition = 100;
	Rifle.Kind = EBackendInventoryKind::Equipped;
	Rifle.Category = EBackendItemCategory::Weapon;
	Rifle.Style = EBackendItemStyle::Martian;
	Rifle.bEquipped = true;
	Rifle.EquippedSlot = EBackendEquipmentSlot::Weapon1;
	Rifle.bEquippable = true;
	Rifle.EquipsAs = EBackendEquipKind::Weapon;
	ItemInstances.Add(Rifle);

	// A spare in the pockets, so the inventory still lists a tool and has something to double-click.
	FBackendItemInstance Spare = Laser;
	Spare.InventoryId = 1;
	Spare.Id = 504;
	Spare.Condition = 40;
	Spare.Kind = EBackendInventoryKind::CharacterCarried;
	Spare.bEquipped = false;
	ItemInstances.Add(Spare);

	FBackendItemInstance Shuttle;
	Shuttle.InventoryId = 3;
	Shuttle.Id = 502;
	Shuttle.ItemDefId = 12;
	Shuttle.Name = TEXT("Shuttle");
	Shuttle.Condition = 100;
	Shuttle.Kind = EBackendInventoryKind::StationHangar;
	Shuttle.StationId = Borlash.Id;
	Shuttle.Category = EBackendItemCategory::Hull;
	ItemInstances.Add(Shuttle);

	// Skills: three in use, three never touched.
	Skills.Reset();

	auto Skill = [this](const TCHAR* Key, const TCHAR* Name, const int64 Xp, const int32 Level, const int64 ToNext,
		const float Progress)
	{
		FBackendSkill Made;
		Made.Key = Key;
		Made.Name = Name;
		Made.Xp = Xp;
		Made.Level = Level;
		Made.XpToNextLevel = ToNext;
		Made.ProgressToNextLevel = Progress;
		Skills.Add(Made);
	};

	Skill(TEXT("gathering"), TEXT("Gathering"), 1240, 4, 340, 0.62f);
	Skill(TEXT("mining"), TEXT("Mining"), 610, 3, 290, 0.35f);
	Skill(TEXT("refining"), TEXT("Refining"), 260, 2, 40, 0.80f);
	Skill(TEXT("toolcrafting"), TEXT("Toolcrafting"), 0, 1, 100, 0.0f);
	Skill(TEXT("shipcrafting"), TEXT("Shipcrafting"), 0, 1, 100, 0.0f);
	Skill(TEXT("electronics"), TEXT("Electronics"), 0, 1, 100, 0.0f);

	// A market, one item's book, and two resting orders.
	MarketListings.Reset();

	auto Listing = [this](const int32 ItemDefId, const TCHAR* Name, const int64 Ask, const int64 Bid, const int32 ForSale)
	{
		FBackendMarketListing Made;
		Made.ItemDefId = ItemDefId;
		Made.Name = Name;
		Made.BestAskMinorUnits = Ask;
		Made.bHasAsk = Ask > 0;
		Made.BestBidMinorUnits = Bid;
		Made.bHasBid = Bid > 0;
		Made.QuantityForSale = ForSale;
		MarketListings.Add(Made);
	};

	Listing(2, TEXT("Ferrite Ore"), 2000, 1800, 340);
	Listing(3, TEXT("Ferrite Plate"), 6400, 5850, 80);
	Listing(1, TEXT("Scrap Alloy"), 700, 0, 1200);
	Listing(6, TEXT("Luminous Amber"), 0, 0, 0);

	Book.Reset();
	BookItemDefId = 2;

	auto Entry = [this](const int64 Id, const EBackendOrderSide Side, const int64 Price, const int32 Quantity)
	{
		FBackendBookEntry Made;
		Made.OrderId = Id;
		Made.Side = Side;
		Made.PriceMinorUnits = Price;
		Made.QuantityRemaining = Quantity;
		Book.Add(Made);
	};

	Entry(901, EBackendOrderSide::Sell, 2000, 4);
	Entry(902, EBackendOrderSide::Sell, 2150, 336);
	Entry(903, EBackendOrderSide::Buy, 1800, 100);

	MyOrders.Reset();

	FBackendMyOrder Here;
	Here.OrderId = 911;
	Here.StationId = Borlash.Id;
	Here.StationName = Borlash.Name;
	Here.ItemDefId = 3;
	Here.ItemName = TEXT("Ferrite Plate");
	Here.Side = EBackendOrderSide::Sell;
	Here.PriceMinorUnits = 6600;
	Here.QuantityRemaining = 10;
	MyOrders.Add(Here);

	FBackendMyOrder Away = Here;
	Away.OrderId = 912;
	Away.StationId = 2;
	Away.StationName = TEXT("Terra Outpost");
	Away.ItemName = TEXT("Scrap Alloy");
	Away.Side = EBackendOrderSide::Buy;
	Away.PriceMinorUnits = 650;
	Away.QuantityRemaining = 200;
	MyOrders.Add(Away);

	UE_LOG(LogSpaceMMOBackend, Warning,
		TEXT("Look: the panels are showing SAMPLE DATA (UseSampleDataForLook), docked at Borlash. Not a session."));
}

void USpaceMMOBackendClient::ClearRepairsForLook(const bool bAnswered)
{
	RepairQuotes.Reset();
	RepairQuotesStationId = bAnswered ? DockedStationId : 0;
}
#endif
