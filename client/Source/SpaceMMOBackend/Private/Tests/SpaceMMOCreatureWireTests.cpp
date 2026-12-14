#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOBackendTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * The client reads /world/creatures as the API actually sends it, and gets what data/creatures authors (task 216).
 *
 * `Tests/Cases/WorldCreatures.json` is the API's own answer for the shipped content, written by
 * `CreatureEndpointTests` and rewritten when it changes. What comes out of the parser is compared with the files in
 * `data/creatures` read directly, so a field misnamed on either side of the wire fails here, which a hand-built answer
 * would not catch (CLAUDE.md: feed in the real value).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOProtocolParsesTheCreaturesTheApiSendsTest,
	"SpaceMMO.Protocol.ParsesTheCreaturesTheApiSends",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOProtocolParsesTheCreaturesTheApiSendsTest::RunTest(const FString& Parameters)
{
	FString Answer;

	if (!TestTrue(TEXT("The captured answer is there"), FFileHelper::LoadFileToString(Answer,
		*FPaths::Combine(FPaths::ProjectDir(), TEXT("Source/SpaceMMOBackend/Private/Tests/Cases/WorldCreatures.json")))))
	{
		return false;
	}

	TArray<FBackendCreatureKind> Kinds;
	TArray<FBackendCreatureZone> Zones;

	if (!TestTrue(TEXT("It parses"), FSpaceMMOBackendProtocol::ParseCreatures(Answer, Kinds, Zones)))
	{
		return false;
	}

	// Every file in data/creatures, read as authored.
	const FString DataDirectory = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("data"), TEXT("creatures"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(DataDirectory, TEXT("*.json")), true, false);

	int32 AuthoredKinds = 0;
	int32 AuthoredZones = 0;

	for (const FString& File : Files)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;

		if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(DataDirectory, File))
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			AddError(FString::Printf(TEXT("data/creatures/%s does not read as JSON."), *File));
			continue;
		}

		const TArray<TSharedPtr<FJsonValue>>* Authored = nullptr;

		if (Root->TryGetArrayField(TEXT("creatures"), Authored))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Authored)
			{
				const TSharedPtr<FJsonObject> Object = Value->AsObject();
				const FString Key = Object->GetStringField(TEXT("key"));
				const FBackendCreatureKind* const Kind = Kinds.FindByPredicate(
					[&Key](const FBackendCreatureKind& Each) { return Each.Key == Key; });

				++AuthoredKinds;

				if (!TestNotNull(FString::Printf(TEXT("%s reaches the client"), *Key), Kind))
				{
					continue;
				}

				const FString Temper = Object->GetStringField(TEXT("temper"));
				const EBackendCreatureTemper Expected = Temper == TEXT("Hostile") ? EBackendCreatureTemper::Hostile
					: Temper == TEXT("Skittish") ? EBackendCreatureTemper::Skittish : EBackendCreatureTemper::Neutral;

				TestEqual(*FString::Printf(TEXT("%s's name"), *Key), Kind->Name, Object->GetStringField(TEXT("name")));
				TestEqual(*FString::Printf(TEXT("%s's asset"), *Key), Kind->Asset, Object->GetStringField(TEXT("asset")));
				TestTrue(*FString::Printf(TEXT("%s is %s"), *Key, *Temper), Kind->Temper == Expected);
				TestEqual(*FString::Printf(TEXT("%s's health"), *Key), Kind->Health,
					static_cast<int32>(Object->GetNumberField(TEXT("health"))));
				TestEqual(*FString::Printf(TEXT("%s's walk"), *Key), Kind->WalkMetresPerSecond,
					Object->GetNumberField(TEXT("walkMetresPerSecond")));
				TestEqual(*FString::Printf(TEXT("%s's run"), *Key), Kind->RunMetresPerSecond,
					Object->GetNumberField(TEXT("runMetresPerSecond")));
				TestEqual(*FString::Printf(TEXT("%s notices"), *Key), Kind->NoticeMetres,
					Object->GetNumberField(TEXT("noticeMetres")));
				TestEqual(*FString::Printf(TEXT("%s chases"), *Key), Kind->ChaseMetres,
					Object->GetNumberField(TEXT("chaseMetres")));
				TestEqual(*FString::Printf(TEXT("%s comes back"), *Key), Kind->RespawnSeconds,
					static_cast<int32>(Object->GetNumberField(TEXT("respawnSeconds"))));

				// Its attack (task 218), authored as one object and served flat.
				const TSharedPtr<FJsonObject>* Attack = nullptr;

				if (TestTrue(*FString::Printf(TEXT("%s has an attack"), *Key), Object->TryGetObjectField(TEXT("attack"), Attack)))
				{
					TestEqual(*FString::Printf(TEXT("%s attacks with"), *Key), Kind->AttackClip,
						(*Attack)->GetStringField(TEXT("clip")));
					TestEqual(*FString::Printf(TEXT("%s's blows take"), *Key), Kind->AttackDamage,
						static_cast<int32>((*Attack)->GetNumberField(TEXT("damage"))));
					TestEqual(*FString::Printf(TEXT("%s attacks every"), *Key), Kind->AttackEverySeconds,
						(*Attack)->GetNumberField(TEXT("everySeconds")));
				}
			}
		}

		if (Root->TryGetArrayField(TEXT("creatureZones"), Authored))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Authored)
			{
				const TSharedPtr<FJsonObject> Object = Value->AsObject();
				const FString Key = Object->GetStringField(TEXT("key"));
				const FBackendCreatureZone* const Zone = Zones.FindByPredicate(
					[&Key](const FBackendCreatureZone& Each) { return Each.Key == Key; });

				++AuthoredZones;

				if (!TestNotNull(FString::Printf(TEXT("%s reaches the client"), *Key), Zone))
				{
					continue;
				}

				const TArray<TSharedPtr<FJsonValue>>& Direction = Object->GetArrayField(TEXT("direction"));
				const FVector Authored3(Direction[0]->AsNumber(), Direction[1]->AsNumber(), Direction[2]->AsNumber());

				TestEqual(*FString::Printf(TEXT("%s's body"), *Key), Zone->BodyKey, Object->GetStringField(TEXT("body")));
				TestEqual(*FString::Printf(TEXT("%s's creature"), *Key), Zone->CreatureKey,
					Object->GetStringField(TEXT("creature")));
				TestEqual(*FString::Printf(TEXT("%s's count"), *Key), Zone->Count,
					static_cast<int32>(Object->GetNumberField(TEXT("count"))));
				TestEqual(*FString::Printf(TEXT("%s's radius"), *Key), Zone->RadiusMetres,
					Object->GetNumberField(TEXT("radiusMetres")));
				TestTrue(*FString::Printf(TEXT("%s points where it was authored (%s)"), *Key, *Zone->Direction.ToString()),
					Zone->Direction.Equals(Authored3.GetSafeNormal(), 1e-12));
			}
		}
	}

	TestTrue(TEXT("Content authors creatures and zones"), AuthoredKinds > 0 && AuthoredZones > 0);
	TestEqual(TEXT("No kind the files do not author"), Kinds.Num(), AuthoredKinds);
	TestEqual(TEXT("No zone the files do not author"), Zones.Num(), AuthoredZones);

	return true;
}

/** What the parser refuses: a temper it has no behaviour for, and a zone with nowhere to be. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOProtocolDropsCreaturesItCannotPlaceTest,
	"SpaceMMO.Protocol.DropsCreaturesItCannotPlace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOProtocolDropsCreaturesItCannotPlaceTest::RunTest(const FString& Parameters)
{
	TArray<FBackendCreatureKind> Kinds;
	TArray<FBackendCreatureZone> Zones;

	const bool bParsed = FSpaceMMOBackendProtocol::ParseCreatures(TEXT(R"({
		"creatures": [
			{"key": "a", "name": "A", "asset": "A", "temper": "Furious", "health": 1},
			{"key": "b", "name": "B", "asset": "B", "temper": "Skittish", "health": 1}
		],
		"zones": [
			{"key": "nowhere", "bodyKey": "body_capital", "creatureKey": "b", "count": 1, "radiusMetres": 10,
			 "directionX": 0, "directionY": 0, "directionZ": 0},
			{"key": "empty", "bodyKey": "body_capital", "creatureKey": "b", "count": 0, "radiusMetres": 10,
			 "directionX": 0, "directionY": 0, "directionZ": 1},
			{"key": "fine", "bodyKey": "body_capital", "creatureKey": "b", "count": 1, "radiusMetres": 10,
			 "directionX": 0, "directionY": 0, "directionZ": 3}
		]
	})"), Kinds, Zones);

	TestTrue(TEXT("It parses"), bParsed);
	TestEqual(TEXT("Only the skittish one: Furious is no temper this client knows"), Kinds.Num(), 1);
	TestTrue(TEXT("The one kept is Skittish"), Kinds.Num() == 1 && Kinds[0].Temper == EBackendCreatureTemper::Skittish);
	TestEqual(TEXT("Only the zone with somewhere to be and someone in it"), Zones.Num(), 1);
	TestTrue(TEXT("Its direction is normalised"), Zones.Num() == 1 && Zones[0].Direction.Equals(FVector::UpVector));
	TestFalse(TEXT("An array is not the answer"), FSpaceMMOBackendProtocol::ParseCreatures(TEXT("[]"), Kinds, Zones));

	return true;
}

#endif
