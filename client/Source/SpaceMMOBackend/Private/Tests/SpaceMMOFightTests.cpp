#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SpaceMMOBackendProtocol.h"
#include "SpaceMMOCombatRules.h"
#include "SpaceMMOCreatureBrain.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * The game server deciding hits and reporting them behind (ADR-0018, task 205).
 *
 * The wire is tested against what each side actually sends, in files beside these tests: the API's C# suite
 * (`CombatReportEndpointTests`) writes its answers to /combat/rules, /combat/{id} and /combat/reports, and reads the
 * report body written here. Ids there are 101 (the local, who shoots) and 102 (the intruder, who dies).
 */
namespace SpaceMMOFightTests
{
	const FString CasesFolder = TEXT("Source/SpaceMMOBackend/Private/Tests/Cases");

	FString CasePath(const TCHAR* Name)
	{
		return FPaths::Combine(FPaths::ProjectDir(), CasesFolder, Name);
	}

	/** A file the API's suite writes, or an error saying to run it. */
	bool LoadCase(FAutomationTestBase& Test, const TCHAR* Name, FString& Out)
	{
		const FString Path = CasePath(Name);

		if (!FFileHelper::LoadFileToString(Out, *Path))
		{
			Test.AddError(FString::Printf(
				TEXT("%s is written by services/SpaceMMO.Api.Tests (CombatReportEndpointTests); run it and commit the file."),
				*Path));

			return false;
		}

		return true;
	}

	/** The fixed id of the report kept for the API, so its answer names the same one. */
	const FGuid KeptReportId(0x6f1c0e2a, 0x4b5d4c3e, 0x9a7f1d20, 0x5e8b3c11);

	FDateTime At(const int32 Second, const int32 Millisecond = 0)
	{
		return FDateTime(2026, 12, 13, 18, 0, Second, Millisecond);
	}

	FSpaceMMOFighter Fighter(const int32 Id, const EBackendFaction Faction, const int32 Health, const int32 Damage = 55)
	{
		FSpaceMMOFighter Out;
		Out.CharacterId = Id;
		Out.Faction = Faction;
		Out.Health = Health;
		Out.bHasWeapon = Damage > 0;
		Out.WeaponDamage = Damage;

		return Out;
	}

	/** A space where everywhere past 1,000 km is faction space, split down x: the rules' simplest open ground. */
	FSpaceMMOFactionSpace OpenSpace()
	{
		FSpaceMMOFactionSpace Space;
		Space.Capital = FSystemCoordinate(FVector::ZeroVector);
		Space.SafeRadiusKilometres = 40.0;
		Space.ContestedRadiusKilometres = 120.0;
		Space.FactionADirection = FVector(1.0, 0.0, 0.0);
		Space.RetaliationWindow = FTimespan::FromSeconds(300.0);

		return Space;
	}

	const FSystemCoordinate FarOut(FVector(5000.0, 0.0, 0.0));
}

/**
 * A hit judged here is refused for the API's reasons, in the API's order, and takes off no more than the target had.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFightJudgesAsTheApiDoesTest,
	"SpaceMMO.Combat.JudgesAsTheApiDoes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFightJudgesAsTheApiDoesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	const FSpaceMMOFactionSpace Space = OpenSpace();
	const FDateTime Now = At(0);
	const EBackendHitZone Body = EBackendHitZone::Body;
	const EBackendHitFacing Front = EBackendHitFacing::Front;

	const auto Refusal = [&](const FSpaceMMOFighter& Attacker, const FSpaceMMOFighter& Target, const FSpaceMMOFactionSpace* Rules,
		const FSystemCoordinate& Where)
	{
		return FSpaceMMOFight::Judge(Attacker, Target, Rules, Where, Body, Front, TOptional<FDateTime>(), Now).Refusal;
	};

	const FSpaceMMOFighter A = Fighter(1, EBackendFaction::A, 100);
	const FSpaceMMOFighter B = Fighter(2, EBackendFaction::B, 100);

	// Each reason, and that the earlier ones win: a dead attacker with no weapon is dead first, as in HitAsync.
	TestEqual(TEXT("Shooting yourself"), Refusal(A, A, &Space, FarOut), FString(TEXT("self")));
	TestEqual(TEXT("A dead attacker"), Refusal(Fighter(1, EBackendFaction::A, 0, 0), B, nullptr, FarOut), FString(TEXT("attacker_dead")));
	TestEqual(TEXT("A dead target"), Refusal(Fighter(1, EBackendFaction::A, 100, 0), Fighter(2, EBackendFaction::B, 0), nullptr, FarOut),
		FString(TEXT("target_dead")));
	TestEqual(TEXT("Nothing that fires"), Refusal(Fighter(1, EBackendFaction::A, 100, 0), B, nullptr, FarOut), FString(TEXT("no_weapon")));
	TestEqual(TEXT("Before the rules have arrived"), Refusal(A, B, nullptr, FarOut), FString(TEXT("no_rules")));
	TestEqual(TEXT("At the capital"), Refusal(A, B, &Space, FSystemCoordinate(FVector::ZeroVector)), FString(TEXT("not_allowed")));

	FSpaceMMOFighter Protected = B;
	Protected.bProtected = true;
	TestEqual(TEXT("A protected target, out in faction space"), Refusal(A, Protected, &Space, FarOut), FString(TEXT("not_allowed")));

	// Landing: the weapon's damage, then no more than was left.
	const FSpaceMMOJudgedHit First = FSpaceMMOFight::Judge(A, Fighter(2, EBackendFaction::B, 95), &Space, FarOut, Body, Front, {}, Now);
	TestTrue(TEXT("Lands in faction space"), First.Landed());
	TestEqual(TEXT("The weapon's damage"), First.Damage, 55);
	TestEqual(TEXT("What is left"), First.TargetHealthAfter, 40);
	TestFalse(TEXT("Not a kill"), First.bKilled);

	const FSpaceMMOJudgedHit Second = FSpaceMMOFight::Judge(A, Fighter(2, EBackendFaction::B, 40), &Space, FarOut, Body, Front, {}, Now);
	TestEqual(TEXT("Only what was left counts, which is what XP is paid on"), Second.Damage, 40);
	TestEqual(TEXT("Nothing left"), Second.TargetHealthAfter, 0);
	TestTrue(TEXT("A kill"), Second.bKilled);

	const FSpaceMMOJudgedHit Head = FSpaceMMOFight::Judge(A, B, &Space, FarOut, EBackendHitZone::Head, EBackendHitFacing::Back, {}, Now);
	TestEqual(TEXT("Zone and facing count: 55 x 1.5 x 1.2"), Head.Damage, FSpaceMMOHits::Damage(55, EBackendHitZone::Head, EBackendHitFacing::Back));

	return true;
}

/**
 * Whom a shot passes through is whom Judge would refuse as not_allowed (task 218): an ally, anyone at the capital, a
 * protected player who has not shot first. If the two came apart, a shot would stop at somebody it then could not
 * hurt -- the playtest where one player put a dozen shots into the other's back -- or pass through somebody it could.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFightMayHurtIsJudgesRuleTest,
	"SpaceMMO.Combat.MayHurtIsJudgesRule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFightMayHurtIsJudgesRuleTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	const FSpaceMMOFactionSpace Space = OpenSpace();
	const FDateTime Now = At(0);

	FSpaceMMOFighter Protected = Fighter(2, EBackendFaction::B, 100);
	Protected.bProtected = true;

	struct FCase
	{
		const TCHAR* Name;
		FSpaceMMOFighter Target;
		FSystemCoordinate Where;
		TOptional<FDateTime> TheyShotFirst;
		bool bMayHurt;
	};

	const FCase Cases[] = {
		{TEXT("An ally, out in faction space"), Fighter(2, EBackendFaction::A, 100), FarOut, {}, false},
		{TEXT("The other side, out in faction space"), Fighter(2, EBackendFaction::B, 100), FarOut, {}, true},
		{TEXT("The other side, at the capital"), Fighter(2, EBackendFaction::B, 100), FSystemCoordinate(FVector::ZeroVector), {}, false},
		{TEXT("A protected player"), Protected, FarOut, {}, false},
		{TEXT("A protected player who shot first"), Protected, FarOut, Now - FTimespan::FromSeconds(10.0), true},
	};

	const FSpaceMMOFighter A = Fighter(1, EBackendFaction::A, 100);

	for (const FCase& Case : Cases)
	{
		const bool bMayHurt = FSpaceMMOFight::MayHurt(A, Case.Target, Space, Case.Where, Case.TheyShotFirst, Now);
		const FString Refusal = FSpaceMMOFight::Judge(A, Case.Target, &Space, Case.Where, EBackendHitZone::Body,
			EBackendHitFacing::Front, Case.TheyShotFirst, Now).Refusal;

		TestEqual(FString::Printf(TEXT("%s: may hurt"), Case.Name), bMayHurt, Case.bMayHurt);
		TestEqual(FString::Printf(TEXT("%s: and Judge agrees"), Case.Name), Refusal != TEXT("not_allowed"), bMayHurt);
	}

	return true;
}

/**
 * Judging a hit gives the C# rules' answer at every one of the shared cases' places (task 204's file): a judge that
 * consulted the rules wrongly -- the attempt built with the factions swapped, say -- disagrees somewhere in there.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFightJudgesTheSharedCasesTest,
	"SpaceMMO.Combat.JudgesTheSharedCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFightJudgesTheSharedCasesTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	FString Text;
	TSharedPtr<FJsonObject> Root;

	if (!FFileHelper::LoadFileToString(Text, *CasePath(TEXT("CombatRules.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		AddError(TEXT("CombatRules.json did not read."));
		return false;
	}

	const auto Vector = [](const TArray<TSharedPtr<FJsonValue>>& V)
	{
		return FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber());
	};

	TArray<FSpaceMMOFactionSpace> Spaces;

	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("spaces")))
	{
		const TSharedPtr<FJsonObject> Object = Value->AsObject();

		// Through the same conversion the game server makes of /combat/rules.
		FBackendCombatRules Rules;
		Rules.CapitalKilometres = Vector(Object->GetArrayField(TEXT("capital")));
		Rules.SafeRadiusKilometres = Object->GetNumberField(TEXT("safeRadiusKm"));
		Rules.ContestedRadiusKilometres = Object->GetNumberField(TEXT("contestedRadiusKm"));
		Rules.FactionADirection = Vector(Object->GetArrayField(TEXT("factionADirection")));
		Rules.RetaliationTicks = static_cast<int64>(Object->GetNumberField(TEXT("retaliationTicks")));

		Spaces.Add(FSpaceMMOFight::SpaceFromRules(Rules));
	}

	const FDateTime Now = FDateTime(1970, 1, 1)
		+ FTimespan(static_cast<int64>(Root->GetNumberField(TEXT("nowUnixMs"))) * ETimespan::TicksPerMillisecond);

	int32 Cases = 0;
	int32 Landed = 0;
	int32 Wrong = 0;

	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("attacks")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FSpaceMMOFactionSpace& Space = Spaces[static_cast<int32>(Case->GetNumberField(TEXT("space")))];

		FSpaceMMOFighter Attacker = Fighter(1,
			Case->GetStringField(TEXT("attacker")) == TEXT("A") ? EBackendFaction::A : EBackendFaction::B, 100);
		FSpaceMMOFighter Target = Fighter(2,
			Case->GetStringField(TEXT("target")) == TEXT("A") ? EBackendFaction::A : EBackendFaction::B, 100);
		Target.bProtected = Case->GetBoolField(TEXT("protected"));

		TOptional<FDateTime> Answered;
		const TSharedPtr<FJsonValue> Ago = Case->TryGetField(TEXT("attackedAgoMs"));

		if (Ago.IsValid() && !Ago->IsNull())
		{
			Answered = Now - FTimespan(static_cast<int64>(Ago->AsNumber()) * ETimespan::TicksPerMillisecond);
		}

		const FSpaceMMOJudgedHit Judged = FSpaceMMOFight::Judge(Attacker, Target, &Space,
			FSystemCoordinate(Vector(Case->GetArrayField(TEXT("at")))), EBackendHitZone::Body, EBackendHitFacing::Front,
			Answered, Now);

		const bool bExpected = Case->GetBoolField(TEXT("canAttack"));

		++Cases;
		Landed += Judged.Landed() ? 1 : 0;

		if (Judged.Landed() != bExpected || (!bExpected && Judged.Refusal != TEXT("not_allowed")))
		{
			if (++Wrong <= 10)
			{
				AddError(FString::Printf(TEXT("Case %d: judged %s, where C# says %s."), Cases,
					Judged.Landed() ? TEXT("landed") : *Judged.Refusal, bExpected ? TEXT("allowed") : TEXT("refused")));
			}
		}
	}

	TestTrue(FString::Printf(TEXT("Cases were judged (%d)"), Cases), Cases > 1000);
	TestTrue(FString::Printf(TEXT("Some landed and some did not (%d of %d)"), Landed, Cases), Landed > 0 && Landed < Cases);
	TestEqual(FString::Printf(TEXT("Judged as C# allows, all %d"), Cases), Wrong, 0);

	return true;
}

/**
 * The report body the game server sends, written for the API's suite to post as it stands: so a field misnamed here
 * fails a test there. Its hits are the judge's own -- the local shoots the intruder, who has 95, for 55 and then the 40
 * left -- so the file is what a real fight builds rather than numbers typed in.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFightReportBodyIsWhatTheApiReadsTest,
	"SpaceMMO.Combat.ReportBodyIsWhatTheApiReads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFightReportBodyIsWhatTheApiReadsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	const FSpaceMMOFactionSpace Space = OpenSpace();
	const FSpaceMMOFighter Local = Fighter(101, EBackendFaction::A, 100);
	FSpaceMMOFighter Intruder = Fighter(102, EBackendFaction::B, 95);

	FBackendFightReport Report;
	Report.Id = KeptReportId;

	for (const FDateTime& When : { At(0), At(1, 500) })
	{
		const FSpaceMMOJudgedHit Judged =
			FSpaceMMOFight::Judge(Local, Intruder, &Space, FarOut, EBackendHitZone::Body, EBackendHitFacing::Front, {}, When);

		if (!TestTrue(TEXT("The hit lands"), Judged.Landed()))
		{
			return false;
		}

		FBackendFightReportHit& Hit = Report.Hits.AddDefaulted_GetRef();
		Hit.AttackerCharacterId = Local.CharacterId;
		Hit.TargetCharacterId = Intruder.CharacterId;
		Hit.WeaponSkillKey = TEXT("laser_rifle");
		Hit.Damage = Judged.Damage;
		Hit.bKilled = Judged.bKilled;
		Hit.At = When;

		Intruder.Health = Judged.TargetHealthAfter;
	}

	TestEqual(TEXT("55, then the 40 left"), Report.Hits[1].Damage, 40);
	TestTrue(TEXT("The second kills"), Report.Hits[1].bKilled);

	// A Predator the local killed, hurt by nobody else, and then another that killed the local (task 218). The payees
	// as the creature works them out: the local once, however often they hit it.
	FCreatureWounds Wounds;
	Wounds.Add(7, Local.CharacterId, TEXT("laser_pistol"), 450);
	Wounds.Add(7, Local.CharacterId, TEXT("laser_rifle"), 450);

	FBackendFightReportCreatureKill& Kill = Report.CreatureKills.AddDefaulted_GetRef();
	Kill.CreatureKey = TEXT("creature_rooftop_predator");
	Kill.At = At(2);
	Kill.Payees = Wounds.Payees();

	TestEqual(TEXT("The kill pays the local once"), Kill.Payees.Num(), 1);
	TestEqual(TEXT("in the weapon they last hurt it with"), Kill.Payees[0].WeaponSkillKey, FString(TEXT("laser_rifle")));

	FBackendFightReportKilledByCreature& Mauled = Report.KilledByCreatures.AddDefaulted_GetRef();
	Mauled.CharacterId = Local.CharacterId;
	Mauled.CreatureKey = TEXT("creature_rooftop_predator");
	Mauled.At = At(3);

	FBackendFightReportFighter& Shooter = Report.Fighters.AddDefaulted_GetRef();
	Shooter.CharacterId = Local.CharacterId;
	Shooter.Health = 0;
	Shooter.LastCombatAt = At(3);

	FBackendFightReportFighter& Dead = Report.Fighters.AddDefaulted_GetRef();
	Dead.CharacterId = Intruder.CharacterId;
	Dead.Health = Intruder.Health;
	Dead.LastCombatAt = At(1, 500);

	const FString Body = FSpaceMMOBackendProtocol::MakeFightReportBody(Report);

	// Read back as the API reads it: the names it binds, the times in UTC.
	TSharedPtr<FJsonObject> Read;

	if (!TestTrue(TEXT("The body is JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Read) && Read.IsValid()))
	{
		return false;
	}

	TestEqual(TEXT("The id, as a GUID with hyphens"), Read->GetStringField(TEXT("id")), FString(TEXT("6f1c0e2a-4b5d-4c3e-9a7f-1d205e8b3c11")));

	const TSharedPtr<FJsonObject> Killing = Read->GetArrayField(TEXT("hits"))[1]->AsObject();
	TestEqual(TEXT("A hit's time, in UTC to the millisecond"), Killing->GetStringField(TEXT("at")), FString(TEXT("2026-12-13T18:00:01.500Z")));
	TestTrue(TEXT("A hit says it killed"), Killing->GetBoolField(TEXT("killed")));
	TestEqual(TEXT("A fighter's health"), static_cast<int32>(Read->GetArrayField(TEXT("fighters"))[1]->AsObject()->GetNumberField(TEXT("health"))), 0);

	const TSharedPtr<FJsonObject> Killed = Read->GetArrayField(TEXT("creatureKills"))[0]->AsObject();
	TestEqual(TEXT("A creature's kill names its kind"), Killed->GetStringField(TEXT("creatureKey")), FString(TEXT("creature_rooftop_predator")));
	TestEqual(TEXT("and whom it pays"), static_cast<int32>(Killed->GetArrayField(TEXT("payees"))[0]->AsObject()->GetNumberField(TEXT("characterId"))), 101);
	TestEqual(TEXT("A death by a creature names it"),
		Read->GetArrayField(TEXT("killedByCreatures"))[0]->AsObject()->GetStringField(TEXT("creatureKey")), FString(TEXT("creature_rooftop_predator")));

	// Kept for the API's suite. Rewritten only when it changed, and then this fails, saying to commit it.
	const FString Path = CasePath(TEXT("FightReportBody.json"));
	FString Existing;
	const bool bHad = FFileHelper::LoadFileToString(Existing, *Path);

	if (!bHad || Existing.TrimEnd() != Body)
	{
		FFileHelper::SaveStringToFile(Body + TEXT("\n"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

		AddError(FString::Printf(TEXT("%s %s and has been rewritten. Commit it, then run CombatReportEndpointTests."),
			*Path, bHad ? TEXT("was out of date") : TEXT("did not exist")));
	}

	return true;
}

/** What the API answers is read as the game server needs it: the files are the API suite's real answers. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOFightReadsTheApisAnswersTest,
	"SpaceMMO.Combat.ReadsTheApisFightAnswers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOFightReadsTheApisAnswersTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	FString Text;

	// The rules the test API seeds: safe to 40 km, contested to 120, faction A down +x, five minutes to answer.
	if (LoadCase(*this, TEXT("CombatRulesAnswer.json"), Text))
	{
		FBackendCombatRules Rules;

		if (TestTrue(TEXT("The rules read"), FSpaceMMOBackendProtocol::ParseCombatRules(Text, Rules)))
		{
			TestEqual(TEXT("Safe radius"), Rules.SafeRadiusKilometres, 40.0);
			TestEqual(TEXT("Contested radius"), Rules.ContestedRadiusKilometres, 120.0);
			TestEqual(TEXT("Faction A's direction"), Rules.FactionADirection, FVector(1.0, 0.0, 0.0));

			const FSpaceMMOFactionSpace Space = FSpaceMMOFight::SpaceFromRules(Rules);
			TestEqual(TEXT("The answer window, from .NET ticks"), Space.RetaliationWindow.GetTotalSeconds(), 300.0);
			TestTrue(TEXT("The capital is the anchorage"), Space.ZoneAt(Space.Capital) == ESpaceMMOPvpZone::Anchorage);
		}
	}

	// The local's status: Faction B, not protected, a rifle, and the intruder's shot 12.5 s ago.
	if (LoadCase(*this, TEXT("CombatStatusAnswer.json"), Text))
	{
		FBackendCombatStatus Status;

		if (TestTrue(TEXT("The status reads"), FSpaceMMOBackendProtocol::ParseCombatStatus(Text, Status)))
		{
			TestTrue(TEXT("Faction B, which is 1 on the wire"), Status.Faction == EBackendFaction::B);
			TestFalse(TEXT("Not protected"), Status.bProtected);
			TestEqual(TEXT("The weapon's damage"), Status.Weapon.Damage, 55);
			TestEqual(TEXT("The skill it trains"), Status.Weapon.SkillKey, FString(TEXT("laser_rifle")));

			// Task 231: Pinpoint on R, and the two empty keys keep their places.
			TestEqual(TEXT("What is on Q, R and F"), FString::Join(Status.Weapon.Abilities, TEXT("|")), FString(TEXT("|pinpoint|")));

			if (TestEqual(TEXT("One recent attack"), Status.RecentAttacks.Num(), 1))
			{
				TestEqual(TEXT("By the intruder"), Status.RecentAttacks[0].AttackerCharacterId, 102);
				TestEqual(TEXT("On the local"), Status.RecentAttacks[0].TargetCharacterId, 101);
				TestEqual(TEXT("How long ago"), Status.RecentAttacks[0].SecondsAgo, 12.5);
			}
		}
	}

	// What the report written above did.
	if (LoadCase(*this, TEXT("FightReportAnswer.json"), Text))
	{
		FBackendFightReportAnswer Answer;

		if (TestTrue(TEXT("The answer reads"), FSpaceMMOBackendProtocol::ParseFightReportAnswer(Text, Answer)))
		{
			TestTrue(FString::Printf(TEXT("It names the report (%s)"), *Answer.Id.ToString()), Answer.Id == KeptReportId);
			TestFalse(TEXT("The first time"), Answer.bRepeat);
			TestTrue(TEXT("The intruder's death by the local, and the local's by a Predator (218)"),
				Answer.Deaths == TArray<int32>({102, 101}));
			TestTrue(TEXT("The API knew the Predator"), Answer.UnknownCreatures.IsEmpty());
			TestTrue(TEXT("Nobody unknown"), Answer.Unknown.IsEmpty());
			TestTrue(TEXT("The local's maximum health"), Answer.MaxHealthByCharacter.FindRef(101) > 0);
			TestTrue(TEXT("The intruder's maximum health"), Answer.MaxHealthByCharacter.FindRef(102) > 0);
		}
	}

	return true;
}

/*
 * A weapon's trees both ways (task 231): the body the API's suite posts as it stands, and the answer it gave, with the
 * shipped Laser Rifle's trees in it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOWeaponBuildOnTheWireTest,
	"SpaceMMO.Combat.WeaponBuildIsWhatTheApiSays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOWeaponBuildOnTheWireTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOFightTests;

	FString Text;

	if (LoadCase(*this, TEXT("WeaponBuildApplyBody.json"), Text))
	{
		const TArray<FString> Equipped = {FString(), TEXT("pinpoint"), FString()};
		TestEqual(TEXT("The body the API's test posts is the one built here"),
			FSpaceMMOBackendProtocol::MakeWeaponBuildApplyBody({TEXT("pinpoint"), TEXT("pinpoint_exposed")}, Equipped), Text.TrimEnd());
	}

	TestEqual(TEXT("Keys not spoken of are left out, not emptied"),
		FSpaceMMOBackendProtocol::MakeWeaponBuildApplyBody({TEXT("vent")}, {}), FString(TEXT("{\"take\":[\"vent\"]}")));

	FBackendWeaponBuild Build;

	if (!LoadCase(*this, TEXT("WeaponBuildAnswer.json"), Text)
		|| !TestTrue(TEXT("The build reads"), FSpaceMMOBackendProtocol::ParseWeaponBuild(Text, Build)))
	{
		return false;
	}

	TestEqual(TEXT("Whose trees"), Build.Name, FString(TEXT("Laser Rifle")));
	TestEqual(TEXT("Its level"), Build.Level, 30);
	TestEqual(TEXT("Its points"), Build.Points, 8);
	TestEqual(TEXT("Taken"), FString::Join(Build.Taken, TEXT("|")), FString(TEXT("pinpoint|pinpoint_exposed")));
	TestEqual(TEXT("On the keys"), FString::Join(Build.Equipped, TEXT("|")), FString(TEXT("|pinpoint|")));
	TestEqual(TEXT("A reset's price"), Build.ResetMinorUnits, static_cast<int64>(100000));

	const FBackendWeaponNode* const Exposed =
		Build.Nodes.FindByPredicate([](const FBackendWeaponNode& Node) { return Node.Key == TEXT("pinpoint_exposed"); });
	const FBackendWeaponNode* const Meltdown =
		Build.Nodes.FindByPredicate([](const FBackendWeaponNode& Node) { return Node.Key == TEXT("meltdown"); });

	if (TestNotNull(TEXT("An upgrade"), Exposed) && TestNotNull(TEXT("The second tree's capstone"), Meltdown))
	{
		TestTrue(TEXT("It is one"), Exposed->Kind == EBackendWeaponNodeKind::Upgrade);
		TestEqual(TEXT("Of Pinpoint"), Exposed->Upgrades, FString(TEXT("pinpoint")));
		TestTrue(TEXT("It says what it does"), Exposed->Effect.Contains(TEXT("through walls")));
		TestTrue(TEXT("A capstone"), Meltdown->Kind == EBackendWeaponNodeKind::Capstone);
		TestEqual(TEXT("Of Thermal"), Meltdown->TreeName, FString(TEXT("Thermal")));
		TestTrue(TEXT("An upgrade of nothing"), Meltdown->Upgrades.IsEmpty());
	}

	FBackendWeaponBuild None;
	TestFalse(TEXT("A refusal is not a build"),
		FSpaceMMOBackendProtocol::ParseWeaponBuild(TEXT("{\"error\":\"No.\",\"reason\":\"in_combat\"}"), None));

	return true;
}

#endif
