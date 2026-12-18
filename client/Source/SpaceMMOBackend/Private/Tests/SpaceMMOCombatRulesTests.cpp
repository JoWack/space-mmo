#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SpaceMMOCombatRules.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SpaceMMOCombatRulesTests
{
	const TCHAR* ZoneName(const ESpaceMMOPvpZone Zone)
	{
		switch (Zone)
		{
		case ESpaceMMOPvpZone::Anchorage:
			return TEXT("Anchorage");
		case ESpaceMMOPvpZone::Approach:
			return TEXT("Approach");
		case ESpaceMMOPvpZone::FactionSpace:
			return TEXT("FactionSpace");
		}

		return TEXT("?");
	}

	const TCHAR* FactionName(const EBackendFaction Faction) { return Faction == EBackendFaction::A ? TEXT("A") : TEXT("B"); }

	bool ParseFaction(const FString& Name, EBackendFaction& Out)
	{
		if (Name == TEXT("A") || Name == TEXT("B"))
		{
			Out = Name == TEXT("A") ? EBackendFaction::A : EBackendFaction::B;
			return true;
		}

		return false;
	}

	FVector ReadVector(const TArray<TSharedPtr<FJsonValue>>& Values)
	{
		return Values.Num() == 3 ? FVector(Values[0]->AsNumber(), Values[1]->AsNumber(), Values[2]->AsNumber()) : FVector(NAN);
	}

	/** Unix milliseconds as a UTC FDateTime, exactly: whole ticks, no floating point. */
	FDateTime FromUnixMilliseconds(const int64 Milliseconds)
	{
		return FDateTime(1970, 1, 1) + FTimespan(Milliseconds * ETimespan::TicksPerMillisecond);
	}
}

/**
 * The game server's copy of the combat rules gives the C# reference's answer to every shared case (ADR-0018 point 6,
 * task 204).
 *
 * `Tests/Cases/CombatRules.json` is written by the C# suite (`CombatRuleCasesTests`) from the shipped faction space,
 * plus one with points exactly on each radius and on the divide. Each case carries the C#'s answers: the zone, the
 * territory, whether the target provoked the attacker, whether the attack is legal, and each hit's damage. A rule
 * changed on either side without the other turns this red, or the C# test, which rewrites the file when its own answers
 * move.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOCombatRulesAgreeWithTheServerTest,
	"SpaceMMO.Combat.RulesAgreeWithTheServer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOCombatRulesAgreeWithTheServerTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOCombatRulesTests;

	const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Source/SpaceMMOBackend/Private/Tests/Cases/CombatRules.json"));
	FString Text;

	if (!TestTrue(FString::Printf(TEXT("The shared cases are at %s"), *Path), FFileHelper::LoadFileToString(Text, *Path)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Root;

	if (!TestTrue(TEXT("The shared cases are JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
	{
		return false;
	}

	const FDateTime Now = FromUnixMilliseconds(static_cast<int64>(Root->GetNumberField(TEXT("nowUnixMs"))));

	TArray<FSpaceMMOFactionSpace> Spaces;

	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("spaces")))
	{
		const TSharedPtr<FJsonObject> Object = Value->AsObject();
		FSpaceMMOFactionSpace& Space = Spaces.AddDefaulted_GetRef();

		Space.Capital = FSystemCoordinate(ReadVector(Object->GetArrayField(TEXT("capital"))));
		Space.SafeRadiusKilometres = Object->GetNumberField(TEXT("safeRadiusKm"));
		Space.ContestedRadiusKilometres = Object->GetNumberField(TEXT("contestedRadiusKm"));
		Space.FactionADirection = ReadVector(Object->GetArrayField(TEXT("factionADirection")));
		Space.RetaliationWindow = FTimespan(static_cast<int64>(Object->GetNumberField(TEXT("retaliationTicks"))));
	}

	TestEqual(TEXT("Two faction spaces: the shipped one, and one built on knife edges"), Spaces.Num(), 2);

	// Every disagreement is counted, and the first few printed whole, so a failure says which rule and where.
	int32 Attacks = 0;
	int32 Disagreements = 0;
	TSet<FString> CanAttackAnswers;

	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("attacks")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 SpaceIndex = static_cast<int32>(Case->GetNumberField(TEXT("space")));

		if (!Spaces.IsValidIndex(SpaceIndex))
		{
			AddError(FString::Printf(TEXT("A case names space %d, which is not in the file."), SpaceIndex));
			return false;
		}

		const FSpaceMMOFactionSpace& Space = Spaces[SpaceIndex];

		FSpaceMMOAttackAttempt Attempt;
		Attempt.Position = FSystemCoordinate(ReadVector(Case->GetArrayField(TEXT("at"))));
		Attempt.bTargetIsProtected = Case->GetBoolField(TEXT("protected"));
		Attempt.Now = Now;

		if (!ParseFaction(Case->GetStringField(TEXT("attacker")), Attempt.AttackerFaction)
			|| !ParseFaction(Case->GetStringField(TEXT("target")), Attempt.TargetFaction))
		{
			AddError(TEXT("A case names a faction that is neither A nor B."));
			return false;
		}

		const TSharedPtr<FJsonValue> Ago = Case->TryGetField(TEXT("attackedAgoMs"));

		if (Ago.IsValid() && !Ago->IsNull())
		{
			Attempt.TargetAttackedAttackerAt = Now - FTimespan(static_cast<int64>(Ago->AsNumber()) * ETimespan::TicksPerMillisecond);
		}

		const FString Zone = ZoneName(Space.ZoneAt(Attempt.Position));
		const FString Territory = FactionName(Space.TerritoryAt(Attempt.Position));
		const bool bProvoked = FSpaceMMOPvp::WasProvoked(Space, Attempt);
		const bool bCanAttack = FSpaceMMOPvp::CanAttack(Space, Attempt);

		++Attacks;
		CanAttackAnswers.Add(Case->GetBoolField(TEXT("canAttack")) ? TEXT("true") : TEXT("false"));

		if (Zone != Case->GetStringField(TEXT("zone"))
			|| Territory != Case->GetStringField(TEXT("territory"))
			|| bProvoked != Case->GetBoolField(TEXT("provoked"))
			|| bCanAttack != Case->GetBoolField(TEXT("canAttack")))
		{
			if (++Disagreements <= 10)
			{
				FString Written;
				FJsonSerializer::Serialize(Case.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Written));

				AddError(FString::Printf(TEXT("The port says zone %s, territory %s, provoked %s, can attack %s, where C# says %s"),
					*Zone, *Territory, bProvoked ? TEXT("true") : TEXT("false"), bCanAttack ? TEXT("true") : TEXT("false"), *Written));
			}
		}
	}

	TestTrue(FString::Printf(TEXT("There are attack cases (%d)"), Attacks), Attacks > 1000);
	TestEqual(TEXT("The cases include attacks both allowed and refused"), CanAttackAnswers.Num(), 2);
	TestEqual(FString::Printf(TEXT("The port agrees with C# on all %d attacks"), Attacks), Disagreements, 0);

	int32 Hits = 0;
	int32 WrongDamage = 0;
	int32 Marked = 0;

	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("damage")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString ZoneText = Case->GetStringField(TEXT("zone"));
		const FString FacingText = Case->GetStringField(TEXT("facing"));

		const EBackendHitZone Zone = ZoneText == TEXT("Head") ? EBackendHitZone::Head
			: ZoneText == TEXT("Body") ? EBackendHitZone::Body : EBackendHitZone::Legs;
		const EBackendHitFacing Facing = FacingText == TEXT("Front") ? EBackendHitFacing::Front
			: FacingText == TEXT("Side") ? EBackendHitFacing::Side : EBackendHitFacing::Back;

		const int32 Weapon = static_cast<int32>(Case->GetNumberField(TEXT("weapon")));
		const int32 Expected = static_cast<int32>(Case->GetNumberField(TEXT("damage")));
		const int32 Taken = static_cast<int32>(Case->GetNumberField(TEXT("takenPercent")));
		const int32 Actual = FSpaceMMOHits::Damage(Weapon, Zone, Facing, Taken);

		++Hits;
		Marked += Taken == FSpaceMMOHits::MarkedTakenPercent ? 1 : 0;

		if (Actual != Expected && ++WrongDamage <= 10)
		{
			AddError(FString::Printf(TEXT("%d damage to the %s from the %s, taken at %d%%: the port says %d, C# says %d"),
				Weapon, *ZoneText, *FacingText, Taken, Actual, Expected));
		}
	}

	TestEqual(TEXT("A marked target takes what C# says they do"), FSpaceMMOHits::MarkedTakenPercent,
		static_cast<int32>(Root->GetNumberField(TEXT("markedTakenPercent"))));
	TestTrue(FString::Printf(TEXT("Some cases are on a marked target (%d)"), Marked), Marked > 300);
	TestTrue(FString::Printf(TEXT("There are damage cases (%d)"), Hits), Hits > 300);
	TestEqual(FString::Printf(TEXT("The port agrees with C# on all %d hits"), Hits), WrongDamage, 0);

	return true;
}

#endif
